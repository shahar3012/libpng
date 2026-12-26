#!/bin/bash
# profile-compare.sh IMAGES PGO_OUTPUT
set -euo pipefail
images=$(realpath "$1")
pgo=$(realpath "$2")
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
for v in 18 16; do
    test -f "$pgo/v$v/checked"
    echo "All 481, series $v"
    "$pgo/v$v/bin/parent" --record="$tmp/ref" "$images"/[0-9][0-9][0-9].png > "$tmp/stock.csv"
    test "$(wc -l < "$tmp/stock.csv")" = 482
    sha256sum "$tmp/ref" | cut -d' ' -f1
    "$pgo/v$v/bin/candidate" --compare="$tmp/ref" "$images"/[0-9][0-9][0-9].png > "$tmp/new.csv"
    cut -d, -f1-9 "$tmp/stock.csv" > "$tmp/a"
    cut -d, -f1-9 "$tmp/new.csv" > "$tmp/b"
    cmp "$tmp/a" "$tmp/b"
    echo "$v matched"
done
