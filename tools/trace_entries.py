"""Copy DolRecomp output and add a trace hook at every guest function entry.

DolRecomp turns calls inside a chunk into gotos, so a dispatcher only sees
calls that cross chunks. This inserts GAME_TRACE_ENTRY(ctx, address) after the
label of each function entry. An address counts as an entry when it is

  * the target of a bl,
  * an mflr r0 or stwu r1 that directly follows an unconditional branch, or
  * a word in a data section that points just after an unconditional branch.

The last two find functions that are only called through pointers. They are
heuristics: they can add a label inside a function, but never change behavior.
"""

import argparse
import re
import struct
from pathlib import Path

INSTRUCTION = re.compile(r"^ *// ([0-9A-F]{8}): (\S+) *(.*)$", re.M)
LABEL = re.compile(r"^label_([0-9A-F]{8}):$", re.M)
INCLUDE = '#include "../generated.h"\n'
TERMINATORS = {"blr", "b", "bctr", "rfi", ".long"}


def data_words(dol):
    for index in range(7, 18):
        offset, size = (struct.unpack_from(">I", dol, base + index * 4)[0] for base in (0, 0x90))
        if offset + size > len(dol):
            raise SystemExit("the DOL is truncated")
        yield from struct.unpack_from(f">{size // 4}I", dol, offset)


def find_entries(code, dol):
    entries = {int(args, 16) for op, args in code.values() if op == "bl"}
    after_end = {
        address
        for address, (op, _) in code.items()
        if op != ".long" and code.get(address - 4, ("blr",))[0] in TERMINATORS
    }
    for address in after_end:
        op, args = code[address]
        if (op == "mflr" and args == "r0") or (op == "stwu" and args.startswith("r1,")):
            entries.add(address)
    entries.update(after_end.intersection(data_words(dol)))
    return entries.intersection(code)


def write_if_changed(path, text):
    """Leave unchanged files alone, so that they are not compiled again."""
    if not path.exists() or path.read_text() != text:
        path.write_text(text)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("dol", type=Path)
    parser.add_argument("generated", type=Path, help="DolRecomp's generated directory")
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    if args.output.resolve() == args.generated.resolve():
        raise SystemExit("the output must not be DolRecomp's own directory")

    chunks = {p.name: p.read_text() for p in sorted((args.generated / "chunks").glob("*.c"))}
    if not chunks:
        raise SystemExit(f"no DolRecomp chunks in {args.generated}")
    code = {
        int(m[1], 16): (m[2], m[3].strip())
        for text in chunks.values()
        for m in INSTRUCTION.finditer(text)
    }
    dol = args.dol.read_bytes()
    if len(dol) < 0x100:
        raise SystemExit("the DOL is truncated")
    entries = find_entries(code, dol)

    (args.output / "chunks").mkdir(parents=True, exist_ok=True)
    seen = set()

    def hook(match):
        address = int(match[1], 16)
        if address not in entries:
            return match[0]
        seen.add(address)
        return f"{match[0]}\n    GAME_TRACE_ENTRY(ctx, 0x{address:08X}u);"

    for name, text in chunks.items():
        if INCLUDE not in text or "\nvoid func_" not in text:
            raise SystemExit(f"{name}: unexpected DolRecomp output")
        # loop_ helpers repeat labels as loop heads; hook only the chunk function.
        start = text.index("\nvoid func_")
        text = text[:start] + LABEL.sub(hook, text[start:])
        text = text.replace(INCLUDE, INCLUDE + '#include "game/trace.h"\n', 1)
        write_if_changed(args.output / "chunks" / name, text)
    for name in ("generated.c", "generated.h"):
        write_if_changed(args.output / name, (args.generated / name).read_text())
    print(f"{len(seen)} of {len(entries)} function entries traced")


if __name__ == "__main__":
    main()
