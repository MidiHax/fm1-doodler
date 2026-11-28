/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * Modulation pages (LFO button: LFOs, then Mod Matrix) and the Noise page
 * (ARP, after the editors). Design §7, §5.4.2, §9.5.
 *
 * LFOs: three rows per LFO, the last a preview of one cycle with a pink
 * cursor where the LFO is while the transport runs.
 *
 *    1 SINE      SYNC 16b       shape, FREE/SYNC, rate (beats or seconds)
 *      100% START   PAT  1      probability, phase reset, pattern (PATTERN)
 *    ▁▂▄▆▇▇▆▄▂▁ ...             one cycle
 *
 * Mod Matrix: the 16 slots as a list, `01 LFO1>T03 POS  40%`, dim when off.
 * SELECT picks a slot, ALGORITHM or OCT-/OCT+ turn it on or off, and KNOB
 * 1-4 set its source, destination (past CC the CC numbers follow), track
 * and amount. (Design §9.5 had PLAY open a slot editor; the knobs do the
 * same without leaving the list, and PLAY stays the transport.)
 *
 * Noise: X, Zoom, Ruff and Persistence (KNOB 1-4 too), the selected track's
 * Lane and Pool, and every NZ track's current pattern as a bar strip. */
#include "doodler.h"
#include <string.h>

static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* A bar for a value 0..1000. */
static char bar(int v) { return UI_BAR(1 + clamp(v, 0, 1000) * 6 / 1000); }

static void text_field(unsigned row, unsigned column, const char *text, int focused, int width)
{
    ui_field(row, column, text, focused);
    for (unsigned x = column + (unsigned)strlen(text); x < column + (unsigned)width; ++x) ui_print(row, x, " ", UI_BLUE);
}

/* ---- LFOs -------------------------------------------------------------------- */
enum { L_SHAPE, L_SYNC, L_RATE, L_PROB, L_RESET, L_PATTERN, LFO_FIELDS };
static unsigned lfo_focus;

static void format_rate(const struct dd_lfo *l, char *out)
{
    if (l->sync) {
        strcpy(out, dd_lfo_sync_names[l->rate < DD_LFO_SYNC_RATES ? l->rate : 0]);
        strcat(out, "b");
        return;
    }
    unsigned n = dd_format_uint(out, l->rate / 10U);
    out[n++] = '.';
    out[n++] = (char)('0' + l->rate % 10U);
    out[n++] = 's';
    out[n] = 0;
}

/* Free rates step by 0.1 s up to 2 s, 0.5 s up to 10 s, then 1 s. */
static unsigned step_free(unsigned rate, int d)
{
    for (int i = 0; i < (d < 0 ? -d : d); ++i) {
        unsigned unit = d > 0 ? (rate < 20U ? 1U : rate < 100U ? 5U : 10U) : (rate <= 20U ? 1U : rate <= 100U ? 5U : 10U);
        rate = d > 0 ? rate + unit : rate - unit;
        if (d > 0 && rate % unit) rate -= rate % unit;
    }
    return (unsigned)clamp((int)rate, DD_LFO_FREE_MIN, DD_LFO_FREE_MAX);
}

static void step_rate(struct dd_lfo *l, int d)
{
    if (l->sync) l->rate = (uint16_t)clamp((int)l->rate + d, 0, DD_LFO_SYNC_RATES - 1);
    else l->rate = (uint16_t)step_free(l->rate, d);
}

static void step_lfo(struct dd_lfo *l, unsigned field, int d)
{
    switch (field) {
    case L_SHAPE: l->shape = (uint8_t)((l->shape + DD_LFO_SHAPES + (unsigned)(d % (int)DD_LFO_SHAPES)) % DD_LFO_SHAPES); break;
    case L_SYNC:
        if ((d > 0) == !!l->sync) break;
        l->sync = (uint8_t)(d > 0);
        l->rate = l->sync ? 7U : 20U; /* 4 beats, or 2.0 s */
        break;
    case L_RATE: step_rate(l, d); break;
    case L_PROB: l->probability = (uint8_t)clamp(l->probability + d, 1, 100); break;
    case L_RESET: l->reset = (uint8_t)(d > 0); break;
    default: l->pattern = (uint8_t)clamp(l->pattern + d, 1, DD_LIBRARY_LAST); break;
    }
}

