#include "game/exi.h"

#include <inttypes.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <io.h>
#else
#include <sys/file.h>
#endif

#include "game/machine.h"
#include "game/net_adapter.h"

enum {
    CARD_MEGABITS = 16, /* 251 blocks */
    CARD_SIZE = CARD_MEGABITS * 0x20000,
    SECTOR = 0x2000,
    PAGE = 128,
    CARD_READY = 0x01, CARD_PROGRAM_ERROR = 0x08, CARD_ERASE_ERROR = 0x10, CARD_UNLOCKED = 0x40, CARD_BUSY = 0x80,
    CARD_CYCLES = CPU_HZ / 10000,
};
enum {
    CARD_ID = 0x00, CARD_READ = 0x52, CARD_INTERRUPTS = 0x81, CARD_STATUS = 0x83,
    CARD_CLEAR_STATUS = 0x89, CARD_ERASE_SECTOR = 0xF1, CARD_PROGRAM = 0xF2, CARD_ERASE_ALL = 0xF4,
};
enum {
    SRAM_SUM = 0x00, SRAM_SETTINGS = 0x0C, SRAM_FLAGS = 0x13, SRAM_FLASH_ID = 0x14,
    SRAM_FLASH_SUM = 0x3A, FLASH_ID_SIZE = 12,
};

/* --- Clock and settings ------------------------------------------------- */

static void sram_checksums(u8* sram)
{
    u16 sum = 0, inverse = 0;
    for (u32 i = SRAM_SETTINGS; i < SRAM_FLASH_ID; i += 2) {
        sum += read_be16(sram + i);
        inverse += (u16)~read_be16(sram + i);
    }
    write_be16(sram + SRAM_SUM, sum);
    write_be16(sram + SRAM_SUM + 2, inverse);
}

static void set_flash_id(u8* sram, const u8 id[FLASH_ID_SIZE])
{
    u8 sum = 0;
    for (u32 i = 0; i < FLASH_ID_SIZE; i++) sum += sram[SRAM_FLASH_ID + i] = id[i];
    sram[SRAM_FLASH_SUM] = (u8)~sum;
}

static u8 clock_byte(Machine* m, bool write, u8 value)
{
    ClockChip* c = &m->clock;
    if (c->received < 4) {
        if (write) c->command = c->command << 8 | value;
        c->received++;
        c->offset = 0;
        return 0;
    }
    const u32 address = c->command & 0x7FFFFFFFu, offset = c->offset++;
    const bool wants_write = c->command >> 31;
    if ((address & 0x7FFFFF00u) == 0x20000000u) { /* the clock */
        const u32 now = c->seconds + (u32)(m->cycles / CPU_HZ);
        return offset < 4 ? (u8)(now >> (24 - offset * 8)) : 0;
    }
    const u32 position = (address - 0x20000100u) / 64 + offset;
    if (address >= 0x20000100u && position < sizeof c->sram) {
        if (write && wants_write && c->sram[position] != value) {
            c->sram[position] = value;
            c->changed = true;
        }
        return c->sram[position];
    }
    if (address < 0x20000000u) machine_stub(m, "EXI: the console's boot ROM (fonts) reads as zero");
    return 0;
}

static void save_settings(ClockChip* c)
{
    c->changed = false;
    if (!c->file) return;
    FILE* file = fopen(c->file, "wb");
    const bool written = file && fwrite(c->sram, 1, sizeof c->sram, file) == sizeof c->sram;
    if ((file && fclose(file) != 0) || !written) perror(c->file);
}

void exi_keep_settings(Machine* m, const char* path)
{
    u8 saved[sizeof m->clock.sram], sums[SRAM_SETTINGS];
    m->clock.file = path;
    FILE* file = fopen(path, "rb");
    if (!file) return; /* written when the game changes a setting */
    const bool complete = fread(saved, 1, sizeof saved, file) == sizeof saved && fgetc(file) == EOF;
    fclose(file);
    if (complete) {
        memcpy(sums, saved, sizeof sums);
        sram_checksums(saved);
    }
    if (complete && memcmp(sums, saved, sizeof sums) == 0) memcpy(m->clock.sram, saved, sizeof saved);
    else fprintf(stderr, "%s is damaged; using the standard settings\n", path);
}

