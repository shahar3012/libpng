# How the write path was checked

The reference for each change is its own unmodified parent. Each comparison holds the caller, pixels, settings, callback implementation and zlib build fixed. A freshly encoded PNG can differ from the file that supplied its pixels. The byte comparison is between the two writers.

## Review order

The [1.8 commits](logs/commits18.txt) and [1.6 commits](logs/commits16.txt) follow the same order.

1. A public-API test writes PNGs, concatenates IDAT payloads, inflates them and compares each filter byte and residual with an independent predictor.
2. The portable code scores the five predictors together on the full adaptive path, then emits the winner. A 480-byte partial sum fits in 16 bits because the maximum contribution is 128 per byte. The total still uses `size_t`. Fixed filters bypass scoring. With a subset of filters, a later score that has reached the best score cannot win.
3. SSE2 and AArch64 NEON share the row loops. The first pixel has no left neighbor. The final vector ends at the row boundary and only new lanes contribute to a partial score. The short x86 path uses bounded loads for full-mask rows of 2 through 16 bytes.
4. On supported x86 GCC and Clang builds, per-function targets add AVX2 from 64 bytes and AVX-512F/BW from 256 bytes. Dispatch requires CPUID features, OSXSAVE and the required XCR0 register state. The feature cache uses relaxed atomics only where an unsigned int is always lock-free. Register state is checked separately for each writer. The baseline build needs no global AVX flags.
5. The write-side BGRA8 transform swaps red and blue within one pixel using `memcpy` for unaligned access. It leaves alpha unchanged.

### Why the filter decision is preserved

For byte values `a` (left), `b` (above) and `c` (upper left), set `lo = min(a,b)` and `hi = max(a,b)`. Inside that interval, let `x = c - lo` and `y = hi - c`. The distances from the Paeth estimate to `hi`, `lo` and `c` are `x`, `y` and `abs(x-y)`. The high endpoint wins for `2*x <= y`, the low endpoint for `2*y <= x` and the diagonal otherwise. Equality favors an endpoint. Outside the interval, the opposite endpoint wins. The equal-endpoint case yields the same byte either way. This permits unsigned byte operations for the vector comparisons. Average always rounds down, and a residual of `0x80` contributes 128.

Strict score improvements follow None, Sub, Up, Average and Paeth in that order. The full-mask path walks those improvements even though it emits just one row, preserving the trial-buffer swaps. In particular, an identical previous row gives Up a score of zero, but None and Sub have priority on ties. On the first row, Up can be eliminated only when None is available, and Paeth only when Sub is available. The existing very-wide-row fallback still chooses the lowest enabled filter before scoring.

The [intermediate checks](logs/stages.txt) use the final public test against each stock parent, then substitute the successive `pngwutil.c` objects in front of the matching parent archive. They compare the 481 default writes at each stage, with separate hardware-disabled and full final-library runs.

## Files, callbacks and error handling

| Coverage | 1.8 | 1.6 |
| --- | --- | --- |
| Old-header client, shared libraries, 481 default and whole-image writes | [Trace](logs/verify18.txt) | [Trace](logs/verify16.txt) |
| 60 additional confirmation files | [Trace](logs/confirm18.txt) | [Trace](logs/confirm16.txt) |
| Default, −1, 1, 3, 6 on the held-out 60 | [Digests](logs/levels18.txt) | [Digests](logs/levels16.txt) |
| Levels 0, 2, 4, 5, 7, 8, 9 on the same files | [Digests](logs/levels-extra18.txt) | [Digests](logs/levels-extra16.txt) |
| 8,193 sequence cases with the candidate under Clang ASan and UBSan | [Trace](logs/asan18.txt) | [Trace](logs/asan16.txt) |
| 680,512 guarded calls per implementation and exhaustive predictors | [Results](logs/vectors18.txt) | [Results](logs/vectors16.txt) |
| Writer capped at SSE2, AVX2 or automatic dispatch | [Results](logs/widths18.txt) | [Results](logs/widths16.txt) |

