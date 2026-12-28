# Startup trace

Findings for `GTEE01` revision 0. Everything here was run on Linux x86_64 unless it is marked as an inference.

## Result

The game boots, loads its first files, plays its intro movie, enters its front end and, with no controller attached,
goes back to the movie. In the longest run (170 guest seconds, 82,620,000,123 cycles, stopped by the cycle limit) there
was no crash, unhandled hardware access or unknown disc command. **No missing service stops it now.** The next thing it
lacked was controller input, which works now: with Start and A pressed it goes through the title screen, the memory
card question, the main menu and the challenge, character and board menus.

Built with a window, it also draws. Frames saved on Linux show the Nintendo and Dolby logos, the title cards and the
intro movie in the right colors.

On an i5-11500, 10 guest seconds without graphics take 3.7 real seconds, now that the OS idle loop is skipped (7 seconds
before). With Mesa's software renderer on the same processor the window still falls short of real time. The Windows
version shows the intro movie on a PC with a graphics card; its speed there has not been measured.

| Guest time | What happens |
| --- | --- |
| 0 s | `__start`, SDK setup, first files loaded |
| 4.4 s | State 6: the intro movie, `choke-video.thp`. A frame taken from guest RAM at 10 s decodes to a correct picture. |
| 136.6 s | State 10: the front end. It loads `UI/bgFrontEnd1` and starts a streamed music track. |
| 168.3 s | The front end ends and state 6 starts again |

That the front end times out because nobody presses a button is an inference from this order.

The last address in that run is `0x8013A5D4`, the idle loop of the OS scheduler. It only shows that the CPU was waiting
for the next interrupt when the limit was reached. The run entered 1,278 distinct functions.

The trace is repeatable: three 6-second runs gave byte-identical traces of 1,530,163 lines. The longer runs were not
compared with each other. Traces from before the graphics FIFO registers existed differ from 0.08 seconds on: the
function at `0x801542C8` now reads the real FIFO write pointer instead of 0, which shifts everything after it by
16 cycles. Each function is still entered the same number of times.

## Race, speed and sound

Presses that lead to the first race of the novice challenge:

`--press "8:START 12:START 16:A 18:A 20:A 23:A 26:A 29:A 32:A 35:A 38:A 41:A 44:A 47:A 50:SUP/60"`

The race draws correctly in the frames looked at (up to 10 seconds into it, on Linux with software rendering). Nobody
has finished a race yet.

`src/game/fast_cpu.h` replaces the most used CPU helpers with inline versions. After 55.6 guest seconds of that run the
guest's RAM is identical with and without them. Without graphics the run takes 36 seconds on the server, so the CPU side
is faster than real time there. The program needs a processor with AVX2 and FMA (Intel since 2013, AMD since 2015).

`--record FILE.wav` writes the sound to a file (game audio, so keep it out of the repo). In a recording of that run the
movie, the menus and the race all have sound. It has only been measured, not listened to.

