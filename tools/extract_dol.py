"""Check a GTEE01 revision 0 ISO, then extract and describe its main.dol."""

import argparse
import hashlib
import os
import struct
from pathlib import Path

ISO_SIZE = 1_459_978_240
DOL_SIZE = 2_129_568
DOL_SHA256 = "e2765ae86ea2073019bf19d4eaf391f6a6da4acdd8413417cfdc87666e4f2db9"


def extract():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("iso", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()

    if args.output.exists() and args.output.samefile(args.iso):
        raise SystemExit("the output would overwrite the disc image")
    with args.iso.open("rb") as iso:
        header = iso.read(0x440).ljust(0x440, b"\0")
        if header[:4] in (b"RVZ\1", b"WIA\1"):
            raise SystemExit("this is an RVZ or WIA file; convert it to a plain ISO first")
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
        dol = iso.read(0x100).ljust(0x100, b"\0")
        words = struct.unpack(">57I", dol[:0xE4])
        sections = [
            (f"text{i}" if i < 7 else f"data{i - 7}", words[i], words[18 + i], words[36 + i])
            for i in range(18)
            if words[36 + i]
        ]
        size = max((start + length for _, start, _, length in sections), default=0)
        if size != DOL_SIZE:
            raise SystemExit(f"main.dol: {size} bytes, expected {DOL_SIZE}; the disc image is damaged or modified")
        iso.seek(offset)
        dol = iso.read(size)
    if hashlib.sha256(dol).hexdigest() != DOL_SHA256:
        raise SystemExit("main.dol: wrong SHA-256; the disc image is damaged or modified")

    # Write a temporary file first, so that a full disk leaves no partial main.dol.
    args.output.parent.mkdir(parents=True, exist_ok=True)
    partial = args.output.with_name(args.output.name + ".part")
    try:
        partial.write_bytes(dol)
        os.replace(partial, args.output)
    except OSError:
        partial.unlink(missing_ok=True)
        raise
    print(f"main.dol: disc offset {offset:#x}, {size} bytes")
    print(f"sha256: {DOL_SHA256}")
    for name, start, address, length in sections:
        print(f"{name:6} file {start:#08x}  {address:#010x}-{address + length:#010x}  {length:#x}")
    print(f"bss    {words[54]:#010x}-{words[54] + words[55]:#010x}  {words[55]:#x}")
    print(f"entry  {words[56]:#010x}")


def main():
    try:
        extract()
    except OSError as error:
        raise SystemExit(f"extract_dol: {error}")


if __name__ == "__main__":
    main()
