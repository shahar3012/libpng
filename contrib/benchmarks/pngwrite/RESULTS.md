# Byte-preserving writer measurements

On a Linux x86-64 AMD EPYC 9V74 guest, the optimized writers saved **34.2% of the original write time for 1.8** and **26.5% for 1.6** over 481 images. Complete default writes fell short of the 10× goal. The remaining time was dominated by compression.

These measurements compare [libpng 1.8 at c852d3f37](https://github.com/shahar3012/libpng/compare/cd08bc1a156bbea2a981977936c7405d985a06f6...c852d3f37dda2397da6008c265d0bea72d54b1f3) and [1.6 at 4ebb5092f](https://github.com/shahar3012/libpng/compare/ee7100989ae8d66b35ba400ee489d9cfb8d72dc2...4ebb5092f4a18712eb064f4c7e7a26e7125bcf64) with their own original parents. Both branches use the existing zlib and preserve its settings. There is no new mandatory dependency.

## Complete memory writes

| Corpus | 1.8 parent → optimized | Ratio with 95% interval | 1.6 parent → optimized | Ratio with 95% interval |
| --- | ---: | ---: | ---: | ---: |
| Held-out 60 | 2.243 → 1.652 s | 1.36× (1.19–1.85) | 2.179 → 1.700 s | 1.28× (1.18–1.67) |
| Screenshots, UI and charts, 300 | 10.583 → 6.789 s | 1.56× (1.43–1.91) | 9.727 → 7.006 s | 1.39× (1.27–1.70) |
| Full 481 | 11.881 → 7.819 s | **1.52×** (1.41–1.75) | 10.924 → 8.034 s | **1.36×** (1.27–1.57) |
| Independent confirmation 60 | 4.577 → 3.241 s | 1.41× (1.23–1.72) | 5.458 → 3.701 s | 1.47× (1.30–1.76) |

The 300 include the held-out 60. The 481 add 144 PNGSuite files, 30 photographs or textures and seven scans. The confirmation inputs are separate. The 481 produced 31,009,955 output bytes on each side of each comparison. All PNG bytes matched the original writer when given identical inputs, calls and compressor builds. The comparison uses newly encoded files on both sides. Input metadata combinations and failure behavior were tested separately.

The chart subset improved by 2.13× and 1.88×. For palette images the aggregate ratios were 1.04× and 0.96×. Across the 481, 12 and 21 files respectively were over 5% slower. Small files, fallback settings and one-pixel-wide images can regress. These measurements cannot establish a speedup on every workload.

[Aggregate statistics](measurements/default.csv) · [Per-file medians](measurements/per-image.csv) · [Independent confirmation](measurements/confirmation.csv)

## Filter width and compression

For isolated 1.8 filters on rows from 512 through 65,536 bytes, the median of 175 per-case medians was 4.953 ns per byte originally, 0.302 for SSE2, 0.127 for AVX2 and 0.101 for AVX-512BW. A separate instrumented comparison of the vector-filter commit on 481 images attributed about 96.6% of the resulting writer time to zlib. Replaying just the held-out filtered inputs through system zlib took 1.700 s. A 10× complete write would have to finish within 0.224 s for 1.8 or 0.218 s for 1.6.

[Isolated filter timings](measurements/kernels-ns-per-byte.csv)

### Do wider instructions improve the complete write?

This check used one test executable per branch with three limits on the detected CPU features. The operating system checks and normal dispatch thresholds stayed in place. Each of the 60 held-out files matched its parent, including the recorded callback trace. With full dispatch 27,605 rows used AVX-512, 121 used AVX2 and 422 took the scalar path or bypassed filtering. With the SSE2 and AVX2 limits, 27,726 rows used the respective width.

| Complete write, same settings | 1.8 first run | 1.8 repeat | 1.6 first run | 1.6 repeat |
| --- | ---: | ---: | ---: | ---: |
| AVX2 relative to SSE2 | 1.028× | 1.013× | 0.973× | 1.025× |
| Automatic relative to SSE2 | 0.976× | 1.038× | 0.969× | 1.044× |
| Automatic relative to AVX2 | 0.949× | 1.025× | 0.996× | 1.018× |

A value below 1 means the first named implementation was slower. Each run used a warm-up and eight paired passes, rotating and reversing the order so that each implementation appeared twice in every position. The repeat changed the order of the implementations and the file shuffle seed. The differences between vector widths on complete writes were small compared with the change from the original writer. The isolated AVX-512 gain does not establish a consistent advantage for complete writes on this host.

[First run](measurements/widths.csv) · [Repeat](measurements/widths-repeat.csv) · [First run against the original writer](measurements/widths-vs-parent.csv) · [Repeat against the original writer](measurements/widths-repeat-vs-parent.csv)

## Application and configuration checks

| Held-out control | 1.8 | 1.6 |
| --- | ---: | ---: |
| Whole-image API | 1.37× | 1.36× |
| Simplified memory write | 1.36× | 1.38× |
| Simplified FAST | 1.00× | 1.01× |
| Explicit level 1 with adaptive filtering | 2.62× | 2.67× |
| Explicit level 3 with adaptive filtering | 2.16× | 2.01× |
| Explicit level 6 with adaptive filtering | 1.34× | 1.40× |
| None filter only | 0.97× | 0.97× |
| Flush every 13 rows | 1.36× | 1.38× |
| Unmodified zlib 1.4 on both sides | 1.22× | 1.29× |
| Unmodified zlib-ng 2.3.3 on both sides | 1.85× | 1.83× |

Each of GD 2.3.3, Qt 6.8.2 and OpenCV 4.10 saved the 300 primary images through both 1.6 libraries, with identical output in all 900 comparisons. Timed saves on the 60 held-out images improved by 1.27× in GD and 1.40× in Qt. OpenCV measured 0.994×. It requested Sub, level 1 and RLE, skipping adaptive selection. The separate [release-specific 1.6.59 port](https://github.com/shahar3012/libpng/tree/optimize-libpng-1.6.59) measured 1.38× against the unmodified release.

The [settings table](measurements/controls.csv) also includes distinct default and explicit level −1 calls. Each ratio uses the same compressor on both sides. Changing the compressor or preset can change the bytes. The fallback rows of this table are earlier 21-pass measurements of the filter-only stage.

## External experiments

The [optional zlib 1.4 experiment](experiment/README.md) in this benchmark tree adds wide match comparisons, VNNI checksums and two dictionary search optimizations. Matched static builds measured 2.53× and 2.17× on the held-out images against the respective original libpng and original zlib 1.4. The [matched table](measurements/matched.csv) includes a separate compiler-flags control. The experimental compressor requires AVX-512F, BW and VNNI throughout. It has no CPU fallback. It is outside the normal builds.

The [separate LastPNG comparison](reference/README.md) found no byte matches across [1,020 standalone streams](measurements/lastpng-compressor.csv) or [360 complete files](measurements/lastpng-whole.csv). The Fast preset preserved visible colors, but changed 26 of 60 headers and the RGB channels of 18,660 transparent pixels. Both preservation settings together still changed 25 headers. The library branches use exact selection and retain zlib.

## Scope and reproducibility

The host ran Debian 13 under KVM with GCC 14.2, CMake 3.31.6, `-O3 -DNDEBUG` and system zlib 1.3.1. One logical CPU handled each encode. Main timings ran sequentially with warm-up and seven alternating paired passes, shuffling files with seed 20261226 for the final corpus runs. Some verification ran on other cores. Supplemental explicit-setting controls overlapped on two separate CPUs. There was no control over guest frequency or thermal conditions.

Each case starts from identical decoded samples, includes writer construction, output copies and destruction, and excludes input decoding and sink preallocation. Throughput ratios divide sums of per-file medians. Paired intervals resample whole source or template groups within categories 10,000 times. They reflect the sampled image mix on one host. The 4,079-image Apple comparison was not reproduced.

Linux CTest passed 42/42 and 40/40 under GCC, Clang and Clang ASan plus UBSan. Old-header clients, independent filter reversal, protected memory boundaries, thread races, streams over 4 GiB, ABI checks and CPU fallback tests were also exercised. A three-frame 1.8 APNG test left four allocations totaling 7,180 bytes in the tracking allocator on both sides. Two deliberate flush probes produced matching errors. Those parent behaviors remain unchanged. Emulation and cross-build checks provide no native performance evidence for other architectures.

[Reproduction instructions](REPRODUCE.md) · [Input manifest](manifest.csv) · [Confirmation inputs](confirmation/manifest.csv)
