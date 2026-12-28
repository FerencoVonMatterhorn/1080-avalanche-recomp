#ifndef GAME_PAUSES_H
#define GAME_PAUSES_H

#include "core/types.h"

/* A short log of the moments when the game falls behind real time and what it
 * was waiting for. Only the game's thread may use these functions. */

typedef enum PauseCause {
    PAUSE_DISC,     /* reading the disc image */
    PAUSE_SOUND,    /* handing over sound */
    PAUSE_PADS,     /* reading controllers */
    /* The rest is what the drawing did while the game waited for it. */
    PAUSE_PIPELINE, /* compiling a shader for something new on screen */
    PAUSE_SCREEN,   /* the graphics card or the screen */
    PAUSE_EVENTS,   /* window and controller events */
    PAUSE_DRAWING,  /* anything else */
    PAUSE_GAME,     /* the game's own code */
    PAUSE_AWAY,     /* the thread was not running */
    PAUSE_CAUSES
} PauseCause;

/* Totals since the start, in nanoseconds where not stated otherwise. */
typedef struct DrawingTotals {
    u64 held; /* how long the game waited for the drawing */
    u64 pipeline, screen, events;
    u64 built, skipped, frames; /* counts: pipelines, draws left out, frames shown */
} DrawingTotals;

u64 pause_clock(void);
/* The game's thread spent the time since `since` on this. */
void pause_add(PauseCause cause, u64 since);
void pause_disc_read(u32 bytes);
/* Once per field: the work of a field ran from `began` to `ended`. `guest_seconds`
 * is the time in the game, `lost` what the game gave up on catching up with. */
void pause_field(u64 began, u64 ended, u64 lost, double guest_seconds, const DrawingTotals* drawing);
/* The last, incomplete minute. */
void pause_finish(void);

#endif
