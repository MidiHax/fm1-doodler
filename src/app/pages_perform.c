/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * Perform page (HOME), design §9.3:
 *
 *    PERFORM  120.0 RUN    header: BPM, RUN/STOP (EXT with an external clock), M in mute mode
 *    C  MAJOR  II  DMI     key, mode, degree, chord (amber while pending)
 *    P03* SEQ1 A3/8 012.3  preset, song position (or BAR), bar.beat
 *    01 MOT >  09 MOT .    tracks: > playing . paused * armed (stopped)
 *    ...                   m muted; selected track inverted; Mod off dimmed
 *    K1 OCT 4  K2 PAT 1    knob footer for the selected track (§9.4)
 *    K3 RHY 1  K4 DIV 1/8
 *
 * The keys and PLAY work from every page (keys.c). Here, KNOB 1..4 edit the
 * selected track's footer settings; while running, a modulated value is
 * shown as it plays, in pink. */
#include "doodler.h"
#include <string.h>

/* Four columns on the harmony row; the Harmony page shows the full names. */
const char *const ui_mode_short[DD_MODES] = {
    "MAJ", "DOR", "PHR", "LYD", "MIX", "MIN", "LOC", "HMIN",
    "MMIN", "HUNG", "PMAJ", "PMIN", "BLUE", "WT", "DIM", "CHR"};

static char *put(char *p, const char *s)
{
    while (*s) *p++ = *s++;
    return p;
}

static void put_uint(char *out, unsigned v, unsigned width)
{
    char digits[12];
    dd_format_padded(digits, v, width);
    strcpy(out, digits);
}

static void enter(void)
{
    ui_clear();
    ui_row_style(3, UI_BLACK, 1, UI_DIM);
    ui_row_style(12, UI_BLACK, 1, UI_DIM);
}

static void draw_header(void)
{
    ui_header("PERFORM", 8);
    char bpm[8];
    unsigned b = dd_clock_bpm10(), n;
    if (b) {
        n = dd_format_uint(bpm, b / 10U);
        bpm[n++] = '.';
        bpm[n++] = (char)('0' + b % 10U);
        bpm[n] = 0;
    } else {
        memcpy(bpm, "---.-", 6); /* an external clock, and no ticks arriving */
        n = 5;
    }
    char text[8] = "     ";
    memcpy(text + 5U - (n > 5U ? 5U : n), bpm, n > 5U ? 5U : n);
    text[5] = 0;
    ui_print_colors(0, 8, text, UI_WHITE, UI_PANEL);
    int run = dd_transport_running();
    if (dd_clock_external()) /* EXT: green while running, amber with no clock */
        ui_print_colors(0, 14, "EXT ", run ? UI_GREEN : b ? UI_DIM : UI_AMBER, UI_PANEL);
    else
        ui_print_colors(0, 14, run ? "RUN " : "STOP", run ? UI_GREEN : UI_DIM, UI_PANEL);
    ui_print_colors(0, 18, " ", UI_BLACK, UI_PANEL);
    ui_print_colors(0, 19, dd_mute_mode() ? "M" : " ", UI_AMBER, UI_PANEL);
}

static void draw_harmony(void)
{
    const struct dd_harmony *h = &dd_seq.harmony;
    int pending = dd_harmony_has_pending(h);
    /* While a change is pending, show what will land, in amber. */
    static struct dd_harmony shown;
    const struct dd_harmony *d = h;
    if (pending) {
        dd_harmony_init(&shown, &h->next);
        d = &shown;
    }
    /* "Bb MIN  vii° Bm7b5": key 0-1, mode 3-6, numeral 8-11, chord 13-19. */
    char line[24], chord[DD_CHORD_NAME], deg[DD_DEGREE_NAME];
    memset(line, ' ', sizeof line);
    const char *key = dd_key_name(&d->now);
    memcpy(line, key, strlen(key));
    const char *mode = ui_mode_short[d->now.mode];
    memcpy(line + 3, mode, strlen(mode));
    dd_degree_name(d, deg);
    memcpy(line + 8, deg, strlen(deg));
    dd_chord_name(d, chord);
    size_t cn = strlen(chord);
    memcpy(line + 13, chord, cn > 7U ? 7U : cn);
    line[20] = 0;
    ui_print(1, 0, line, pending ? UI_AMBER : UI_WHITE);
}

