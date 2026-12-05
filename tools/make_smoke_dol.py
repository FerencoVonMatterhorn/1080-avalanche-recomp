"""Build a minimal GameCube DOL containing an original PowerPC test program."""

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

    output = Path(__file__).resolve().parents[1] / "build" / "smoke.dol"
    output.parent.mkdir(exist_ok=True)
    output.write_bytes(header + PROGRAM)
    print(output)


if __name__ == "__main__":
    main()