/* Where LFO n is in its cycle, 0..19, or -1 while stopped. */
static int lfo_cursor(unsigned n)
{
    if (!dd_transport_running()) return -1;
    const struct dd_lfo *l = &dd_preset.lfo[n];
    const struct dd_lfo_state *s = &dd_seq.mod.lfo[n];
    if (l->sync) {
        uint32_t period = dd_lfo_sync_ticks[l->rate < DD_LFO_SYNC_RATES ? l->rate : 0];
        return (int)((s->pos % period) * 20U / period);
    }
    return (int)(((uint64_t)s->phase * 20U) >> 32);
}

static void draw_lfo(unsigned n)
{
    const struct dd_lfo *l = &dd_preset.lfo[n];
    unsigned r = 1U + 3U * n, f = lfo_focus;
    char text[12];
    text[0] = (char)('1' + n);
    text[1] = 0;
    ui_print(r, 0, text, UI_PURPLE);
    ui_print(r, 1, " ", UI_BLUE);
    text_field(r, 2, dd_lfo_shape_names[l->shape % DD_LFO_SHAPES], f == n * LFO_FIELDS + L_SHAPE, 8);
    text_field(r, 10, l->sync ? "SYNC" : "FREE", f == n * LFO_FIELDS + L_SYNC, 5);
    format_rate(l, text);
    text_field(r, 15, text, f == n * LFO_FIELDS + L_RATE, 5);

    ui_print(r + 1U, 0, "  ", UI_BLUE);
    unsigned k = dd_format_uint(text, l->probability);
    strcpy(text + k, "%");
    text_field(r + 1U, 2, text, f == n * LFO_FIELDS + L_PROB, 5);
    text_field(r + 1U, 7, l->reset ? "START" : "FREE", f == n * LFO_FIELDS + L_RESET, 6);
    ui_print(r + 1U, 13, "PAT ", l->shape == DD_LFO_PATTERN ? UI_ORANGE : UI_DIM);
    dd_format_padded(text, l->pattern, 2);
    if (l->shape == DD_LFO_PATTERN || f == n * LFO_FIELDS + L_PATTERN)
        text_field(r + 1U, 17, text, f == n * LFO_FIELDS + L_PATTERN, 3);
    else {
        ui_print(r + 1U, 17, text, UI_DIM);
        ui_clear_to_end(r + 1U, 19);
    }

    /* One cycle, drawn by the LFO code itself with a fixed seed. */
    struct dd_lfo_state s;
    dd_lfo_reset(&s, 1, 1);
    const struct dd_pattern *pattern = l->shape == DD_LFO_PATTERN ? dd_pattern(l->pattern) : 0;
    int cursor = lfo_cursor(n), bipolar = l->shape == DD_LFO_SINE;
    for (unsigned x = 0; x < 20U; ++x) {
        int v = dd_lfo_step(&s, l->shape, 20, 0, 100, pattern);
        char c[2] = {bar(bipolar ? (v + 1000) / 2 : v), 0};
        ui_print(r + 2U, x, c, (int)x == cursor ? UI_PINK : UI_ACCENT);
    }
}

static void lfo_enter(void)
{
    ui_clear();
    ui_header("LFOS", UI_COLUMNS);
    ui_print(14, 0, "K1-K4: LFO 1-4 RATE", UI_DIM);
}

