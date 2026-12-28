#include "game/machine.h"

#include <inttypes.h>
#include <stdarg.h>
#include <string.h>

#include "game/gtee01.h"
#include "game/trace.h"

#define MSR_EE 0x8000u
#define MSR_RI 0x0002u
#define MSR_TRANSLATE 0x0030u

enum { SPR_DEC = 22, SPR_SPRG0 = 272, SPR_PVR = 287, SPR_WPAR = 921, SPR_DMAU = 922, SPR_DMAL = 923,
       SPR_HID0 = 1008 };

static const char* stubs[32];

void machine_stub(Machine* m, const char* name)
{
    for (size_t i = 0; i < sizeof stubs / sizeof *stubs; ++i) {
        if (stubs[i] == name) return;
        if (!stubs[i]) {
            stubs[i] = name;
            fprintf(stderr, "[stub] %s (first at pc 0x%08" PRIX32 ")\n", name, m->cpu.pc);
            return;
        }
    }
}

void machine_print_stubs(FILE* out)
{
    fputs("Stubs used:\n", out);
    for (size_t i = 0; i < sizeof stubs / sizeof *stubs && stubs[i]; ++i)
        fprintf(out, "  %s\n", stubs[i]);
}

u64 machine_now(const Machine* m)
{
    return m->stopped ? m->cycles : m->cycles + (u64)(m->slice - m->cpu.downcount);
}

void machine_stop(Machine* m, u32 pc, const char* format, ...)
{
    if (m->stopped) return;
    va_list args;
    va_start(args, format);
    vsnprintf(m->stop_reason, sizeof m->stop_reason, format, args);
    va_end(args);
    m->cycles = machine_now(m);
    m->stopped = true;
    m->stop_pc = pc;
    m->cpu.downcount = INT64_MIN / 2; /* makes every loop and return leave the chunk */
}

/* --- Memory outside the RAM windows ------------------------------------ */

static u8* direct_memory(Machine* m, u32 ea, u8 size)
{
    /* With translation off, low addresses are physical RAM. */
    if (!(m->cpu.msr & 0x10u) && ea < m->cpu.ram_size && size <= m->cpu.ram_size - ea)
        return m->cpu.ram + ea;
    const u32 offset = ea - 0xE0000000u;
    if (offset < LOCKED_CACHE_SIZE && size <= LOCKED_CACHE_SIZE - offset)
        return m->locked_cache + offset;
    return NULL;
}

#define WRITE_GATHER_PIPE 0xCC008000u
static void write_fifo(Machine* m, u64 value, u8 size);

static u64 external_read(CPUState* cpu, u32 ea, u8 size)
{
    Machine* m = cpu->external_user_data;
    u64 value = 0;
    if (m->stopped) return 0;
    const u8* memory = direct_memory(m, ea, size);
    if (memory) {
        for (u8 i = 0; i < size; ++i) value = value << 8 | memory[i];
    } else {
        m->devices_used = true;
        if (!dol_mmio_bus_read(&m->bus, cpu, ea, size, &value))
            machine_stop(m, cpu->pc, "unhandled read%u at 0x%08" PRIX32, size * 8u, ea);
    }
    return value;
}

static void external_write(CPUState* cpu, u32 ea, u64 value, u8 size)
{
    Machine* m = cpu->external_user_data;
    if (m->stopped) return;
    if (ea - WRITE_GATHER_PIPE < 0x20u) { /* by far the most common */
        write_fifo(m, value, size);
        return;
    }
    u8* memory = direct_memory(m, ea, size);
    if (memory) {
        for (u8 i = 0; i < size; ++i) memory[i] = (u8)(value >> 8 * (size - 1 - i));
    } else {
        m->devices_used = true;
        if (!dol_mmio_bus_write(&m->bus, cpu, ea, size, value))
            machine_stop(m, cpu->pc, "unhandled write%u at 0x%08" PRIX32 " = 0x%" PRIX64,
                         size * 8u, ea, value);
    }
}

/* --- Supervisor instructions DolRecomp leaves to the host --------------- */

