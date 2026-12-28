# Hardware registers

Which hardware registers `GTEE01` revision 0 can touch, and what happens when it does. "Tested" means that it was run;
"read" means that it comes from reading the translated code; "inference" is a conclusion from that.

How it was found:

- A script followed constants through each function and listed 3,882 accesses in `0xCC00xxxx` and the locked cache.
  Registers reached only through a pointer passed as an argument can be missing.
- Two runs of about 48 and 54 guest seconds (the way to the first race, and other menu choices) used 166 combinations
  of register and direction. The runner answers all of them, and no other address outside RAM was used.
- Every listed access has a width that the runner's device models accept.

## By device

| Device | Address | Used for | Gaps |
| --- | --- | --- | --- |
| Command processor | `0xCC000000` | FIFO setup, breakpoints, performance setup | No interrupts, pointers stay still; harmless, see below |
| Pixel engine | `0xCC001000` | Draw-done, tokens, settings for direct pixel access | None that the game uses |
| Video interface | `0xCC002000` | Mode, frame address, retrace interrupt, cable type | Beam position is always 0; no component cable |
| Processor interface | `0xCC003000` | Interrupts, FIFO, reset | The reset button is never pressed |
| Memory interface | `0xCC004000` | Protection, two counters | Stored only; no memory faults |
| DSP, ARAM, audio DMA | `0xCC005000` | Sound | None found |
| Disc drive | `0xCC006000` | Reads, streamed music, error states | Errors end the program instead of reaching the game |
| Serial interface | `0xCC006400` | Controllers | One poll per field |
| EXI | `0xCC006800` | Memory card, settings, clock | Boot ROM reads as zero, slot B is empty, no network adapter |
| Audio interface | `0xCC006C00` | Streamed music, volume, sample counter | None found |
| FIFO port | `0xCC008000` | Drawing | None found |
| Locked cache | `0xE0000000` | `THPVideoDecode`, with DMA | None found |

Direct access to the frame buffer (`0xC8000000`) was not found in the code. Only `GXInit`'s helper sets it up.

## What a player could notice

Most serious first.

| Case | Guest address | What happens | Real hardware | Fix |
| --- | --- | --- | --- | --- |
| Leaving for the console's memory card screen (the purpose is an inference; the call asks the console to open its menu) | write to `0xCC003024` in `Reset` (`0x80138B78`) | The game starts again from the beginning. **Tested** with a forced reset | The console restarts and opens its own menu | None needed; there is no console menu here |
| A fatal error in the game | `PPCHalt` at `0x801334CC`, called by `OSPanic` | The program ends and says so; the window version shows a message. The stop was **tested** headless | Also stops | None needed |
| A disc read fails | `cbForStateBusy` | The program ends and names the disc offset | The game shows a disc error screen | None needed. To show the game's own screen, return an error and also accept command `0xE3` (stop motor) in `src/game/disc.c` |
| Mono sound chosen in the options | `OSSetSoundMode`, called at `0x80032468` | Kept in `console-settings.bin`. The file is tested; choosing mono in the game's menu was not | Kept by the console | None needed |
| Progressive scan | `VIGetDTVStatus` in `0x80099328` | Never offered, because no component cable is reported | Offered with that cable | None needed. Reporting the cable alone would break the picture, see the beam position below |
| LAN play | EXI channel 0, device 2 | No adapter answers, unless `--lan` is given. Then two copies on one PC connect. **Tested** headless | Broadband adapter | See [lan-play.md](lan-play.md) for what is left |

## Why the other gaps do no harm

| Gap | Reason | Basis |
| --- | --- | --- |
| Beam position (`0xCC00202C`, `0xCC00202E`) is 0 | `VIGetNextField` always gives the same field. Only movies marked as odd-field or even-field use it, and all 16 movies on the disc are marked as neither | read, movie headers checked |
| The same, for mode changes | `getCurrentFieldEvenOdd` returns 0, and with that `__VIRetraceHandler` **never applies a new video mode**. The mode set at startup equals `VIInit`'s, so no change is waiting (checked in a RAM dump) | read and tested |
| No command processor interrupt | It only matters when the GPU is behind the CPU, and here it never is. The game sets a breakpoint every frame but no callback for it | read |
| Two draw-sync tokens close together give one interrupt | The game sets no token callback. It polls the register for `0xB000` in `frame_end`, and nothing waits for `0xB001` at the start of a frame | read |
| Draw-done and tokens are recognised by the byte `0x61` before a word | Vertex data could look the same, so only writes from the SDK's draw-sync and draw-done functions count | tested |
| Counters at `0xCC00404E` and `0xCC004050` stay 0 | `GXAbortFrame` and `__GXShutdown` wait until they stop changing | tested in the reset run |
| No memory, error, debugger or reset button interrupts | Nothing raises them | inference |
| EXI channel 2 has no device | Only the debugger code at `0x8018ACAC` to `0x8018B5EC` uses it | read |

There is no GPU hang check and no code that reads the performance counters.

## The list of stubs

What the entries under "Stubs and simplifications" in [startup.md](startup.md#stubs-and-simplifications) mean for a player.

| Stub | Does the game depend on it? | What a player notices |
| --- | --- | --- |
| Exception and system call vectors in C | Yes, all the time | Nothing; the runner checks that RAM holds the code it replaces |
| Drive info is zero | No. Only `OSInit` asks, for the device code | Nothing |
| No drawing without a window | Only draw-done and tokens | Nothing in the version with a window |
| GPU finishes at once | It never waits for a slow GPU | No slowdown where a console would drop frames (inference) |
| Mixer modelled, linear resampling | Yes, for all effects | At most a slightly different tone (inference) |
| Streamed audio setup ignored | No | Nothing; the music plays |
| Transfers finish at once | No order problem in any run so far | Shorter loading |
| Boot ROM is zero | Its font is loaded at startup. The callers found that draw with it are the disc error and progressive scan screens; two more drawing functions have no known caller | Text would be missing there, but neither screen can appear now (read) |
| Settings | Sound mode only, see above | Nothing; they are kept in a file |
| Slot B is empty | Slot A is enough to save; whether the game ever offers slot B was not traced | Saving to slot B is not possible |
| One controller poll per field | No. The game asks for a poll at lines 0 and 246, and the last of those is about 1 ms before the next field | Nothing |
| Beam position does not advance | No, see above | Nothing |
| Apploader not run | Its results are needed and are rebuilt | Nothing |
| Soft reset (B, X and Start) | Yes, players use it | Nothing; the game restarts |
