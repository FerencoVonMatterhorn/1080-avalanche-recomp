#ifndef GAME_WIDE_H
#define GAME_WIDE_H

#include "game/machine.h"

/* Keeps the 2D race display in proportion while races are shown in 16:9 (--wide). */

/* Called at every guest function entry, before the function runs. */
void wide_entry(Machine* m, u32 address);

/* How screen x, 0 to 640, becomes the picture's x, -1 to 1. */
typedef struct WideMap {
    f32 scale, offset;
} WideMap;

/* Three quarters as wide as the game means it. `anchor` keeps its place. */
WideMap wide_anchored(f32 anchor);
/* For an object from `left` to `right`: like `anchor`, but what covers the
 * screen, or a half of it, still does, and what touches a side still reaches it. */
WideMap wide_object(f32 anchor, f32 left, f32 right);
/* The anchor of a part of the race display, by its name in the game's files.
 * Returns false for names that say nothing about the place. `quarters` is for
 * the display of three or four players. */
bool wide_part(const char* name, bool quarters, f32* anchor);
#define WIDE_OWN_PLACE (-1.0f) /* the object's own x: it points at something in the scene */

#endif
