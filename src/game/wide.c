#include "game/wide.h"

#include <string.h>

#include "game/gtee01.h"

/* The game draws its 2D display in units of 640x448 with one shared projection.
 * At 16:9 that makes everything a third too wide. The projection is therefore
 * changed before each object, so that parts at the sides stay at the sides. */

static const WideMap full_width = {1.0f / 320.0f, -1.0f};

WideMap wide_anchored(f32 anchor)
{
    return (WideMap){0.75f / 320.0f, 0.25f * anchor / 320.0f - 1.0f};
}

WideMap wide_object(f32 anchor, f32 left, f32 right)
{
    const bool at_left = left <= 1.0f, at_right = right >= 639.0f;
    if (at_left && at_right) return full_width;
    if ((at_left && right >= 319.0f && right <= 321.0f) || (at_right && left >= 319.0f && left <= 321.0f))
        return full_width;
    const WideMap map = wide_anchored(anchor);
    if (anchor != 320.0f || right - left < 100.0f) return map;
    /* The inner end stays in line with the parts around it. */
    if (at_left && right > 1.0f) {
        const f32 inner = map.scale * right + map.offset;
        return (WideMap){(inner + 1.0f) / right, -1.0f};
    }
    if (at_right && left < 639.0f) {
        const f32 inner = map.scale * left + map.offset;
        const f32 scale = (1.0f - inner) / (640.0f - left);
        return (WideMap){scale, 1.0f - 640.0f * scale};
    }
    return map;
}

bool wide_part(const char* name, bool quarters, f32* anchor)
{
    enum { LEFT, CENTRE, RIGHT, OWN };
    static const struct {
        const char* name;
        int place;
    } parts[] = {
        {"Health", LEFT},         {"Trick", LEFT},       {"Time", LEFT},
        {"Best Time", LEFT},      {"Score", LEFT},       {"Check PT Count Down", LEFT},
        {"Check PT Fade", LEFT},  {"Map", RIGHT},        {"Speed", RIGHT},
        {"Rank", RIGHT},          {"Coins", RIGHT},      {"Camera", RIGHT},
        {"Trickscore", RIGHT},    {"Replay", RIGHT},     {"Passing", OWN},
        {"Jump", CENTRE},         {"Messages", CENTRE},  {"Checkpoint", CENTRE},
        {"Stunt Pts", CENTRE},    {"Grind Meter", CENTRE}, {"Grind", CENTRE},
        {"Balance Meter", CENTRE}, {"Balance", CENTRE},  {"Auto", CENTRE},
        {"Countdown", CENTRE},    {"Danger", CENTRE},    {"MultiMap", CENTRE},
    };
    /* With several players the names start with the player's number. */
    const int player = name[0] >= '1' && name[0] <= '4' ? *name++ - '0' : 0;
    for (size_t i = 0; i < sizeof(parts) / sizeof(parts[0]); ++i) {
        if (strcmp(name, parts[i].name)) continue;
        if (parts[i].place == OWN) *anchor = WIDE_OWN_PLACE;
        else if (quarters && player) *anchor = (player % 2 ? 0.0f : 320.0f) + 160.0f * (f32)parts[i].place;
        else *anchor = 320.0f * (f32)parts[i].place;
        return true;
    }
    return false;
}

static u8* ram(Machine* m, u32 address)
{
    const u32 offset = address - GC_RAM_BASE;
    return m->cpu.ram + (offset < m->cpu.ram_size - 256 ? offset : 0);
}

