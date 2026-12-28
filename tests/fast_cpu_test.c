/* Compares the inline helpers in src/game/fast_cpu.h with DolRecomp's own
 * functions on random and special values. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cpu/cpu.h"

/* DolRecomp's functions, before fast_cpu.h gives their names to its own. */
static void slow_fadds(CPUState* c, u8 d, u8 a, u8 b) { ppc_fadds(c, d, a, b); }
static void slow_fsubs(CPUState* c, u8 d, u8 a, u8 b) { ppc_fsubs(c, d, a, b); }
static void slow_fmuls(CPUState* c, u8 d, u8 a, u8 b) { ppc_fmuls(c, d, a, b); }
static void slow_ps_add(CPUState* c, u8 d, u8 a, u8 b) { ppc_ps_add_op(c, d, a, b); }
static void slow_ps_sub(CPUState* c, u8 d, u8 a, u8 b) { ppc_ps_sub_op(c, d, a, b); }
static void slow_ps_mul(CPUState* c, u8 d, u8 a, u8 b) { ppc_ps_mul_op(c, d, a, b); }
static void slow_ps_madd(CPUState* c, u8 d, u8 a, u8 m, u8 b, bool s, bool n) { ppc_ps_madd_op(c, d, a, m, b, s, n); }
static void slow_fcmp(CPUState* c, u8 f, f64 a, f64 b, bool o) { ppc_fcmp(c, f, a, b, o); }
static bool slow_fma(CPUState* c, f64 a, f64 m, f64 b, bool one, bool s, bool n, f64* out) { return ppc_fma(c, a, m, b, one, s, n, out); }
static bool slow_load(CPUState* c, u8 d, u32 ea, bool w, u8 q) { return ppc_psq_load_inline(c, d, ea, w, q, false, 0x80003100); }
static bool slow_store(CPUState* c, u8 d, u32 ea, bool w, u8 q) { return ppc_psq_store_inline(c, d, ea, w, q, false, 0x80003100); }

static u64 slow_read(CPUState* c, u32 ea, int size)
{
    return size == 1 ? mem_read8(c, ea) : size == 2 ? mem_read16(c, ea) : size == 4 ? mem_read32(c, ea) : mem_read64(c, ea);
}
static void slow_write(CPUState* c, u32 ea, int size, u64 value)
{
    if (size == 1) mem_write8(c, ea, (u8)value);
    else if (size == 2) mem_write16(c, ea, (u16)value);
    else if (size == 4) mem_write32(c, ea, (u32)value);
    else mem_write64(c, ea, value);
}

#include "game/fast_cpu.h"

static u64 inline_read(CPUState* c, u32 ea, int size)
{
    return size == 1 ? mem_read8(c, ea) : size == 2 ? mem_read16(c, ea) : size == 4 ? mem_read32(c, ea) : mem_read64(c, ea);
}
static void inline_write(CPUState* c, u32 ea, int size, u64 value)
{
    if (size == 1) mem_write8(c, ea, (u8)value);
    else if (size == 2) mem_write16(c, ea, (u16)value);
    else if (size == 4) mem_write32(c, ea, (u32)value);
    else mem_write64(c, ea, value);
}

static u64 state = 88172645463325252u;
static u64 random_bits(void)
{
    state ^= state << 13;
    state ^= state >> 7;
    return state ^= state << 17;
}

