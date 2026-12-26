#!/bin/bash
# check-fixtures.sh CLIENTS SYNTHETIC_DIR NARROW_DIR
# Both input directories should contain only PNGs written by fixtures.c.
set -euo pipefail
clients=$1
shift
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
for images in "$@"; do
    files=("$images"/*.png)
    "$clients/parent" --dir="$work" --record="$work/trace" "${files[@]}" > /dev/null
    "$clients/validate" "$work" "${files[@]}"
    "$clients/candidate" --dir="$work" --compare="$work/trace" "${files[@]}" > /dev/null
    "$clients/validate" "$work" "${files[@]}"
    sha256sum "$work/trace"
done
