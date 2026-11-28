/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * MIDI In page (FX), design §10, §6.3:
 *
 *    MIDI IN
 *    CONTROL CH  16        notes, CCs (Appendix F), Program Change
 *    TRANSPOSE   OFF       notes from C major into the key and mode
 *    KEYBOARD    WHT+BLK   WHITE, WHT+BLK, KEY, KEY+
 *    PROG CHANGE ON
 *    THRU        OFF       other channels from TRS and BLE to USB
 *    HARMONY OUT OFF       key, mode, type, degree as CCs
 *
 *    LAST IN               the last channel message, and its input
 *    USB CH16 CC 20 64
 *    VEL  787  WHEEL    0  the MIDI mod sources (§7.1)
 *    BEND   0  PRESS    0
 *
 * SELECT moves between the fields; ALGORITHM or OCT-/OCT+ change them.
 * They are part of the preset. */
#include "doodler.h"
#include <string.h>

enum { F_CONTROL, F_TRANSPOSE, F_KEYBOARD, F_PROGRAM, F_THRU, F_HARMONY, FIELDS };
static unsigned focus;

static void enter(void)
{
    ui_clear();
    ui_header("MIDI IN", UI_COLUMNS);
    static const char *const label[FIELDS] = {"CONTROL CH", "TRANSPOSE", "KEYBOARD", "PROG CHANGE", "THRU",
                                              "HARMONY OUT"};
    for (unsigned i = 0; i < FIELDS; ++i) ui_print(2U + i, 0, label[i], UI_ORANGE);
    ui_print(9, 0, "LAST IN", UI_ACCENT);
}

/* OFF, 1..16 as 0xff, 0..15, stepped. */
static uint8_t step_channel(uint8_t c, int step)
{
    int v = c > 15U ? 0 : (int)c + 1;
    v += step;
    v = v < 0 ? 0 : v > 16 ? 16 : v;
    return (uint8_t)(v ? v - 1 : 0xff);
}

static void field(unsigned row, const char *text, int focused)
{
    ui_field(row, 12, text, focused);
    ui_clear_to_end(row, 12U + (unsigned)strlen(text));
}

static void channel_text(char *out, uint8_t c)
{
    if (c > 15U) strcpy(out, "OFF");
    else dd_format_uint(out, c + 1U);
}

static void source_value(unsigned row, unsigned column, const char *label, int value)
{
    char text[12];
    ui_print(row, column, label, UI_ORANGE);
    unsigned n = dd_format_uint(text + 1, (unsigned)(value < 0 ? -value : value));
    text[0] = value < 0 ? '-' : ' ';
    char pad[8] = "     ";
    pad[5U - (n + 1U > 5U ? 5U : n + 1U)] = 0;
    ui_print(row, column + (unsigned)strlen(label), pad, UI_BLUE);
    ui_print(row, column + (unsigned)strlen(label) + (unsigned)strlen(pad), text, UI_BLUE);
}

static void update(const struct ui_input *in, int redraw)
{
    struct dd_preset *p = &dd_preset;
    focus = ui_focus_move(focus, FIELDS, in);
    int step = ui_step(in);
    if (step) {
        switch (focus) {
        case F_CONTROL: p->control_channel = step_channel(p->control_channel, step); break;
        case F_TRANSPOSE: p->transpose_channel = step_channel(p->transpose_channel, step); break;
        case F_KEYBOARD: {
            int k = (int)p->keyboard_mode + step;
            p->keyboard_mode = (uint8_t)(k < 0 ? 0 : k >= (int)DD_KB_MODES ? DD_KB_MODES - 1 : k);
            break;
        }
        case F_PROGRAM: p->program_change = (uint8_t)(step > 0); break;
        case F_THRU: p->thru = (uint8_t)(step > 0); break;
        default: p->harmony_out = (uint8_t)(step > 0); break;
        }
    }
    if (!redraw) return;
    char text[24];
    channel_text(text, p->control_channel);
    field(2, text, focus == F_CONTROL);
    channel_text(text, p->transpose_channel);
    if (p->transpose_channel <= 15U && p->transpose_channel == p->control_channel) strcat(text, " =CTL");
    field(3, text, focus == F_TRANSPOSE);
    field(4, dd_keyboard_names[p->keyboard_mode % DD_KB_MODES], focus == F_KEYBOARD);
    field(5, p->program_change ? "ON" : "OFF", focus == F_PROGRAM);
    field(6, p->thru ? "ON" : "OFF", focus == F_THRU);
    field(7, p->harmony_out ? "ON" : "OFF", focus == F_HARMONY);

    uint8_t m[3];
    unsigned source, n = dd_input_last(m, &source);
    if (n) {
        static const char *const port[3] = {"TRS ", "USB ", "BLE "};
        static const char *const kind[8] = {"OFF ", "ON  ", "PAT ", "CC  ", "PC  ", "AT  ", "BEND", "SYS "};
        char *t = text;
        strcpy(t, source < 3U ? port[source] : "?   ");
        strcat(t, "CH");
        dd_format_padded(t + strlen(t), (m[0] & 15U) + 1U, 2);
        strcat(t, " ");
        strcat(t, kind[(m[0] >> 4) & 7U]);
        for (unsigned i = 1; i < n; ++i) {
            strcat(t, " ");
            dd_format_uint(t + strlen(t), m[i]);
        }
        ui_print(10, 0, text, UI_WHITE);
        ui_clear_to_end(10, (unsigned)strlen(text));
    } else {
        ui_print(10, 0, "-", UI_DIM);
        ui_clear_to_end(10, 1);
    }
    const int16_t *src = dd_seq.mod.midi;
    source_value(12, 0, "VEL", src[0]);
    source_value(12, 10, "WHEEL", src[1]);
    source_value(13, 0, "BEND", src[2]);
    source_value(13, 10, "PRESS", src[3]);
}

const struct ui_page midi_in_page = {enter, update, 0, 0};