static f64 random_value(void)
{
    static const u64 special[] = {
        0, 1, 0x000FFFFFFFFFFFFF, 0x0010000000000000, 0x7FF0000000000000, 0x7FF8000000000000,
        0x7FF0000000000001, 0x3FF0000000000000, 0x380FFFFFFFFFFFFF, 0x3810000000000000,
        0x380FFFFFF0000000, 0x36A0000000000000, 0x47EFFFFFE0000000, 0x47EFFFFFF0000000,
        0x47EFFFFFEFFFFFFF, 0x3FF0000010000000, 0x3FF0000008000000, 0x3FF0000018000000,
        0x7FEFFFFFFFFFFFFF, 0x3CA0000000000000, 0x3FF0000030000000, 0x380FFFFFFFFFFFFF,
        0x7FF0000000000000, 0x7FFFFFFFE0000000, 0x3FFFFFFFFFFFFFFF, 0x3FFFFFFFF8000000,
    };
    u64 bits = random_bits();
    f64 value;
    switch (random_bits() % 8) {
    case 0: bits = special[bits % (sizeof special / sizeof *special)] | (bits & 1ull << 63); break;
    case 1: break; /* anything */
    case 2: { /* a small number with few digits, for exact results and ties */
        value = (f64)(s32)(bits & 0xFFFF) / 64 - 300;
        return value;
    }
    case 3: /* near the smallest and largest singles */
        bits = (bits & 0x800FFFFFE0000000u) | (bits & 1 ? 0x3800000000000000u : 0x47E0000000000000u);
        break;
    default: { /* an ordinary single */
        const u32 single = (u32)(bits & 0x807FFFFF) | (u32)(100 + (bits >> 32) % 56) << 23;
        f32 result;
        memcpy(&result, &single, 4);
        return result;
    }
    }
    memcpy(&value, &bits, 8);
    return value;
}

static void random_cpu(CPUState* cpu)
{
    for (int i = 0; i < 4; i++) {
        cpu->fpr[i] = random_value();
        cpu->ps1[i] = random_value();
    }
    /* Close values, so that differences cancel and compares find equal numbers. */
    if (random_bits() % 4 == 0) {
        u64 bits;
        memcpy(&bits, &cpu->fpr[0], 8);
        bits ^= (random_bits() % 4) << (random_bits() % 2 ? 29 : 0);
        memcpy(&cpu->fpr[1], &bits, 8);
        cpu->ps1[1] = -cpu->ps1[0];
    }
    cpu->cr = (u32)random_bits();
    cpu->exception = 0;
    /* Mostly rounding to nearest, as the game leaves it; everything else varies. */
    cpu->fpscr = (u32)random_bits() & (random_bits() & 1 ? 0xFFFFFFFC : 0x060FF004);
    if (random_bits() % 16 == 0) cpu->fpscr |= (u32)random_bits() & 3;
    if (random_bits() & 1) ppc_fpscr_updated(cpu);
    else ppc_fpscr_control_updated(cpu); /* also sets the host's flush-to-zero mode */
    cpu->gqr[0] = random_bits() % 4 ? 0 : (u32)random_bits() & 0x3F073F07;
    cpu->hid2 = random_bits() % 16 ? PPC_HID2_PSE | PPC_HID2_LSQE : (u32)random_bits() & 0xA0000000;
    cpu->msr = 0x2030;
    cpu->pc = 0x80003100;
    cpu->dar = cpu->srr0 = cpu->srr1 = cpu->program_exception = 0;
}

/* What the game's code does for a single, written another way: exact for all but
 * signalling NaNs, which only move their bits. */
static f64 reference_f32(u32 bits)
{
    const u64 sign = (u64)(bits >> 31) << 63;
    const u32 exponent = bits >> 23 & 0xFF, fraction = bits & 0x7FFFFF;
    f64 value;
    if (exponent == 255) {
        const u64 wide = sign | 0x7FF0000000000000ull | (u64)fraction << 29;
        memcpy(&value, &wide, 8);
        return value;
    }
    value = exponent ? ldexp(fraction | 0x800000, (int)exponent - 150) : ldexp(fraction, -149);
    return sign ? -value : value;
}

/* Memory outside RAM: a small device that remembers what reached it. */
static struct { u32 address, size, calls; u64 value; } device;
static u64 device_read(CPUState* cpu, u32 ea, u8 size)
{
    (void)cpu;
    device.address = ea, device.size = size, device.calls++;
    return 0x4123456789ABCDEFull >> (64 - 8 * size);
}
static void device_write(CPUState* cpu, u32 ea, u64 value, u8 size)
{
    (void)cpu;
    device.address = ea, device.size = size, device.value = value, device.calls++;
}