/* --- Memory card -------------------------------------------------------- */

static void card_checksums(const u8* data, u32 size, u8* sums)
{
    u16 sum = 0, inverse = 0;
    for (u32 i = 0; i < size; i += 2) {
        sum += read_be16(data + i);
        inverse += (u16)~read_be16(data + i);
    }
    write_be16(sums, sum == 0xFFFF ? 0 : sum);
    write_be16(sums + 2, inverse == 0xFFFF ? 0 : inverse);
}

/* The card's serial number is its flash chip's ID, scrambled with the time it
 * was formatted. The game compares it with the ID in SRAM. */
static void scramble(const u8* header, u8 out[FLASH_ID_SIZE], const u8* in, int sign)
{
    u64 random = (u64)read_be32(header + 12) << 32 | read_be32(header + 16);
    for (u32 i = 0; i < FLASH_ID_SIZE; i++) {
        random = (random * 1103515245u + 12345u) >> 16;
        out[i] = (u8)(in[i] + sign * (int)(random & 0xFF));
        random = ((random * 1103515245u + 12345u) >> 16) & 0x7FFF;
    }
}

/* An empty card, laid out as the SDK's CARDFormat does it. */
static void format_card(u8* data)
{
    static const u8 flash_id[FLASH_ID_SIZE];
    memset(data, 0xFF, CARD_SIZE);
    memset(data, 0, 38);
    scramble(data, data, flash_id, 1);
    write_be16(data + 34, CARD_MEGABITS);
    card_checksums(data, 508, data + 508);
    for (u32 i = 0; i < 2; i++) {
        u8* directory = data + (1 + i) * SECTOR;
        write_be16(directory + SECTOR - 6, (u16)i);
        card_checksums(directory, SECTOR - 4, directory + SECTOR - 4);
        u8* blocks = data + (3 + i) * SECTOR;
        memset(blocks, 0, SECTOR);
        write_be16(blocks + 4, (u16)i);
        write_be16(blocks + 6, CARD_SIZE / SECTOR - 5); /* free */
        write_be16(blocks + 8, 4);                      /* used last */
        card_checksums(blocks + 4, SECTOR - 4, blocks);
    }
}

/* After a failure, the next call writes everything, so that the file matches
 * the card again. */
static bool save_card(Machine* m, u32 address, u32 size)
{
    MemoryCard* card = &m->card;
    if (card->unsaved) {
        address = 0;
        size = CARD_SIZE;
    }
    if (fseek(card->file, (long)address, SEEK_SET) != 0 ||
        fwrite(card->data + address, 1, size, card->file) != size || fflush(card->file) != 0) {
        if (!card->unsaved) fputs("the memory card file could not be written\n", stderr);
        clearerr(card->file);
        card->unsaved = true;
        return false;
    }
    card->unsaved = false;
    return true;
}

/* Two running games would mix their saves in one file. Closing it unlocks it. */
static bool lock_card(FILE* file, const char* path)
{
#ifdef _WIN32 /* one byte far behind the end, so that the file stays readable */
    const bool locked = LockFile((HANDLE)_get_osfhandle(_fileno(file)), 0x7FFFFFFF, 0, 1, 0);
#else
    const bool locked = flock(fileno(file), LOCK_EX | LOCK_NB) == 0;
#endif
    if (!locked) fprintf(stderr, "%s is in use; is the game already running?\n", path);
    return locked;
}

bool exi_insert_card(Machine* m, const char* path)
{
    MemoryCard* card = &m->card;
    card->data = malloc(CARD_SIZE);
    if (!card->data) return false;
    card->file = fopen(path, "r+b");
    if (card->file) {
        if (!lock_card(card->file, path)) return false;
        if (fread(card->data, 1, CARD_SIZE, card->file) != CARD_SIZE || fgetc(card->file) != EOF) {
            fprintf(stderr, "%s is not a memory card image with 251 blocks\n", path);
            return false;
        }
    } else {
        card->file = fopen(path, "w+bx"); /* never over an existing file */
        if (!card->file) return perror(path), false;
        if (!lock_card(card->file, path)) return false;
        format_card(card->data);
        if (!save_card(m, 0, CARD_SIZE)) { /* half a card would be refused next time */
            fclose(card->file);
            card->file = NULL;
            remove(path);
            return false;
        }
    }
    u8 flash_id[FLASH_ID_SIZE];
    scramble(card->data, flash_id, card->data, -1);
    set_flash_id(m->clock.sram, flash_id);
    card->status = CARD_READY | CARD_UNLOCKED;
    dol_exi_set_device_present(&m->exi, 0, true, true);
    return true;
}