static void lfo_update(const struct ui_input *in, int redraw)
{
    lfo_focus = ui_focus_move(lfo_focus, DD_LFOS * LFO_FIELDS, in);
    int d = ui_step(in);
    if (d) step_lfo(&dd_preset.lfo[lfo_focus / LFO_FIELDS], lfo_focus % LFO_FIELDS, d);
    for (unsigned k = 0; k < DD_LFOS; ++k) {
        int e = in->encoders[ENC_KNOB1 + k];
        if (e) step_rate(&dd_preset.lfo[k], e);
    }
    if (!redraw) return;
    for (unsigned n = 0; n < DD_LFOS; ++n) draw_lfo(n);
}

/* ---- Mod Matrix ----------------------------------------------------------------- */
enum { LIST_ROWS = 12 };
static unsigned slot_focus, slot_top;

/* Destination index for KNOB 2: the named ones, then CC 0..119. */
static unsigned dest_index(const struct dd_mod_slot *s)
{
    return s->dest == DD_DST_CC ? DD_DST_CC + s->cc : s->dest;
}

static void set_dest_index(struct dd_mod_slot *s, int i)
{
    i = clamp(i, 0, DD_DST_CC + DD_MOD_CC_MAX);
    if (i >= (int)DD_DST_CC) {
        s->dest = DD_DST_CC;
        s->cc = (uint8_t)(i - DD_DST_CC);
        if (s->track == DD_MOD_ALL_TRACKS) s->track = (uint8_t)dd_selected_track(); /* a CC needs a channel */
    } else {
        s->dest = (uint8_t)i;
    }
}

static void format_dest(const struct dd_mod_slot *s, char *out)
{
    if (s->dest == DD_DST_CC) { /* CC74, C119: 4 characters */
        out[0] = 'C';
        if (s->cc >= 100U) dd_format_padded(out + 1, s->cc, 3);
        else {
            out[1] = 'C';
            dd_format_padded(out + 2, s->cc, 2);
        }
        return;
    }
    strcpy(out, dd_dest_names[s->dest < DD_DESTS ? s->dest : 0]);
}

static void format_target(const struct dd_mod_slot *s, char *out)
{
    if (s->dest < DD_DST_FIRST_TRACK) { strcpy(out, "GLB"); return; }
    if (s->track == DD_MOD_ALL_TRACKS) { strcpy(out, "ALL"); return; }
    out[0] = 'T';
    dd_format_padded(out + 1, s->track + 1U, 2);
}

static void pad_to(char *s, unsigned width)
{
    unsigned n = (unsigned)strlen(s);
    while (n < width) s[n++] = ' ';
    s[width] = 0;
}

static void draw_slot_row(unsigned row, unsigned i)
{
    const struct dd_mod_slot *s = &dd_preset.mod[i];
    char line[24], part[12];
    dd_format_padded(line, i + 1U, 2);
    strcat(line, " ");
    strcpy(part, dd_source_names[s->source < DD_SOURCES ? s->source : 0]);
    pad_to(part, 4);
    strcat(line, part);
    strcat(line, ">");
    format_target(s, part);
    strcat(line, part);
    strcat(line, " ");
    format_dest(s, part);
    pad_to(part, 4);
    strcat(line, part); /* 16 columns so far; the amount ends at 20 */
    char amount[8];
    unsigned n = dd_format_uint(amount, s->amount);
    amount[n++] = '%';
    amount[n] = 0;
    while (strlen(line) + strlen(amount) < UI_COLUMNS) strcat(line, " ");
    strcat(line, amount);
    int selected = i == slot_focus;
    uint16_t ink = s->on ? (dd_seq.mod_all ? UI_WHITE : UI_AMBER) : UI_DIM;
    ui_print_colors(row, 0, line, selected ? UI_BLACK : ink, selected ? UI_BLUE : UI_BLACK);
}

static void matrix_footer_item(unsigned knob, const char *label, const char *value)
{
    unsigned row = 13U + knob / 2U, col = knob % 2U ? 10U : 0U;
    char text[12] = {'K', (char)('1' + knob), ' ', 0};
    strcat(text, label);
    if (*label) strcat(text, " ");
    ui_print(row, col, text, UI_ORANGE);
    unsigned c = col + (unsigned)strlen(text);
    char v[12];
    strcpy(v, value);
    v[col + 10U - c] = 0;
    ui_print(row, c, v, UI_BLUE);
    for (unsigned x = c + (unsigned)strlen(v); x < col + 10U; ++x) ui_print(row, x, " ", UI_BLUE);
}

