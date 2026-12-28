/* Compares the inline helpers in src/game/fast_cpu.h with DolRecomp's own
 * functions on random and special values. */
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

#include "game/fast_cpu.h"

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
    cpu->cr = (u32)random_bits();
    cpu->exception = 0;
    /* Rounding to nearest, as the game leaves it; everything else varies. */
    cpu->fpscr = (u32)random_bits() & (random_bits() & 1 ? 0xFFFFFFFC : 0x060FF004);
    if (random_bits() & 1) ppc_fpscr_updated(cpu);
    else ppc_fpscr_control_updated(cpu); /* also sets the host's flush-to-zero mode */
    cpu->gqr[0] = random_bits() % 4 ? 0 : (u32)random_bits() & 0x3F073F07;
}

static bool same(const CPUState* a, const CPUState* b)
{
    return memcmp(a->fpr, b->fpr, sizeof a->fpr) == 0 && memcmp(a->ps1, b->ps1, sizeof a->ps1) == 0 &&
           a->fpscr == b->fpscr && a->cr == b->cr && a->exception == b->exception && a->pc == b->pc;
}

int main(int argc, char** argv)
{
    const unsigned long rounds = argc > 1 ? strtoul(argv[1], NULL, 0) : 2000000;
    static CPUState fast, slow;
    if (!cpu_init(&fast) || !cpu_init(&slow)) return EXIT_FAILURE;
    fast.msr = slow.msr = 0x2030;
    fast.hid2 = slow.hid2 = PPC_HID2_PSE | PPC_HID2_LSQE;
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