With a window, the game and the drawing run on separate threads (GXRuntime's design from Eternal Darkness). The game
waits for the drawing at each draw-done, at draw-sync tokens and when it reads the command processor's registers, because
it may reuse the memory afterwards. In a 50-second run with software rendering the busiest thread went from 42 to 22
seconds of work. `DOL_GX_THREAD=0` goes back to one thread.

## Memory card

Slot A holds a card with 251 blocks, kept in a file: `memory-card.raw` in the current directory when there is a window,
or the one named with `--card FILE`. A missing file is created as an empty, formatted card. Checked in saved frames: the
game offers to create its save, writes it (`Gameslot_1`), and reports "GAME DATA has been loaded" on the next start. The
file is a raw card image like the ones Dolphin uses, but moving saves between the two has not been tried.

## How to run it

The runner is an optional target. It needs `main.dol` and a plain ISO; neither belongs in the repo, and Git ignores
`dump/`, `build/` and disc image formats.

```sh
export PATH="$PWD/deps/toolchain/bin:$PATH"     # only if CMake and the compiler are installed there
cc -O2 -o build/rvz_to_iso tools/rvz_to_iso.c   # only for an RVZ; handles uncompressed RVZ files only
python3 tools/extract_dol.py game.iso dump/main.dol
cmake -S . -B build/game -DDOLRECOMP_EXECUTABLE="$PWD/build/dolrecomp/dolrecomp" -DGAME_DOL="$PWD/dump/main.dol"
cmake --build build/game --parallel --target gtee01-headless
./build/game/gtee01-headless --iso game.iso --map tools/gtee01.map --trace build/trace.txt dump/main.dol
```

The first build takes a few minutes. A run stops after 2 guest seconds (`--max-cycles`, at 486,000,000 cycles per
second) or 60 real seconds (`--timeout`), whichever is first, and prints the last functions entered and the stubs used.
`--trace-unique` logs each function once. `--press "8:START 16:START 20:A"` presses buttons at those guest times. `GAME_LOG_DISC=1` logs disc commands. `--dump-ram FILE` writes guest RAM,
which contains game data, so keep that file out of the repo.

Each trace line has the cycle count, guest address, LR, r1 and r3.

### With a window

`GAME_WINDOW` adds a second program, `gtee01`, that opens a window and draws. It needs a GXRuntime checkout with the
patches in `patches/gxruntime-window`, kept apart from the one for the headless runner.

```sh
git -C deps/GXRuntime worktree add --detach ../GXRuntime-gfx 8a47b0e
for patch in gxruntime-read-be32 gxruntime-window/0001-eternal-darkness gxruntime-window/0002-offscreen-and-mingw; do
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

F11 switches to full screen and back. The keyboard is controller 1, together with the first gamepad: arrow keys are the stick, Space is A, C is B, X is X, V
is Y, F is Z, Q and E are L and R, Enter is Start, WASD is the D-pad and the numpad is the C-stick. These are key
positions on a US keyboard. `GAME_WINDOW_SIZE=640x480` changes the window size.

How it works: writes to the graphics FIFO go straight to GXRuntime's renderer. When the FIFO that the CPU fills is not
the one the GPU reads, the game is recording a display list, and the data goes to RAM instead. A frame is shown when
the game points the video interface at it, and guest time is held to 59.94 fields per second.

### Windows build

Zig can cross-compile the same runner for 64-bit Windows. A 10-second run on a
Windows PC stopped at the same address and cycle count as on Linux, with the same number of function entries.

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
| `0x8013349C` | `PPCMfhid0` | high | single mfspr |
| `0x801334A4` | `PPCMthid0` | high | single mtspr |
| `0x801334AC` | `PPCMfl2cr` | high | single mfspr |
| `0x801334B4` | `PPCMtl2cr` | high | single mtspr |
| `0x801334E0` | `PPCMtmmcr0` | high | single mtspr |
| `0x80133558` | `PPCMfhid2` | high | single mfspr |
| `0x80133560` | `PPCMthid2` | high | single mtspr |
| `0x80133568` | `PPCMtwpar` | high | single mtspr |
| `0x801335A0` | `__OSFPRInit` | high | clears all FPRs and paired singles |
| `0x801336F0` | `ClearArena` | medium | clears the arena, depending on the reset code |
| `0x80133818` | `InquiryCallback` | medium | stores the drive's device code at 0x800030E6 |
| `0x80133854` | `OSInit` | high | registers the OS version string, prints "Dolphin OS" |
| `0x80133C2C` | `OSExceptionInit` | high | copies the vector stub to each exception vector |
| `0x80133ED4` | `__OSSetExceptionHandler` | high | swaps an entry in the handler table |
| `0x80133EF0` | `__OSGetExceptionHandler` | high | reads that table |
| `0x80133F04` | `OSExceptionVector` | high | the stub copied to the vectors |
| `0x80133FF8` | `__OSPSInit` | high | enables paired singles in HID2 and clears the GQRs |
| `0x80134060` | `OSRegisterVersion` | high | prints its argument with OSReport; every library init calls it |
| `0x8013408C` | `OSInitAlarm` | medium | installs a handler for exception 8 (decrementer) |
| `0x80134FD8` | `OSGetArenaHi` | high | returns the value OSInit read from 0x80000034 |
| `0x80134FE0` | `OSGetArenaLo` | high | returns the value OSInit read from 0x80000030 |
| `0x80134FE8` | `OSSetArenaHi` | high | stores it |
| `0x80134FF0` | `OSSetArenaLo` | high | stores it |
| `0x80134FF8` | `__OSInitAudioSystem` | medium | uploads a small DSP program and waits for a mail |
| `0x801352A0` | `DCInvalidateRange` | high | dcbi loop |
| `0x801352CC` | `DCFlushRange` | high | dcbf loop, then sc |
| `0x8013532C` | `DCFlushRangeNoSync` | medium | dcbst/dcbf loop without sc |
| `0x801353B0` | `ICInvalidateRange` | high | icbi loop |
| `0x80135810` | `__OSCacheInit` | high | prints the cache messages, enables L1 and L2 |
| `0x80135B58` | `OSSetCurrentContext` | medium | writes the pointers at 0xC0 and 0xD4 |
| `0x80135C40` | `OSLoadContext` | medium | called last in the interrupt path; ends in rfi |
| `0x80135D20` | `OSClearContext` | medium | called on a new stack context before callbacks |
| `0x8013612C` | `__OSContextInit` | high | installs a handler for exception 7 (FP unavailable) |
| `0x80136174` | `OSReport` | high | variadic; prints every banner |
| `0x801361F4` | `OSPanic` | high | variadic; callers pass a file name and line |
| `0x801376C0` | `OSDisableInterrupts` | high | clears MSR[EE] |
| `0x801376D4` | `OSEnableInterrupts` | high | sets MSR[EE] |
| `0x801376E8` | `OSRestoreInterrupts` | high | sets MSR[EE] from its argument |
| `0x8013770C` | `__OSSetInterruptHandler` | medium | called with an interrupt number and a function |
| `0x8013773C` | `__OSInterruptInit` | medium | clears the handler table, masks interrupts |
| `0x80137A88` | `__OSMaskInterrupts` | medium | position in OSInit and argument masks |
| `0x80137B10` | `__OSUnmaskInterrupts` | medium | called after each handler is installed |
| `0x80137B98` | `__OSDispatchInterrupt` | high | runs on every external interrupt |
| `0x80137F2C` | `__OSModuleInit` | medium | clears 0x800030C8 onward; order in OSInit |
| `0x80138320` | `__OSInitMemoryProtection` | medium | sets the MI registers, then the BATs in real mode |
| `0x8013941C` | `__OSInitSram` | medium | reads through EXI channel 0, device 1 |
| `0x80139F58` | `SystemCallVector` | high | the stub copied to 0x80000C00 |
| `0x80139F78` | `__OSInitSystemCall` | high | copies that stub |
| `0x80139FE0` | `__OSThreadInit` | medium | builds the default thread at the end of OSInit |
| `0x8013A488` | `SelectThread` | medium | contains the idle loop at 0x8013A5D4 |
| `0x8013AF60` | `OSSleepThread` | medium | called by VIWaitForRetrace with a queue |
| `0x8013B04C` | `OSWakeupThread` | medium | called by the retrace handler with that queue |
| `0x8013B1FC` | `OSGetTime` | medium | returns the 64-bit time base |
| `0x8013B214` | `OSGetTick` | medium | returns the low half |
| `0x8013B67C` | `__init_user` | medium | last call before main |
| `0x8013C958` | `EXIInit` | high | registers the EXI version string |
| `0x8013CD3C` | `EXIGetID` | medium | probes channel and device from EXIInit |
| `0x8013E0D4` | `SIInit` | high | registers the SI version string |
| `0x8013EFD8` | `DBInit` | medium | first call after __init_data |
| `0x8013F074` | `DBPrintf` | medium | variadic and empty in this build |
| `0x80140FDC` | `DVDLowInquiry` | high | issues disc command 0x12 |
| `0x801413D8` | `DVDConvertPathToEntrynum` | high | its error text names it |
| `0x80141A50` | `DVDOpen` | medium | calls it, then fills a file handle |
| `0x80141BA0` | `DVDReadAsyncPrio` | medium | refers to a "DVDRead()" error; used by the movie reader |
| `0x80141EC4` | `DVDInit` | high | registers the DVD version string |
| `0x80145178` | `__VIRetraceHandler` | high | runs on interrupt 0x18 (VI) |
| `0x801456D0` | `VIInit` | high | registers the VI version string |
| `0x80145B80` | `VIWaitForRetrace` | high | sleeps until the retrace count changes |
| `0x80147C68` | `PADInit` | high | registers the PAD version string |
| `0x80149010` | `AIInit` | high | registers the AI version string |
| `0x8014965C` | `ARInit` | high | registers the AR version string |
| `0x8014B178` | `ARQInit` | high | registers the ARQ version string |
| `0x8014B39C` | `DSPInit` | high | registers the DSP version string |
| `0x8014B4F8` | `DSPAddTask` | medium | called with the task that __AXOutInitDSP builds |
| `0x8014B5B8` | `__DSPHandler` | high | handles the 0xDCD1xxxx mails |
| `0x8014BB7C` | `__DSP_boot_task` | high | its debug text names it |
| `0x8014CC7C` | `CARDInit` | high | registers the CARD version string |
| `0x80152C40` | `GXInit` | high | registers the GX version string |
| `0x80155788` | `GXSetDrawSync` | high | sends BP registers 0x48 and 0x47 with a token |
| `0x8015583C` | `GXReadDrawSync` | high | reads the PE token register |
| `0x80155848` | `GXSetDrawDone` | high | sends BP register 0x45 = 2 |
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
- The GPU finishes each command at once, so the FIFO's pointers never move and its breakpoints never fire.
- The DSP's program is not run. The game uses Nintendo's AX mixer, and GXRuntime's model of it handles the command
  lists. Its resampling is linear, where the real one has a better filter.
- * Streamed audio setup is ignored. The music itself is decoded.
- Disc, EXI, SI and ARAM transfers finish at once.
- The boot ROM behind EXI, which holds fonts, reads as zero. SRAM settings are not kept between runs. Slot B is empty.
- Controllers are polled once per field, not as often as the game asks.
- The AI sample counter (`0xCC006C08`) and the video beam position do not advance. The code at `0x80149308` would wait
  forever on that counter; it has not been reached.
- The apploader is not run. Its results (file table, BI2 and arena end) are rebuilt from the disc.

## Next step

Play through more of the game and fix what breaks.
