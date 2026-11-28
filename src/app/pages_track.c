/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * Track pages (EDIT), design §9.5: the selected track's engine and its
 * parameters, then its output. The PRESETS encoder picks the track, as on
 * every page; SELECT moves the focus and ALGORITHM or OCT-/OCT+ change the
 * value. Changes take effect at once (the engines watch their settings).
 * The list scrolls when it is longer than the screen. While the transport
 * runs, a value that modulation changes is followed by what plays, in pink
 * (§7.2). Pattern 0 is NZ (Perlin noise), with its own Pool and Lane. */
#include "doodler.h"
#include <stddef.h>
#include <string.h>

enum kind {
    K_NUMBER,   /* min..max */
    K_NAMES,    /* index into names */
    K_SIGNED,   /* int8 min..max, shown with a sign */
    K_NOTE,     /* MIDI note, shown as a name */
    K_PLUS1,    /* stored 0-based, shown 1-based (channel) */
    K_GATE,     /* motif gate: LEGATO, 5..100 in 5s */
    K_PATTERN,  /* NZ, or pattern 1..64, with its name */
    K_RHYTHM,   /* rhythm 1..64, with its name */
    K_PORTS,    /* USB, BLE, USB+BLE */
};
struct field {
    const char *label;
    uint8_t kind;
    int16_t min, max;
    const char *const *names;
    size_t offset; /* into struct dd_track */
};
#define AT(member) offsetof(struct dd_track, member)

static const char *const port_names[] = {"-", "USB", "BLE", "USB+BLE"};
static const char *const off_on[] = {"OFF", "ON"};

static const struct field engine_field = {"ENGINE", K_NAMES, 0, DD_ENGINES - 1, 0, AT(engine)};
static const struct field pad_fields[] = {
    {"POSITION", K_NUMBER, 0, 100, 0, AT(pad.position)},
    {"RANGE", K_NUMBER, 1, DD_PAD_NOTES, 0, AT(pad.range)},
    {"SPREAD", K_NAMES, 0, DD_SPREADS - 1, dd_spread_names, AT(pad.spread)},
    {"STRUM", K_NAMES, 0, DD_STRUMS - 1, dd_strum_names, AT(pad.strum)},
    {"QUANTIZE", K_NAMES, 0, DD_PAD_QUANTIZES - 1, dd_pad_quantize_names, AT(pad.quantize)},
    {"RETRIG", K_NAMES, 0, DD_RETRIGGERS - 1, dd_retrigger_names, AT(pad.retrigger)},
};
static const struct field drone_fields[] = {
    {"OCTAVE", K_NUMBER, 0, 6, 0, AT(drone.octave)},
    {"NOTES", K_NAMES, 0, DD_DRONE_NOTES - 1, dd_drone_notes_names, AT(drone.notes)},
    {"FOLLOW", K_NAMES, 0, DD_FOLLOWS - 1, dd_follow_names, AT(drone.follow)},
    {"CADENCE", K_NAMES, 0, DD_CADENCES - 1, dd_cadence_names, AT(drone.cadence)},
    {"GATE %", K_NUMBER, 5, 100, 0, AT(drone.gate)},
};
static const struct field motif_fields[] = {
    {"PATTERN", K_PATTERN, 0, DD_LIBRARY_LAST, 0, AT(motif.pattern)},
    {"NZ POOL", K_NAMES, 0, DD_POOLS - 1, dd_pool_names, AT(motif.pool)},
    {"NZ LANE", K_NUMBER, 0, 100, 0, AT(motif.lane)},
    {"OCTAVE", K_NUMBER, 0, 6, 0, AT(motif.octave)},
    {"STEP", K_NUMBER, 0, 15, 0, AT(motif.step)},
    {"PAT LEN", K_NUMBER, 1, DD_PATTERN_STEPS, 0, AT(motif.pattern_len)},
    {"VARIATN", K_NAMES, 0, DD_VARIATIONS - 1, dd_variation_names, AT(motif.variation)},
    {"RHYTHM", K_RHYTHM, 1, DD_LIBRARY_LAST, 0, AT(motif.rhythm)},
    {"RHY LEN", K_NUMBER, 1, DD_RHYTHM_BEATS, 0, AT(motif.rhythm_len)},
    {"DIVIDE", K_NAMES, 0, DD_DIVIDES - 1, dd_divide_names, AT(motif.divide)},
    {"GATE", K_GATE, 0, 100, 0, AT(motif.gate)},
    {"ACCENT", K_NAMES, 0, DD_ACCENTS - 1, dd_accent_names, AT(motif.accent)},
    {"VEL LOW %", K_NUMBER, 1, 100, 0, AT(motif.vel_low)},
    {"OFFSET", K_NUMBER, 0, 15, 0, AT(motif.offset)},
    {"PROB %", K_NUMBER, 0, 100, 0, AT(motif.probability)},
};
static const struct field output_fields[] = {
    {"CHANNEL", K_PLUS1, 0, 15, 0, AT(channel)},
    {"PORT", K_PORTS, 1, 3, port_names, AT(ports)},
    {"VELOCITY", K_NUMBER, 1, 127, 0, AT(velocity)},
    {"HUMANIZE", K_NUMBER, 0, 100, 0, AT(humanize)},
    {"SWING", K_NAMES, 0, 1, off_on, AT(swing)},
    {"MOD", K_NAMES, 0, 1, off_on, AT(mod)},
    {"TRANSPOSE", K_SIGNED, -24, 24, 0, AT(transpose)},
    {"LOW NOTE", K_NOTE, 0, 127, 0, AT(range_lo)},
    {"HIGH NOTE", K_NOTE, 0, 127, 0, AT(range_hi)},
};

