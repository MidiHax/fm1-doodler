/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * Harmony page (ENV), design §4.1.
 *
 * SELECT moves between the fields; ALGORITHM or OCT-/OCT+ change the value.
 * Key, mode, type and invert are armed and land with the next degree change
 * (a black key); while the transport is stopped they land at once. Quantize
 * applies immediately. */
#include "doodler.h"
#include <string.h>

enum { F_KEY, F_MODE, F_TYPE, F_INVERT, F_QUANTIZE, FIELDS };
static unsigned focus;
static const char *const labels[FIELDS] = {"KEY", "MODE", "TYPE", "INVERT", "QUANTIZE"};

static void enter(void)
{
    ui_clear();
    ui_header("HARMONY", UI_COLUMNS);
    for (unsigned f = 0; f < FIELDS; ++f) ui_print(2U + f, 0, labels[f], UI_ORANGE);
    ui_print(8, 0, "NOW", UI_ORANGE);
    ui_print(9, 0, "NEXT", UI_ORANGE);
    ui_print(11, 0, "BLACK KEYS: DEGREE", UI_DIM);
    ui_print(12, 0, "SEL+BLACK: TYPE", UI_DIM);
}

static int wrap(int v, int n) { return ((v % n) + n) % n; }

static void field(unsigned row, const char *text, int focused)
{
    ui_field(row, 9, text, focused);
    ui_clear_to_end(row, 9U + (unsigned)strlen(text));
}

static void chord_line(unsigned row, const struct dd_harmony *h, uint16_t color)
{
    char line[24], chord[DD_CHORD_NAME];
    dd_chord_name(h, chord);
    dd_degree_name(h, line);
    strcat(line, " ");
    strcat(line, chord);
    ui_print(row, 9, line, color);
    ui_clear_to_end(row, 9U + (unsigned)strlen(line));
}

static void update(const struct ui_input *in, int redraw)
{
    struct dd_harmony *h = &dd_seq.harmony;
    focus = ui_focus_move(focus, FIELDS, in);
    int step = ui_step(in);
    if (step) {
        switch (focus) {
        case F_KEY: dd_harmony_request_key(h, (unsigned)wrap(h->next.key + step, 12)); break;
        case F_MODE: dd_harmony_request_mode(h, (unsigned)wrap(h->next.mode + step, DD_MODES)); break;
        case F_TYPE: dd_harmony_request_type(h, (unsigned)wrap(h->next.type + step, DD_TYPES)); break;
        case F_INVERT: dd_harmony_request_invert(h, !h->next.invert); break;
        default: dd_harmony_set_quantize(h, (unsigned)wrap(h->now.quantize + step, DD_QUANTIZES)); break;
        }
        dd_harmony_settle();
        dd_preset.harmony = h->next;
    }
    if (!redraw) return;
    field(2, dd_key_name(&h->next), focus == F_KEY);
    field(3, dd_mode_names[h->next.mode], focus == F_MODE);
    field(4, dd_type_names[h->next.type], focus == F_TYPE);
    field(5, h->next.invert ? "ON" : "OFF", focus == F_INVERT);
    field(6, dd_quantize_names[h->now.quantize], focus == F_QUANTIZE);
    chord_line(8, h, UI_WHITE);
    if (dd_harmony_has_pending(h)) {
        static struct dd_harmony next;
        dd_harmony_init(&next, &h->next);
        chord_line(9, &next, UI_AMBER);
    } else {
        ui_print(9, 9, "-", UI_DIM);
        ui_clear_to_end(9, 10);
    }
}

const struct ui_page harmony_page = {enter, update, 0, 0};
