# Exact PNG write filters on libpng 1.8 and 1.6

[Upstream 1.8 PR #1048](https://github.com/pnggroup/libpng/pull/1048) · [Upstream 1.6 PR #1047](https://github.com/pnggroup/libpng/pull/1047) · [Verified Git trees](../requests/tree-checks.txt) · [Follow-up tests and measurements](../extras/README.md)

The proposed changes reduced time spent writing 481 PNGs by **25.3% on 1.8** and **26.8% on 1.6** on one Linux x86-64 guest. Each version produced exactly the same 31,009,955 bytes as its own parent with the same pixels, calls and system zlib. The aggregate speedups were **1.34× and 1.37×**. Complete writes fell short of 10×.

| Series | Changes to review | Commits | Test log |
| --- | --- | --- | --- |
| 1.8 | [cd08bc1a1 → 99dec2680](https://github.com/shahar3012/libpng/compare/cd08bc1a156bbea2a981977936c7405d985a06f6...99dec268082ab72539ac7528809fb6c5a28f210c) | [Five steps](logs/commits18.txt) | [42/42](logs/ctest18.txt) |
| 1.6 | [ee7100989 → 29c71b7bf](https://github.com/shahar3012/libpng/compare/ee7100989ae8d66b35ba400ee489d9cfb8d72dc2...29c71b7bf4847edc80acc44857af0faa1ab58794) | [Five steps](logs/commits16.txt) | [40/40](logs/ctest16.txt) |

The writer can compute the five PNG filter scores together and generate only the winning residuals. It retains the first filter on ties and keeps the same trial-buffer ownership. It also avoids scoring fixed filters and skips unnecessary work on first, repeated and zero rows. The vector loops use SSE2, AVX2, AVX-512BW or AArch64 NEON where available. An independent final change swaps red and blue a pixel at a time for BGRA8.

* [Correctness, numerical bounds and compatibility](VERIFY.md) includes the test matrix, byte comparisons, ABI checks and limitations.
* [Reproduce the tests or recompute only the tables](REPRODUCE.md) from the [archived passes](raw) and [checksums](sha256sums.txt).
* [The compressor study](COMPRESSION.md) uses separate experimental libraries. Both proposed revisions continue to call the existing zlib.

## Default writes to memory

Each entry is the sum of per-file median times over seven measured passes. Parent time divided by proposed time gives the ratio. Higher is faster. The intervals are 95% paired bootstrap estimates for variation in the image mix.

| Images | 1.8 parent → proposed | 1.8 ratio (95%) | 1.6 parent → proposed | 1.6 ratio (95%) |
| --- | ---: | ---: | ---: | ---: |
| Held-out 60 | 2.203 → 1.644 s | 1.34× (1.26–1.61) | 2.157 → 1.687 s | 1.28× (1.14–1.70) |
| All 300 primary | 9.631 → 7.006 s | 1.37× (1.26–1.66) | 9.692 → 6.918 s | 1.40× (1.28–1.72) |
| Additional 181 | 1.179 → 1.068 s | 1.10× (1.02–1.21) | 1.230 → 1.075 s | 1.14× (1.08–1.23) |
| **Full 481** | 10.810 → 8.074 s | 1.34× (1.25–1.53) | 10.921 → 7.993 s | 1.37× (1.27–1.59) |
| Confirmation 60 | 4.427 → 2.835 s | 1.56× (1.39–1.85) | 4.104 → 2.850 s | 1.44× (1.26–1.74) |

The held-out files are part of the 300 primary images. The full 481 include the 300 and 181 additional images. The confirmation set is separate. Both 60-image sets also appeared in the earlier report, so these are repeat measurements of fixed splits. These workloads do not represent traffic for a particular application.

| Category | Count | 1.8 ratio | 1.6 ratio |
| --- | ---: | ---: | ---: |
| Screenshots | 100 | 1.32× | 1.35× |
| User interface assets | 100 | 1.37× | 1.37× |
| Charts | 100 | 1.88× | 1.90× |
| Photos and textures | 30 | 1.05× | 1.12× |
| Scans | 7 | 1.17× | 1.08× |
| PNGSuite | 144 | 1.95× | 2.01× |

For the 300 screenshots, UI assets and charts, 10× would mean a total of at most 0.963 s on 1.8 and 0.969 s on 1.6. The proposed writer took 7.006 s and 6.918 s. In the corresponding [profiles](measurements/main/profile.csv), zlib alone took 6.668 s and 6.571 s. The [separate compression experiment](COMPRESSION.md) reached 2.42× on this group in both series. These comparisons include all 300 files at the same default settings.

The [full table](measurements/main/default.csv) includes absolute times, intervals, throughput, p95 latency, geometric means and regression counts. [Per-image medians](measurements/main/per-image.csv) retain all cases. [Confirmation measurements](measurements/confirm/default.csv) use the extra 60 files.

| Metric over the 481 | 1.8 parent → proposed | 1.6 parent → proposed |
| --- | ---: | ---: |
| Throughput, megapixels/s | 16.24 → 21.75 | 16.08 → 21.97 |
| Median latency, ms | 5.31 → 3.48 | 5.11 → 3.38 |
| 95th percentile latency, ms | 71.80 → 50.77 | 74.49 → 48.06 |
| Geometric mean of speedups | 1.50× | 1.52× |
| 95th percentile of proposed time divided by parent time | 1.063 | 1.014 |
| Files more than 5% slower | 27 | 17 |

### Slower files and fallback paths

On 1.8, 20 of the 27 slower files came from PNGSuite. On 1.6 it was 14 of 17. Neither held-out group had a file over the 5% threshold. The 27 and 17 files account for 23.47 ms and 3.94 ms of additional time respectively. On 1.8, image 324 alone accounts for 13.79 ms. The initial 1.8 packed group took 21.41 ms versus 19.30 ms total (0.90×) and the palette group took 30.37 ms versus 29.05 ms (0.96×). These groups overlap. Many writes skip adaptive scoring. On 1.6 those groups measured 1.06× and 1.05×.

A second run increased the batch size up to 1,024 writes per sample, shuffled the same selection for each pair and used 21 measured pairs per build. The 143 inputs include packed, palette, interlaced or tiny images. The [control table](measurements/main/controls.csv) lists every subgroup.

| Fallback group | 1.8 static | 1.8 shared | 1.6 static | 1.6 shared |
| --- | ---: | ---: | ---: | ---: |
| All 143 | 1.03× | 1.04× | 1.03× | 1.07× |
| No explicit vector row | 1.01× | 1.02× | 1.00× | 1.05× |
| Packed | 1.01× | 1.00× | 1.01× | 1.07× |
| Palette | 1.01× | 1.02× | 1.00× | 1.05× |
| Interlaced | 1.18× | 1.17× | 1.20× | 1.25× |
| At most 1,024 pixels | 1.19× | 1.19× | 1.17× | 1.21× |

The initial slowdown did not recur at the group level. For packed images on 1.8, the longer run measured 1.015× static and 0.997× shared. Their intervals span 1.0. The 87 images with no explicit vector row measured 1.009× static and 1.019× shared on 1.8, and 1.002× static and 1.051× shared on 1.6. These totals can hide individual regressions. Small differences on fallback paths should be treated cautiously.

## What changed inside the writer

[Stage timings](measurements/main/profile.csv) come from separate instrumented builds. The percentages use the elapsed time of those builds. The compression timer covers deflate, initialization, reset and teardown. Each stage is aggregated separately, so the measured components need not add up to the uninstrumented totals.

| Metric over 481 files | 1.8 parent → proposed | 1.6 parent → proposed |
| --- | ---: | ---: |
| Filtering, s | 2.924 → 0.075 | 2.919 → 0.073 |
| Filtering share | 26.8% → 0.9% | 26.8% → 0.9% |
| Compression calls, s | 7.699 → 7.678 | 7.687 → 7.569 |
| Compression share | 70.6% → 96.2% | 70.7% → 96.6% |
| Median time to first IDAT, ms | 3.49 → 2.01 | 3.37 → 2.02 |
| p95 time to first IDAT, ms | 14.54 → 7.51 | 13.75 → 7.31 |
| Largest tracked live allocation total, bytes | 320,012 → 320,012 | 319,964 → 319,964 |
| Maximum allocation count | 13 → 13 | 13 → 13 |

Across these writes the allocation counts and peak tracked bytes matched per file. The counts cover the writer’s allocation hooks and exclude the input, sink and stack. With the time spent inside those calls held fixed, even removing every other cost in the parent profiles would cap the speedups at about 1.42× and 1.41× respectively. Keeping the other proposed costs fixed would leave 0.788 s and 0.817 s for compression at a 10× overall target. The measured compression stages would have to run about 9.74× and 9.26× faster. These are estimates from the instrumented runs.

### Vector width

A hardware-disabled build of the proposed code measured 1.37× on 1.8 and 1.28× on 1.6 relative to the regular parents. The 1.8 result was slightly faster than its automatic build on the full corpus. GCC can vectorize the portable C code itself. These builds also have different layouts, so subtracting those results does not isolate the value of the intrinsics.

The [width experiment](measurements/widths/widths.csv) uses one disposable writer with runtime ceilings and the same 60 held-out files. For the automatic version, [the 1.8 trace](logs/widths18.txt) and [the 1.6 trace](logs/widths16.txt) show how many rows took each path. All compared outputs and traces matched the original writers.

| Within the proposed writer | 1.8 ratio (95%) | 1.6 ratio (95%) |
| --- | ---: | ---: |
| AVX2 cap vs SSE2 cap | 1.08× (1.07–1.12) | 1.07× (1.03–1.09) |
| Automatic vs SSE2 cap | 1.07× (1.05–1.10) | 1.02× (0.97–1.05) |
| Automatic vs AVX2 cap | 0.99× (0.96–1.00) | 0.96× (0.94–0.97) |

Automatic dispatch finished a little behind the AVX2 cap in the separate-process run, even though the AVX-512 kernels were faster in isolation. A [follow-up](../bench/time-wide.py) alternated the two caps in the same executable on the same pixels for 16 measured pairs per image. It verified the CPU ceilings and compared the resulting files. The [wall / CPU ratios](measurements/main/paired-dso.csv) were 0.993× / 0.997× on 1.8 and 1.001× / 1.007× on 1.6. The results do not establish a universal preference between AVX2 and AVX-512 for a complete encode.

The [1.8](measurements/kernel18/kernels-ns-per-byte.csv) and [1.6](measurements/kernel16/kernels-ns-per-byte.csv) filter-only microbenchmarks time repeated calls on groups of 16 neighboring row pairs. The full mask, RGB8 and RGBA8, and seven patterns are used. In the 512–65,536 byte range, the median across 175 cases went from 4.889 to 0.100 ns/byte on 1.8 and from 5.418 to 0.101 ns/byte on 1.6. These roughly 49× and 54× ratios exclude zlib, checksums, file construction and I/O. They apply only to the isolated filter stage.

The [shared-object sizes](measurements/elf-size.csv) show that the GNU `size` text column grows by 22,396 bytes on 1.8 and 22,388 on 1.6. It includes read-only data. No additional image or row buffer is allocated. The [verification notes](VERIFY.md) explain how the checks cover very wide and very short rows.

## Other calling patterns

The [same-process comparison](measurements/main/paired-dso.csv) loads two shared libraries into one process and alternates which runs first for each image. Output is compared before recording times. Each of the following uses 15 measured pairs. The first number is elapsed time speedup and the second uses CPU time.

| Calling pattern | 1.8 wall / CPU | 1.6 wall / CPU |
| --- | ---: | ---: |
| Default writes, 60 held out | 1.26× / 1.25× | 1.29× / 1.30× |
| Automatic vs hardware disabled, same 60 | 1.04× / 1.03× | 1.04× / 1.04× |
| RGBA decoding of resulting PNGs, same 60 | 0.99× / 0.98× | 1.01× / 1.01× |
| BGRA8 change alone, 31 validation files | 1.08× / 1.08× | 1.13× / 1.13× |

The BGRA8 test fixes Sub and level 1 and compares the fourth and fifth commits. This isolates the transform. The default and decode checks compare the unmodified parent to the final revision. [Per-file results](measurements/main/paired-by-file.csv) include five additional scans measured with 41 pairs.

In a separate [control run](measurements/main/controls.csv), the parent and proposed writers received the same calls on the held-out 60. The first four rows vary one argument. The final row changes the compiler on both sides. All reported ratios include compression.

| Setting or API | 1.8 ratio (95%) | 1.6 ratio (95%) |
| --- | ---: | ---: |
| Level 0 | 5.03× (4.42–5.62) | 4.91× (4.40–5.31) |
| Level 1 | 2.25× (2.07–2.66) | 2.27× (2.06–2.65) |
| Fixed Sub | 1.00× (0.96–1.01) | 0.98× (0.96–0.99) |
| Fixed Paeth | 1.01× (0.98–1.10) | 1.05× (1.02–1.13) |
| Simplified memory API | 1.25× (1.15–1.56) | 1.38× (1.29–1.69) |
| Whole-image API | 1.29× (1.19–1.62) | 1.34× (1.22–1.70) |
| Flush every 13 rows | 1.28× (1.18–1.59) | 1.29× (1.21–1.57) |
| BGR, Sub, level 1 | 1.01× (0.97–1.07) | 1.20× (1.16–1.25) |
| Buffered file writes | 1.34× (1.22–1.72) | 1.24× (1.13–1.62) |
| Default memory writes, Clang 19 | 1.23× (1.11–1.65) | 1.30× (1.18–1.75) |

Existing 1.6 clients encoded the held-out set through GD at 1.38×, Qt at 1.35× and OpenCV at 1.01×. The [setter traces](measurements/settings.csv) show how application defaults differ. This OpenCV build uses fixed Sub with RLE and level 1. The [file check](logs/apps.txt) compared 300 outputs for each client. All 900 pairs matched.

With level 0, filtering accounts for much more of the total. The same adaptive calls finished about five times faster in each series. At level 1 the ratios were 2.25× and 2.27×. Fixed Sub skips filter selection and measured 1.00× and 0.98×. Each comparison keeps the requested setting on both sides. No preset or default changed.

## Measurement method and scope

* **Host and build.** One logical CPU on a Linux x86-64 AMD EPYC 9V74 KVM guest. GCC 14.2 unless specified, CMake Release, `-O3 -DNDEBUG`, static libpng with the same dynamic Debian zlib 1.3.1 on both sides. No global AVX flags. Host frequency policy, physical-core contention and temperatures were not exposed. See the [environment record](environment.txt).
* **Timed work.** The [client](../bench/pngwritebench.c) decodes inputs once per process. It times creation, settings, row writes, compression, copying to a preallocated output buffer and cleanup. Interlaced inputs use `png_write_image`. Input decoding and sink allocation are outside the timed interval. The basic client batches small images up to 32 times. The file-output check includes `fopen`, `fwrite` and `fclose` with a warm filesystem cache and no `fsync`.
* **Order.** [Paired passes](../bench/paired.py) use identical file order within each pass and shuffle with seed 20261226 between passes. A warm-up precedes seven measured repetitions with alternating order. Runs with three or more implementations rotate the first entry after each pair. The profiler and longer fallback and shared-object checks run separately.
* **Uncertainty.** [Statistics](../bench/summarize.py) use 10,000 paired resamples of source or template groups within category (291 groups for the full corpus). They describe workload variation on this run. Scheduler noise, CPU frequency changes and changes in code alignment can move small differences in either direction. There are no native ARM or Windows timings.
* **Scope.** Byte identity refers to fresh outputs from a same-series parent and proposed writer, holding zlib, inputs, settings and call sequence fixed. Tests include callback boundaries and error cases. They are finite. There is no guarantee across different compressor versions, settings or caller-provided padding bits.

The [earlier report](../RESULTS.md) covers other commits and runs. Compare each proposed revision to its own paired parent. The [reference comparison](../reference/README.md) and alternative compressor settings remain independent of these results.
