#include "game/dsp.h"

#include <inttypes.h>
#include <string.h>

#include "game/machine.h"
#include "gxruntime/aram.h"

enum {
    CPU_MAIL_HI = 0x00, CPU_MAIL_LO = 0x02, DSP_MAIL_HI = 0x04, DSP_MAIL_LO = 0x06,
    CONTROL = 0x0A, ARAM_MODE = 0x16, ARAM_COUNT_LO = 0x2A,
    AUDIO_DMA_START = 0x30, AUDIO_DMA_END = 0x3C,
};

enum {
    CSR_RESET = 0x0001, CSR_CPU_INT = 0x0002, CSR_HALT = 0x0004,
    CSR_AID_INT = 0x0008, CSR_AID_MASK = 0x0010,
    CSR_ARAM_INT = 0x0020, CSR_ARAM_MASK = 0x0040,
    CSR_DSP_INT = 0x0080, CSR_DSP_MASK = 0x0100,
    CSR_INTERRUPTS = CSR_AID_INT | CSR_ARAM_INT | CSR_DSP_INT,
    CSR_STORED = CSR_HALT | CSR_AID_MASK | CSR_ARAM_MASK | CSR_DSP_MASK | 0x0800,
};

static void aram_dma(Machine* m)
{
    const u16* r = m->dsp.regs;
    const u32 ram = ((u32)r[0x20 / 2] << 16 | r[0x22 / 2]) & 0x03FFFFE0u;
    const u32 aram = (u32)r[0x24 / 2] << 16 | r[0x26 / 2];
    const u32 count = (u32)r[0x28 / 2] << 16 | r[0x2A / 2];
    const u32 size = count & 0x7FFFFFE0u;
    if (size > m->cpu.ram_size || ram > m->cpu.ram_size - size) {
        machine_stop(m, m->cpu.pc, "ARAM DMA outside RAM: 0x%08" PRIX32 "+0x%" PRIX32, ram, size);
        return;
    }
    /* Only the internal 16 MB exist; there is no expansion ARAM. */
    if (aram < ARAM_SIZE && size <= ARAM_SIZE - aram) {
        if (count >> 31) aram_dma_to_ram(m->cpu.ram, GC_RAM_BASE + ram, ARAM_BASE + aram, size);
        else aram_dma_to_aram(m->cpu.ram, GC_RAM_BASE + ram, ARAM_BASE + aram, size);
    } else if (count >> 31) {
        memset(m->cpu.ram + ram, 0, size);
    }
    m->dsp.control |= CSR_ARAM_INT;
}

static void write_control(Machine* m, u16 value)
{
    Dsp* dsp = &m->dsp;
    const bool was_halted = dsp->control & CSR_HALT;
    const u16 pending = dsp->control & CSR_INTERRUPTS & ~value;
    dsp->control = (value & CSR_STORED) | pending; /* reset completes at once */
    if (value & CSR_AID_INT) dol_audio_dma_ack_interrupt(&m->audio);
    if (value & CSR_RESET) dsp->mail = 0;
    if (was_halted && !(value & CSR_HALT)) {
        /* OSInit uploads a tiny program and only waits for a mail from it. */
        machine_stub(m, "DSP: no program execution; a boot mail is sent when it is unhalted");
        dsp->mail = 0x80544348u;
    }
}

static bool dsp_read(void* user, CPUState* cpu, u32 ea, u8 size, u64* value)
{
    Machine* m = user;
    Dsp* dsp = &m->dsp;
    const u32 offset = ea - DSP_BASE;
    if (size == 4) {
        u64 high, low;
        if (!dsp_read(user, cpu, ea, 2, &high) || !dsp_read(user, cpu, ea + 2, 2, &low))
            return false;
        *value = high << 16 | low;
        return true;
    }
    if (size != 2 || offset & 1) return false;
    if (offset >= AUDIO_DMA_START && offset < AUDIO_DMA_END) {
        dol_audio_dma_dsp_mmio_read(&m->audio, offset, size, value);
        return true;
    }
    switch (offset) {
    case CPU_MAIL_HI: *value = dsp->regs[0] & 0x7FFFu; return true; /* taken at once */
    case DSP_MAIL_HI: *value = dsp->mail >> 16; return true;
    case DSP_MAIL_LO:
        *value = dsp->mail & 0xFFFFu;
        dsp->mail &= 0x7FFFFFFFu;
        return true;
    case CONTROL:
        *value = dsp->control | (dol_audio_dma_interrupt_pending(&m->audio) ? CSR_AID_INT : 0);
        return true;
    case ARAM_MODE: *value = dsp->regs[offset / 2] | 1u; return true; /* ready */
    default: *value = dsp->regs[offset / 2]; return true;
    }
}

static bool dsp_write(void* user, CPUState* cpu, u32 ea, u8 size, u64 value)
{
    Machine* m = user;
    const u32 offset = ea - DSP_BASE;
    if (size == 4)
        return dsp_write(user, cpu, ea, 2, value >> 16 & 0xFFFF) &&
               dsp_write(user, cpu, ea + 2, 2, value & 0xFFFF);
    if (size != 2 || offset & 1) return false;
    if (offset >= AUDIO_DMA_START && offset < AUDIO_DMA_END) {
        dol_audio_dma_dsp_mmio_write(&m->audio, offset, size, value);
        return true;
    }
    if (offset == CONTROL) {
        write_control(m, (u16)value);
        return true;
    }
    m->dsp.regs[offset / 2] = (u16)value;
    if (offset == ARAM_COUNT_LO) aram_dma(m);
    return true;
}

bool dsp_init(Machine* m)
{
    aram_init();
    m->dsp.control = CSR_HALT;
    return dol_mmio_bus_register(&m->bus, DSP_BASE, DSP_REGISTER_BYTES, dsp_read, dsp_write, m);
}

bool dsp_interrupt_pending(const Machine* m)
{
    u16 control = m->dsp.control;
    if (dol_audio_dma_interrupt_pending(&m->audio)) control |= CSR_AID_INT;
    return (control & CSR_INTERRUPTS) & (control & (CSR_AID_MASK | CSR_ARAM_MASK | CSR_DSP_MASK)) >> 1;
}