static void matrix_enter(void)
{
    ui_clear();
    ui_row_style(13, UI_BLACK, 1, UI_DIM);
}

static void matrix_update(const struct ui_input *in, int redraw)
{
    slot_focus = ui_focus_move(slot_focus, DD_MOD_SLOTS, in);
    struct dd_mod_slot *s = &dd_preset.mod[slot_focus];
    int d = ui_step(in);
    if (d) s->on = (uint8_t)(d > 0);
    int k1 = in->encoders[ENC_KNOB1], k2 = in->encoders[ENC_KNOB2];
    int k3 = in->encoders[ENC_KNOB3], k4 = in->encoders[ENC_KNOB4];
    if (k1) s->source = (uint8_t)clamp(s->source + k1, 0, DD_SOURCES - 1);
    if (k2) set_dest_index(s, (int)dest_index(s) + k2);
    if (k3) {
        /* Tracks 1..16, then ALL (not for a CC). */
        int t = s->track == DD_MOD_ALL_TRACKS ? (int)DD_TRACKS : s->track;
        t = clamp(t + k3, 0, s->dest == DD_DST_CC ? DD_TRACKS - 1 : DD_TRACKS);
        s->track = (uint8_t)(t == (int)DD_TRACKS ? DD_MOD_ALL_TRACKS : (unsigned)t);
    }
    if (k4) s->amount = (uint8_t)clamp(s->amount + k4, 0, 100);
    if (!redraw) return;

    ui_header("MOD MATRIX", 12);
    ui_print_colors(0, 12, dd_seq.mod_all ? "  ALL ON" : " ALL OFF", dd_seq.mod_all ? UI_GREEN : UI_AMBER, UI_PANEL);
    if (slot_focus < slot_top) slot_top = slot_focus;
    if (slot_focus >= slot_top + LIST_ROWS) slot_top = slot_focus - LIST_ROWS + 1U;
    for (unsigned r = 0; r < LIST_ROWS; ++r) draw_slot_row(1U + r, slot_top + r);
    char v[12];
    strcpy(v, dd_source_names[s->source < DD_SOURCES ? s->source : 0]);
    matrix_footer_item(0, "", v);
    format_dest(s, v);
    matrix_footer_item(1, "", v);
    format_target(s, v);
    matrix_footer_item(2, "", v);
    unsigned n = dd_format_uint(v, s->amount);
    strcpy(v + n, "%");
    matrix_footer_item(3, s->on ? "ON" : "OFF", v);
}

/* ---- Noise ----------------------------------------------------------------------- */
enum { N_X, N_ZOOM, N_RUFF, N_PERSIST, N_LANE, N_POOL, NOISE_FIELDS };
static unsigned noise_focus;
static const char *const noise_labels[4] = {"X", "ZOOM", "RUFF", "PERSIST"};

static int nz_track(const struct dd_track *t) { return t->engine == DD_MOTIF && t->motif.pattern == DD_PATTERN_NZ; }

static void noise_enter(void)
{
    ui_clear();
    ui_header("NOISE", UI_COLUMNS);
    ui_row_style(7, UI_BLACK, 1, UI_DIM);
}

