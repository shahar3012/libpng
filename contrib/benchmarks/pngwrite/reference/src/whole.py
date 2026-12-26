"""Compare complete LastPNG and ordinary libpng saves on the 60 held-out files."""

import argparse
import csv
import hashlib
import io
import os
import random
import statistics
import struct
import subprocess
import tempfile
import zlib
from collections import defaultdict
from pathlib import Path

import numpy as np

if not __debug__:
    raise SystemExit("Run validation with Python assertions enabled")

p = argparse.ArgumentParser(description=__doc__)
for k in ("bin", "libpng_parent", "images", "out"):
    p.add_argument(k, type=Path)
p.add_argument("--cpu", type=int, default=1)
p.add_argument(
    "--manifest",
    type=Path,
    default=Path(__file__).resolve().parents[2] / "manifest.csv",
)
a = p.parse_args()
a.out.mkdir(parents=True, exist_ok=True)
os.sched_setaffinity(0, {a.cpu})
cases = {}
for r in csv.DictReader(a.manifest.open()):
    if r["split"] == "test":
        assert r["interlace"] == "0" and r["color"] in {"2", "6"} and r["depth"] == "8"
        name = r["id"] + ".png"
        assert hashlib.sha256((a.images / name).read_bytes()).hexdigest() == r["sha256"]
        cases[name] = r
assert len(cases) == 60
modes = [
    p + "-" + s for p in ["ultra", "fast", "balance"] for s in ["default", "exact"]
]


def png_header(path, source=False):
    data = path.read_bytes()
    assert data[:8] == b"\x89PNG\r\n\x1a\n"
    pos, chunks = 8, []
    while pos < len(data):
        n, kind = struct.unpack_from(">I4s", data, pos)
        assert pos + n + 12 <= len(data)
        assert (
            zlib.crc32(data[pos + 4 : pos + n + 8])
            == struct.unpack_from(">I", data, pos + n + 8)[0]
        )
        chunks.append(kind)
        pos += n + 12
        if kind == b"IEND":
            break
    # One pinned source has data after IEND. Require an exact end for
    # every emitted image and every other input.
    trailing = 978 if source and path.name == "083.png" else 0
    assert pos + trailing == len(data), path
    assert chunks[0] == b"IHDR" and chunks[-1] == b"IEND"
    if source:
        assert b"tRNS" not in chunks
    return data[16:29]


def outputs(paths, target):
    target.mkdir(exist_ok=True)
    subprocess.run([a.bin / "read", target, *paths], check=True)


def samples(path):
    data = path.read_bytes()
    header, pixels = data.split(b"\n", 1)
    w, h, c = map(int, header.split())
    assert c in [3, 4]
    array = np.frombuffer(pixels, dtype=np.uint8).reshape(h, w, c)
    if c == 3:
        array = np.concatenate((array, np.full((h, w, 1), 255, dtype=np.uint8)), axis=2)
    return array


def run(binary, args):
    call = subprocess.run([binary, *args], text=True, capture_output=True, check=True)
    return list(csv.DictReader(io.StringIO(call.stdout)))


def save(name, rows):
    with (a.out / (name + ".csv")).open("w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=rows[0].keys(), lineterminator="\n")
        w.writeheader()
        w.writerows(rows)


def stock(names):
    rows = run(a.libpng_parent, [a.images / n for n in names])
    assert [r["file"] for r in rows] == names
    for r in rows:
        r["mode"] = "system"
    return rows


times = defaultdict(list)
raw = []
results = {}
with tempfile.TemporaryDirectory() as temp:
    t = Path(temp)
    names = list(cases)
    for m in ["system", *modes]:
        (t / m).mkdir()
    original = [a.images / n for n in names]
    outputs(original, t / "native")
    run(a.libpng_parent, ["--dir=" + str(t / "system"), *original])
    run(a.bin / "whole", [t / "native", t, ",".join(modes), "record", *names])
    headers = {n: png_header(a.images / n, True) for n in names}
    for m in ["system", *modes]:
        outputs([t / m / n for n in names], t / "decoded")
        for n in names:
            src = samples(t / "native" / (n + ".raw"))
            dst = samples(t / "decoded" / (n + ".raw"))
            assert src.shape == dst.shape and np.array_equal(src[:, :, 3], dst[:, :, 3])
            different = np.any(src[:, :, :3] != dst[:, :, :3], axis=2)
            assert not np.any(different & (src[:, :, 3] != 0))
            hidden = int(np.count_nonzero(different))
            if m == "system" or m.endswith("-exact"):
                assert hidden == 0
            path = t / m / n
            header = png_header(path)
            data = path.read_bytes()
            results[m, n] = {
                "mode": m,
                "file": n,
                "output_bytes": len(data),
                "sha256": hashlib.sha256(data).hexdigest(),
                "depth": header[8],
                "color": header[9],
                "changed_ihdr": int(headers[n] != header),
                "changed_hidden_pixels": hidden,
                "matches_parent": int(data == (t / "system" / n).read_bytes()),
            }
        print(m, "decoded and checked", len(names), flush=True)
    save("files", list(results.values()))
    rng = random.Random(20261226)
    for iteration in range(8):
        rng.shuffle(names)
        variants = modes if iteration % 2 else modes[::-1]
        data = stock(names) if iteration % 2 else []
        data.extend(
            run(a.bin / "whole", [t / "native", t, ",".join(variants), "time", *names])
        )
        if not iteration % 2:
            data.extend(stock(names))
        assert len(data) == len(results)
        for row in data:
            n, m = row["file"], row["mode"]
            assert int(row["output_bytes"]) == results[m, n]["output_bytes"]
            if iteration:
                times[m, n].append(int(row["encode_ns"]))
            raw.append(
                {
                    "iteration": iteration,
                    **{
                        k: row[k]
                        for k in (
                            "mode",
                            "file",
                            "raw_bytes",
                            "output_bytes",
                            "batch",
                            "encode_ns",
                        )
                    },
                }
            )
        print("finished", iteration, flush=True)
save("raw", raw)
report = []
for m in ["system", *modes]:
    assert all(len(times[m, n]) == 7 for n in cases)
    t = sum(statistics.median(times[m, n]) for n in cases)
    total = sum(results[m, n]["output_bytes"] for n in cases)
    if m == "system":
        base = t
        size = total
    report.append(
        {
            "mode": m,
            "files": len(cases),
            "seconds": round(t / 1e9, 6),
            "speedup": round(base / t, 5),
            "bytes": total,
            "size_percent": round(100 * (total / size - 1), 4),
            "changed_ihdr": sum(results[m, n]["changed_ihdr"] for n in cases),
            "changed_hidden_images": sum(
                results[m, n]["changed_hidden_pixels"] > 0 for n in cases
            ),
            "changed_hidden_pixels": sum(
                results[m, n]["changed_hidden_pixels"] for n in cases
            ),
            "byte_identical": sum(results[m, n]["matches_parent"] for n in cases),
        }
    )
save("summary", report)
