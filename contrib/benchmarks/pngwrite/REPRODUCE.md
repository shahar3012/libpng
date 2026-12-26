# Reproducing the PNG writer results

These Linux tools are separate from the library. Code in this directory uses the libpng license. See the repository's LICENSE.md. Use Python without the -O flag so all validation checks run. The normal build adds no dependency. The benchmark programs use trusted test inputs. Build them outside the source tree. Set `JOBS` to the number of build jobs and `CPU` to an available logical CPU. Timing runs use one core and should run one at a time.

## Inputs and dependencies

Use a C compiler, CMake, make, Git, zlib development headers, Python 3 and NumPy. The tested environment used GCC 14.2, CMake 3.31.6 and NumPy 2.5.5. Some optional checks require Clang, GNU binutils, libabigail, Qt 6, GD and OpenCV. The ordinary library builds and the in-tree test do not need Python or NumPy.

| Source | Revision |
| --- | --- |
| 1.8 development | `cd08bc1a156bbea2a981977936c7405d985a06f6` |
| 1.6 development | `ee7100989ae8d66b35ba400ee489d9cfb8d72dc2` |
| 1.6.59 release | `cd952f49f95bb27154ae77dbb103032d95f6e580` |
| zlib 1.4 | `99623ef7097352da7993ba614161fd6a311e046e` |
| zlib-ng 2.3.3 | `12731092979c6d07f42da27da673a9f6c7b13586` |

Run the following with Bash from the directory containing this file. Use a new scratch directory with several GiB free. A fresh checkout of the fork contains the parent revisions. The manifest pins a repository, commit, path, Git blob and SHA-256 for every image. Source images are not redistributed. The fetch step can use existing local repositories with `--offline` and `--cache`.

```sh
D=$PWD
W=$(mktemp -d)
export CPU=1 JOBS=4 OPENBLAS_NUM_THREADS=1
git clone --no-checkout https://github.com/shahar3012/libpng.git "$W/git"
python3 bench/fetch.py "$W/images" --cache "$W/cache" --libpng "$W/git"
python3 bench/fetch.py "$W/confirm" --cache "$W/cache" \
  --manifest confirmation/manifest.csv
```

The first manifest contains 300 primary files and 181 additional files. For the primary set the split is 180 training, 60 validation and 60 held out. The fresh confirmation manifest contains 60 other files. Manifest order and all source bytes are fixed. A missing object, different source file or digest mismatch fails the fetch.

## Build and check both series

Supply the Git revision to test as the fourth argument. Both development branches have five writer commits. The release backport is a single combined commit. For the measurements in the results bundle, use the revisions listed in its logs/commits18.log and logs/commits16.log files. In the bundle you can also omit the fourth argument to use the accompanying cumulative patch. Set `KERNEL=1` only on a Linux x86 host with AVX2 and AVX-512F/BW to build the extra forced variants. The library itself selects the supported path at runtime.

```sh
export IMAGES="$W/images"
bash bench/reproduce.sh "$W/git" 18 "$W/v18" origin/optimize-libpng18
bash bench/reproduce.sh "$W/git" 16 "$W/v16" origin/optimize-libpng16
# Optional release port
bash bench/reproduce.sh "$W/git" 1659 "$W/v1659" origin/optimize-libpng-1.6.59
```

The script exports clean copies of each parent and candidate, builds shared and static libraries plus the scalar build, runs CTest, and runs the exhaustive filter oracle. With `IMAGES` set, it also checks output bytes, write call boundaries, allocator sizes and release order, row callbacks, warnings, flushes, and deterministic writer sequences through clients built against the parent headers. The stream validator uses zlib and an independent filter reversal. It checks chunk CRCs, stream termination, geometry, palette, transparency and every sample. Packed destination storage is zeroed only during input decoding so separate processes supply identical unused bits. The random sequence tests also supply nonzero padding.

Run focused checks separately as needed.

```sh
v=18
P="$W/v$v"
B="$P/bin"
old="$P/parent-build"
new="$P/candidate-build"
"$new/pngwritecheck" --exhaustive
python3 bench/verify.py "$B" "$old" "$new" "$W/confirm" "$W/tmp" \
  --manifest confirmation/manifest.csv --quick --cases 256
bash bench/check-vectors.sh "$v" "$P/candidate" "$new" "$W/guards$v" native scalar
# Only on a host supporting the specified features
bash bench/check-vectors.sh "$v" "$P/candidate" "$new" "$W/guards$v" sse2 avx2 avx512
python3 bench/compare-stream.py "$B/stress-old-client" "$old" "$new" threads
python3 bench/compare-stream.py "$B/stress-old-client" "$old" "$new" long
```

