#include "game/video.h"

#include <SDL3/SDL_timer.h>
#include <aurora/aurora.h>
#include <stdio.h>
#include <stdlib.h>

#include "gxruntime/aurora_backend.h"
#include "gxruntime/platform.h"

static u64 next_field_ns;

static bool resolve_address(void* user, u32 address, u32 size, DolGuestAddressSpace space,
                            DolGuestResourceKind resource, const void** data, u32* available)
{
    const Machine* m = user;
    const u32 offset = address & 0x3FFFFFFFu; /* physical, or one of the two RAM windows */
    (void)space;
    (void)resource;
    if (offset >= m->cpu.ram_size || size > m->cpu.ram_size - offset) return false;
    *data = m->cpu.ram + offset;
    *available = m->cpu.ram_size - offset;
    return true;
}

static void fifo_write(u64 value, u8 size)
{
    dol_platform_gx_write(value, size);
}

static u16 vi_register(const Machine* m, u32 offset)
{
    return read_be16(m->interrupts.vi_regs + offset);
}

static void show_frame(Machine* m)
{
    const u32 frame = dol_interrupts_vi_tfbl_address(&m->interrupts);
    const u16 width = (u16)((vi_register(m, 0x48) >> 8 & 0x7Fu) * 16u);
    u16 lines = vi_register(m, 0x00) >> 4 & 0x3FFu;
    dol_platform_set_xfb_black(lines == 0); /* how the SDK blanks the screen */
    if (lines && width) {
        if (lines <= 288) lines *= 2; /* per field when interlaced */
        dol_platform_configure_vi(0, width, lines, lines, width, lines);
    }
    dol_platform_set_next_xfb(frame);
    dol_platform_flush_xfb();
    dol_platform_present();
}

/* Guest time follows real time, one field at a time. */
static void retrace(Machine* m)
{
    static const u64 field_ns = (u64)(1e9 / 59.94);
    dol_aurora_pump_events_if_idle();
    if (dol_platform_should_quit()) machine_stop(m, m->cpu.pc, "window closed");
    const u64 now = SDL_GetTicksNS();
    if (next_field_ns > now) SDL_DelayPrecise(next_field_ns - now);
    else if (now - next_field_ns > 100000000u) next_field_ns = now; /* too far behind to catch up */
    next_field_ns += field_ns;
}

bool video_start(Machine* m, int argc, char** argv)
{
    static const MachineVideo video = {fifo_write, show_frame, retrace};
    const AuroraBackendConfig config = {
        .app_name = "1080 Avalanche",
        .window_width = 1280,
        .window_height = 960,
        .vsync = true,
        .info_logging = getenv("GAME_LOG_VIDEO") != NULL,
    };
    if (!dol_aurora_initialize(argc, argv, &config)) return false;
    if (aurora_get_backend() == BACKEND_NULL) {
        fputs("no usable graphics card or driver (Vulkan or Direct3D 12 is needed)\n", stderr);
        return false;
    }
    dol_aurora_set_guest_mem1(m->cpu.ram, m->cpu.ram_size);
    dol_platform_set_guest_address_resolver(resolve_address, m);
    m->video = &video;
    return true;
}

void video_stop(void)
{
    dol_aurora_shutdown();
}
