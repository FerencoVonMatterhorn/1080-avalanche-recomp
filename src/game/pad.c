#include "game/pad.h"

#include <stdlib.h>
#include <string.h>

#include "game/machine.h"

enum {
    COMMAND_TYPE = 0x00, COMMAND_ORIGIN = 0x41, COMMAND_CALIBRATE = 0x42, COMMAND_RESET = 0xFF,
    SI_COMERR = 0x20000000, SI_ERROR_NO_REPLY = 0x08,
    BUTTON_USE_ORIGIN = 0x0080, /* always set by a standard controller */
};
#define CONTROLLER_TYPE 0x09000000u

typedef struct Press {
    double start, end;
    int controller;
    DolPadState pad;
} Press;
static Press presses[256];
static size_t press_count;
static bool scripted[4]; /* the controllers that count as plugged in */

static const struct {
    const char* name;
    u16 button;
    s8 x, y;
} controls[] = {
    {"START", PAD_START, 0, 0}, {"A", PAD_A, 0, 0},       {"B", PAD_B, 0, 0},
    {"X", PAD_X, 0, 0},         {"Y", PAD_Y, 0, 0},       {"Z", PAD_Z, 0, 0},
    {"L", PAD_L, 0, 0},         {"R", PAD_R, 0, 0},       {"UP", PAD_UP, 0, 0},
    {"DOWN", PAD_DOWN, 0, 0},   {"LEFT", PAD_LEFT, 0, 0}, {"RIGHT", PAD_RIGHT, 0, 0},
    {"SUP", 0, 0, 100},         {"SDOWN", 0, 0, -100},    {"SLEFT", 0, -100, 0},
    {"SRIGHT", 0, 100, 0}, /* the stick */
};

static bool parse_controls(const char** text, DolPadState* pad)
{
    do {
        const size_t length = strcspn(*text, "+/ ");
        size_t i = 0;
        while (i < sizeof controls / sizeof *controls &&
               (strlen(controls[i].name) != length || memcmp(*text, controls[i].name, length)))
            ++i;
        if (i == sizeof controls / sizeof *controls) return false;
        pad->button |= controls[i].button;
        pad->stick_x += controls[i].x;
        pad->stick_y += controls[i].y;
        if (controls[i].button == PAD_L) pad->trigger_left = 255;
        if (controls[i].button == PAD_R) pad->trigger_right = 255;
        *text += length;
    } while (*(*text) == '+' && ++*text);
    return true;
}

bool pad_script(const char* text)
{
    while (*(text += strspn(text, " "))) {
        if (press_count == sizeof presses / sizeof *presses) return false;
        Press press = {.pad = {0}};
        if (text[0] == 'P' && text[1] >= '1' && text[1] <= '4' && text[2] == ':') {
            press.controller = text[1] - '1';
            text += 3;
        }
        char* end;
        press.start = strtod(text, &end);
        if (end == text || *end != ':') return false;
        text = end + 1;
        if (!parse_controls(&text, &press.pad)) return false;
        double hold = 0.15;
        if (*text == '/') {
            hold = strtod(text + 1, &end);
            if (end == text + 1) return false;
            text = end;
        }
        press.end = press.start + hold;
        presses[press_count++] = press;
        scripted[0] = scripted[press.controller] = true;
    }
    return true;
}

static void read_pads(Machine* m, DolPadState pads[4])
{
    for (int i = 0; i < 4; ++i) pads[i] = (DolPadState){.error = -1};
    if (m->video) m->video->read_pads(pads);
    if (!press_count) return;
    for (int i = 0; i < 4; ++i) {
        if (scripted[i] && pads[i].error) pads[i] = (DolPadState){0};
    }
    const double now = (double)m->cycles / CPU_HZ;
    for (size_t i = 0; i < press_count; ++i) {
        const DolPadState* press = &presses[i].pad;
        DolPadState* pad = &pads[presses[i].controller];
        if (now < presses[i].start || now >= presses[i].end) continue;
        pad->button |= press->button;
        if (press->stick_x) pad->stick_x = press->stick_x;
        if (press->stick_y) pad->stick_y = press->stick_y;
        if (press->trigger_left) pad->trigger_left = 255;
        if (press->trigger_right) pad->trigger_right = 255;
    }
}

