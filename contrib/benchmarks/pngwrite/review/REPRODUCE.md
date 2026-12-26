# Reproducing the write-filter review

The [results](README.md) use clean exports of four commits. A comparison always stays within one series. See [the build environment](environment.txt) for compiler, platform and dependency versions and [the checks](VERIFY.md) for coverage and exceptions.

| Series | Parent | Proposed revision |
| --- | --- | --- |
| 1.8 | `cd08bc1a156bbea2a981977936c7405d985a06f6` | `99dec268082ab72539ac7528809fb6c5a28f210c` |
| 1.6 | `ee7100989ae8d66b35ba400ee489d9cfb8d72dc2` | `29c71b7bf4847edc80acc44857af0faa1ab58794` |

## Run the in-tree test

From a checkout of either proposed revision, run the following with a C compiler, CMake and zlib development files. The standard suite runs a smaller version of the filter check. The exhaustive option covers all 16,777,216 Paeth inputs and all 65,536 Average inputs.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4
ctest --test-dir build --output-on-failure
./build/pngwritecheck --exhaustive
```

Repeat in another build directory with `-DPNG_HARDWARE_OPTIMIZATIONS=OFF` to exercise the portable code. This switch also affects the reader. Compilers can still vectorize portable C.

## Fetch and verify the inputs

The extra compiler and sanitizer checks use Clang 19. The remaining examples run under Bash **from `contrib/benchmarks/pngwrite` on the benchmark branch**, one directory above this file. They require Linux, coreutils, Git, Python 3 with assertions enabled, NumPy, make and a few GiB of scratch space. Use a fresh temporary directory and a CPU in the allowed affinity set. Keep the same shell for all steps. The Git archive exports can also use a local clone with all four revisions.

```sh
set -euo pipefail
export CPU=1 JOBS=4 OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1
W=$(mktemp -d)
git clone --no-checkout https://github.com/shahar3012/libpng.git "$W/git"
python3 bench/fetch.py "$W/images" --cache "$W/cache" --libpng "$W/git"
python3 bench/fetch.py "$W/confirm" --cache "$W/cache" \
    --manifest confirmation/manifest.csv
```

The [main manifest](../manifest.csv) contains 300 screenshots, UI assets and charts split by group into 180 training, 60 validation and 60 held-out files. The other 181 files include photographs, scans and PNG test images. The [confirmation set](../confirmation/manifest.csv) has 60 more files. The downloader checks the pinned objects and SHA-256 digests. It can reuse a cache with `--offline`. No source images are included here.

## Build and compare the two pairs

The regular checks exercise the default dispatcher and the portable path. On x86-64 with OS support for AVX2 and AVX-512F/BW, uncomment both vector lines before running the loop. The forced executables bypass feature detection. Running them on unsupported hardware can cause an illegal instruction.

```sh
declare -A revision
revision[18]=99dec268082ab72539ac7528809fb6c5a28f210c
revision[16]=29c71b7bf4847edc80acc44857af0faa1ab58794
# export KERNEL=1
# export VECTORS="native scalar sse2 avx2 avx512"
for v in 18 16; do
    p="$W/v$v"
    bash bench/reproduce.sh "$W/git" "$v" "$p" "${revision[$v]}"
    LONG_STREAM=1 bash bench/review-check.sh "$v" "$p" "$W/images" \
        "$W/check$v" "$W/confirm"
    python3 bench/compare-stream.py "$p/bin/stress-old-client" \
        "$p/parent-build" "$p/candidate-build" long
done
```

`reproduce.sh` builds the stock, proposed and hardware-disabled targets and runs CTest. The test executables use the parent headers. `review-check.sh` also links the proposed oracle against the original library, compares files and callback traces, exercises compression levels, checks guarded memory and builds synthetic examples. `LONG_STREAM=1` compares hashes of the long streams. The last command compares the actual bytes through pipes. Each long stream exceeds 4 GiB. To use a patch bundle instead of the proposed Git revision, pass the absolute path to the corresponding `libpng18.patch` or `libpng16.patch` as the fourth argument of `reproduce.sh`.

## Collect timings

Use the release builds above. Keep other CPU-intensive jobs idle. The timings include writing the PNG to a memory sink. File discovery, input decoding, pixel allocation and the verification runs are outside the timed region. The separate profiler adds timers and counters. It does not establish the main speedup.

```sh
main="$W/timing"
for v in 18 16; do
    p="$W/v$v"
    bash bench/review-time.sh "$v" "$p/bin" "$W/images" "$main" both
    bash bench/review-time.sh "$v" "$p/bin" "$W/confirm" "$W/confirmation" confirm
    bash bench/review-time.sh "$v" "$p/bin" "$W/images" "$main" controls
    bash bench/time-files.sh "$v" "$p/bin" "$W/images" "$main/raw/controls"
    CLANG=clang-19 bash bench/time-clang.sh "$v" "$p" "$W/images" "$main"
    bash bench/recheck.sh "$v" "$p/parent" "$p/parent-build" \
        "$p/candidate-build" "$W/images" "$main/raw/fallback"
