"""Prepare and verify three x86 instruction ceilings on a single host.

This builds a test-only writer. The extra environment check can only disable
CPU features, and is confined to the temporary copy used for this experiment.
"""

import argparse
import csv
import hashlib
import io
import subprocess
import sys
import tempfile
from pathlib import Path

cli = argparse.ArgumentParser(description=__doc__)
cli.add_argument("series", choices=["16", "18"])
for name in ("source", "build", "parent", "images", "out"):
    cli.add_argument(name, type=Path)
args = cli.parse_args()
scripts = Path(__file__).resolve().parent
args.out.mkdir(parents=True, exist_ok=True)
d = args.out.resolve()
v = args.series
variants = {"sse2": "128", "avx2": "256", "candidate": "auto"}
with (scripts.parent / "manifest.csv").open() as stream:
    data = [r for r in csv.DictReader(stream) if r["split"] == "test"]
files = [args.images / (r["id"] + ".png") for r in data]
if len(data) != 60 or any(
    hashlib.sha256(f.read_bytes()).hexdigest() != r["sha256"]
    for r, f in zip(data, files)
):
    raise SystemExit("Input digest mismatch")

for suffix in ("", "-profile"):
    options = ["--profile"] if suffix else []
    subprocess.run(
        [
            sys.executable,
            scripts / "instrument.py",
            "--series",
            v,
            "--cap-width",
            *options,
            args.source,
            args.build,
            d / ("writer" + suffix),
        ],
        check=True,
    )
    for label, cap in variants.items():
        wrapper = d / (label + suffix)
        wrapper.write_text(
            f"#!/bin/sh\nexport PNG_BENCH_WIDTH={cap}\n"
            f'exec "$(dirname "$0")/writer{suffix}" "$@"\n'
        )
        wrapper.chmod(0o755)

parent = d / "parent"
if parent.is_symlink():
    parent.unlink()
parent.symlink_to(args.parent.resolve(strict=True))
print("Series", v, "held-out files", len(files), flush=True)
with tempfile.TemporaryDirectory(dir=d) as temp:
    trace = Path(temp) / "trace"
    subprocess.run(
        [parent, "--record=" + str(trace), *files],
        stdout=subprocess.DEVNULL,
        check=True,
    )
    print("Parent trace SHA-256", hashlib.sha256(trace.read_bytes()).hexdigest())
    for name in variants:
        subprocess.run(
            [d / name, "--compare=" + str(trace), *files],
            stdout=subprocess.DEVNULL,
            check=True,
        )
        p = subprocess.run(
            [d / (name + "-profile"), "--profile", *files],
            stdout=subprocess.PIPE,
            check=True,
            text=True,
        )
        rows = list(csv.DictReader(io.StringIO(p.stdout)))
        counts = {
            k: sum(int(r[k]) for r in rows)
            for k in ("sse2", "avx2", "avx512", "scalar_or_bypass")
        }
        if len(rows) != len(files) or sum(counts.values()) != sum(
            int(r["height"]) for r in data
        ):
            raise SystemExit("Missing vector counts")
        if name == "sse2" and not counts["sse2"]:
            raise SystemExit("Missing SSE2 rows")
        if (counts["avx2"] > 0) != (name != "sse2") or (counts["avx512"] > 0) != (
            name == "candidate"
        ):
            raise SystemExit("Unexpected features or unsupported CPU")
        print(name, "matches parent, profiled rows", counts, flush=True)
