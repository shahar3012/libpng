# Compiler estimates for write-side stack frames

The proposed writer removes the earlier fork’s short-row scratch buffers. The estimated frame of `png_write_find_filter` shrank in both series relative to the earlier fork and is still larger than in each upstream parent. None of the proposed row filters needs a new heap allocation.

| Series | Compiler | Upstream bytes | Earlier fork bytes | Proposed bytes |
| --- | --- | ---: | ---: | ---: |
| 1.8 | gcc | 112 | 400 | 208 |
| 1.8 | clang-19 | 88 | 456 | 184 |
| 1.6 | gcc | 128 | 400 | 192 |
| 1.6 | clang-19 | 104 | 488 | 200 |

These are per-function `-fstack-usage` reports with release flags on Linux x86-64. The [complete list](frames.csv) also includes out-of-line scalar and vector helpers, output functions, and the BGRA transform. The reports do not capture the whole call chain, the zlib stack, CPU-specific spills on other targets or application callbacks. Inlining and compiler versions affect these estimates. The `dynamic bounded` label joins the two flags from a compiler record.

Use [the main reproduction steps](../../review/REPRODUCE.md) and [the earlier fork comparison](../previous/README.md) to populate the sources, then run the following from the benchmark directory.

```sh
bash extras/stack/stack.sh "$W" "$W/previous" "$W/frames"
```
