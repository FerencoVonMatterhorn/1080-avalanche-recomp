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

/* trace.h puts this in place of dolrecomp_f32_from_bits, which it is given. */
FAST f64 fast_f32_from_bits(u32 bits, f64 (*other)(u32))
{
    if (!fast_float_is_normal(bits)) return other(bits);
    f32 value;
    memcpy(&value, &bits, 4);
    return value;
}

/* Arithmetic. The fast paths take results that are ordinary numbers. */
enum {
    FAST_FPSCR_INEXACT_SEEN = 0x02000000, /* XX */
    FAST_FPSCR_ROUNDED = 0x00060000,      /* FR and FI */
    FAST_FPSCR_FR = 0x00040000,
    FAST_FPSCR_FI = 0x00020000,
    FAST_FPSCR_CLASS = 0x0001F000,
};

FAST u64 fast_f64_bits(f64 value)
{
    u64 bits;
    memcpy(&bits, &value, 8);
    return bits;
}

/* Rounds to a normal single without NaN, infinity, zero or denormals. */
FAST bool fast_round(f64 exact, f32* rounded)
{
    *rounded = (f32)exact;
    return fabs(exact) >= 0x1p-126 && fabsf(*rounded) <= 0x1.fffffep127f;
}

FAST u32 fast_class(f32 value) { return value < 0 ? 0x8000u : 0x4000u; }

/* What multiplications do to their second factor. */
FAST bool fast_25_bit(f64 value, f64* rounded)
{
    u64 bits = fast_f64_bits(value);
    if (!(bits & 0x7FF0000000000000ull)) return false;
    bits = (bits & 0xFFFFFFFFF8000000ull) + (bits & 0x8000000u);
    memcpy(rounded, &bits, 8);
    return true;
}

FAST bool fast_single(CPUState* cpu, u8 d, f64 exact)
{
    f32 rounded;
    if (!fast_round(exact, &rounded)) return false;
    u32 fpscr = (cpu->fpscr & ~(u32)(FAST_FPSCR_CLASS | FAST_FPSCR_ROUNDED)) | fast_class(rounded);
    if ((f64)rounded != exact) {
        if (!(fpscr & FAST_FPSCR_INEXACT_SEEN)) return false;
        fpscr |= FAST_FPSCR_FI;
        if (fabs((f64)rounded) > fabs(exact)) fpscr |= FAST_FPSCR_FR;
    }
    cpu->fpscr = fpscr;
    cpu->fpr[d] = cpu->ps1[d] = rounded;
    return true;
}

FAST void fast_fadds(CPUState* cpu, u8 d, u8 a, u8 b)
{
    if (!fast_single(cpu, d, cpu->fpr[a] + cpu->fpr[b])) ppc_fadds(cpu, d, a, b);
}
FAST void fast_fsubs(CPUState* cpu, u8 d, u8 a, u8 b)
{
    if (!fast_single(cpu, d, cpu->fpr[a] - cpu->fpr[b])) ppc_fsubs(cpu, d, a, b);
}
FAST void fast_fmuls(CPUState* cpu, u8 d, u8 a, u8 c)
{
    f64 factor;
    if (!fast_25_bit(cpu->fpr[c], &factor) || !fast_single(cpu, d, cpu->fpr[a] * factor))
        ppc_fmuls(cpu, d, a, c);
}

FAST void fast_fcmp(CPUState* cpu, u8 crfd, f64 a, f64 b, bool ordered)
{
    if (__builtin_isunordered(a, b)) {
        ppc_fcmp(cpu, crfd, a, b, ordered);
        return;
    }
    const u32 result = a < b ? 8 : a > b ? 4 : 2, shift = 4 * (7 - crfd);
    cpu->fpscr = (cpu->fpscr & ~0xF000u) | result << 12;
    cpu->cr = (cpu->cr & ~(0xFu << shift)) | result << shift;
}

