# MemorySanitizer write checks

Clang 19 MemorySanitizer instruments both revisions of each libpng series, the tested zlib 1.3.1 objects and the two test programs. The builds use `-O2` with origin tracking and static library archives. Run [the reproduction steps](../../review/REPRODUCE.md) through the two builds, and extract a clean [zlib 1.3.1 source tree](https://github.com/madler/zlib/tree/51b7f2abdade71cd9bb0e7a373ef2610ec6f9daf) including `zconf.h` in `$W/zlib-1.3.1`.

```sh
bash extras/memory/check-memory.sh "$PWD" "$W" "$W/zlib-1.3.1" "$W/images" "$W/msan"
```

The [run log](results.txt) covers the exhaustive filter test and the old-header sequence client. Tests compare the complete sequence trace against the corresponding instrumented parent. MemorySanitizer complements the [address, thread and undefined-behavior sanitizer checks](../../review/VERIFY.md).