static void locked_cache_dma(Machine* m)
{
    const u32 upper = m->spr[SPR_DMAU], lower = m->spr[SPR_DMAL];
    if (!(lower & 2u)) return;
    u32 lines = (upper & 0x1Fu) << 2 | (lower >> 2 & 3u);
    const u32 size = (lines ? lines : 128u) * 32u;
    const u32 ram = upper & 0x01FFFFE0u, cache = lower & 0x3FE0u;
    m->spr[SPR_DMAL] &= ~2u;
    if (ram + size > m->cpu.ram_size || cache + size > LOCKED_CACHE_SIZE) {
        machine_stop(m, m->cpu.pc, "locked cache DMA out of range");
    } else if (lower & 0x10u) {
        memcpy(m->locked_cache + cache, m->cpu.ram + ram, size);
    } else {
        memcpy(m->cpu.ram + ram, m->locked_cache + cache, size);
    }
}

static u32 read_spr(CPUState* cpu, u16 spr, u32 cia)
{
    (void)cia;
    return ((Machine*)cpu->external_user_data)->spr[spr];
}

static void write_spr(CPUState* cpu, u16 spr, u32 value, u32 cia)
{
    Machine* m = cpu->external_user_data;
    (void)cia;
    if (spr == SPR_HID0) value &= ~0x0C00u; /* cache flash-invalidate bits self-clear */
    if (spr != SPR_PVR) m->spr[spr] = value;
    if (spr == SPR_WPAR) m->gather.used = 0; /* empties the pipe */
    if (spr == SPR_DMAL) locked_cache_dma(m);
}

static void instruction_fallback(CPUState* cpu, u32 raw, u32 cia)
{
    Machine* m = cpu->external_user_data;
    const u32 reg = raw >> 21 & 31u;
    const u16 spr = (u16)((raw >> 16 & 31u) | (raw >> 6 & 0x3E0u));
    if (m->stopped) return;
    if (raw >> 26 != 31u) {
        machine_stop(m, cia, "no fallback for instruction 0x%08" PRIX32, raw);
        return;
    }
    switch (raw >> 1 & 0x3FFu) {
    case 339: /* mfspr */
        if (spr == SPR_DEC) cpu->gpr[reg] = m->spr[SPR_DEC];
        else cpu->gpr[reg] = ppc_mfspr(cpu, spr, cia);
        break;
    case 467: /* mtspr */
        if ((spr >= 528 && spr <= 543) || spr == SPR_DEC) m->spr[spr] = cpu->gpr[reg];
        else ppc_mtspr(cpu, spr, cpu->gpr[reg], cia);
        break;
    case 54:  /* dcbst */
    case 86:  /* dcbf */
    case 470: /* dcbi */
    case 982: /* icbi */
        break; /* guest memory is coherent */
    default:
        machine_stop(m, cia, "no fallback for instruction 0x%08" PRIX32, raw);
        return;
    }
    if (!cpu->exception) cpu->pc = cia + 4;
}

/* --- Devices ------------------------------------------------------------ */

#define BUS_READ(name) \
    static bool name(void* user, CPUState* cpu, u32 ea, u8 size, u64* value)
#define BUS_WRITE(name) \
    static bool name(void* user, CPUState* cpu, u32 ea, u8 size, u64 value)

#define PI_RESET (DOL_PI_BASE + 0x24u)