/* a * c + addend as a single, before the last rounding. Results halfway between
 * two singles need DolRecomp's correction. */
FAST bool fast_multiply_add(f64 a, f64 c, f64 addend, f64* result)
{
    f64 factor;
    if (!fast_25_bit(c, &factor)) return false;
    *result = __builtin_fma(a, factor, addend);
    return (fast_f64_bits(*result) & 0x1FFFFFFFu) != 0x10000000u;
}

FAST bool fast_fma(CPUState* cpu, f64 a, f64 c, f64 b, bool single, bool subtract, bool negative,
                   f64* output)
{
    f64 exact;
    f32 rounded;
    if (!single || !fast_multiply_add(a, c, subtract ? -b : b, &exact) || !fast_round(exact, &rounded))
        return ppc_fma(cpu, a, c, b, single, subtract, negative, output);
    if (negative) rounded = -rounded;
    cpu->fpscr = (cpu->fpscr & ~(u32)FAST_FPSCR_CLASS) | fast_class(rounded);
    *output = rounded;
    return true;
}

FAST bool fast_pair(CPUState* cpu, u8 d, f64 exact0, f64 exact1, bool negative)
{
    f32 rounded0, rounded1;
    if (!fast_round(exact0, &rounded0) || !fast_round(exact1, &rounded1)) return false;
    cpu->fpr[d] = negative ? -rounded0 : rounded0;
    cpu->ps1[d] = negative ? -rounded1 : rounded1;
    cpu->fpscr = (cpu->fpscr & ~(u32)FAST_FPSCR_CLASS) | fast_class(negative ? -rounded0 : rounded0);
    return true;
}

FAST void fast_ps_add(CPUState* cpu, u8 d, u8 a, u8 b)
{
    if (!fast_pair(cpu, d, cpu->fpr[a] + cpu->fpr[b], cpu->ps1[a] + cpu->ps1[b], false))
        ppc_ps_add_op(cpu, d, a, b);
}
FAST void fast_ps_sub(CPUState* cpu, u8 d, u8 a, u8 b)
{
    if (!fast_pair(cpu, d, cpu->fpr[a] - cpu->fpr[b], cpu->ps1[a] - cpu->ps1[b], false))
        ppc_ps_sub_op(cpu, d, a, b);
}
FAST void fast_ps_mul(CPUState* cpu, u8 d, u8 a, u8 c)
{
    f64 factor0, factor1;
    if (!fast_25_bit(cpu->fpr[c], &factor0) || !fast_25_bit(cpu->ps1[c], &factor1) ||
        !fast_pair(cpu, d, cpu->fpr[a] * factor0, cpu->ps1[a] * factor1, false))
        ppc_ps_mul_op(cpu, d, a, c);
}
FAST void fast_ps_madd(CPUState* cpu, u8 d, u8 a, u8 c, u8 b, bool subtract, bool negative)
{
    f64 exact0, exact1;
    if (!fast_multiply_add(cpu->fpr[a], cpu->fpr[c], subtract ? -cpu->fpr[b] : cpu->fpr[b], &exact0) ||
        !fast_multiply_add(cpu->ps1[a], cpu->ps1[c], subtract ? -cpu->ps1[b] : cpu->ps1[b], &exact1) ||
        !fast_pair(cpu, d, exact0, exact1, negative))
        ppc_ps_madd_op(cpu, d, a, c, b, subtract, negative);
}

#define ppc_fadds fast_fadds
#define ppc_fsubs fast_fsubs
#define ppc_fmuls fast_fmuls
#define ppc_fcmp fast_fcmp
#define ppc_fma fast_fma
#define ppc_ps_add_op fast_ps_add
#define ppc_ps_sub_op fast_ps_sub
#define ppc_ps_mul_op fast_ps_mul
#define ppc_ps_madd_op fast_ps_madd

#define ppc_psq_load_inline fast_psq_load
#define ppc_psq_store_inline fast_psq_store

#endif
