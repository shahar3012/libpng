// Benchmark-only LastPNG trace replay. No callbacks or FFI into libpng.
// Distributed under the libpng license, see LICENSE.md.
use lastpng_deflate::{Compressor, Level, Options};
use std::{
    env, fs,
    io::{self, Write},
    num::NonZeroUsize,
    path::Path,
    time::Instant,
};

// Only the separate profiling executable instruments heap requests.
#[cfg(profile)]
mod memory {
    use std::alloc::{GlobalAlloc, Layout, System};
    use std::sync::atomic::{AtomicUsize, Ordering::Relaxed};

    struct Counter;
    #[global_allocator]
    static ALLOCATOR: Counter = Counter;
    static LIVE: AtomicUsize = AtomicUsize::new(0);
    static PEAK: AtomicUsize = AtomicUsize::new(0);

    fn add(n: usize) {
        let used = LIVE.fetch_add(n, Relaxed) + n;
        PEAK.fetch_max(used, Relaxed);
    }
    pub fn start() -> usize {
        let v = LIVE.load(Relaxed);
        PEAK.store(v, Relaxed);
        v
    }
    pub fn peak(before: usize) -> usize {
        PEAK.load(Relaxed) - before
    }

    // Forward allocations unchanged to System. Count requested payload bytes
    // on success, excluding allocator bookkeeping and temporary realloc copies.
    unsafe impl GlobalAlloc for Counter {
        unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
            let p = unsafe { System.alloc(layout) };
            if !p.is_null() {
                add(layout.size());
            }
            p
        }
        unsafe fn dealloc(&self, p: *mut u8, layout: Layout) {
            LIVE.fetch_sub(layout.size(), Relaxed);
            unsafe { System.dealloc(p, layout) };
        }
        unsafe fn realloc(&self, p: *mut u8, old: Layout, n: usize) -> *mut u8 {
            let q = unsafe { System.realloc(p, old, n) };
            if !q.is_null() {
                LIVE.fetch_sub(old.size(), Relaxed);
                add(n);
            }
            q
        }
    }
}

struct Sink {
    out: Vec<u8>,
    #[cfg(profile)]
    start: Instant,
    first: u128,
    payload: u128,
    full: u128,
}
impl Write for Sink {
    fn write(&mut self, part: &[u8]) -> io::Result<usize> {
        let end = self.out.len().checked_add(part.len()).unwrap();
        assert!(end <= self.out.capacity());
        #[cfg(profile)]
        {
            if end > 0 && self.first == 0 {
                self.first = self.start.elapsed().as_nanos();
            }
            if end > 2 && self.payload == 0 {
                self.payload = self.start.elapsed().as_nanos();
            }
            if end >= 8192 && self.full == 0 {
                self.full = self.start.elapsed().as_nanos();
            }
        }
        self.out.extend_from_slice(part);
        Ok(part.len())
    }
    fn flush(&mut self) -> io::Result<()> {
        Ok(())
    }
}

fn load(trace: &[u8], stride: usize, height: usize) -> Vec<&[u8]> {
    assert!(trace.len() >= 40 && trace.starts_with(b"PNGRW01\n"));
    // Each trace has one header, one record per scanline, and one Z_FINISH.
    let expected = (stride + 8)
        .checked_mul(height)
        .unwrap()
        .checked_add(40)
        .unwrap();
    assert_eq!(trace.len(), expected);
    let mut rows = Vec::with_capacity(height);
    for rec in trace[32..expected - 8].chunks_exact(stride + 8) {
        assert_eq!(
            u32::from_be_bytes(rec[..4].try_into().unwrap()) as usize,
            stride
        );
        assert_eq!(&rec[4..8], &[0; 4]);
        assert!(rec[8] < 5);
        rows.push(&rec[8..]);
    }
    assert_eq!(rows.len(), height);
    assert_eq!(&trace[expected - 8..], &[0, 0, 0, 0, 0, 0, 0, 4]);
    rows
}

fn run(root: &Path, output: &Path, item: &str, modes: &str) -> io::Result<()> {
    let mut parts = item.split(',');
    let name = parts.next().unwrap();
    let dims: Vec<usize> = parts.map(|p| p.parse().unwrap()).collect();
    let [w, h, bpp] = dims[..] else {
        panic!("missing geometry")
    };
    assert!((1..=1_000_000).contains(&w) && (1..=1_000_000).contains(&h));
    assert!(bpp == 3 || bpp == 4);
    let stride = w.checked_mul(bpp).unwrap().checked_add(1).unwrap();
    let raw = stride.checked_mul(h).unwrap();
    assert!(raw < 0x2000_0000);
    let bytes = fs::read(root.join(format!("{name}.rows")))?;
    let rows = load(&bytes, stride, h);
    let mut sink = Sink {
        out: Vec::with_capacity(3 * raw + 65536),
        #[cfg(profile)]
        start: Instant::now(),
        first: 0,
        payload: 0,
        full: 0,
    };
    let batch = if cfg!(profile) {
        1
    } else {
        (65536 / raw).clamp(1, 32)
    };
    for mode in modes.split(',') {
        let mut fields = mode.split('-');
        let level = match fields.next().unwrap() {
            "ultra" => Level::Ultrafast,
            "fast" => Level::Fast,
            "balance" => Level::Balance,
            _ => panic!("unknown preset"),
        };
        let feature = fields.next().unwrap();
        let ceiling: usize = fields.next().unwrap().parse().unwrap();
        let hint = match feature {
            "row" | "both" if stride <= 32768 => stride,
            "plain" | "layout" | "row" | "both" => 0,
            _ => panic!("unknown hint mode"),
        };
        let options = Options {
            extra_distances: [hint, 0, 0, 0],
            max_block_bytes: NonZeroUsize::new(ceiling.checked_mul(1024).unwrap()),
        };
        let file = output.join(format!("{name}.{mode}.z"));
        #[cfg(not(profile))]
        let expected = fs::read(&file)?;
        #[cfg(profile)]
        let before = memory::start();
        let start = Instant::now();
        for _ in 0..batch {
            sink.out.clear();
            #[cfg(profile)]
            {
                sink.first = 0;
                sink.payload = 0;
                sink.full = 0;
                sink.start = start;
            }
            let mut encoder = Compressor::new(sink, level, options);
            if matches!(feature, "layout" | "both") {
                encoder.pixel_layout(stride, bpp, true);
            }
            for &row in &rows {
                encoder.write(row)?;
            }
            sink = encoder.finish()?;
        }
        let elapsed = start.elapsed().as_nanos() / (batch as u128);
        #[cfg(profile)]
        let peak = memory::peak(before);
        #[cfg(not(profile))]
        let peak = 0;
        #[cfg(profile)]
        fs::write(file, &sink.out)?;
        #[cfg(not(profile))]
        assert_eq!(sink.out.as_slice(), expected.as_slice(), "stream changed");
        println!(
            "{name},{mode},{raw},{},{batch},{elapsed},{peak},{},{},{}",
            sink.out.len(),
            sink.first,
            sink.payload,
            sink.full
        );
    }
    Ok(())
}

fn main() -> io::Result<()> {
    let args: Vec<_> = env::args().collect();
    assert!(args.len() >= 5);
    println!(
        "file,mode,raw_bytes,output_bytes,batch,encode_ns,peak_bytes,first_ns,payload_ns,buffer_ns"
    );
    for item in &args[4..] {
        run(Path::new(&args[1]), Path::new(&args[2]), item, &args[3])?;
    }
    Ok(())
}
