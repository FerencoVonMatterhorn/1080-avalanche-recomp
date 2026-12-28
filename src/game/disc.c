#define _FILE_OFFSET_BITS 64
#include "game/disc.h"

#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

#include "game/machine.h"
#include "game/pauses.h"

enum { BI2_OFFSET = 0x440, BI2_SIZE = 0x2000, MEM1_END = 0x01800000 };

static bool read_disc(Machine* m, u64 disc_offset, u32 ram_offset, u32 size)
{
    if (ram_offset > m->cpu.ram_size || size > m->cpu.ram_size - ram_offset) return false;
    const u64 since = pause_clock();
    const bool done = fseeko(m->disc, (off_t)disc_offset, SEEK_SET) == 0 &&
                      fread(m->cpu.ram + ram_offset, 1, size, m->disc) == size;
    pause_add(PAUSE_DISC, since);
    pause_disc_read(size);
    return done;
}

/* Streamed tracks are ADPCM: 32 bytes hold 28 samples at 48 kHz. */
enum { STREAM_BLOCK = 32, STREAM_SAMPLES = 28, STREAM_HZ = 48000 };
#define STREAM_UNIT ((u64)STREAM_SAMPLES * CPU_HZ)

void disc_stream_update(Machine* m)
{
    DiscStream* s = &m->stream;
    const u64 cycles = m->cycles - s->updated;
    s->updated = m->cycles;
    if (!s->playing || !(m->audio.ai_regs[3] & 1)) return; /* AICR play bit */
    s->position += cycles * STREAM_BLOCK * STREAM_HZ;
    while (s->playing && s->position >= s->length * STREAM_UNIT) {
        s->position -= s->length * STREAM_UNIT;
        s->read_next -= s->length / STREAM_BLOCK * STREAM_SAMPLES;
        s->start = s->next_start;
        s->length = s->next_length;
        if (s->stop_at_end || !s->length) *s = (DiscStream){.updated = m->cycles};
    }
}

/* As in Dolphin's StreamADPCM. */
static s16 decode_sample(u32 nibble, u32 header, s32 history[2])
{
    static const s32 factors[4][2] = {{0, 0}, {0x3C, 0}, {0x73, -0x34}, {0x62, -0x37}};
    const u32 filter = header >> 4;
    s32 predicted = 0;
    if (filter < 4) predicted = history[0] * factors[filter][0] + history[1] * factors[filter][1];
    predicted = (predicted + 0x20) >> 6;
    if (predicted < -0x200000) predicted = -0x200000;
    if (predicted > 0x1FFFFF) predicted = 0x1FFFFF;
    const s32 sample = ((s16)(nibble << 12) >> (header & 15)) * 64 + predicted;
    history[1] = history[0];
    history[0] = sample;
    const s32 result = sample >> 6;
    return (s16)(result < -32768 ? -32768 : result > 32767 ? 32767 : result);
}

/* Read ahead, so that music needs the disc image twice a second, not for every 0.6 ms of sound. */
static const u8* stream_block(Machine* m, u64 offset)
{
    static u8 buffer[1024 * STREAM_BLOCK];
    static FILE* from;
    static u64 begin, end;
    if (from != m->disc || offset < begin || offset + STREAM_BLOCK > end) {
        const u64 since = pause_clock();
        from = m->disc;
        begin = end = offset;
        if (fseeko(m->disc, (off_t)offset, SEEK_SET) == 0) end += fread(buffer, 1, sizeof buffer, m->disc);
        pause_add(PAUSE_DISC, since);
        if (offset + STREAM_BLOCK > end) return NULL;
    }
    return buffer + (offset - begin);
}

