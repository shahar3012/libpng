# Direct comparison with the earlier writer

The [main measurements](../../review/README.md) compare both proposed writers to unmodified libpng. This additional experiment compares each proposal to the earlier optimized fork. Both sides were exported from Git and rebuilt with GCC, the same flags and system zlib 1.3.1 on the same CPU. The client used the original headers. Only the regular build was timed with an explicit compression level of 1.

| Series | Earlier revision | Current proposal |
| --- | --- | --- |
| 1.8 | `c852d3f37dda2397da6008c265d0bea72d54b1f3` | `99dec268082ab72539ac7528809fb6c5a28f210c` |
| 1.6 | `4ebb5092f4a18712eb064f4c7e7a26e7125bcf64` | `29c71b7bf4847edc80acc44857af0faa1ab58794` |

| Setting on the held-out 60 | 1.8 earlier → current | Ratio (95%) | 1.6 earlier → current | Ratio (95%) |
| --- | ---: | ---: | ---: | ---: |
| [Automatic dispatch](auto/default.csv) | 1.671 → 1.776 s | 0.941× (0.927–0.991) | 1.667 → 1.695 s | 0.984× (0.965–1.017) |
| [Hardware optimizations off](portable/default.csv) | 2.347 → 1.855 s | 1.265× (1.201–1.468) | 2.066 → 1.780 s | 1.161× (1.124–1.305) |
| [Automatic dispatch with level 1](level1/default.csv) | 0.422 → 0.429 s | 0.985× (0.947–1.024) | 0.382 → 0.375 s | 1.019× (0.957–1.055) |

The clearest improvement over the earlier fork is in builds with hardware optimizations disabled. The current code took 20.9% less time on 1.8 and 13.8% less on 1.6 in that comparison. With automatic dispatch the earlier build finished first in this run. The current revision took 6.3% more time on 1.8 and 1.7% more on 1.6. Both intervals for level 1 include parity. The default improvements over upstream include work already present in the earlier fork.

Each variant passed a [reference output and event comparison](check.txt). Seven timed passes followed one warm-up with alternating order. Intervals use 10,000 paired resamples of source groups within category. As in the main study, these intervals cover the image mix. They do not bound variability across machines or runs.

After fetching the Git objects and images as described in the [reproduction instructions](../../review/REPRODUCE.md), run this from the benchmark directory.

```sh
bash extras/previous/previous.sh "$PWD" "$W/git" "$W/images" "$W/previous"
```

## Alternating shared libraries

This follow-up repeats the automatic comparison with the earlier optimized fork using shared libraries. Both are loaded into one process. The [same client](../../bench/same-process.c) alternates them, checks the bytes outside the timed interval and measures both elapsed and thread CPU time over 15 pairs per image.

| Series | Clock | Earlier | Proposed | Speedup |
| --- | --- | ---: | ---: | ---: |
| 1.8 | wall | 1.8368 s | 1.8215 s | 1.008× |
| 1.8 | cpu | 1.8285 s | 1.8210 s | 1.004× |
| 1.6 | wall | 1.6990 s | 1.7078 s | 0.995× |
| 1.6 | cpu | 1.6901 s | 1.7034 s | 0.992× |

On the automatic path, thread CPU time measured 1.004× on 1.8 and 0.992× on 1.6. The static and shared results differ, so they give little support for a general speedup over the earlier fork with automatic dispatch. The larger advantage on builds without explicit hardware optimizations came from the separate portable comparison above.

One image, `091.png`, accounted for 79.15 of the 105.32 ms extra time in the 1.8 static run and 17.27 of 27.96 ms in the 1.6 run. It is a 2,391 × 1,545 RGB screenshot. Its CPU ratios in this follow-up were 1.007× on 1.8 and 0.961× on 1.6. In the [separate instrumented comparison with upstream](../../review/raw/main), zlib consumed about 99% of the measured time for that image with the proposed writers. All aggregates retain this image. Different code layout, linkage and timing order can move individual results.

See [aggregates](shared/paired-dso.csv), [per-file results](shared/paired-by-file.csv) and raw passes for [1.8](shared/classic18.csv.gz) and [1.6](shared/classic16.csv.gz). After the earlier static runs, use the same directory for the shared builds.

```sh
bash extras/previous/shared/previous-shared.sh "$PWD" "$W/images" "$W/previous"
```
