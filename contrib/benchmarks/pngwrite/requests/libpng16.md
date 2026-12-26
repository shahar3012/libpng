## Summary

This is the `libpng16` counterpart of the 1.8 proposal. The writer loads the current, left, above and upper-left samples once to score all five adaptive filters, then computes the residuals for the winner. A fixed filter needs no score. With a partial mask, later candidates can stop once they cannot improve on the best score.

Selection still uses the first minimum in PNG filter order, including on first, repeated and zero rows. The code preserves trial-buffer ownership, the very-wide-row fallback and the exact bytes supplied to zlib. The public API, structure size, allocations, zlib settings and dependencies are unchanged.

## Review order

1. The public-API test inflates IDAT and checks each filter byte and residual across all 31 nonempty masks. It passes against the existing writer.
2. The portable implementation uses bounded partial sums and emits the winner.
3. SSE2 and AArch64 NEON share the row loops. The code uses the existing 1.6 hardware switches, including the NEON API option where configured.
4. Supported GCC and Clang x86 builds select AVX2 from 64 bytes and AVX-512F/BW from 256 bytes after CPUID, OSXSAVE and XCR0 checks. No global AVX flags are needed.
5. The last commit swaps red and blue in BGRA8 and uses `memcpy` to access unaligned pixels.

The build changes include the generated `Makefile.in` for this branch. `make dist-gzip` included the new files.

## Measurements

| Default writes | Parent | Proposed | Speedup (95% interval) |
| --- | ---: | ---: | ---: |
| Full 481 | 10.921 s | 7.993 s | 1.37× (1.27–1.59) |
| Screenshots, UI assets and charts (300 of 481) | 9.692 s | 6.918 s | 1.40× (1.28–1.72) |
| Held-out subset (60 of 300) | 2.157 s | 1.687 s | 1.28× (1.14–1.70) |
| Additional 60 | 4.104 s | 2.850 s | 1.44× (1.26–1.74) |

Both builds used GCC 14.2, CMake Release and Debian zlib 1.3.1 on one pinned CPU in an AMD EPYC 9V74 Linux guest. Each time sums per-image medians over seven measured passes after warm-up. The classic writer includes setup, compression, memory output and teardown. The intervals resample paired source groups 10,000 times within category.

Filtering fell from 2.919 to 0.073 s in a separate profile. Compression accounted for 97% of the remaining time. The shared object's GNU `size` text column grew by 22,388 bytes. In the 481-file run, 17 files were over 5% slower, including 14 PNGSuite cases. The 143-file fallback check with longer batches measured 1.03× static and 1.07× shared over 21 pairs. With hardware optimizations disabled, the proposed writer measured 1.28× against the regular parent. On the held-out set the fixed Sub control measured 0.98× with GCC. Default writes with Clang 19 measured 1.30×.

[Raw data, methodology and results](https://github.com/shahar3012/libpng/blob/bc1ea71365cbcedf5a7fd45bc62432d617ee0b2e/contrib/benchmarks/pngwrite/review/README.md) · [Verification logs](https://github.com/shahar3012/libpng/blob/bc1ea71365cbcedf5a7fd45bc62432d617ee0b2e/contrib/benchmarks/pngwrite/review/VERIFY.md) · [Reproduction](https://github.com/shahar3012/libpng/blob/bc1ea71365cbcedf5a7fd45bc62432d617ee0b2e/contrib/benchmarks/pngwrite/review/REPRODUCE.md)

## Validation

* All 481 default writes and 60 additional files matched `ee7100989` byte for byte. The same GD, Qt and OpenCV binaries produced 900 matching pairs of files. Separate checks cover callback traces, filter changes, flushes, allocation and write failures, and output exceeding 4 GiB.
* 40/40 CTest cases passed locally under GCC, Clang and Clang ASan/UBSan. The exhaustive test covers all Paeth and Average byte combinations. Guard pages covered scalar, SSE2, AVX2 and AVX-512 paths. Linux exports and SONAME matched. `abidiff` found no change.
* AArch64 NEON, 32-bit x86 and big-endian PowerPC64 ran under QEMU. Windows and macOS checks were cross-builds only. Local lint and configure checks passed.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4
ctest --test-dir build --output-on-failure
./build/pngwritecheck --exhaustive
```

Prepared with OpenAI Codex.
