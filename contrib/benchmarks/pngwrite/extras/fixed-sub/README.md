# Fixed Sub at the default compression setting

The [initial check](../../review/README.md) measured 1.00× on 1.8 and 0.98× on 1.6 using the static archives. Neither caller requests adaptive filtering. This follow-up alternates the original and proposed shared libraries in one process. The client sets `PNG_FILTER_SUB` before `png_write_info` and makes no compression override. Each measured pair receives the same pixels and compares the resulting bytes. The 60 files are the held-out group.

| Series | Clock | Original | Proposed | Speedup |
| --- | --- | ---: | ---: | ---: |
| 1.8 | wall | 2.0312 s | 2.0091 s | 1.011× |
| 1.8 | cpu | 2.0207 s | 1.9934 s | 1.014× |
| 1.6 | wall | 1.7115 s | 1.7142 s | 0.998× |
| 1.6 | cpu | 1.7097 s | 1.7136 s | 0.998× |

The 1.6 slowdown in the separate static runs did not recur at the same magnitude here. The proposed shared library took 0.16% more elapsed time and 0.23% more thread CPU time. On 1.8 the proposed writer took 1.09% less elapsed time and 1.35% less thread CPU time. Both 1.8 and 1.6 produced exactly 6,350,829 bytes. The test changes linkage as well as call order, so small differences cannot be attributed to a single cause.

These are sums of individual medians over 15 measured pairs. The elapsed clock measures wall time and the CPU clock measures only the calling thread. See [totals](paired-dso.csv), [per-file medians](paired-by-file.csv) and the [1.8](classic18.csv.gz) and [1.6](classic16.csv.gz) raw pairs. The `classic` label identifies the underlying [paired timer](../../bench/same-process.c) in this separate directory. All runs in this directory set Sub.

Follow [the reproduction guide](../../review/REPRODUCE.md) through the two release builds. From the benchmark directory, run the following in the same Bash session.

```sh
for v in 18 16; do
    p="$W/v$v"
    bash extras/fixed-sub/time-sub.sh "$PWD" "$v" "$p/parent" "$p/parent-build" \
        "$p/candidate-build" "$W/images" "$W/verify-sub"
done
```
