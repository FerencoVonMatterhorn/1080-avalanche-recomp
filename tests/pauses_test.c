/* Does the pause log name the right cause? */
#include "game/pauses.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#define MS 1000000ull

static char text[4096];

/* What the log says about one field of `length` ms. */
static const char* field(u64 length, const DrawingTotals* drawing)
{
    static u64 now = 1000 * MS;
    FILE* log = freopen("pauses-test.log", "w", stderr);
    if (!log) return "";
    pause_field(now, now + length * MS, 0, 1.0, drawing);
    now += length * MS;
    fflush(stderr);
    FILE* in = fopen("pauses-test.log", "r");
    const size_t size = in ? fread(text, 1, sizeof text - 1, in) : 0;
    if (in) fclose(in);
    text[size] = 0;
    return text;
}

static int failures;

static void expect(const char* name, const char* log, const char* wanted)
{
    if (*wanted ? strstr(log, wanted) != NULL : !*log) return;
    printf("%s: wanted \"%s\", got \"%s\"\n", name, wanted, log);
    failures++;
}

static void spend(u64 ms)
{
    const u64 since = pause_clock();
    while (pause_clock() - since < ms * MS) {}
}

int main(void)
{
    DrawingTotals drawing = {0};
    expect("start", field(500, &drawing), "");
    expect("on time", field(17, &drawing), "");
    expect("a little late", field(40, &drawing), "");
    expect("not running", field(80, &drawing), " 80 ms: other programs or saving 80 ms\n");

    const clock_t busy = clock(); /* processor time, also on a loaded machine */
    while (clock() - busy < CLOCKS_PER_SEC / 8) {}
    expect("game", field(60, &drawing), " 60 ms: game code 60 ms\n");

    drawing.held += 70 * MS;
    drawing.pipeline += 50 * MS;
    drawing.built += 2;
    expect("shaders", field(70, &drawing), " 70 ms: new shaders 50 ms, drawing 20 ms; 2 shaders built\n");

    drawing.held += 90 * MS;
    drawing.screen += 300 * MS; /* began long before this field */
    expect("screen", field(90, &drawing), " 90 ms: graphics card or screen 90 ms\n");

    const u64 since = pause_clock();
    spend(60);
    pause_add(PAUSE_DISC, since);
    pause_disc_read(2048);
    expect("disc", field(60, &drawing), " 60 ms: disc image 60 ms; 2 KB read\n");

    for (int i = 0; i < 40; ++i) field(60, &drawing);
    expect("rate limit", field(60, &drawing), "");
    field(2000, &drawing);
    expect("after the limit", text, " more pauses before it\n");
    expect("minute", field(60000, &drawing), "[pace] ");
    remove("pauses-test.log");
    if (!failures) puts("ok");
    return failures != 0;
}
