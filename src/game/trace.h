#ifndef GAME_TRACE_H
#define GAME_TRACE_H

#include <stdio.h>

#include "core/cpu.h"

typedef struct TraceOptions {
    FILE* out;       /* entry trace, or NULL */
    bool unique;     /* log only the first entry of each function */
    u64 limit;       /* stop logging after this many lines */
} TraceOptions;

/* Called at every guest function entry; see tools/trace_entries.py. */
void game_trace_entry(CPUState* cpu, u32 address);
#define GAME_TRACE_ENTRY(cpu, address) game_trace_entry((cpu), (address))

#ifdef RECOMP_GENERATED_H /* the game's code includes this header after its own */
static f64 (*const game_f32_from_bits)(u32) = dolrecomp_f32_from_bits;
#define dolrecomp_f32_from_bits(bits) fast_f32_from_bits((bits), game_f32_from_bits)
#endif

bool trace_load_map(const char* path);
void trace_start(TraceOptions options);
const char* trace_name(u32 address); /* "" when unknown */
void trace_print_summary(FILE* out);

#endif