static void draw_position(void)
{
    /* "P03*       BAR 012.3": the preset (* = unsaved edits), then bar.beat.
     * While a song is armed or plays: "P03* SEQ1 A3/8 012.3", the sequence,
     * then section, step and the section's steps (green while playing,
     * amber while armed or ending). */
    char line[24], *p = line;
    unsigned preset = dd_store_current();
    *p++ = 'P';
    *p++ = (char)('0' + preset / 10U);
    *p++ = (char)('0' + preset % 10U);
    *p++ = dd_store_dirty() ? '*' : ' ';
    *p = 0;
    ui_print(2, 0, line, UI_DIM);
    const struct dd_song *g = &dd_seq.song;
    const struct dd_chord_seq *s = dd_chord_seq(g->state == DD_SONG_ARMED ? dd_preset.armed_sequence : g->number);
    p = line;
    if (g->state != DD_SONG_OFF && s) {
        p = put(p, " SEQ");
        *p++ = (char)('0' + (g->state == DD_SONG_ARMED ? dd_preset.armed_sequence : g->number));
        *p++ = ' ';
        if (g->state == DD_SONG_ARMED) {
            p = put(p, "ARM ");
        } else {
            unsigned section = s->slot[g->slot].section % DD_SECTIONS, n = dd_section_length(s, section);
            *p++ = (char)('A' + section);
            *p++ = (char)('1' + g->step % 9U);
            *p++ = '/';
            *p++ = (char)('0' + n % 10U);
        }
        *p++ = ' ';
    } else {
        p = put(p, "       BAR "); /* 11 columns, as above */
    }
    *p = 0;
    uint16_t ink = g->state == DD_SONG_PLAYING ? UI_GREEN : g->state == DD_SONG_OFF ? UI_DIM : UI_AMBER;
    ui_print(2, 4, line, ink);
    unsigned bar, beat;
    dd_transport_position(&bar, &beat);
    char num[12];
    put_uint(num, bar % 1000U, 3);
    p = line;
    p = put(p, num);
    *p++ = '.';
    *p++ = (char)('0' + beat % 10U);
    *p = 0;
    ui_print(2, 15, line, UI_DIM);
}

static void draw_tracks(void)
{
    int running = dd_transport_running();
    for (unsigned i = 0; i < DD_TRACKS; ++i) {
        const struct dd_track *t = &dd_preset.track[i];
        unsigned row = 4U + i % 8U, col = i < 8U ? 0U : 10U;
        char cell[10];
        cell[0] = (char)('0' + (i + 1U) / 10U);
        cell[1] = (char)('0' + (i + 1U) % 10U);
        cell[2] = ' ';
        memcpy(cell + 3, dd_engine_short[t->engine], 3);
        cell[6] = ' ';
        cell[7] = t->mute ? 'M' : !t->play ? '.' : running ? '>' : '*';
        cell[8] = ' ';
        cell[9] = 0;
        int sel = i == dd_selected_track();
        uint16_t ink = t->mod ? UI_WHITE : UI_DIM;
        if (t->play && !t->mute) ink = t->mod ? UI_GREEN : UI_DIM;
        ui_print_colors(row, col, cell, sel ? UI_BLACK : ink, sel ? UI_BLUE : UI_BLACK);
    }
}

/* One knob's slot in the footer (§9.4): 10 columns, "K1 OCT 4" or, where
 * the value names itself, "K3 R+CLOSE". */
static void footer_item(unsigned knob, const char *label, const char *value, int modulated)
{
    unsigned row = 13U + knob / 2U, col = knob % 2U ? 10U : 0U;
    char text[11] = {'K', (char)('1' + knob), ' ', 0};
    ui_print(row, col, text, UI_ORANGE);
    unsigned c = col + 3U;
    if (*label) {
        ui_print(row, c, label, UI_ORANGE);
        c += (unsigned)strlen(label) + 1U;
        ui_print(row, c - 1U, " ", UI_ORANGE);
    }
    unsigned room = col + 10U - c, n = (unsigned)strlen(value);
    memcpy(text, value, n > room ? room : n);
    text[n > room ? room : n] = 0;
    ui_print(row, c, text, modulated ? UI_PINK : UI_BLUE);
    for (unsigned x = c + (unsigned)strlen(text); x < col + 10U; ++x) ui_print(row, x, " ", UI_BLUE);
}

