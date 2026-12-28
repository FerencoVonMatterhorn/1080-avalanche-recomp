/* The disc: memory the apploader fills in, and the drive's read commands. */
#ifndef GAME_DISC_H
#define GAME_DISC_H

#include "core/types.h"

struct Machine;

/* The drive's streamed audio track. The position moves with guest time while
 * the audio interface plays. */
typedef struct DiscStream {
    bool playing, stop_at_end;
    u32 start, length;           /* bytes on the disc */
    u32 next_start, next_length; /* what follows at the end of the track */
    u64 position;                /* bytes past start, times SAMPLES * CPU_HZ */
    u64 updated;                 /* cycle count of the last update */
    s64 read_next;               /* the sample after the last one read */

    /* The block decoded last. */
    u32 decoded_start, decoded_block;
    bool decoded;
    s32 history[2][2];
    s16 samples[28][2];
} DiscStream;

/* Opens the image read-only. Call after boot_setup_os_globals. */
bool disc_insert(struct Machine* m, const char* iso_path);

/* Moves the stream up to the current cycle. Call before the audio interface's
 * play bit changes. */
void disc_stream_update(struct Machine* m);

/* Decodes the track's next samples (48 kHz, left and right). Returns false when
 * nothing plays. */
bool disc_stream_read(struct Machine* m, s16 (*out)[2], u32 frames);

#endif
