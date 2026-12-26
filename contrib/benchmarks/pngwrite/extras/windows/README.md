# Windows DLL cross-builds

Zig 0.14.1 targeting Windows GNU produced ARM64 and x86-64 DLLs from both the original and proposed sources for each series. The PE32+ export directory contained the same name-to-ordinal mappings and slot counts in each pair. The [log](results.txt) shows 271 names in 1.8 and 256 in 1.6. [The comparison](check-pe.py) also checks the machine type and verifies that each named slot has a nonzero entry. This cross-build does not exercise MSVC or Windows execution.

Follow [the build instructions](../../review/REPRODUCE.md) through the two series. Extract [zlib 1.3.1](https://github.com/madler/zlib/tree/51b7f2abdade71cd9bb0e7a373ef2610ec6f9daf) with its `zconf.h` in `$W/zlib-1.3.1`. Run these from the benchmark directory with Zig and Python available.

```sh
for arch in aarch64 x86_64; do
    bash extras/windows/windows.sh "$arch" "$W" "$W/zlib-1.3.1" "$W/pe-$arch"
done
```
