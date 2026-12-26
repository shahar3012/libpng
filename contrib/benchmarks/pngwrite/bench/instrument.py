"""Build an isolated filter benchmark, oracle or stage timer.

Instrument a temporary copy of pngwutil.c. Link the object before the original
static archive so that other libpng objects are identical to the release build.
The native, uninstrumented timing program is built directly from the archive.
"""

import argparse
import os
import subprocess
from pathlib import Path

cli = argparse.ArgumentParser(description=__doc__)
cli.add_argument("source", type=Path)
cli.add_argument("build", type=Path)
cli.add_argument("executable", type=Path)
cli.add_argument(
    "--variant",
    choices=["native", "scalar", "sse2", "avx2", "avx512", "neon"],
    default="native",
)
mode = cli.add_mutually_exclusive_group()
mode.add_argument("--profile", action="store_true")
mode.add_argument("--kernel", action="store_true")
mode.add_argument("--oracle", action="store_true")
mode.add_argument("--capture", action="store_true")
mode.add_argument("--guard", action="store_true")
cli.add_argument(
    "--cap-width",
    action="store_true",
    help="test only: allow PNG_BENCH_WIDTH to mask detected x86 extensions",
)
cli.add_argument("--series", choices=["16", "18"], default="18")
cli.add_argument("--zlib", default="-lz")
cli.add_argument("--cc", default=os.getenv("CC", "cc"))
args = cli.parse_args()
root = Path(__file__).resolve().parent
s = (args.source / "pngwutil.c").read_text()
c = args.executable.with_suffix(".c")
o = args.executable.with_suffix(".o")
flags = [args.cc, "-O3", "-DNDEBUG", "-I" + str(args.source), "-I" + str(args.build)]
if args.cap_width:
    if args.variant != "native" or args.capture or args.kernel or args.guard:
        cli.error("--cap-width needs the native writer implementation")
    # One binary for all three comparisons. Restrict hardware detected by
    # CPUID, keeping the normal OS checks and row-length thresholds intact.
    dispatch = (args.source / "pngwsimd.h").read_text()
    start = dispatch.index("\npng_write_cpuid(void)")
    end = dispatch.index("\n}", start)
    check = dispatch.rindex("   return flags;", start, end)
    dispatch = (
        dispatch[:check]
        + """
   {
      const char *limit = getenv("PNG_BENCH_WIDTH");
      if (limit != NULL && strcmp(limit, "128") == 0)
         flags &= ~(PNG_FLAG_WRITE_AVX2 | PNG_FLAG_WRITE_AVX512);
      else if (limit != NULL && strcmp(limit, "256") == 0)
         flags &= ~PNG_FLAG_WRITE_AVX512;
   }
"""
        + dispatch[check:]
    )
    s = s.replace('#include "pngwsimd.h"', "#include <stdlib.h>\n" + dispatch)
if args.variant == "scalar":
    flags += ["-DPNG_NO_HARDWARE"]
elif args.series == "16":
    # The normal 1.6 CMake build enables SSE where available.
    flags += ["-DPNG_INTEL_SSE"]
if args.variant in ("sse2", "avx2", "avx512", "neon"):
    # Force only for controlled local comparisons. These are not shipped
    # switches. Keep the individual vector bounds checks in place.
    features = {
        "sse2": ["sse2"],
        "neon": ["asimd"],
        "avx2": ["avx2"],
        "avx512": ["avx2", "avx512f", "avx512bw"],
    }
    cpu = set(Path("/proc/cpuinfo").read_text().split())
    if not cpu.issuperset(features[args.variant]):
        raise SystemExit("Unsupported on this machine: " + args.variant)
    limit = {"sse2": 16, "neon": 16, "avx2": 32, "avx512": 64}[args.variant]
    if '#include "pngwsimd.h"' in s:
        s = s.replace('#include "pngwsimd.h"', (args.source / "pngwsimd.h").read_text())
    start = s.index("{", s.index("\npng_get_write_filter("))
    end = s.index("\n}", start)
    s = (
        s[:start]
        + "{\n   (void)pp;\n   return n >= bpp + "
        + str(limit)
        + " ? &png_write_filters_"
        + args.variant
        + " : NULL;"
        + s[end:]
    )
