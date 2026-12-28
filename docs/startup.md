# Startup trace

Findings for `GTEE01` revision 0. Everything here was run on Linux x86_64 unless it is marked as an inference.

## Result

The game boots, plays its intro movie, creates and loads a save, and goes through its menus into a race, with pictures
and sound. Left alone, its front end goes back to the movie. **No missing service stops it now.**

With Mesa's software renderer the window falls short of real time. The Windows version shows the intro movie on a PC with
a graphics card; its speed there has not been measured.

What it does when nobody presses a button (170 guest seconds):

| Guest time | What happens |
| --- | --- |
| 0 s | `__start`, SDK setup, first files loaded |
| 4.4 s | State 6: the intro movie, `e3movie.thp`. A frame taken from guest RAM at 10 s decodes to a correct picture. |
| 136.6 s | State 10, the transition into state 1, the front end. It loads `UI/bgFrontEnd1` and starts a streamed music track. |
| 168.3 s | The front end ends and state 6 starts again |

That the front end times out because nobody presses a button is an inference from this order.

The last address in that run is `0x8013A5D4`, the idle loop of the OS scheduler. It only shows that the CPU was waiting
for the next interrupt when the limit was reached. The run entered 1,278 distinct functions.

The trace is repeatable: at the time of that run, three 6-second runs gave byte-identical traces of 1,530,163 lines. The
longer runs were not compared with each other. Traces from before the graphics FIFO registers existed differ from 0.08
seconds on: the function at `0x801542C8` now reads the real FIFO write pointer instead of 0, which shifts everything
after it by 16 cycles. Each function is still entered the same number of times.

## Race, speed and sound

Presses that lead to the first race of the novice challenge:

`--press "8:START 12:START 16:A 18:A 20:A 23:A 26:A 29:A 32:A 35:A 38:A 41:A 44:A 47:A 50:SUP/60"`

The race draws correctly in the frames looked at. A test program that steers along a recorded line has finished it on
Linux, with software rendering. Seen so far, in frames looked at:

| What | Seen |
| --- | --- |
| Match race, won | "You win!" with both times, then Next Race loads match 2 of 4 (Tenderfoot Pass), which starts and runs |
| Match race, lost | "You lose" with both times. Retry restarts the race and costs a life. |
| Pause menu | Continue, Retire, View Protips and Quit. Quit asks "Are you sure?" with No selected; Yes leads to the main menu. |
| Trick attack (Air-Make) | Flyover, the jump, results with the record table, and View Replay |
| Gate challenge (Ski School) | Gates, misses and score until the time ran out, then results ("Disqualified") |
| Time trial (Ski School) | Menus, race and results. Save Ghost writes a ghost to the memory card, and after a restart the menu shows it. |
| Multiplayer, two players | Set-up, split screen, pause, Retire for both and results |

