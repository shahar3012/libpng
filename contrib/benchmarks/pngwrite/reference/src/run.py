"""Replay unflushed, fixed-representation RGB8/RGBA8 rows. Linux only."""

import argparse
import csv
import ctypes as ct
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

if not __debug__:
    raise SystemExit("Run validation with assertions enabled")

p = argparse.ArgumentParser(description=__doc__)
for k in ("bin", "system_replay", "traces", "index", "out"):
    p.add_argument(k, type=Path)
p.add_argument("--cpu", type=int, default=1)
p.add_argument("--verify-only", action="store_true")
root = Path(__file__).resolve().parents[2]
p.add_argument("--manifest", type=Path, default=root / "manifest.csv")
a = p.parse_args()
os.sched_setaffinity(0, {a.cpu})
a.out.mkdir(parents=True, exist_ok=True)
cases = {}
for row in csv.DictReader(a.manifest.open()):
    if row["split"] == "test":
        assert row["depth"] == "8" and row["interlace"] == "0"
        bpp = {"2": 3, "6": 4}[row["color"]]
        cases[row["id"] + ".png"] = (int(row["width"]), int(row["height"]), bpp)
meta = {
    r["file"]: r
    for r in csv.DictReader(a.index.open())
    if r["mode"] == "default" and r["file"] in cases
}
assert len(cases) == len(meta) == 60
modes = ["ultra-plain-2048"]
for level in ["fast", "balance"]:
    modes.extend(
        level + "-" + arm + "-2048" for arm in ("plain", "row", "layout", "both")
    )
    modes.extend(level + "-both-" + str(k) for k in (32, 64, 128, 384))
tools = ct.CDLL("libdeflate.so.0")
alloc = tools.libdeflate_alloc_decompressor
alloc.restype = ct.c_void_p
alloc.argtypes = []
free = tools.libdeflate_free_decompressor
free.argtypes = [ct.c_void_p]
free.restype = None
unpack = tools.libdeflate_zlib_decompress_ex
ptr, size = ct.c_void_p, ct.c_size_t
unpack.argtypes = [ptr, ptr, size, ptr, size, ct.POINTER(size), ct.POINTER(size)]
unpack.restype = ct.c_int


def verify(output, profiles):
    subprocess.run(
        [a.system_replay, "--save=" + str(output), *cases],
        env=dict(os.environ, PNG_CAPTURE_DIR=str(a.traces)),
        stdout=subprocess.DEVNULL,
        check=True,
    )
    decoder = alloc()
    assert decoder
    try:
        for name, (w, h, bpp) in cases.items():
            trace = (a.traces / (name + ".rows")).read_bytes()
            assert hashlib.sha256(trace).hexdigest() == meta[name]["trace_sha256"]
            assert trace[:8] == b"PNGRW01\n"
            l, method, window, memory, strategy, buf = struct.unpack_from(
                ">6I", trace, 8
            )
            assert l == 0 and method == 8 and 8 <= window <= 15 and buf == 8192
            assert memory == int(meta[name]["mem"])
            assert strategy == int(meta[name]["strategy"])
            stream = (output / (name + ".zlib")).read_bytes()
            rows = []
            start = 32
            for y in range(h):
                n, sync = struct.unpack_from(">II", trace, start)
                assert sync == 0 and n == w * bpp + 1
                data = trace[start + 8 : start + 8 + n]
                assert len(data) == n and data[0] <= 4
                rows.append(data)
                start += 8 + n
            assert trace[start:] == struct.pack(">II", 0, 4)
            raw = b"".join(rows)
            assert len(raw) == int(meta[name]["bytes"])
            assert len(stream) == int(meta[name]["compressed_bytes"])
            dst = ct.create_string_buffer(len(raw))
            for m in modes:
                prof = profiles[name, m]
                compressed = (output / f"{name}.{m}.z").read_bytes()
                assert len(compressed) == int(prof["output_bytes"])
                inflater = zlib.decompressobj()
                check = inflater.decompress(compressed) + inflater.flush()
                assert check == raw and inflater.eof and not inflater.unused_data
                consumed, written = size(), size()
                code = unpack(
                    decoder,
                    compressed,
                    len(compressed),
                    dst,
                    len(dst),
                    ct.byref(consumed),
                    ct.byref(written),
                )
                assert code == 0 and consumed.value == len(compressed)
                assert written.value == len(raw) and dst.raw == raw
                prof["matches_zlib"] = int(compressed == stream)
                prof["sha256"] = hashlib.sha256(compressed).hexdigest()
    finally:
        free(decoder)


