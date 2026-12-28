#include "game/pauses.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#define MS(ns) ((double)(ns) / 1e6)

enum { FIRST_LINES = 20, MAX_LINES = 200 };
static const u64 LATE = 25000000, PAUSE = 50000000, SECOND = 1000000000;

static const char* const names[PAUSE_CAUSES] = {
    "disc image", "sound output", "controllers", "new shaders", "graphics card or screen",
    "window events", "drawing", "game code", "other programs or saving",
};

typedef struct Minute {
    u64 began, late, paused, worst, lost, fields, busy;
    u64 time[PAUSE_CAUSES]; /* of the late fields only */
    DrawingTotals drawing;  /* at its start */
} Minute;

static u64 spent[PAUSE_CAUSES], disc_bytes;
static DrawingTotals before;
static u64 cpu_before;
static Minute minute;
static u32 lines, hidden;
static u64 last_line, last_field;
static bool started;

u64 pause_clock(void)
{
#ifdef _WIN32
    static LARGE_INTEGER frequency;
    LARGE_INTEGER now;
    if (!frequency.QuadPart) QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&now);
    const u64 ticks = (u64)now.QuadPart, rate = (u64)frequency.QuadPart;
    return ticks / rate * SECOND + ticks % rate * SECOND / rate;
#else
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (u64)now.tv_sec * SECOND + (u64)now.tv_nsec;
#endif
}

/* Windows counts this in steps of about 16 ms, enough for long pauses. */
static u64 thread_cpu(void)
{
#ifdef _WIN32
    FILETIME created, ended, kernel, user;
    if (!GetThreadTimes(GetCurrentThread(), &created, &ended, &kernel, &user)) return 0;
    return ((((u64)kernel.dwHighDateTime + user.dwHighDateTime) << 32) + kernel.dwLowDateTime +
            user.dwLowDateTime) * 100;
#else
    struct timespec now;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &now);
    return (u64)now.tv_sec * SECOND + (u64)now.tv_nsec;
#endif
}

void pause_add(PauseCause cause, u64 since)
{
    spent[cause] += pause_clock() - since;
}

void pause_disc_read(u32 bytes)
{
    disc_bytes += bytes;
}

static u64 take(u64* left, u64 amount)
{
    if (amount > *left) amount = *left;
    *left -= amount;
    return amount;
}

static void print_causes(const u64 time[PAUSE_CAUSES], u64 least)
{
    bool used[PAUSE_CAUSES] = {false};
    const char* separator = "";
    for (;;) {
        u32 most = 0;
        for (u32 i = 1; i < PAUSE_CAUSES; ++i)
            if (used[most] || (!used[i] && time[i] > time[most])) most = i;
        if (used[most] || time[most] < least) break;
        used[most] = true;
        fprintf(stderr, "%s%s %.0f ms", separator, names[most], MS(time[most]));
        separator = ", ";
    }
}

static void print_minute(u64 now, const DrawingTotals* drawing)
{
    const double seconds = (double)(now - minute.began) / 1e9;
    if (seconds < 1 || !minute.fields) return;
    fprintf(stderr, "[pace] %.0f s: %.1f fields and %.1f pictures a second, %" PRIu64 " fields late, %" PRIu64
                    " pauses, longest %.0f ms, %.0f%% without time to spare, %.0f ms given up, %" PRIu64 " shaders built, %" PRIu64
                    " draws left out",
            seconds, (double)minute.fields / seconds,
            (double)(drawing->frames - minute.drawing.frames) / seconds, minute.late, minute.paused,
            MS(minute.worst), 100.0 * (double)minute.busy / (double)minute.fields, MS(minute.lost), drawing->built - minute.drawing.built,
            drawing->skipped - minute.drawing.skipped);
    if (minute.late) fputs("; late because of: ", stderr);
    print_causes(minute.time, 1000000);
    fputc('\n', stderr);
}

void pause_field(u64 began, u64 ended, u64 lost, double guest_seconds, const DrawingTotals* drawing)
{
    const u64 cpu = thread_cpu();
    if (!started) {
        started = true;
        minute = (Minute){.began = ended, .drawing = *drawing};
    } else {
        const u64 length = ended > began ? ended - began : 0;
        minute.fields++;
        minute.lost += lost;
        if (began == last_field) minute.busy++; /* the field before it did not have to wait */
        if (length > minute.worst) minute.worst = length;
        if (length >= LATE) {
            /* Work that began before this field can count for more than it lasted. */
            u64 time[PAUSE_CAUSES] = {0}, left = length;
            for (u32 i = PAUSE_DISC; i <= PAUSE_PADS; ++i) time[i] = take(&left, spent[i]);
            u64 held = take(&left, drawing->held - before.held);
            time[PAUSE_PIPELINE] = take(&held, drawing->pipeline - before.pipeline);
            time[PAUSE_EVENTS] = take(&held, drawing->events - before.events);
            time[PAUSE_SCREEN] = take(&held, drawing->screen - before.screen);
            time[PAUSE_DRAWING] = held;
            time[PAUSE_GAME] = take(&left, cpu - cpu_before);
            time[PAUSE_AWAY] = left;
            for (u32 i = 0; i < PAUSE_CAUSES; ++i) minute.time[i] += time[i];
            minute.late++;
            if (length >= PAUSE) {
                minute.paused++;
                if (lines < MAX_LINES && (lines < FIRST_LINES || ended - last_line >= 2 * SECOND)) {
                    fprintf(stderr, "[pause] %.1f s: %.0f ms: ", guest_seconds, MS(length));
                    print_causes(time, length / 10);
                    if (drawing->built != before.built)
                        fprintf(stderr, "; %" PRIu64 " shaders built", drawing->built - before.built);
                    if (disc_bytes) fprintf(stderr, "; %" PRIu64 " KB read", (disc_bytes + 1023) / 1024);
                    if (hidden) fprintf(stderr, "; %" PRIu32 " more pauses before it", hidden);
                    fputc('\n', stderr);
                    hidden = 0;
                    last_line = ended;
                    if (++lines == MAX_LINES) fputs("[pause] further pauses are only counted\n", stderr);
                } else {
                    hidden++;
                }
            }
        }
        if (ended - minute.began >= 60 * SECOND) {
            print_minute(ended, drawing);
            minute = (Minute){.began = ended, .drawing = *drawing};
        }
    }
    memset(spent, 0, sizeof spent);
    disc_bytes = 0;
    before = *drawing;
    cpu_before = cpu;
    last_field = ended;
}

void pause_finish(void)
{
    if (started) print_minute(last_field, &before);
}