enum { FIRST_ROW = 2, VALUE_COLUMN = 10 };

static struct dd_track *track(void) { return &dd_preset.track[dd_selected_track()]; }

static int get(const struct dd_track *t, const struct field *f)
{
    const uint8_t *p = (const uint8_t *)t + f->offset;
    return f->kind == K_SIGNED ? (int)*(const int8_t *)p : (int)*p;
}

static void set(struct dd_track *t, const struct field *f, int v)
{
    uint8_t *p = (uint8_t *)t + f->offset;
    if (f->kind == K_PATTERN) dd_motif_select_pattern(&t->motif, (unsigned)v);
    else if (f->kind == K_RHYTHM) dd_motif_select_rhythm(&t->motif, (unsigned)v);
    else if (f->kind == K_SIGNED) *(int8_t *)p = (int8_t)v;
    else *p = (uint8_t)v;
}

static void step(struct dd_track *t, const struct field *f, int d)
{
    int v = get(t, f);
    if (f->kind == K_GATE) {
        /* LEGATO (0), then 5..100 in steps of 5. */
        v = v == 0 ? (d > 0 ? 5 + 5 * (d - 1) : 0) : v + 5 * d;
        if (v < 5) v = 0;
    } else {
        v += d;
    }
    if (f->kind != K_GATE && v < f->min) v = f->min;
    if (v > f->max) v = f->max;
    set(t, f, v);
}

static void format(const struct dd_track *t, const struct field *f, char *out)
{
    int v = get(t, f);
    char *p = out;
    switch (f->kind) {
    case K_NAMES:
        strcpy(out, f == &engine_field ? (v == DD_PAD ? "PAD" : v == DD_DRONE ? "DRONE" : "MOTIF")
                                       : f->names[v <= f->max ? v : 0]);
        return;
    case K_PORTS: strcpy(out, f->names[v & 3]); return;
    case K_NOTE: dd_format_note(out, (uint8_t)v); return;
    case K_PLUS1: dd_format_uint(out, (uint32_t)v + 1U); return;
    case K_GATE:
        if (!v) { strcpy(out, "LEGATO"); return; }
        p += dd_format_uint(p, (uint32_t)v);
        strcpy(p, "%");
        return;
    case K_SIGNED:
        if (v > 0) *p++ = '+';
        if (v < 0) { *p++ = '-'; v = -v; }
        dd_format_uint(p, (uint32_t)v);
        return;
    case K_PATTERN:
    case K_RHYTHM: {
        if (!v) { strcpy(out, "NZ"); return; }
        p += dd_format_uint(p, (uint32_t)v);
        const char *name = f->kind == K_PATTERN ? (dd_pattern((unsigned)v) ? dd_pattern((unsigned)v)->name : "")
                                                : (dd_rhythm((unsigned)v) ? dd_rhythm((unsigned)v)->name : "");
        *p++ = ' ';
        strcpy(p, name);
        return;
    }
    default: dd_format_uint(out, (uint32_t)v); return;
    }
}