static void noise_update(const struct ui_input *in, int redraw)
{
    struct dd_preset *p = &dd_preset;
    struct dd_track *t = &p->track[dd_selected_track()];
    int nz = nz_track(t);
    noise_focus = ui_focus_move(noise_focus, nz ? NOISE_FIELDS : N_LANE, in);
    if (noise_focus >= (nz ? NOISE_FIELDS : (unsigned)N_LANE)) noise_focus = 0;
    int d = ui_step(in);
    int k[4] = {in->encoders[ENC_KNOB1], in->encoders[ENC_KNOB2], in->encoders[ENC_KNOB3], in->encoders[ENC_KNOB4]};
    if (d && noise_focus < 4U) k[noise_focus] += d; /* ALGORITHM edits the focused one */
    if (k[0]) p->noise_x = (uint16_t)clamp(p->noise_x + 4 * k[0], 0, DD_NOISE_X_MAX);
    if (k[1]) p->noise_zoom = (uint8_t)clamp(p->noise_zoom + k[1], 0, 100);
    if (k[2]) p->noise_ruff = (uint8_t)clamp(p->noise_ruff + k[2], 0, 100);
    if (k[3]) p->noise_persistence = (uint8_t)clamp(p->noise_persistence + k[3], 0, 100);
    if (d && noise_focus == N_LANE) t->motif.lane = (uint8_t)clamp(t->motif.lane + d, 0, 100);
    if (d && noise_focus == N_POOL) t->motif.pool = (uint8_t)clamp(t->motif.pool + d, 0, DD_POOLS - 1);
    if (!redraw) return;

    char v[16];
    const unsigned values[4] = {p->noise_x, p->noise_zoom, p->noise_ruff, p->noise_persistence};
    for (unsigned i = 0; i < 4U; ++i) {
        ui_print(1U + i, 0, noise_labels[i], UI_ORANGE);
        ui_clear_to_end(1U + i, (unsigned)strlen(noise_labels[i]));
        dd_format_uint(v, values[i]);
        text_field(1U + i, 9, v, noise_focus == i, 5);
    }
    char label[12] = "LANE T";
    dd_format_padded(label + 6, dd_selected_track() + 1U, 2);
    if (nz) {
        ui_print(5, 0, label, UI_ORANGE);
        ui_clear_to_end(5, 8);
        dd_format_uint(v, t->motif.lane);
        text_field(5, 9, v, noise_focus == N_LANE, 5);
        memcpy(label, "POOL", 4);
        ui_print(6, 0, label, UI_ORANGE);
        ui_clear_to_end(6, 8);
        text_field(6, 9, dd_pool_names[t->motif.pool % DD_POOLS], noise_focus == N_POOL, 10);
    } else {
        ui_print(5, 0, "T", UI_DIM);
        ui_print(5, 1, label + 6, UI_DIM);
        ui_print(5, 3, " IS NOT NZ", UI_DIM);
        ui_clear_to_end(5, 13);
        ui_clear_to_end(6, 0);
    }

    /* Every NZ track's pattern as it plays (modulated while running). */
    const struct dd_noise base = {p->noise_x, p->noise_zoom, p->noise_ruff, p->noise_persistence};
    int running = dd_transport_running();
    const struct dd_noise *noise = running ? &dd_seq.noise : &base;
    unsigned row = 8;
    for (unsigned i = 0; i < DD_TRACKS && row < UI_ROWS; ++i) {
        const struct dd_track *e = running ? &dd_seq.eff[i] : &p->track[i];
        if (!nz_track(&p->track[i])) continue;
        char line[24];
        dd_format_padded(line, i + 1U, 2);
        line[2] = ' ';
        unsigned len = e->motif.pattern_len ? e->motif.pattern_len : 1U;
        for (unsigned s = 0; s < DD_PATTERN_STEPS; ++s)
            line[3 + s] = s < len ? UI_BAR(1 + (dd_noise_value(noise, e->motif.lane, s) - 1U) * 6U / 15U) : ' ';
        line[19] = 0;
        ui_print(row, 0, line, i == dd_selected_track() ? UI_PINK : UI_ACCENT);
        ++row;
    }
    while (row < UI_ROWS) ui_clear_to_end(row++, 0);
}

const struct ui_page lfo_page = {lfo_enter, lfo_update, 0, 0};
const struct ui_page matrix_page = {matrix_enter, matrix_update, 0, 0};
const struct ui_page noise_page = {noise_enter, noise_update, 0, 0};
