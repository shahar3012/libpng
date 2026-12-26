#!/bin/bash
# Build private comparison pairs. Linux x86-64 with AVX-512F, BW and VNNI.
# Usage: prepare-next.sh ZLIB_GIT SERIES PAIR_DIR LAB_DIR [IMAGES]
# Use a fresh LAB_DIR for the first series. Reuse for the other series only.
set -euo pipefail
source_dir=$(dirname "$(realpath "$0")")
root=$(dirname "$(dirname "$source_dir")")
repo=$(realpath "$1")
v=$2
case $v in
    18|16) ;;
    *) echo "Expected 18 or 16" >&2; exit 2 ;;
esac
pair=$(realpath "$3")
mkdir -p "$4"
lab=$(realpath "$4")
jobs=${JOBS:-2}
compiler=${CC:-cc}
rev=99623ef7097352da7993ba614161fd6a311e046e
if [[ $(uname -m) != x86_64 || $(uname -s) != Linux ]]; then
    echo "Requires Linux x86-64" >&2
    exit 2
fi
for flag in avx512f avx512bw avx512_vnni; do
    grep -qw "$flag" /proc/cpuinfo || { echo "Missing $flag" >&2; exit 2; }
done

# Each static archive uses the same release flags and PIC setting.
# 'flags' measures the effect of the ISA switches with unchanged source.
zbase=$lab/zbase/private
if [[ ! -f $lab/.complete ]]; then
    mkdir -p "$lab/zbase/source"
    git -C "$repo" archive "$rev" | tar -xf - -C "$lab/zbase/source"
    cmake -S "$lab/zbase/source" -B "$lab/zbase/build" -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_POSITION_INDEPENDENT_CODE=OFF -DCMAKE_INSTALL_PREFIX="$zbase" \
        -DZLIB_BUILD_TESTING=ON
    cmake --build "$lab/zbase/build" -j"$jobs"
    ctest --test-dir "$lab/zbase/build" --output-on-failure
    cmake --install "$lab/zbase/build"
    "$compiler" -O2 -I"$zbase/include" "$source_dir/equivalence.c" -ldl -o "$lab/equivalence"
    for build in flags previous enhanced; do
        options=()
        if [[ $build == previous ]]; then options+=(--match --adler --runs --filtered); fi
        if [[ $build == enhanced ]]; then options+=(--enhanced); fi
        python3 "$source_dir/create.py" "$repo" "$lab/$build" "${options[@]}"
        echo "Comparing stock zlib 1.4 with $build"
        "$lab/equivalence" "$zbase/lib/libz.so" "$lab/$build/build/libz.so"
    done
    touch "$lab/.complete"
fi
d=$lab/v$v
mkdir -p "$d/bin" "$d/parent-libs" "$d/experiment-libs"
for kind in parent candidate; do
    cmake -S "$pair/$kind" -B "$d/$kind" -DCMAKE_BUILD_TYPE=Release \
        -DPNG_TESTS=OFF -DPNG_STATIC=ON -DPNG_SHARED=ON -DZLIB_ROOT="$zbase" \
        -DZLIB_INCLUDE_DIR="$zbase/include" -DZLIB_LIBRARY="$zbase/lib/libz.so"
    cmake --build "$d/$kind" -j"$jobs"
done
CPATH="$zbase/include${CPATH:+:$CPATH}" python3 "$root/bench/build.py" \
    "$v" "$pair/parent" "$d/parent" "$pair/candidate" "$d/candidate" "$d/clients" \
    --zlib "$zbase/lib/libz.a" --client-zlib "$zbase/lib/libz.so" --no-profile
ln -sf "$d/clients/parent" "$d/bin/parent"
ln -sf "$d/clients/candidate" "$d/bin/filters"
for build in flags previous enhanced; do
    program=$build
    if [[ $build == enhanced ]]; then program=candidate; fi
    "$compiler" -O3 -DNDEBUG -I"$zbase/include" -I"$pair/parent" -I"$d/parent" \
        "$root/bench/pngwritebench.c" "$d/candidate/libpng$v.a" \
        "$lab/$build/build/libz.a" -lm -o "$d/bin/$program"
done
ln -sf "$d/parent/libpng$v.so.$v" "$d/parent-libs/"
ln -sf "$d/candidate/libpng$v.so.$v" "$d/experiment-libs/"
ln -sf "$zbase/lib/libz.so.1" "$d/parent-libs/"
ln -sf "$lab/enhanced/build/libz.so.1" "$d/experiment-libs/"
if [[ -n ${5:-} ]]; then
    python3 "$root/bench/verify.py" "$d/clients" "$d/parent-libs" \
        "$d/experiment-libs" "$5" "$d/tmp" --extended
    python3 "$root/bench/check-levels.py" "$d/bin" "$5"
fi
