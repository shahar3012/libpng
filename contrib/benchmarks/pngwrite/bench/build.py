"""Build the public client with the same parent headers for both binaries."""

import argparse
import os
import subprocess
import sys
from pathlib import Path

cli = argparse.ArgumentParser(description=__doc__)
cli.add_argument("series", choices=["18", "16"])
for arg in ["parent", "before", "candidate", "after", "out"]:
    cli.add_argument(arg, type=Path)
cli.add_argument("--cc", default=os.getenv("CC", "cc"))
cli.add_argument("--zlib", default="-lz")
cli.add_argument("--client-zlib", help="Shared zlib for dynamic old-header clients")
cli.add_argument("--kernel", action="store_true")
cli.add_argument("--no-profile", action="store_true")
a = cli.parse_args()
here = Path(__file__).resolve().parent
a.out.mkdir(exist_ok=True, parents=True)
base = [a.cc, "-O3", "-DNDEBUG", "-I" + str(a.parent), "-I" + str(a.before)]


def call(cmd):
    subprocess.run([str(x) for x in cmd], check=True)


def instr(src, b, tgt, *options):
    call(
        [
            sys.executable,
            here / "instrument.py",
            "--series",
            a.series,
            "--cc",
            a.cc,
            "--zlib=" + a.zlib,
            src,
            b,
            a.out / tgt,
            *options,
        ]
    )


for name, src, b in [
    ("parent", a.parent, a.before),
    ("candidate", a.candidate, a.after),
]:
    call(
        [
            *base,
            here / "pngwritebench.c",
            b / ("libpng" + a.series + ".a"),
            a.zlib,
            "-lm",
            "-o",
            a.out / name,
        ]
    )
    if not a.no_profile:
        instr(src, b, name + "-profile", "--profile")
    if a.kernel:
        instr(src, b, name + "-kernel", "--kernel")
for cname in ["pngwritebench", "sequences", "stress"]:
    call(
        [
            *base,
            here / (cname + ".c"),
            "-L" + str(a.before),
            "-lpng" + a.series,
            a.client_zlib or a.zlib,
            "-lm",
            "-pthread",
            "-o",
            a.out / (cname + "-old-client"),
        ]
    )
call([*base, here / "validate.c", a.zlib, "-o", a.out / "validate"])
if a.kernel:
    for v in ("scalar", "sse2", "avx2", "avx512"):
        instr(a.candidate, a.after, v + "-kernel", "--kernel", "--variant=" + v)
        instr(a.candidate, a.after, v + "-oracle", "--oracle", "--variant=" + v)
