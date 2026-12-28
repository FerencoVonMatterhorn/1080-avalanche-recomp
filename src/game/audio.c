#include "game/audio.h"

#include <string.h>

#include "game/machine.h"

enum { DMA_FRAMES = 8 };

enum { AI_CONTROL = 0x00, AI_COUNTER = 0x08, AI_TRIGGER = 0x0C };
enum {
    AI_PLAY = 0x01, AI_48KHZ = 0x02, AI_INT_MASK = 0x04, AI_INT = 0x08,
    AI_INT_HOLD = 0x10, AI_COUNTER_RESET = 0x20,
};

/* The counter runs while the stream input plays, even without a track. */
static void update_counter(Machine* m)
{
    Audio* a = &m->sound;
    u8* control = m->audio.ai_regs + AI_CONTROL + 3;
    const u64 now = machine_now(m);
    const u64 cycles = now - a->counted;
    a->counted = now;
    if (!(*control & AI_PLAY)) return;
    const u32 before = (u32)(a->counter / CPU_HZ);
    a->counter += cycles * (*control & AI_48KHZ ? 48000 : 32000);
    const u32 passed = (u32)(a->counter / CPU_HZ) - before;
    const u32 distance = read_be32(m->audio.ai_regs + AI_TRIGGER) - before;
    if (distance && distance <= passed && !(*control & AI_INT_HOLD)) *control |= AI_INT;
}

void audio_register_read(Machine* m, u32 offset, u8 size, u64* value)
{
    update_counter(m);
    if (offset == AI_COUNTER && size == 4) *value = (u32)(m->sound.counter / CPU_HZ);
    else dol_audio_dma_ai_mmio_read(&m->audio, offset, size, value);
}

void audio_register_write(Machine* m, u32 offset, u8 size, u64 value)
{
    update_counter(m);
    if (offset == AI_CONTROL && size == 4) {
        if (value & AI_COUNTER_RESET) m->sound.counter = 0;
        const u32 interrupt = m->audio.ai_regs[AI_CONTROL + 3] & AI_INT & ~(u32)value; /* cleared by writing 1 */
        value = (value & ~(u64)(AI_COUNTER_RESET | AI_INT)) | interrupt;
    } else if (offset == AI_COUNTER) {
        return;
    }
    dol_audio_dma_ai_mmio_write(&m->audio, offset, size, value);
}

bool audio_interrupt_pending(const Machine* m)
{
    const u8 control = m->audio.ai_regs[AI_CONTROL + 3];
    return (control & AI_INT) && (control & AI_INT_MASK);
}

static s16 clamp(s32 value)
{
    return (s16)(value < -32768 ? -32768 : value > 32767 ? 32767 : value);
}

static void flush(Machine* m)
{
    Audio* a = &m->sound;
    if (!a->batch_frames) return;
    if (m->video && m->video->play) m->video->play(a->batch, a->batch_frames);
    if (a->wav) {
        for (u32 i = 0; i < a->batch_frames * 2; i++) {
            const u16 sample = (u16)a->batch[i];
            fputc(sample & 0xFF, a->wav);
            fputc(sample >> 8, a->wav);
        }
        a->wav_frames += a->batch_frames;
    }
    a->batch_frames = 0;
}

void audio_block(Machine* m, bool playing, u32 address)
{
    Audio* a = &m->sound;
    update_counter(m);
    s16 in[DMA_FRAMES + 1][2] = {{a->last[0], a->last[1]}};
    address &= 0x03FFFFE0u;
    if (playing && address <= m->cpu.ram_size - 32) {
        for (u32 i = 0; i < DMA_FRAMES; i++) { /* right comes first in RAM */
            in[i + 1][0] = (s16)read_be16(m->cpu.ram + address + i * 4 + 2);
            in[i + 1][1] = (s16)read_be16(m->cpu.ram + address + i * 4);
        }
    }
    memcpy(a->last, in[DMA_FRAMES], sizeof a->last);

    s16 out[DMA_FRAMES * AUDIO_HZ / 32000][2];
    const u32 rate = dol_audio_dma_sample_rate(&m->audio);
    const u32 frames = (u32)DMA_FRAMES * AUDIO_HZ / rate;
    for (u32 i = 0; i < frames; i++) {
        const u32 position = (i + 1) * rate; /* in 1/48000 of an input frame, after `last` */
        const u32 index = position / AUDIO_HZ, fraction = position % AUDIO_HZ;
        for (u32 c = 0; c < 2; c++)
            out[i][c] = (s16)(fraction ? in[index][c] + (s32)((s64)(in[index + 1][c] - in[index][c]) *
                                                              fraction / AUDIO_HZ)
                                       : in[index][c]);
    }

    s16 stream[DMA_FRAMES * AUDIO_HZ / 32000][2];
    if (disc_stream_read(m, stream, frames)) {
        const s32 volume[2] = {m->audio.ai_regs[7], m->audio.ai_regs[6]};
        for (u32 i = 0; i < frames; i++)
            for (u32 c = 0; c < 2; c++)
                out[i][c] = clamp(out[i][c] + stream[i][c] * volume[c] / 255);
    }
    if (a->batch_frames + frames > AUDIO_BATCH) flush(m);
    memcpy(a->batch + a->batch_frames * 2, out, frames * sizeof *out);
    a->batch_frames += frames;
}

static void write_wav_header(FILE* f, u32 frames)
{
    const u32 bytes = frames * 4;
    const u32 words[11] = {0x46464952, 36 + bytes, 0x45564157, 0x20746D66, 16, 0x00020001,
                           AUDIO_HZ, AUDIO_HZ * 4, 0x00100004, 0x61746164, bytes};
    for (u32 i = 0; i < 44; i++) fputc(words[i / 4] >> i % 4 * 8 & 0xFF, f);
}

bool audio_record(Machine* m, const char* path)
{
    m->sound.wav = fopen(path, "wb");
    if (m->sound.wav) write_wav_header(m->sound.wav, 0);
    return m->sound.wav != NULL;
}

void audio_finish(Machine* m)
{
    flush(m);
    if (!m->sound.wav) return;
    if (fseek(m->sound.wav, 0, SEEK_SET) == 0) write_wav_header(m->sound.wav, m->sound.wav_frames);
    fclose(m->sound.wav);
    m->sound.wav = NULL;
}