`long` compares more than 4 GiB through pipes. `check-vectors.sh` builds private test copies of the filter unit. It tests both sides of protected mappings, the residuals and trial buffer ownership. Forced implementations are never enabled by an installed switch. To check a NEON machine use `native scalar neon` instead of the x86 list.

For ABI inspection build both sides with `-DCMAKE_BUILD_TYPE=RelWithDebInfo` and compare using `abidiff --fail-no-debug-info`, `readelf -d` and the sorted names and versions from `nm -D --defined-only`. Use `-DPNG_PREFIX=fastpng_` for the prefix check. For an ASan and UBSan build, set the compiler to Clang and pass `-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all` in `CMAKE_C_FLAGS`. Use a separate `-fsanitize=thread` build to exercise simultaneous first use. Rebuild the stress client with the same sanitizer flags.

To test static clients compiled against the original headers, use GCC and Clang on Linux x86-64. With QEMU user emulation installed, this also verifies that a binary containing wide-vector instructions runs on emulated Nehalem and Haswell CPUs.

```sh
for series in 18 16; do
  tree="$W/v$series"
  CLANG=clang-19 bash bench/check-static.sh "$series" "$tree/parent" "$tree/parent-build" \
    "$tree/candidate" "$W/static$series"
done
```

## Measure a branch

Repeat with `v=16` and the corresponding `P`, `B`, `old`, and `new` values. Do not mix 1.6 and 1.8 shared libraries. Each primary suite includes a warm-up, seven alternating paired passes and a separate instrumented run. Timing excludes input decoding and sink preallocation. It includes writer creation, the complete output including sink copies, and destruction. Files are written and closed in the file mode without an fsync.

```sh
v=18
P="$W/v$v"
B="$P/bin"
old="$P/parent-build"
new="$P/candidate-build"
R="$W/results"
mkdir -p "$R/raw" "$R/confirmation/raw" "$R/release/raw"
cp manifest.csv "$R/"
cp manifest.csv "$R/release/"
cp confirmation/manifest.csv "$R/confirmation/"
python3 bench/check-levels.py "$B" "$IMAGES"
bash bench/time-suite.sh "$B" "$IMAGES" "$R/raw" "$v" primary
bash bench/time-suite.sh "$B" "$IMAGES" "$R/raw/controls" "$v" controls
bash bench/recheck.sh "$v" "$P/parent" "$old" "$new" "$IMAGES" "$R/raw/fallback"
python3 bench/paired.py "$B" "$IMAGES" "$R/release/raw/all$v.csv" \
  --cpu "$CPU" --passes 7 --shuffle 20261226
python3 bench/paired.py "$B" "$W/confirm" "$R/confirmation/raw/all$v.csv" \
  --cpu "$CPU" --passes 7 --shuffle 20261226 --manifest confirmation/manifest.csv
python3 bench/summarize.py "$R"
python3 bench/summarize.py "$R/release"
python3 bench/summarize.py "$R/confirmation"
```

The primary suite runs the code supplied in the build folder. To reproduce the filter-only stage use commit `91e95bef9` on 1.8 or `33fa3aa62` on 1.6. For the subsequent BGRA stage use `8031dd35a` or `5f1693c0f`. The fifth change handles 2–11 byte adaptive rows on x86. The three stages each use the same original parent as a control. The `--profile` build modifies a temporary copy of pngwutil.c and wraps zlib calls at link time. Time in prediction stops before compression. The output callback records the first IDAT header and the allocator tracks live requested bytes. Instrumentation and the timing build are intentionally separate.

Generate the artificial cases into an empty directory. The isolated kernel tests use image 328 for photographic data and synthetic patterns for the other rows. They require the extra executables built with `KERNEL=1`.

