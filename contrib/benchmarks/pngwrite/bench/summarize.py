"""Summaries from paired CSVs. Requires numpy, tested with 2.5.5."""

import argparse
import csv
import math
import statistics as st
from collections import defaultdict
from pathlib import Path

import numpy as np

if not __debug__:
    raise SystemExit("Run validation with Python assertions enabled")

cli = argparse.ArgumentParser(description=__doc__)
cli.add_argument("results", type=Path)
cli.add_argument("--passes", type=int, default=7)
args = cli.parse_args()
root = args.results
manifest = {r["id"] + ".png": r for r in csv.DictReader((root / "manifest.csv").open())}
out = root / "stats"
out.mkdir(exist_ok=True)
METRICS = (
    "encode_ns",
    "first_idat_ns",
    "peak_bytes",
    "allocations",
    "idats",
    "filter_ns",
    "deflate_ns",
    "callback_ns",
    "deflate_calls",
    "reset_calls",
    "end_calls",
    "init_calls",
    "sse2",
    "avx2",
    "avx512",
    "neon",
    "scalar_or_bypass",
    "fused",
    "repeated",
    "flushes",
    "none",
    "sub",
    "up",
    "average",
    "paeth",
)


def save(name, rows):
    if not rows:
        return
    with (out / (name + ".csv")).open("w", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=rows[0].keys(), lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)


def read(path, passes=args.passes):
    raw = defaultdict(lambda: defaultdict(list))
    base = {}
    records = []
    with path.open() as stream:
        for r in csv.DictReader(stream):
            if int(r["pass"]) == 0:
                continue
            f = r["file"]
            raw[r["implementation"]][f].append(r)
            fields = {
                k: int(r[k])
                for k in (
                    "width",
                    "height",
                    "depth",
                    "color",
                    "interlace",
                    "raw_bytes",
                    "output_bytes",
                )
            }
            if base.setdefault(f, fields) != fields:
                raise ValueError("case fields differ: " + f)
    med = {}
    for label, data in raw.items():
        med[label] = {}
        if set(data) != set(base):
            raise ValueError("missing input for " + label)
        for f, rows in data.items():
            ids = sorted(int(r["pass"]) for r in rows)
            if ids != list(range(1, passes + 1)):
                raise ValueError((path, label, f, ids))
            values = {
                k: st.median(int(row[k]) for row in rows)
                for k in METRICS
                if k in rows[0]
            }
            med[label][f] = dict(base[f], **values)
            records.append(dict(implementation=label, file=f, **values))
    assert "parent" in med and "candidate" in med
    return med, records


def groups(ids):
    yield "all", ids
    if not all(i in manifest for i in ids):
        yield from ((f[:-4], [f]) for f in ids)
        return
    for name, fn in [
        ("primary", lambda x: x["split"] != "mixed"),
        ("train", lambda x: x["split"] == "train"),
        ("validation", lambda x: x["split"] == "validation"),
        ("locked", lambda x: x["split"] == "test"),
        ("mixed-only", lambda x: x["split"] == "mixed"),
        ("palette", lambda x: x["color"] == "3"),
        ("packed", lambda x: int(x["depth"]) < 8),
        ("16-bit", lambda x: int(x["depth"]) == 16),
        ("interlaced", lambda x: x["interlace"] == "1"),
        ("tiny", lambda x: int(x["width"]) * int(x["height"]) <= 1024),
    ]:
        q = [f for f in ids if fn(manifest[f])]
        if q:
            yield name, q
    for cat in sorted({manifest[f]["category"] for f in ids}):
        q = [f for f in ids if manifest[f]["category"] == cat]
        yield cat, q
        qt = [f for f in q if manifest[f]["split"] == "test"]
        if qt:
            yield "locked-" + cat, qt


def bootstrap(files, old, new):
    # Resample intact source/template groups, within category. Preserve
    # sample pairing and use ratio of sums for each replicate.
    strata = defaultdict(lambda: defaultdict(lambda: [0.0, 0.0]))
    for f, a, b in zip(files, old, new):
        m = manifest.get(f, {"category": "synthetic", "group": f})
        pair = strata[m["category"]][m["group"]]
        pair[0] += a
        pair[1] += b
    rng = np.random.default_rng(20261226)
    n = 10000
    pairs = np.zeros((n, 2))
    count = 0
    for category, clusters in sorted(strata.items()):
        data = np.array([clusters[g] for g in sorted(clusters)], dtype=float)
        m = len(data)
        count += m
        # Limit memory use independently of the corpus size.
        for i in range(0, n, 500):
            sample = rng.integers(m, size=(500, m))
            pairs[i : i + 500] += data[sample].sum(axis=1)
    if count == 1:
        return count, "", ""
    lo, hi = np.percentile(pairs[:, 0] / pairs[:, 1], [2.5, 97.5])
    return count, round(lo, 5), round(hi, 5)


