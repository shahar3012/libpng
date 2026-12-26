"""Check output, custom allocators and callback events, using old-header clients."""

import argparse
import csv
import hashlib
import os
import subprocess
import tempfile
from pathlib import Path


def command(argv, lib=None):
    env = dict(os.environ)
    if lib is not None:
        env["LD_LIBRARY_PATH"] = str(lib) + ":" + env.get("LD_LIBRARY_PATH", "")
    proc = subprocess.run(
        list(map(str, argv)), env=env, text=True, stdout=subprocess.PIPE, check=False
    )
    if proc.returncode:
        raise SystemExit(str(argv[0]) + " exited with status " + str(proc.returncode))
    return proc.stdout


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(131072), b""):
            h.update(chunk)
    return h.hexdigest()


cli = argparse.ArgumentParser(description=__doc__)
for key in ("bin", "before", "after", "images", "scratch"):
    cli.add_argument(key, type=Path)
cli.add_argument(
    "--manifest",
    type=Path,
    default=Path(__file__).resolve().parent.parent / "manifest.csv",
)
cli.add_argument("--extended", action="store_true")
cli.add_argument("--quick", action="store_true")
cli.add_argument("--cases", type=int, default=2048)
a = cli.parse_args()
for k in ("before", "after", "bin", "images"):
    setattr(a, k, getattr(a, k).resolve())
a.scratch.mkdir(parents=True, exist_ok=True)
rows = list(csv.DictReader(a.manifest.open()))
images = [a.images / (r["id"] + ".png") for r in rows]
primary = [p for p, r in zip(images, rows) if r["split"] != "mixed"]
locked = [p for p, r in zip(images, rows) if r["split"] == "test"]
for f, r in zip(images, rows):
    if digest(f) != r["sha256"]:
        raise SystemExit("Input mismatch: " + str(f))
print("Input digests checked", len(rows), flush=True)
for lib in (a.before, a.after):
    print("Resolving clients against", lib, flush=True)
    for line in command(["ldd", a.bin / "pngwritebench-old-client"], lib).splitlines():
        if "libpng" in line or "libz." in line:
            print(line.strip(), flush=True)
            if "libpng" in line and str(lib) not in line:
                raise SystemExit("Wrong library resolved")
with tempfile.TemporaryDirectory(dir=a.scratch) as work:
    work = Path(work)
    ref = work / "trace"
    mode = [("default", [], images)]
    if not a.quick:
        mode += [
            ("whole", ["--image"], images),
            ("simple", ["--simple"], primary),
            ("fast", ["--simple", "--fast"], primary),
            ("flush", ["--flush=13"], primary),
        ]
    if a.extended:
        mode += [
            ("level1", ["--level=1"], locked),
            ("level3", ["--level=3"], locked),
            ("level6", ["--level=6"], locked),
            ("explicit-default", ["--level=-1"], locked),
            ("grow", ["--grow"], locked),
            ("count", ["--count"], locked),
            ("bgr", ["--bgr"], locked),
            ("bgr-sub-fast", ["--bgr", "--filter=16", "--level=1"], locked),
        ]
        mode += [
            ("filter" + str(k), ["--filter=" + str(k)], locked)
            for k in [0, 1, 2, 3, 4, 8, 16, 32, 56, 64, 128, 248]
        ]
    for label, flags, files in mode:
        outputs = []
        for i, lib in enumerate([a.before, a.after]):
            out = work / ("files" + str(i))
            out.mkdir(exist_ok=True)
            save = ["--dir=" + str(out)] if label == "default" else []
            oracle = ("--compare=" if i else "--record=") + str(ref)
            result = command(
                [a.bin / "pngwritebench-old-client", *flags, *save, oracle, *files], lib
            )
            parsed = list(csv.DictReader(result.splitlines()))
            if len(parsed) != len(files):
                raise SystemExit("Short run")
            outputs.append(sum(int(r["output_bytes"]) for r in parsed))
            if label == "default":
                print(command([a.bin / "validate", out, *files]).strip(), flush=True)
        if outputs[0] != outputs[1]:
            raise SystemExit("Size changed")
        print(
            label,
            "files",
            len(files),
            "bytes",
            outputs[0],
            "trace",
            digest(ref),
            "identical",
            flush=True,
        )
    for i, lib in enumerate([a.before, a.after]):
        path = work / ("sequence" + str(i))
        profile = a.images / "test.icc"
        print(
            command(
                [
                    a.bin / "sequences-old-client",
                    path,
                    profile if profile.exists() else "-",
                    a.cases,
                ],
                lib,
            ).strip(),
            flush=True,
        )
    command(["cmp", work / "sequence0", work / "sequence1"])
    print("Sequence trace", digest(work / "sequence0"), "identical", flush=True)
