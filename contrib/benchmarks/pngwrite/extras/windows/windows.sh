#!/bin/bash
# Cross-build a pair of Windows DLLs for each series and compare exports.
# windows.sh ARCH PAIRS_ROOT ZLIB_1_3_1_SOURCE OUTPUT
set -euo pipefail
arch=$1
case "$arch" in aarch64|x86_64) ;; *) exit 2 ;; esac
here=$(dirname "$(realpath "$0")")
pairs=$(realpath "$2")
z=$(realpath "$3")
mkdir -p "$4"
out=$(realpath "$4")
grep -qx '#define ZLIB_VERSION "1.3.1"' "$z/zlib.h"
cc=(zig cc -target "$arch-windows-gnu" -O2 -DNDEBUG)
zig version
if [[ ! -s $out/libz.a ]]; then
    mkdir -p "$out/z"
    (
        cd "$out/z"
        for file in "$z"/{adler32,compress,crc32,deflate,inffast,inflate,inftrees,trees,uncompr,zutil}.c; do
            "${cc[@]}" -I"$z" -c "$file" -o "$(basename "$file" .c).o"
        done
        zig ar rcs "$out/libz.a" ./*.o
    )
fi
for v in 18 16; do
    pair=$pairs/v$v
    for tag in parent candidate; do
        dest="$out/$tag$v/libpng$v.dll"
        mkdir -p "$out/$tag$v"
        if [[ ! -f $dest ]]; then
            (
                cd "$pair/$tag"
                if [[ $v == 18 ]]; then
                    extra=(pngsimd.c)
                elif [[ $arch == aarch64 ]]; then
                    extra=(-DPNG_ARM_NEON_OPT=2 arm/arm_init.c arm/filter_neon_intrinsics.c arm/palette_neon_intrinsics.c)
                else
                    extra=(-DPNG_INTEL_SSE_OPT=1 intel/intel_init.c intel/filter_sse2_intrinsics.c)
                fi
                "${cc[@]}" -I"$z" -I"$pair/parent-build" -I. -DPNG_BUILD_DLL -shared \
                    png{,error,get,mem,pread,read,rio,rtran,rutil,set,trans,wio,write,wtran,wutil}.c \
                    "${extra[@]}" "$out/libz.a" -o "$dest"
            )
        fi
        printf '%s libpng%s ' "$tag" "$v"
        file -b "$dest"
    done
    python3 "$here/check-pe.py" "$arch" "$out/parent$v/libpng$v.dll" "$out/candidate$v/libpng$v.dll"
done
