/* Drives the broadband adapter through the EXI registers, in the order the
 * game's driver does, and the UDP link between two copies on this computer.
 * Needs no game file and no network. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "game/machine.h"
#include "game/net_adapter.h"
#include "game/net_link.h"

enum { ADAPTER = 4, PAGE = 256, BUFFER = 0x4000 };

static int failures;
#define CHECK(condition) \
    ((condition) ? (void)0 : (void)(++failures, printf("line %d: %s\n", __LINE__, #condition)))

/* What exi.c needs from machine.c. */
u64 machine_now(const Machine* machine) { return machine->cycles; }
void machine_stub(Machine* machine, const char* name) { (void)machine, printf("(%s)\n", name); }
void machine_stop(Machine* machine, u32 pc, const char* format, ...)
{
    (void)pc, (void)format;
    machine->stopped = true;
}

/* --- One console -------------------------------------------------------- */

typedef struct Console {
    Machine m;
    NetAdapter adapter;
    u8 waiting[64][NET_FRAME_MAX]; /* frames on their way to it */
    u32 sizes[64], first, last;
    u32 read_page;                 /* as the driver keeps it */
} Console;

static Console one, two;

static void wire_send(void* user, const u8* frame, u32 size)
{
    Console* to = user == &one ? &two : &one;
    if (to->last - to->first == 64) return;
    memcpy(to->waiting[to->last % 64], frame, size);
    to->sizes[to->last++ % 64] = size;
}
static u32 wire_receive(void* user, u8 frame[NET_FRAME_MAX])
{
    Console* c = user;
    if (c->first == c->last) return 0;
    const u32 i = c->first++ % 64;
    memcpy(frame, c->waiting[i], sizeof c->waiting[i]);
    return c->sizes[i];
}

static u32 get(Console* c, u32 channel, u32 offset)
{
    return (u32)dol_exi_mmio_read(&c->m.exi, DOL_EXI_BASE + channel * DOL_EXI_CHANNEL_STRIDE + offset, 4);
}
static void set(Console* c, u32 channel, u32 offset, u32 value)
{
    const u32 old = c->m.exi.channels[channel].status;
    dol_exi_mmio_write(&c->m.exi, &c->m.cpu, DOL_EXI_BASE + channel * DOL_EXI_CHANNEL_STRIDE + offset, 4, value);
    exi_select(&c->m, channel, old);
}
static void choose(Console* c) { set(c, 0, 0, ADAPTER << 7 | 5 << 4); }
static void release(Console* c) { set(c, 0, 0, 0); }

static void immediate(Console* c, void* bytes, u32 size, bool write)
{
    u8* data = bytes;
    while (size) {
        const u32 part = size < 4 ? size : 4;
        u32 word = 0;
        for (u32 i = 0; write && i < part; i++) word |= (u32)data[i] << (24 - i * 8);
        set(c, 0, DOL_EXI_IMMEDIATE_DATA_OFF, word);
        set(c, 0, DOL_EXI_CONTROL_OFF, 1 | (write ? 4 : 0) | (part - 1) << 4);
        word = get(c, 0, DOL_EXI_IMMEDIATE_DATA_OFF);
        for (u32 i = 0; !write && i < part; i++) data[i] = (u8)(word >> (24 - i * 8));
        data += part;
        size -= part;
    }
}
static void dma(Console* c, u32 size, bool write)
{
    set(c, 0, DOL_EXI_DMA_ADDRESS_OFF, BUFFER);
    set(c, 0, DOL_EXI_DMA_LENGTH_OFF, size);
    set(c, 0, DOL_EXI_CONTROL_OFF, 3 | (write ? 4 : 0));
}

static void bridge(Console* c, u32 reg, void* data, u32 size, bool write)
{
    u8 command[2] = {(u8)(reg | (write ? 0x40 : 0)), 0};
    choose(c);
    immediate(c, command, 2, true);
    immediate(c, data, size, write);
    release(c);
}
static void chip_command(Console* c, u32 address, bool write)
{
    u8 command[4] = {write ? 0xC0 : 0x80, (u8)(address >> 8), (u8)address, 0};
    choose(c);
    immediate(c, command, 4, true);
}
static void chip(Console* c, u32 address, void* data, u32 size, bool write)
{
    chip_command(c, address, write);
    immediate(c, data, size, write);
    release(c);
}
static u8 chip_get(Console* c, u32 address)
{
    u8 value = 0;
    chip(c, address, &value, 1, false);
    return value;
}
static void chip_set(Console* c, u32 address, u8 value) { chip(c, address, &value, 1, true); }
static void chip_set16(Console* c, u32 address, u16 value)
{
    u8 bytes[2] = {(u8)value, (u8)(value >> 8)}; /* little-endian */
    chip(c, address, bytes, 2, true);
}
static u32 chip_get16(Console* c, u32 address)
{
    u8 bytes[2];
    chip(c, address, bytes, 2, false);
    return bytes[0] | bytes[1] << 8;
}
static void bridge_mask(Console* c, u8 mask) { bridge(c, 2, &mask, 1, true); }