static u8 card_byte(Machine* m, bool write, u8 value)
{
    MemoryCard* card = &m->card;
    const u32 position = card->received;
    if (position == 0) {
        if (!write) return 0xFF;
        card->command = value;
        card->address = 0;
        card->received = 1;
        if (value == CARD_CLEAR_STATUS) card->status = CARD_READY | CARD_UNLOCKED;
        return 0xFF;
    }
    card->received++;
    switch (card->command) {
    case CARD_ID: /* the second byte is a dummy */
        return position < 2 ? 0 : (u8)((u32)CARD_MEGABITS >> (24 - (position - 2) % 4 * 8));
    case CARD_STATUS: return card->status;
    case CARD_INTERRUPTS:
        if (write && position == 1) card->interrupts = value & 1;
        return 0xFF;
    case CARD_READ:
    case CARD_PROGRAM:
    case CARD_ERASE_SECTOR:
        if (position <= 4) {
            static const u8 shifts[4] = {17, 9, 7, 0}, masks[4] = {0x7F, 0xFF, 0x03, 0x7F};
            if (write) card->address |= (u32)(value & masks[position - 1]) << shifts[position - 1];
        } else if (card->command == CARD_PROGRAM && write) {
            card->page[(position - 5) % PAGE] = value;
        } else if (card->command == CARD_READ && !write) {
            const u8 result = card->data[card->address % CARD_SIZE];
            card->address = (card->address & ~0x1FFu) | ((card->address + 1) & 0x1FFu);
            return result;
        }
        return 0xFF;
    default: return 0xFF;
    }
}

/* Writes and erases start when the card is deselected. */
static void card_deselected(Machine* m)
{
    MemoryCard* card = &m->card;
    const u32 address = card->address % CARD_SIZE;
    u8 error = 0;
    if (card->command == CARD_PROGRAM && card->received > 5) {
        const u32 size = card->received - 5 < PAGE ? card->received - 5 : PAGE;
        const u32 page = address & ~(u32)(PAGE - 1);
        for (u32 i = 0; i < size; i++) card->data[page | ((address + i) % PAGE)] = card->page[i];
        if (!save_card(m, page, PAGE)) error = CARD_PROGRAM_ERROR;
    } else if (card->command == CARD_ERASE_SECTOR && card->received > 2) {
        const u32 sector = address & ~(u32)(SECTOR - 1);
        memset(card->data + sector, 0xFF, SECTOR);
        if (!save_card(m, sector, SECTOR)) error = CARD_ERASE_ERROR;
    } else if (card->command == CARD_ERASE_ALL && card->received > 2) {
        memset(card->data, 0xFF, CARD_SIZE);
        if (!save_card(m, 0, CARD_SIZE)) error = CARD_ERASE_ERROR;
    } else {
        return;
    }
    card->status = (card->status & ~CARD_READY) | CARD_BUSY | error; /* the game reports an error */
    card->done_at = machine_now(m) + CARD_CYCLES;
}

/* --- Broadband adapter -------------------------------------------------- */

/* It sits on channel 0, but its interrupt arrives on channel 2, where the bit
 * is set when the line becomes active and cleared by the game. */
static void update_adapter_interrupt(Machine* m)
{
    AdapterSocket* socket = &m->network;
    const bool active = net_adapter_interrupt(socket->adapter);
    if (active && !socket->interrupt) dol_exi_set_device_interrupt(&m->exi, 2, true);
    socket->interrupt = active;
}

void exi_connect_adapter(Machine* m, NetAdapter* adapter)
{
    m->network = (AdapterSocket){.adapter = adapter};
}

void exi_reset(Machine* m)
{
    if (!m->network.adapter) return;
    net_adapter_reset(m->network.adapter);
    m->network.interrupt = false;
    dol_exi_set_device_interrupt(&m->exi, 2, false);
}

