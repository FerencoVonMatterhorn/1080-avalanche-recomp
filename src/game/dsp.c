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

/* Mails of the SDK's DSP task protocol, as used by the game's DSP library. */
enum {
    MAIL_ROM_READY = 0x8071FEED,
    MAIL_BOOT = 0x80F30000,         /* followed by one argument mail */
    MAIL_BOOT_START = 0x80F3D001,   /* argument: entry point; starts the task */
    MAIL_TASK_STARTED = 0xDCD10000,
    MAIL_TASK_REQUEST = 0xDCD10002,
    MAIL_CONTINUE = 0xCDD10003,
    MAIL_COMMAND_LIST = 0xBABE0000, /* followed by the list's address */
};

static void send_mail(Machine* m, u32 mail, bool interrupt)
{
    Dsp* dsp = &m->dsp;
    if (dsp->mail_count == sizeof dsp->mails / sizeof *dsp->mails) {
        machine_stop(m, m->cpu.pc, "DSP mail queue is full");
        return;
    }
    dsp->mails[dsp->mail_count++] = mail;
    if (interrupt) dsp->control |= CSR_DSP_INT;
}

static void start_rom(Machine* m)
{
    Dsp* dsp = &m->dsp;
    dsp->mail_count = 0;
    dsp->boot_command = 0;
    dsp->command_list = dsp->task_running = false;
    /* OSInit runs its own tiny program instead of the ROM, but it only waits
     * for any mail, so the ROM's greeting serves both cases. */
    send_mail(m, MAIL_ROM_READY, false);
}

static void run_mixer(Machine* m, u32 command_list)
{
    DolAxHost* mixer = &m->dsp.mixer;
    const u32 unknown = mixer->stats.unknown_cmd_count;
    dol_ax_host_process_command_list(mixer, &m->cpu, command_list);
    if (mixer->stats.unknown_cmd_count != unknown)
        machine_stub(m, "DSP: a sound command is unknown and the rest of its list is skipped");
}

static void receive_mail(Machine* m, u32 mail)
{
    Dsp* dsp = &m->dsp;
    if (dsp->boot_command) {
        if (dsp->boot_command == MAIL_BOOT_START) {
            dsp->task_running = true;
            send_mail(m, MAIL_TASK_STARTED, true);
        }
        dsp->boot_command = 0;
    } else if (!dsp->task_running && (mail & 0xFFFF0000u) == MAIL_BOOT) {
        dsp->boot_command = mail;
    } else if (dsp->command_list) {
        dsp->command_list = false;
        run_mixer(m, mail);
        send_mail(m, MAIL_TASK_REQUEST, true);
    } else if (dsp->task_running && (mail & 0xFFFF0000u) == MAIL_COMMAND_LIST) {
        dsp->command_list = true;
    } else if (!(dsp->task_running && mail == MAIL_CONTINUE)) {
        machine_stop(m, m->cpu.pc, "unexpected mail to the DSP: 0x%08" PRIX32, mail);
    }
}

static void write_control(Machine* m, u16 value)
{
    Dsp* dsp = &m->dsp;
    const bool was_halted = dsp->control & CSR_HALT;
    const u16 pending = dsp->control & CSR_INTERRUPTS & ~value;
    dsp->control = (value & CSR_STORED) | pending; /* reset completes at once */
    if (value & CSR_AID_INT) dol_audio_dma_ack_interrupt(&m->audio);
    if (value & CSR_RESET) dsp->mail_count = 0;
    if (!(value & CSR_HALT) && (was_halted || (value & CSR_RESET))) start_rom(m);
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
    case DSP_MAIL_HI:
        *value = dsp->mail_count ? dsp->mails[0] >> 16 : 0; /* bit 15 means unread */
        return true;
    case DSP_MAIL_LO:
        *value = dsp->mail_count ? dsp->mails[0] & 0xFFFFu : 0;
        if (dsp->mail_count)
            memmove(dsp->mails, dsp->mails + 1, --dsp->mail_count * sizeof *dsp->mails);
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
    if (offset == CPU_MAIL_LO) receive_mail(m, (u32)m->dsp.regs[0] << 16 | (u16)value);
    return true;
}

void dsp_reset(Machine* m)
{
    m->dsp = (Dsp){.control = CSR_HALT};
}

bool dsp_init(Machine* m)
{
    aram_init();
    dsp_reset(m);
    return dol_mmio_bus_register(&m->bus, DSP_BASE, DSP_REGISTER_BYTES, dsp_read, dsp_write, m);
}

bool dsp_interrupt_pending(const Machine* m)
{
    u16 control = m->dsp.control;
    if (dol_audio_dma_interrupt_pending(&m->audio)) control |= CSR_AID_INT;
    return (control & CSR_INTERRUPTS) & (control & (CSR_AID_MASK | CSR_ARAM_MASK | CSR_DSP_MASK)) >> 1;
}