/* Whether the console got an interrupt on channel 2; clears it, as the SDK does. */
static bool interrupted(Console* c)
{
    const bool result = get(c, 2, 0) & DOL_EXI_STATUS_EXIINT;
    set(c, 2, 0, DOL_EXI_STATUS_EXIINT);
    return result;
}

static void start(Console* c, u8 last_mac_byte)
{
    const u8 mac[NET_MAC_SIZE] = {0x00, 0x09, 0xBF, 1, 2, last_mac_byte};
    exi_init(&c->m);
    net_adapter_init(&c->adapter, mac, (NetCable){c, wire_send, wire_receive});
    exi_connect_adapter(&c->m, &c->adapter);
    c->first = c->last = 0;

    u8 type[4], read_mac[NET_MAC_SIZE];
    bridge(c, 0, type, 4, false);
    CHECK(read_be32(type) == 0x04020200);
    chip_set(c, 0x00, 1);
    chip_set(c, 0x00, 0);
    chip(c, 0x20, read_mac, NET_MAC_SIZE, false);
    CHECK(memcmp(mac, read_mac, NET_MAC_SIZE) == 0);
    CHECK(chip_get(c, 0x31) & 3); /* the link is up */
    bridge_mask(c, 0xF8);

    chip_set(c, 0x08, 0xFF);
    chip_set16(c, 0x0A, 1);
    chip_set16(c, 0x16, 1);
    chip_set16(c, 0x18, 1);
    chip_set16(c, 0x1A, 15);
    chip_set(c, 0x01, (chip_get(c, 0x01) & ~3) | 0x10);
    chip_set(c, 0x00, 8);
    c->read_page = 1;
    CHECK(!interrupted(c));
}

static void make_frame(u8* frame, u32 size, const u8 to[NET_MAC_SIZE], u8 seed)
{
    for (u32 i = 0; i < size; i++) frame[i] = (u8)(i * 7 + seed);
    memcpy(frame, to, NET_MAC_SIZE);
}

/* As ETHSendAsync: whole 32-byte blocks by DMA, then the rest, then "send". */
static void send(Console* c, const u8* frame, u32 size)
{
    const u32 blocks = size & ~31u;
    chip_command(c, 0x48, true);
    memcpy(c->m.cpu.ram + BUFFER, frame, blocks);
    if (blocks) dma(c, blocks, true);
    u8 rest[32];
    memcpy(rest, frame + blocks, size - blocks);
    immediate(c, rest, size - blocks, true);
    release(c);
    chip_set(c, 0x00, chip_get(c, 0x00) | 4);
    CHECK(chip_get(c, 0x00) == 8);
    CHECK(interrupted(c));
    CHECK(chip_get(c, 0x09) & 4);
    CHECK(chip_get(c, 0x04) == 0);
    chip_set(c, 0x09, 4);
}

/* As the interrupt handler: reads one frame out of the ring. Returns its size. */
static u32 receive(Console* c, u8* frame)
{
    if (chip_get16(c, 0x16) == c->read_page) return 0;
    const u32 begin = c->read_page * PAGE;
    u8 header[4];
    chip(c, begin, header, 4, false);
    const u32 size = header[1] >> 4 | header[2] << 4, end = begin + 4 + size;
    const u32 wrapped = end > 0x1000 ? end - 0x1000 : 0;
    CHECK(size > 4 && size <= NET_FRAME_MAX + 4);
    if (size <= 4 || size > NET_FRAME_MAX + 4) return 0;
    chip_command(c, begin + 4, false);
    dma(c, (size - wrapped + 31) & ~31u, false);
    release(c);
    memcpy(frame, c->m.cpu.ram + BUFFER, size - wrapped);
    if (wrapped) {
        chip_command(c, 0x100, false);
        dma(c, (wrapped + 31) & ~31u, false);
        release(c);
        memcpy(frame + size - wrapped, c->m.cpu.ram + BUFFER, wrapped);
    }
    c->read_page = header[0] | (header[1] & 0xF) << 8;
    CHECK(c->read_page >= 1 && c->read_page <= 15);
    chip_set16(c, 0x18, (u16)c->read_page);
    return size - 4;
}

