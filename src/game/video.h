/* The window: draws the game's graphics commands and shows its frames. */
#ifndef GAME_VIDEO_H
#define GAME_VIDEO_H

#include "game/machine.h"

/* Opens the window and connects it to the machine. */
bool video_start(Machine* m, int argc, char** argv);
/* Runs the game beside the drawing, which stays on this thread. */
void video_run(int (*game)(void*), void* user);
void video_stop(void);
/* Reports why the game cannot go on; also in a message box on Windows. */
void video_message(const char* text);

#endif
