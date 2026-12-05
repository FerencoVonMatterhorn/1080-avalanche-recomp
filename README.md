# 1080° Avalanche recomp research

A local workspace for studying the GameCube static recompilation toolchain used by Eternal Darkness Recomp. The included smoke test translates an original two-instruction PowerPC program and needs no disc image.

[DolRecomp](https://github.com/ExpansionPak/DolRecomp) translates a GameCube DOL executable to C. [GXRuntime](https://github.com/aharonahdoot/GXRuntime) provides guest CPU state, memory, devices, and GX rendering for a native frontend. [Eternal Darkness Recomp](https://github.com/griches/EternalDarknessRecomp#how-it-works) shows how a frontend combines the two tools with pinned revisions and game-specific integration.

## Test C generation

With DolRecomp built or installed, run the following from the repository root. Replace `dolrecomp` with the path to the executable if needed.

```sh
python3 tools/make_smoke_dol.py
dolrecomp --gamecube build/smoke.dol generated/smoke
```

The DOL has one text section at guest address `0x80003100`. Its program sets PowerPC register `r3` to 42 and returns. DolRecomp's output under `generated/smoke/` is the input for a future native runtime test. GXRuntime integration and runtime execution are pending.

Keep dependency checkouts in `deps/` and local build artifacts in `build/` or `generated/`. Git also ignores `dump/` and common disc-image formats.