static const u8 everyone[NET_MAC_SIZE] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

static bool arrives(Console* from, Console* to, const u8 mac[NET_MAC_SIZE], u32 size, u8 seed)
{
    u8 sent[NET_FRAME_MAX], got[NET_FRAME_MAX + 4 + 32];
    make_frame(sent, size, mac, seed);
    send(from, sent, size);
    exi_update(&to->m);
    const bool signal = interrupted(to);
    const u32 result = receive(to, got);
    CHECK(signal == (result != 0));
    chip_set(to, 0x09, 2);
    if (!result) return false;
    CHECK(result == (size < 60 ? 60 : size) && memcmp(sent, got, size) == 0);
    CHECK(receive(to, got) == 0); /* only once */
    return true;
}

static void test_frames(void)
{
    start(&one, 1);
    start(&two, 2);
    CHECK(arrives(&one, &two, everyone, 60, 1));
    CHECK(arrives(&one, &two, two.adapter.mac, 60, 2));
    CHECK(!arrives(&one, &two, one.adapter.mac, 60, 3)); /* for somebody else */
    /* Every size, so that frames wrap at every position from page 15 to page 1. */
    for (u32 size = 14; size <= NET_FRAME_MAX; size++) CHECK(arrives(&two, &one, one.adapter.mac, size, (u8)size));

    /* The driver's value for 239.255.255.250: index 6 bits, computed as in 0x80177F40. */
    static const u8 group[NET_MAC_SIZE] = {0x01, 0x00, 0x5E, 0x7F, 0xFF, 0xFA};
    u32 crc = 0xFFFFFFFFu;
    for (u32 i = 0; i < sizeof group; i++) {
        for (u32 bit = 0; bit < 8; bit++) {
            const u32 difference = crc >> 31 ^ (group[i] >> bit & 1);
            crc = crc << 1 ^ (difference ? 0x04C11DB7u : 0);
        }
    }
    CHECK(!arrives(&one, &two, group, 100, 4));
    u8 hash[8] = {0};
    hash[crc >> 26 >> 3] = (u8)(1 << (crc >> 26 & 7));
    chip(&two, 0x26, hash, sizeof hash, true);
    CHECK(arrives(&one, &two, group, 100, 5));
}

static void test_limits(void)
{
    u8 frame[NET_FRAME_MAX + 32], got[NET_FRAME_MAX + 4 + 32];
    start(&one, 1);
    start(&two, 2);
    /* A full ring: what does not fit waits outside and comes later, in order. */
    for (u32 i = 0; i < 40; i++) {
        make_frame(frame, 600, two.adapter.mac, (u8)i);
        send(&one, frame, 600);
    }
    u32 count = 0;
    for (u32 round = 0; round < 100; round++) {
        exi_update(&two.m);
        for (u32 size; (size = receive(&two, got)); count++) {
            make_frame(frame, 600, two.adapter.mac, (u8)count);
            CHECK(size == 600 && memcmp(frame, got, 600) == 0);
        }
    }
    CHECK(count == 40);

    /* A frame that is too long, or too short to have an address. */
    memset(frame, 0xFF, sizeof frame);
    send(&one, frame, NET_FRAME_MAX + 1);
    send(&one, frame, 13);
    CHECK(two.first == two.last);
    const u32 sizes[] = {1, 13, NET_FRAME_MAX + 1, 0xFFFFFFFFu};
    for (u32 i = 0; i < 4; i++) {
        memset(two.waiting[two.last % 64], 0xFF, NET_FRAME_MAX);
        two.sizes[two.last++ % 64] = sizes[i];
    }
    exi_update(&two.m);
    CHECK(two.first == two.last && receive(&two, got) == 0);

    /* Ring registers with nonsense, with frames arriving. */
    for (u32 i = 0; i < 4096; i++) {
        static const u8 registers[4] = {0x0A, 0x16, 0x18, 0x1A};
        for (u32 r = 0; r < 4; r++) chip_set16(&two, registers[r], (u16)(rand() % (i % 2 ? 0x10000 : 18)));
        memset(two.waiting[two.last % 64], 0xFF, NET_FRAME_MAX);
        two.sizes[two.last++ % 64] = 14 + (u32)rand() % (NET_FRAME_MAX - 13);
        exi_update(&two.m);
    }
    two.first = two.last;

    /* While receiving is off, frames are lost instead of piling up. */
    start(&two, 2);
    chip_set(&two, 0x00, 0);
    wire_send(&one, frame, 60);
    exi_update(&two.m);
    CHECK(two.first == two.last && chip_get(&two, 0x09) == 0);
}