def latency(series, mode, label, old, new, name, ids):
    a = np.array([old[f]["encode_ns"] for f in ids], dtype=float)
    b = np.array([new[f]["encode_ns"] for f in ids], dtype=float)
    ratio = a / b
    px = sum(old[f]["width"] * old[f]["height"] for f in ids)
    output = sum(old[f]["output_bytes"] for f in ids)
    n, lo, hi = bootstrap(ids, a, b)
    return {
        "series": series,
        "mode": mode,
        "implementation": label,
        "group": name,
        "files": len(ids),
        "clusters": n,
        "pixels": px,
        "output_bytes": output,
        "parent_s": round(a.sum() / 1e9, 6),
        "candidate_s": round(b.sum() / 1e9, 6),
        "speedup": round(a.sum() / b.sum(), 5),
        "ci_low": lo,
        "ci_high": hi,
        "geometric_mean": round(math.exp(np.log(ratio).mean()), 5),
        "median_speedup": round(float(np.median(ratio)), 5),
        "p95_time_ratio": round(np.percentile(b / a, 95), 5),
        "slower_over_5pct": int((b / a > 1.05).sum()),
        "parent_median_ms": round(np.median(a) / 1e6, 6),
        "candidate_median_ms": round(np.median(b) / 1e6, 6),
        "parent_p95_ms": round(np.percentile(a, 95) / 1e6, 6),
        "candidate_p95_ms": round(np.percentile(b, 95) / 1e6, 6),
        "parent_MPix_s": round(px * 1e3 / a.sum(), 4),
        "candidate_MPix_s": round(px * 1e3 / b.sum(), 4),
    }


def profile(series, label, measured, regular, name, ids):
    stages = ["filter_ns", "deflate_ns", "callback_ns", "encode_ns"]

    def values(k):
        return [measured[f][k] for f in ids]

    agg = {k: sum(values(k)) for k in stages}
    first = values("first_idat_ns")
    path = ["sse2", "avx2", "avx512", "neon", "scalar_or_bypass"]
    winners = ["none", "sub", "up", "average", "paeth"]
    for f in ids:
        sample = measured[f]
        if sum(sample[k] for k in path) != sum(sample[k] for k in winners):
            raise ValueError(f)
    counters = (
        path
        + winners
        + [
            "idats",
            "fused",
            "repeated",
            "deflate_calls",
            "init_calls",
            "reset_calls",
            "end_calls",
        ]
    )
    total = sum(regular[f]["encode_ns"] for f in ids)
    return dict(
        series=series,
        implementation=label,
        group=name,
        images=len(ids),
        **{k.replace("_ns", "_s"): round(val / 1e9, 7) for k, val in agg.items()},
        filter_fraction=round(agg["filter_ns"] / agg["encode_ns"], 6),
        deflate_fraction=round(agg["deflate_ns"] / agg["encode_ns"], 6),
        profile_to_regular=round(agg["encode_ns"] / total, 5),
        first_idat_median_ms=round(st.median(first) / 1e6, 6),
        first_idat_p95_ms=round(np.percentile(first, 95) / 1e6, 6),
        max_peak_bytes=max(values("peak_bytes")),
        max_allocs=max(values("allocations")),
        images_no_vector=sum(not any(measured[f][k] for k in path[:4]) for f in ids),
        **{k: sum(values(k)) for k in counters},
    )


