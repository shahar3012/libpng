"""Check all programs against the same byte and callback trace on held-out files."""

import argparse
import csv
import hashlib
import subprocess
import tempfile
from pathlib import Path

cli = argparse.ArgumentParser(description=__doc__)
cli.add_argument("bin", type=Path)
cli.add_argument("images", type=Path)
cli.add_argument("programs", nargs="+")
a = cli.parse_args()
manifest = Path(__file__).resolve().parent.parent / "manifest.csv"
with manifest.open() as stream:
    data = [r for r in csv.DictReader(stream) if r["split"] == "test"]
files = [a.images / (r["id"] + ".png") for r in data]
if len(data) != 60 or any(
    hashlib.sha256(f.read_bytes()).hexdigest() != r["sha256"]
    for r, f in zip(data, files)
):
    raise SystemExit("Input digest mismatch")
with tempfile.TemporaryDirectory() as tmp:
    trace = Path(tmp) / "trace"
    for name in ["parent", *a.programs]:
        option = "--record=" if name == "parent" else "--compare="
        subprocess.run(
            [a.bin / name, option + str(trace), *files],
            check=True,
            stdout=subprocess.DEVNULL,
        )
        print(name, "passed", len(files), "files", flush=True)
    print("Reference trace", hashlib.sha256(trace.read_bytes()).hexdigest())
