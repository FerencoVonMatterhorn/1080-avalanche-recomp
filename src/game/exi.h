/* What is plugged into the EXI bus: the clock with the console's settings
 * (SRAM), a memory card in slot A, and the broadband adapter for LAN play. */
#ifndef GAME_EXI_H
#define GAME_EXI_H

#include <stdio.h>

#include "gxruntime/exi.h"

struct Machine;
struct NetAdapter;

typedef struct ClockChip {
    u32 command, received; /* command bytes so far */
    u32 offset;
    u8 sram[64];
    const char* file;      /* keeps the SRAM between runs, or NULL */
    bool changed;
    u32 seconds;           /* since 2000 when the game started */
} ClockChip;

typedef struct MemoryCard {
    FILE* file;
    u8* data;              /* NULL when the slot is empty */
    u8 command, status;
    u32 received, address;
    u8 page[128];
    bool interrupts;
    bool unsaved;          /* an earlier write to the file failed */
    u64 done_at;           /* when a write or an erase finishes, or 0 */
} MemoryCard;

typedef struct AdapterSocket {
    struct NetAdapter* adapter; /* NULL when there is none */
    bool interrupt;
} AdapterSocket;

void exi_init(struct Machine* m);
void exi_free(struct Machine* m);

/* Sets the clock; it stays at the start of 2000 otherwise. */
void exi_set_clock(struct Machine* m, u32 seconds_since_2000);

/* Keeps the console's settings (sound mode, language) in a file. Call it before
 * inserting a card. The path is used until the end. */
void exi_keep_settings(struct Machine* m, const char* path);

/* Opens a raw memory card image, as Dolphin uses them, or creates one. */
bool exi_insert_card(struct Machine* m, const char* path);

/* Plugs in a broadband adapter. The game looks for it only when it starts. */
void exi_connect_adapter(struct Machine* m, struct NetAdapter* adapter);

/* A console reset, which also resets the adapter. */
void exi_reset(struct Machine* m);

/* Call after a write to a status register, with its earlier value. */
void exi_select(struct Machine* m, u32 channel, u32 old_status);

/* Finishes card operations and takes network packets. Call regularly. */
void exi_update(struct Machine* m);

#endif