static bool same(const CPUState* a, const CPUState* b)
{
    return memcmp(a->fpr, b->fpr, sizeof a->fpr) == 0 && memcmp(a->ps1, b->ps1, sizeof a->ps1) == 0 &&
           a->fpscr == b->fpscr && a->cr == b->cr && a->exception == b->exception && a->pc == b->pc &&
           a->msr == b->msr && a->dar == b->dar && a->srr0 == b->srr0 && a->srr1 == b->srr1 &&
           a->program_exception == b->program_exception && a->reserve_valid == b->reserve_valid;
}

/* Every size of load and store at the edges of both RAM windows, in the
 * device registers and in the locked cache. */
static bool check_memory(CPUState* fast, CPUState* slow)
{
    static const u32 bases[] = {
        0x80000000, 0x80001000, 0x81800000, 0xC0000000, 0xC0001000, 0xC1800000, 0x00000000, 0x00001000,
        0x01800000, 0x40000000, 0x41800000, 0x7FFFFFF8, 0xBFFFFFF8, 0xCC008000, 0xCC006C00, 0x8C008000,
        0xE0000000, 0xA0000000, 0xE0001000, 0xFFFFFFF8, 0x90000000, 0xD0000000,
    };
    for (size_t i = 0; i < sizeof bases / sizeof *bases; i++) {
        for (int step = -9; step <= 9; step++) {
            const u32 ea = bases[i] + (u32)step;
            for (int kind = 0; kind < 16; kind++) {
                const bool reserved = kind & 8;
                u64 results[2] = {0}, value = random_bits();
                u32 seen[2][3];
                bool still_reserved[2];
                for (u32 k = 0; k < GC_MAIN_RAM_SIZE; k = k == 0x1040 ? GC_MAIN_RAM_SIZE - 0x40 : k + 1)
                    fast->ram[k] = slow->ram[k] = (u8)(k * 37 + kind);
                for (int side = 0; side < 2; side++) {
                    CPUState* const cpu = side ? slow : fast;
                    cpu->reserve_valid = reserved;
                    cpu->reserve_addr = 0x80001000;
                    memset(&device, 0, sizeof device);
                    if (kind & 4) (side ? slow_write : inline_write)(cpu, ea, 1 << (kind & 3), value);
                    else results[side] = (side ? slow_read : inline_read)(cpu, ea, 1 << (kind & 3));
                    seen[side][0] = device.address, seen[side][1] = device.size, seen[side][2] = device.calls;
                    results[side] ^= device.value;
                    still_reserved[side] = cpu->reserve_valid;
                }
                if (results[0] != results[1] || memcmp(seen[0], seen[1], sizeof seen[0]) != 0 ||
                    still_reserved[0] != still_reserved[1] || memcmp(fast->ram, slow->ram, 0x1040) != 0 ||
                    memcmp(fast->ram + GC_MAIN_RAM_SIZE - 0x40, slow->ram + GC_MAIN_RAM_SIZE - 0x40, 0x40) != 0) {
                    printf("memory access %d at %08X differs\n", kind, ea);
                    return false;
                }
            }
        }
    }
    fast->reserve_valid = slow->reserve_valid = false;
    return true;
}

/* Loading singles: all exponents and signs, with a spread of fractions. */
static bool check_single_loads(void)
{
    for (u32 high = 0; high < 0x10000; high++) {
        const u32 bits = high << 16 | (random_bits() & 1 ? 0 : (u32)random_bits() & 0xFFFF);
        if (fast_f64_bits(fast_f32_from_bits(bits, reference_f32)) != fast_f64_bits(reference_f32(bits))) {
            printf("single %08X loads differently\n", bits);
            return false;
        }
    }
    return true;
}

