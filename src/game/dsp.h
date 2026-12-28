/* The DSP interface at 0xCC005000: control register, mailboxes and ARAM DMA.
 * There is no DSP program execution; see dsp.c for what is stubbed. */
#ifndef GAME_DSP_H
#define GAME_DSP_H

#include "core/types.h"

#define DSP_BASE 0xCC005000u
#define DSP_REGISTER_BYTES 0x40u

struct Machine;

typedef struct Dsp {
    u16 regs[DSP_REGISTER_BYTES / 2];
    u16 control;
    u32 mail; /* DSP to CPU; bit 31 set while unread */
} Dsp;

bool dsp_init(struct Machine* m);
bool dsp_interrupt_pending(const struct Machine* m);

#endif
