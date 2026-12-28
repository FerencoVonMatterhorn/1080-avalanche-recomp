#define _FILE_OFFSET_BITS 64
#include "game/disc.h"

#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

#include "game/machine.h"

enum { BI2_OFFSET = 0x440, BI2_SIZE = 0x2000, MEM1_END = 0x01800000 };

static bool read_disc(Machine* m, u64 disc_offset, u32 ram_offset, u32 size)
{
    if (ram_offset > m->cpu.ram_size || size > m->cpu.ram_size - ram_offset) return false;
    return fseeko(m->disc, (off_t)disc_offset, SEEK_SET) == 0 &&
           fread(m->cpu.ram + ram_offset, 1, size, m->disc) == size;
}

static DolDiCommandResult execute(void* user, DolDiCommand* command)
{
    Machine* m = user;
    const u32 opcode = command->command[0] >> 24;
    const char* log = getenv("GAME_LOG_DISC");
    if (log)
        fprintf(stderr, "[disc] %08" PRIX32 " %08" PRIX32 " %08" PRIX32 " dma %08" PRIX32 "+%" PRIX32 "\n",
                command->command[0], command->command[1], command->command[2],
                command->dma_address, command->dma_length);
    switch (opcode) {
    case 0x12: /* drive info; startup only reads the device code */
        if (!command->dma || command->dma_length != 0x20 ||
            command->dma_address > m->cpu.ram_size - 0x20)
            return DOL_DI_COMMAND_ERROR;
        machine_stub(m, "DVD: drive info is reported as all zero");
        memset(m->cpu.ram + command->dma_address, 0, 0x20);
        return DOL_DI_COMMAND_COMPLETE;
    case 0xA8: /* read sectors, or the disc ID when the low byte is 0x40 */
        if (!command->dma ||
            !read_disc(m, (u64)command->command[1] << 2, command->dma_address, command->dma_length)) {
            machine_stop(m, m->cpu.pc, "disc read failed at 0x%" PRIX64 "+0x%" PRIX32,
                         (u64)command->command[1] << 2, command->dma_length);
            return DOL_DI_COMMAND_ERROR;
        }
        return DOL_DI_COMMAND_COMPLETE;
    case 0xAB: /* seek */
        return DOL_DI_COMMAND_COMPLETE;
    case 0xE0: /* last error: none */
        *command->immediate_data = 0;
        return DOL_DI_COMMAND_COMPLETE;
    case 0xE4: /* audio streaming buffer setup */
        machine_stub(m, "DVD: audio streaming setup is accepted and ignored");
        return DOL_DI_COMMAND_COMPLETE;
    default:
        machine_stop(m, m->cpu.pc, "unsupported disc command 0x%08" PRIX32, command->command[0]);
        return DOL_DI_COMMAND_ERROR;
    }
}

bool disc_insert(Machine* m, const char* iso_path)
{
    u8 header[0x440];
    m->disc = fopen(iso_path, "rb");
    if (!m->disc) return perror(iso_path), false;
    if (fread(header, 1, sizeof header, m->disc) != sizeof header ||
        memcmp(header, "GTEE01", 6) != 0 || header[7] != 0) {
        fprintf(stderr, "%s: not GTEE01 revision 0\n", iso_path);
        return false;
    }

    /* The apploader puts the file table at the top of memory and BI2 below it. */
    const u32 fst_offset = read_be32(header + 0x424);
    const u32 fst_size = read_be32(header + 0x428);
    const u32 fst_max = read_be32(header + 0x42C);
    if (fst_size > fst_max || fst_max > MEM1_END / 4) return false;
    const u32 fst = (MEM1_END - fst_max) & ~31u;
    const u32 bi2 = fst - BI2_SIZE;
    if (!read_disc(m, 0, 0, 0x20) || !read_disc(m, fst_offset, fst, fst_size) ||
        !read_disc(m, BI2_OFFSET, bi2, BI2_SIZE))
        return false;
    u8* ram = m->cpu.ram;
    write_be32(ram + 0x34, GC_RAM_BASE | bi2); /* arena end */
    write_be32(ram + 0x38, GC_RAM_BASE | fst);
    write_be32(ram + 0x3C, fst_max);
    write_be32(ram + 0xD0, 0x01000000u); /* ARAM size */
    write_be32(ram + 0xF4, GC_RAM_BASE | bi2);
    m->cpu.gpr[1] = GC_RAM_BASE | (bi2 - 0x100); /* used for a few instructions only */

    m->di.cover &= ~(u32)DOL_DI_COVER_OPEN;
    dol_di_set_command_callback(&m->di, execute, m);
    fprintf(stderr, "[disc] file table 0x%08" PRIX32 "+0x%" PRIX32 ", BI2 0x%08" PRIX32 "\n",
            GC_RAM_BASE | fst, fst_size, GC_RAM_BASE | bi2);
    return true;
}
