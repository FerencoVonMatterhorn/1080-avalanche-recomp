"""List the files on a GameCube disc image: offset, size and path. The image is only read."""

import argparse
import re
import struct
import sys
from collections import namedtuple
from pathlib import Path

MAGIC = 0xC2339F3D
# Real file tables are far smaller; this keeps a broken header from filling memory.
MAX_TABLE = 16 * 1024 * 1024

File = namedtuple("File", "path offset size")


class DiscError(Exception):
    """The image is not a GameCube disc, or its file table is damaged."""


def read_files(iso):
    """Return the files in table order, or raise DiscError."""
    iso.seek(0, 2)
    image_size = iso.tell()
    iso.seek(0)
    header = iso.read(0x440)
    if len(header) != 0x440:
        raise DiscError("the image is too short for a disc header")
    if struct.unpack_from(">I", header, 0x1C)[0] != MAGIC:
        raise DiscError("the GameCube disc magic is missing (is this a plain ISO?)")

    table_offset, table_size = struct.unpack_from(">2I", header, 0x424)
    if not 12 <= table_size <= MAX_TABLE or table_offset + table_size > image_size:
        raise DiscError(f"bad file table: offset {table_offset:#x}, size {table_size:#x}")
    iso.seek(table_offset)
    table = iso.read(table_size)
    if len(table) != table_size:
        raise DiscError("the file table is truncated")

    root_kind, _, count = struct.unpack_from(">3I", table)
    if root_kind >> 24 != 1 or not 1 <= count <= table_size // 12:
        raise DiscError(f"bad root entry: {count} entries in {table_size} bytes")
    names = count * 12

    files = []
    folders = [(count, "")]  # (index after the folder's last entry, path)
    for index in range(1, count):
        while folders[-1][0] <= index:
            folders.pop()
        end, parent = folders[-1]
        kind, start, size = struct.unpack_from(">3I", table, index * 12)
        name_start = names + (kind & 0xFFFFFF)
        name_end = table.find(b"\0", name_start)
        if name_start >= table_size or name_end < 0:
            raise DiscError(f"entry {index}: its name is outside the table")
        name = table[name_start:name_end].decode("shift_jis", "backslashreplace")
        if name in ("", ".", "..") or "/" in name:
            raise DiscError(f"entry {index}: bad name {name!r}")
        path = parent + name
        if kind >> 24 == 0:
            if start + size > image_size:
                raise DiscError(f"entry {index}: {path!r} ends outside the image")
            files.append(File(path, start, size))
        elif kind >> 24 == 1:
            # For a folder, "size" is the index after its last entry.
            if not index < size <= end:
                raise DiscError(f"entry {index}: folder {path!r} has a bad end, {size}")
            folders.append((size, path + "/"))
        else:
            raise DiscError(f"entry {index}: unknown type {kind >> 24}")
    return files


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("iso", type=Path)
    parser.add_argument("--sort", choices=("table", "offset", "size", "path"), default="table")
    args = parser.parse_args()
    try:
        with args.iso.open("rb") as iso:
            files = read_files(iso)
    except (DiscError, OSError) as error:
        sys.exit(f"{args.iso}: {error}")
    if args.sort != "table":
        files.sort(key=lambda file: getattr(file, args.sort))
    for file in files:
        # A damaged name must not send control codes to the terminal.
        path = re.sub(r"[\x00-\x1f\x7f-\x9f]", "?", file.path)
        print(f"{file.offset:#010x} {file.size:>10} {path}")
    print(f"{len(files)} files, {sum(file.size for file in files)} bytes", file=sys.stderr)


if __name__ == "__main__":
    main()