no_vectors = {}
times = []
widths = []
stages = []
per_file = []
for series in ["18", "16", "1659"]:
    path = root / "raw" / ("all" + series + ".csv")
    if not path.exists():
        continue
    med, records = read(path)
    q = list(med["parent"])
    for f in q:
        row = {
            "series": series,
            "file": f,
            "category": manifest[f]["category"],
            "split": manifest[f]["split"],
            "cluster": manifest[f]["group"],
        }
        for label in ["parent", "candidate", "scalar"]:
            row[label + "_ns"] = med[label][f]["encode_ns"] if label in med else ""
        row["speedup"] = round(row["parent_ns"] / row["candidate_ns"], 6)
        row["bytes"] = med["parent"][f]["output_bytes"]
        per_file.append(row)
    for name, ids in groups(q):
        for label, new in med.items():
            if label != "parent":
                t = latency(series, "classic", label, med["parent"], new, name, ids)
                times.append(t)
                if (
                    name in ("all", "primary", "locked", "mixed-only")
                    and label == "candidate"
                ):
                    print(series, name, t["speedup"], t["ci_low"], t["ci_high"])
        if "sse2" in med and "avx2" in med:
            for base, label in (
                ("sse2", "avx2"),
                ("sse2", "candidate"),
                ("avx2", "candidate"),
            ):
                widths.append(
                    latency(series, base, label, med[base], med[label], name, ids)
                )
    path = root / "raw" / ("profile" + series + ".csv")
    if not path.is_file():
        continue
    prof, _ = read(path)
    for f in q:
        for k in [
            "peak_bytes",
            "allocations",
            "idats",
            "deflate_calls",
            "init_calls",
            "reset_calls",
            "end_calls",
            "none",
            "sub",
            "up",
            "average",
            "paeth",
            "output_bytes",
        ]:
            if prof["parent"][f][k] != prof["candidate"][f][k]:
                raise ValueError((series, f, k))
    no_vector = [
        f
        for f in q
        if not any(prof["candidate"][f][k] for k in ["sse2", "avx2", "avx512", "neon"])
    ]
    no_vectors[series] = set(no_vector)
    if no_vector:
        times.append(
            latency(
                series,
                "classic",
                "candidate",
                med["parent"],
                med["candidate"],
                "no-vector",
                no_vector,
            )
        )
    for name, ids in groups(q):
        for label, data in sorted(prof.items()):
            stages.append(profile(series, label, data, med[label], name, ids))

save("default", times)
save("widths", widths)
save("profile", stages)
save("per-image", per_file)
controls = []
for folder in ["controls", "apps", "zlib", "zlib-ng", "fallback"]:
    for path in sorted((root / "raw" / folder).glob("*.csv")):
        series = path.stem[-2:]
        mode = folder + "/" + path.stem[:-2].rstrip("-")
        med, _ = read(path, passes=21 if folder == "fallback" else args.passes)
        if folder == "fallback" and series in no_vectors:
            nv = sorted(no_vectors[series].intersection(med["parent"]))
            if nv:
                controls.append(
                    latency(
                        series,
                        mode,
                        "candidate",
                        med["parent"],
                        med["candidate"],
                        "no-vector",
                        nv,
                    )
                )
        for name, ids in groups(list(med["parent"])):
            if name not in (
                "all",
                "screens",
                "charts",
                "ui",
                "tiny",
                "packed",
                "palette",
                "interlaced",
                "16-bit",
            ):
                continue
            controls.append(
                latency(
                    series,
                    mode,
                    "candidate",
                    med["parent"],
                    med["candidate"],
                    name,
                    ids,
                )
            )
save("controls", controls)
synthetic = []
for p in sorted((root / "raw").glob("synthetic*.csv")):
    med, _ = read(p)
    for name, ids in groups(list(med["parent"])):
        synthetic.append(
            latency(
                p.stem[-2:],
                "synthetic",
                "candidate",
                med["parent"],
                med["candidate"],
                name,
                ids,
            )
        )
save("synthetic", synthetic)

path = root / "raw/kernels.csv"
if path.is_file():
    data = defaultdict(lambda: defaultdict(list))
    for r in csv.DictReader(path.open()):
        if int(r["pass"]):
            key = (int(r["bytes"]), int(r["bpp"]), r["pattern"])
            data[key][r["implementation"]].append(
                int(r["elapsed_ns"]) / int(r["turns"]) / int(r["bytes"])
            )
    med = {
        k: {b: st.median(t) for b, t in series.items()} for k, series in data.items()
    }
    rows = []
    for low, high in [
        (0, 12),
        (12, 17),
        (17, 20),
        (20, 36),
        (36, 64),
        (64, 128),
        (128, 256),
        (256, 512),
        (512, 1024),
        (1024, 4096),
        (4096, 65537),
        (512, 65537),
    ]:
        for kind in [
            "all",
            "zero",
            "repeated",
            "noise",
            "ramp",
            "edges",
            "sparse",
            "photo",
        ]:
            keys = [
                k for k in med if low <= k[0] < high and (kind == "all" or kind == k[2])
            ]
            if not keys:
                continue
            vals = {
                b: round(st.median(med[k][b] for k in keys), 6)
                for b in sorted(med[keys[0]])
            }
            rows.append(
                dict(
                    from_bytes=low,
                    through_bytes=high - 1,
                    pattern=kind,
                    cases=len(keys),
                    **vals,
                )
            )
    save("kernels-ns-per-byte", rows)
