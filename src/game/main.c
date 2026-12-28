/* Headless startup runner for a recompiled GTEE01 main.dol. */
#include <errno.h>
#include <getopt.h>
#include <inttypes.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "game/disc.h"
#include "game/gtee01.h"
#include "game/machine.h"
#include "game/net_link.h"
#include "game/trace.h"
#ifdef GAME_WINDOW
#include <SDL3/SDL_cpuinfo.h>

#include "game/video.h"
#endif
#include "generated.h"
#include "gxruntime/boot.h"
#include "gxruntime/headless_backend.h"
#include "gxruntime/loader.h"

_Static_assert(DOLRECOMP_ENTRY_POINT == GTEE01_ENTRY, "not GTEE01 revision 0");

static void usage(const char* program)
{
    fprintf(stderr,
            "usage: %s [options] main.dol\n"
            "  --iso FILE         disc image, opened read-only\n"
            "  --card FILE        memory card for slot A, created when missing (default with a\n"
            "                     window: memory-card.raw)\n"
            "  --settings FILE    keeps the console's settings, such as mono sound (default with a\n"
            "                     window: console-settings.bin)\n"
            "  --wide             show races in 16:9, menus and movies in 4:3\n"
            "  --lan ADDRESS      broadband adapter for LAN Mode: the other PCs on the local network,\n"
            "                     like 192.168.1.20,192.168.1.21:10801 (experimental)\n"
            "  --lan-port N       own UDP port for --lan (default 10800)\n"
            "  --map FILE         function names for the trace\n"
            "  --trace FILE       log function entries (cycle, address, lr, r1, r3)\n"
            "  --trace-unique     log only the first entry of each function\n"
            "  --trace-limit N    stop logging after N lines (default 200000)\n"
            "  --max-cycles N     stop after N guest cycles (default 2 guest seconds, none with a window)\n"
            "  --timeout SECONDS  stop after this much real time (default 60, none with a window)\n"
            "  --press \"5:START 7:A+LEFT/0.5 P2:9:A\"  press buttons at guest times in seconds, for\n"
            "                     tests; P2: to P4: mean controllers 2 to 4\n"
            "  --record FILE.wav  also write the sound to a file\n"
            "  --dump-ram FILE    write guest RAM when the run ends (contains game data)\n",
            program);
    exit(EXIT_FAILURE);
}

static u64 number(const char* text)
{
    char* end;
    errno = 0;
    const u64 value = strtoull(text, &end, 0);
    if (errno || end == text || *end) {
        fprintf(stderr, "not a number: %s\n", text);
        exit(EXIT_FAILURE);
    }
    return value;
}

/* The step that failed; the details are already in the output. */
static bool fail(const char* text)
{
#ifdef GAME_WINDOW
    video_message(text);
#else
    fprintf(stderr, "%s\n", text);
#endif
    return false;
}

/* What the boot ROM and the disc's apploader leave behind. */
static bool load_game(Machine* m, const char* dol, const char* iso, bool wide)
{
    DolLayout layout;
    if (!dol_load_into_ram(&m->cpu, dol, &layout)) return fail("The game program (main.dol) could not be read.");
    if (layout.entry_point != GTEE01_ENTRY) return fail("main.dol does not match the compiled game.");
    if (wide) { /* the game then also keeps what is visible at the sides */
        u8* factor = m->cpu.ram + (GTEE01_ASPECT_FACTOR - GC_RAM_BASE);
        if (read_be32(factor) != 0x3F6EEEEFu) return fail("--wide does not fit this main.dol.");
        write_be32(factor, 0x3F9F49F5u); /* 4/3 as much */
        m->wide = (WideState){.on = true};
    }
    boot_setup_os_globals(&m->cpu, &layout);
    m->cpu.msr = 0x2030u; /* FP and address translation on, as the IPL leaves them */
    if (m->disc) fclose(m->disc);
    m->disc = NULL;
    if (iso && !disc_insert(m, iso)) return fail("The disc image could not be opened.");
    m->cpu.pc = GTEE01_ENTRY;
    return true;
}