static void decode_block(Machine* m, u32 start, u32 block)
{
    DiscStream* s = &m->stream;
    if (!s->decoded || s->decoded_start != start || block < s->decoded_block ||
        block - s->decoded_block > 64) { /* a new track, or the start of a repeat */
        memset(s->history, 0, sizeof s->history);
        s->decoded_start = start;
        s->decoded_block = block - 1;
        s->decoded = true;
    }
    while (s->decoded_block != block) {
        static const u8 silence[STREAM_BLOCK];
        s->decoded_block++;
        const u8* data = stream_block(m, start + (u64)s->decoded_block * STREAM_BLOCK);
        if (!data) data = silence;
        for (u32 i = 0; i < STREAM_SAMPLES; i++) {
            const u8 pair = data[STREAM_BLOCK - STREAM_SAMPLES + i];
            s->samples[i][0] = decode_sample(pair & 15, data[0], s->history[0]);
            s->samples[i][1] = decode_sample(pair >> 4, data[1], s->history[1]);
        }
    }
}

bool disc_stream_read(Machine* m, s16 (*out)[2], u32 frames)
{
    DiscStream* s = &m->stream;
    disc_stream_update(m);
    if (!s->playing || !(m->audio.ai_regs[3] & 1)) return false;
    if (!(m->audio.ai_regs[3] & 2)) machine_stub(m, "AI: a 32 kHz music track is played at 48 kHz");
    /* Go on where the last read ended: the time, rounded to a sample, can be one off. */
    u64 position = s->position / ((u64)STREAM_BLOCK * CPU_HZ);
    const s64 ahead = s->read_next - (s64)position;
    if (s->read_next >= 0 && ahead >= -2 && ahead <= 2) position = (u64)s->read_next;
    s->read_next = (s64)(position + frames);
    const u64 end = (u64)s->length / STREAM_BLOCK * STREAM_SAMPLES;
    for (u32 i = 0; i < frames; i++) {
        u64 sample = position + i;
        u32 start = s->start;
        if (sample >= end) { /* the track that follows */
            sample -= end;
            start = s->stop_at_end ? 0 : s->next_start;
        }
        memset(out[i], 0, sizeof out[i]);
        if (!start) continue;
        decode_block(m, start, (u32)(sample / STREAM_SAMPLES));
        memcpy(out[i], s->samples[sample % STREAM_SAMPLES], sizeof out[i]);
    }
    return true;
}

static void stream_start(Machine* m, u32 start, u32 length)
{
    DiscStream* s = &m->stream;
    if (!start && !length) {
        s->stop_at_end = true;
    } else if (!s->stop_at_end) {
        s->next_start = start;
        s->next_length = length;
        if (!s->playing) {
            s->start = start;
            s->length = length;
            s->position = 0;
            s->read_next = 0;
            s->playing = length != 0;
        }
    }
}