The [client](../bench/pngwritebench.c) records output bytes and event boundaries, then checks both as the other writer runs. The [validator](../bench/validate.c) separately checks the default files and their reconstructed samples. The 481 default outputs total 31,009,955 bytes per version. The additional 60 total 8,074,200 bytes. A [fixture check](logs/extra.txt) covers 21 synthetic and 14 narrow images.

The [sequence client](../bench/sequences.c) exercises callback errors, injected allocation failures, flushes, changing filter masks, transformations, metadata, memory sizing and strides. The ordinary 4,097-case run includes 27 allocation failures and 160 output failures per version. The trace also agrees for the two deliberate flush-error probes. The 1.8 APNG test left four allocations totaling 7,180 bytes outstanding on both sides. The tracking allocator records and releases them after the test. This change leaves frame ownership alone.

The [additional controls](logs/controls.txt) compare the Clang 19 writer traces and the final buffered files of each GCC file run for the 60 held-out inputs.

On 1.6, GD, Qt and OpenCV each saved 300 images using the same consumer binary against each library. All 900 [file comparisons](logs/apps.txt) matched. The [setter traces](measurements/settings.csv) show that these local builds used different settings. OpenCV selected Sub, RLE and level 1. That call skips adaptive selection.

## Build and platform coverage

* [GCC, Clang and Clang ASan/UBSan](logs/final-matrix.txt) passed all 42 CTest cases on [1.8](logs/ctest18.txt) and 40 on [1.6](logs/ctest16.txt). The repository’s [lint and CMake scripts](logs/ci-cmake.txt), [configure sanitizer jobs](logs/ci-configure.txt) and [standalone Makefiles](logs/dist16-ci.txt) also passed locally.
* [Additional configurations](logs/final-features.txt) exercise prebuilt headers, prefixes, hardware off, read-only, write-only, Debug and the 1.8 target-code and APNG switches. Rows ending in a count without a test result are build checks. The integer after the series counts selected internal function names found by `nm`. The [filter-disabled](logs/check-reduced.txt) test skips with status 77. Static clients used GCC LTO and Clang `-Os -fno-builtin` on [1.8](logs/static18.txt) and [1.6](logs/static16.txt).
* A separate [C89 syntax check](logs/c89.txt) on `pngwutil.c` and `pngwtran.c` with GCC and Clang added no warnings. GCC still reports the two pre-existing sign conversions in the `PNG_PASS_COLS` and `PNG_PASS_ROWS` macros under `-Wconversion`. The new test also passed with `-Werror`.
* [Linux ABI comparison](logs/abi.txt) matched versioned symbols, SONAME, dependencies and configuration defines. `abidiff --fail-no-debug-info` found no change. The two Linux export lists contain 272 and 257 entries including version nodes.
* [Windows x86-64](logs/x86_64-windows-gnu.txt) DLL export names and ordinals and [macOS arm64](logs/aarch64-macos.txt) install names and external names matched their parent cross-builds. These used Zig with the same bundled zlib objects on each side. The Mach-O counts include those objects. Native Windows, MSVC and macOS execution were unavailable.
* The exhaustive test ran under QEMU for [AArch64 NEON](logs/aarch64.txt), [32-bit x86](logs/x86.txt) and [big-endian PowerPC64](logs/powerpc64.txt). A [dispatch probe](logs/dispatch.txt) used Nehalem, a model with XSAVE disabled, Haswell and the native CPU. Emulation results establish functional coverage only.
* The [32-bit boundary check](logs/huge-rows.txt) compared complete output for 33,554,430, 33,554,431 and 33,554,432-byte rows. [Long streams](logs/stress.txt) matched across 4,302,046,446 bytes and 1,573,161 output calls per writer. [ThreadSanitizer](logs/check-thread.txt) covered simultaneous first use with eight threads and 512 independent writes per run.
* The 1.6 source distribution contained every new file. Its [generated Makefile](logs/automake.txt) matches Automake 1.20 after removing a trailing space on the new target. On 1.8, `make dist-gzip` stops at `ANNOUNCE`. The [untouched parent and candidate](logs/dist18.txt) have the same eight missing release paths. All six added source and test files appear in the candidate distribution list.

Log excerpts use relative work directory names, omit load addresses and retain the comparison digests. See [reproduction instructions](REPRODUCE.md) and the [environment](environment.txt).