/* The values shown are what plays: while the transport runs, a modulated
 * one is shown in pink (§7.2). */
static void draw_footer(void)
{
    const struct dd_track *base = &dd_preset.track[dd_selected_track()];
    const struct dd_track *t = dd_transport_running() ? &dd_seq.eff[dd_selected_track()] : base;
    char a[12], b[12];
    if (base->engine == DD_PAD) {
        const struct dd_pad *p = &t->pad, *q = &base->pad;
        dd_format_uint(a, p->position);
        dd_format_uint(b, p->range);
        footer_item(0, "POS", a, p->position != q->position);
        footer_item(1, "RNG", b, p->range != q->range);
        footer_item(2, "", dd_spread_names[p->spread % DD_SPREADS], p->spread != q->spread);
        footer_item(3, "ST", dd_strum_names[p->strum % DD_STRUMS], p->strum != q->strum);
    } else if (base->engine == DD_DRONE) {
        const struct dd_drone *d = &t->drone, *e = &base->drone;
        dd_format_uint(a, d->octave);
        footer_item(0, "OCT", a, d->octave != e->octave);
        footer_item(1, "", dd_drone_notes_names[d->notes % DD_DRONE_NOTES], d->notes != e->notes);
        footer_item(2, "", dd_cadence_names[d->cadence % DD_CADENCES], d->cadence != e->cadence);
        footer_item(3, "", dd_follow_names[d->follow % DD_FOLLOWS], 0);
    } else {
        const struct dd_motif *m = &t->motif, *n = &base->motif;
        dd_format_uint(a, m->octave);
        footer_item(0, "OCT", a, m->octave != n->octave);
        if (m->pattern) dd_format_uint(b, m->pattern);
        else strcpy(b, "NZ");
        footer_item(1, "PAT", b, m->pattern != n->pattern);
        dd_format_uint(a, m->rhythm);
        footer_item(2, "RHY", a, m->rhythm != n->rhythm);
        footer_item(3, "", dd_divide_names[m->divide % DD_DIVIDES], m->divide != n->divide);
    }
}

static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static uint8_t nudge(uint8_t v, int d, int lo, int hi) { return (uint8_t)clamp((int)v + d, lo, hi); }

/* KNOB 1-4 edit the footer's parameters, relative to where they are. */
static void knobs(const struct ui_input *in)
{
    struct dd_track *t = &dd_preset.track[dd_selected_track()];
    int k1 = in->encoders[ENC_KNOB1], k2 = in->encoders[ENC_KNOB2];
    int k3 = in->encoders[ENC_KNOB3], k4 = in->encoders[ENC_KNOB4];
    if (t->engine == DD_PAD) {
        struct dd_pad *p = &t->pad;
        if (k1) p->position = nudge(p->position, k1, 0, 100);
        if (k2) p->range = nudge(p->range, k2, 1, DD_PAD_NOTES);
        if (k3) p->spread = nudge(p->spread, k3, 0, DD_SPREADS - 1);
        if (k4) p->strum = nudge(p->strum, k4, 0, DD_STRUMS - 1);
        return;
    }
    if (t->engine == DD_DRONE) {
        struct dd_drone *d = &t->drone;
        if (k1) d->octave = nudge(d->octave, k1, 0, 6);
        if (k2) d->notes = nudge(d->notes, k2, 0, DD_DRONE_NOTES - 1);
        if (k3) d->cadence = nudge(d->cadence, k3, 0, DD_CADENCES - 1);
        if (k4) d->follow = nudge(d->follow, k4, 0, DD_FOLLOWS - 1);
        return;
    }
    struct dd_motif *m = &t->motif;
    if (k1) m->octave = nudge(m->octave, k1, 0, 6);
    if (k2) dd_motif_select_pattern(m, (unsigned)clamp(m->pattern + k2, 0, DD_LIBRARY_LAST)); /* 0 = NZ */
    if (k3) dd_motif_select_rhythm(m, (unsigned)clamp(m->rhythm + k3, 1, DD_LIBRARY_LAST));
    if (k4) m->divide = nudge(m->divide, k4, 0, DD_DIVIDES - 1);
}

static void update(const struct ui_input *in, int redraw)
{
    knobs(in);
    if (!redraw) return;
    draw_header();
    draw_harmony();
    draw_position();
    draw_tracks();
    draw_footer();
}

const struct ui_page perform_page = {enter, update, 0, 0};
