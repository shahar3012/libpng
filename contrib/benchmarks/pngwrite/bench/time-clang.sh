#!/bin/bash
# A second-compiler check of the held-out default writes.
# time-clang.sh SERIES PAIR_DIR IMAGES MAIN_RESULTS
set -euo pipefail
here=$(dirname "$(realpath "$0")")
v=$1
p=$(realpath "$2")
images=$(realpath "$3")
out=$4
cc=${CLANG:-clang-19}
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
"$cc" --version | sed -n "1p"
mkdir "$tmp/bin"
for tag in parent candidate; do
    cmake -S "$p/$tag" -B "$tmp/$tag" -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_C_COMPILER="$cc" -DPNG_TESTS=OFF -DPNG_STATIC=ON >/dev/null
    cmake --build "$tmp/$tag" --target png_static -j"${JOBS:-4}" >/dev/null
    "$cc" -O3 -DNDEBUG -I"$p/parent" -I"$tmp/parent" "$here/pngwritebench.c" \
        "$tmp/$tag/libpng$v.a" -lz -lm -o "$tmp/bin/$tag"
done
python3 "$here/check-programs.py" "$tmp/bin" "$images" candidate
python3 "$here/paired.py" "$tmp/bin" "$images" "$out/raw/controls/clang$v.csv" \
    --split test --cpu "${CPU:-1}" --passes 7 --shuffle 20261226