```sh
mkdir -p "$W/synthetic" "$W/narrow"
cc -O3 -I"$P/parent" -I"$old" bench/fixtures.c "$old/libpng$v.a" -lz -lm -o "$W/fixtures"
(cd "$W/synthetic" && "$W/fixtures")
(cd "$W/narrow" && "$W/fixtures" --narrow)
bash bench/check-fixtures.sh "$B" "$W/synthetic" "$W/narrow"
python3 bench/paired.py "$B" "$W/narrow" "$R/diagnostic/raw/synthetic$v.csv" \
  --cpu "$CPU" --split synthetic --passes 21 --shuffle 20261226
cp manifest.csv "$R/diagnostic/"
python3 bench/summarize.py "$R/diagnostic" --passes 21
python3 bench/paired.py "$B" "$W/synthetic" "$R/raw/synthetic$v.csv" \
  --cpu "$CPU" --split synthetic --passes 7
python3 bench/paired.py "$B" "$IMAGES" "$R/raw/kernels.csv" --kernel \
  --cpu "$CPU" --passes 7 --implementations parent scalar sse2 avx2 avx512 candidate
```

## Compare instruction widths on complete writes

On Linux x86-64 with AVX2 and AVX-512F/BW, use the following commands for both series. They build a separate copy with an optional limit on the detected hardware features. It cannot turn on any missing feature. The same executable runs under each limit. All ordinary row-size thresholds and the operating system checks remain active. The temporary executable alone recognizes `PNG_BENCH_WIDTH`. The normal library ignores this test variable.

```sh
mkdir -p "$R/widths/raw"
cp manifest.csv "$R/widths/"
for series in 18 16; do
  tree="$W/v$series"
  python3 bench/widths.py "$series" "$tree/candidate" "$tree/candidate-build" \
    "$tree/bin/parent" "$IMAGES" "$W/widths$series"
  python3 bench/paired.py "$W/widths$series" "$IMAGES" "$R/widths/raw/all$series.csv" \
    --cpu "$CPU" --passes 8 --rotate --shuffle 20261226 --split test \
    --implementations parent sse2 avx2 candidate
done
python3 bench/summarize.py "$R/widths" --passes 8
```

`widths.py` first compares all 60 output traces with the original parent and counts the actual paths in a separately instrumented pass. The timing program rotates the starting point every two passes and reverses order within each pair. Each build occupies each position twice. In `stats/default.csv` the ratios use the original writer as the baseline. In `stats/widths.csv` the `mode` column names the baseline and `implementation` the comparison. The `candidate` label means automatic dispatch. For the second set, repeat the two timing commands in a new results directory with seed 20261227 and the order `--implementations parent candidate avx2 sse2`. Keep the eight passes and rotation. These runs exercise one CPU model. They cannot predict performance on other CPUs solely from the instruction set.

## Inspect the compression boundary

The trace programs copy the writer unit into the build directory. Record full filtered row bytes, lengths, flushes, actual level, method, window, memory level, strategy and output fragmentation. No trace hooks are included in libpng. The replay validates inflation before timing and checks the stock DEFLATE bytes. The first two zlib header bytes are checked by the PNG validator because libpng can rewrite them after compression.

```sh
python3 bench/instrument.py --series "$v" --capture "$P/parent" "$old" "$B/capture-parent"
python3 bench/instrument.py --series "$v" --capture "$P/candidate" "$new" "$B/capture-candidate"
cc -O3 bench/replay.c -lz -o "$W/replay"
python3 bench/trace.py "$B/capture-parent" "$B/capture-candidate" "$W/replay" \
  "$IMAGES" "$W/traces$v" "$R/raw/traces/rows$v.csv"
```

Model how many bytes the parent actually scores, including early exits, and count ties on the complete rows. This audit checks every selected filter again. It assumes the default request and the trace format generated above.

```sh
cc -O3 bench/costs.c -o "$W/costs"
"$W/costs" "$W/traces$v/default" "$IMAGES"/[0-9][0-9][0-9].png > "$R/raw/traces/decisions.csv"
```

Use separate Release prefixes for the alternate zlib libraries. Use `-DCMAKE_POSITION_INDEPENDENT_CODE=ON` for both alternative zlib prefixes. Build zlib-ng with `-DZLIB_COMPAT=ON` and `-DWITH_NATIVE_INSTRUCTIONS=OFF`. Configure both libpng versions of a pair with the same `-DZLIB_ROOT`, `-DZLIB_INCLUDE_DIR` and `-DZLIB_LIBRARY`. Pass the corresponding static archive to `build.py --zlib` with `--no-profile`. Check the client with `ldd` and run `verify.py --quick` with that prefix's library directory first in `LD_LIBRARY_PATH`. Run `python3 bench/check-levels.py "$B" "$IMAGES"` with `B` pointing to the binaries of each compressor pair to compare the actual files and traces at the default and explicit levels. Compare parent and candidate using `time-suite.sh` with the `compressed` suite. To replay traces set `Z` and `NG` to the alternative prefixes.

