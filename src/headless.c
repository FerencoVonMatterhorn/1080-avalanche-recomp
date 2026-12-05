#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>

#include "generated.h"
#include "generated_symbols.h"
#include "gxruntime/boot.h"
#include "gxruntime/headless_backend.h"

_Static_assert(DOLRECOMP_SYMBOL_SmokeEntry == DOLRECOMP_ENTRY_POINT,
               "SmokeEntry must match the DOL entry point");

static int run_guest(CPUState* cpu)
{
    const unsigned max_dispatches = 1024;
    for (unsigned count = 0; count < max_dispatches; ++count) {
        const u32 pc = cpu->pc;
        cpu->downcount = 256;
        if (!dolrecomp_call_original(cpu, pc)) {
            fprintf(stderr, "No translated block at 0x%08" PRIx32 "\n", pc);
            return EXIT_FAILURE;
        }
        if (cpu->exception) {
            fprintf(stderr, "Guest exception 0x%" PRIx32 " at 0x%08" PRIx32
                            " after dispatching 0x%08" PRIx32 "\n",
                    cpu->exception, cpu->pc, pc);
            return EXIT_FAILURE;
        }
        if (cpu->pc == 0) {
            printf("Guest returned on dispatch %u with r3 = %" PRIu32 "\n",
                   count + 1, cpu->gpr[3]);
            if (cpu->gpr[3] != 42) {
                fputs("Expected r3 = 42 on return\n", stderr);
                return EXIT_FAILURE;
            }
            return EXIT_SUCCESS;
        }
    }

    fprintf(stderr, "Dispatch limit reached at 0x%08" PRIx32 "\n", cpu->pc);
    return EXIT_FAILURE;
}

int main(void)
{
    CPUState cpu = {0};
    if (!cpu_init(&cpu)) {
        fputs("Could not initialize the guest CPU\n", stderr);
        return EXIT_FAILURE;
    }

    DolLayout layout;
    if (!dol_load_into_ram(&cpu, SMOKE_DOL_PATH, &layout)) {
        cpu_free(&cpu);
        return EXIT_FAILURE;
    }
    if (layout.entry_point != DOLRECOMP_ENTRY_POINT) {
        fputs("Test DOL entry point does not match the compiled entry point\n", stderr);
        cpu_free(&cpu);
        return EXIT_FAILURE;
    }

    DolHeadlessBackend backend;
    dol_headless_backend_init(&backend);
    dol_headless_backend_install(&backend);
    boot_setup_os_globals(&cpu, &layout);

    cpu.pc = DOLRECOMP_SYMBOL_SmokeEntry;
    cpu.lr = 0;
    printf("Guest entry SmokeEntry at 0x%08" PRIx32 "\n", cpu.pc);
    int result = run_guest(&cpu);

    dol_platform_reset();
    cpu_free(&cpu);
    return result;
}