BUS_READ(read_vi_pi)
{
    Machine* m = user;
    (void)cpu;
    *value = dol_interrupts_mmio_read(&m->interrupts, ea, size);
    return true;
}
BUS_WRITE(write_vi_pi)
{
    Machine* m = user;
    (void)cpu;
    if (ea == PI_RESET) { /* bit 0 clear resets; the SDK then waits in a loop */
        if (!(value & 1)) m->reset_requested = true;
        return true;
    }
    dol_interrupts_mmio_write(&m->interrupts, ea, size, value);
    /* The SDK writes the high half of the frame address last. */
    if (ea == DOL_VI_BASE + DOL_VI_TFBL_HI_OFF) m->frame_ready = true;
    return true;
}
BUS_READ(read_exi)
{
    (void)cpu;
    *value = dol_exi_mmio_read(&((Machine*)user)->exi, ea, size);
    return true;
}
BUS_WRITE(write_exi)
{
    Machine* m = user;
    const u32 channel = (ea - DOL_EXI_BASE) / DOL_EXI_CHANNEL_STRIDE;
    const u32 old_status = m->exi.channels[channel].status;
    dol_exi_mmio_write(&m->exi, cpu, ea, size, value);
    exi_select(m, channel, old_status);
    return true;
}
BUS_READ(read_si)
{
    (void)cpu;
    *value = dol_si_mmio_read(&((Machine*)user)->si, ea, size);
    return true;
}
BUS_WRITE(write_si)
{
    (void)cpu;
    Machine* m = user;
    dol_si_mmio_write(&m->si, ea, size, value);
    if (ea == DOL_SI_BASE + DOL_SI_COMCSR_OFF && value & DOL_SI_TSTART) pad_transfer(m);
    return true;
}
BUS_READ(read_di)
{
    (void)cpu;
    *value = dol_di_mmio_read(&((Machine*)user)->di, ea, size);
    return true;
}
BUS_WRITE(write_di)
{
    dol_di_mmio_write(&((Machine*)user)->di, cpu, ea, size, value);
    return true;
}
BUS_READ(read_mi)
{
    (void)cpu;
    return dol_mi_mmio_read(&((Machine*)user)->mi, ea, size, value);
}
BUS_WRITE(write_mi)
{
    (void)cpu;
    return dol_mi_mmio_write(&((Machine*)user)->mi, ea, size, value);
}
/* The GPU works beside the CPU. When the game asks how far it is, it is about
 * to reuse memory that the GPU reads, so let it finish first. This stops the
 * game until everything is drawn and the last frame is shown, so once a frame
 * has to be enough: at a token other than the one that starts a frame. */
static void finish_drawing(Machine* m)
{
    if (m->video) m->video->finish();
}
BUS_READ(read_pe)
{
    (void)cpu;
    return dol_pe_mmio_read(&((Machine*)user)->pe, ea, size, value);
}
BUS_WRITE(write_pe)
{
    (void)cpu;
    return dol_pe_mmio_write(&((Machine*)user)->pe, ea, size, value);
}
BUS_READ(read_cp)
{
    if (cpu->pc - GTEE01_GET_FIFO_PTRS >= GTEE01_GET_FIFO_PTRS_SIZE) finish_drawing(user);
    *value = dol_cp_mmio_read(&((Machine*)user)->cp, ea, size);
    return true;
}
BUS_WRITE(write_cp)
{
    (void)cpu;
    dol_cp_mmio_write(&((Machine*)user)->cp, ea, size, value);
    return true;
}
BUS_READ(read_ai)
{
    (void)cpu;
    audio_register_read(user, ea - 0xCC006C00u, size, value);
    return true;
}
BUS_WRITE(write_ai)
{
    (void)cpu;
    disc_stream_update(user);
    audio_register_write(user, ea - 0xCC006C00u, size, value);
    return true;
}

/* The FIFO the write-gather pipe fills. When it is not the one the GPU reads,
 * the game is recording a display list into RAM. */
enum { PI_FIFO_BASE = 0xCC00300C, PI_FIFO_END = 0xCC003010, PI_FIFO_POINTER = 0xCC003014 };
#define PI_FIFO_ADDRESS 0x03FFFFE0u
#define PI_FIFO_WRAPPED 0x04000000u

BUS_READ(read_pi_fifo)
{
    const WriteGather* gather = &((Machine*)user)->gather;
    (void)cpu;
    if (size != 4) return false;
    *value = ea == PI_FIFO_BASE  ? gather->base
             : ea == PI_FIFO_END ? gather->end
                                 : gather->pointer | (gather->wrapped ? PI_FIFO_WRAPPED : 0);
    return true;
}
BUS_WRITE(write_pi_fifo)
{
    WriteGather* gather = &((Machine*)user)->gather;
    (void)cpu;
    if (size != 4) return false;
    const u32 address = (u32)value & PI_FIFO_ADDRESS;
    if (ea == PI_FIFO_BASE) {
        gather->base = address;
    } else if (ea == PI_FIFO_END) {
        gather->end = address;
    } else {
        gather->pointer = address;
        gather->wrapped = value & PI_FIFO_WRAPPED;
    }
    return true;
}

