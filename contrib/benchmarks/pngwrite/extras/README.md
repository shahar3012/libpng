# Follow-up tests of the libpng writers

The [main study](../review/README.md) compares the two proposed writers to their respective unmodified upstream versions. The following tests check where the gains come from and how results change with other builds. None of the benchmark code, temporary libraries or compiler profiles is part of the two libpng proposals.

| Question | Evidence |
| --- | --- |
| How much changed since the earlier optimized fork? | [Static and alternating shared-library comparisons](previous/README.md) |
| Does the initial fixed Sub slowdown repeat? | [Matched elapsed and thread CPU times](fixed-sub/README.md) |
| Do the instrumented sequences still agree? | [MemorySanitizer with both libraries included](memory/README.md) |
| Do the Windows DLL exports match? | [ARM64 and x86-64 cross-builds](windows/README.md) |
| How big are the stack frames? | [Compiler estimates for the changed files](stack/README.md) |
| Does profile feedback improve complete writes? | [GCC profile-guided experiment](#profile-guided-builds-on-a-separate-image-split) |

To reproduce the summary tables from the saved timings, run `bash extras/recompute.sh /tmp/pngwrite-extra-stats` from the benchmark directory with a new destination. [The script](recompute.sh) verifies the [digests](sha256sums.txt) first. Use the same Python and NumPy versions as the [main analysis](../review/environment.txt).

## Profile-guided builds on a separate image split

This follow-up checks whether GCC can improve complete writes after the libpng and optional zlib changes. It uses only the 180 training files to generate profiles. Timing uses the 60 held-out files from the fixed manifest. Each executable uses the original caller and the same default PNG settings.

Profile feedback did not improve the combined build. On the held-out 60 the profile-guided pair took 9.6% longer on 1.8 and 19.1% longer on 1.6 than the same source changes without profiles. Profiling only the proposed writer with Debian zlib took 3.2% longer on 1.8 and was within 0.1% on 1.6. The proposals keep the ordinary release flags. Baseline times in this run were higher than those in the main study, so compare alternatives within this run.

### Results

| Compiled libraries | 1.8 time | 1.8 ratio (95%) | 1.6 time | 1.6 ratio (95%) |
| --- | ---: | ---: | ---: | ---: |
| Original writer with system zlib | 2.723 s | 1.00× | 2.470 s | 1.00× |
| Proposed writer with system zlib | 1.769 s | 1.54× (1.47–1.79) | 1.699 s | 1.45× (1.40–1.68) |
| Profile-guided writer with system zlib | 1.825 s | 1.49× (1.43–1.73) | 1.698 s | 1.45× (1.39–1.68) |
| Original writer and unmodified zlib source, both profiled | 3.052 s | 0.89× (0.84–1.03) | 2.740 s | 0.90× (0.85–1.06) |
| Proposed writer and unmodified zlib source, both profiled | 2.464 s | 1.10× (0.98–1.59) | 2.042 s | 1.21× (1.08–1.73) |
| Both sets of source changes without profiles | 1.086 s | 2.51× (2.30–3.53) | 0.998 s | 2.47× (2.28–3.44) |
| Both sets of source changes with profiles | 1.191 s | 2.29× (2.12–3.18) | 1.189 s | 2.08× (1.89–3.06) |

Each ratio divides the time of the original libpng and Debian zlib 1.3.1 by that of the indicated build. Timings use the same host, memory sink and method as the [main comparison](../review/README.md). The separate run, smaller sample and compiler choices can change the ratio. The [aggregates](measurements/default.csv) and raw passes include the exact alternatives.

* `filters` uses the proposed writer with the original system zlib.
* `writer_pgo` uses a profile-guided build of that writer, still with system zlib.
* `stock_pgo` and `filtered_pgo` use the original and proposed profile-guided libpng respectively. Both load the same profile-guided private build of unchanged zlib source with AVX-512 flags.
* `combined` uses the proposed writer with the separate experimental zlib built without profile feedback.
* `candidate` uses the proposed writer with the experimental zlib, both built with profile feedback.

The 1.8 and 1.6 libpng builds collect separate data. Each private zlib build collects profiles during writes with both series. The stock zlib profiles use the original writers, and the modified zlib profiles use the proposed writers. The reference and candidate streams stay byte-identical for the tested inputs. No compiler profile data or tuned binary is shipped.

The [build and verification log](verify.txt) includes the extended zlib checks, the reference traces of all timed variants on the 60 and the comparison of the combined profile-guided build on all 481. Results apply only to the tested hardware, compiler and image set.

### Rebuild

The private compression code requires **Linux x86-64 with AVX-512F/BW and VNNI**. Use GCC 14.2. Follow [the build instructions](../review/REPRODUCE.md) through both series of `prepare-system.sh`. Start from the benchmark directory containing `bench`. Keep the same `W` scratch directory and use a new `pgo` subdirectory. Profiles are recorded beside object files, so keep the build path fixed between the generate and use phases.

```sh
export JOBS=4 CPU=1
bash extras/profile-build.sh "$PWD" "$W" "$W/native" "$W/images" "$W/pgo"
bash extras/profile-compare.sh "$W/images" "$W/pgo"
bash extras/profile-time.sh "$PWD" "$W/images" "$W/pgo" "$W/timing-pgo"
```

The scripts use `-fprofile-generate`, then `-fprofile-use -fprofile-partial-training` in the same CMake build directories. The final link of the benchmark client itself uses the ordinary release flags. The temporary private libraries are never installed.