None of these runs crashed or used a hardware service that is not listed under
[Stubs and simplifications](#stubs-and-simplifications). The wins came from a test program that
holds the opponent back by changing its position in memory.

A won race alone writes nothing to the memory card: after Quit in the second race the challenge starts again from the
first one. Completing a challenge, and what it saves and unlocks, has not been seen. Whether a saved ghost rides along
is not known: none was visible in the one time trial started with it.

Runs of 170 guest seconds without graphics, with presses aimed at gate challenge, trick attack, time trial, multiplayer,
LAN, options and the row below multiplayer, also ended without a crash or a missing service.

`src/game/fast_cpu.h` replaces the most used CPU helpers with inline versions. The test `fast-cpu` compares them with
DolRecomp's functions on random and special values, and after 55.6 guest seconds of that run the guest's RAM is
identical with and without them. Without graphics the run takes 27 seconds on the server (Core i5-11500), about twice as
fast as real time. The program needs a processor with AVX2 and FMA (Intel since 2013, AMD since 2015).

`--record FILE.wav` writes the sound to a file (game audio, so keep it out of the repo). In a recording of that run the
movie, the menus and the race all have sound. It has only been measured, not listened to.

With a window, the game and the drawing run on separate threads (GXRuntime's design from Eternal Darkness). In a 50-second
run with software rendering the busiest thread went from 42 to 22 seconds of work. `DOL_GX_THREAD=0` goes back to one
thread. The game waits for the drawing where it may reuse the memory afterwards: at each draw-done, at the draw-sync token
`0xB000` in `frame_end`, and when it reads the command processor's registers. Two things at the start of each frame look
the same but need no wait:

- the token `0xB001`: nothing polls for it, and the game has no token callback
- `GXGetFifoPtrs`: all five callers only keep the highest fill level of the FIFO

Waiting there as well meant 9 waits a frame instead of 1, and the first of them also waited until the last picture was
shown. The game code needs 10 to 12 of the 16.7 ms of a field in a race (Core i5-11500), so it fell behind. The renderer
also has to be told of a field after the wait for real time, or it holds pictures back for too long. On the server, with
the GPU's work left out, the first 48 guest seconds up to the race ran at 48.8 fields a second before both changes and at
59.8 after them. Compiling the game's code with `-O2` instead of `-O1` made no difference.

## Memory card

Slot A holds a card with 251 blocks, kept in a file: `memory-card.raw` in the current directory when there is a window,
or the one named with `--card FILE`. A missing file is created as an empty, formatted card. Checked in saved frames: the
game offers to create its save, writes it (`Gameslot_1`), and reports "GAME DATA has been loaded" on the next start. The
file is a raw card image like the ones Dolphin uses, but moving saves between the two has not been tried. A second copy of
the game that wants the same file is refused.

The console's own settings, such as mono sound, are kept in `console-settings.bin` beside it, or in the file named with
`--settings FILE`.

## How to run it

Set up DolRecomp and GXRuntime as in the [README](../README.md#run-the-test-yourself) first. The runner is an optional
target. It needs `main.dol` and a plain ISO; neither belongs in the repo, and Git ignores
`dump/`, `build/` and disc image formats.

```sh
export PATH="$PWD/deps/toolchain/bin:$PATH"     # only if CMake and the compiler are installed there
cc -O2 -o build/rvz_to_iso tools/rvz_to_iso.c   # only for an RVZ; handles uncompressed RVZ files only
python3 tools/extract_dol.py game.iso dump/main.dol
cmake -S . -B build/game -DDOLRECOMP_EXECUTABLE="$PWD/build/dolrecomp/dolrecomp" -DGAME_DOL="$PWD/dump/main.dol"
cmake --build build/game --parallel --target gtee01-headless
./build/game/gtee01-headless --iso game.iso --map tools/gtee01.map --trace build/trace.txt dump/main.dol
```

The first build takes a few minutes. Without a window, a run stops after 2 guest seconds (`--max-cycles`, at 486,000,000
cycles per second) or 60 real seconds (`--timeout`), whichever is first, and prints the last functions entered and the
stubs used. `--trace-unique` logs each function once. `--press "8:START 16:START 20:A"` presses buttons at those guest
times. `GAME_LOG_DISC=1` logs disc commands. `--dump-ram FILE` writes guest RAM, which contains game data, so keep that
file out of the repo.

Each trace line has the cycle count, guest address, LR, r1 and r3.

### With a window

`GAME_WINDOW` adds a second program, `gtee01`, that opens a window and draws. It needs a GXRuntime checkout with the
patches in `patches/gxruntime-window`, kept apart from the one for the headless runner.

```sh
git -C deps/GXRuntime worktree add --detach ../GXRuntime-gfx 8a47b0e
for patch in gxruntime-read-be32 gxruntime-window/0001-eternal-darkness gxruntime-window/0002-offscreen-and-mingw \
    gxruntime-window/0003-shadow-depth-copy gxruntime-window/0004-half-size-copy \
    gxruntime-window/0005-waits; do
  git -C deps/GXRuntime-gfx apply "$PWD/patches/$patch.patch"
done
cmake -S . -B build/window -DGAME_WINDOW=ON -DGXRUNTIME_SOURCE_DIR="$PWD/deps/GXRuntime-gfx" \
  -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF \
  -DDOLRECOMP_EXECUTABLE="$PWD/build/dolrecomp/dolrecomp" -DGAME_DOL="$PWD/dump/main.dol"
cmake --build build/window --parallel --target gtee01
./build/window/gtee01 --iso game.iso dump/main.dol
```

Configuring downloads Dawn, SDL and a few smaller libraries. With Zig as the compiler, add
`-DGAME_LIBSTDCXX=/usr/lib/x86_64-linux-gnu/libstdc++.so.6`, because the prebuilt Dawn needs GCC's C++ library, and
`-DSDL_UNIX_CONSOLE_BUILD=ON` when the X11 and Wayland headers are missing. That second option builds a program that
cannot open a real window, only draw offscreen.

To check pictures on a machine without a display, set `SDL_VIDEO_DRIVER=offscreen` and
`AURORA_FRAME_DUMP=/some/folder`. `AURORA_FRAME_DUMP_STEP=30` saves every 30th frame. A software renderer such as
Mesa's lavapipe is accepted in this mode only. `GAME_LOG_VIDEO=1` prints what the renderer is doing.

F11 switches to full screen and back. The keyboard is controller 1, together with the first gamepad: WASD is the stick,
Space is A, C is B, X is X, V is Y, F is Z, Q and E are L and R, Enter is Start, the arrow keys are the D-pad and the
numpad is the C-stick. These are key positions on a US keyboard. `GAME_WINDOW_SIZE=640x480` changes the window size.
Sound is kept 100 ms ahead so that short pauses are not heard; `DOL_AUDIO_PREBUFFER_MS` changes that.
`--wide` shows races in 16:9 with more of the track at the sides and the 2D display in proportion, and
menus and movies in 4:3 with bars at the sides. See [enhancements.md](enhancements.md).
`--lan` connects copies of the game for LAN Mode, see [lan-play.md](lan-play.md).

### When it stutters

The window build reports on stderr (`log.txt` with `play.bat`) what the game waited for:

- `[pause]`: one field took 50 ms or more instead of 17. The causes are listed with the longest first. "new shaders" means
  something was drawn for the first time, "drawing" is other work of the drawing threads, "game code" is the game itself,
  and "other programs or saving" means the game's thread was not running.
- `[pace]`: once a minute, the fields and pictures a second (59.9 is full speed) and the causes of all fields over 25 ms.
  Many fields "without time to spare" mean that the game runs behind and has nothing left to absorb a pause.

After 20 lines, `[pause]` appears at most every 2 seconds. A loading screen can cause pauses too.

Shaders are kept between runs in `pipeline_cache.db` and `dawn_cache.db`, on Windows in `%APPDATA%\1080 Avalanche`, and are
built at the start of the next run. A list from other runs, saved as `res/initial_pipeline_cache.db` beside the program, is
added to it, so that shaders the player has not met yet are built at the start as well.

How it works: writes to the graphics FIFO go straight to GXRuntime's renderer. When the FIFO that the CPU fills is not
the one the GPU reads, the game is recording a display list, and the data goes to RAM instead. A frame is shown when
the game points the video interface at it, and guest time is held to 59.94 fields per second.

### Windows build

Zig can cross-compile the same runner for 64-bit Windows. A 10-second run of an early version on a Windows PC stopped at
the same address and cycle count as on Linux, with the same number of function entries.

It expects Zig 0.15.2 and four small wrapper scripts in `deps/toolchain/bin`:

```sh
mkdir -p deps/toolchain/bin
curl -fL https://ziglang.org/download/0.15.2/zig-x86_64-linux-0.15.2.tar.xz | tar -xJ -C deps/toolchain
ln -s ../zig-x86_64-linux-0.15.2/zig deps/toolchain/bin/zig
for tool in cc c++ ar ranlib; do
  printf '#!/bin/sh\nexec "$(dirname "$0")/zig" %s "$@"\n' "$tool" > "deps/toolchain/bin/$tool"
  chmod +x "deps/toolchain/bin/$tool"
done
```

Then:

```sh
cmake -S . -B build/windows -DCMAKE_TOOLCHAIN_FILE="$PWD/cmake/windows-zig.cmake" \
  -DCMAKE_EXE_LINKER_FLAGS=-s \
  -DDOLRECOMP_EXECUTABLE="$PWD/build/dolrecomp/dolrecomp" -DGAME_DOL="$PWD/dump/main.dol"
cmake --build build/windows --parallel --target gtee01-headless
```

For the version with a window, add the first two lines of options from the previous section and build `gtee01`. It
needs `SDL3.dll`, `webgpu_dawn.dll`, `dxcompiler.dll` and `dxil.dll` beside it (CMake downloads them to
`build/<name>/_deps`) and Microsoft's Visual C++ runtime. It has shown the intro movie on a Windows PC.

The program contains code translated from the game, so do not share it.

## Disc image

| Check | Result |
| --- | --- |
| Size | 1,459,978,240 bytes |
| Game ID, revision | `GTEE01`, 0 |
| Disc magic | `C2339F3D` |
| SHA-1 | `09b059208054434df2dadf20b96292b8e11fa908` |
| `main.dol` | 2,129,568 bytes at disc offset `0x1F700`, entry `0x80003154` |

The SHA-1 equals the Redump value quoted in a text file that came with the image. It was not looked up at Redump.

## DolRecomp on main.dol

- It exits with 0 and writes 99 chunks for 401,808 instruction words. No opcode is unknown.
- 1,643 words inside the code sections are data, almost all in the first one.
- 303 instructions go to the host fallback. All are privileged register moves or cache operations. The runner handles
  the ones reached so far.
- The self-modifying-code report has 119 lines. The real case at startup is `OSInit`, which copies exception vectors to
  low memory. There is no translated code there, so the runner checks that RAM still holds the known stub and then does
  its work in C.
- Indirect branches (475 `blrl`, 82 `bctr`, 26 `bctrl`) go through the dispatcher. The one miss seen was code running
  with address translation off, at physical `0x00138208`. The runner maps such addresses back to `0x80000000`.
- No function-boundary problem has shown up in the code that ran. Code that has not run is untested.

## Startup sequence

`__start` at `0x80003154` calls `0x800032B0` (`__init_registers`). **The next call, at `0x80003158`, goes to
`0x80003400` (`__init_hardware`)**, which enables floating point and calls three setup functions. After that come
`__init_data`, `DBInit`, `OSInit`, `__init_user` and `main` at `0x8003FC6C`.

`main` loads the first files and then runs a state machine whose handlers are in tables from `0x801A0CF8`. The current
state is at `0x802E0EE8` and the pending one at `0x802E0EE4`. State 6 plays the intro movie from about 4.4 seconds on.

## Functions

These names are proposals. "High" means that the code or its own text shows what it does; "medium" means that its
position, arguments or partial behaviour fit; "own name" marks game code named here for convenience. SDK names are the
usual ones for that behaviour. None was checked against an official symbol file. `tools/gtee01.map` has the same list.

| Address | Name | Confidence | Evidence |
| --- | --- | --- | --- |
| `0x80003100` | `__check_pad3` | high | __start calls it; tests the pad buttons at 0x800030E4, then resets |
| `0x80003140` | `__set_debug_bba` | high | sets one flag byte; called for debug flag 4 |
| `0x8000314C` | `__get_debug_bba` | high | returns that flag byte |
| `0x80003154` | `__start` | high | DOL entry point |
| `0x800032B0` | `__init_registers` | high | clears the GPRs, then sets r1, r2 and r13 |
| `0x80003340` | `__init_data` | high | walks the ROM copy and BSS tables, calling memcpy and memset |
| `0x80003400` | `__init_hardware` | high | sets MSR[FP], then calls the three init functions below |
| `0x80003424` | `__flush_cache` | high | dcbst/icbi loop |
| `0x80003458` | `memset` | high | wrapper around __fill_mem that returns its first argument |
| `0x80003488` | `__fill_mem` | high | unrolled fill loop |
| `0x8000354C` | `memcpy` | high | overlapping-safe byte copy |
| `0x8003FC6C` | `main` | high | __start calls it with argc and argv |
| `0x8003FCAC` | `game_state_run` | own name | main loop body; calls through the state tables at 0x801A0CF8 |
| `0x80040474` | `game_init` | own name | first call in main; loads the first files |
| `0x80097D94` | `frame_end` | own name | copies the display, sets draw-sync 0xB000, waits for retrace |
| `0x800CD308` | `movie_state_enter` | own name | refers to choke-video.thp and e3movie.thp |
| `0x80129AF8` | `__AXOutInitDSP` | medium | builds a DSP task (vectors 0x10 and 0x30), waits for its start flag |
| `0x8012B9F4` | `THPVideoDecode` | medium | called with frame data and Y, U, V buffers; the output is a valid picture |
| `0x80132EBC` | `THPInit` | high | registers the THP version string |
| `0x80132F5C` | `THPAudioDecode` | medium | called by the audio decode thread |
| `0x8013348C` | `PPCMfmsr` | high | single mfmsr |
| `0x80133494` | `PPCMtmsr` | high | single mtmsr |
| `0x8013349C` | `PPCMfhid0` | high | single mfspr |
| `0x801334A4` | `PPCMthid0` | high | single mtspr |
| `0x801334AC` | `PPCMfl2cr` | high | single mfspr |
| `0x801334B4` | `PPCMtl2cr` | high | single mtspr |
| `0x801334BC` | `PPCMtdec` | high | single mtdec |
| `0x801334C4` | `PPCSync` | high | single sc; the system call handler does the sync |
| `0x801334CC` | `PPCHalt` | high | sync, then a branch to itself |
| `0x801334E0` | `PPCMtmmcr0` | high | single mtspr |
| `0x801334E8` | `PPCMtmmcr1` | high | single mtspr |
| `0x801334F0` | `PPCMtpmc1` | high | single mtspr |
| `0x801334F8` | `PPCMtpmc2` | high | single mtspr |
| `0x80133500` | `PPCMtpmc3` | high | single mtspr |
| `0x80133508` | `PPCMtpmc4` | high | single mtspr |
| `0x80133510` | `PPCMffpscr` | high | returns the FPSCR through mffs |
| `0x80133530` | `PPCMtfpscr` | high | writes its argument with mtfsf |
| `0x80133558` | `PPCMfhid2` | high | single mfspr |
| `0x80133560` | `PPCMthid2` | high | single mtspr |
| `0x80133568` | `PPCMtwpar` | high | single mtspr |
| `0x80133570` | `PPCDisableSpeculation` | medium | sets bit 0x200 (SPD) in HID0; called by OSInit |
| `0x80133598` | `PPCSetFpNonIEEEMode` | high | single mtfsb1 29 |
| `0x801335A0` | `__OSFPRInit` | high | clears all FPRs and paired singles |
| `0x801336C8` | `OSGetConsoleType` | high | returns the type at offset 44 of the boot info, or 0x10000002 |
| `0x801336F0` | `ClearArena` | medium | clears the arena, depending on the reset code |
| `0x80133818` | `InquiryCallback` | medium | stores the drive's device code at 0x800030E6 |
| `0x80133854` | `OSInit` | high | registers the OS version string, prints "Dolphin OS" |
| `0x80133C2C` | `OSExceptionInit` | high | copies the vector stub to each exception vector |
| `0x80133ED4` | `__OSSetExceptionHandler` | high | swaps an entry in the handler table |
| `0x80133EF0` | `__OSGetExceptionHandler` | high | reads that table |
| `0x80133F04` | `OSExceptionVector` | high | the stub copied to the vectors |
| `0x80133FF8` | `__OSPSInit` | high | enables paired singles in HID2 and clears the GQRs |
| `0x8013404C` | `__OSGetDIConfig` | high | returns the low byte of the DI configuration register |
| `0x80134060` | `OSRegisterVersion` | high | prints its argument with OSReport; every library init calls it |
| `0x8013408C` | `OSInitAlarm` | medium | installs a handler for exception 8 (decrementer) |
| `0x801340E4` | `OSCreateAlarm` | high | clears the first two words; callers pass the result to OSSetAlarm |
| `0x801340F4` | `InsertAlarm` | medium | inserts into the alarm queue and sets the decrementer |
| `0x80134344` | `OSSetAlarm` | high | adds the system time to its argument, then calls InsertAlarm |
| `0x801343AC` | `OSSetPeriodicAlarm` | medium | as OSSetAlarm, but passes a start time and a period |
| `0x80134428` | `OSCancelAlarm` | high | unlinks an alarm and sets the decrementer again |
| `0x80134544` | `DecrementerExceptionCallback` | medium | takes due alarms from the queue and calls their handlers |
| `0x80134910` | `OSAllocFromHeap` | high | searches a heap's free list; rounds sizes to 32 bytes plus a header |
| `0x80134A0C` | `OSFreeToHeap` | high | moves a block back to the heap's free list |
| `0x80134A88` | `OSSetCurrentHeap` | high | swaps the current heap number |
| `0x80134A98` | `OSInitAlloc` | medium | marks every heap descriptor as unused |
| `0x80134B08` | `OSCreateHeap` | medium | takes the first unused heap descriptor |
| `0x80134B74` | `OSCheckHeap` | high | its error text names it |
| `0x80134ED4` | `OSDumpHeap` | high | its text names it |
| `0x80134FD8` | `OSGetArenaHi` | high | returns the value OSInit read from 0x80000034 |
| `0x80134FE0` | `OSGetArenaLo` | high | returns the value OSInit read from 0x80000030 |
| `0x80134FE8` | `OSSetArenaHi` | high | stores it |
| `0x80134FF0` | `OSSetArenaLo` | high | stores it |
| `0x80134FF8` | `__OSInitAudioSystem` | medium | uploads a small DSP program and waits for a mail |
| `0x801351B4` | `__OSStopAudioSystem` | medium | stops the audio DMA and resets the DSP; called on reset |
| `0x8013528C` | `DCEnable` | high | sets HID0[DCE] |
| `0x801352A0` | `DCInvalidateRange` | high | dcbi loop |
| `0x801352CC` | `DCFlushRange` | high | dcbf loop, then sc |
| `0x801352FC` | `DCStoreRange` | high | dcbst loop, then sc |
| `0x8013532C` | `DCFlushRangeNoSync` | medium | dcbst/dcbf loop without sc |
| `0x80135358` | `DCStoreRangeNoSync` | high | dcbst loop without sc |
| `0x80135384` | `DCZeroRange` | high | dcbz loop |
| `0x801353B0` | `ICInvalidateRange` | high | icbi loop |
| `0x801353E4` | `ICFlashInvalidate` | high | sets HID0[ICFI] |
| `0x801353F4` | `ICEnable` | high | sets HID0[ICE] |
| `0x80135408` | `__LCEnable` | medium | maps the locked cache at 0xE0000000 with dcbz_l |
| `0x801354D4` | `LCEnable` | medium | calls it with interrupts off |
| `0x8013550C` | `LCDisable` | high | invalidates the locked cache, clears HID2[LCE] |
| `0x80135534` | `LCStoreBlocks` | high | starts a locked cache DMA to memory through DMAU and DMAL |
| `0x80135558` | `LCStoreData` | high | splits a size into LCStoreBlocks calls of 128 blocks |
| `0x80135604` | `LCQueueWait` | medium | waits until the DMA queue length in HID2 is at most its argument |
| `0x80135618` | `L2GlobalInvalidate` | high | sets L2CR[L2I] and waits; has the L2 INVALIDATE text |
| `0x801356B0` | `DMAErrorHandler` | medium | prints the machine check and locked cache DMA errors |
| `0x80135810` | `__OSCacheInit` | high | prints the cache messages, enables L1 and L2 |
| `0x80135904` | `__OSLoadFPUContext` | medium | loads all FPRs from a context |
| `0x80135A28` | `__OSSaveFPUContext` | medium | saves all FPRs to a context |
| `0x80135B58` | `OSSetCurrentContext` | medium | writes the pointers at 0xC0 and 0xD4 |
| `0x80135BB4` | `OSGetCurrentContext` | high | reads the pointer at 0xD4 |
| `0x80135BC0` | `OSSaveContext` | medium | called by SelectThread before it switches |
| `0x80135C40` | `OSLoadContext` | medium | called last in the interrupt path; ends in rfi |
| `0x80135D18` | `OSGetStackPointer` | high | returns r1 |
| `0x80135D20` | `OSClearContext` | medium | called on a new stack context before callbacks |
| `0x80135D44` | `OSInitContext` | high | fills a context with a start address, a stack and MSR 0x9032 |
| `0x80135E00` | `OSDumpContext` | high | prints the registers of a context |
| `0x8013612C` | `__OSContextInit` | high | installs a handler for exception 7 (FP unavailable) |
| `0x80136174` | `OSReport` | high | variadic; prints every banner |
| `0x801361F4` | `OSPanic` | high | variadic; callers pass a file name and line |
| `0x80136320` | `OSSetErrorHandler` | medium | swaps an entry in the error handler table; number 16 changes the FP exceptions |
| `0x80136538` | `__OSUnhandledException` | high | prints "Non-recoverable Exception" |
| `0x80136B30` | `OSGetFontEncode` | medium | chooses by TV format and the VI DTV register, keeps the result |
| `0x801376C0` | `OSDisableInterrupts` | high | clears MSR[EE] |
| `0x801376D4` | `OSEnableInterrupts` | high | sets MSR[EE] |
| `0x801376E8` | `OSRestoreInterrupts` | high | sets MSR[EE] from its argument |
| `0x8013770C` | `__OSSetInterruptHandler` | medium | called with an interrupt number and a function |
| `0x80137728` | `__OSGetInterruptHandler` | high | reads the table that __OSSetInterruptHandler writes |
| `0x8013773C` | `__OSInterruptInit` | medium | clears the handler table, masks interrupts |
| `0x801377B0` | `SetInterruptMask` | medium | sets the mask bits of the MI, DSP, AI, EXI and PI registers |
| `0x80137A88` | `__OSMaskInterrupts` | medium | position in OSInit and argument masks |
| `0x80137B10` | `__OSUnmaskInterrupts` | medium | called after each handler is installed |
| `0x80137B98` | `__OSDispatchInterrupt` | high | runs on every external interrupt |
| `0x80137F2C` | `__OSModuleInit` | medium | clears 0x800030C8 onward; order in OSInit |
| `0x80137F44` | `OSInitMessageQueue` | medium | initialises two thread queues and a message array |
| `0x80137FA4` | `OSSendMessage` | high | waits for space, appends a message, wakes the receivers |
| `0x8013806C` | `OSReceiveMessage` | high | waits for a message, removes it, wakes the senders |
| `0x80138148` | `OSGetPhysicalMemSize` | high | reads 0x80000028 |
| `0x80138154` | `OSGetConsoleSimulatedMemSize` | high | reads 0x800000F0 |
| `0x80138320` | `__OSInitMemoryProtection` | medium | sets the MI registers, then the BATs in real mode |
| `0x80138438` | `OSInitMutex` | medium | initialises a thread queue, an owner and a count |
| `0x80138470` | `OSLockMutex` | high | waits while another thread owns it, raising that thread's priority |
| `0x8013854C` | `OSUnlockMutex` | high | counts down, releases it and wakes the waiting threads |
| `0x80138614` | `__OSUnlockAllMutex` | medium | called when a thread exits or is cancelled |
| `0x80138684` | `OSInitCond` | medium | only initialises a thread queue; next to the mutex functions |
| `0x801386A4` | `OSWaitCond` | medium | releases a mutex, sleeps, locks it again |
| `0x80138778` | `OSSignalCond` | medium | only wakes a thread queue |
| `0x801387B4` | `__OSReboot` | medium | masks interrupts, starts the DVD drive again and reads from the disc |
| `0x80138AF4` | `OSRegisterResetFunction` | medium | inserts into a list sorted by priority; library inits call it |
| `0x80138B78` | `Reset` | medium | writes the PI reset register |
| `0x80138BE8` | `__OSDoHotReset` | medium | turns the video off, then calls Reset |
| `0x80138C30` | `OSResetSystem` | medium | runs the reset function list, then reboots or resets |
| `0x80138EE8` | `OSGetResetCode` | high | reads the code from the PI reset register or from the reboot flag |
| `0x80139304` | `WriteSram` | high | writes through EXI with command 0xA0000100 |
| `0x8013941C` | `__OSInitSram` | medium | reads through EXI channel 0, device 1 |
| `0x80139558` | `__OSLockSram` | medium | locks the SRAM copy and returns its start |
| `0x801395B4` | `__OSLockSramEx` | medium | the same, returns offset 20 |
| `0x80139610` | `UnlockSram` | medium | updates the checksums, writes the SRAM, unlocks it |
| `0x8013994C` | `__OSUnlockSram` | medium | calls UnlockSram with offset 0 |
| `0x80139970` | `__OSUnlockSramEx` | medium | calls UnlockSram with offset 20 |
| `0x80139994` | `__OSSyncSram` | medium | returns the flag that the last SRAM write is done |
| `0x801399A4` | `__OSReadROM` | medium | EXI DMA read from the ROM chip, for the font loader |
| `0x80139AC8` | `OSGetSoundMode` | high | returns bit 2 of the SRAM flags |
| `0x80139B48` | `OSSetSoundMode` | high | changes that bit |
| `0x80139BEC` | `OSGetProgressiveMode` | high | returns bit 7 of the SRAM flags |
| `0x80139C5C` | `OSSetProgressiveMode` | high | changes that bit |
| `0x80139D00` | `OSGetWirelessID` | medium | reads a controller's entry in SRAM for the SI type check |
| `0x80139D84` | `OSSetWirelessID` | medium | changes that entry |
| `0x80139F58` | `SystemCallVector` | high | the stub copied to 0x80000C00 |
| `0x80139F78` | `__OSInitSystemCall` | high | copies that stub |
| `0x80139FE0` | `__OSThreadInit` | medium | builds the default thread at the end of OSInit |
| `0x8013A138` | `OSInitThreadQueue` | high | clears a head and a tail pointer |
| `0x8013A148` | `OSGetCurrentThread` | high | reads the pointer at 0xE4 |
| `0x8013A154` | `OSDisableScheduler` | high | adds one to the counter that SelectThread checks |
| `0x8013A194` | `OSEnableScheduler` | high | subtracts one from it |
| `0x8013A1D4` | `UnsetRun` | medium | unlinks a thread from its run queue |
| `0x8013A23C` | `__OSGetEffectivePriority` | medium | lowest priority value among the mutexes a thread owns |
| `0x8013A278` | `SetEffectivePriority` | medium | moves a thread to the queue of a new priority |
| `0x8013A438` | `__OSPromoteThread` | medium | called by OSLockMutex for the owner of the mutex |
| `0x8013A488` | `SelectThread` | medium | contains the idle loop at 0x8013A5D4 |
| `0x8013A6B0` | `__OSReschedule` | high | calls SelectThread if a switch is pending |
| `0x8013A6E0` | `OSCreateThread` | high | fills a thread, writes 0xDEADBABE at the end of its stack |
| `0x8013A8C8` | `OSExitThread` | high | OSCreateThread sets it as the return address |
| `0x8013A9AC` | `OSCancelThread` | medium | removes a thread in any state and wakes those that wait for it |
| `0x8013AB68` | `OSResumeThread` | high | counts the suspend count down and makes the thread ready |
| `0x8013ADF0` | `OSSuspendThread` | high | counts it up and takes the thread out of the queue |
| `0x8013AF60` | `OSSleepThread` | medium | called by VIWaitForRetrace with a queue |
| `0x8013B04C` | `OSWakeupThread` | medium | called by the retrace handler with that queue |
| `0x8013B150` | `OSClearStack` | medium | fills the unused part of the stack with one byte value |
| `0x8013B1FC` | `OSGetTime` | medium | returns the 64-bit time base |
| `0x8013B214` | `OSGetTick` | medium | returns the low half |
| `0x8013B21C` | `__OSGetSystemTime` | high | OSGetTime plus the offset at 0x800030D8 |
| `0x8013B280` | `__OSTimeToSystemTime` | high | adds the same offset to its argument |
| `0x8013B2D8` | `GetDates` | medium | splits a day number into year, month and day |
| `0x8013B474` | `OSTicksToCalendarTime` | medium | divides by the timer rate and by 86,400, then calls GetDates |
| `0x8013B67C` | `__init_user` | medium | last call before main |
| `0x8013B69C` | `__init_cpp` | medium | calls each function in the constructor table at 0x8018B740 |
| `0x8013B6F0` | `_ExitProcess` | medium | called at the end of exit; halts |
| `0x8013B710` | `SetExiInterruptMask` | medium | masks or unmasks a channel's interrupts by its callback |
| `0x8013B804` | `EXIImm` | high | starts an immediate transfer of up to 4 bytes |
| `0x8013BA60` | `EXIImmEx` | high | loop of EXIImm and EXISync in 4-byte steps |
| `0x8013BB00` | `EXIDma` | high | starts a DMA transfer |
| `0x8013BBEC` | `EXISync` | high | waits for the end of a transfer and copies the data |
| `0x8013BE38` | `EXIClearInterrupts` | high | writes the interrupt bits of a channel's status register |
| `0x8013BE80` | `EXISetExiCallback` | high | swaps a channel's callback, then sets the mask |
| `0x8013BEFC` | `__EXIProbe` | medium | tests the device-inserted bits and keeps the time at 0x800030C0 |
| `0x8013C070` | `EXIProbe` | medium | calls __EXIProbe, then EXIGetID |
| `0x8013C0F0` | `EXIProbeEx` | medium | the same with three results; used by CARDProbeEx |
| `0x8013C1A4` | `EXIAttach` | medium | probes, stores a callback, unmasks the interrupt |
| `0x8013C2B0` | `EXIDetach` | medium | clears the attached state, masks the interrupts |
| `0x8013C36C` | `EXISelect` | high | sets the device and frequency bits |
| `0x8013C498` | `EXIDeselect` | high | clears them |
| `0x8013C5A8` | `EXIIntrruptHandler` | high | EXIInit installs it for interrupt 9; the SDK spells it this way |
| `0x8013C670` | `TCIntrruptHandler` | high | EXIInit installs it for interrupt 10 (transfer complete) |
| `0x8013C958` | `EXIInit` | high | registers the EXI version string |
| `0x8013CB2C` | `EXILock` | high | locks a channel, or queues a callback |
| `0x8013CC20` | `EXIUnlock` | high | unlocks it and calls the queued callback |
| `0x8013CCFC` | `EXIGetState` | high | returns a channel's state word |
| `0x8013CD3C` | `EXIGetID` | medium | probes channel and device from EXIInit |
| `0x8013D390` | `__OSEnableBarnacle` | medium | EXIInit calls it to look for a debug serial port |
| `0x8013D54C` | `InitializeUART` | medium | sets the enabled mark 0xA5FF005A |
| `0x8013D5C4` | `WriteUARTN` | medium | sends characters with EXI commands 0xA001 and 0x2001 |
| `0x8013D7E0` | `SIBusy` | high | tests if a transfer is active |
| `0x8013D800` | `SIIsChanBusy` | medium | the same for one channel |
| `0x8013D83C` | `CompleteTransfer` | medium | reads the SI buffer after a transfer |
| `0x8013DB38` | `SIInterruptHandler` | high | SIInit installs it |
| `0x8013DE7C` | `SIEnablePollingInterrupt` | medium | changes the poll interrupt mask bit |
| `0x8013DF14` | `SIRegisterPollingHandler` | high | adds a function to a table of four, enables the interrupt |
| `0x8013DFE0` | `SIUnregisterPollingHandler` | high | removes it, disables the interrupt when the table is empty |
| `0x8013E0D4` | `SIInit` | high | registers the SI version string |
| `0x8013E188` | `__SITransfer` | high | fills the SI buffer and starts a transfer |
| `0x8013E394` | `SIGetStatus` | medium | returns a channel's part of the SI status register |
| `0x8013E410` | `SISetCommand` | high | writes a channel's output register |
| `0x8013E424` | `SITransferCommands` | high | writes 0x80000000 to the SI status register |
| `0x8013E434` | `SISetXY` | medium | changes the X and Y fields of the poll register |
| `0x8013E4A0` | `SIEnablePolling` | high | sets the enable bits of the poll register |
| `0x8013E53C` | `SIDisablePolling` | high | clears them |
| `0x8013E5A8` | `SIGetResponseRaw` | medium | reads a channel's two input registers when they are ready |
| `0x8013E67C` | `SIGetResponse` | medium | returns that response |
| `0x8013E7CC` | `SITransfer` | high | calls __SITransfer, or queues it with an alarm |
| `0x8013E938` | `GetTypeCallback` | medium | callback of the type request in SIGetType |
| `0x8013EBD0` | `SIGetType` | medium | returns a cached controller type, or asks for it |
| `0x8013ED94` | `SIGetTypeAsync` | medium | the same with a callback |
| `0x8013EED0` | `SISetSamplingRate` | high | its error text names it |
| `0x8013EFB4` | `SIRefreshSamplingRate` | high | calls it again with the stored rate |
| `0x8013EFD8` | `DBInit` | medium | first call after __init_data |
| `0x8013F000` | `__DBExceptionDestination` | medium | prints that name and the context, then halts |
| `0x8013F058` | `__DBIsExceptionMarked` | medium | tests a bit for an exception number in the debug interface |
| `0x8013F074` | `DBPrintf` | medium | variadic and empty in this build |
| `0x80140524` | `__DVDInitWA` | medium | called by DVDInit; prepares the drive workaround |
| `0x80140564` | `__DVDInterruptHandler` | high | DVDInit installs it for interrupt 21 |
| `0x801408C8` | `AlarmHandlerForTimeout` | medium | alarm of every drive command; masks the interrupt and reports a timeout |
| `0x80140938` | `Read` | medium | issues disc command 0xA8 |
| `0x80140AC8` | `DVDLowRead` | high | reads through it, with the seek workaround |
| `0x80140D60` | `DVDLowSeek` | high | issues disc command 0xAB |
| `0x80140DF4` | `DVDLowWaitCoverClose` | high | enables only the cover interrupt |
| `0x80140E20` | `DVDLowReadDiskID` | high | issues command 0xA8000040 for 32 bytes |
| `0x80140EC4` | `DVDLowStopMotor` | high | issues disc command 0xE3 |
| `0x80140F50` | `DVDLowRequestError` | high | issues disc command 0xE0 |
| `0x80140FDC` | `DVDLowInquiry` | high | issues disc command 0x12 |
| `0x80141078` | `DVDLowAudioStream` | high | issues disc command 0xE1 |
| `0x80141110` | `DVDLowRequestAudioStatus` | high | issues disc command 0xE2 |
| `0x8014119C` | `DVDLowAudioBufferConfig` | high | issues disc command 0xE4 |
| `0x80141238` | `DVDLowReset` | high | pulses the drive bit of the PI reset register |
| `0x801412F4` | `DVDLowBreak` | medium | sets two stop flags and returns 1 |
| `0x80141308` | `DVDLowClearCallback` | medium | takes the callback away and masks the cover interrupt |
| `0x80141324` | `__DVDLowSetWAType` | medium | stores two values; __DVDInitWA calls it with zeros |
| `0x801413A0` | `__DVDFSInit` | high | reads the file table address at 0x80000038 |
| `0x801413D8` | `DVDConvertPathToEntrynum` | high | its error text names it |
| `0x801416CC` | `DVDFastOpen` | medium | fills a file handle from an entry number |
| `0x80141740` | `DVDOpen` | high | its warning text names it; fills a file handle from a path |
| `0x80141808` | `DVDClose` | medium | only calls DVDCancel |
| `0x8014182C` | `entryToPath` | medium | builds a path by calling itself for the parent folder |
| `0x8014198C` | `DVDGetCurrentDir` | medium | passes the current folder to entryToPath |
| `0x80141A50` | `DVDChangeDir` | high | stores the entry of a path as the current folder |
| `0x80141AB0` | `DVDReadAsyncPrio` | high | its error text says DVDReadAsync(); returns without waiting |
| `0x80141BA0` | `DVDReadPrio` | high | its error text says DVDRead(); sleeps until the read ends; used by the movie reader |
| `0x80141CDC` | `DVDSeekAsyncPrio` | medium | its error text says DVDSeek(); returns without waiting |
| `0x80141DA4` | `DVDPrepareStreamAsync` | high | its error text names it |
| `0x80141EC4` | `DVDInit` | high | registers the DVD version string |
| `0x80142190` | `stateGettingError` | medium | requests the error code from the drive |
| `0x801421B8` | `CategorizeError` | medium | sorts the drive's error codes into classes |
| `0x8014226C` | `cbForStateGettingError` | medium | callback of that request |
| `0x80142F24` | `stateReady` | medium | takes the next command block from the queue |
| `0x80143154` | `stateBusy` | medium | starts the drive command of a block through a jump table |
| `0x80143474` | `cbForStateBusy` | medium | callback of each command that stateBusy starts |
| `0x80143B68` | `DVDReadAbsAsyncPrio` | high | queues command 1 (read) |
| `0x80143C44` | `DVDSeekAbsAsyncPrio` | high | queues command 2 (seek) |
| `0x80143D10` | `DVDReadAbsAsyncForBS` | medium | queues command 4; reads the boot data in __fstLoad |
| `0x80143DE0` | `DVDReadDiskID` | high | queues command 5 with 32 bytes |
| `0x80143EB4` | `DVDPrepareStreamAbsAsync` | high | queues command 6; called by DVDPrepareStreamAsync |
| `0x80143F78` | `DVDCancelStreamAsync` | medium | queues command 7, which sends 0xE1 with 0x10000 |
| `0x80144034` | `DVDStopStreamAtEndAsync` | medium | queues command 8, which sends 0xE1 with zeros |
| `0x801440F0` | `DVDGetStreamErrorStatusAsync` | medium | queues command 9, which sends 0xE2 with 0 |
| `0x80144274` | `DVDInquiryAsync` | high | queues command 14 with 32 bytes |
| `0x80144344` | `DVDReset` | high | calls DVDLowReset and clears the interrupts |
| `0x80144388` | `DVDGetCommandBlockStatus` | high | returns a block's state, with 3 shown as 1 |
| `0x801443D4` | `DVDGetDriveStatus` | high | the same for the running block; -1 after a fatal error, 8 when paused |
| `0x80144480` | `DVDSetAutoInvalidation` | high | swaps the flag that the read functions test before DCInvalidateRange |
| `0x80144490` | `DVDResume` | medium | clears the pause flags and calls stateReady |
| `0x801444E0` | `DVDCancelAsync` | medium | cancels a block by its state through a jump table |
| `0x8014475C` | `DVDCancel` | high | calls it and sleeps until the end |
| `0x8014482C` | `DVDGetCurrentDiskID` | high | returns 0x80000000 |
| `0x80144834` | `DVDCheckDisk` | medium | tests the drive state and the cover register |
| `0x8014492C` | `__DVDPrepareResetAsync` | medium | clears the queue and cancels the running block; called on reboot |
| `0x80144A80` | `__DVDClearWaitingQueue` | high | empties the four priority lists |
| `0x80144AB8` | `__DVDPushWaitingQueue` | high | appends a block to one of them |
| `0x80144B20` | `__DVDPopWaitingQueue` | high | takes the first block |
| `0x80144BC0` | `__DVDCheckWaitingQueue` | high | tests if a list has a block |
| `0x80144C18` | `__DVDDequeueWaitingQueue` | high | unlinks one block |
| `0x80144D94` | `__DVDStoreErrorCode` | medium | stores an error code in SRAM |
| `0x80144E10` | `DVDCompareDiskID` | medium | compares game code, company, disc number and version |
| `0x80145010` | `__fstLoad` | high | reads the boot data and prints the game name |
| `0x80145178` | `__VIRetraceHandler` | high | runs on interrupt 0x18 (VI) |
| `0x801453EC` | `VISetPostRetraceCallback` | high | swaps the function that the retrace handler calls after the register update |
| `0x80145430` | `getTiming` | medium | returns a timing table for a TV mode through a jump table |
| `0x801454D0` | `__VIInit` | high | writes the TV mode to 0x800000CC and the VI timing registers |
| `0x801456D0` | `VIInit` | high | registers the VI version string |
| `0x80145B80` | `VIWaitForRetrace` | high | sleeps until the retrace count changes |
| `0x80145BD4` | `setFbbRegs` | medium | computes the frame buffer address registers |
| `0x80145EA8` | `setVerticalRegs` | medium | computes the vertical timing registers; VISetBlack uses it too |
| `0x80146048` | `VIConfigure` | high | takes a render mode, checks its TV mode and computes all registers |
| `0x80146870` | `VIFlush` | high | hands the changed registers to the retrace handler |
| `0x801469A0` | `VISetNextFrameBuffer` | high | stores a frame buffer address and calls setFbbRegs |
| `0x80146A0C` | `VISetBlack` | high | stores a flag and calls setVerticalRegs |
| `0x80146A88` | `VIGetRetraceCount` | high | returns the count that the retrace handler increases |
| `0x80146ACC` | `getCurrentFieldEvenOdd` | medium | compares the beam position registers with the line count |
| `0x80146B34` | `VIGetNextField` | medium | the same with interrupts off, inverted |
| `0x80146BD0` | `VIGetCurrentLine` | medium | returns the line from the beam position registers |
| `0x80146C68` | `VIGetTvFormat` | high | maps the TV mode to a format; SISetSamplingRate switches on it |
| `0x80146CD0` | `VIGetDTVStatus` | high | returns bit 0 of the register at 0xCC00206E |
| `0x801471CC` | `UpdateOrigin` | medium | corrects a controller's stored centre values by the analog mode |
| `0x80147370` | `PADOriginCallback` | medium | calls UpdateOrigin, then enables polling |
| `0x80147434` | `PADOriginUpdateCallback` | medium | calls UpdateOrigin, or disables the controller on an error |
| `0x80147500` | `PADProbeCallback` | medium | enables polling without an origin; continues with the next controller |
| `0x801475D8` | `PADTypeAndStatusCallback` | medium | PADReset passes it to SIGetTypeAsync |
| `0x80147904` | `PADReceiveCheckCallback` | medium | PADRead passes it to an SI request; checks the reply |
| `0x80147A44` | `PADReset` | high | disables polling for a mask of controllers and asks for their types |
| `0x80147B54` | `PADRecalibrate` | high | as PADReset, but also handles the recalibration bit at 0x800030E3 |
| `0x80147C68` | `PADInit` | high | registers the PAD version string |
| `0x80147DB8` | `PADRead` | high | fills four 12-byte controller states |
| `0x801480B8` | `PADControlAllMotors` | medium | sends the motor command to all four channels |
| `0x80148184` | `PADControlMotor` | medium | sends it to one channel |
| `0x8014823C` | `PADSetSpec` | medium | chooses one of three functions that decode the controller reply |
| `0x80148584` | `SPEC2_MakeStatus` | medium | the decoder for current controllers |
| `0x80148AB0` | `SamplingHandler` | medium | calls the sampling callback on its own context |
| `0x80148B10` | `PADSetSamplingCallback` | high | swaps that callback, registers or removes the handler |
| `0x80148B64` | `__PADDisableRecalibration` | high | changes bit 0x40 at 0x800030E3 |
| `0x80148BE0` | `AIRegisterDMACallback` | high | swaps the function that __AIDHandler calls |
| `0x80148C24` | `AIInitDMA` | high | writes the audio DMA address and length |
| `0x80148CAC` | `AIStartDMA` | high | sets the enable bit at 0xCC005036 |
| `0x80148CC4` | `AIStopDMA` | high | clears that bit |
| `0x80148CDC` | `AIGetDMAStartAddr` | high | returns the address from the same registers |
| `0x80148CF8` | `AISetStreamPlayState` | high | changes the play bit, with the volume at zero meanwhile |
| `0x80148DD0` | `AIGetStreamPlayState` | high | returns bit 0 of the AI control register |
| `0x80148DE0` | `AISetDSPSampleRate` | high | changes the rate bit that the next function reads |
| `0x80148EC0` | `AIGetDSPSampleRate` | high | returns bit 6 of the AI control register, inverted |
| `0x80148ED4` | `__AI_set_stream_sample_rate` | medium | changes bit 1 with the same steps; only AIInit calls it |
| `0x80148FA8` | `AIGetStreamSampleRate` | high | returns bit 1 of the AI control register |
| `0x80148FB8` | `AISetStreamVolLeft` | high | writes the low byte of the AI volume register |
| `0x80148FD4` | `AIGetStreamVolLeft` | high | reads it |
| `0x80148FE4` | `AISetStreamVolRight` | high | writes the second byte |
| `0x80149000` | `AIGetStreamVolRight` | high | reads it |
| `0x80149010` | `AIInit` | high | registers the AI version string |
| `0x8014917C` | `AIReset` | high | clears the flag that AIInit sets |
| `0x80149188` | `__AISHandler` | medium | acknowledges the AI interrupt, passes the sample counter on |
| `0x80149204` | `__AIDHandler` | medium | acknowledges the audio DMA interrupt, calls the callback |
| `0x801492B0` | `__AICallbackStackSwitch` | medium | calls the callback on another stack |
| `0x80149308` | `__AI_SRC_INIT` | high | measures the sample counter against OSGetTime to align the rate converter |
| `0x801494EC` | `ARRegisterDMACallback` | high | swaps the function that __ARHandler calls |
| `0x80149530` | `ARGetDMAStatus` | high | returns the ARAM DMA bit of the DSP control register |
| `0x8014956C` | `ARStartDMA` | high | writes the ARAM DMA registers |
| `0x8014965C` | `ARInit` | high | registers the AR version string |
| `0x80149720` | `ARReset` | high | clears the flag that ARInit sets |
| `0x8014972C` | `ARGetBaseAddress` | high | returns 0x4000 |
| `0x80149734` | `ARGetSize` | high | returns the size that ARInit found |
| `0x8014973C` | `__ARHandler` | high | ARInit installs it for interrupt 6 |
| `0x801497B4` | `__ARChecksize` | high | finds the ARAM size with test patterns |
| `0x8014AFA8` | `__ARQServiceQueueLo` | medium | copies the next part of a low-priority request |
| `0x8014B0AC` | `__ARQInterruptServiceRoutine` | high | ARQInit registers it as the ARAM callback |
| `0x8014B178` | `ARQInit` | high | registers the ARQ version string |
| `0x8014B1E8` | `ARQReset` | high | clears the flag that ARQInit sets |
| `0x8014B1F4` | `ARQPostRequest` | high | fills a request and queues it by priority |
| `0x8014B350` | `DSPCheckMailToDSP` | high | returns the busy bit at 0xCC005000 |
| `0x8014B360` | `DSPCheckMailFromDSP` | high | returns the busy bit at 0xCC005004 |
| `0x8014B370` | `DSPReadMailFromDSP` | high | reads both halves of that mailbox |
| `0x8014B388` | `DSPSendMailToDSP` | high | writes both halves of the other mailbox |
| `0x8014B39C` | `DSPInit` | high | registers the DSP version string |
| `0x8014B460` | `DSPReset` | high | sets the reset bits and clears the flag that DSPInit sets |
| `0x8014B4A8` | `DSPHalt` | high | sets the halt bit |
| `0x8014B4E8` | `DSPGetDMAStatus` | high | returns bit 0x200 of the DSP control register |
| `0x8014B4F8` | `DSPAddTask` | medium | called with the task that __AXOutInitDSP builds |
| `0x8014B568` | `__DSP_debug_printf` | medium | variadic and empty; gets the debug texts |
| `0x8014B5B8` | `__DSPHandler` | high | handles the 0xDCD1xxxx mails |
| `0x8014B9DC` | `__DSP_exec_task` | medium | sends the save and restore addresses of two tasks as mails |
| `0x8014BB7C` | `__DSP_boot_task` | high | its debug text names it |
| `0x8014BD08` | `__DSP_insert_task` | high | inserts a task into the list by priority |
| `0x8014BDA8` | `__DSP_remove_task` | high | unlinks a task |
| `0x8014BE40` | `__CARDExtHandler` | medium | removal callback; CARDMountAsync passes it to EXIAttach |
| `0x8014BF18` | `__CARDExiHandler` | medium | reads and clears the card status, then retries or reports |
| `0x8014C030` | `__CARDTxHandler` | medium | DMA callback of the read and write functions |
| `0x8014C0D8` | `__CARDUnlockedHandler` | medium | EXILock callback of the card functions |
| `0x8014C15C` | `__CARDEnableInterrupt` | high | sends card command 0x81 |
| `0x8014C21C` | `__CARDReadStatus` | high | sends card command 0x83 and reads one byte |
| `0x8014C30C` | `__CARDClearStatus` | high | sends card command 0x89 |
| `0x8014C3B8` | `TimeoutHandler` | medium | alarm of the card commands |
| `0x8014C45C` | `Retry` | medium | sends the stored command again |
| `0x8014C688` | `UnlockedCallback` | medium | continues a command when the EXI lock is free |
| `0x8014C798` | `__CARDStart` | high | selects the card and sets the timeout for commands 0xF1, 0xF2 and 0xF4 |
| `0x8014C94C` | `__CARDReadSegment` | high | sends command 0x52, reads 512 bytes by DMA |
| `0x8014CA80` | `__CARDPageProgram` | high | sends command 0xF2, writes 128 bytes by DMA |
| `0x8014CB9C` | `__CARDEraseSector` | high | sends command 0xF1 |
| `0x8014CC7C` | `CARDInit` | high | registers the CARD version string |
| `0x8014CD30` | `__CARDSetDiskID` | medium | sets the disc ID pointer in both control blocks |
| `0x8014CD68` | `__CARDGetControlBlock` | high | checks the channel, returns its block and marks it busy |
| `0x8014CE20` | `__CARDPutControlBlock` | high | stores the result code |
| `0x8014CE84` | `CARDGetResultCode` | high | returns that code; -128 for a wrong channel |
| `0x8014CEB4` | `CARDFreeBlocks` | high | counts free directory entries and free blocks |
| `0x8014D004` | `CARDGetSectorSize` | medium | returns one field of the control block |
| `0x8014D0D8` | `bitrev` | medium | reverses the bits of a word for the unlock |
| `0x8014D244` | `ReadArrayUnlock` | medium | reads the array with command 0x52 during the unlock |
| `0x8014D44C` | `__CARDUnlock` | high | random start value, bit reversal and a DSP task; called on mount |
| `0x8014DFA4` | `InitCallback` | medium | sends the unlock data to the DSP task |
| `0x8014E014` | `DoneCallback` | medium | ends the unlock with the DSP's answer |
| `0x8014E338` | `BlockReadCallback` | medium | reads the next segment |
| `0x8014E414` | `__CARDRead` | high | stores the count, address and callback, starts reading segments |
| `0x8014E478` | `BlockWriteCallback` | medium | writes the next page |
| `0x8014E554` | `__CARDWrite` | high | the same for writing pages |
| `0x8014E5B8` | `CARDGetXferredBytes` | high | returns the counter of a channel |
| `0x8014E5D0` | `__CARDGetFatBlock` | high | returns the pointer to the current block table |
| `0x8014E774` | `__CARDAllocBlock` | high | links free blocks in the table |
| `0x8014E88C` | `__CARDFreeBlock` | high | frees a chain of blocks |
| `0x8014E928` | `__CARDUpdateFatBlock` | high | sets the checksum, then erases and writes the table |
| `0x8014E9D4` | `__CARDGetDirBlock` | high | returns the pointer to the current directory |
| `0x8014EB74` | `__CARDUpdateDir` | high | the same as __CARDUpdateFatBlock for the directory |
| `0x8014EC38` | `__CARDCheckSum` | high | computes the sum and the inverted sum |
| `0x8014EDE8` | `VerifyID` | medium | checks the first block, also against the flash ID in SRAM |
| `0x8014F06C` | `VerifyDir` | medium | checks both directory copies |
| `0x8014F2AC` | `VerifyFAT` | medium | checks both copies of the block table |
| `0x8014F530` | `__CARDVerify` | medium | calls these three |
| `0x8014F5BC` | `CARDCheckExAsync` | high | checks and repairs the card's tables; returns the bytes to write |
| `0x8014FB4C` | `CARDCheckAsync` | high | calls it with a local result |
| `0x8014FB74` | `IsCard` | medium | checks the size and sector bits of an EXI ID |
| `0x8014FC40` | `CARDProbeEx` | high | probes, checks the ID and returns the card and sector size |
| `0x8014FDBC` | `DoMount` | high | unlocks the card and reads the system blocks step by step |
| `0x801501CC` | `__CARDMountCallback` | high | continues DoMount after each step |
| `0x80150304` | `CARDMountAsync` | high | attaches the EXI device, then calls DoMount |
| `0x801504A4` | `DoUnmount` | medium | detaches the EXI device, stores the result code |
| `0x80150540` | `CARDUnmount` | high | does the same for a mounted card |
| `0x80150730` | `__CARDFormatRegionAsync` | high | builds the system blocks from the SRAM ID, the time and the encoding |
| `0x80150D88` | `CARDFormatAsync` | high | calls it with the font encoding |
| `0x80150DD0` | `__CARDCompareFileName` | high | compares a 32-byte name |
| `0x801510F4` | `__CARDGetFileNo` | high | finds a file by name and game code |
| `0x80151244` | `CARDFastOpen` | high | opens a file by number |
| `0x80151348` | `CARDOpen` | high | opens a file by name |
| `0x80151464` | `CARDClose` | high | sets the channel of a file to -1 |
| `0x801514B8` | `__CARDIsOpened` | medium | returns 0; tested before a file is deleted |
| `0x801514C0` | `CreateCallbackFat` | medium | writes the directory entry after the blocks are reserved |
| `0x801515F0` | `CARDCreateAsync` | high | checks the name and the space, then reserves blocks |
| `0x80151810` | `__CARDSeek` | high | follows the block chain to an offset |
| `0x801519C8` | `ReadCallback` | medium | continues with the next block of a read |
| `0x80151AF8` | `CARDReadAsync` | high | seeks and starts __CARDRead |
| `0x80151C3C` | `WriteCallback` | medium | continues with the next block of a write |
| `0x80151DAC` | `EraseCallback` | medium | writes a block after it was erased |
| `0x80151E5C` | `CARDWriteAsync` | high | seeks and starts __CARDEraseSector |
| `0x80151F70` | `DeleteCallback` | medium | frees the blocks after the directory is written |
| `0x80152014` | `CARDFastDeleteAsync` | high | deletes a file by number |
| `0x80152140` | `CARDDeleteAsync` | high | deletes a file by name |
| `0x80152250` | `UpdateIconOffsets` | high | computes the banner and icon offsets |
| `0x80152448` | `CARDGetStatus` | high | copies a directory entry to a status block |
| `0x8015255C` | `CARDSetStatusAsync` | high | the other way, then updates the directory |
| `0x801526D0` | `CARDRenameAsync` | high | checks two names, then updates the directory |
| `0x801528CC` | `CARDGetSerialNo` | high | combines the 32 serial bytes with xor |
| `0x80152990` | `__GXDefaultTexRegionCallback` | medium | chooses a texture region by format and mipmap |
| `0x80152AB0` | `__GXShutdown` | medium | only a pointer in data refers to it; clears the callbacks and aborts the frame |
| `0x80152C40` | `GXInit` | high | registers the GX version string |
| `0x801533D8` | `__GXInitGX` | high | GXInit calls it; sets every default state |
| `0x80153D10` | `GXCPInterruptHandler` | high | installed for interrupt 17 (CP) |
| `0x80153E44` | `GXInitFifoBase` | high | sets a FIFO's start, size and limits |
| `0x80153EB0` | `GXInitFifoPtrs` | high | sets its read and write pointers |
| `0x80153F20` | `GXInitFifoLimits` | high | stores the two limits |
| `0x80153F2C` | `GXSetCPUFifo` | high | writes the PI FIFO registers |
| `0x80154054` | `GXSetGPFifo` | high | writes the CP FIFO registers |
| `0x801541CC` | `GXSaveCPUFifo` | medium | calls the next function |
| `0x801541EC` | `__GXSaveCPUFifoAux` | medium | flushes and copies the PI pointer to a FIFO object |
| `0x801542C8` | `GXGetFifoPtrs` | high | returns the read and write pointers |
| `0x80154360` | `GXSetBreakPtCallback` | high | swaps the function for the CP break point |
| `0x801543A4` | `GXEnableBreakPt` | medium | writes the CP break point with the FIFO stopped |
| `0x80154430` | `__GXFifoInit` | high | GXInit calls it; installs the CP handler |
| `0x8015447C` | `__GXFifoReadEnable` | high | sets bit 0 of the CP control register |
| `0x801544A0` | `__GXFifoReadDisable` | high | clears it |
| `0x801544C4` | `__GXFifoLink` | high | changes bit 4 of that register |
| `0x801544F8` | `__GXWriteFifoIntEnable` | high | changes bits 2 and 3 of it |
| `0x80154528` | `__GXWriteFifoIntReset` | high | writes the CP clear register |
| `0x80154558` | `__GXCleanGPFifo` | medium | called by GXAbortFrame; resets the pointers of the GP FIFO |
| `0x80154658` | `GXGetCPUFifo` | high | returns the object that GXSetCPUFifo stored |
| `0x80154660` | `GXGetGPFifo` | high | returns the object that GXSetGPFifo stored |
| `0x80154668` | `GXSetVtxDesc` | high | changes the vertex descriptor through a jump table |
| `0x801548D4` | `__GXSetVCD` | high | sends CP registers 0x50 and 0x60 and XF 0x1008 |
| `0x80154990` | `__GXCalculateVLim` | medium | adds up the vertex size |
| `0x80154AB4` | `GXClearVtxDesc` | high | resets the descriptor |
| `0x80154AEC` | `GXSetVtxAttrFmt` | high | changes a vertex format through a jump table |
| `0x80154D48` | `GXSetVtxAttrFmtv` | high | the same for a list |
| `0x80154FC8` | `__GXSetVAT` | high | sends the three CP format registers of changed formats |
| `0x80155064` | `GXSetArray` | high | sends CP registers 0xA0 and 0xB0 |
| `0x801550F0` | `GXInvalidateVtxCache` | high | sends command 0x48 |
| `0x80155100` | `GXSetTexCoordGen2` | high | sends the XF texture coordinate registers |
| `0x80155380` | `GXSetNumTexGens` | high | sends XF register 0x103F |
| `0x80155450` | `GXFlush` | high | sends the state and 32 zero bytes |
| `0x80155618` | `GXAbortFrame` | high | resets the graphics chip through the PI register |
| `0x80155788` | `GXSetDrawSync` | high | sends BP registers 0x48 and 0x47 with a token |
| `0x8015583C` | `GXReadDrawSync` | high | reads the PE token register |
| `0x80155848` | `GXSetDrawDone` | high | sends BP register 0x45 = 2 |
| `0x801558E0` | `GXPixModeSync` | high | sends the pixel control register again |
| `0x80155904` | `GXPokeAlphaMode` | high | writes PE register 3 |
| `0x80155918` | `GXPokeAlphaRead` | high | writes PE register 4 |
| `0x80155938` | `GXPokeAlphaUpdate` | high | changes bit 4 of PE register 1 |
| `0x80155950` | `GXPokeBlendMode` | high | changes the blend fields of PE register 1 |
| `0x801559B4` | `GXPokeColorUpdate` | high | changes bit 3 of PE register 1 |
| `0x801559CC` | `GXPokeDstAlpha` | high | writes PE register 2 |
| `0x801559F0` | `GXPokeDither` | high | changes bit 2 of PE register 1 |
| `0x80155A08` | `GXPokeZMode` | high | writes PE register 0 |
| `0x80155A28` | `GXSetDrawSyncCallback` | high | swaps the function that GXTokenInterruptHandler calls |
| `0x80155A6C` | `GXTokenInterruptHandler` | high | installed for interrupt 18 (PE token) |
| `0x80155AF4` | `GXSetDrawDoneCallback` | high | swaps the function that GXFinishInterruptHandler calls |
| `0x80155B38` | `GXFinishInterruptHandler` | high | installed for interrupt 19 (PE finish) |
| `0x80155BB8` | `__GXPEInit` | high | installs these two |
| `0x80155C2C` | `__GXSetDirtyState` | high | sends every changed state group |
| `0x80155CAC` | `GXBegin` | high | sends the state, a primitive byte and a vertex count |
| `0x80155D7C` | `__GXSendFlushPrim` | medium | sends primitive 0x98 with zeros |
| `0x80155E04` | `GXSetLineWidth` | high | bits 0 to 7 of BP register 0x22 |
| `0x80155E44` | `GXSetPointSize` | high | bits 8 to 15 of the same register |
| `0x80155E84` | `GXEnableTexOffsets` | medium | changes the line and point offset bits of a texture coordinate |
| `0x80155ECC` | `GXSetCullMode` | high | swaps values 1 and 2, sets the mode bits |
| `0x80155F10` | `GXSetCoPlanar` | high | changes mode bit 19 with the BP mask register |
| `0x80155F44` | `__GXSetGenMode` | high | sends BP register 0 |
| `0x80155F68` | `GXSetDispCopySrc` | high | sets the source rectangle for GXCopyDisp |
| `0x80155FE4` | `GXSetTexCopySrc` | high | the same for GXCopyTex |
| `0x80156060` | `GXSetDispCopyDst` | high | sets the stride for GXCopyDisp |
| `0x80156094` | `GXSetTexCopyDst` | high | the same for GXCopyTex, with a texture format |
| `0x801561C4` | `GXSetDispCopyFrame2Field` | high | bits 12 and 13 of the copy register; clears them for texture copies |
| `0x801561E8` | `GXSetCopyClamp` | high | changes the clamp bits of both copy registers |
| `0x80156478` | `GXSetDispCopyYScale` | high | sends BP register 0x4E, returns the line count |
| `0x80156544` | `GXSetCopyClear` | high | sends the clear colour and depth |
| `0x801565BC` | `GXSetCopyFilter` | high | sends BP registers 1 to 4 and the filter registers |
| `0x801567C4` | `GXSetDispCopyGamma` | high | bits 7 and 8 of the copy register |
| `0x801567D8` | `GXCopyDisp` | high | starts the copy to the frame buffer; frame_end calls it |
| `0x80156940` | `GXCopyTex` | high | starts a copy to a texture |
| `0x80156ACC` | `GXClearBoundingBox` | high | sends BP registers 0x55 and 0x56 |
| `0x80156B04` | `GXInitLightAttn` | high | stores six factors |
| `0x80156B20` | `GXInitLightAttnA` | high | stores the first three |
| `0x80156B30` | `GXInitLightAttnK` | high | stores the last three |
| `0x80156B40` | `GXInitLightSpot` | high | computes the first three from an angle and a jump table |
| `0x80156CD0` | `GXInitLightDistAttn` | high | computes the last three |
| `0x80156DA0` | `GXInitLightPos` | high | stores a position |
| `0x80156DB0` | `GXInitLightDir` | high | stores a negated direction |
| `0x80156DCC` | `GXInitSpecularDir` | high | stores a direction and a half-angle vector |
| `0x80156EB0` | `GXInitLightColor` | high | stores a colour |
| `0x80156EBC` | `GXLoadLightObjImm` | high | sends a 16-word light object to XF |
| `0x80156F38` | `GXSetChanAmbColor` | high | sends XF registers 0x100A and 0x100B |
| `0x80157028` | `GXSetChanMatColor` | high | sends XF registers 0x100C and 0x100D |
| `0x80157118` | `GXSetNumChans` | high | sends XF register 0x1009 |
| `0x80157154` | `GXSetChanCtrl` | high | sends the XF registers from 0x100E |
| `0x8015720C` | `GXGetTexBufferSize` | high | computes a size from the format, width, height and mipmaps |
| `0x80157368` | `__GetImageTileCount` | medium | computes the tile rows and columns; GXSetTexCopyDst uses it |
| `0x80157430` | `GXInitTexObj` | high | clears and fills a 32-byte texture object |
| `0x8015767C` | `GXInitTexObjCI` | high | calls it and stores a palette name |
| `0x801576C4` | `GXInitTexObjLOD` | high | sets the filter and mipmap fields |
| `0x80157828` | `GXInitTexObjWrapMode` | high | sets the two wrap fields |
| `0x80157844` | `GXGetTexObjData` | high | returns the image address |
| `0x80157850` | `GXGetTexObjWidth` | high | returns the width field plus one |
| `0x80157860` | `GXGetTexObjHeight` | high | returns the height field plus one |
| `0x80157870` | `GXGetTexObjFmt` | high | returns the format word |
| `0x80157878` | `GXGetTexObjMipMap` | high | tests the mipmap flag |
| `0x80157890` | `GXLoadTexObjPreLoaded` | high | sends the six BP registers of a texture unit |
| `0x80157A0C` | `GXLoadTexObj` | high | asks the region callback, then calls it |
| `0x80157A60` | `GXInitTlutObj` | high | fills a palette object; uses BP register 0x64 |
| `0x80157A98` | `GXGetTlutObjData` | medium | returns the palette address |
| `0x80157AA4` | `GXInitTexCacheRegion` | medium | GXInit calls it for each cache region |
| `0x80157B98` | `GXInitTlutRegion` | medium | GXInit calls it for each palette region |
| `0x80157BD0` | `GXInvalidateTexAll` | high | sends BP register 0x66 with 0x1000 and 0x1100 |
| `0x80157C18` | `GXSetTexRegionCallback` | high | swaps the function that GXLoadTexObj calls |
| `0x80157C2C` | `GXSetTlutRegionCallback` | medium | swaps the next pointer |
| `0x80157C40` | `GXSetTexCoordScaleManually` | high | sets a scale by hand and marks the coordinate |
| `0x80157CBC` | `GXSetTexCoordCylWrap` | high | changes bit 17 of the scale registers |
| `0x80157D20` | `GXSetTexCoordBias` | high | changes bit 16 of the scale registers |
| `0x80157D84` | `__SetSURegs` | medium | sends the scale of one texture coordinate |
| `0x80157E24` | `__GXSetSUTexRegs` | medium | calls it for each stage in use |
| `0x80157FA0` | `__GXSetTmemConfig` | high | sends the texture memory registers from fixed tables |
| `0x801582F4` | `GXSetTevIndirect` | high | sends BP register 0x10 plus the stage |
| `0x80158360` | `GXSetIndTexMtx` | high | sends three BP registers of an indirect matrix |
| `0x801584D8` | `GXSetIndTexCoordScale` | high | sends the indirect scale registers |
| `0x8015861C` | `GXSetIndTexOrder` | high | sends the indirect order register |
| `0x80158708` | `GXSetNumIndStages` | high | mode bits 16 to 18 |
| `0x8015872C` | `GXSetTevDirect` | high | calls GXSetTevIndirect with zeros |
| `0x80158774` | `GXSetTevIndWarp` | high | calls it with the signed and replace flags |
| `0x801587D8` | `GXSetTevIndTile` | high | sets a tile matrix, then calls it |
| `0x80158984` | `GXSetTevIndBumpST` | high | calls it for three stages |
| `0x80158A90` | `GXSetTevIndBumpXYZ` | high | calls it for one stage with bias 7 |
| `0x80158AD8` | `__GXSetIndirectMask` | high | changes the low byte of the texture mask register |
| `0x80158B08` | `__GXFlushTextureState` | high | sends that register again |
| `0x80158B2C` | `GXSetTevOp` | high | sends both combiner registers from a table of five modes |
| `0x80158BB8` | `GXSetTevColorIn` | high | the four input fields of a colour combiner register |
| `0x80158BFC` | `GXSetTevAlphaIn` | high | the same for alpha |
| `0x80158C40` | `GXSetTevColorOp` | high | the operation fields of a colour combiner register |
| `0x80158CA8` | `GXSetTevAlphaOp` | high | the same for alpha |
| `0x80158D10` | `GXSetTevColor` | high | sends one register colour, the second half three times |
| `0x80158D8C` | `GXSetTevColorS10` | high | the same with signed 10-bit values |
| `0x80158E08` | `GXSetTevKColor` | high | sends BP registers from 0xE0 with the constant flag |
| `0x80158E7C` | `GXSetTevKColorSel` | high | bits 4 and 14 of the constant selection registers |
| `0x80158ED8` | `GXSetTevKAlphaSel` | high | bits 9 and 19 of the same registers |
| `0x80158F34` | `GXSetTevSwapMode` | high | bits 0 to 3 of an alpha combiner register |
| `0x80158F7C` | `GXSetTevSwapModeTable` | high | the low bits of two constant selection registers |
| `0x80158FFC` | `GXSetAlphaCompare` | high | sends the alpha test register |
| `0x80159040` | `GXSetZTexture` | high | sends the two depth texture registers |
| `0x801590CC` | `GXSetTevOrder` | high | sends the texture and colour order of a stage |
| `0x80159268` | `GXSetNumTevStages` | high | mode bits 10 to 13 |
| `0x80159290` | `GXSetFog` | high | computes and sends the fog registers |
| `0x801594B4` | `GXInitFogAdjTable` | high | computes ten range factors |
| `0x80159664` | `GXSetFogRangeAdj` | high | sends them |
| `0x80159788` | `GXSetBlendMode` | high | the blend fields of the pixel mode register |
| `0x801597DC` | `GXSetColorUpdate` | high | bit 3 of that register |
| `0x80159808` | `GXSetAlphaUpdate` | high | bit 4 of that register |
| `0x80159834` | `GXSetZMode` | high | the three fields of the depth register |
| `0x80159868` | `GXSetZCompLoc` | high | bit 6 of the pixel control register |
| `0x8015989C` | `GXSetPixelFmt` | high | the format fields of the pixel control register |
| `0x80159970` | `GXSetDither` | high | bit 2 of the pixel mode register |
| `0x8015999C` | `GXSetDstAlpha` | high | a value and an enable bit at 8 |
| `0x801599D8` | `GXSetFieldMask` | high | sends BP register 0x44 |
| `0x80159A10` | `GXSetFieldMode` | high | sends BP register 0x68 between two texture flushes |
| `0x80159A88` | `GXBeginDisplayList` | high | redirects the CPU FIFO to a buffer |
| `0x80159B50` | `GXEndDisplayList` | high | restores it and returns the size |
| `0x80159C24` | `GXCallDisplayList` | high | sends command 0x40 |
| `0x80159C94` | `GXProject` | medium | multiplies a point by a matrix, a projection and a viewport |
| `0x80159E08` | `GXSetProjection` | high | sends XF registers from 0x1020 |
| `0x80159EAC` | `GXSetProjectionv` | high | the same from a stored form |
| `0x80159F38` | `GXGetProjectionv` | high | returns that form |
| `0x80159F80` | `GXLoadPosMtxImm` | high | sends 12 words to XF |
| `0x80159FD0` | `GXLoadNrmMtxImm` | high | sends 9 words to XF |
| `0x8015A020` | `GXSetCurrentMtx` | high | changes the position matrix field |
| `0x8015A054` | `GXLoadTexMtxImm` | high | sends 8 or 12 words to XF, by the matrix type |
| `0x8015A108` | `__GXSetViewport` | high | sends XF registers from 0x101A |
| `0x8015A198` | `GXSetViewport` | high | stores six values and calls it |
| `0x8015A1E0` | `GXGetViewportv` | high | returns these values |
| `0x8015A204` | `GXSetScissor` | high | sends the two scissor registers |
| `0x8015A27C` | `GXSetScissorBoxOffset` | high | sends one register with two halved offsets |
| `0x8015A2BC` | `GXSetClipMode` | high | sends XF register 0x1005 |
| `0x8015A2E4` | `__GXSetMatrixIndex` | high | sends CP registers 0x30 and 0x40 and XF 0x1018 and 0x1019 |
| `0x8015A368` | `GXSetGPMetric` | high | sets the performance counters through jump tables |
| `0x8015ABB0` | `GXClearGPMetric` | high | writes 4 to the CP clear register |
| `0x8017F8E8` | `exit` | medium | __start jumps here after main |

## Blockers fixed, in order

| Guest address | What was missing | Fix |
| --- | --- | --- |
| `0x80137878` | DSP control register | DSP registers, mailboxes and ARAM DMA |
| `0x801352F8` | System call and interrupt vectors | Vectors run as host code |
| `0x00138208` | Code running with translation off | Address mapped back to `0x80000000` |
| `0x80158B14` | Graphics FIFO | Data accepted; drawn when there is a window |
| `0x80129B90` | Reply from the DSP audio program | Task mails answered, command lists mixed |
| `0x80141688` | File table that the apploader leaves in RAM | Loaded from the disc image |
| `0x80141030` | Drive info command `0x12` | Reports zeros |
| `0x80097DE4` | Draw-sync token | Tokens and draw-done answered |
| `0x8013A5D4` (idle) | Movie waited for audio playback | Audio DMA consumes its buffers at the right rate |
| `0x801410C8` | Streamed audio command `0xE1` | Track position advances with time |

## Stubs and simplifications

The runner prints the ones marked * when they are used.

- * Exception vectors and the system call vector run as host code.
- * Drive info is all zero.
- * Without a window, graphics FIFO data is dropped. Only draw-done and draw-sync are answered.
- To the game, the GPU never lags behind: the FIFO's pointers never move and its breakpoints never fire.
- The DSP's program is not run. The game uses Nintendo's AX mixer, and GXRuntime's model of it handles the command
  lists. Its resampling is linear, where the real one has a better filter.
- * Streamed audio setup is ignored. The music itself is decoded.
- Disc, EXI, SI and ARAM transfers finish at once.
- * The boot ROM behind EXI, which holds fonts, reads as zero.
- * Streamed music always plays at 48 kHz, even if the game asks for 32 kHz.
- Slot B is empty.
- Controllers are polled once per field, not as often as the game asks.
- The video beam position does not advance.
- The apploader is not run. Its results (file table, BI2 and arena end) are rebuilt from the disc.
- A reset does not go through the boot ROM and the apploader: the runner clears memory and the devices and loads the game
  again. Holding B, X and Start does this, as on the console. The memory card, the clock and ARAM keep their contents.

[hardware-coverage.md](hardware-coverage.md) says which of these a player could notice.

## Next step

Try the Windows version again for speed, sound and controllers, then play through more of the game and fix what breaks.
[game-code.md](game-code.md) describes the game's own code, and [lan-play.md](lan-play.md) covers the LAN mode.