static void gather_to_ram(Machine* m, u64 value, u8 size)
{
    WriteGather* gather = &m->gather;
    if (gather->used < sizeof gather->line - sizeof value) { /* the line stays unfinished */
        value = __builtin_bswap64(value << (64 - 8 * size));
        memcpy(gather->line + gather->used, &value, sizeof value);
        gather->used += size;
        return;
    }
    while (size--) {
        gather->line[gather->used++] = (u8)(value >> 8 * size);
        if (gather->used < sizeof gather->line) continue;
        gather->used = 0;
        if (gather->pointer > m->cpu.ram_size - sizeof gather->line) {
            machine_stop(m, m->cpu.pc, "display list outside RAM at 0x%08" PRIX32, gather->pointer);
            return;
        }
        memcpy(m->cpu.ram + gather->pointer, gather->line, sizeof gather->line);
        gather->pointer += sizeof gather->line;
        if (gather->pointer == gather->end) {
            gather->pointer = gather->base;
            gather->wrapped = true;
        }
    }
}

/* The GPU runs ahead of the CPU here: each command is drawn, or dropped when
 * there is no video, before the CPU continues. So the pixel engine commands that
 * the CPU waits for are answered at once. The SDK writes them as the byte 0x61
 * followed by one word, which is what this looks for. Vertex data can have the
 * same bytes, so only the SDK's functions for it count. */
static void write_fifo(Machine* m, u64 value, u8 size)
{
    if (m->gather.base != (m->cp.fifo_base & PI_FIFO_ADDRESS)) {
        gather_to_ram(m, value, size);
        return;
    }
    if (m->video) {
        /* A line left unfinished when the FIFO changed ends up here. */
        for (u32 i = 0; i < m->gather.used; ++i) m->video->fifo_write(m->gather.line[i], 1);
        m->video->fifo_write(value, size);
    } else if (!m->fifo_dropped) {
        m->fifo_dropped = true;
        machine_stub(m, "GX: nothing is drawn; only draw-done and draw-sync are answered");
    }
    m->gather.used = 0;
    if (m->fifo_bp_command && size == 4 && m->cpu.pc - GTEE01_DRAW_SYNC < GTEE01_DRAW_SYNC_SIZE) {
        const u16 token = (u16)value;
        switch (value >> 24) {
        case 0x45: /* draw done */
            if (value & 2) {
                finish_drawing(m);
                dol_interrupts_commit_pe_finish(&m->interrupts);
            }
            break;
        case 0x48: /* draw sync token with an interrupt */
            if (token != GTEE01_FRAME_BEGIN_TOKEN) finish_drawing(m);
            dol_interrupts_set_source(&m->interrupts, DOL_PI_CAUSE_PE_TOKEN, true);
            /* fall through */
        case 0x47: /* draw sync token */
            m->pe.words[DOL_PE_TOKEN_OFF / 2] = token;
            break;
        }
    }
    m->fifo_bp_command = size == 1 && value == 0x61;
}

/* GXRuntime models only the finish half of the PE interrupt register. */
enum { PE_ENABLES = 0x3, PE_TOKEN_STATUS = 0x4 };
BUS_READ(read_pe_interrupt)
{
    Machine* m = user;
    (void)cpu;
    if (size != 2) return false;
    *value = dol_interrupts_mmio_read(&m->interrupts, ea, size) | m->pe_enables;
    if (dol_interrupts_pi_cause(&m->interrupts) & DOL_PI_CAUSE_PE_TOKEN) *value |= PE_TOKEN_STATUS;
    return true;
}
BUS_WRITE(write_pe_interrupt)
{
    Machine* m = user;
    (void)cpu;
    if (size != 2) return false;
    m->pe_enables = value & PE_ENABLES;
    if (value & PE_TOKEN_STATUS)
        dol_interrupts_set_source(&m->interrupts, DOL_PI_CAUSE_PE_TOKEN, false);
    dol_interrupts_mmio_write(&m->interrupts, ea, size, value);
    return true;
}

