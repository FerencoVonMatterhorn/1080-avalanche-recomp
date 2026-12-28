/* Inline versions of the CPU helpers that the game's code uses the most. Each
 * handles the usual case and leaves everything else to DolRecomp's function,
 * so the results are the same. */
#ifndef GAME_FAST_CPU_H
#define GAME_FAST_CPU_H

#include <math.h>
#include <string.h>

#include "common/types.h"
#include "cpu/cpu.h"

#define FAST static inline __attribute__((always_inline))

/* The offset in RAM for both RAM windows; anything else ends up out of range. */
FAST u32 fast_ram_offset(u32 ea)
{
    return (ea & ~0x40000000u) - GC_RAM_BASE;
}
#define FAST_IN_RAM(offset, size) __builtin_expect((offset) <= GC_MAIN_RAM_SIZE - (size), 1)

#define FAST_READ(bits, bytes)                                                \
    FAST u##bits fast_read##bits(CPUState* cpu, u32 ea)                       \
    {                                                                         \
        const u32 offset = fast_ram_offset(ea);                               \
        if (!FAST_IN_RAM(offset, bytes)) return mem_read##bits(cpu, ea);      \
        u##bits value;                                                        \
        memcpy(&value, cpu->ram + offset, bytes);                             \
        return FAST_SWAP##bits(value);                                        \
    }
/* A valid reservation (lwarx) has to be checked on each write. */
#define FAST_WRITE(bits, bytes)                                               \
    FAST void fast_write##bits(CPUState* cpu, u32 ea, u##bits value)          \
    {                                                                         \
        const u32 offset = fast_ram_offset(ea);                               \
        if (!FAST_IN_RAM(offset, bytes) || cpu->reserve_valid) {              \
            mem_write##bits(cpu, ea, value);                                  \
            return;                                                           \
        }                                                                     \
        value = FAST_SWAP##bits(value);                                       \
        memcpy(cpu->ram + offset, &value, bytes);                             \
    }
#define FAST_SWAP8(value) (value)
#define FAST_SWAP16(value) __builtin_bswap16(value)
#define FAST_SWAP32(value) __builtin_bswap32(value)
#define FAST_SWAP64(value) __builtin_bswap64(value)
FAST_READ(8, 1)
FAST_READ(16, 2)
FAST_READ(32, 4)
FAST_READ(64, 8)
FAST_WRITE(8, 1)
FAST_WRITE(16, 2)
FAST_WRITE(32, 4)
FAST_WRITE(64, 8)

#define mem_read8 fast_read8
#define mem_read16 fast_read16
#define mem_read32 fast_read32
#define mem_read64 fast_read64
#define mem_write8 fast_write8
#define mem_write16 fast_write16
#define mem_write32 fast_write32
#define mem_write64 fast_write64

/* Paired single loads and stores of plain floats from and to RAM. */
#define FAST_PSQ_ENABLED (PPC_HID2_PSE | PPC_HID2_LSQE)

FAST bool fast_float_is_normal(u32 bits)
{
    const u32 exponent = bits >> 23 & 0xFF;
    return (exponent != 0 && exponent != 255) || !(bits << 1);
}

FAST bool fast_psq_load(CPUState* cpu, u8 d, u32 ea, bool w, u8 gqr, bool indexed, u32 cia)
{
    const u32 offset = fast_ram_offset(ea);
    if (__builtin_expect((cpu->hid2 & FAST_PSQ_ENABLED) == FAST_PSQ_ENABLED &&
                         !(cpu->gqr[gqr & 7] & 0x00070000u) && !(ea & 3), 1) &&
        FAST_IN_RAM(offset, 8)) {
        u32 bits[2];
        memcpy(bits, cpu->ram + offset, 8);
        bits[0] = __builtin_bswap32(bits[0]);
        bits[1] = __builtin_bswap32(bits[1]);
        if (fast_float_is_normal(bits[0]) && (w || fast_float_is_normal(bits[1]))) {
            f32 values[2];
            memcpy(values, bits, 8);
            cpu->fpr[d] = values[0];
            cpu->ps1[d] = w ? 1.0 : values[1];
            return true;
        }
    }
    return ppc_psq_load(cpu, d, ea, w, gqr, indexed, cia);
}

FAST bool fast_psq_store(CPUState* cpu, u8 s, u32 ea, bool w, u8 gqr, bool indexed, u32 cia)
{
    const u32 offset = fast_ram_offset(ea);
    if (__builtin_expect((cpu->hid2 & FAST_PSQ_ENABLED) == FAST_PSQ_ENABLED &&
                         !(cpu->gqr[gqr & 7] & 7u) && !(ea & 3) && !cpu->reserve_valid, 1) &&
        FAST_IN_RAM(offset, 8)) {
        const f32 values[2] = {(f32)cpu->fpr[s], w ? 0.0f : (f32)cpu->ps1[s]};
        u32 bits[2];
        memcpy(bits, values, 8);
        if (fast_float_is_normal(bits[0]) && fast_float_is_normal(bits[1])) {
            bits[0] = __builtin_bswap32(bits[0]);
            bits[1] = __builtin_bswap32(bits[1]);
            memcpy(cpu->ram + offset, bits, w ? 4 : 8);
            return true;
        }
    }
    return ppc_psq_store(cpu, s, ea, w, gqr, indexed, cia);
}

#define ppc_psq_load_inline fast_psq_load
#define ppc_psq_store_inline fast_psq_store

#endif