typedef struct Run {
    Machine* machine;
    const char *dol, *iso;
    bool wide;
    NetLink* link;
    u64 max_cycles;
    unsigned timeout;
} Run;

static int run_game(void* user)
{
    const Run* run = user;
    Machine* m = run->machine;
    /* Every dispatch is bounded, so checking the clock now and then is enough. */
    const time_t started = time(NULL);
    for (u32 dispatches = 1; !m->stopped; ++dispatches) {
        /* With translation off the PC is physical; the code is the same. */
        if (!(m->cpu.msr & 0x20u) && m->cpu.pc < m->cpu.ram_size) m->cpu.pc |= GC_RAM_BASE;
        if (m->reset_requested || m->cpu.pc == GTEE01_APPLOADER) {
            fputs("[reset] the game restarts the console\n", stderr);
            machine_reset(m);
            if (!load_game(m, run->dol, run->iso, run->wide)) {
                machine_stop(m, m->cpu.pc, "could not load the game again");
                break;
            }
        }
        const u32 pc = m->cpu.pc;
        if (!dolrecomp_call_original(&m->cpu, pc)) {
            machine_stop(m, pc, "no recompiled code at 0x%08" PRIX32, pc);
            break;
        }
        machine_advance(m);
        if (m->cpu.pc == GTEE01_IDLE_LOOP) machine_skip_idle(m);
        if (m->cpu.exception || m->decrementer_pending ||
            (m->interrupts.pi_cause & m->interrupts.pi_mask)) machine_exceptions(m);
        if (run->link) net_link_pace(run->link, m->cycles, CPU_HZ);
        if (m->cycles >= run->max_cycles) machine_stop(m, m->cpu.pc, "cycle limit reached");
        if (dispatches % 4096 == 0 && difftime(time(NULL), started) >= run->timeout)
            machine_stop(m, m->cpu.pc, "timeout after %u seconds", run->timeout);
    }
    return 0;
}