def execute(kind, output, names, variants):
    inputs = [",".join([name, *map(str, cases[name])]) for name in names]
    rc = subprocess.run(
        [a.bin / kind, a.traces, output, ",".join(variants), *inputs],
        text=True,
        stdout=subprocess.PIPE,
        check=True,
    )
    data = list(csv.DictReader(io.StringIO(rc.stdout)))
    assert [(r["file"], r["mode"]) for r in data] == [
        (f, m) for f in names for m in variants
    ]
    return data


def baseline(names):
    env = dict(os.environ, PNG_CAPTURE_DIR=str(a.traces))
    rc = subprocess.run(
        [a.system_replay, *names],
        text=True,
        stdout=subprocess.PIPE,
        check=True,
        env=env,
    )
    data = list(csv.DictReader(io.StringIO(rc.stdout)))
    assert [r["file"] for r in data] == names
    for r in data:
        ref = meta[r["file"]]
        assert (
            ref["compressed_bytes"] == r["output_bytes"]
            and ref["bytes"] == r["raw_bytes"]
        )
        assert r["syncs"] == "0"
        r["mode"] = "system"
    return data


def save(name, rows):
    with (a.out / (name + ".csv")).open("w", newline="") as out:
        writer = csv.DictWriter(out, fieldnames=rows[0], lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)


profiles = {}
times = defaultdict(list)
measurements = []
with tempfile.TemporaryDirectory() as tmp:
    directory = Path(tmp)
    names = list(cases)
    for r in execute("profile", directory, names, modes):
        profiles[r["file"], r["mode"]] = r
    verify(directory, profiles)
    if a.verify_only:
        recorded = list(csv.DictReader((a.out / "profile.csv").open()))
        assert len(profiles) == len(recorded)
        for row in recorded:
            new = profiles[row["file"], row["mode"]]
            assert row["sha256"] == new["sha256"]
            assert row["matches_zlib"] == str(new["matches_zlib"])
        print(
            "matched stored hashes and C zlib comparisons for", len(recorded), "streams"
        )
        raise SystemExit(0)
    save("profile", list(profiles.values()))
    print("verified with zlib and libdeflate", len(profiles), "streams", flush=True)
    rng = random.Random(20261226)
    for iteration in range(8):
        rng.shuffle(names)
        variants = modes if iteration % 2 else modes[::-1]
        rows = baseline(names) if iteration % 2 else []
        rows.extend(execute("time", directory, names, variants))
        if not iteration % 2:
            rows.extend(baseline(names))
        for r in rows:
            key = r["file"], r["mode"]
            if r["mode"] != "system":
                assert profiles[key]["output_bytes"] == r["output_bytes"]
            if iteration:
                times[key].append(int(r["encode_ns"]))
            measurements.append(
                dict(
                    iteration=iteration,
                    **{
                        k: r[k]
                        for k in (
                            "file",
                            "mode",
                            "raw_bytes",
                            "output_bytes",
                            "batch",
                            "encode_ns",
                        )
                    },
                )
            )
        print("finished pass", iteration, flush=True)
save("raw", measurements)
summary = []
for m in ["system", *modes]:
    assert all(len(times[f, m]) == 7 for f in cases)
    seconds = sum(statistics.median(times[f, m]) for f in cases) / 1e9
    if m == "system":
        total = base_size = sum(int(r["compressed_bytes"]) for r in meta.values())
        base_time = seconds
        matching = len(cases)
        peak = first = payload = full = ""
    else:
        data = [profiles[f, m] for f in cases]
        total = sum(int(r["output_bytes"]) for r in data)
        matching = sum(r["matches_zlib"] for r in data)
        peak = max(int(r["peak_bytes"]) for r in data)
        first = int(statistics.median(int(r["first_ns"]) for r in data))
        payload = int(statistics.median(int(r["payload_ns"]) for r in data))
        full = int(
            statistics.median(int(r["buffer_ns"]) for r in data if int(r["buffer_ns"]))
        )
    summary.append(
        {
            "mode": m,
            "files": len(cases),
            "seconds": round(seconds, 6),
            "speedup": round(base_time / seconds, 5),
            "compressed_bytes": total,
            "size_percent": round(100 * (total / base_size - 1), 4),
            "identical_streams": matching,
            "max_peak_bytes": peak,
            "median_first_ns": first,
            "median_payload_ns": payload,
            "median_first_8192_ns": full,
        }
    )
save("summary", summary)
