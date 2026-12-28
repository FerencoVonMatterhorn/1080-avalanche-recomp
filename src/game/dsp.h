/* The DSP interface at 0xCC005000: control register, mailboxes and ARAM DMA.
 * The DSP's program is not executed: it is Nintendo's AX mixer, which GXRuntime
 * models. */
#ifndef GAME_DSP_H
#define GAME_DSP_H

#include "core/types.h"
#include "gxruntime/ax_host.h"

#define DSP_BASE 0xCC005000u
#define DSP_REGISTER_BYTES 0x40u

struct Machine;

typedef struct Dsp {
    u16 regs[DSP_REGISTER_BYTES / 2];
    u16 control;
    u32 mails[8]; /* DSP to CPU, oldest first */
    u32 mail_count;
    u32 boot_command; /* 0x80F3xxxx mail still waiting for its argument */
    bool command_list; /* the next mail is a command list address */
    bool task_running;
    DolAxHost mixer;
} Dsp;

bool dsp_init(struct Machine* m);
void dsp_reset(struct Machine* m); /* ARAM keeps its contents */
bool dsp_interrupt_pending(const struct Machine* m);

#endif