done
python3 bench/summarize.py "$main"
```

Run the next block only on the x86 machine described above after a `KERNEL=1` build. Each kernel output needs its own directory. The width study compiles disposable copies that limit the allowed instruction set. Each copy must match the reference trace and report the expected vector counts.

```sh
for v in 18 16; do
    p="$W/v$v"
    bash bench/review-time.sh "$v" "$p/bin" "$W/images" "$W/kernel$v" kernels
    python3 bench/widths.py "$v" "$p/candidate" "$p/candidate-build" \
        "$p/bin/parent" "$W/images" "$W/widths$v"
    bash bench/review-time.sh "$v" "$W/widths$v" "$W/images" "$W/widths" widths
done
```

## Compare two shared libraries within one process

The same-process checks alternate call order and compare the results. The BGRA8 check needs the fourth commit as its baseline to isolate the final transform change. The decode test reads files actually produced by each writer. For the final width check, use only an AVX-512F/BW system with AVX2. Omit that command on other systems. Each series must use its own headers, generated configuration and SONAME.

```sh
for v in 18 16; do
    p="$W/v$v"
    x="$W/before-bgra$v"
    mkdir "$x"
    git -C "$W/git" archive "${revision[$v]}^" | tar -x -C "$x"
    cmake -S "$x" -B "$x/out" -DCMAKE_BUILD_TYPE=Release
    cmake --build "$x/out" -j"$JOBS"
    before="$p/parent-build"
    after="$p/candidate-build"
    paired="$main/raw/paired"
    bash bench/time-dso.sh "$v" "$p/parent" "$before" "$x/out/libpng$v.so" \
        "$after" "$W/images" "$paired"
    bash bench/time-decode.sh "$v" "$p/parent" "$before" "$after" "$p/bin" \
        "$W/images" "$paired"
    bash bench/time-classic.sh "$v" "$p/parent" "$before" "$after" \
        "$W/images" "$paired" "$p/scalar-build"
    python3 bench/time-wide.py "$v" "$p/candidate" "$after" "$W/images" "$paired"
done
python3 bench/paired-dso.py "$main"
```

## Check real 1.6 consumers

These commands use the Debian 13 x86-64 GD, Qt 6 GUI and OpenCV 4.10 development packages, GNU C++ and their installed shared libraries. The scripts check which libpng was loaded. Use only with clients linked to `libpng16.so.16`.

```sh
p="$W/v16"
bash bench/build-apps.sh "$p/parent-build" "$p/candidate-build" "$W/apps"
python3 bench/check-apps.py "$W/apps" "$W/images" "$p/parent-build" \
    "$p/candidate-build" "$W/app-output"
python3 bench/probe-apps.py "$W/apps" "$W/images" "$p/parent" \
    "$p/parent-build" "$p/candidate-build" "$W/settings.csv"
bash bench/review-time.sh 16 "$W/apps" "$W/images" "$main" apps
```

## Optional compressor study

These research builds are outside both proposed changes. Run them **only on Linux x86-64 with usable AVX-512F, AVX-512BW and AVX-512 VNNI**. The experimental compressor has no runtime fallback. Use a local Git clone of zlib containing `51b7f2abdade71cd9bb0e7a373ef2610ec6f9daf` (1.3.1) and `99623ef7097352da7993ba614161fd6a311e046e` (1.4). Use the same system 1.3.1 headers and shared library for the first experiment. All new libraries stay inside the temporary directory.

```sh
git clone --no-checkout https://github.com/madler/zlib.git "$W/zlib"
for v in 18 16; do
    bash experiment/src/prepare-system.sh "$W/zlib" "$v" "$W/v$v" "$W/native" "$W/images"
    d="$W/native/v$v/bin"
    python3 bench/check-programs.py "$d" "$W/images" filters source flags candidate
    bash bench/review-time.sh "$v" "$d" "$W/images" "$W/system" system

    bash experiment/src/prepare-next.sh "$W/zlib" "$v" "$W/v$v" "$W/lab" "$W/images"
    d="$W/lab/v$v/bin"
    python3 bench/check-programs.py "$d" "$W/images" filters flags previous candidate
    bash bench/review-time.sh "$v" "$d" "$W/images" "$W/next" lab
