"""Test tools/list_disc.py on small disc images built here. No game data is needed."""

import io
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))
from list_disc import DiscError, File, read_files

TABLE = 0x440
NAMES = b"a.bin\0folder\0b.bin\0inner\0c.bin\0"
ENTRIES = [
    (1, 0, 0, 6),
    (0, 0, 0x600, 4),   # a.bin
    (1, 6, 0, 5),       # folder, ends before entry 5
    (0, 13, 0x610, 8),  # folder/b.bin
    (1, 19, 2, 5),      # folder/inner, empty
    (0, 25, 0x620, 0),  # c.bin, back in the root
]


def image(entries=ENTRIES, names=NAMES, table_size=None, magic=0xC2339F3D, length=0x700):
    table = b"".join(struct.pack(">3I", kind << 24 | name, start, size)
                     for kind, name, start, size in entries) + names
    data = bytearray(length)
    struct.pack_into(">I", data, 0x1C, magic)
    struct.pack_into(">2I", data, 0x424, TABLE, len(table) if table_size is None else table_size)
    data[TABLE:TABLE + len(table)] = table
    return io.BytesIO(bytes(data[:length]))


def changed(index, **fields):
    entries = [dict(zip(("kind", "name", "start", "size"), entry)) for entry in ENTRIES]
    entries[index].update(fields)
    return image([tuple(entry.values()) for entry in entries])


class ListDiscTest(unittest.TestCase):
    def test_paths_offsets_and_sizes(self):
        self.assertEqual(read_files(image()), [
            File("a.bin", 0x600, 4), File("folder/b.bin", 0x610, 8), File("c.bin", 0x620, 0)])

    def test_file_may_end_exactly_at_the_end(self):
        self.assertEqual(read_files(changed(1, start=0x6FC))[0].offset, 0x6FC)

    def test_damaged_images(self):
        cases = {
            "empty": io.BytesIO(),
            "short header": io.BytesIO(bytes(0x43F)),
            "wrong magic": image(magic=0),
            "table too small": image(table_size=11),
            "table past the end": image(table_size=0x2C1),
            "table huge": image(table_size=0xFFFFFFFF),
            "root is a file": changed(0, kind=0),
            "no entries": changed(0, size=0),
            "too many entries": changed(0, size=0xFFFFFFFF),
            "file past the end": changed(1, start=0x6FD),
            "file offset overflow": changed(1, start=0xFFFFFFFF, size=0xFFFFFFFF),
            "unknown type": changed(1, kind=2),
            "folder ends before it starts": changed(2, size=2),
            "folder ends after its parent": changed(4, size=6),
            "name past the table": changed(1, name=0xFFFFFF),
            "name without an end": image(names=NAMES[:-1], table_size=6 * 12 + len(NAMES) - 1),
            "name with a slash": image(names=NAMES.replace(b"a.bin", b"../in")),
            "name is dots": image(names=NAMES.replace(b"a.bin\0", b"..\0in\0")),
        }
        for name, disc in cases.items():
            with self.subTest(name), self.assertRaises(DiscError):
                read_files(disc)


if __name__ == "__main__":
    unittest.main()
