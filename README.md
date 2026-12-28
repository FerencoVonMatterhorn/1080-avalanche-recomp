# 1080° Avalanche Recomp

This is an early experiment in recompiling *1080° Avalanche* for Linux. **The game boots, saves and its first race can be played to the end, but most of it is untested.**

<img src="https://art.gametdb.com/wii/cover/US/GTEE01.png" alt="North American 1080° Avalanche GameCube cover" width="180">

Cover art © Nintendo, hosted by [GameTDB](https://www.gametdb.com/Wii/GTEE01).

## Where things stand

The U.S. disc (`GTEE01`, revision 0) boots on Linux and Windows. It plays its intro movie with sound, creates and loads a save, and gets through the menus into a race. [docs/startup.md](docs/startup.md) has the findings, the functions identified so far and the list of stubs.

[DolRecomp](https://github.com/ExpansionPak/DolRecomp) translates the game's code to C, and [GXRuntime](https://github.com/aharonahdoot/GXRuntime) supplies most of the hardware models around it. [Eternal Darkness Recomp](https://github.com/griches/EternalDarknessRecomp#how-it-works) is the reference for how a full project combines those tools.

| Area | Status |
| --- | --- |
| Game startup | Runs from the entry point to the front end. |
| SDK functions | About 640 functions have proposed names in a [symbol map](tools/gtee01.map). None has been checked against official symbols. |
| Runtime | Disc reads, interrupts, timers and the memory card work for everything reached so far. The pinned GXRuntime needs [a small loader patch](patches/gxruntime-read-be32.patch), and its upstream test suite has a separate compile failure involving its CPU headers. |
| Graphics | The logos, the intro movie, the menus, a race and its results screen draw correctly in frames saved on Linux. On Windows, the menus and a whole race have been played. |
| Audio | Movie sound, music and effects are played. Heard on Windows, with a small stutter now and then. |
| Widescreen | `--wide` shows races in 16:9, menus and movies in 4:3. |
| Saving | A memory card in slot A, kept in a file. Creating and loading a save works, also on Windows. |
| Input | Gamepad or keyboard. [docs/startup.md](docs/startup.md#with-a-window) lists the keys. |
| LAN play | Experimental, behind `--lan`: two copies on one PC connect. See [docs/lan-play.md](docs/lan-play.md). |

### What comes next

Playing through more of the game to find what breaks.

## Run the test yourself

The smoke test translates a two-instruction GameCube executable, loads it into guest memory and runs it. It needs neither a display server nor a game disc.

You’ll need Git, Python 3, CMake 3.20 or newer, and a C17 compiler with build tools. After cloning this project, run these commands from its root to get the revisions used for the smoke test.

```sh
git clone https://github.com/ExpansionPak/DolRecomp.git deps/DolRecomp
git -C deps/DolRecomp checkout --detach 02e27ac
git -C deps/DolRecomp submodule update --init --recursive
cmake -S deps/DolRecomp -B build/dolrecomp -DCMAKE_BUILD_TYPE=Release
cmake --build build/dolrecomp --target dolrecomp --parallel

git clone https://github.com/aharonahdoot/GXRuntime.git deps/GXRuntime
git -C deps/GXRuntime checkout --detach 8a47b0e
git -C deps/GXRuntime apply "$PWD/patches/gxruntime-read-be32.patch"
```

Build and run the headless test.

```sh
cmake -S . -B build/headless \
  -DDOLRECOMP_EXECUTABLE="$PWD/build/dolrecomp/dolrecomp"
cmake --build build/headless --parallel
./build/headless/gx-headless
ctest --test-dir build/headless --output-on-failure
```

`ctest` runs that test and checks the fast CPU helpers, the memory card and the disc tools. The runner should print `Guest entry SmokeEntry at 0x80003100` and return with `r3 = 42`. If you already built DolRecomp elsewhere, pass its path as `DOLRECOMP_EXECUTABLE`. Set `GXRUNTIME_SOURCE_DIR` if your GXRuntime checkout is outside `deps/GXRuntime`.

To generate C without building the runner, put `dolrecomp` on your `PATH` and run the fixture generator.

```sh
python3 tools/make_smoke_dol.py
dolrecomp --gamecube --map tools/smoke.map build/smoke.dol generated/smoke
```

## Run the game

This needs your own copy of the U.S. disc, revision 0, as an ISO, and a processor with AVX2 (most since 2013). [docs/startup.md](docs/startup.md#how-to-run-it) has the commands for the version with a window and for the headless runner, which prints a text trace.

Never commit the disc image, `main.dol` or the C code generated from it. Git ignores common disc image formats, `dump/`, the dependency checkouts and local build output.

## License

GPL-3.0-or-later, see [LICENSE](LICENSE). The renderer builds on work from [Eternal Darkness Recomp](https://github.com/griches/EternalDarknessRecomp) and GXRuntime; [THIRD_PARTY.md](THIRD_PARTY.md) lists everything used.
