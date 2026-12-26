"""Alternate an AVX2 ceiling and automatic dispatch per image in one process.

This only builds a temporary copy of the candidate writer. A writer starts
fresh for every encode. Apply the ceiling after CPUID caching and XCR0 checks.
The first untimed PNG is the byte oracle for both variants on every pass.
"""

import argparse
import csv
import hashlib
import os
import random
import subprocess
import tempfile
from pathlib import Path

cli = argparse.ArgumentParser(description=__doc__)
cli.add_argument("series", choices=["18", "16"])
for key in ("source", "build", "images", "out"):
    cli.add_argument(key, type=Path)
args = cli.parse_args()
here = Path(__file__).resolve().parent
with (here.parent / "manifest.csv").open() as stream:
    records = [r for r in csv.DictReader(stream) if r["split"] == "test"]
files = [args.images / (r["id"] + ".png") for r in records]
if len(files) != 60 or any(
    hashlib.sha256(f.read_bytes()).hexdigest() != r["sha256"]
    for r, f in zip(records, files)
):
    raise SystemExit("Unexpected inputs")
random.Random(20261226).shuffle(files)

unit = (args.source / "pngwutil.c").read_text()
dispatch = (args.source / "pngwsimd.h").read_text()
start = dispatch.index("\npng_write_cpu(void)")
stop = dispatch.index("\n}", start)
i = dispatch.rindex("   return flags;", start, stop)
dispatch = (
    "extern unsigned int bench_wide, bench_selected;\n"
    + dispatch[:i]
    + """
   if (!bench_wide)
      flags &= ~PNG_FLAG_WRITE_AVX512;
   bench_selected = (flags & PNG_FLAG_WRITE_AVX512) ? 512 :
       (flags & PNG_FLAG_WRITE_AVX2) ? 256 : 128;
"""
    + dispatch[i:]
)
unit = unit.replace('#include "pngwsimd.h"', dispatch)
client = (here / "pngwritebench.c").read_text()
i = client.index("static void\nrun(void)")
client = (
    client[:i]
    + """
unsigned int bench_wide, bench_selected;

static uint64_t
cpu_ns(void)
{
   struct timespec t;
   if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t))
      abort();
   return (uint64_t)t.tv_sec * 1000000000U + t.tv_nsec;
}

static void
pair(const struct input *im, size_t n)
{
   int pass, order, k;
   size_t bytes = 0;
   png_bytep reference = NULL;
   unsigned int seen = 0;
   int batch = n < 8192 ? 32 : n < 262144 ? (int)(262144/n) : 1;
   const char *base = strrchr(name, '/');
   for (pass = 0; pass <= 16; ++pass)
      for (order = 0; order < 2; ++order)
      {
         uint64_t w, c;
         bench_wide = (unsigned int)((pass+order+1)%2);
         bench_selected = 0;
         w = ns();
         c = cpu_ns();
         for (k = 0; k < batch; ++k)
            write_once(im);
         c = cpu_ns() - c;
         w = ns() - w;
         if (bench_selected == (bench_wide ? 512U : 256U))
            seen |= 1U << bench_wide;
         else if (bench_selected)
            fail("unexpected vector ceiling");
         if (reference == NULL)
         {
            bytes = used;
            reference = malloc(bytes);
            if (!reference)
               fail("reference");
            memcpy(reference, dst, bytes);
         }
         if (used != bytes || memcmp(reference, dst, bytes))
            fail("different file");
         if (pass)
            printf("%s,%d,%d,%u,%zu,%zu,%d,%llu,%llu\\n",
                base ? base+1 : name, pass, order, bench_wide, n, bytes, batch,
                (unsigned long long)(w/batch), (unsigned long long)(c/batch));
      }
   if (seen != 3U)
      fail("vector ceilings were not exercised");
   free(reference);
}

"""
    + client[i:]
)
i = client.index("   peak = allocations = idats = 0;")
end = client.index("   free(dst);", i)
client = client[:i] + "   pair(&im, n);\n" + client[end:]
client = client.replace("   uint64_t elapsed;\n   int batch, i;\n", "")
i = client.index('   printf("file,width,')
end = client.index("   for (; i < argc;", i)
client = (
    client[:i]
    + '   puts("file,pass,order,writer,raw_bytes,output_bytes,batch,wall_ns,cpu_ns");\n'
    + client[end:]
)
compiler = os.environ.get("CC", "cc")
flags = [compiler, "-O3", "-DNDEBUG", "-I" + str(args.source), "-I" + str(args.build)]
if args.series == "16":
    flags += ["-DPNG_INTEL_SSE"]
args.out.mkdir(parents=True, exist_ok=True)
with tempfile.TemporaryDirectory() as tmp:
    w = Path(tmp)
    (w / "unit.c").write_text(unit)
    (w / "client.c").write_text(client)
    exe = w / "wide"
    subprocess.run(
        flags + [w / "client.c", w / "unit.c", args.build / f"libpng{args.series}.a",
                 "-lz", "-lm", "-o", exe],
        check=True,
    )
    os.sched_setaffinity(0, {int(os.environ.get("CPU", "1"))})
    dest = args.out / f"wide{args.series}.csv"
    with dest.open("w") as stream:
        subprocess.run([exe, *files], check=True, stdout=stream)
    samples = list(csv.DictReader(dest.open()))
    if len(samples) != 60 * 16 * 2:
        raise SystemExit("Incomplete width sample")
    print("Series", args.series, "matched all", len(samples), "samples")
