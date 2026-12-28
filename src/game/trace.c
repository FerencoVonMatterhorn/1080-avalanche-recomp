#include "game/trace.h"

#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

#include "game/gtee01.h"
#include "game/machine.h"
#include "game/wide.h"

enum { RECENT = 32, SLOTS = (GTEE01_TEXT_END - GTEE01_TEXT_START) / 4 };

typedef struct Entry {
    u64 cycle;
    u32 address, lr, r1, r3;
} Entry;

static char* names[SLOTS];
static u8 seen[SLOTS];
static Entry recent[RECENT];
static u64 entry_count, unique_count, logged;
static TraceOptions options;

static u32 slot(u32 address) { return (address - GTEE01_TEXT_START) / 4; }

const char* trace_name(u32 address)
{
    if (address < GTEE01_TEXT_START || address >= GTEE01_TEXT_END) return "";
    return names[slot(address)] ? names[slot(address)] : "";
}

bool trace_load_map(const char* path)
{
    FILE* file = fopen(path, "r");
    if (!file) return false;
    char line[256], name[128];
    u32 address, size;
    while (fgets(line, sizeof line, file)) {
        if (sscanf(line, "%" SCNx32 " %" SCNx32 " %127s", &address, &size, name) == 3 &&
            address >= GTEE01_TEXT_START && address < GTEE01_TEXT_END)
            names[slot(address)] = strdup(name);
    }
    fclose(file);
    return true;
}

void trace_start(TraceOptions new_options) { options = new_options; }

static void print_entry(FILE* out, const Entry* e)
{
    fprintf(out, "%12" PRIu64 "  %08" PRIX32 "  lr=%08" PRIX32 " r1=%08" PRIX32
                 " r3=%08" PRIX32 "  %s\n",
            e->cycle, e->address, e->lr, e->r1, e->r3, trace_name(e->address));
}

static int guest_char(CPUState* cpu, u32 address)
{
    const u32 offset = address - GC_RAM_BASE;
    return offset < cpu->ram_size ? cpu->ram[offset] : 0;
}

/* Echo the game's own OSReport text. Reads guest state but never changes it. */
static void echo_report(CPUState* cpu)
{
    unsigned gpr = 4, fpr = 1;
    fputs("[OSReport] ", stdout);
    for (u32 p = cpu->gpr[3], n = 0; n < 1024; ++p, ++n) {
        int c = guest_char(cpu, p);
        if (!c) break;
        if (c != '%') {
            putchar(c);
            continue;
        }
        char spec[32] = "%";
        size_t length = 1;
        do {
            c = guest_char(cpu, ++p);
            if (c != 'l' && c != 'h' && length < sizeof spec - 2) spec[length++] = (char)c;
        } while (c && !strchr("diuxXcsfgep%", c));
        if (c == '%') {
            putchar('%');
        } else if (c && strchr("fge", c)) {
            printf(spec, fpr <= 8 ? cpu->fpr[fpr++] : 0.0);
        } else if (c) {
            /* Arguments past r10 are on the caller's stack. */
            const u32 value = gpr <= 10 ? cpu->gpr[gpr]
                                        : mem_read32(cpu, cpu->gpr[1] + 8 + (gpr - 11) * 4);
            ++gpr;
            if (c == 's') {
                char text[256];
                size_t i = 0;
                while (i < sizeof text - 1 && (text[i] = (char)guest_char(cpu, value + (u32)i)))
                    ++i;
                text[i] = 0;
                printf(spec, text);
            } else {
                if (c == 'p') spec[length - 1] = 'x';
                printf(spec, value);
            }
        }
    }
    fflush(stdout);
}

void game_trace_entry(CPUState* cpu, u32 address)
{
    Machine* m = cpu->external_user_data;
    if (m->stopped) return;
    Entry* entry = &recent[entry_count++ % RECENT];
    *entry = (Entry){m->cycles + (u64)(m->slice - cpu->downcount), address, cpu->lr, cpu->gpr[1], cpu->gpr[3]};
    const bool first = !seen[slot(address)];
    if (first) {
        seen[slot(address)] = 1;
        ++unique_count;
    }
    if (options.out && logged < options.limit && (first || !options.unique)) {
        ++logged;
        print_entry(options.out, entry);
    }
    if (m->wide.on) wide_entry(m, address);
    if (address == GTEE01_OS_REPORT) echo_report(cpu);
    if (address == GTEE01_HALT) machine_stop(m, cpu->lr, "the game stopped itself after a fatal error");
}

void trace_print_summary(FILE* out)
{
    fprintf(out, "%" PRIu64 " function entries, %" PRIu64 " distinct functions. Most recent:\n",
            entry_count, unique_count);
    const u64 first = entry_count > RECENT ? entry_count - RECENT : 0;
    for (u64 i = first; i < entry_count; ++i) print_entry(out, &recent[i % RECENT]);
}
