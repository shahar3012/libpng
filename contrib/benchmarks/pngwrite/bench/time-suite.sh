#!/bin/bash
# Usage: time-suite.sh BINDIR IMAGES OUTPUTDIR SERIES [primary|controls|compressed]
# Set CPU to the logical CPU used for every run. Do not overlap timing jobs.
set -euo pipefail
scripts=$(dirname "$(realpath "$0")")
bin=$1
images=$2
out=$3
v=$4
suite=${5:-primary}
cpu=${CPU:-1}
mkdir -p "$out"
measure() {
   local name=$1
   shift
   python3 "$scripts/paired.py" "$bin" "$images" "$out/$name$v.csv" --cpu "$cpu" --passes 7 "$@"
}
if [ "$suite" = primary ]; then
   measure all --split all --implementations parent scalar candidate
   measure profile --split all --profile
elif [ "$suite" = controls ]; then
   measure whole --split test --flags=--image
   measure bgr --split test --flags=--bgr
   measure bgr-sub-fast --split test '--flags=--bgr --filter=16 --level=1'
   measure simple --split test --flags=--simple
   measure fast --split test '--flags=--simple --fast'
   for mode in level=-1 level=1 level=3 level=6 filter=8 filter=16 filter=32 \
       filter=56 filter=64 filter=128 flush=13 grow count; do
      measure "${mode/=/_}-" --split test "--flags=--$mode"
   done
   files=$(mktemp -d)
   measure file --split test "--flags=--dir=$files"
   rm -f "$files"/[0-9][0-9][0-9].png
   rmdir "$files"
elif [ "$suite" = compressed ]; then
   measure default --split test
   for mode in 1 3 6 -1; do
      measure "level_$mode-" --split test "--flags=--level=$mode"
   done
else
   echo "Unrecognized suite $suite" >&2
   exit 2
fi
