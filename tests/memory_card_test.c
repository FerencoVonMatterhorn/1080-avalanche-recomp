/* Drives the memory card, clock and SRAM in src/game/exi.c through the EXI
 * registers, in the order the GameCube SDK does. Usage: test [scratch file] */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "game/machine.h"

#if defined(__unix__) || defined(__APPLE__)
#include <signal.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

enum { CARD = 1, CLOCK = 2, SIZE = 0x200000, SECTOR = 0x2000, PAGE = 128, BUFFER = 0x4000 };

static Machine m;
static int failures;
static const char* path = "memory-card-test.raw";

#define CHECK(condition) \
    ((condition) ? (void)0 : (void)(++failures, printf("line %d: %s\n", __LINE__, #condition)))

/* What exi.c needs from machine.c. */
u64 machine_now(const Machine* machine) { return machine->cycles; }
void machine_stub(Machine* machine, const char* name) { (void)machine, printf("(%s)\n", name); }
void machine_stop(Machine* machine, u32 pc, const char* format, ...)
{
    va_list arguments;
    (void)pc;
    machine->stopped = true;
    va_start(arguments, format);
    vprintf(format, arguments);
    va_end(arguments);
}

/* --- The bus, as the SDK's EXI library uses it -------------------------- */

static u32 get(u32 offset) { return (u32)dol_exi_mmio_read(&m.exi, DOL_EXI_BASE + offset, 4); }
static void set(u32 offset, u32 value)
{
    const u32 old = m.exi.channels[0].status;
    dol_exi_mmio_write(&m.exi, &m.cpu, DOL_EXI_BASE + offset, 4, value);
    exi_select(&m, 0, old);
}
static void select_device(u32 device) { set(0, (get(0) & 0x405) | device << 7 | 4 << 4); }
static void deselect(void) { set(0, get(0) & 0x405); }

static void transfer(u8* data, u32 size, bool write)
{
    while (size) {
        const u32 part = size < 4 ? size : 4;
        u32 word = 0;
        for (u32 i = 0; write && i < part; i++) word |= (u32)data[i] << (24 - i * 8);
        set(DOL_EXI_IMMEDIATE_DATA_OFF, word);
        set(DOL_EXI_CONTROL_OFF, 1 | (write ? 4 : 0) | (part - 1) << 4);
        CHECK(!(get(DOL_EXI_CONTROL_OFF) & 1));
        word = get(DOL_EXI_IMMEDIATE_DATA_OFF);
        for (u32 i = 0; !write && i < part; i++) data[i] = (u8)(word >> (24 - i * 8));
        data += part;
        size -= part;
    }
}
static void send(const u8* data, u32 size) { transfer((u8*)(size_t)data, size, true); }
static void dma(u32 size, bool write)
{
    set(DOL_EXI_DMA_ADDRESS_OFF, BUFFER);
    set(DOL_EXI_DMA_LENGTH_OFF, size);
    set(DOL_EXI_CONTROL_OFF, 3 | (write ? 4 : 0));
}

/* --- Card commands ------------------------------------------------------ */

static u8 card_status(void)
{
    u8 status;
    select_device(CARD);
    send((const u8[]){0x83, 0x00}, 2);
    transfer(&status, 1, false);
    deselect();
    return status;
}
static void clear_status(void)
{
    select_device(CARD);
    send((const u8[]){0x89}, 1);
    deselect();
}
static void enable_interrupts(bool on)
{
    select_device(CARD);
    send((const u8[]){0x81, on}, 2);
    deselect();
}
static void address_bytes(u8* command, u32 address)
{
    command[1] = address >> 17 & 0x7F;
    command[2] = address >> 9 & 0xFF;
    command[3] = address >> 7 & 3;
    command[4] = address & 0x7F;
}
/* One 512-byte segment into the buffer in RAM. */
static void read_segment(u32 address)
{
    u8 command[9] = {0x52, 0, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF}; /* four latency bytes */
    address_bytes(command, address);
    select_device(CARD);
    send(command, sizeof command);
    dma(512, false);
    deselect();
}
/* Waits like the SDK, for the interrupt, and returns the card's status. */
static u8 finish(void)
{
    CHECK((card_status() & 0x81) == 0x80); /* busy */
    exi_update(&m);
    CHECK(!(get(0) & DOL_EXI_STATUS_EXIINT)); /* not at once */
    m.cycles += CPU_HZ / 1000;
    exi_update(&m);
    CHECK(get(0) & DOL_EXI_STATUS_EXIINT);
    set(0, get(0) | DOL_EXI_STATUS_EXIINT); /* acknowledge */
    CHECK(!(get(0) & DOL_EXI_STATUS_EXIINT));
    exi_update(&m);
    CHECK(!(get(0) & DOL_EXI_STATUS_EXIINT)); /* once only */
    const u8 status = card_status();
    clear_status();
    CHECK(card_status() == 0x41);
    return status;
}
static u8 erase_sector(u32 address)
{
    u8 command[5] = {0xF1};
    address_bytes(command, address);
    select_device(CARD);
    send(command, 3);
    deselect();
    return finish();
}
static u8 program_page(u32 address, const u8* data)
{
    u8 command[5] = {0xF2};
    address_bytes(command, address);
    memcpy(m.cpu.ram + BUFFER, data, PAGE);
    select_device(CARD);
    send(command, sizeof command);
    dma(PAGE, true);
    deselect();
    return finish();
}

/* --- Helpers ------------------------------------------------------------ */

static void start(void)
{
    m.cycles = 0;
    m.stopped = false;
    exi_init(&m);
}
static u8* load_file(const char* name, long* size)
{
    FILE* file = fopen(name, "rb");
    if (!file) return NULL;
    u8* data = malloc(SIZE + 1);
    *size = (long)fread(data, 1, SIZE + 1, file);
    fclose(file);
    return data;
}
static void write_file(const char* name, const u8* data, size_t size)
{
    FILE* file = fopen(name, "wb");
    if (!file || fwrite(data, 1, size, file) != size || fclose(file)) exit(EXIT_FAILURE);
}
static bool file_matches_card(void)
{
    long size = 0;
    u8* data = load_file(path, &size);
    const bool same = data && size == SIZE && memcmp(data, m.card.data, SIZE) == 0;
    free(data);
    return same;
}
static void check_sums(const u8* data, u32 size, const u8* sums)
{
    u16 sum = 0, inverse = 0;
    for (u32 i = 0; i < size; i += 2) {
        const u16 word = (u16)(data[i] << 8 | data[i + 1]);
        sum = (u16)(sum + word);
        inverse = (u16)(inverse + (u16)~word);
    }
    CHECK(read_be16(sums) == (sum == 0xFFFF ? 0 : sum));
    CHECK(read_be16(sums + 2) == (inverse == 0xFFFF ? 0 : inverse));
}
static void sram_command(bool write, u32 offset, u8* data, u32 size)
{
    const u32 word = (write ? 0xA0000100u : 0x20000100u) + (offset << 6);
    const u8 command[4] = {(u8)(word >> 24), (u8)(word >> 16), (u8)(word >> 8), (u8)word};
    select_device(CLOCK);
    send(command, 4);
    transfer(data, size, write);
    deselect();
}
/* The SDK's CARDVerifyID: serial number, checksums and size. */
static void check_header(const u8* data)
{
    u8 sram[64];
    sram_command(false, 0, sram, 64);
    check_sums(data, 508, data + 508);
    CHECK(read_be16(data + 32) == 0);  /* device */
    CHECK(read_be16(data + 34) == 16); /* megabits */
    s64 random = (s64)((u64)read_be32(data + 12) << 32 | read_be32(data + 16));
    u8 sum = 0;
    for (int i = 0; i < 12; i++) {
        random = (s64)((u64)random * 1103515245u + 12345u) >> 16;
        CHECK(data[i] == (u8)(sram[20 + i] + random));
        random = ((s64)((u64)random * 1103515245u + 12345u) >> 16) & 0x7FFF;
        sum = (u8)(sum + sram[20 + i]);
    }
    CHECK(sram[0x3A] == (u8)~sum); /* CARDMount compares this one */
}

/* --- Tests -------------------------------------------------------------- */

static void test_clock_and_sram(void)
{
    u8 sram[64], word[4], again[64];
    start();
    exi_set_clock(&m, 0x12345678);
    m.cycles = 5ull * CPU_HZ;
    select_device(CLOCK);
    send((const u8[]){0x20, 0, 0, 0}, 4);
    transfer(word, 4, false);
    deselect();
    CHECK(read_be32(word) == 0x12345678 + 5);

    sram_command(false, 0, sram, 64);
    u16 sum = 0, inverse = 0;
    for (int i = 0x0C; i < 0x14; i += 2) {
        sum = (u16)(sum + read_be16(sram + i));
        inverse = (u16)(inverse + (u16)~read_be16(sram + i));
    }
    CHECK(read_be16(sram) == sum && read_be16(sram + 2) == inverse);
    CHECK(sram[0x13] & 4); /* stereo */
    CHECK(sram[0x3A] == 0xFF && sram[0x3B] == 0xFF);
    for (u8 i = 0; i < 44; i++) sram[20 + i] = i; /* OSSramEx, written by itself */
    sram_command(true, 20, sram + 20, 44);
    sram_command(false, 0, again, 64);
    CHECK(memcmp(sram, again, 64) == 0);

    /* Without a card the slot does not answer. */
    u8 id[4] = {1, 1, 1, 1};
    select_device(CARD);
    send((const u8[]){0, 0}, 2);
    transfer(id, 4, false);
    deselect();
    CHECK(read_be32(id) == 0 && !(get(0) & DOL_EXI_STATUS_EXT));
    exi_free(&m);
}

/* The sound mode and the other settings survive the end of the program. */
static void test_settings_file(void)
{
    u8 sram[64], again[64];
    remove(path);
    start();
    exi_keep_settings(&m, path);
    CHECK(!m.clock.changed);
    sram_command(false, 0, sram, 64);
    sram[0x13] &= (u8)~4; /* mono */
    u16 sum = 0, inverse = 0;
    for (int i = 0x0C; i < 0x14; i += 2) {
        sum = (u16)(sum + read_be16(sram + i));
        inverse = (u16)(inverse + (u16)~read_be16(sram + i));
    }
    write_be16(sram, sum);
    write_be16(sram + 2, inverse);
    sram_command(true, 0, sram, 64);
    exi_free(&m);

    start();
    exi_keep_settings(&m, path);
    sram_command(false, 0, again, 64);
    CHECK(memcmp(sram, again, 64) == 0);
    exi_free(&m);

    FILE* file = fopen(path, "r+b"); /* a damaged file is not used */
    CHECK(file && fseek(file, 0x13, SEEK_SET) == 0 && fputc(0xFF, file) == 0xFF && fclose(file) == 0);
    start();
    exi_keep_settings(&m, path);
    CHECK(m.clock.sram[0x13] == 0x2C);
    exi_free(&m);
    remove(path);
}

static void test_new_card(void)
{
    remove(path);
    start();
    if (!exi_insert_card(&m, path)) exit((puts("cannot create the card"), EXIT_FAILURE));
    CHECK(file_matches_card());
    CHECK(get(0) & DOL_EXI_STATUS_EXT);
    u8 id[4];
    select_device(CARD);
    send((const u8[]){0, 0}, 2);
    transfer(id, 4, false);
    deselect();
    CHECK(read_be32(id) == 0x10);
    CHECK(card_status() == 0x41);

    u8* system = malloc(5 * SECTOR); /* read the way the game does */
    for (u32 at = 0; at < 5 * SECTOR; at += 512) {
        read_segment(at);
        memcpy(system + at, m.cpu.ram + BUFFER, 512);
    }
    CHECK(memcmp(system, m.card.data, 5 * SECTOR) == 0);
    check_header(system);
    for (u32 i = 0; i < 2; i++) {
        const u8* directory = system + (1 + i) * SECTOR;
        const u8* blocks = system + (3 + i) * SECTOR;
        check_sums(directory, SECTOR - 4, directory + SECTOR - 4);
        check_sums(blocks + 4, SECTOR - 4, blocks);
        CHECK(directory[0] == 0xFF && read_be16(directory + SECTOR - 6) == i);
        CHECK(read_be16(blocks + 4) == i && read_be16(blocks + 6) == 251 && read_be16(blocks + 8) == 4);
        for (u32 k = 10; k < SECTOR; k++) CHECK(blocks[k] == 0);
    }
    free(system);
}

static void test_writes(void)
{
    static u8 expected[SIZE];
    const u32 sectors[] = {5 * SECTOR, 130 * SECTOR, SIZE - SECTOR};
    memcpy(expected, m.card.data, SIZE);
    enable_interrupts(true);
    for (u32 s = 0; s < 3; s++) {
        const u32 sector = sectors[s];
        for (int round = 0; round < 2; round++) { /* the second one over old data */
            CHECK(!(erase_sector(sector) & 0x18));
            memset(expected + sector, 0xFF, SECTOR);
            CHECK(memcmp(expected, m.card.data, SIZE) == 0);
            for (u32 at = 0; at < SECTOR; at += PAGE) {
                for (u32 i = 0; i < PAGE; i++) expected[sector + at + i] = (u8)rand();
                CHECK(!(program_page(sector + at, expected + sector + at) & 0x18));
            }
            CHECK(memcmp(expected, m.card.data, SIZE) == 0);
        }
        for (u32 at = 0; at < SECTOR; at += 512) {
            read_segment(sector + at);
            CHECK(memcmp(expected + sector + at, m.cpu.ram + BUFFER, 512) == 0);
        }
    }
    CHECK(file_matches_card()); /* on disk before the program ends */

    /* Unfinished commands and reads change nothing. */
    select_device(CARD);
    send((const u8[]){0xF1, 0}, 2);
    deselect();
    select_device(CARD);
    send((const u8[]){0xF2, 0, 0, 0, 0}, 5);
    deselect();
    select_device(CLOCK);
    send((const u8[]){0xF1, 0, 0, 0}, 4);
    deselect();
    CHECK(memcmp(expected, m.card.data, SIZE) == 0 && file_matches_card());

    enable_interrupts(false);
    select_device(CARD);
    send((const u8[]){0xF1, 1, 0}, 3);
    deselect();
    m.cycles += CPU_HZ / 1000;
    exi_update(&m);
    CHECK(!(get(0) & DOL_EXI_STATUS_EXIINT) && card_status() == 0x41);
    memset(expected + 0x20000, 0xFF, SECTOR);
    exi_free(&m);

    start();
    CHECK(exi_insert_card(&m, path));
    CHECK(memcmp(expected, m.card.data, SIZE) == 0);
    check_header(m.card.data);
    exi_free(&m);
}

/* A card that the game formatted at some other time, as from Dolphin. */
static void test_other_serial(void)
{
    long size;
    u8* data = load_file(path, &size);
    for (int i = 0; i < 20; i++) data[i] = (u8)(0x31 * i + 7);
    u16 sum = 0, inverse = 0;
    for (int i = 0; i < 508; i += 2) {
        sum = (u16)(sum + read_be16(data + i));
        inverse = (u16)(inverse + (u16)~read_be16(data + i));
    }
    write_be16(data + 508, sum);
    write_be16(data + 510, inverse);
    write_file(path, data, SIZE);
    start();
    CHECK(exi_insert_card(&m, path));
    check_header(m.card.data);
    exi_free(&m);
    long after;
    u8* again = load_file(path, &after);
    CHECK(after == SIZE && memcmp(data, again, SIZE) == 0); /* opening does not write */
    free(data);
    free(again);
}

static void expect_refused(const u8* data, long size)
{
    long after = -1;
    start();
    CHECK(!exi_insert_card(&m, path));
    exi_free(&m);
    u8* now = load_file(path, &after);
    CHECK(now && after == size && memcmp(now, data, (size_t)size) == 0);
    free(now);
}

static void test_bad_files(void)
{
    static u8 data[SIZE + 1];
    static const long sizes[] = {0, 1, 0x80000, SIZE - 1, SIZE + 1};
    for (u32 i = 0; i < sizeof data; i++) data[i] = (u8)rand();
    for (u32 i = 0; i < sizeof sizes / sizeof *sizes; i++) {
        write_file(path, data, (size_t)sizes[i]);
        expect_refused(data, sizes[i]);
    }
#if defined(__unix__) || defined(__APPLE__)
    if (geteuid() != 0) { /* root may write anything */
        write_file(path, data, SIZE);
        chmod(path, 0444);
        expect_refused(data, SIZE);
        chmod(path, 0644);
    }
    remove(path);
    start();
    CHECK(!exi_insert_card(&m, "no/such/folder/card.raw"));
    exi_free(&m);

    /* A full disk: no half-written new card, and errors for the game. */
    struct rlimit old, small;
    getrlimit(RLIMIT_FSIZE, &old);
    small = old;
    small.rlim_cur = SIZE / 2;
    signal(SIGXFSZ, SIG_IGN);
    setrlimit(RLIMIT_FSIZE, &small);
    start();
    CHECK(!exi_insert_card(&m, path));
    exi_free(&m);
    CHECK(access(path, F_OK) != 0);
    setrlimit(RLIMIT_FSIZE, &old);
    start();
    CHECK(exi_insert_card(&m, path));
    enable_interrupts(true);
    setrlimit(RLIMIT_FSIZE, &small);
    CHECK(program_page(SIZE - SECTOR, data) & 0x08);
    CHECK(erase_sector(SIZE - SECTOR) & 0x10);
    CHECK(program_page(SIZE - SECTOR, data) & 0x08);
    setrlimit(RLIMIT_FSIZE, &old);
    CHECK(!(program_page(5 * SECTOR, data) & 0x18)); /* there is room again */
    CHECK(file_matches_card());
    exi_free(&m);
#endif
    remove(path);
}

/* A second running game must not write to the same card. */
static void test_card_in_use(void)
{
    static Machine second;
    CHECK(exi_insert_card(&m, path));
    CHECK(!exi_insert_card(&second, path));
    exi_free(&second);
    exi_free(&m);
    CHECK(exi_insert_card(&m, path)); /* free again */
    exi_free(&m);
    remove(path);
}

int main(int argc, char** argv)
{
    if (argc > 1) path = argv[1];
    FILE* existing = fopen(path, "rb");
    if (existing) return fclose(existing), printf("%s exists already\n", path), EXIT_FAILURE;
    if (!cpu_init(&m.cpu)) return EXIT_FAILURE;
    test_clock_and_sram();
    test_settings_file();
    test_new_card();
    test_writes();
    test_other_serial();
    test_bad_files();
    test_card_in_use();
    CHECK(!m.stopped);
    printf(failures ? "%d checks failed\n" : "all checks passed\n", failures);
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
