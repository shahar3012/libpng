// Compare standalone LastPNG saves with and without preservation settings.
// Distributed under the libpng license, see LICENSE.md.
use lastpng::{BitDepth, ColorType, Encoder, EncoderOptions, Level, PixelFormat, PixelLayout};
use std::{env, error::Error, fs, path::Path, time::Instant};

fn run(
    input: &Path,
    output: &Path,
    name: &str,
    modes: &str,
    record: bool,
) -> Result<(), Box<dyn Error>> {
    let buf = fs::read(input.join(format!("{name}.raw")))?;
    let end = buf.iter().position(|&x| x == b'\n').unwrap();
    let dim = std::str::from_utf8(&buf[..end])?
        .split_whitespace()
        .map(|s| s.parse::<u32>().unwrap())
        .collect::<Vec<_>>();
    let [w, h, channels] = dim[..] else {
        panic!("bad header")
    };
    let color = match channels {
        3 => ColorType::Rgb,
        4 => ColorType::Rgba,
        _ => panic!("unsupported color type"),
    };
    let format = PixelFormat::new(color, BitDepth::Eight, PixelLayout::Packed);
    let raw = &buf[end + 1..];
    assert_eq!(raw.len(), (w as usize) * (h as usize) * (channels as usize));
    let batch = if record {
        1
    } else {
        (65536 / raw.len()).clamp(1, 32)
    };
    let mut png = Vec::with_capacity(65536 + raw.len() * 16);
    let capacity = png.capacity();
    for mode in modes.split(',') {
        let (preset, settings) = mode.split_once('-').unwrap();
        let level = match preset {
            "ultra" => Level::Ultrafast,
            "fast" => Level::Fast,
            "balance" => Level::Balance,
            _ => panic!("unknown level"),
        };
        let options = match settings {
            "default" => EncoderOptions::from(level),
            "exact" => EncoderOptions {
                level,
                exact: true,
                preserve_color_space: true,
            },
            _ => panic!("unknown settings"),
        };
        let path = output.join(mode).join(name);
        let now = Instant::now();
        for _ in 0..batch {
            png.clear();
            Encoder::from_buffer(w, h, format, raw, options)?.write_png(&mut png)?;
        }
        let elapsed = now.elapsed().as_nanos() / (batch as u128);
        assert_eq!(capacity, png.capacity());
        if record {
            fs::write(path, &png)?;
        } else {
            assert!(png == fs::read(path)?, "output changed");
        }
        println!(
            "{name},{mode},{},{},{batch},{elapsed}",
            raw.len(),
            png.len()
        );
    }
    Ok(())
}

fn main() -> Result<(), Box<dyn Error>> {
    let args = env::args().collect::<Vec<_>>();
    assert!(args.len() > 5);
    assert!(args[4] == "record" || args[4] == "time");
    println!("file,mode,raw_bytes,output_bytes,batch,encode_ns");
    for item in &args[5..] {
        run(
            Path::new(&args[1]),
            Path::new(&args[2]),
            item,
            &args[3],
            args[4] == "record",
        )?;
    }
    Ok(())
}