static void answer(const DolPadState* pad, u8 reply[10])
{
    const u16 buttons = (pad->button & 0x1F7F) | BUTTON_USE_ORIGIN;
    const u8 bytes[10] = {
        buttons >> 8, (u8)buttons, (u8)(pad->stick_x + 128), (u8)(pad->stick_y + 128),
        (u8)(pad->substick_x + 128), (u8)(pad->substick_y + 128),
        pad->trigger_left, pad->trigger_right, pad->analog_a, pad->analog_b,
    };
    memcpy(reply, bytes, sizeof bytes);
}

static void set_no_reply(DolSiDevice* si, u32 channel, bool no_reply)
{
    const u32 bit = (u32)SI_ERROR_NO_REPLY << 8 * (3 - channel);
    const u32 status = read_be32(si->regs + DOL_SI_STATUS_OFF);
    write_be32(si->regs + DOL_SI_STATUS_OFF, no_reply ? status | bit : status & ~bit);
}

void pad_transfer(Machine* m)
{
    DolSiDevice* si = &m->si;
    const u32 control = read_be32(si->regs + DOL_SI_COMCSR_OFF);
    const u32 channel = control >> 1 & 3;
    u8* buffer = si->regs + DOL_SI_IO_BUFFER_OFF;
    DolPadState pads[4];
    read_pads(m, pads);

    const u8 command = buffer[0];
    bool replied = pads[channel].error == 0;
    if (replied && (command == COMMAND_TYPE || command == COMMAND_RESET)) {
        write_be32(buffer, CONTROLLER_TYPE);
    } else if (replied && (command == COMMAND_ORIGIN || command == COMMAND_CALIBRATE)) {
        answer(&(DolPadState){0}, buffer); /* the resting position */
    } else if (replied) {
        machine_stub(m, "SI: unknown controller command is not answered");
        replied = false;
    }
    set_no_reply(si, channel, !replied);
    write_be32(si->regs + DOL_SI_COMCSR_OFF, replied ? control & ~(u32)SI_COMERR : control | SI_COMERR);
}

void pad_poll(Machine* m)
{
    DolSiDevice* si = &m->si;
    const u32 poll = read_be32(si->regs + DOL_SI_POLL_OFF);
    if (!(poll & 0xF0)) return;
    DolPadState pads[4];
    read_pads(m, pads);
    u32 ready = 0;
    for (u32 i = 0; i < 4; ++i) {
        if (!(poll & 0x80u >> i)) continue;
        u8* registers = si->regs + i * 0xC; /* output, then two input words */
        set_no_reply(si, i, pads[i].error != 0);
        if (pads[i].error) {
            registers[4] |= 0x80;
            continue;
        }
        const u8 mode = registers[2] & 7;
        u8 r[10];
        answer(&pads[i], r);
        memcpy(registers + 4, r, 4);
        /* Four of the six analog values fit; the mode says which are shortened. */
#define PACK(a, b) (u8)(((a) & 0xF0) | (b) >> 4)
        const u8 tail[5][4] = {
            {r[4], r[5], PACK(r[6], r[7]), PACK(r[8], r[9])},
            {PACK(r[4], r[5]), r[6], r[7], PACK(r[8], r[9])},
            {PACK(r[4], r[5]), PACK(r[6], r[7]), r[8], r[9]},
            {r[4], r[5], r[6], r[7]},
            {r[4], r[5], r[8], r[9]},
        };
#undef PACK
        memcpy(registers + 8, tail[mode < 5 ? mode : 0], 4);
        ready |= 1u << i;
    }
    dol_si_latch_poll(si, ready);
    if (m->video) {
        for (u32 i = 0; i < 4; ++i) m->video->rumble(i, si->regs[i * 0xC + 3] & 3);
    }
}
