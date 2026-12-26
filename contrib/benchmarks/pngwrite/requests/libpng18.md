## Summary

For `libpng18`, compute all five adaptive filter scores together and emit only the winning residuals. This reduces repeated loads and writes to trial rows. Fixed filters skip scoring. Partial masks still run in filter order and can stop when their partial sum cannot beat an earlier score.

The change preserves the first minimum, the trial-buffer swaps on each strict improvement, the wide-row overflow rule and the input to zlib. The public API, structure size, allocations, compression settings and dependencies are unchanged.

## Review order

1. `pngwritecheck` inflates IDAT and checks filter bytes and residuals against an independent predictor for all 31 nonempty masks. It passes against the unmodified writer too.
2. Portable C shares the full-mask pass and avoids redundant work on first, repeated and zero rows.
3. The same row loops use SSE2 or AArch64 NEON when available. This overlaps the NEON work in #1010. Here the common full-mask path scores all five predictors before emitting a row.
4. Supported GCC and Clang x86 builds select AVX2 from 64 bytes and AVX-512F/BW from 256 bytes, subject to CPUID, OSXSAVE and XCR0. The writer respects an explicit `PNG_TARGET_SPECIFIC_CODE` opt-out and preserves the caller-visible option value. Write-only configurations can enable target-specific code.
5. The last commit swaps red and blue in BGRA8 and uses `memcpy` to access unaligned pixels.

## Measurements

| Default writes | Parent | Proposed | Speedup (95% interval) |
| --- | ---: | ---: | ---: |
| Full 481 | 10.810 s | 8.074 s | 1.34× (1.25–1.53) |
| Screenshots, UI assets and charts (300 of 481) | 9.631 s | 7.006 s | 1.37× (1.26–1.66) |
| Held-out subset (60 of 300) | 2.203 s | 1.644 s | 1.34× (1.26–1.61) |
| Additional 60 | 4.427 s | 2.835 s | 1.56× (1.39–1.85) |

Both builds used GCC 14.2, CMake Release and Debian zlib 1.3.1 on one pinned CPU in an AMD EPYC 9V74 Linux guest. Each time is the sum of per-image medians over seven measured passes after warm-up. The classic writer includes setup, compression, memory output and teardown. The intervals resample paired source groups 10,000 times within category.

Filtering fell from 2.924 to 0.075 s in a separate profile. Compression accounted for 96% of the remaining time. The shared object's GNU `size` text column grew by 22,396 bytes. In the 481-file run, 27 files were over 5% slower. The initial 0.90× result for packed images did not recur with larger batches over 21 pairs (1.015× static, 0.997× shared). The hardware-disabled build measured 1.37× overall. GCC can also vectorize portable code. A separate Clang 19 comparison measured 1.23× on the held-out 60.

[Raw data, methodology and results](https://github.com/shahar3012/libpng/blob/bc1ea71365cbcedf5a7fd45bc62432d617ee0b2e/contrib/benchmarks/pngwrite/review/README.md) · [Verification logs](https://github.com/shahar3012/libpng/blob/bc1ea71365cbcedf5a7fd45bc62432d617ee0b2e/contrib/benchmarks/pngwrite/review/VERIFY.md) · [Reproduction](https://github.com/shahar3012/libpng/blob/bc1ea71365cbcedf5a7fd45bc62432d617ee0b2e/contrib/benchmarks/pngwrite/review/REPRODUCE.md)

## Validation

* All 481 default writes and 60 additional files matched `cd08bc1a1` byte for byte. Callback traces matched across filter changes, flushes and allocation and write failures. A separate stream exceeding 4 GiB also matched.
* 42/42 CTest cases passed locally under GCC, Clang and Clang ASan/UBSan. The exhaustive test covers all Paeth and Average byte combinations. Guard pages covered scalar, SSE2, AVX2 and AVX-512 paths. Linux exports and SONAME matched. `abidiff` found no change.
* AArch64 NEON, 32-bit x86 and big-endian PowerPC64 ran under QEMU. Windows and macOS checks were cross-builds only. Local lint and configure checks passed.
* Two parent behaviors remain. The APNG sequence left four allocations outstanding on each side (see #1011). The test allocator reclaimed them. `make dist-gzip` stopped on the missing `ANNOUNCE` path on both trees.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4
ctest --test-dir build --output-on-failure
./build/pngwritecheck --exhaustive
```

Prepared with OpenAI Codex.
