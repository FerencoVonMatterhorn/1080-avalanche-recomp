/* Carries Ethernet frames between running copies of the game, inside UDP
 * packets. It talks only to the addresses it was given, and only on this
 * computer or the local network. */
#ifndef GAME_NET_LINK_H
#define GAME_NET_LINK_H

#include "game/net_adapter.h"

enum { NET_LINK_PORT = 10800 };

typedef struct NetLink NetLink;

/* `peers` is a list like "192.168.1.20,192.168.1.21:10801". Says what is wrong
 * and returns NULL when it cannot be used. */
NetLink* net_link_open(const char* peers, u16 port);
void net_link_close(NetLink* link);
NetCable net_link_cable(NetLink* link);

/* A new address with Nintendo's prefix. The game derives its network address
 * from it, so every running copy needs its own. */
void net_link_random_mac(u8 mac[NET_MAC_SIZE]);

/* Holds the game to real time: its time-outs count its own clock, and the
 * others wait on the real one. Call often, with the cycles run so far. */
void net_link_pace(NetLink* link, u64 cycles, u64 cycles_per_second);

#endif