done
for variant in previous enhanced; do
    "$W/lab/equivalence" "$W/lab/zbase/private/lib/libz.so" \
        "$W/lab/$variant/build/libz.so" --extended
done
CLANG=clang-19 bash experiment/src/sanitize.sh "$W/native" 1.3.1
CLANG=clang-19 bash experiment/src/sanitize.sh "$W/lab" 1.4
```

The first study uses one executable for every proposed build and changes the runtime library search path for that child only. The second rebuilds libpng against zlib 1.4, keeping PIC off for all static zlib archives. Compare within each study. The [compressor notes](COMPRESSION.md) describe the variants and their limitations.

## Recompute the published statistics

This step needs only Bash, Python, NumPy, gzip, diff and coreutils. No compiler, image files or special CPU features are needed. From the same `pngwrite` directory, choose a directory that does not yet exist.

```sh
bash bench/review-stats.sh /tmp/pngwrite-recomputed
```

The [analysis script](../bench/review-stats.sh) checks all published digests, unpacks the raw CSVs and regenerates the tables with [summarize.py](../bench/summarize.py) and [paired-dso.py](../bench/paired-dso.py). It fails on a table difference. Pass a subset of suites such as `main kernel18` after the output path to limit the recomputation. The exact numerical comparison used the NumPy version in [environment.txt](environment.txt).

| Archive | Runner | Comparison |
| --- | --- | --- |
| [main](raw/main) | `both`, `controls`, `apps` and the separate shared, file and fallback checks | Parent, proposed, hardware disabled |
| [confirm](raw/confirm) | `confirm` | Second 60 files |
| [kernel18](raw/kernel18), [kernel16](raw/kernel16) | `kernels` | Isolated filters |
| [widths](raw/widths) | `widths` | Capped vector widths |
| [zlib131](raw/zlib131) | `system` | Dynamic zlib 1.3.1 study |
| [zlib14](raw/zlib14) | `lab` | Static zlib 1.4 study |

The raw records retain warm-up pass 0 for inspection. The within-process tests record the measured pairs only. The timing unit is nanoseconds, except for tables with explicit suffixes such as `_s` or `_ms`. File IDs refer to the manifest of the corresponding suite.

## Check other configurations

For ABI inspection configure both revisions with `-DCMAKE_BUILD_TYPE=RelWithDebInfo`. Compare the libraries with `abidiff --fail-no-debug-info`, `readelf -d` and sorted `nm -D --defined-only` names and versions. For symbol prefixing, build with `-DPNG_PREFIX=fastpng_`. For the sanitizer checks use a fresh build directory with Clang and `-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all` in `CMAKE_C_FLAGS`. Use a separate `-fsanitize=thread` build to test concurrent initialization and compile the stress client with matching flags. Use `ci/ci_lint.sh` and the applicable verification scripts in the corresponding library checkout to run the repository checks. See [the verification notes](VERIFY.md) for the platforms tested and the limits of the cross-builds.

For the C89 syntax comparison, run the following in the same shell with both exported build pairs. Compare the diagnostic locations and messages for the library files. The test is compiled separately with warnings treated as errors.

```sh
flags=(-std=c89 -pedantic-errors -O3 -DNDEBUG -Wall -Wextra -Wundef
       -Wconversion -Wcast-align -Wpointer-arith -Wwrite-strings
       -Wmissing-prototypes -Wstrict-prototypes -Wshadow -Wmissing-declarations)
for v in 18 16; do
    p="$W/v$v"
    cpu_flags=()
    if [[ $v == 16 ]]; then cpu_flags+=(-DPNG_INTEL_SSE_OPT=1); fi
    for cc in gcc clang-19; do
        for side in parent candidate; do
            s="$p/$side"
            cmd=("$cc" "${flags[@]}" "${cpu_flags[@]}" -I"$s" -I"$s-build" -fsyntax-only)
            "${cmd[@]}" "$s/pngwutil.c" "$s/pngwtran.c"
        done
        "${cmd[@]}" -Werror "$s/contrib/libtests/pngwritecheck.c"
    done
done
```