```sh
cc -O3 -I"$Z/include" bench/replay.c "$Z/lib/libz.a" -o "$W/replay-z"
cc -O3 -I"$NG/include" bench/replay.c "$NG/lib/libz.a" -o "$W/replay-ng"
python3 bench/replay.py "$W/traces$v" "$R/raw/traces/rows$v.csv" "$R/raw/replay" \
  --cpu "$CPU" --implementation system="$W/replay" \
  --implementation zlib="$W/replay-z" --implementation zlib-ng="$W/replay-ng"
```

## Check application calls

These are real 1.6 consumers. The application builder uses the Debian 13 library names. Set `INCLUDE` if development headers are in a separate prefix. Input loading is outside the timer. The save operation includes the library's own conversions, output allocation and release. OpenCV is limited to one thread.

```sh
v=16
P="$W/v$v"
B="$P/bin"
old="$W/v16/parent-build"
new="$W/v16/candidate-build"
bash bench/build-apps.sh "$old" "$new" "$W/apps"
python3 bench/check-apps.py "$W/apps" "$IMAGES" "$old" "$new" "$W/tmp"
for app in gd qt cv; do
  python3 bench/paired.py "$W/apps/$app" "$IMAGES" "$R/raw/apps/${app}16.csv" \
    --cpu "$CPU" --split test --passes 7
done
python3 bench/summarize.py "$R"
```

The same-process diagnostic loads each writer by full path and compares their files before timing. The decoding library is statically linked with hidden symbols. Compare parent to final for scans and filter-only to final for the BGRA conversion. Use 41 and 15 pairs respectively. The output directory is `raw/paired`, with files named `scans18.csv`, `bgra18.csv`, and their 1.6 counterparts. Run `python3 bench/paired-dso.py "$R"` for both wall and thread CPU summaries.

Use the filter-only shared object for the matching series as `FILTERS_SO`. Run for each series.

```sh
bash bench/time-dso.sh "$v" "$P/parent" "$old" "$FILTERS_SO" "$new" "$IMAGES" "$R/raw/paired"
python3 bench/paired-dso.py "$R"
```

Use the original and replacement folders for the same series throughout. For an isolated comparison of the last change, point a new directory's `parent` and `candidate` executables to the BGRA-stage and final static benchmarks. Run the narrow suite with that directory and the same shuffle seed. Write to a separate output tree.

## Check downstream behavior

The untimed setter probe builds a temporary shared object and loads it only into the three test programs. It records public setters and the zlib parameters passed at initialization, including any additional streams for compressed metadata. Both series of calls must yield matching traces and output hashes.

```sh
python3 bench/probe-apps.py "$W/apps" "$IMAGES" "$W/v16/parent" \
  "$W/v16/parent-build" "$W/v16/candidate-build" "$R/raw/traces/settings.csv"
```

The decoder probe first produces a PNG with each writer, compares those files on disk, and preloads the candidate file. The original and replacement shared libraries each decode it to RGBA with the simplified API. The script checks the pixels and times 15 pairs. For this diagnostic, `output_bytes` counts decoded RGBA bytes. The column diagnostic repeats three synthetic 1×16384 images with the same writer pair. The pass summary is in `stats/paired-dso.csv` and a breakdown is in `stats/paired-by-file.csv`.

```sh
for v in 18 16; do
  P="$W/v$v"
  old="$P/parent-build"
  new="$P/candidate-build"
  bash bench/time-decode.sh "$v" "$P/parent" "$old" "$new" \
    "$P/bin" "$IMAGES" "$R/raw/paired"
  cc -O3 -I"$P/parent" -I"$old" bench/same-process.c "$old/libpng$v.a" \
    -Wl,--exclude-libs,ALL -lz -lm -ldl -o "$W/paired$v"
  taskset -c "$CPU" "$W/paired$v" "$old/libpng$v.so" "$new/libpng$v.so" scans 15 \
    "$W/narrow/gray-1.png" "$W/narrow/rgb-1.png" "$W/narrow/rgba-1.png" \
    > "$R/raw/paired/column$v.csv"
done
python3 bench/paired-dso.py "$R"
```

## Additional experiments

* [Isolated zlib 1.4 changes](experiment/README.md) require AVX-512F, BW and VNNI. The normal library does not rely on a modified compressor.
* [Standalone LastPNG reference](reference/README.md) uses Rust only in separate test executables. It compares fixed-row compression and complete saves. Keep it out of byte-preserving deployments.