bool machine_init(Machine* m)
{
    if (!cpu_init(&m->cpu)) return false;
    m->cpu.external_user_data = m;
    m->cpu.external_read = external_read;
    m->cpu.external_write = external_write;
    m->cpu.spr_read = read_spr;
    m->cpu.spr_write = write_spr;
    m->cpu.instruction_fallback = instruction_fallback;
    m->spr[SPR_PVR] = PPC_GEKKO_PVR;
    m->spr[SPR_DEC] = 0x7FFFFFFFu;
    m->next_retrace = CYCLES_PER_FIELD;

    dol_mmio_bus_init(&m->bus);
    dol_interrupts_init(&m->interrupts);
    exi_init(m);
    dol_si_init(&m->si);
    dol_di_init(&m->di);
    dol_mi_init(&m->mi);
    dol_pe_init(&m->pe);
    dol_cp_init(&m->cp);
    dol_audio_dma_init(&m->audio);
    /* The bus uses the first match, so this goes ahead of the rest of the PE. */
    return dol_mmio_bus_register(&m->bus, DOL_PE_INTERRUPT_STATUS, 2, read_pe_interrupt,
                                 write_pe_interrupt, m) &&
           dol_mmio_bus_register(&m->bus, DOL_CP_BASE, DOL_CP_REGISTER_BYTES, read_cp, write_cp, m) &&
           dol_mmio_bus_register(&m->bus, DOL_PE_BASE, DOL_PE_REGISTER_BYTES, read_pe, write_pe, m) &&
           dol_mmio_bus_register(&m->bus, DOL_VI_BASE, DOL_VI_REGISTER_BYTES, read_vi_pi, write_vi_pi, m) &&
           dol_mmio_bus_register(&m->bus, PI_FIFO_BASE, 0xC, read_pi_fifo, write_pi_fifo, m) &&
           dol_mmio_bus_register(&m->bus, DOL_PI_BASE, 0x40, read_vi_pi, write_vi_pi, m) &&
           dol_mmio_bus_register(&m->bus, DOL_MI_BASE, DOL_MI_REGISTER_BYTES, read_mi, write_mi, m) &&
           dol_mmio_bus_register(&m->bus, DOL_DI_BASE, DOL_DI_REGISTER_BYTES, read_di, write_di, m) &&
           dol_mmio_bus_register(&m->bus, DOL_SI_BASE, DOL_SI_REGISTER_BYTES, read_si, write_si, m) &&
           dol_mmio_bus_register(&m->bus, DOL_EXI_BASE, DOL_EXI_REGISTER_BYTES, read_exi, write_exi, m) &&
           dol_mmio_bus_register(&m->bus, 0xCC006C00u, DOL_AUDIO_DMA_AI_REG_BYTES, read_ai, write_ai, m) &&
           dsp_init(m);
}

void machine_reset(Machine* m)
{
    const u64 timebase = m->cpu.timebase; /* keeps running on a console */
    if (m->video) m->video->finish();
    cpu_reset(&m->cpu);
    m->cpu.timebase = timebase;
    memset(m->spr, 0, sizeof m->spr);
    m->spr[SPR_PVR] = PPC_GEKKO_PVR;
    m->spr[SPR_DEC] = 0x7FFFFFFFu;
    dol_interrupts_init(&m->interrupts);
    exi_reset(m);
    dol_si_init(&m->si);
    dol_di_init(&m->di); /* disc_insert connects the drive again */
    dol_pe_init(&m->pe);
    dol_cp_init(&m->cp);
    dol_audio_dma_init(&m->audio);
    dsp_reset(m);
    m->stream = (DiscStream){.updated = m->cycles};
    m->gather = (WriteGather){0};
    m->pe_enables = 0;
    m->slice = 0;
    m->fifo_bp_command = m->frame_ready = m->decrementer_pending = m->reset_requested = false;
    m->devices_used = true;
}

