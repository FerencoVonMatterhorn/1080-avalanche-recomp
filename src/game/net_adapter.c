/* Written from what the game's driver (0x801773F0 to 0x80179324) reads and
 * writes; see docs/lan-play.md. Registers that it never uses only keep their
 * value. */
#include "game/net_adapter.h"

#include <string.h>

enum { /* the bridge */
    BRIDGE_TYPE = 0x00, BRIDGE_MASK = 0x02, BRIDGE_CAUSE = 0x03,
    BRIDGE_WRITE = 0x40, COMMAND_CHIP = 0x80,
    CAUSE_CHIP = 0x80,
};
enum { /* the chip */
    CHIP_CONTROL = 0x00, CHIP_FILTER = 0x01, CHIP_SEND_STATUS = 0x04, CHIP_MASK = 0x08, CHIP_CAUSE = 0x09,
    CHIP_FIRST_PAGE = 0x0A, CHIP_WRITE_PAGE = 0x16, CHIP_READ_PAGE = 0x18, CHIP_LAST_PAGE = 0x1A,
    CHIP_MAC = 0x20, CHIP_HASH = 0x26, CHIP_LINK = 0x31, CHIP_SEND_DATA = 0x48,
    CONTROL_RESET = 0x01, CONTROL_SEND = 0x04, CONTROL_RECEIVE = 0x08,
    FILTER_EVERYTHING = 0x01, FILTER_BROADCAST = 0x14, /* the driver sets both bits */
    CHIP_RECEIVED = 0x02, CHIP_SENT = 0x04,
    LINK_100 = 0x02,
};
enum { PAGE = 256, PAGES = 16, HEADER = 4, CHECKSUM = 4, SHORTEST = 60 };

static u32 crc32(const u8* data, u32 size)
{
    u32 crc = 0xFFFFFFFFu;
    for (u32 i = 0; i < size; i++) {
        crc ^= data[i];
        for (u32 bit = 0; bit < 8; bit++) crc = crc >> 1 ^ (crc & 1 ? 0xEDB88320u : 0);
    }
    return crc;
}

static void chip_reset(NetAdapter* a)
{
    memset(a->memory, 0, PAGE);
    memcpy(a->memory + CHIP_MAC, a->mac, sizeof a->mac);
    a->memory[CHIP_LINK] = LINK_100;
    a->outgoing_size = 0;
}

void net_adapter_reset(NetAdapter* a)
{
    a->interrupt_mask = 0;
    net_adapter_select(a);
    chip_reset(a);
}

void net_adapter_init(NetAdapter* a, const u8 mac[NET_MAC_SIZE], NetCable cable)
{
    *a = (NetAdapter){.cable = cable};
    memcpy(a->mac, mac, sizeof a->mac);
    net_adapter_reset(a);
}

void net_adapter_select(NetAdapter* a)
{
    a->received = 0;
}

bool net_adapter_interrupt(const NetAdapter* a)
{
    const u8 cause = a->memory[CHIP_CAUSE] & a->memory[CHIP_MASK] ? CAUSE_CHIP : 0;
    return cause & a->interrupt_mask;
}

/* --- Sending ------------------------------------------------------------ */

static void send_frame(NetAdapter* a)
{
    if (a->outgoing_size >= NET_FRAME_MIN && a->outgoing_size <= NET_FRAME_MAX)
        a->cable.send(a->cable.user, a->outgoing, a->outgoing_size);
    a->outgoing_size = 0;
    a->memory[CHIP_CONTROL] &= ~CONTROL_SEND;
    a->memory[CHIP_SEND_STATUS] = 0; /* no error */
    a->memory[CHIP_CAUSE] |= CHIP_SENT;
}

/* --- Receiving ---------------------------------------------------------- */

typedef struct Ring {
    u32 first, count; /* pages */
    u32 write, read;
} Ring;

/* The game sets these registers, so they can hold anything. */
static bool get_ring(const NetAdapter* a, Ring* ring)
{
    const u32 last = a->memory[CHIP_LAST_PAGE];
    ring->first = a->memory[CHIP_FIRST_PAGE];
    ring->write = a->memory[CHIP_WRITE_PAGE];
    ring->read = a->memory[CHIP_READ_PAGE];
    if (ring->first < 1 || last <= ring->first || last >= PAGES) return false;
    ring->count = last - ring->first + 1;
    return ring->write - ring->first < ring->count && ring->read - ring->first < ring->count;
}

/* One page stays empty, because equal pointers mean that nothing is waiting. */
static u32 free_pages(const Ring* ring)
{
    return (ring->read + ring->count - ring->write - 1) % ring->count;
}

static u32 pages_for(u32 size)
{
    return (HEADER + size + CHECKSUM + PAGE - 1) / PAGE;
}

static bool wanted(const NetAdapter* a, const u8* frame)
{
    static const u8 broadcast[NET_MAC_SIZE] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    const u8 filter = a->memory[CHIP_FILTER];
    if (filter & FILTER_EVERYTHING) return true;
    if (memcmp(frame, broadcast, sizeof broadcast) == 0) return filter & FILTER_BROADCAST;
    if (frame[0] & 1) { /* multicast */
        const u32 crc = crc32(frame, NET_MAC_SIZE);
        u32 index = 0; /* the driver counts the checksum's bits from the other end */
        for (u32 bit = 0; bit < 6; bit++) index = index << 1 | (crc >> bit & 1);
        return a->memory[CHIP_HASH + index / 8] >> index % 8 & 1;
    }
    return memcmp(frame, a->memory + CHIP_MAC, NET_MAC_SIZE) == 0;
}

