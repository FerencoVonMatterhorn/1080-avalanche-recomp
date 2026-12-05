# 1080° Avalanche Recomp

This is an early experiment in recompiling *1080° Avalanche* for Linux. **The game does not boot yet.**

<img src="https://art.gametdb.com/wii/cover/US/GTEE01.png" alt="North American 1080° Avalanche GameCube cover" width="180">

Cover art © Nintendo, hosted by [GameTDB](https://www.gametdb.com/Wii/GTEE01).

## Where things stand

The headless smoke test passes on Linux. [DolRecomp](https://github.com/ExpansionPak/DolRecomp) translates a two-instruction GameCube executable to C, then [GXRuntime](https://github.com/aharonahdoot/GXRuntime) loads it into guest memory and runs it. The test returns with `r3 = 42` and needs neither a display server nor a game disc. [Eternal Darkness Recomp](https://github.com/griches/EternalDarknessRecomp#how-it-works) is the reference for how a full project combines those tools.

| Area | Status |
| --- | --- |
| Game startup | The runner is built around the test executable. The U.S. disc's entry point and first call have been inspected locally. |
| SDK functions | The test has its own [symbol map](tools/smoke.map). Game SDK function addresses still need to be identified and checked for the exact revision. |
| Runtime | The pinned GXRuntime needs [a small loader patch](patches/gxruntime-read-be32.patch) for this test. Its upstream test suite has a separate compile failure involving its CPU headers. |
| Graphics, audio, and input | These haven’t been exercised with the game. The current build uses GXRuntime’s headless backend. |

### What comes next

On the U.S. disc (`GTEE01`, revision 0), the entry point at `0x80003154` calls `0x800032B0`. That routine clears registers and sets up the stack pointer and small-data base registers. Startup resumes at `0x80003158`, where the next call needs to be identified.

The first milestone is a headless startup trace that shows how far execution gets and which runtime services it needs. Graphics and audio come later, once there’s a repeatable startup path to work from.

## Run the test yourself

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

The runner should print `Guest entry SmokeEntry at 0x80003100` and return with `r3 = 42`. If you already built DolRecomp elsewhere, pass its path as `DOLRECOMP_EXECUTABLE`. Set `GXRUNTIME_SOURCE_DIR` if your GXRuntime checkout is outside `deps/GXRuntime`.

To generate C without building the runner, put `dolrecomp` on your `PATH` and run the fixture generator.

```sh
python3 tools/make_smoke_dol.py
dolrecomp --gamecube --map tools/smoke.map build/smoke.dol generated/smoke
```

Keep your disc image outside the repo. Git ignores the dependency checkouts and local build output.
