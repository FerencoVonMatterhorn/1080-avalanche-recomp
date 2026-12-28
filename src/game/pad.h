/* Standard controllers on the serial interface. */
#ifndef GAME_PAD_H
#define GAME_PAD_H

#include "gxruntime/platform.h"
#include "gxruntime/si.h"

struct Machine;

enum {
    PAD_LEFT = 0x0001, PAD_RIGHT = 0x0002, PAD_DOWN = 0x0004, PAD_UP = 0x0008,
    PAD_Z = 0x0010, PAD_R = 0x0020, PAD_L = 0x0040,
    PAD_A = 0x0100, PAD_B = 0x0200, PAD_X = 0x0400, PAD_Y = 0x0800, PAD_START = 0x1000,
};

/* Presses buttons at set times: "5:START 7.5:A+RIGHT/0.5 P2:9:A" means Start at
 * 5 guest seconds and A with right at 7.5 seconds, held for half a second, on
 * controller 1, and A on controller 2 at 9 seconds. Controllers 2 to 4 are plugged
 * in from the start if they press anything. */
bool pad_script(const char* text);

/* Run the serial command that the game just started. */
void pad_transfer(struct Machine* m);
/* The serial interface polls the controllers by itself once per field. */
void pad_poll(struct Machine* m);

#endif
