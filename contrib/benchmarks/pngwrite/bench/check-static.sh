#!/bin/bash
# GCC and Clang static consumers, built from a matching parent header set.
# check-static.sh SERIES PARENT_SOURCE PARENT_BUILD NEW_SOURCE BUILD_ROOT
set -euo pipefail
v=${1:?series}
parent=$(realpath "$2")
headers=$(realpath "$3")
src=$(realpath "$4")
dst=$5
case "$v" in 18|16) ;; *) exit 2 ;; esac
mkdir -p "$dst"
dst=$(realpath "$dst")
for kind in lto compact; do
   d="$dst/$kind"
   mkdir -p "$d"
   if [[ $kind == lto ]]; then
      compiler=${GCC:-gcc}
      flags="-O3 -DNDEBUG -flto=1 -ffunction-sections -fdata-sections"
   else
      compiler=${CLANG:-clang}
      flags="-Os -DNDEBUG -fno-builtin"
   fi
   echo "libpng $v static consumer, $compiler $flags"
   cmake -S "$src" -B "$d" -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_C_COMPILER="$compiler" -DCMAKE_C_FLAGS_RELEASE="$flags" \
      -DPNG_STATIC=ON -DPNG_SHARED=OFF -DPNG_TESTS=OFF > "$d/configure.log" 2>&1
   cmake --build "$d" --target png_static -j"${JOBS:-1}" > "$d/build.log" 2>&1
   read -ra options <<< "$flags"
   "$compiler" "${options[@]}" -I"$parent" -I"$headers" \
      "$src/contrib/libtests/pngwritecheck.c" "$d/libpng$v.a" \
      -Wl,--gc-sections -lz -lm -o "$d/test"
   "$d/test" --exhaustive
   if [[ $(uname -m) == x86_64 ]] && command -v qemu-x86_64 >/dev/null; then
      objdump -d "$d/test" > "$d/test.asm"
      grep -q 'zmm' "$d/test.asm"
      grep -q 'ymm' "$d/test.asm"
      for cpu in Nehalem Haswell-v2; do
         echo "QEMU $cpu with wider vector code linked"
         qemu-x86_64 -cpu "$cpu" "$d/test" 2> "$d/$cpu.log" || { tail -8 "$d/$cpu.log"; exit 1; }
      done
   fi
done
