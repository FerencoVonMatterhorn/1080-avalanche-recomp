# 1080° Avalanche recomp research

The Linux runner in this repo runs a two-instruction PowerPC test through [DolRecomp](https://github.com/ExpansionPak/DolRecomp) and [GXRuntime](https://github.com/aharonahdoot/GXRuntime). DolRecomp turns the test DOL into C. GXRuntime loads the DOL into guest RAM and supplies the CPU state and headless backend. The test needs neither a display server nor a game disc. [Eternal Darkness Recomp](https://github.com/griches/EternalDarknessRecomp#how-it-works) is the reference for how a full project pins and integrates the two tools.

## Build and run the test

The commands below use the local CMake and DolRecomp builds. With a system toolchain, put `dolrecomp` on your `PATH` or pass its location as `DOLRECOMP_EXECUTABLE`. CMake looks for GXRuntime in `deps/GXRuntime`. Set `GXRUNTIME_SOURCE_DIR` if your checkout is elsewhere.

The test passes with DolRecomp `02e27ac` and GXRuntime `8a47b0e`. On a fresh checkout of that GXRuntime revision, apply the patch first. It fixes a signed shift when the DOL loader reads addresses such as `0x80003100`.

```sh
git -C deps/GXRuntime apply "$PWD/patches/gxruntime-read-be32.patch"
```

```sh
export PATH="$PWD/deps/toolchain/cmake-4.5.1-linux-x86_64/bin:$PWD/deps/toolchain/bin:$PATH"
cmake -S . -B build/headless \
  -DDOLRECOMP_EXECUTABLE="$PWD/build/cmake-4.5.1/DolRecomp/dolrecomp"
cmake --build build/headless --parallel
./build/headless/gx-headless
```

DolRecomp reads `SmokeEntry` from [tools/smoke.map](tools/smoke.map). The build checks that the symbol matches the DOL entry point at `0x80003100`. The test passes when the guest returns with `r3 = 42`. If execution stops at a missing block, takes an exception, or hits the dispatch limit, the runner prints the guest address and exits with an error.

## Generate C from the test DOL

```sh
python3 tools/make_smoke_dol.py
dolrecomp --gamecube --map tools/smoke.map build/smoke.dol generated/smoke
```

Git ignores the dependency checkouts in `deps/`, output in `build/` and `generated/`, and disc images in common formats. Keep the local disc image outside the repo.

## Startup notes for the U.S. disc

On `GTEE01` revision 0, the entry point at `0x80003154` calls `0x800032B0`. That routine clears registers and sets up the stack pointer and small-data base registers before returning. The next address to inspect is `0x80003158`, where control returns to startup. The headless runner currently executes the test DOL.
