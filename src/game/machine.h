#ifndef GAME_MACHINE_H
#define GAME_MACHINE_H

#include <stdio.h>

#include "core/cpu.h"
#include "game/audio.h"
#include "game/dsp.h"
#include "game/disc.h"
#include "game/exi.h"
#include "game/pad.h"
#include "gxruntime/audio_dma.h"
#include "gxruntime/cp.h"
#include "gxruntime/di.h"
#include "gxruntime/exi.h"
#include "gxruntime/interrupts.h"
#include "gxruntime/mi.h"
#include "gxruntime/mmio_bus.h"
#include "gxruntime/pe.h"
#include "gxruntime/si.h"

enum {
    CPU_HZ = 486000000,
    CYCLES_PER_TICK = 12, /* the time base runs at a quarter of the 162 MHz bus */
    CYCLES_PER_FIELD = (int)(CPU_HZ / 59.94),
    LOCKED_CACHE_SIZE = 0x4000,
};

struct Machine;
/* What draws the graphics. Without one, commands are dropped. */
typedef struct MachineVideo {
    void (*fifo_write)(u64 value, u8 size);  /* commands on their way to the GPU */
    void (*show_frame)(struct Machine* m);   /* the VI was pointed at a frame */
    void (*retrace)(struct Machine* m);      /* once per field */
    void (*read_pads)(DolPadState pads[4]);
    void (*rumble)(u32 channel, u32 command); /* 0 stop, 1 rumble, 2 brake */
    void (*play)(const s16* samples, u32 frames); /* 48 kHz stereo */
    void (*finish)(void);                    /* wait until all commands are drawn */
} MachineVideo;

typedef struct WidePanel {
    f32 anchor, left, right, top, bottom;
} WidePanel;

/* What the 2D race display needs to know between calls; see wide.c. */
typedef struct WideState {
    bool on;         /* --wide */
    bool race_drawn; /* in the frame being drawn */
    bool race_shown; /* in the last finished frame */
    bool begin, fade, scene, display, quarters;
    f32 anchor;
    WidePanel panel; /* the last one in a corner of a menu */
} WideState;

/* The CPU's write-gather pipe and the FIFO it fills. */
typedef struct WriteGather {
    u32 base, end, pointer; /* physical */
    bool wrapped;
    u8 line[32];
    u32 used;
} WriteGather;

typedef struct Machine {
    CPUState cpu;
    DolMmioBus bus;
    DolInterrupts interrupts;
    DolExi exi;
    ClockChip clock;
    MemoryCard card;
    AdapterSocket network;
    DolSiDevice si;
    DolDi di;
    DolMi mi;
    DolPe pe;
    DolCp cp;
    DolAudioDma audio;
    Audio sound;
    Dsp dsp;
    bool fifo_dropped;
    bool fifo_bp_command; /* the last FIFO write started a BP command */
    u16 pe_enables;
    WriteGather gather;
    const MachineVideo* video;
    bool frame_ready;
    WideState wide;
    u32 spr[1024];
    u8 locked_cache[LOCKED_CACHE_SIZE];
    FILE* disc;

    u64 cycles;        /* guest cycles before the current dispatch */
    s64 slice;         /* downcount when the current dispatch began */
    u64 next_retrace;
    u64 next_audio_block;
    DiscStream stream;
    bool decrementer_pending;
    bool devices_used; /* an interrupt line may have changed */

    bool reset_requested; /* the game used the console's reset register */
    bool stopped;
    u32 stop_pc;
    char stop_reason[160];
} Machine;

bool machine_init(Machine* m);
void machine_free(Machine* m);
/* Clear RAM, the CPU and the devices that a reset must quiet. The disc, the
 * memory card, the clock, the picture and the cycle count stay. */
void machine_reset(Machine* m);

u64 machine_now(const Machine* m);
/* Stop at the next dispatch boundary. Only the first reason is kept. */
void machine_stop(Machine* m, u32 pc, const char* format, ...)
    __attribute__((format(printf, 3, 4)));
/* Account for a finished dispatch and raise device events that became due. */
void machine_advance(Machine* m);
/* Handle a CPU exception or pending interrupt before the next dispatch. */
void machine_skip_idle(Machine* m);
void machine_exceptions(Machine* m);

/* Log a stubbed or simplified behavior the first time it is used. */
void machine_stub(Machine* m, const char* name);
void machine_print_stubs(FILE* out);

#endif
