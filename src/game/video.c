#include "game/video.h"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_scancode.h>
#include <SDL3/SDL_timer.h>
#include <aurora/aurora.h>
#include <dolphin/pad.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include "game/pauses.h"
#include "gxruntime/aurora_backend.h"
#include "gxruntime/platform.h"

static u64 next_field_ns;
static u32 motor[4]; /* the last command for each controller */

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
    /* 16:9 for races, 4:3 with bars at the sides for everything else. */
    if (m->wide.on && !getenv("DOL_ASPECT")) dol_aurora_set_aspect_mode(m->wide.race_shown ? 2 : 1);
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

static void fullscreen_key(void)
{
    static bool fullscreen, was_down;
    const bool down = dol_aurora_key_down(SDL_SCANCODE_F11);
    if (down && !was_down) dol_aurora_set_fullscreen(fullscreen = !fullscreen);
    was_down = down;
}

/* `began` is when the work of the field that ends now could begin. */
static void log_pauses(const Machine* m, u64 began, u64 ended, u64 lost)
{
    DolAuroraWaits waits;
    dol_aurora_get_waits(&waits);
    const DrawingTotals drawing = {
        .held = waits.held_ns, .pipeline = waits.pipeline_ns, .screen = waits.screen_ns,
        .events = waits.events_ns, .built = waits.pipelines_built, .skipped = waits.draws_skipped,
        .frames = waits.presents,
    };
    pause_field(began, ended, lost, (double)m->cycles / CPU_HZ, &drawing);
}

/* Guest time follows real time, one field at a time. */
static void retrace(Machine* m)
{
    static const u64 field_ns = (u64)(1e9 / 59.94);
    static u64 began;
    dol_aurora_pump_events_if_idle();
    if (!dol_aurora_gx_threaded()) fullscreen_key();
    /* The runtime handles events when it shows a frame; without new frames the
     * request to close still waits in the queue. */
    if (dol_platform_should_quit() || SDL_HasEvent(SDL_EVENT_QUIT))
        machine_stop(m, m->cpu.pc, "window closed");
    const u64 now = SDL_GetTicksNS();
    const bool early = next_field_ns > now;
    u64 lost = 0;
    if (!early && now - next_field_ns > 100000000u) { /* too far behind to catch up */
        lost = next_field_ns ? now - next_field_ns : 0;
        next_field_ns = now;
    }
    log_pauses(m, began, now, lost);
    began = early ? next_field_ns : now; /* waking up late counts as well */
    if (early) SDL_DelayPrecise(next_field_ns - now);
    dol_aurora_note_retrace(); /* after the wait: the pace of the pictures is counted from here */
    next_field_ns += field_ns;
}

/* Physical key positions of a US keyboard, so other layouts work the same. */
static void bind_keyboard(void)
{
    PADKeyButtonBinding buttons[PAD_BUTTON_COUNT] = {
        {SDL_SCANCODE_SPACE, PAD_BUTTON_A},  {SDL_SCANCODE_C, PAD_BUTTON_B},
        {SDL_SCANCODE_X, PAD_BUTTON_X},      {SDL_SCANCODE_V, PAD_BUTTON_Y},
        {SDL_SCANCODE_F, PAD_TRIGGER_Z},     {SDL_SCANCODE_RETURN, PAD_BUTTON_START},
        {SDL_SCANCODE_Q, PAD_TRIGGER_L},     {SDL_SCANCODE_E, PAD_TRIGGER_R},
        {SDL_SCANCODE_UP, PAD_BUTTON_UP},     {SDL_SCANCODE_DOWN, PAD_BUTTON_DOWN},
        {SDL_SCANCODE_LEFT, PAD_BUTTON_LEFT}, {SDL_SCANCODE_RIGHT, PAD_BUTTON_RIGHT},
    };
    PADKeyAxisBinding axes[PAD_AXIS_COUNT] = {
        {SDL_SCANCODE_D, PAD_AXIS_LEFT_X_POS, 0},     {SDL_SCANCODE_A, PAD_AXIS_LEFT_X_NEG, 0},
        {SDL_SCANCODE_W, PAD_AXIS_LEFT_Y_POS, 0},     {SDL_SCANCODE_S, PAD_AXIS_LEFT_Y_NEG, 0},
        {SDL_SCANCODE_KP_6, PAD_AXIS_RIGHT_X_POS, 0}, {SDL_SCANCODE_KP_4, PAD_AXIS_RIGHT_X_NEG, 0},
        {SDL_SCANCODE_KP_8, PAD_AXIS_RIGHT_Y_POS, 0}, {SDL_SCANCODE_KP_2, PAD_AXIS_RIGHT_Y_NEG, 0},
        {SDL_SCANCODE_Q, PAD_AXIS_TRIGGER_L, 0},      {SDL_SCANCODE_E, PAD_AXIS_TRIGGER_R, 0},
    };
    PADClearKeyBindings(0);
    PADSetKeyButtonBindings(0, buttons);
    PADSetKeyAxisBindings(0, axes);
    PADSetKeyboardActive(0, true);
}