/* ---- One list page ---------------------------------------------------------- */
struct list { const struct field *f[20]; unsigned n; };
enum { VISIBLE = UI_ROWS - 1U - FIRST_ROW }; /* rows 2..13; row 14 is the hint */
static unsigned focus, top;
static unsigned last_track = 0xff, last_engine = 0xff;

static void draw_list(const char *title, const struct list *l, int focused_lists)
{
    struct dd_track *t = track();
    char head[20] = "";
    strcpy(head, title);
    strcat(head, " ");
    char num[4];
    dd_format_padded(num, dd_selected_track() + 1U, 2);
    strcat(head, num);
    ui_header(head, UI_COLUMNS);
    if (focus < top) top = focus;
    if (focus >= top + VISIBLE) top = focus - VISIBLE + 1U;
    if (l->n <= VISIBLE) top = 0;
    const struct dd_track *eff = &dd_seq.eff[dd_selected_track()];
    int running = dd_transport_running();
    unsigned shown = 0;
    for (unsigned i = top; i < l->n && shown < VISIBLE; ++i, ++shown) {
        unsigned row = FIRST_ROW + shown;
        char value[24], moved[24];
        format(t, l->f[i], value);
        value[UI_COLUMNS - VALUE_COLUMN] = 0;
        ui_print(row, 0, l->f[i]->label, UI_ORANGE);
        ui_clear_to_end(row, (unsigned)strlen(l->f[i]->label));
        ui_field(row, VALUE_COLUMN, value, focused_lists && i == focus);
        unsigned end = VALUE_COLUMN + (unsigned)strlen(value);
        if (running && get(eff, l->f[i]) != get(t, l->f[i]) && end + 2U < UI_COLUMNS) {
            format(eff, l->f[i], moved);
            moved[UI_COLUMNS - end - 1U] = 0;
            ui_print(row, end, " ", UI_PINK);
            ui_print(row, end + 1U, moved, UI_PINK);
            end += 1U + (unsigned)strlen(moved);
        }
        ui_clear_to_end(row, end);
    }
    for (unsigned row = FIRST_ROW + shown; row < UI_ROWS - 1U; ++row) ui_clear_to_end(row, 0);
}

static void update_list(const char *title, const struct list *l, const struct ui_input *in, int redraw)
{
    struct dd_track *t = track();
    focus = ui_focus_move(focus, l->n, in);
    if (focus >= l->n) focus = 0;
    int d = ui_step(in);
    if (d && l->n) step(t, l->f[focus], d);
    if (d || redraw || dd_selected_track() != last_track || t->engine != last_engine) {
        last_track = dd_selected_track();
        last_engine = t->engine;
        draw_list(title, l, 1);
    }
}

/* ---- Track page: engine and its settings -------------------------------------- */
static void engine_list(struct list *l)
{
    const struct dd_track *t = track();
    const struct field *fs = motif_fields;
    unsigned n = sizeof motif_fields / sizeof motif_fields[0];
    if (t->engine == DD_PAD) { fs = pad_fields; n = sizeof pad_fields / sizeof pad_fields[0]; }
    if (t->engine == DD_DRONE) { fs = drone_fields; n = sizeof drone_fields / sizeof drone_fields[0]; }
    l->n = 0;
    l->f[l->n++] = &engine_field;
    for (unsigned i = 0; i < n; ++i) l->f[l->n++] = &fs[i];
}

static void track_enter(void)
{
    ui_clear();
    focus = top = 0;
    last_track = last_engine = 0xff;
    ui_print(UI_ROWS - 1U, 0, "PRESETS: TRACK", UI_DIM);
}

static void track_update(const struct ui_input *in, int redraw)
{
    struct list l;
    engine_list(&l);
    update_list("TRACK", &l, in, redraw);
}

/* ---- Track Output page ----------------------------------------------------------- */
static void output_update(const struct ui_input *in, int redraw)
{
    struct list l;
    l.n = sizeof output_fields / sizeof output_fields[0];
    for (unsigned i = 0; i < l.n; ++i) l.f[i] = &output_fields[i];
    update_list("OUTPUT", &l, in, redraw);
}

const struct ui_page track_page = {track_enter, track_update, 0, 0};
const struct ui_page track_output_page = {track_enter, output_update, 0, 0};
