/* Expand an uncompressed (compression type 0) GameCube RVZ to a plain ISO.
 *
 * Format reference: Dolphin's docs/WiaAndRvz.md. Compressed RVZ files, WIA
 * files and Wii discs are rejected; use dolphin-tool for those.
 */
#define _FILE_OFFSET_BITS 64
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { K = 521, J = 32, SEED_WORDS = 17, SECTOR = 0x8000, DISC_SIZE = 1459978240 };

/* The output while it is incomplete; die() removes it. */
static FILE* partial;
static const char* partial_name;

static uint32_t be32(const uint8_t* p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static uint64_t be64(const uint8_t* p) { return (uint64_t)be32(p) << 32 | be32(p + 4); }

static void die(const char* message)
{
    fprintf(stderr, "rvz_to_iso: %s\n", message);
    if (partial) {
        fclose(partial);
        remove(partial_name);
    }
    exit(EXIT_FAILURE);
}

static void read_at(FILE* f, uint64_t offset, void* out, size_t size)
{
    if (fseeko(f, (off_t)offset, SEEK_SET) || fread(out, 1, size, f) != size)
        die("the RVZ file is truncated or damaged");
}

static void* allocate(size_t size)
{
    void* p = malloc(size ? size : 1);
    if (!p) die("out of memory");
    return p;
}

static void lfg_forward(uint32_t* b)
{
    for (int i = 0; i < J; ++i) b[i] ^= b[i + K - J];
    for (int i = J; i < K; ++i) b[i] ^= b[i - J];
}

/* Nintendo's disc padding generator. position is the offset within a sector. */
static void write_junk(const uint8_t* seed, size_t position, uint8_t* out, size_t size)
{
    uint32_t b[K];
    for (int i = 0; i < SEED_WORDS; ++i) b[i] = be32(seed + i * 4);
    for (int i = SEED_WORDS; i < K; ++i)
        b[i] = b[i - 17] << 23 ^ b[i - 16] >> 9 ^ b[i - 1];
    for (int i = 0; i < K; ++i)
        b[i] = (b[i] & 0xFF00FFFFu) | (b[i] >> 2 & 0x00FF0000u);
    for (int i = 0; i < 4; ++i) lfg_forward(b);
    for (; position >= K * 4; position -= K * 4) lfg_forward(b);
    for (size_t i = 0; i < size; ++i) {
        if (position == K * 4) {
            lfg_forward(b);
            position = 0;
        }
        out[i] = (uint8_t)(b[position / 4] >> (24 - 8 * (position % 4)));
        ++position;
    }
}

static void unpack(const uint8_t* in, size_t in_size, uint64_t disc_offset,
                   uint8_t* out, size_t out_size)
{
    size_t r = 0, w = 0;
    while (w < out_size) {
        if (in_size - r < 4) die("truncated packed group");
        const uint32_t word = be32(in + r);
        const size_t size = word & 0x7FFFFFFFu;
        r += 4;
        if (size > out_size - w) die("packed run is too long");
        const size_t need = word >> 31 ? SEED_WORDS * 4 : size;
        if (in_size - r < need) die("truncated packed run");
        if (word >> 31)
            write_junk(in + r, (size_t)((disc_offset + w) % SECTOR), out + w, size);
        else
            memcpy(out + w, in + r, size);
        r += need;
        w += size;
    }
    if (r != in_size) die("unexpected data after packed group");
}

int main(int argc, char** argv)
{
    if (argc != 3) die("usage: rvz_to_iso INPUT.rvz OUTPUT.iso");
    FILE* in = fopen(argv[1], "rb");
    if (!in) die(strerror(errno));

    uint8_t h[0x48], d[0xDC];
    read_at(in, 0, h, sizeof h);
    if (memcmp(h, "RVZ\1", 4) || be32(h + 12) < 0xD5) die("not a supported RVZ file");
    read_at(in, 0x48, d, sizeof d);
    if (be32(d) != 1 || be32(d + 0x90)) die("not a GameCube disc");
    if (be32(d + 4)) die("compressed RVZ; use dolphin-tool");
    const uint64_t iso_size = be64(h + 0x24);
    const uint32_t chunk = be32(d + 12);
    const uint32_t raw_count = be32(d + 0xB4), group_count = be32(d + 0xC4);
    if (iso_size < 0x80 || iso_size > DISC_SIZE) die("not the size of a GameCube disc");
    if (!chunk || chunk % SECTOR || raw_count != 1) die("unexpected layout");
    if (be32(d + 0xC0) != 24 || be32(d + 0xD0) != (uint64_t)group_count * 12)
        die("unexpected table size");

    uint8_t raw[24];
    read_at(in, be64(d + 0xB8), raw, sizeof raw);
    if (be64(raw) != 0x80 || be64(raw) + be64(raw + 8) != iso_size || be32(raw + 16) ||
        be32(raw + 20) != group_count || (iso_size + chunk - 1) / chunk != group_count)
        die("raw data does not cover the whole disc");

    uint8_t* groups = allocate((size_t)group_count * 12);
    read_at(in, be64(d + 0xC8), groups, (size_t)group_count * 12);

    FILE* out = fopen(argv[2], "wbx"); /* never overwrite */
    if (!out) die(strerror(errno));
    partial = out;
    partial_name = argv[2];
    uint8_t* buffer = allocate(chunk);
    uint32_t zero = 0, plain = 0, packed = 0;
    for (uint32_t i = 0; i < group_count; ++i) {
        const uint64_t offset = (uint64_t)i * chunk;
        const size_t want = iso_size - offset < chunk ? (size_t)(iso_size - offset) : chunk;
        const uint8_t* g = groups + (size_t)i * 12;
        const uint32_t size = be32(g + 4), packed_size = be32(g + 8);
        if (size >> 31) die("compressed group in an uncompressed RVZ");
        if (!size) {
            memset(buffer, 0, want);
            ++zero;
        } else {
            uint8_t* data = allocate(size);
            read_at(in, (uint64_t)be32(g) * 4, data, size);
            if (packed_size) {
                if (packed_size > size) die("packed size is larger than its group");
                unpack(data, packed_size, offset, buffer, want);
                ++packed;
            } else {
                if (size < want) die("short group");
                memcpy(buffer, data, want);
                ++plain;
            }
            free(data);
        }
        if (!i) memcpy(buffer, d + 0x10, 0x80);
        if (fwrite(buffer, 1, want, out) != want) die("write failed");
    }
    if (fflush(out)) die("write failed");
    partial = NULL;
    if (fclose(out)) {
        remove(argv[2]);
        die("write failed");
    }
    printf("%u groups: %u plain, %u packed, %u zero\n", group_count, plain, packed, zero);
    free(buffer);
    free(groups);
    fclose(in);
    return 0;
}
