"""Write the two-instruction PowerPC test as a GameCube DOL."""

import argparse
import struct
from pathlib import Path


TEXT_ADDRESS = 0x80003100
HEADER_SIZE = 0x100
PROGRAM = struct.pack(">II", 0x3860002A, 0x4E800020)  # li r3, 42; blr


def main():
    header = bytearray(HEADER_SIZE)
    struct.pack_into(">I", header, 0x00, HEADER_SIZE)  # First text file offset
    struct.pack_into(">I", header, 0x48, TEXT_ADDRESS)  # First text address
    struct.pack_into(">I", header, 0x90, len(PROGRAM))  # First text size
    struct.pack_into(">I", header, 0xE0, TEXT_ADDRESS)  # Entry point

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "output",
        nargs="?",
        type=Path,
        default=Path(__file__).resolve().parents[1] / "build" / "smoke.dol",
    )
    output = parser.parse_args().output
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(header + PROGRAM)
    print(output)


if __name__ == "__main__":
    main()
