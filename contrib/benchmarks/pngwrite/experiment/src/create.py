"""Build a private, uninstalled experiment from an exact zlib Git revision."""

import argparse
import os
import subprocess
from pathlib import Path

p = argparse.ArgumentParser(description=__doc__)
p.add_argument("source", type=Path)
p.add_argument("out", type=Path)
p.add_argument("--version", choices=("1.3.1", "1.4"), default="1.4")
p.add_argument("--stock", action="store_true")
p.add_argument("--match", action="store_true")
p.add_argument("--adler", action="store_true")
p.add_argument("--runs", action="store_true")
p.add_argument("--filtered", action="store_true")
p.add_argument("--enhanced", action="store_true")
p.add_argument("--flags", default="")
args = p.parse_args()
if args.stock and any(
    (args.enhanced, args.match, args.adler, args.runs, args.filtered, args.flags)
):
    p.error("--stock requires unmodified sources and flags")
if args.enhanced:
    args.match = args.adler = args.runs = args.filtered = True
if args.filtered and not args.match:
    p.error("--filtered requires --match")
root = Path(__file__).resolve().parent
base = {
    "1.3.1": "51b7f2abdade71cd9bb0e7a373ef2610ec6f9daf",
    "1.4": "99623ef7097352da7993ba614161fd6a311e046e",
}[args.version]
required = {"avx512f", "avx512bw", "avx512_vnni"}
if not required.issubset(Path("/proc/cpuinfo").read_text().split()):
    raise SystemExit("Requires AVX-512F, BW and VNNI")
tmp = args.out.resolve()
src = tmp / "source"
src.mkdir(parents=True)
arc = subprocess.check_output(["git", "-C", args.source, "archive", base])
subprocess.run(["tar", "xf", "-", "-C", src], input=arc, check=True)


def put(filename, kind, before, insert):
    path = src / filename
    source = path.read_text()
    pos = source.index(before)
    head = "/* Modified benchmark-only zlib copy. See LICENSE. */\n"
    source = source[:pos] + (root / (kind + ".h")).read_text() + "\n" + source[pos:]
    source = source.replace(before, before + "\n" + insert, 1)
    path.write_text(head + source)


if args.match:
    put(
        "deflate.c",
        "lz",
        "local uInt longest_match(deflate_state *s, IPos cur_match) {",
        """    if (s->lookahead >= MAX_MATCH && s->prev_length > 0 &&
        s->prev_length < MAX_MATCH && s->nice_match <= MAX_MATCH)
        return exact_full_match(s, cur_match);""",
    )
if args.filtered:
    file = src / "deflate.c"
    text = file.read_text()
    slow = "local block_state deflate_slow(deflate_state *s, int flush) {"
    head, body = text.split(slow)
    call = "            s->match_length = longest_match (s, hash_head);"
    assert body.count(call) == 1
    body = body.replace(
        call,
        """            if (s->strategy == Z_FILTERED && s->nice_match >= 6 &&
                s->nice_match <= MAX_MATCH && s->lookahead >= MAX_MATCH &&
                s->prev_length < MAX_MATCH)
                s->match_length = filtered_match(s, hash_head);
            else
                s->match_length = longest_match (s, hash_head);""",
    )
    file.write_text(head + (root / "filtered.h").read_text() + "\n" + slow + body)
if args.runs:
    file = src / "deflate.c"
    text = file.read_text()
    token = "            s->prev_length -= 2;"
    assert text.count(token) == 1
    text = text.replace(token, token + (root / "run.h").read_text())
    if not args.match:
        text = "/* Modified benchmark-only zlib copy. See LICENSE. */\n" + text
    file.write_text(text)
if args.adler:
    put(
        "adler32.c",
        "adler",
        "uLong ZEXPORT adler32_z(uLong adler, const Bytef *buf, z_size_t len) {",
        "",
    )
    file = src / "adler32.c"
    text = file.read_text()
    i = text.index("    /* do length NMAX blocks")
    text = (
        text[:i]
        + """    while (len >= 128) {
        unsigned blocks = len < NMAX ? (unsigned)(len / 64) : NMAX / 64;
        update_adler_vectors(&adler, &sum2, buf, blocks);
        len -= 64 * blocks;
        buf += 64 * blocks;
    }

"""
        + text[i:]
    )
    file.write_text(text)
if args.enhanced:
    file = src / "deflate.c"
    text = file.read_text()
    head, body = text.split(slow)
    body = body.replace(
        "    IPos hash_head;",
        """    cached_chains cache;
    memset(cache.start, 0, sizeof cache.start);
    IPos hash_head;""",
        1,
    )
    body = body.replace(
        "            fill_window(s);",
        """            fill_window(s);
            memset(cache.start, 0, sizeof cache.start);""",
        1,
    )
    body = body.replace(
        "                s->match_length = filtered_match(s, hash_head);",
        """                s->match_length = s->max_chain_length == 128 ?
                    cached_match(s, hash_head, &cache) :
                    filtered_match(s, hash_head);""",
    )
    start = body.index("            do {", body.index("s->prev_length -= 2;"))
    end = body.index("            s->match_available = 0;", start)
    body = body[:start] + (root / "insert.h").read_text() + body[end:]
    assert body.count("cached_match(s, hash_head, &cache)") == 1
    file.write_text(head + (root / "cache.h").read_text() + "\n" + slow + body)
    file = src / "trees.c"
    text = file.read_text()
    start = text.index("local void compress_block(deflate_state *s, const ct_data *ltree,")
    end = text.index("    unsigned dist;", start)
    guard = "#if !defined(LIT_MEM) && !defined(ZLIB_DEBUG)\n"
    text = (
        "/* Modified benchmark-only zlib copy. See LICENSE. */\n"
        + text[:start]
        + "#include <stdint.h>\n#include <string.h>\n"
        + guard
        + (root / "bits.h").read_text()
        + "#endif\n"
        + text[start:end]
        + guard
        + "    pack_symbols(s, ltree, dtree);\n#else\n"
        + text[end:]
    )
    end_block = "    send_code(s, END_BLOCK, ltree);"
    assert text.count(end_block) == 1
    file.write_text(text.replace(end_block, "#endif\n" + end_block))
build = tmp / "build"
flags = "" if args.stock else "-mavx512f -mavx512bw -mavx512vnni " + args.flags
test_flags = (
    ["-DZLIB_BUILD_EXAMPLES=ON"] if args.version == "1.3.1"
    else ["-DZLIB_BUILD_TESTING=ON", "-DZLIB_INSTALL=ON"]
)
subprocess.run(
    [
        "cmake",
        "-S",
        src,
        "-B",
        build,
        "-DCMAKE_BUILD_TYPE=Release",
        "-DCMAKE_C_FLAGS=" + flags,
        *test_flags,
        "-DCMAKE_INSTALL_PREFIX=" + str(tmp / "local"),
    ],
    check=True,
)
subprocess.run(
    ["cmake", "--build", build, "-j" + os.environ.get("JOBS", "2")], check=True
)
subprocess.run(["ctest", "--test-dir", build, "--output-on-failure"], check=True)