void machine_free(Machine* m)
{
    if (m->disc) fclose(m->disc);
    exi_free(m);
    cpu_free(&m->cpu);
}

/* --- Time, interrupts and exceptions ------------------------------------ */

void machine_advance(Machine* m)
{
    if (m->stopped) return;
    const u64 now = machine_now(m);
    const u64 ticks = now / CYCLES_PER_TICK - m->cycles / CYCLES_PER_TICK;
    m->cycles = now;
    m->slice = m->cpu.downcount = 0;
    m->cpu.timebase += ticks;
    const u32 old = m->spr[SPR_DEC];
    m->spr[SPR_DEC] = old - (u32)ticks;
    if (!(old >> 31) && m->spr[SPR_DEC] >> 31) m->decrementer_pending = true;

    while (m->cycles >= m->next_retrace) {
        m->next_retrace += CYCLES_PER_FIELD;
        dol_interrupts_assert_vi_retrace(&m->interrupts);
        if (m->video) m->video->retrace(m);
        pad_poll(m);
        m->devices_used = true;
    }
    if (m->frame_ready) {
        m->frame_ready = false;
        if (m->video) m->video->show_frame(m);
    }
    /* The AI consumes one 32-byte block per 8 stereo samples. */
    while (m->cycles >= m->next_audio_block) {
        m->next_audio_block += CPU_HZ / m->audio.chunks_per_second;
        u32 block = 0;
        const bool playing = dol_audio_dma_poll(&m->audio, &block);
        audio_block(m, playing, block);
        exi_update(m);
        m->devices_used = true;
    }
    if (!m->devices_used) return;
    m->devices_used = false;
    dol_interrupts_set_source(&m->interrupts, DOL_PI_CAUSE_EXI, dol_exi_interrupt_pending(&m->exi));
    dol_interrupts_set_source(&m->interrupts, DOL_PI_CAUSE_SI, dol_si_interrupt_pending(&m->si));
    dol_interrupts_set_source(&m->interrupts, DOL_PI_CAUSE_DI, dol_di_interrupt_pending(&m->di));
    dol_interrupts_set_source(&m->interrupts, DOL_PI_CAUSE_AI, audio_interrupt_pending(m));
    dol_interrupts_set_source(&m->interrupts, DOL_PI_CAUSE_DSP, dsp_interrupt_pending(m));
}

/* The vectors hold code that OSInit copied from the DOL at run time, so there is
 * no recompiled version of it. Make sure a vector holds the stub we stand in
 * for; `patched` is the one word OSInit changes, or 0. */
static bool vector_matches(const Machine* m, u32 vector, u32 start, u32 end, u32 patched)
{
    const u8* ram = m->cpu.ram;
    for (u32 address = start; address < end; address += 4) {
        if (address != patched &&
            memcmp(ram + vector + (address - start), ram + (address - GC_RAM_BASE), 4) != 0)
            return false;
    }
    return true;
}

/* What the SDK's OSExceptionVector does: save the volatile registers in the
 * current OSContext, then enter the handler installed for this exception. */
