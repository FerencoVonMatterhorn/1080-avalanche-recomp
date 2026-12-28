/* Where --wide puts the parts of the race display. */
#include <math.h>
#include <string.h>

#include "game/wide.h"

static int failures;

static void check(const char* what, f32 got, f32 want)
{
    if (fabsf(got - want) < 1e-4f) return;
    fprintf(stderr, "%s: %g instead of %g\n", what, got, want);
    ++failures;
}

static f32 at(WideMap map, f32 x) { return map.scale * x + map.offset; }

static void check_part(const char* name, bool quarters, f32 want)
{
    f32 anchor = -100;
    check(name, wide_part(name, quarters, &anchor) ? anchor : -100, want);
}

int main(void)
{
    const f32 narrow = 0.75f / 320;
    /* Every anchor keeps its place, and all parts are equally wide. */
    for (f32 x = 0; x <= 640; x += 160) {
        check("anchor", at(wide_anchored(x), x), x / 320 - 1);
        check("scale", wide_anchored(x).scale, narrow);
    }
    /* Full width stays, also when a picture is a little larger than the screen. */
    check("fade, left", at(wide_object(320, -5, 645), 0), -1);
    check("fade, right", at(wide_object(320, -5, 645), 640), 1);
    check("half", at(wide_object(320, 0, 320), 320), 0);
    /* A bar at one side reaches the side and stays in line with the middle. */
    const WideMap left = wide_object(320, 0, 290), right = wide_object(320, 350, 640);
    check("left bar, outside", at(left, 0), -1);
    check("left bar, inside", at(left, 290), at(wide_anchored(320), 290));
    check("right bar, outside", at(right, 640), 1);
    check("right bar, inside", at(right, 350), at(wide_anchored(320), 350));
    check("part in the middle", wide_object(320, 200, 440).scale, narrow);
    check("part at the left", at(wide_object(0, 0, 220), 0), -1);

    check_part("1Health", false, 0);
    check_part("Map", false, 640);
    check_part("Messages", false, 320);
    check_part("1Passing", false, WIDE_OWN_PLACE);
    check_part("DOTS", false, -100); /* goes with the group it is in */
    check_part("2Rank", false, 640);
    check_part("1Rank", true, 320); /* the left half of the screen */
    check_part("4Health", true, 320);
    check_part("4Rank", true, 640);
    check_part("3Jump", true, 160);
    check_part("MultiMap", true, 320);
    if (!failures) puts("wide: ok");
    return failures != 0;
}