static u8 adapter_byte(Machine* m, bool write, u8 value)
{
    return net_adapter_byte(m->network.adapter, write, value);
}

void exi_update(Machine* m)
{
    if (m->network.adapter) {
        net_adapter_update(m->network.adapter);
        update_adapter_interrupt(m);
    }
    MemoryCard* card = &m->card;
    if (!card->done_at || m->cycles < card->done_at) return;
    card->done_at = 0;
    card->status = (card->status & ~CARD_BUSY) | CARD_READY;
    if (card->interrupts) dol_exi_set_device_interrupt(&m->exi, 0, true);
}

/* --- The bus ------------------------------------------------------------ */

enum { SELECT_CARD = 1, SELECT_CLOCK = 2, SELECT_ADAPTER = 4 };

void exi_select(Machine* m, u32 channel, u32 old_status)
{
    if (channel != 0) return;
    const u32 before = (old_status & DOL_EXI_STATUS_CHIP_SELECT_MASK) >> 7;
    const u32 after = (m->exi.channels[0].status & DOL_EXI_STATUS_CHIP_SELECT_MASK) >> 7;
    if (before == after) return;
    if (before == SELECT_CARD && m->card.data) card_deselected(m);
    if (m->clock.changed) save_settings(&m->clock);
    m->card.received = 0;
    m->card.command = 0xFF;
    m->clock.received = m->clock.command = 0;
    if (m->network.adapter) net_adapter_select(m->network.adapter);
}

static bool transfer(void* user, DolExiTransfer* t)
{
    Machine* m = user;
    u8 (*device)(Machine*, bool, u8) = NULL;
    if (t->channel == 0 && t->chip_select == SELECT_CLOCK) device = clock_byte;
    if (t->channel == 0 && t->chip_select == SELECT_CARD && m->card.data) device = card_byte;
    if (t->channel == 0 && t->chip_select == SELECT_ADAPTER && m->network.adapter) device = adapter_byte;
    const bool write = t->direction != DOL_EXI_TRANSFER_READ;
    const bool read = t->direction != DOL_EXI_TRANSFER_WRITE;
    if (t->dma) {
        const u32 address = t->dma_address & 0x03FFFFE0u;
        if (address > m->cpu.ram_size || t->length > m->cpu.ram_size - address) {
            machine_stop(m, m->cpu.pc, "EXI DMA outside RAM: 0x%08" PRIX32 "+0x%" PRIX32, address, t->length);
            return true;
        }
        for (u32 i = 0; device && i < t->length; i++) {
            u8* byte = m->cpu.ram + address + i;
            const u8 result = device(m, write, *byte);
            if (read) *byte = result;
        }
        if (device == adapter_byte) update_adapter_interrupt(m);
        return true;
    }
    u32 result = 0;
    for (u32 i = 0; i < t->length; i++) {
        const u32 shift = 24 - i * 8;
        if (device) result |= (u32)device(m, write, (u8)(*t->immediate_data >> shift)) << shift;
    }
    if (read) *t->immediate_data = result;
    if (device == adapter_byte) update_adapter_interrupt(m);
    return true;
}

void exi_set_clock(Machine* m, u32 seconds_since_2000)
{
    m->clock.seconds = seconds_since_2000;
    /* The console's boot program sets the CPU's clock from it. */
    m->cpu.timebase = (u64)seconds_since_2000 * (CPU_HZ / CYCLES_PER_TICK);
}

void exi_init(Machine* m)
{
    static const u8 no_card[FLASH_ID_SIZE];
    dol_exi_init(&m->exi);
    dol_exi_set_transfer_callback(&m->exi, transfer, m);
    m->clock.sram[SRAM_FLAGS] = 0x2C; /* set up, stereo */
    sram_checksums(m->clock.sram);
    set_flash_id(m->clock.sram, no_card);
    m->clock.sram[SRAM_FLASH_SUM + 1] = 0xFF; /* slot B */
}

void exi_free(Machine* m)
{
    if (m->card.file) fclose(m->card.file);
    free(m->card.data);
    m->card = (MemoryCard){0};
}