static DolDiCommandResult execute(void* user, DolDiCommand* command)
{
    Machine* m = user;
    const u32 opcode = command->command[0] >> 24;
    const char* log = getenv("GAME_LOG_DISC");
    if (log)
        fprintf(stderr, "[disc] %08" PRIX32 " %08" PRIX32 " %08" PRIX32 " dma %08" PRIX32 "+%" PRIX32 "\n",
                command->command[0], command->command[1], command->command[2],
                command->dma_address, command->dma_length);
    switch (opcode) {
    case 0x12: /* drive info; startup only reads the device code */
        if (!command->dma || command->dma_length != 0x20 ||
            command->dma_address > m->cpu.ram_size - 0x20)
            return DOL_DI_COMMAND_ERROR;
        machine_stub(m, "DVD: drive info is reported as all zero");
        memset(m->cpu.ram + command->dma_address, 0, 0x20);
        return DOL_DI_COMMAND_COMPLETE;
    case 0xA8: /* read sectors, or the disc ID when the low byte is 0x40 */
        if (!command->dma ||
            !read_disc(m, (u64)command->command[1] << 2, command->dma_address, command->dma_length)) {
            machine_stop(m, m->cpu.pc, "disc read failed at 0x%" PRIX64 "+0x%" PRIX32,
                         (u64)command->command[1] << 2, command->dma_length);
            return DOL_DI_COMMAND_ERROR;
        }
        return DOL_DI_COMMAND_COMPLETE;
    case 0xAB: /* seek */
        return DOL_DI_COMMAND_COMPLETE;
    case 0xE0: /* last error: none */
        *command->immediate_data = 0;
        return DOL_DI_COMMAND_COMPLETE;
    case 0xE1: /* streamed audio: 0 starts or queues a track, 1 cancels */
        disc_stream_update(m);
        switch (command->command[0] >> 16 & 0xFF) {
        case 0: stream_start(m, command->command[1] << 2, command->command[2]); break;
        case 1: m->stream = (DiscStream){.updated = m->cycles}; break;
        default:
            machine_stop(m, m->cpu.pc, "unsupported stream command 0x%08" PRIX32, command->command[0]);
            return DOL_DI_COMMAND_ERROR;
        }
        return DOL_DI_COMMAND_COMPLETE;
    case 0xE2: /* streamed audio status */
        disc_stream_update(m);
        switch (command->command[0] >> 16 & 0xFF) {
        case 0: *command->immediate_data = m->stream.playing; break;
        case 1: /* reported in 32 KiB steps */
            *command->immediate_data =
                (m->stream.start + (u32)(m->stream.position / STREAM_UNIT)) >> 2 & ~0x1FFFu;
            break;
        case 2: *command->immediate_data = m->stream.start >> 2; break;
        case 3: *command->immediate_data = m->stream.length; break;
        default:
            machine_stop(m, m->cpu.pc, "unsupported stream query 0x%08" PRIX32, command->command[0]);
            return DOL_DI_COMMAND_ERROR;
        }
        return DOL_DI_COMMAND_COMPLETE;
    case 0xE4: /* audio streaming buffer setup */
        machine_stub(m, "DVD: audio streaming setup is accepted and ignored");
        return DOL_DI_COMMAND_COMPLETE;
    default:
        machine_stop(m, m->cpu.pc, "unsupported disc command 0x%08" PRIX32, command->command[0]);
        return DOL_DI_COMMAND_ERROR;
    }
}

bool disc_insert(Machine* m, const char* iso_path)
{
    u8 header[0x440];
    m->disc = fopen(iso_path, "rb");
    if (!m->disc) return perror(iso_path), false;
    if (fread(header, 1, sizeof header, m->disc) != sizeof header ||
        memcmp(header, "GTEE01", 6) != 0 || header[7] != 0) {
        fprintf(stderr, "%s: not GTEE01 revision 0\n", iso_path);
        return false;
    }

    /* The apploader puts the file table at the top of memory and BI2 below it. */
    const u32 fst_offset = read_be32(header + 0x424);
    const u32 fst_size = read_be32(header + 0x428);
    const u32 fst_max = read_be32(header + 0x42C);
    if (fst_size > fst_max || fst_max > MEM1_END / 4) return false;
    const u32 fst = (MEM1_END - fst_max) & ~31u;
    const u32 bi2 = fst - BI2_SIZE;
    if (!read_disc(m, 0, 0, 0x20) || !read_disc(m, fst_offset, fst, fst_size) ||
        !read_disc(m, BI2_OFFSET, bi2, BI2_SIZE))
        return false;
    u8* ram = m->cpu.ram;
    write_be32(ram + 0x34, GC_RAM_BASE | bi2); /* arena end */
    write_be32(ram + 0x38, GC_RAM_BASE | fst);
    write_be32(ram + 0x3C, fst_max);
    write_be32(ram + 0xD0, 0x01000000u); /* ARAM size */
    write_be32(ram + 0xF4, GC_RAM_BASE | bi2);
    m->cpu.gpr[1] = GC_RAM_BASE | (bi2 - 0x100); /* used for a few instructions only */

    m->di.cover &= ~(u32)DOL_DI_COVER_OPEN;
    dol_di_set_command_callback(&m->di, execute, m);
    fprintf(stderr, "[disc] file table 0x%08" PRIX32 "+0x%" PRIX32 ", BI2 0x%08" PRIX32 "\n",
            GC_RAM_BASE | fst, fst_size, GC_RAM_BASE | bi2);
    return true;
}
