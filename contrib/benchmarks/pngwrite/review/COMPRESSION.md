# Separate zlib experiment

The two proposed libpng changes leave zlib and its settings alone. This study asks how much more time the compressor could save **without changing the emitted bytes**. The experimental builds require Linux x86-64 with AVX-512F, AVX-512BW and VNNI. They have no runtime CPU fallback. The scripts create private copies under a temporary directory. Do not use one as a system replacement.

[Build and check both experiments](REPRODUCE.md#optional-compressor-study) · [Library changes made by the script](../experiment/src/create.py) · [Call-level comparison](../experiment/src/equivalence.c)

## System and local zlib 1.3.1

**The combined build measured 2.25× on 1.8 and 2.26× on 1.6.** Each ratio divides the time of the original writer with Debian zlib 1.3.1 by the time of the indicated build in the same series. The optimized writer executable stays fixed across the other four runs. Only the shared library loaded in that child process changes. Full-file timings include library initialization, row filtering, compression, copying to a preallocated sink and teardown.

| Build on 481 images | 1.8 time | 1.8 speedup | 1.6 time | 1.6 speedup |
| --- | ---: | ---: | ---: | ---: |
| Original writer and zlib | 10.688 s | 1.00× | 11.070 s | 1.00× |
| Proposed writer, Debian zlib | 7.628 s | 1.40× (1.31–1.60) | 8.041 s | 1.38× (1.28–1.59) |
| Local zlib from source | 9.424 s | 1.13× (1.02–1.42) | 9.930 s | 1.11× (1.00–1.39) |
| Local zlib, ISA flags only | 9.132 s | 1.17× (1.04–1.50) | 9.503 s | 1.16× (1.01–1.58) |
| Local zlib, all changes | 4.748 s | 2.25× (2.05–2.74) | 4.899 s | 2.26× (2.04–2.80) |

The source control is important. The local CMake build of the unmodified upstream [1.3.1 source](https://github.com/madler/zlib/tree/51b7f2abdade71cd9bb0e7a373ef2610ec6f9daf) took longer here than the installed Debian build. The flags control enables the same AVX-512 flags as the experimental code with no source changes. Comparing the experimental code to the flags control measures the effect of the source edits in the local build. Comparing it to the proposed writer using Debian zlib better reflects the incremental benefit on this machine.

Against the proposed writer using Debian zlib, the additional speedups were 1.61× on 1.8 and 1.64× on 1.6. Against the flags control, the additional speedups were 1.92× on 1.8 and 1.94× on 1.6. On the held-out 60, the combined builds measured 2.06× and 2.03× against the original pairs. The 100 charts reached 4.23× and 4.48×, while the 30 photos and textures reached 1.34× and 1.38×.

On the primary 300 files the combined builds took 3.936 s on 1.8 and 4.061 s on 1.6. Their unmodified references took 9.522 s and 9.825 s respectively, for a 2.42× speedup in each series.

[All timings by group](measurements/zlib131/default.csv) · [Per file](measurements/zlib131/per-image.csv) · [Raw passes](raw/zlib131)

## Matched zlib 1.4 build

This separate control uses the [1.4 sources](https://github.com/madler/zlib/tree/99623ef7097352da7993ba614161fd6a311e046e) for all variants. The timed binaries link static libpng and static zlib with PIC off for each zlib archive. All changes are compared with the original libpng and original 1.4 in the same series. The 60 held-out files are the same selection as in the [main study](README.md).

| Build on the held-out 60 | 1.8 time | 1.8 speedup | 1.6 time | 1.6 speedup |
| --- | ---: | ---: | ---: | ---: |
| Original writer and zlib | 2.512 s | 1.00× | 2.466 s | 1.00× |
| Proposed writer, original zlib | 2.131 s | 1.18× (1.06–1.65) | 2.086 s | 1.18× (1.09–1.55) |
| ISA flags only | 1.969 s | 1.28× (1.14–1.83) | 2.053 s | 1.20× (1.08–1.71) |
| First four changes | 1.083 s | 2.32× (2.12–3.36) | 1.156 s | 2.13× (1.96–3.06) |
| All seven changes | 1.016 s | 2.47× (2.29–3.42) | 0.967 s | 2.55× (2.38–3.47) |

Against the previous experimental compressor in this run, the new chain, insertion and packing changes reduced time by 6.2% on 1.8 and 16.3% on 1.6. The relative contributions can vary with the compiler, code layout and host load. These results cover the 60-file set only.

[Build flags](logs/lab-flags.txt) · [Detailed times](measurements/zlib14/default.csv) · [Raw passes](raw/zlib14)

## What the experimental code does

The `previous` control in the 1.4 study combines the first four changes. The `candidate` in each compressor study adds the final three. In the main libpng measurements `candidate` always uses unmodified system zlib.

1. [Match length](../experiment/src/lz.h) checks candidates with full 258-byte lookahead. After two leading bytes, at most four 64-byte comparisons locate the first mismatch. The ordinary search handles the end of the input.
2. [Adler-32](../experiment/src/adler.h) uses VNNI dot products for byte and position-weighted sums. Each group contributes a weighted local sum plus 64 times the incoming first sum. A reduction spans at most 5,504 bytes.
3. [Distance-one runs](../experiment/src/run.h) use the fixed rolling hash of a repeated byte after the first updates. Insertion fills successive links, splits at the ring wrap and leaves the final exceptional triples to the ordinary loop.
4. [Filtered search](../experiment/src/filtered.h) uses the slow parser's `Z_FILTERED` rule that discards matches of five bytes or less. When the early-stop threshold is at least six and lookahead is full, two necessary four-byte comparisons can eliminate unsuitable candidates. The original previous length determines the search budget.
5. [Chain cache](../experiment/src/cache.h) stores only complete chains from searches with a maximum of 128 candidates. For a hit, a gather tests 16 positions at once. It rechecks survivors in original order, including the current best length, so the first equally long match retains priority. Any window refill invalidates the cache. Its 32 × 128 16-bit entries and heads use 8,256 bytes of stack in `deflate_slow`, plus local scratch.
6. [Insertions](../experiment/src/insert.h) keep the rolling hash and position local during the loop. They preserve the final position when some insertions would extend beyond the available window.
7. [Symbol packing](../experiment/src/bits.h) assembles the original literal, length and distance codes in a 64-bit word on little-endian x86-64. It leaves the same residual bit count and value for zlib's end-of-block code. The original path remains for `LIT_MEM` and debug builds.

A further cache lookup variant placed the slot load earlier and marked a hit unlikely. It gained 3.1% on a validation run and lost 1.3% on a repeat of the training run. It was excluded from the measured implementation.

## Verification and limits

| zlib build | Streams | Calls compared | Output bytes compared | GCC | Clang ASan and UBSan |
| --- | ---: | ---: | ---: | --- | --- |
| 1.3.1 | 8,400 | 866,051 | 106,407,266 | [Checks](logs/native-control.txt) | [Checks](logs/native-sanitizer.txt) |
| 1.4 | 8,400 | 875,971 | 107,582,191 | [Checks](logs/lab-control.txt) | [Checks](logs/lab-sanitizer.txt) |

Each extended comparison checks 20,000 Adler-32 inputs and the streams shown above. Cases vary compression levels, wrappers, windows, memory levels, strategies, dictionaries, input fragments, flushes, tune limits and midstream changes. The last 2,100 cases emphasize `Z_FILTERED` at level 6 and a chain budget of 128. Comparisons include return codes, input and output positions and totals, checksums, data type and actual emitted bytes.

The two same-series writer comparisons matched the 481 default files and event traces with [1.3.1 on 1.8](logs/native-verify18.txt), [1.3.1 on 1.6](logs/native-verify16.txt), [1.4 on 1.8](logs/lab-check18.txt) and [1.4 on 1.6](logs/lab-check16.txt). All timed controls were also checked against one reference trace on the held-out 60 for [1.3.1 / 1.8](logs/native-programs18.txt), [1.3.1 / 1.6](logs/native-programs16.txt), [1.4 / 1.8](logs/lab-programs18.txt) and [1.4 / 1.6](logs/lab-programs16.txt).

The tests cover specific inputs, releases, compilers and hardware. Broader validation of other build modes, CPU dispatch, stack consumption and other zlib clients would be needed for general use. Source notices for [1.3.1](../experiment/src/LICENSE.zlib-1.3.1) and [1.4](../experiment/src/LICENSE.zlib) accompany the experiment.
