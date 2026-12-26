#!/bin/bash
# Check the two writers with both libraries and the clients instrumented.
# Usage: check-memory.sh BENCHMARK_ROOT PAIRS_ROOT ZLIB_1_3_1_SOURCE IMAGES WORK
# Use Linux x86-64, Clang 19 and the archives and builds from reproduce.sh.
set -euo pipefail
root=$(realpath "$1")
pairs=$(realpath "$2")
z=$(realpath "$3")
images=$(realpath "$4")
mkdir -p "$5"
work=$(realpath "$5")
grep -qx '#define ZLIB_VERSION "1.3.1"' "$z/zlib.h"
cc=("${CLANG:-clang-19}" -O2 -g -fno-omit-frame-pointer -fno-pie
    -fno-sanitize-recover=memory -fsanitize=memory
    -fsanitize-memory-track-origins=2 -I"$z")
export MSAN_OPTIONS=halt_on_error=1:exit_code=87
"${cc[0]}" --version | head -1
if [[ ! -s $work/libz.a ]]; then
    mkdir -p "$work/z"
    (
        cd "$work/z"
        "${cc[@]}" -DHAVE_UNISTD_H -c \
            "$z"/{adler32,compress,crc32,deflate,inffast,inflate,inftrees,trees,uncompr,zutil}.c
        ar rcs "$work/libz.a" ./*.o
    )
fi
for v in 18 16; do
    pair=$pairs/v$v
    old=$pair/parent
    newer=$pair/candidate
    build=$pair/parent-build
    for tag in candidate parent; do
        out="$work/$tag$v"
        src="$pair/$tag"
        mkdir -p "$out"
        if [[ -f $out/complete ]]; then continue; fi
        (
            echo "Instrumenting series $v $tag"
            cd "$out"
            defs=()
            other=("$src/pngsimd.c")
            if [[ $v == 16 ]]; then
                defs=(-DPNG_INTEL_SSE_OPT=1)
                other=("$src/intel/intel_init.c" "$src/intel/filter_sse2_intrinsics.c")
            fi
            "${cc[@]}" "${defs[@]}" -I"$src" -I"$build" -c \
                "$src"/png{,error,get,mem,pread,read,rio,rtran,rutil,set,trans,wio,write,wtran,wutil}.c \
                "${other[@]}"
            ar rcs libpng.a ./*.o
            link_client(){
                "${cc[@]}" -no-pie -I"$old" -I"$build" "$1" \
                    ./libpng.a "$work/libz.a" -lm -o "$2"
            }
            link_client "$newer/contrib/libtests/pngwritecheck.c" check
            link_client "$root/bench/sequences.c" sequences
            ./check --exhaustive
            ./sequences sequence.bin "$images/test.icc" 4096
            sha256sum sequence.bin
            touch complete
        )
    done
    cmp "$work/parent$v/sequence.bin" "$work/candidate$v/sequence.bin"
    echo "Series $v instrumented sequences matched"
done