extra = []
main = root / "pngwritebench.c"
if args.profile:
    s = (
        "extern void bench_start(void);\nextern void bench_stop(unsigned int);\n"
        "extern void bench_path(unsigned int, int, int);\n" + s
    )
    for name, hook in [
        ("find_filter", "bench_start();"),
        ("filtered_row", "bench_stop(filtered_row[0]);"),
    ]:
        i = s.index("{", s.rindex("\npng_write_" + name + "(")) + 1
        s = s[:i] + "\n   " + hook + s[i:]
    if "const png_write_filters *filters = &png_scalar_filters;" in s:
        s = s.replace(
            "int type, fixed, repeated;",
            "int type, fixed, repeated = 0, scored = 0;",
        )
        s = s.replace(
            "      png_score_first_pixel(png_ptr->",
            "      scored = 1;\n      png_score_first_pixel(png_ptr->",
        ).replace(
            "         best_row = png_filter_tiny_row(",
            "         scored = 1;\n         best_row = png_filter_tiny_row(",
        )
        i = s.index("\nemit:", s.index("\npng_write_find_filter(")) + len("\nemit:")
        s = (
            s[:i]
            + """
#ifdef PNG_W_SIMD
   bench_path(filters == &png_scalar_filters ? 0 :
#  ifdef PNG_W_MULTIVERSION
       filters == &png_write_filters_avx512 ? 3 :
       filters == &png_write_filters_avx2 ? 2 :
#  endif
#  ifdef PNG_W_NEON
       4,
#  else
       1,
#  endif
       scored, repeated);
#else
   bench_path(0, scored, repeated);
#endif
"""
            + s[i:]
        )
    elif "png_write_filters *simd" in s:
        s = s.replace("int type, fixed, repeated;", "int type, fixed, repeated = 0;")
        i = s.index("\nemit:", s.index("\npng_write_find_filter(")) + len("\nemit:")
        s = (
            s[:i]
            + """
#ifdef PNG_W_SIMD
   bench_path(simd == NULL ? 0 :
#  ifdef PNG_W_MULTIVERSION
       simd == &png_write_filters_avx512 ? 3 :
       simd == &png_write_filters_avx2 ? 2 :
#  endif
#  ifdef PNG_W_NEON
       4,
#  else
       1,
#  endif
       scored, repeated);
#else
   bench_path(0, 0, repeated);
#endif
"""
            + s[i:]
        )
    extra += [
        "-DBENCH_PROFILE",
        "-Wl,--wrap=deflate,--wrap=deflateInit2_,--wrap=deflateReset,--wrap=deflateEnd",
    ]
elif args.capture:
    main = root / "capture.c"
    s = s.replace(
        '#include "pngpriv.h"',
        """#include "pngpriv.h"
extern void bench_begin(int, int, int, int, int, unsigned int);
extern void bench_record(const png_byte *, size_t, int);""",
        1,
    )
    i = s.index("      /* Check against the previous initialized values, if any. */")
    s = (
        s[:i]
        + """      if (owner == png_IDAT)
         bench_begin(level, method, windowBits, memLevel, strategy,
             png_ptr->zbuffer_size);
"""
        + s[i:]
    )
    i = s.index(
        "   /* Now loop reading and writing until all the input is consumed",
        s.index("\npng_compress_IDAT("),
    )
    s = (
        s[:i]
        + """   bench_record(input, input_len, flush);
"""
        + s[i:]
    )
elif args.kernel or args.guard:
    start = s.index("{", s.rindex("\npng_write_filtered_row(")) + 1
    end = s.index("\n}", start)
    s = (
        s[:start]
        + """
   extern void observe_row(png_struct *, const png_byte *, size_t);
   observe_row(png_ptr, filtered_row, full_row_length);"""
        + s[end:]
    )
    flags += ["-ffunction-sections", "-fdata-sections"]
    extra += ["-Wl,--gc-sections"]
    main = root / ("guard.c" if args.guard else "filterbench.c")
elif args.oracle:
    main = args.source / "contrib/libtests/pngwritecheck.c"
c.write_text(s)
subprocess.run(flags + ["-c", str(c), "-o", str(o)], check=True)
subprocess.run(
    flags
    + [
        str(main),
        str(o),
        str(args.build / ("libpng" + args.series + ".a")),
        args.zlib,
        "-lm",
        "-o",
        str(args.executable),
    ]
    + extra,
    check=True,
)
