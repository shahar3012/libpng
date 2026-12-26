# Testing the PNG writer

[Upstream 1.8 PR #1048](https://github.com/pnggroup/libpng/pull/1048) · [Upstream 1.6 PR #1047](https://github.com/pnggroup/libpng/pull/1047) · [Verified Git trees](requests/tree-checks.txt) · [Follow-up tests and measurements](extras/README.md)

The [current review](review/README.md) covers the proposed [1.8](https://github.com/shahar3012/libpng/tree/99dec268082ab72539ac7528809fb6c5a28f210c) and [1.6](https://github.com/shahar3012/libpng/tree/29c71b7bf4847edc80acc44857af0faa1ab58794) write filters. See the [compatibility checks](review/VERIFY.md), [raw timing data](review/raw), [reproduction steps](review/REPRODUCE.md) and [separate compressor experiment](review/COMPRESSION.md).

## Earlier measurements

The rest of this page documents the previous revisions. Their measurements use different executables and timing runs.

This directory contains external Linux tools for the [1.8](https://github.com/shahar3012/libpng/tree/optimize-libpng18) and [1.6](https://github.com/shahar3012/libpng/tree/optimize-libpng16) write optimizations. There are no changes to the normal library build in this benchmark commit. The library branches each have their own `pngwritecheck` regression test.

* [Read the measurements and limitations](RESULTS.md) for both series.
* [Use the 1.6.59 release port](https://github.com/shahar3012/libpng/tree/optimize-libpng-1.6.59) for the pinned release baseline.
* [Build and reproduce the tests](REPRODUCE.md) using fresh source trees and the same compression library on each side.
* [Recover the 481 source images](manifest.csv) from their Git objects. The [confirmation set](confirmation/manifest.csv) contains 60 additional images. The manifests identify sources and digests, without distributing the images.
* [Explore compression separately](experiment/README.md) with an isolated zlib 1.4 experiment on compatible AVX-512 VNNI hardware. The library branches have no dependency on this experiment.
* [Check LastPNG separately](reference/README.md) using the same filtered bytes or the same decoded samples. The Rust comparison runs outside libpng.

## Implementation revisions

| Series | Stock | Exact scalar | Vector filters | BGRA8 | Short rows |
| --- | --- | --- | --- | --- | --- |
| 1.8 | `cd08bc1a1` | `db96530b4` | `91e95bef9` | `8031dd35a` | `c852d3f37` |
| 1.6 | `ee7100989` | `2c580acf5` | `33fa3aa62` | `5f1693c0f` | `4ebb5092f` |

## What the tests measure

The reference input for each run is a decoded native sample buffer. A classic save rebuilds IHDR, PLTE and tRNS as applicable. Metadata and transform combinations run in a separate sequence client. Equivalent output means a byte comparison against the parent writer with the same input and settings. Re-encoding an original PNG can change its bytes.

`verify.py` uses clients linked against each parent to compare the same public calls, PNG files and callback traces across shared libraries. `validate.c` independently checks the PNG chunks, inflates the image stream and reverses each filter, including Adam7. `guard.c` uses inaccessible pages on either side of tightly bounded rows. The normal library contains no benchmarking hooks.

`paired.py` discards no inputs. Pass zero warms up both builds. `summarize.py` checks the paired records and computes speedup as the ratio of summed per-file medians. The confidence interval resamples intact source or template groups within each category with 10,000 paired replicates. Run different timing commands sequentially.

Use trusted inputs for these tools. The external benchmark code uses the libpng license. See the zlib notice for the private compression experiment.
