"""Check a GTEE01 revision 0 ISO, then extract and describe its main.dol."""

import argparse
import hashlib
import struct
from pathlib import Path

ISO_SIZE = 1_459_978_240


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("iso", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()

    with args.iso.open("rb") as iso:
        header = iso.read(0x440)
        checks = {
            "size": (args.iso.stat().st_size, ISO_SIZE),
            "game ID": (header[:6], b"GTEE01"),
            "revision": (header[7], 0),
            "magic": (header[0x1C:0x20].hex(), "c2339f3d"),
        }
        for name, (actual, expected) in checks.items():
            print(f"{name}: {actual} ({'ok' if actual == expected else 'WRONG'})")
            if actual != expected:
                raise SystemExit(f"{name}: expected {expected}")

        offset = struct.unpack_from(">I", header, 0x420)[0]
        iso.seek(offset)
        dol = iso.read(0x100)
        words = struct.unpack(">57I", dol[:0xE4])
        sections = [
            (f"text{i}" if i < 7 else f"data{i - 7}", words[i], words[18 + i], words[36 + i])
            for i in range(18)
            if words[36 + i]
        ]
        size = max(start + length for _, start, _, length in sections)
        iso.seek(offset)
        dol = iso.read(size)
    if len(dol) != size:
        raise SystemExit("main.dol is truncated")

    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(dol)
    print(f"main.dol: disc offset {offset:#x}, {size} bytes")
    print(f"sha256: {hashlib.sha256(dol).hexdigest()}")
    for name, start, address, length in sections:
        print(f"{name:6} file {start:#08x}  {address:#010x}-{address + length:#010x}  {length:#x}")
    print(f"bss    {words[54]:#010x}-{words[54] + words[55]:#010x}  {words[55]:#x}")
    print(f"entry  {words[56]:#010x}")


if __name__ == "__main__":
    main()