static void read_pads(DolPadState pads[4])
{
    const u64 since = pause_clock();
    dol_platform_pad_read(pads);
    pause_add(PAUSE_PADS, since);
}

static void rumble(u32 channel, u32 command)
{
    if (command != motor[channel]) dol_platform_pad_control_motor(channel, command);
    motor[channel] = command;
}

static void play(const s16* samples, u32 frames)
{
    const u64 since = pause_clock();
    dol_platform_audio_set_sample_rate(AUDIO_HZ); /* the game's own rate is already converted */
    dol_platform_audio_push(samples, frames);
    pause_add(PAUSE_SOUND, since);
}

/* The graphics libraries abort the program on errors they cannot handle. */
static void on_abort(int signal_number)
{
    (void)signal_number;
    video_message("The drawing had to stop, probably because of the graphics card or its driver "
                  "(Vulkan or Direct3D 12 is needed).");
}

bool video_start(Machine* m, int argc, char** argv)
{
    static const MachineVideo video = {fifo_write, show_frame, retrace, read_pads, rumble, play, dol_aurora_gx_finish};
    unsigned width = 1280, height = 960;
    const char* size = getenv("GAME_WINDOW_SIZE"); /* such as 640x480 */
    if (size && (sscanf(size, "%ux%u", &width, &height) != 2 || !width || !height)) {
        fputs("GAME_WINDOW_SIZE must look like 1280x960\n", stderr);
        return false;
    }
    const AuroraBackendConfig config = {
        .app_name = "1080 Avalanche",
        .window_width = width,
        .window_height = height,
        .vsync = true,
        .info_logging = getenv("GAME_LOG_VIDEO") != NULL,
    };
    signal(SIGABRT, on_abort);
    if (!dol_aurora_initialize(argc, argv, &config)) return false;
    if (aurora_get_backend() == BACKEND_NULL) {
        fputs("no usable graphics card or driver (Vulkan or Direct3D 12 is needed)\n", stderr);
        return false;
    }
    /* The runtime's 40 ms ran dry during short pauses in play on Windows. */
    if (!getenv("DOL_AUDIO_PREBUFFER_MS")) dol_aurora_set_audio_buffer_ms(100);
    dol_aurora_set_guest_mem1(m->cpu.ram, m->cpu.ram_size);
    dol_platform_set_guest_address_resolver(resolve_address, m);
    m->video = &video;
    if (m->wide.on) dol_aurora_set_widescreen_hud(false); /* wide.c places the parts */
    bind_keyboard();
    return true;
}

void video_run(int (*game)(void*), void* user)
{
    dol_aurora_set_frame_hook(fullscreen_key);
    dol_aurora_run_game(game, user);
}

void video_stop(void)
{
    pause_finish();
    for (u32 i = 0; i < 4; ++i) rumble(i, 0); /* else a controller keeps shaking */
    dol_aurora_shutdown();
}

/* Runs before the check for AVX2, so it must not use such instructions. */
__attribute__((target("no-avx"))) void video_message(const char* text)
{
    fprintf(stderr, "%s\n", text);
#ifdef _WIN32 /* there the text above is easily missed */
    MessageBoxA(NULL, text, "1080 Avalanche", MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
#endif
}
