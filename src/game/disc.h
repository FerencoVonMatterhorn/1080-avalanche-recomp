/* The disc: memory the apploader fills in, and the drive's read commands. */
#ifndef GAME_DISC_H
#define GAME_DISC_H

#include "core/types.h"

struct Machine;

/* Opens the image read-only. Call after boot_setup_os_globals. */
bool disc_insert(struct Machine* m, const char* iso_path);

#endif
