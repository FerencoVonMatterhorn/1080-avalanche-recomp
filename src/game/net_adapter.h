/* The GameCube's broadband adapter, as the game's own driver uses it: a small
 * EXI bridge and an Ethernet chip with 4 KB of memory. It takes and returns
 * whole Ethernet frames and knows nothing about the host's network. */
#ifndef GAME_NET_ADAPTER_H
#define GAME_NET_ADAPTER_H

#include <stdbool.h>

#include "common/types.h"

enum { NET_FRAME_MIN = 14, NET_FRAME_MAX = 1514, NET_MAC_SIZE = 6 }; /* without checksum */

/* The other end of the cable. */
typedef struct NetCable {
    void* user;
    void (*send)(void* user, const u8* frame, u32 size);
    /* Returns the size of the next waiting frame, or 0. */
    u32 (*receive)(void* user, u8 frame[NET_FRAME_MAX]);
} NetCable;

typedef struct NetAdapter {
    NetCable cable;
    u8 mac[NET_MAC_SIZE];
    u8 interrupt_mask;     /* of the bridge */
    u8 memory[0x1000];     /* the chip: registers, then pages 1 to 15 */
    u8 command[4];
    u32 received;          /* bytes since the adapter was selected */
    u32 address;
    u8 outgoing[NET_FRAME_MAX];
    u32 outgoing_size;     /* can be more than fits; such a frame is dropped */
} NetAdapter;

void net_adapter_init(NetAdapter* a, const u8 mac[NET_MAC_SIZE], NetCable cable);
/* As after switching the console on. */
void net_adapter_reset(NetAdapter* a);

/* Call when the adapter is selected; the next byte then starts a command. */
void net_adapter_select(NetAdapter* a);
u8 net_adapter_byte(NetAdapter* a, bool write, u8 value);

/* Takes waiting frames from the cable, as many as fit. Call regularly. */
void net_adapter_update(NetAdapter* a);

/* Whether the adapter's interrupt line is active. */
bool net_adapter_interrupt(const NetAdapter* a);

#endif
