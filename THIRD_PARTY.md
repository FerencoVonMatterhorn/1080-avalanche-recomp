# Licenses

This project is licensed under GPL-3.0-or-later ([LICENSE](LICENSE)). It contains no part of the game.

## What the project uses

| Component | License | Use |
| --- | --- | --- |
| [DolRecomp](https://github.com/ExpansionPak/DolRecomp) | GPL-3.0-or-later | Translates the game's PowerPC code to C; its CPU runtime |
| [GXRuntime](https://github.com/aharonahdoot/GXRuntime) | GPL-3.0-or-later | Hardware models and the renderer |
| [Eternal Darkness Recomp](https://github.com/griches/EternalDarknessRecomp) | GPL-3.0-or-later | `patches/gxruntime-window/0001-eternal-darkness.patch` is its GXRuntime patch, unchanged, from commit 6d66893 |
| [Dolphin](https://github.com/dolphin-emu/dolphin) | GPL-2.0-or-later | The decoder for streamed music in `src/game/disc.c` follows its StreamADPCM, by way of Eternal Darkness Recomp |
| [Aurora](https://github.com/encounter/aurora) | MIT | Window, input and drawing layer inside GXRuntime |

## Downloaded when building the window

| Component | License |
| --- | --- |
| [Dawn](https://dawn.googlesource.com/dawn) | BSD-3-Clause |
| [SDL 3](https://libsdl.org) | Zlib |
| [Dear ImGui](https://github.com/ocornut/imgui), [{fmt}](https://github.com/fmtlib/fmt) | MIT |
| [Abseil](https://abseil.io) | Apache-2.0 |
| [xxHash](https://github.com/Cyan4973/xxHash) | BSD-2-Clause |
| [Zstandard](https://github.com/facebook/zstd), [Tracy](https://github.com/wolfpld/tracy) | BSD-3-Clause |
| [FreeType](https://freetype.org) | FreeType License |
| [libpng](http://www.libpng.org/pub/png/libpng.html) | PNG Reference Library License v2 |
| [zlib-ng](https://github.com/zlib-ng/zlib-ng) | Zlib |
| [SQLite](https://sqlite.org) | Public domain |
| [DirectX Shader Compiler](https://github.com/microsoft/DirectXShaderCompiler) (Windows) | NCSA and MIT; Microsoft's license for `dxil.dll` |