static f32 ram_f32(Machine* m, u32 address)
{
    const u32 bits = read_be32(ram(m, address));
    f32 value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

static void set_ram_f32(Machine* m, u32 address, f32 value)
{
    u32 bits;
    memcpy(&bits, &value, sizeof(bits));
    write_be32(ram(m, address), bits);
}

/* Loads the projection as GXSetProjection does, if it is not the current one. */
static void load_projection(Machine* m, WideMap map)
{
    const u32 gx = read_be32(ram(m, GTEE01_GX_DATA)) + GTEE01_GX_PROJECTION;
    if (ram_f32(m, gx + 4) < 0) map = (WideMap){-map.scale, -map.offset}; /* mirrored */
    if (ram_f32(m, gx + 4) == map.scale && ram_f32(m, gx + 8) == map.offset) return;
    set_ram_f32(m, gx + 4, map.scale);
    set_ram_f32(m, gx + 8, map.offset);
    /* Past the CPU's write-gather pipe, so that the game's own count stays right. */
    if (!m->video) return;
    m->video->fifo_write(0x10, 1);
    m->video->fifo_write(0x00061020, 4);
    for (u32 i = 1; i <= 6; ++i) m->video->fifo_write(read_be32(ram(m, gx + 4 * i)), 4);
    m->video->fifo_write(read_be32(ram(m, gx)), 4);
}

typedef struct Box {
    f32 x, left, right, top, bottom;
    bool turned;
} Box;

static Box object_box(Machine* m, u32 object)
{
    const f32 x = ram_f32(m, object) + (s16)read_be16(ram(m, object + 94));
    const f32 y = ram_f32(m, object + 4) + (s16)read_be16(ram(m, object + 96));
    const f32 across = ram_f32(m, object + 16) / 100.0f, down = ram_f32(m, object + 20) / 100.0f;
    const f32 left = x - ram_f32(m, object + 24) * across, top = y - ram_f32(m, object + 28) * down;
    return (Box){x, left, left + ram_f32(m, object + 8) * across, top,
                 top + ram_f32(m, object + 12) * down, ram_f32(m, object + 32) != 0};
}

/* Menus and results over the race stay in the middle, except for a panel in a
 * corner, such as the one that explains the buttons, and what lies on it. */
static f32 menu_anchor(WideState* w, const Box* b)
{
    if (b->turned) return w->anchor;
    if (b->right - b->left >= 100.0f && (b->left <= 1.0f || b->right >= 639.0f)) {
        w->panel = (WidePanel){b->left <= 1.0f ? 0.0f : 640.0f, b->left, b->right, b->top, b->bottom};
        return w->panel.anchor;
    }
    const WidePanel* p = &w->panel;
    const bool on_panel = b->left >= p->left && b->right <= p->right && b->top >= p->top && b->bottom <= p->bottom;
    return on_panel ? p->anchor : w->anchor;
}

static void draw_object(Machine* m, u32 object, f32 anchor)
{
    const Box b = object_box(m, object);
    WideMap map;
    if (anchor == WIDE_OWN_PLACE) map = wide_anchored(b.x);
    else if (b.turned) map = wide_anchored(anchor);
    else map = wide_object(anchor, b.left, b.right);
    if (!m->wide.display && map.scale != full_width.scale) map = wide_anchored(menu_anchor(&m->wide, &b));
    load_projection(m, map);
}

/* A group whose name says nothing stays where the one before it is. */
static void enter_group(Machine* m, u32 group)
{
    WideState* w = &m->wide;
    const char* name = (const char*)ram(m, group + 16);
    if (w->display) wide_part(name, w->quarters, &w->anchor);
    else if (name[0] == '4' && name[1] == '-') /* the end of a race with four players */
        w->anchor = name[2] % 2 ? 160.0f : 480.0f;
}

void wide_entry(Machine* m, u32 address)
{
    WideState* w = &m->wide;
    const u32* r = m->cpu.gpr;
    switch (address) {
    case GTEE01_RACE_DRAW:
        w->race_drawn = true;
        break;
    case GTEE01_FRAME_END:
        w->race_shown = w->race_drawn;
        w->race_drawn = w->scene = w->begin = false;
        break;
    case GTEE01_SCENE_BEGIN:
    case GTEE01_TEXT_BEGIN: /* the fade between two states fills the screen */
        w->fade = m->cpu.lr - GTEE01_TRANSITION_DRAW < GTEE01_TRANSITION_DRAW_SIZE;
        w->begin = true;
        /* A part of the display that drew something in 3D goes on. */
        if (m->cpu.lr - GTEE01_DRAW_PART < GTEE01_DRAW_PART_SIZE) break;
        w->anchor = 320.0f;
        w->display = false;
        w->panel = (WidePanel){0};
        break;
    case GTEE01_SET_PROJECTION: {
        /* Others that use the shared projection draw over the whole screen. */
        w->scene = w->begin && w->race_drawn && !w->fade;
        w->begin = false;
        if (r[3] != GTEE01_SCREEN_PROJECTION) break;
        const WideMap map = w->scene ? wide_anchored(320.0f) : full_width;
        set_ram_f32(m, r[3], map.scale);
        set_ram_f32(m, r[3] + 12, map.offset);
        break;
    }
    case GTEE01_DRAW_ROOT: {
        const u32 root = read_be32(ram(m, read_be32(ram(m, r[3])) + 112)) + 48 * r[4];
        w->display = r[3] == GTEE01_RACE_DISPLAY;
        if (w->display) w->quarters = !strcmp((const char*)ram(m, root + 16), "4P HUD");
        w->anchor = 320.0f;
        break;
    }
    case GTEE01_DRAW_GROUP:
        w->display = r[3] == GTEE01_RACE_DISPLAY;
        enter_group(m, r[4]);
        break;
    case GTEE01_DRAW_OBJECT:
        if (!w->scene) break;
        /* A group's function draws the groups in it without calling itself. */
        if (m->cpu.lr == GTEE01_DRAW_INNER_GROUP) enter_group(m, r[28]);
        if (m->cpu.lr - GTEE01_DRAW_BALANCE < GTEE01_DRAW_BALANCE_SIZE) { /* one player's, before the display */
            w->display = true;
            const bool right_half = read_be32(ram(m, GTEE01_DRAWN_PLAYER)) % 2;
            w->anchor = !w->quarters ? 320.0f : right_half ? 480.0f : 160.0f;
        }
        draw_object(m, r[4], w->anchor);
        break;
    }
}
