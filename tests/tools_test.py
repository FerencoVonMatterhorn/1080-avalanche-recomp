"""Test the disc tools on made-up input. No game data is needed."""

import contextlib
import hashlib
import importlib.util
import io
import os
import shutil
import struct
import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest import mock

TOOLS = Path(__file__).resolve().parents[1] / "tools"
CHUNK = 0x20000


def load(name):
    spec = importlib.util.spec_from_file_location(name, TOOLS / f"{name}.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class ToolTest(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.dir = Path(folder.name)

    def run_main(self, module, *args):
        """Run a tool in this process and return its error message, or None."""
        with mock.patch("sys.argv", ["tool", *map(str, args)]), contextlib.redirect_stdout(io.StringIO()):
            try:
                module.main()
            except SystemExit as stop:
                return str(stop.code)


class ExtractDol(ToolTest):
    def setUp(self):
        super().setUp()
        self.tool = load("extract_dol")
        dol = bytearray(0x140)
        for offset, value in ((0, 0x100), (0x48, 0x80003100), (0x90, 0x40), (0xE0, 0x80003100)):
            struct.pack_into(">I", dol, offset, value)
        self.dol = bytes(dol)
        image = bytearray(0x4000)
        image[:6] = b"GTEE01"
        image[0x1C:0x20] = bytes.fromhex("c2339f3d")
        struct.pack_into(">I", image, 0x420, 0x2000)
        image[0x2000:0x2140] = dol
        self.image = image
        self.iso, self.out = self.dir / "game.iso", self.dir / "dump" / "main.dol"
        for name, value in (("ISO_SIZE", 0x4000), ("DOL_SIZE", 0x140),
                            ("DOL_SHA256", hashlib.sha256(dol).hexdigest())):
            patch = mock.patch.object(self.tool, name, value)
            patch.start()
            self.addCleanup(patch.stop)

    def extract(self, image=None, out=None):
        self.iso.write_bytes(self.image if image is None else image)
        return self.run_main(self.tool, self.iso, out or self.out)

    def test_extracts(self):
        self.assertIsNone(self.extract())
        self.assertEqual(self.out.read_bytes(), self.dol)
        self.assertEqual([p.name for p in self.out.parent.iterdir()], ["main.dol"])

    def test_never_overwrites_the_disc_image(self):
        self.assertIn("overwrite", self.extract(out=self.iso))
        link = self.dir / "link.dol"
        os.link(self.iso, link)
        self.assertIn("overwrite", self.run_main(self.tool, self.iso, link))
        self.assertEqual(self.iso.read_bytes(), self.image)

    def test_rejects_wrong_images(self):
        def changed(offset, data):
            image = bytearray(self.image)
            image[offset:offset + len(data)] = data
            return image

        cases = {
            "empty": (b"", "size"),
            "short": (self.image[:-1], "size"),
            "RVZ": (b"RVZ\1" + bytes(0x100), "convert"),
            "Europe": (changed(3, b"P"), "game ID"),
            "revision": (changed(7, b"\1"), "revision"),
            "magic": (changed(0x1C, b"\0"), "magic"),
            "DOL outside the disc": (changed(0x420, b"\xff" * 4), "main.dol"),
            "no sections": (changed(0x2090, bytes(4)), "main.dol"),
            "huge section": (changed(0x2090, b"\xff" * 4), "main.dol"),
            "changed code": (changed(0x2100, b"\1"), "SHA-256"),
        }
        for name, (image, message) in cases.items():
            with self.subTest(name):
                self.assertIn(message, self.extract(image) or "")
                self.assertFalse(self.out.exists())

    def test_failed_write_keeps_the_old_file(self):
        self.out.parent.mkdir()
        self.out.write_bytes(b"old")
        with mock.patch.object(self.tool.os, "replace", side_effect=OSError("disk full")):
            self.assertIn("disk full", self.extract())
        self.assertEqual(self.out.read_bytes(), b"old")
        self.assertEqual(len(list(self.out.parent.iterdir())), 1)

    def test_missing_image(self):
        self.assertIn("nothing.iso", self.run_main(self.tool, self.dir / "nothing.iso", self.out))


def junk(seed, position, size):
    """Nintendo's disc padding, written from the format description."""
    words = list(struct.unpack(">17I", seed))
    while len(words) < 521:
        words.append((words[-17] << 23 ^ words[-16] >> 9 ^ words[-1]) & 0xFFFFFFFF)
    words = [w & 0xFF00FFFF | w >> 2 & 0x00FF0000 for w in words]
    stream = b""
    for round_ in range(4 + (position + size) // 2084 + 1):
        for i in range(521):
            words[i] ^= words[i - 32]  # A negative index is the previous round
        if round_ >= 3:
            stream += struct.pack(">521I", *words)
    return stream[position:position + size]


def make_rvz(groups, size, **change):
    """Build an uncompressed RVZ. Each group is (data, packed size)."""
    disc_header = b"GTEE01".ljust(0x80, b"\7")
    tables = 0x48 + 0xDC
    group_offset = tables + 24
    body, entries = b"", b""
    data_offset = (group_offset + 12 * len(groups) + 3) & ~3
    for data, packed in groups:
        entries += struct.pack(">III", (data_offset + len(body)) // 4, len(data) | change.get("flag", 0), packed)
        body += data + bytes(-len(data) % 4)
    h = bytearray(0x48)
    h[:4] = b"RVZ\1"
    struct.pack_into(">I", h, 12, 0xDC)
    struct.pack_into(">Q", h, 0x24, size)
    d = bytearray(0xDC)
    struct.pack_into(">IIII", d, 0, change.get("disc", 1), change.get("compression", 0), 0, change.get("chunk", CHUNK))
    d[0x10:0x90] = disc_header
    struct.pack_into(">IQI", d, 0xB4, 1, tables, 24)
    struct.pack_into(">IQI", d, 0xC4, len(groups), group_offset, 12 * len(groups))
    raw = struct.pack(">QQII", 0x80, (size - 0x80) % 2**64, 0, len(groups))
    return (h + d + raw + entries).ljust(data_offset, b"\0") + body, disc_header


def packed(*runs):
    data = b"".join(runs)
    return data, len(data)


def plain_run(data):
    return struct.pack(">I", len(data)) + data


def junk_run(seed, size):
    return struct.pack(">I", 0x80000000 | size) + seed


class RvzToIso(ToolTest):
    @classmethod
    def setUpClass(cls):
        compiler = os.environ.get("CC") or shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
        if not compiler:
            raise unittest.SkipTest("no C compiler")
        folder = tempfile.TemporaryDirectory()
        cls.addClassCleanup(folder.cleanup)
        cls.program = Path(folder.name) / "rvz_to_iso"
        command = [compiler, "-g", "-O1", "-Wall", "-Wextra", "-Werror", "-o", str(cls.program), str(TOOLS / "rvz_to_iso.c")]
        # Use the sanitizers that this compiler can link. Zig accepts "address" but ignores it.
        for flags in (["-fsanitize=address,undefined"], ["-fsanitize=undefined"], []):
            result = subprocess.run(command + flags, capture_output=True, text=True)
            if not result.returncode and not subprocess.run([cls.program], capture_output=True).returncode & ~1:
                return
        raise AssertionError(result.stderr)

    def convert(self, rvz, out="game.iso"):
        source, target = self.dir / "game.rvz", self.dir / out
        source.write_bytes(rvz)
        result = subprocess.run([self.program, source, target], capture_output=True, text=True, timeout=60)
        self.assertIn(result.returncode, (0, 1), result.stderr)  # A sanitizer or a crash gives another code
        self.assertNotIn("runtime error", result.stderr)
        return result, target

    def sample(self, **change):
        seed = bytes(range(1, 69))
        a = bytes(i * 7 & 255 for i in range(CHUNK))
        b = bytes(i * 5 & 255 for i in range(0x1234))
        groups = [
            (a, 0),
            (b"", 0),
            packed(plain_run(b), junk_run(seed, 0x8000 - len(b)), plain_run(bytes(CHUNK - 0x8000))),
            (a[:0x100], 0),
        ]
        rvz, header = make_rvz(groups, 3 * CHUNK + 0x100, **change)
        iso = (header + a[0x80:] + bytes(CHUNK) + b + junk(seed, len(b), 0x8000 - len(b))
               + bytes(CHUNK - 0x8000) + a[:0x100])
        return rvz, iso

    def assert_rejected(self, rvz, message):
        result, target = self.convert(rvz)
        self.assertEqual(result.returncode, 1)
        self.assertIn(message, result.stderr)
        self.assertFalse(target.exists(), "a partial ISO was left behind")

    def test_converts_every_kind_of_group(self):
        rvz, iso = self.sample()
        result, target = self.convert(rvz)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(target.read_bytes(), iso)
        self.assertIn("4 groups: 2 plain, 1 packed, 1 zero", result.stdout)

    def test_never_overwrites(self):
        rvz, _ = self.sample()
        result, target = self.convert(rvz, out="game.rvz")
        self.assertEqual(result.returncode, 1)
        self.assertEqual(target.read_bytes(), rvz)

    def test_truncated_at_any_place(self):
        rvz, _ = self.sample()
        for length in (0, 3, 0x47, 0x48, 0x100, 0x123, 0x124, 0x13B, 0x160, 0x200, len(rvz) - 0x101, len(rvz) - 1):
            with self.subTest(length):
                self.assert_rejected(rvz[:length], "")

    def test_rejects_other_formats(self):
        for change, message in (({"disc": 2}, "GameCube"), ({"compression": 5}, "dolphin-tool"),
                                ({"chunk": 0}, "layout"), ({"chunk": 0x8001}, "layout"), ({"flag": 1 << 31}, "compressed")):
            with self.subTest(change):
                self.assert_rejected(self.sample(**change)[0], message)

    def test_rejects_impossible_sizes(self):
        # 2**64 - 1 used to wrap around to 0 groups and give an empty ISO.
        for size in (0, 0x7F, 2**32, 2**64 - 1):
            with self.subTest(size):
                self.assert_rejected(make_rvz([], size)[0], "size of a GameCube disc")

    def test_rejects_damaged_groups(self):
        cases = {
            "short": (bytes(0x7F), 0),
            "larger than its group": (bytes(8), 9),
            "run is too long": packed(struct.pack(">I", 0x7FFFFFFF)),
            "truncated packed run": packed(junk_run(b"", 0x100)),
            "truncated packed group": packed(plain_run(b"abcd")),
            "unexpected data": packed(plain_run(bytes(0x100)), b"more"),
        }
        for message, group in cases.items():
            with self.subTest(message):
                self.assert_rejected(make_rvz([group], 0x100)[0], message)


CHUNK_TEXT = '''#include "../generated.h"
void loop_1(void) {
label_80003104:
}
void func_80003100(void) {
label_80003100:
    // 80003100: bl 0x80003108
label_80003104:
    // 80003104: blr
label_80003108:
    // 80003108: mflr r0
}
'''


class TraceEntries(ToolTest):
    def setUp(self):
        super().setUp()
        self.tool = load("trace_entries")
        self.dol, self.generated, self.out = self.dir / "main.dol", self.dir / "generated", self.dir / "traced"
        (self.generated / "chunks").mkdir(parents=True)
        self.chunk = self.generated / "chunks" / "chunk_0.c"
        self.chunk.write_text(CHUNK_TEXT)
        for name in ("generated.c", "generated.h"):
            (self.generated / name).write_text(name)
        self.dol.write_bytes(bytes(0x100))

    def trace(self, out=None):
        return self.run_main(self.tool, self.dol, self.generated, out or self.out)

    def test_hooks_entries_once(self):
        self.assertIsNone(self.trace())
        text = (self.out / "chunks" / "chunk_0.c").read_text()
        self.assertEqual(text.count("GAME_TRACE_ENTRY(ctx, 0x80003108u);"), 1)
        self.assertEqual(text.count("GAME_TRACE_ENTRY(ctx, 0x80003104u);"), 0)
        self.assertEqual(text.count("game/trace.h"), 1)

    def test_unchanged_files_are_not_written(self):
        self.trace()
        chunk = self.out / "chunks" / "chunk_0.c"
        os.utime(chunk, ns=(10**9, 10**9))
        self.trace()
        self.assertEqual(chunk.stat().st_mtime_ns, 10**9)

    def test_rejects_bad_input(self):
        self.assertIn("own directory", self.trace(self.generated))
        self.assertEqual(self.chunk.read_text(), CHUNK_TEXT)
        self.dol.write_bytes(bytes(0x90))
        self.assertIn("truncated", self.trace())
        dol = bytearray(0x100)
        struct.pack_into(">I", dol, 0x90 + 7 * 4, 8)
        struct.pack_into(">I", dol, 7 * 4, 0xFC)
        self.dol.write_bytes(dol)
        self.assertIn("truncated", self.trace())
        self.dol.write_bytes(bytes(0x100))
        self.chunk.write_text("something else")
        self.assertIn("unexpected", self.trace())
        self.chunk.unlink()
        self.assertIn("no DolRecomp chunks", self.trace())


class SmokeDol(ToolTest):
    def test_layout(self):
        out = self.dir / "new" / "smoke.dol"
        self.assertIsNone(self.run_main(load("make_smoke_dol"), out))
        dol = out.read_bytes()
        self.assertEqual(len(dol), 0x108)
        offset, address, size, entry = (struct.unpack_from(">I", dol, i)[0] for i in (0, 0x48, 0x90, 0xE0))
        self.assertEqual((offset, address, size, entry), (0x100, 0x80003100, 8, 0x80003100))
        self.assertEqual(dol[0x100:], bytes.fromhex("3860002a4e800020"))


if __name__ == "__main__":
    unittest.main()
