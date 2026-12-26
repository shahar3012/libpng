#!/bin/bash
# Compile controlled comparison pairs without installing into the system.
# Usage: prepare.sh ZLIB_GIT SERIES PAIR_DIR LAB_DIR [IMAGES]
# PAIR_DIR contains parent/ and candidate/ from bench/reproduce.sh.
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
# Keep PIC off for every static archive in the matched comparison. The
# optional setting reproduces the original control build for diagnostics.
stock_pic=${ZLIB_STOCK_PIC:-OFF}
case $stock_pic in ON|OFF) ;; *) echo "Expected ON or OFF for ZLIB_STOCK_PIC" >&2; exit 2 ;; esac
if [[ ! -f $lab/zbase/build/libz.a ]]; then
    mkdir -p "$lab/zbase/source"
    git -C "$repo" archive "$rev" | tar -xf - -C "$lab/zbase/source"
    cmake -S "$lab/zbase/source" -B "$lab/zbase/build" -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_POSITION_INDEPENDENT_CODE="$stock_pic" \
        -DCMAKE_INSTALL_PREFIX="$lab/zbase/private" -DZLIB_BUILD_TESTING=OFF
    cmake --build "$lab/zbase/build" -j"$jobs"
    cmake --install "$lab/zbase/build"
    printf '%s\n' "$stock_pic" > "$lab/zbase/pic-mode"
elif [[ ! -f $lab/zbase/pic-mode || $(cat "$lab/zbase/pic-mode") != "$stock_pic" ]]; then
    echo "Use a fresh lab directory for the requested stock PIC mode" >&2
    exit 2
fi
zbase=$lab/zbase/private
"$compiler" -O2 -I"$zbase/include" "$source_dir/equivalence.c" -ldl -o "$lab/equivalence"
for build in zflags zdual zrun zfiltered; do
    options=()
    if [[ $build != zflags ]]; then options+=(--match --adler); fi
    if [[ $build == zrun || $build == zfiltered ]]; then options+=(--runs); fi
    if [[ $build == zfiltered ]]; then options+=(--filtered); fi
    if [[ ! -f $lab/$build/build/libz.a ]]; then
        python3 "$source_dir/create.py" "$repo" "$lab/$build" "${options[@]}"
    fi
    "$lab/equivalence" "$zbase/lib/libz.so" "$lab/$build/build/libz.so"
done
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
    --zlib "$zbase/lib/libz.a" --no-profile
ln -sf "$d/clients/parent" "$d/bin/parent"
ln -sf "$d/clients/candidate" "$d/bin/filters"
for build in zflags zdual zrun zfiltered; do
    program=$build
    if [[ $build == zrun ]]; then program=candidate; fi
    if [[ $build == zfiltered ]]; then program=filtered; fi
    "$compiler" -O3 -DNDEBUG -I"$zbase/include" -I"$pair/parent" -I"$d/parent" \
        "$root/bench/pngwritebench.c" "$d/candidate/libpng$v.a" \
        "$lab/$build/build/libz.a" -lm -o "$d/bin/$program"
done
ln -sf "$d/parent/libpng$v.so.$v" "$d/parent-libs/"
ln -sf "$d/candidate/libpng$v.so.$v" "$d/experiment-libs/"
ln -sf "$zbase/lib/libz.so.1" "$d/parent-libs/"
mkdir -p "$d/filtered-bin"
ln -sf "$d/bin/parent" "$d/filtered-bin/parent"
ln -sf "$d/bin/filters" "$d/filtered-bin/filters"
ln -sf "$d/bin/candidate" "$d/filtered-bin/runs"
ln -sf "$d/bin/zflags" "$d/filtered-bin/zflags"
ln -sf "$d/bin/filtered" "$d/filtered-bin/candidate"
for build in zfiltered zrun; do
    ln -sf "$lab/$build/build/libz.so.1" "$d/experiment-libs/"
    if [[ -n ${5:-} ]]; then
        python3 "$root/bench/verify.py" "$d/clients" "$d/parent-libs" \
            "$d/experiment-libs" "$5" "$d/tmp" --quick
    fi
done
