#!/bin/bash
# Usage: build-whole.sh LASTPNG_REPO OUT LIBPNG18_PARENT_SRC LIBPNG18_PARENT_BUILD
set -euo pipefail
here=$(dirname "$(realpath "$0")")
test "$(git -C "$1" rev-parse HEAD)" = ada8ab9702bda7f7b15ca19a58b811b0a3e41ded
git -C "$1" diff --exit-code HEAD -- src deflate Cargo.* build.rs >/dev/null
mkdir -p "$2"
out=$(realpath "$2")
target=${CARGO_TARGET_DIR:-$out/target}
cargo build --release --locked -p lastpng --target-dir "$target" --manifest-path "$1/Cargo.toml"
# Cargo releases use different paths for intermediate dependencies.
deps=()
while IFS= read -r folder; do deps+=(-L "dependency=$folder"); done < <(
   find "$target/release" -name '*.rlib' -printf '%h\n' | sort -u
)
rustc --edition=2024 -Copt-level=3 -Dwarnings \
   "${deps[@]}" --extern "lastpng=$target/release/liblastpng.rlib" \
   "$here/whole.rs" -o "$out/whole"
"${CC:-cc}" -O3 -Wall -Wextra -Werror -I"$3" -I"$4" "$here/read.c" \
   "$4/libpng18.a" -lz -lm -o "$out/read"
