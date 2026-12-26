# Independent LastPNG comparison

The reference suite is separate from libpng. It uses [LastPNG 0.6.0](https://github.com/homm/lastpng/tree/ada8ab9702bda7f7b15ca19a58b811b0a3e41ded) on the same 60 held-out RGB8 and RGBA8 inputs as the other controls. The corpus submodule at that commit points to `bf951fa6b50320af39c162bdcad1f0d980f4aa57`. This test uses our independent corpus and a Linux x86-64 machine. It does not reproduce the authors’ 4,079-file Apple run.

## Running the comparisons

Follow [the reproduction guide](../REPRODUCE.md) to build the 1.8 pair and capture the parent row traces. These optional tools use Rust 2024, Cargo, Python, NumPy, libdeflate and zlib. The standalone compressor has no external runtime dependencies. The complete reference encoder build uses the upstream Cargo lockfile. Build from the directory containing `REPRODUCE.md`, outside the third-party checkout. Keep Cargo's target directory separate. The measured toolchain used rustc and Cargo 1.101.0. No third-party source or compiled binaries are redistributed here.

```sh
git clone --no-checkout https://github.com/homm/lastpng.git "$W/lastpng"
git -C "$W/lastpng" checkout --detach ada8ab9702bda7f7b15ca19a58b811b0a3e41ded
ref="$W/reference"
export CARGO_TARGET_DIR="$W/lastpng-target"
bash reference/src/build.sh "$W/lastpng" "$ref"
bash reference/src/build-whole.sh "$W/lastpng" "$ref" "$W/v18/parent" "$W/v18/parent-build"
python3 reference/src/run.py "$ref" "$W/replay" "$W/traces18/default" \
  "$R/raw/traces/rows18.csv" "$R/reference" --cpu "$CPU"
python3 reference/src/whole.py "$ref" "$W/v18/bin/parent" "$W/images" \
  "$R/reference/whole" --cpu "$CPU"
```

## Compression in isolation

`run.py` checks the trace digest and dimensions, exactly one filter byte per row, the absence of sync flushes and a final finish record. `replay.rs` calls the pinned standalone compressor once for each complete row including the filter byte. It returns a complete RFC 1950 stream. No second wrapper is added. The tests never rely on an ability to flush this encoder midstream.

* The first part of each mode names the preset. `ultra` is Ultrafast.
* `plain` supplies neither hint. `row` supplies the filtered row length as a distance when it fits in 32 KiB. `layout` calls the experimental pixel layout method. `both` supplies both independently.
* The number is the block ceiling in KiB. 2048 is the default limit. The compressor has its own preset-dependent block target. Ultrafast ignores these settings.
* `system` replays the same input through the unmodified zlib linked into `bench/replay.c`. The measurements here exclude the rest of libpng and PNG framing. The byte count is the total compressed stream length.

Before timing, zlib and libdeflate must each consume the entire stream and return all original filtered bytes. The C replay program saves each reference stream with the recorded settings and output fragmentation for an exact byte comparison. The optional `--verify-only` switch checks these comparisons and the recorded hashes again without replacing any timing data. Each timed batch also checks its last result against that preset's verified stream outside the timer. The preallocated owned output vector is reused. A separate instrumented build measures the maximum increase in live requested Rust heap bytes, excluding input and preallocated output. The allocation tracker excludes bookkeeping, stack and transient copies internal to a realloc. It also records the times when any bytes, more than two bytes, and at least 8,192 bytes have reached the sink. A zero buffer time means the stream never reached 8,192 bytes. The summary for that metric uses only files which reached it.

## Complete saves

`whole.py` compares the 1.8 parent with the unmodified standalone LastPNG encoder at each of Ultrafast, Fast and Balance. `default` uses the chosen level's defaults. `exact` sets both `exact` and `preserve_color_space`. Each side starts from the same decoded 8-bit samples. The included C reader uses the parent libpng without gamma correction or compositing. The script rejects transparency keys in this RGB/RGBA suite. It checks all chunk CRCs, dimensions, alpha and every visible color. It counts hidden RGB differences and changes to the complete IHDR. Exact mode requires all hidden colors too. It counts byte matches against a freshly encoded parent file. A visually matching image can have a different bit depth or palette.

Both suites pin the process to the selected logical CPU, warm up, then run seven paired repetitions. File order is shuffled identically and the implementation order alternates. The headline ratio divides the sum of per-image median baseline times by the corresponding candidate sum. The complete save clock includes construction, processing, output copies and encoder cleanup. Input decoding, preallocation and comparison are outside timing. The test excludes metadata other than the image representation.