/* The game code is compiled for AVX2, main is not, so that it can check. */
#ifdef GAME_WINDOW
__attribute__((target("no-avx")))
#endif
int main(int argc, char** argv)
{
#ifdef GAME_WINDOW
    if (!SDL_HasAVX2()) {
        video_message("This computer's processor is too old for the game: it has no AVX2.");
        return EXIT_FAILURE;
    }
#endif
    static const struct option long_options[] = {
        {"iso", 1, 0, 'i'},         {"map", 1, 0, 'm'},          {"trace", 1, 0, 't'},
        {"trace-unique", 0, 0, 'u'}, {"trace-limit", 1, 0, 'l'}, {"max-cycles", 1, 0, 'c'},
        {"timeout", 1, 0, 's'},     {"dump-ram", 1, 0, 'd'},     {"press", 1, 0, 'p'},
        {"record", 1, 0, 'r'},     {"card", 1, 0, 'k'},      {"settings", 1, 0, 'g'}, {"wide", 0, 0, 'w'},
        {"lan", 1, 0, 'n'},        {"lan-port", 1, 0, 'o'},
        {0, 0, 0, 0},
    };
    static Machine m;
    const char *iso = NULL, *map = NULL, *trace = NULL, *dump = NULL;
#ifdef GAME_WINDOW
    const char *card = "memory-card.raw", *settings = "console-settings.bin";
#else
    const char *card = NULL, *settings = NULL;
#endif
    const char* lan = NULL;
    u64 lan_port = NET_LINK_PORT;
    bool wide = false;
    TraceOptions options = {.limit = 200000};
#ifdef GAME_WINDOW
    u64 max_cycles = UINT64_MAX;
    unsigned timeout = UINT_MAX;
#else
    u64 max_cycles = 2ull * CPU_HZ;
    unsigned timeout = 60;
#endif
    for (int c; (c = getopt_long(argc, argv, "", long_options, NULL)) != -1;) {
        switch (c) {
        case 'i': iso = optarg; break;
        case 'm': map = optarg; break;
        case 'k': card = optarg; break;
        case 'w': wide = true; break;
        case 'n': lan = optarg; break;
        case 'o': lan_port = number(optarg); break;
        case 'g': settings = optarg; break;
        case 't': trace = optarg; break;
        case 'u': options.unique = true; break;
        case 'l': options.limit = number(optarg); break;
        case 'c': max_cycles = number(optarg); break;
        case 'd': dump = optarg; break;
        case 'r':
            if (!audio_record(&m, optarg)) return perror(optarg), EXIT_FAILURE;
            break;
        case 'p':
            if (!pad_script(optarg)) return fprintf(stderr, "cannot read the button presses: %s\n", optarg), EXIT_FAILURE;
            break;
        case 's': timeout = (unsigned)number(optarg); break;
        default: usage(argv[0]);
        }
    }
    if (optind + 1 != argc) usage(argv[0]);

    if (!machine_init(&m)) return fail("There is not enough memory for the game."), EXIT_FAILURE;
    if (map && !trace_load_map(map)) return perror(map), EXIT_FAILURE;
    if (trace && !(options.out = fopen(trace, "wb"))) return perror(trace), EXIT_FAILURE;
    trace_start(options);

    DolHeadlessBackend backend;
    dol_headless_backend_init(&backend);
    dol_headless_backend_install(&backend);
    if (!load_game(&m, argv[optind], iso, wide)) return EXIT_FAILURE;
    if (settings) exi_keep_settings(&m, settings);
    if (card && !exi_insert_card(&m, card))
        return fail("The memory card file could not be opened or created."), EXIT_FAILURE;
    static NetAdapter adapter;
    NetLink* link = NULL;
    if (lan) {
        u8 mac[NET_MAC_SIZE];
        if (lan_port < 1 || lan_port > 65535) return fputs("--lan-port takes 1 to 65535\n", stderr), EXIT_FAILURE;
        link = net_link_open(lan, (u16)lan_port);
        if (!link) return fail("LAN play could not be started. Are the addresses after --lan right?"), EXIT_FAILURE;
        net_link_random_mac(mac);
        net_adapter_init(&adapter, mac, net_link_cable(link));
        exi_connect_adapter(&m, &adapter);
    }
#ifdef GAME_WINDOW
    const time_t now = time(NULL); /* the console keeps local time */
    struct tm local = *localtime(&now);
    local.tm_isdst = 0;
    struct tm start = {.tm_year = 100, .tm_mday = 1};
    exi_set_clock(&m, (u32)difftime(mktime(&local), mktime(&start)));
#endif
#ifdef GAME_WINDOW
    if (wide && !getenv("GAME_WINDOW_SIZE")) putenv("GAME_WINDOW_SIZE=1280x720");
    if (!video_start(&m, argc, argv))
        return fail("The window could not be opened. Is the graphics driver up to date?"), EXIT_FAILURE;
#endif

    Run run = {&m, argv[optind], iso, wide, link, max_cycles, timeout};
#ifdef GAME_WINDOW
    video_run(run_game, &run);
#else
    run_game(&run);
#endif
    audio_finish(&m);
    fflush(stdout);
    printf("\nStopped at 0x%08" PRIX32 " after %" PRIu64 " cycles: %s\n", m.stop_pc, m.cycles,
           m.stop_reason);
    trace_print_summary(stdout);
    machine_print_stubs(stdout);
    if (options.out) fclose(options.out);
    if (dump) {
        FILE* file = fopen(dump, "wb");
        if (!file || fwrite(m.cpu.ram, 1, m.cpu.ram_size, file) != m.cpu.ram_size || fclose(file))
            perror(dump);
    }
#ifdef GAME_WINDOW
    video_stop();
    if (max_cycles == UINT64_MAX && timeout == UINT_MAX && strcmp(m.stop_reason, "window closed")) {
        char text[sizeof(m.stop_reason) + 32];
        snprintf(text, sizeof(text), "The game had to stop: %s", m.stop_reason);
        video_message(text);
    }
#endif
    dol_platform_reset();
    machine_free(&m);
    net_link_close(link);
    return EXIT_SUCCESS;
}