static void enter_vector(Machine* m, u32 vector)
{
    CPUState* cpu = &m->cpu;
    const u32 patched = GTEE01_VECTOR_STUB_NUMBER;
    if (!vector_matches(m, vector, GTEE01_VECTOR_STUB, GTEE01_VECTOR_STUB_END, patched)) {
        machine_stop(m, cpu->srr0, "exception vector 0x%" PRIX32 " does not hold the SDK stub", vector);
        return;
    }
    machine_stub(m, "OS: exception vector entry runs as host code");
    const u32 number =
        read_be32(cpu->ram + vector + (patched - GTEE01_VECTOR_STUB)) & 0xFFFFu;
    const u32 context = GC_RAM_BASE | read_be32(cpu->ram + 0xC0);
    m->spr[SPR_SPRG0] = cpu->gpr[4];
    mem_write32(cpu, context + 0x0C, cpu->gpr[3]);
    mem_write32(cpu, context + 0x10, cpu->gpr[4]);
    mem_write32(cpu, context + 0x14, cpu->gpr[5]);
    mem_write16(cpu, context + 0x1A2, mem_read16(cpu, context + 0x1A2) | 2u);
    mem_write32(cpu, context + 0x80, cpu->cr);
    mem_write32(cpu, context + 0x84, cpu->lr);
    mem_write32(cpu, context + 0x88, cpu->ctr);
    mem_write32(cpu, context + 0x8C, cpu->xer);
    mem_write32(cpu, context + 0x198, cpu->srr0);
    mem_write32(cpu, context + 0x19C, cpu->srr1);
    const bool recoverable = cpu->srr1 & MSR_RI;
    cpu->gpr[3] = number;
    cpu->gpr[4] = read_be32(cpu->ram + 0xD4);
    cpu->gpr[5] = recoverable ? read_be32(cpu->ram + 0x3000 + number * 4)
                              : GTEE01_DEFAULT_EXCEPTION_HANDLER;
    cpu->msr |= MSR_TRANSLATE;
    cpu->pc = cpu->gpr[5];
}

static void system_call(Machine* m)
{
    CPUState* cpu = &m->cpu;
    if (!vector_matches(m, PPC_VECTOR_SYSTEM_CALL, GTEE01_SYSTEM_CALL_STUB,
                        GTEE01_SYSTEM_CALL_STUB_END, 0)) {
        machine_stop(m, cpu->srr0, "system call vector does not hold the SDK stub");
        return;
    }
    machine_stub(m, "OS: system call vector (cache flush) runs as host code");
    cpu->gpr[9] = m->spr[SPR_HID0];
    cpu->gpr[10] = cpu->gpr[9] | 8u;
    ppc_rfi(cpu, PPC_VECTOR_SYSTEM_CALL);
}

static void take_interrupt(Machine* m, u32 vector)
{
    CPUState* cpu = &m->cpu;
    ppc_take_exception(cpu, 0, vector, cpu->pc, 0);
    enter_vector(m, vector);
}

/* Only an interrupt ends the idle loop, so go straight to the next one. */
void machine_skip_idle(Machine* m)
{
    CPUState* cpu = &m->cpu;
    if (m->stopped || cpu->pc != GTEE01_IDLE_LOOP || !(cpu->msr & MSR_EE)) return;
    if (mem_read32(cpu, cpu->gpr[13] + (u32)GTEE01_RUN_QUEUE_BITS)) return;
    u64 next = m->next_retrace < m->next_audio_block ? m->next_retrace : m->next_audio_block;
    if (!(m->spr[SPR_DEC] >> 31)) { /* the decrementer fires when it passes zero */
        const u64 decrementer = (m->cycles / CYCLES_PER_TICK + m->spr[SPR_DEC] + 1) * CYCLES_PER_TICK;
        if (decrementer < next) next = decrementer;
    }
    if (next <= m->cycles) return;
    m->slice = (s64)(next - m->cycles);
    machine_advance(m);
}

void machine_exceptions(Machine* m)
{
    CPUState* cpu = &m->cpu;
    if (m->stopped) return;
    if (cpu->exception == PPC_EXC_SYSTEM_CALL) {
        cpu->exception = 0;
        system_call(m);
    } else if (cpu->exception == PPC_EXC_FP_UNAVAILABLE) {
        cpu->exception = 0; /* the OS restores FP registers lazily */
        enter_vector(m, PPC_VECTOR_FP_UNAVAILABLE);
    } else if (cpu->exception) {
        machine_stop(m, cpu->srr0, "CPU exception 0x%" PRIX32 " (vector 0x%" PRIX32 ", DAR 0x%" PRIX32 ")",
                     cpu->exception, cpu->pc, cpu->dar);
    } else if (cpu->msr & MSR_EE) {
        if (dol_interrupts_external_pending(&m->interrupts)) {
            take_interrupt(m, 0x500);
        } else if (m->decrementer_pending) {
            m->decrementer_pending = false;
            take_interrupt(m, 0x900);
        }
    }
}
