# Optional compression experiment

For the follow-up comparison with zlib 1.3.1 and 1.4, see the [current experiment](../review/COMPRESSION.md) and [commands](../review/REPRODUCE.md#optional-compressor-study). The earlier results below use the original variants from `prepare.sh`.

This is a research build for Linux x86-64 hosts with AVX-512F, AVX-512BW and AVX-512 VNNI. It is independent of both libpng build systems. The ordinary libpng optimizations work with the caller's existing zlib. No experimental compression engine is selected by libpng.

The build tool exports zlib 1.4 revision `99623ef7097352da7993ba614161fd6a311e046e` into temporary source directories. It marks the modified copies and keeps zlib's license. The test libraries use machine-specific compiler flags throughout. Keep these builds in the lab directory. They lack runtime CPU dispatch and are unsuitable for general deployment.

## What changes in the lab build

1. `lz.h` checks two leading bytes and a pair at the current best length. It compares the remaining 256 bytes using at most four 64-byte vector operations. It stops at the first mismatch. The candidate order, maximum chain length, search distance, and strict improvement rule stay the same. The ordinary code handles a short final lookahead.
2. `adler.h` uses VNNI to sum bytes and their position-weighted contributions. Each block contributes its local weighted sum plus 64 times the incoming first sum. Reductions cover at most 5,504 bytes, within zlib's 5,552-byte bound.
3. `run.h` speeds up dictionary insertion after a long distance-one match. The matching string consists of one repeated byte. After three ordinary updates, the rolling hash is at a fixed point. Each following chain entry refers to the preceding position. The code splits at the ring boundary, fills those links in order and leaves the final two triples to the original loop.
4. The separate follow-up build adds `filtered.h` only to the slow parser when `Z_FILTERED` is active, there are at least 258 bytes of real input left and the early-stop threshold is between 6 and 258. The stock caller discards matches shorter than six bytes in this mode. Such candidates cannot terminate the search. The new search checks two overlapping four-byte words for necessary equality before doing the vector comparisons. Its initial budget still uses the original previous length. Other cases retain the preceding build's search.

The parser, selected matches, bit encoder, flush behavior, output buffers and API remain zlib's. The experiments are intended to preserve zlib 1.4 bytes. Tests cover a finite set of inputs. These changes have no claim of compatibility with other zlib revisions. The original zlib license is in `src/LICENSE.zlib`.

## Which results to compare

Use the **matched** table for the held-out comparison. By default the script builds all static zlib archives with position-independent code (PIC) disabled. The `zflags` control isolates the effect of enabling the same wide-vector compiler flags on a stock compressor. The shared objects used for validation have PIC enabled.

The initial main, stages and filtered runs used a prebuilt stock zlib static archive compiled with PIC enabled and experimental archives compiled with PIC disabled. That choice also affects the `filters` control because it uses stock zlib. The paired library-only comparisons use the same compressor binary on both sides. To reproduce the initial lab runs, use a separate fresh lab directory, set `ZLIB_STOCK_PIC=ON` in the environment and omit the matched table. For the corrected comparison, leave that variable unset. The measurements package records hashes of both control builds.

## Reproduction

Start in the parent of this directory. First follow REPRODUCE.md to obtain `$W/images`, `$W/v18` and `$W/v16`. Use an empty lab directory and a working copy containing the pinned zlib commit. The only installation is into a private temporary prefix.

```sh
git clone --no-checkout https://github.com/madler/zlib.git "$W/zlib"
lab="$W/lab"
out="$W/probe"
mkdir -p "$out/raw" "$out/stages/raw" "$out/filtered/raw" "$out/matched/raw"
cp manifest.csv "$out/"
cp manifest.csv "$out/stages/"
cp manifest.csv "$out/filtered/"
cp manifest.csv "$out/matched/"
for v in 18 16; do
  bash experiment/src/prepare.sh "$W/zlib" "$v" "$W/v$v" "$lab" "$W/images"
  python3 bench/paired.py "$lab/v$v/bin" "$W/images" "$out/raw/all$v.csv" \
    --passes 7 --shuffle 20261226 --cpu "$CPU" --implementations parent filters candidate
  python3 bench/paired.py "$lab/v$v/filtered-bin" "$W/images" "$out/filtered/raw/all$v.csv" \
    --split test --passes 7 --shuffle 20261226 --cpu "$CPU" \
    --implementations parent filters runs candidate
  python3 bench/paired.py "$lab/v$v/filtered-bin" "$W/images" "$out/matched/raw/all$v.csv" \
    --split test --passes 7 --shuffle 20261226 --cpu "$CPU" \
    --implementations parent filters zflags candidate
done
python3 bench/paired.py "$lab/v18/bin" "$W/images" "$out/stages/raw/all18.csv" \
  --split test --passes 7 --shuffle 20261226 --cpu "$CPU" \
  --implementations parent filters zflags zdual candidate
python3 bench/summarize.py "$out"
python3 bench/summarize.py "$out/stages"
python3 bench/summarize.py "$out/filtered"
python3 bench/summarize.py "$out/matched"
for variant in zrun zfiltered; do
  "$lab/equivalence" "$lab/zbase/private/lib/libz.so" "$lab/$variant/build/libz.so" --extended
done
```

| CSV label | libpng | zlib 1.4 |
| --- | --- | --- |
| parent | Original | Original Release |
| filters | Optimized | Original Release |
| zflags | Optimized | Original with wide vector compiler flags |
| zdual | Optimized | Same flags plus the match and checksum changes |
| candidate in the main and stages folders | Optimized | First three experimental changes |
| runs in the filtered folder | Optimized | First three experimental changes |
| candidate in the filtered and matched folders | Optimized | All four experimental changes |

`equivalence.c` loads the two zlib libraries by path and compares each call's status, remaining and total input and output, checksum, data type and bytes. The deterministic matrix varies compression levels, window and memory settings, wrappers, dictionaries, flush modes, fragmentation and byte patterns. The extended variant adds 5,040 cases covering match thresholds, search budgets and midstream parameter changes. The current script adds another 2,100 level-6 filtered cases. The subsequent writer check compares complete PNGs, callback traces and deterministic API sequences against the unmodified pair. The ordinary performance results in the main report use unmodified compressors.
