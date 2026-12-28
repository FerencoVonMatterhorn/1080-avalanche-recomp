/* Sound output: what the CPU's audio DMA plays, mixed with the disc's streamed
 * music, as 48 kHz stereo. */
#ifndef GAME_AUDIO_H
#define GAME_AUDIO_H

#include <stdio.h>

#include "core/types.h"

struct Machine;

enum { AUDIO_HZ = 48000, AUDIO_BATCH = 240 };

typedef struct Audio {
    s16 last[2];                 /* the DMA's previous frame, for resampling */
    s16 batch[AUDIO_BATCH * 2];  /* left, right */
    u32 batch_frames;
    FILE* wav;
    u32 wav_frames;
} Audio;

/* Plays 32 bytes (8 frames) from RAM, or silence when `playing` is false. */
void audio_block(struct Machine* m, bool playing, u32 address);

/* Also writes everything that is played to a WAV file. */
bool audio_record(struct Machine* m, const char* path);
void audio_finish(struct Machine* m);

#endif
