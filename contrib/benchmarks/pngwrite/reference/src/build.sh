#!/bin/bash
# Usage: build.sh PINNED_LASTPNG_CHECKOUT BUILD_DIR
set -euo pipefail
source_dir=$(dirname "$(realpath "$0")")
test "$(git -C "$1" rev-parse HEAD)" = ada8ab9702bda7f7b15ca19a58b811b0a3e41ded
git -C "$1" diff --exit-code HEAD -- deflate >/dev/null
mkdir -p "$2"
rustc --edition=2024 -Copt-level=3 --crate-name lastpng_deflate \
    --cfg 'feature="internals"' --crate-type rlib "$1/deflate/lib.rs" \
    -o "$2/liblastpng_deflate.rlib"
for build in time profile; do
    rustc --edition=2024 -Copt-level=3 --cfg "$build" -Dwarnings \
        --extern "lastpng_deflate=$2/liblastpng_deflate.rlib" \
        "$source_dir/replay.rs" -o "$2/$build"
done
