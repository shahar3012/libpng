#!/bin/bash
# Build and check one same-series pair from a Git checkout.
# Usage: reproduce.sh REPO SERIES NEW_DIRECTORY [PATCH_OR_GIT_REV]
# If the last argument is omitted, use the corresponding patch in the
# results bundle. A Git revision can also be a remote tracking branch.
set -euo pipefail
root=$(dirname "$(dirname "$(realpath "$0")")")
repo=$(realpath "$1")
series=$2
case "$series" in
   18) commit=cd08bc1a156bbea2a981977936c7405d985a06f6 ;;
   16) commit=ee7100989ae8d66b35ba400ee489d9cfb8d72dc2 ;;
   1659) commit=cd952f49f95bb27154ae77dbb103032d95f6e580 ;;
   *) echo "Expected 18, 16 or 1659" >&2; exit 1 ;;
esac
v=${series:0:2}
patch=$root/libpng$v.patch
if [ "$series" = 1659 ]; then patch=$root/libpng-1.6.59.patch; fi
revision=${4:-$patch}
dir=$3
mkdir "$dir"
dir=$(realpath "$dir")
jobs=${JOBS:-2}
cc=${CC:-cc}
mkdir "$dir"/{parent,candidate}
git -C "$repo" archive "$commit" |tar -x -C "$dir/parent"
if [ -f "$revision" ]; then
   patch=$(realpath "$revision")
   cp -R "$dir/parent/." "$dir/candidate/"
   (cd "$dir/candidate" && git apply --no-index --whitespace=error "$patch")
else
   git -C "$repo" merge-base --is-ancestor "$commit" "$revision"
   git -C "$repo" archive "$revision" |tar -x -C "$dir/candidate"
fi
for label in parent candidate scalar; do
   build=$dir/$label-build
   src=$dir/$label
   extra=()
   if [ "$label" = scalar ]; then
      src=$dir/candidate
      extra=(-DPNG_HARDWARE_OPTIMIZATIONS=OFF)
   fi
   cmake -S "$src" -B "$build" -DCMAKE_BUILD_TYPE=Release \
     -DPNG_SHARED=ON -DPNG_STATIC=ON -DPNG_TESTS=ON "${extra[@]}"
   cmake --build "$build" -j"$jobs"
   (cd "$build" && ctest -j"$jobs" --output-on-failure)
   if [ "$label" != parent ]; then "$build/pngwritecheck" --exhaustive; fi
done
extra=()
if [ "${KERNEL:-0}" = 1 ]; then extra+=(--kernel); fi
python3 "$root/bench/build.py" "$v" "$dir/parent" "$dir/parent-build" \
  "$dir/candidate" "$dir/candidate-build" "$dir/bin" "${extra[@]}"
"$cc" -O3 -DNDEBUG -I"$dir/parent" -I"$dir/parent-build" \
  "$root/bench/pngwritebench.c" "$dir/scalar-build/libpng$v.a" -lz -lm -o "$dir/bin/scalar"
if [ -n "${IMAGES:-}" ]; then
   python3 "$root/bench/verify.py" "$dir/bin" "$dir/parent-build" "$dir/candidate-build" \
      "$IMAGES" "$dir/scratch" --extended
fi
