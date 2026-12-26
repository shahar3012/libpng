"""Compare name to ordinal mappings on local PE32+ libpng DLL builds."""
import argparse
from pathlib import Path
import struct


def exports(path, machine):
    data = path.read_bytes()
    def value(kind, pos):
        return struct.unpack_from("<" + kind, data, pos)[0]

    pe = value("I", 60)
    assert data[pe:pe+4] == b"PE\0\0"
    assert value("H", pe+4) == machine
    count = value("H", pe+6)
    optional = pe+24
    assert value("H", optional) == 0x20b
    first = optional + value("H", pe+20)

    def offset(address):
        for section in range(count):
            entry = first+40*section
            start, size, raw = struct.unpack_from("<III", data, entry+12)
            if start <= address < start+size:
                return raw+(address-start)
        raise ValueError("Invalid data address")

    table = offset(value("I", optional+112))
    base, slots, names, functions, labels, ordinals = struct.unpack_from(
        "<IIIIII", data, table+16
    )
    result = {}
    for pos in range(names):
        index = value("H", offset(ordinals)+pos*2)
        assert index < slots and value("I", offset(functions)+index*4) != 0
        start = offset(value("I", offset(labels)+pos*4))
        name = data[start:data.index(0, start)].decode("ascii")
        assert name not in result
        result[name] = base + index
    assert "png_write_row" in result and len(result) >= 250
    return base, slots, result


if not __debug__:
    raise SystemExit("Enable Python assertions")
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("arch", choices=["aarch64", "x86_64"])
parser.add_argument("parent", type=Path)
parser.add_argument("candidate", type=Path)
args = parser.parse_args()
target = {"aarch64": 0xaa64, "x86_64": 0x8664}[args.arch]
before = exports(args.parent, target)
after = exports(args.candidate, target)
assert before == after
print(args.arch, args.parent.name, len(before[2]), "export names and ordinals matched")