static void test_interrupts(void)
{
    u8 frame[60], cause;
    start(&one, 1);
    make_frame(frame, 60, everyone, 0);
    /* The handler masks the bridge, works, and unmasks: a frame that came
     * meanwhile must raise the line again. */
    bridge_mask(&one, 0);
    wire_send(&two, frame, 60);
    exi_update(&one.m);
    CHECK(!interrupted(&one));
    bridge(&one, 3, &cause, 1, false);
    CHECK(cause == 0x80);
    bridge_mask(&one, 0xF8);
    CHECK(interrupted(&one));
    chip_set(&one, 0x09, 2);
    bridge(&one, 3, &cause, 1, false);
    CHECK(cause == 0);
    /* Restarting the console switches everything off. */
    wire_send(&two, frame, 60);
    exi_update(&one.m);
    exi_reset(&one.m);
    CHECK(!interrupted(&one) && chip_get(&one, 0x00) == 0);
}

static void test_no_adapter(void)
{
    u8 type[4];
    start(&one, 1);
    exi_connect_adapter(&one.m, NULL);
    bridge(&one, 0, type, 4, false);
    CHECK(read_be32(type) == 0);
    exi_update(&one.m);
    exi_reset(&one.m);
}

/* --- The UDP link ------------------------------------------------------- */

static u32 wait_for_frame(const NetCable* cable, u8 frame[NET_FRAME_MAX])
{
    for (u32 i = 0; i < 200000; i++) {
        const u32 size = cable->receive(cable->user, frame);
        if (size) return size;
    }
    return 0;
}

static void test_link(void)
{
    static const char* const refused[] = {
        "", "8.8.8.8", "172.32.0.1", "0.0.0.0", "255.255.255.255", "localhost", "127.0.0.1:0", "127.0.0.1:65536",
        "127.0.0.1:", "127.0.0.1x", "127.0.0.1,", "127.0.0.256", "127.0.0.1,127.0.0.1,127.0.0.1,127.0.0.1",
        "127.0.0.1:11111111111111111111111111111",
    };
    for (size_t i = 0; i < sizeof refused / sizeof *refused; i++) CHECK(!net_link_open(refused[i], 47311));

    NetLink* a = net_link_open("127.0.0.1:47312", 47311);
    NetLink* b = net_link_open("127.0.0.1:47311", 47312);
    NetLink* stranger = net_link_open("127.0.0.1:47311", 47313);
    CHECK(a && b && stranger);
    if (!a || !b || !stranger) return;
    CHECK(!net_link_open("127.0.0.1", 47311)); /* in use */

    const NetCable cable_a = net_link_cable(a), cable_b = net_link_cable(b), cable_c = net_link_cable(stranger);
    u8 sent[NET_FRAME_MAX], got[NET_FRAME_MAX];
    make_frame(sent, sizeof sent, everyone, 9);
    cable_a.send(cable_a.user, sent, sizeof sent);
    CHECK(wait_for_frame(&cable_b, got) == sizeof sent && memcmp(sent, got, sizeof sent) == 0);
    cable_c.send(cable_c.user, sent, 100); /* not one of the copies that a knows */
    cable_b.send(cable_b.user, sent, 60);
    CHECK(wait_for_frame(&cable_a, got) == 60 && memcmp(sent, got, 60) == 0);
    CHECK(cable_a.receive(cable_a.user, got) == 0);
    net_link_close(a);
    net_link_close(b);
    net_link_close(stranger);

    u8 mac[NET_MAC_SIZE];
    net_link_random_mac(mac);
    CHECK(mac[0] == 0x00 && mac[1] == 0x09 && mac[2] == 0xBF);
}

int main(void)
{
    if (!cpu_init(&one.m.cpu) || !cpu_init(&two.m.cpu)) return puts("no memory"), EXIT_FAILURE;
    test_frames();
    test_limits();
    test_interrupts();
    test_no_adapter();
    test_link();
    puts(failures ? "FAILED" : "The adapter and the link work.");
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
