"""Compare actual GD, Qt and OpenCV saves, and summarize their output filters."""

import argparse
import csv
import hashlib
import subprocess
import tempfile
import zlib
from collections import Counter
from pathlib import Path

if not __debug__:
    raise SystemExit("Run validation with Python assertions enabled")


def filters(data):
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("bad PNG")
    width = int.from_bytes(data[16:20], "big")
    height = int.from_bytes(data[20:24], "big")
    depth, color, _, _, interlace = data[24:29]
    assert interlace == 0
    stride = (width * depth * {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[color] + 7) // 8 + 1
    pos = 8
    idat = []
    while pos < len(data):
        n = int.from_bytes(data[pos : pos + 4], "big")
        ct = data[pos + 4 : pos + 8]
        assert zlib.crc32(data[pos + 4 : pos + 8 + n]) == int.from_bytes(
            data[pos + 8 + n : pos + 12 + n], "big"
        )
        if ct == b"IDAT":
            idat.append(data[pos + 8 : pos + 8 + n])
        pos += n + 12
    raw = zlib.decompress(b"".join(idat))
    assert len(raw) == stride * height
    return Counter(raw[::stride]), (depth, color)


p = argparse.ArgumentParser(description=__doc__)
for name in ("apps", "images", "before", "after", "scratch"):
    p.add_argument(name, type=Path)
p.add_argument(
    "--manifest",
    type=Path,
    default=Path(__file__).resolve().parent.parent / "manifest.csv",
)
a = p.parse_args()
files = [
    a.images / (r["id"] + ".png")
    for r in csv.DictReader(a.manifest.open())
    if r["split"] != "mixed"
]
a.scratch.mkdir(parents=True, exist_ok=True)
for api in ("gd", "qt", "cv"):
    with tempfile.TemporaryDirectory(dir=a.scratch) as d:
        outputs = []
        for tag, lib in [("parent", a.before), ("candidate", a.after)]:
            dest = Path(d) / tag
            dest.mkdir()
            cmd = [a.apps / api / tag, "--dir=" + str(dest), *files]
            proc = subprocess.run(cmd, check=True, capture_output=True, text=True)
            lines = proc.stderr.splitlines()
            print(api, tag, *lines[:8], sep="  ", flush=True)
            assert any(
                line.startswith("loaded " + str(lib.resolve()) + "/") for line in lines
            )
            outputs.append(dest)
        counts = Counter()
        kinds = Counter()
        total = 0
        h = hashlib.sha256()
        for f in files:
            blob = (outputs[0] / f.name).read_bytes()
            if blob != (outputs[1] / f.name).read_bytes():
                raise SystemExit("Output differs for " + api + " " + f.name)
            h.update(blob)
            total += len(blob)
            used, fmt = filters(blob)
            counts.update(used)
            kinds[fmt] += 1
        print(
            api,
            "verified",
            len(files),
            "files",
            total,
            "bytes, aggregate SHA256",
            h.hexdigest(),
            "filters",
            dict(counts),
            "depth/color",
            dict(kinds),
            flush=True,
        )