int main(int argc, char** argv)
{
    const unsigned long rounds = argc > 1 ? strtoul(argv[1], NULL, 0) : 2000000;
    static CPUState fast, slow;
    if (!cpu_init(&fast) || !cpu_init(&slow)) return EXIT_FAILURE;
    fast.external_read = slow.external_read = device_read;
    fast.external_write = slow.external_write = device_write;
    if (!check_memory(&fast, &slow) || !check_single_loads()) return EXIT_FAILURE;
    for (unsigned long i = 0; i < rounds; i++) {
        u8* const ram = slow.ram;
        random_cpu(&fast);
        slow = fast;
        slow.ram = ram;
        const u8 a = random_bits() & 3, b = random_bits() & 3, c = random_bits() & 3, d = random_bits() & 3;
        const bool subtract = random_bits() & 1, negative = random_bits() & 1, flag = random_bits() & 1;
        const u32 offset = 0x100 + (u32)(random_bits() % 64), ea = (flag ? 0x80000000 : 0xC0000000) + offset;
        const int operation = (int)(random_bits() % 12);
        f64 x = 0, y = 0;
        bool done_x = true, done_y = true;
        switch (operation) {
        case 0: ppc_fadds(&fast, d, a, b); slow_fadds(&slow, d, a, b); break;
        case 1: ppc_fsubs(&fast, d, a, b); slow_fsubs(&slow, d, a, b); break;
        case 2: ppc_fmuls(&fast, d, a, c); slow_fmuls(&slow, d, a, c); break;
        case 3: ppc_ps_add_op(&fast, d, a, b); slow_ps_add(&slow, d, a, b); break;
        case 4: ppc_ps_sub_op(&fast, d, a, b); slow_ps_sub(&slow, d, a, b); break;
        case 5: ppc_ps_mul_op(&fast, d, a, c); slow_ps_mul(&slow, d, a, c); break;
        case 6:
            ppc_ps_madd_op(&fast, d, a, c, b, subtract, negative);
            slow_ps_madd(&slow, d, a, c, b, subtract, negative);
            break;
        case 7:
            ppc_fcmp(&fast, b, fast.fpr[a], fast.fpr[c], flag);
            slow_fcmp(&slow, b, slow.fpr[a], slow.fpr[c], flag);
            break;
        case 8:
        case 9:
            done_x = ppc_fma(&fast, fast.fpr[a], fast.fpr[c], fast.fpr[b], operation == 8, subtract, negative, &x);
            done_y = slow_fma(&slow, slow.fpr[a], slow.fpr[c], slow.fpr[b], operation == 8, subtract, negative, &y);
            break;
        case 10:
            for (u32 k = 0; k < 8; k++) fast.ram[offset + k] = slow.ram[offset + k] = (u8)random_bits();
            done_x = ppc_psq_load_inline(&fast, d, ea, subtract, 0, false, 0x80003100);
            done_y = slow_load(&slow, d, ea, subtract, 0);
            break;
        default:
            done_x = ppc_psq_store_inline(&fast, d, ea, subtract, 0, false, 0x80003100);
            done_y = slow_store(&slow, d, ea, subtract, 0);
        }
        if (!same(&fast, &slow) || done_x != done_y || memcmp(&x, &y, 8) != 0 ||
            memcmp(fast.ram + 0x100, slow.ram + 0x100, 80) != 0) {
            printf("operation %d differs in round %lu\n", operation, i);
            printf("  d %u a %u b %u c %u subtract %d negative %d gqr %08X\n", d, a, b, c, subtract, negative, slow.gqr[0]);
            printf("  fast %a %a fpscr %08X out %a %d\n", fast.fpr[d], fast.ps1[d], fast.fpscr, x, done_x);
            printf("  slow %a %a fpscr %08X out %a %d\n", slow.fpr[d], slow.ps1[d], slow.fpscr, y, done_y);
            return EXIT_FAILURE;
        }
    }
    printf("%lu rounds, no differences\n", rounds);
    return EXIT_SUCCESS;
}