static void ring_put(NetAdapter* a, const Ring* ring, u32* position, const u8* data, u32 size)
{
    for (u32 i = 0; i < size; i++) {
        a->memory[ring->first * PAGE + *position] = data[i];
        *position = (*position + 1) % (ring->count * PAGE);
    }
}

/* The caller made sure that the frame fits. */
static void store_frame(NetAdapter* a, const Ring* ring, u8 frame[NET_FRAME_MAX], u32 size)
{
    if (size < SHORTEST) {
        memset(frame + size, 0, SHORTEST - size);
        size = SHORTEST;
    }
    const u32 length = size + CHECKSUM;
    const u32 next = ring->first + (ring->write - ring->first + pages_for(size)) % ring->count;
    const u32 crc = ~crc32(frame, size);
    const u8 header[HEADER] = {(u8)next, (u8)(next >> 8 | (length & 0xF) << 4), (u8)(length >> 4), 0};
    const u8 checksum[CHECKSUM] = {(u8)crc, (u8)(crc >> 8), (u8)(crc >> 16), (u8)(crc >> 24)};
    u32 position = (ring->write - ring->first) * PAGE;
    ring_put(a, ring, &position, header, sizeof header);
    ring_put(a, ring, &position, frame, size);
    ring_put(a, ring, &position, checksum, sizeof checksum);
    a->memory[CHIP_WRITE_PAGE] = (u8)next;
    a->memory[CHIP_CAUSE] |= CHIP_RECEIVED;
}

void net_adapter_update(NetAdapter* a)
{
    /* The limit keeps a flood from holding up the game. */
    for (u32 i = 0; i < 32; i++) {
        u8 frame[NET_FRAME_MAX];
        Ring ring;
        const bool receiving = a->memory[CHIP_CONTROL] & CONTROL_RECEIVE && get_ring(a, &ring);
        /* Without room for the longest frame, the rest waits outside. */
        if (receiving && ring.count > pages_for(NET_FRAME_MAX) && free_pages(&ring) < pages_for(NET_FRAME_MAX)) return;
        const u32 size = a->cable.receive(a->cable.user, frame);
        if (!size) return;
        if (size < NET_FRAME_MIN || size > NET_FRAME_MAX || !receiving) continue;
        if (wanted(a, frame) && pages_for(size < SHORTEST ? SHORTEST : size) <= free_pages(&ring))
            store_frame(a, &ring, frame, size);
    }
}

/* --- Registers ---------------------------------------------------------- */

static u8 bridge_byte(NetAdapter* a, bool write, u8 value)
{
    static const u8 type[4] = {0x04, 0x02, 0x02, 0x00};
    const u32 offset = a->received++ - 2;
    const bool wants_write = a->command[0] & BRIDGE_WRITE;
    switch (a->command[0] & 0x3F) {
    case BRIDGE_TYPE: return type[offset % sizeof type];
    case BRIDGE_MASK:
        if (write && wants_write && offset == 0) a->interrupt_mask = value;
        return a->interrupt_mask;
    case BRIDGE_CAUSE: /* follows the chip, so that there is nothing to clear here */
        return a->memory[CHIP_CAUSE] & a->memory[CHIP_MASK] ? CAUSE_CHIP : 0;
    default: return 0;
    }
}

static void chip_write(NetAdapter* a, u32 address, u8 value)
{
    switch (address) {
    case CHIP_CONTROL:
        if (value & CONTROL_RESET) {
            chip_reset(a);
            return;
        }
        a->memory[address] = value;
        if (value & CONTROL_SEND) send_frame(a);
        break;
    case CHIP_CAUSE: a->memory[address] &= ~value; break;
    case CHIP_LINK: break;
    case CHIP_SEND_DATA:
        if (a->outgoing_size < NET_FRAME_MAX) a->outgoing[a->outgoing_size] = value;
        if (a->outgoing_size <= NET_FRAME_MAX) a->outgoing_size++;
        break;
    default: a->memory[address] = value;
    }
}

u8 net_adapter_byte(NetAdapter* a, bool write, u8 value)
{
    const u32 command_size = a->received && a->command[0] & COMMAND_CHIP ? 4 : 2;
    if (a->received < command_size) {
        a->command[a->received++] = write ? value : 0;
        if (a->received == 4) a->address = (a->command[1] << 8 | a->command[2]) % sizeof a->memory;
        return 0;
    }
    if (!(a->command[0] & COMMAND_CHIP)) return bridge_byte(a, write, value);
    const u32 address = a->address;
    if (address != CHIP_SEND_DATA) a->address = (address + 1) % sizeof a->memory;
    if (a->command[0] & BRIDGE_WRITE) {
        if (write) chip_write(a, address, value);
        return 0;
    }
    return a->memory[address];
}
