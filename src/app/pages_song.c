/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * SEQ pages (design §4.2, §9.5): Chord Sequencer and Song.
 *
 * Both edit the preset's chord sequence (KNOB 1 picks it, 1..8 or none) in
 * place, so a playing song hears edits at once. REC twice saves the chord
 * sequence library to Flash; Libraries (SAVE) can revert it.
 *
 *   Chord Sequencer: KNOB 2 picks the section. SELECT moves through the
 *   steps' fields (length in eighths, key, mode, degree, type), ALGORITHM
 *   and OCT-/OCT+ change the one under the cursor. Key and mode can KEEP
 *   (shown "--") what the previous step left.
 *   Song: KNOB 2 sets the length; SELECT moves through the 16 slots'
 *   section and repeats. KNOB 3 and 4 edit the sequence's name.
 *
 * The step or slot playing is marked in green; ARM starts and stops the
 * song from any page. */
#include "doodler.h"
#include <string.h>

static const char *const type_short[DD_TYPES] = {"TRI", "7TH", "SUS2", "SUS4", "6TH", "9TH", "ALTA", "ALTB"};
static const char name_chars[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-";

static struct ui_confirm save;
static char message[UI_COLUMNS + 1];
static uint32_t message_at;

static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static int wrap(int v, int n) { return ((v % n) + n) % n; }

/* 0..99 in two columns, space padded. */
static void pad2(char out[3], unsigned v)
{
    out[0] = v >= 10U ? (char)('0' + v / 10U % 10U) : ' ';
    out[1] = (char)('0' + v % 10U);
    out[2] = 0;
}

static struct dd_chord_seq *current(void) { return dd_chord_seq(dd_preset.armed_sequence); }

/* The song's position, if it is playing this sequence. */
static int playing_here(void)
{
    const struct dd_song *g = &dd_seq.song;
    return (g->state == DD_SONG_PLAYING || g->state == DD_SONG_STOPPING) && g->number == dd_preset.armed_sequence;
}

static void header(const char *title)
{
    ui_header(title, 19);
    ui_print_colors(0, 19, dd_store_library_dirty(2) ? "*" : " ", UI_AMBER, UI_PANEL);
}

/* Row 1: "SEQ 1 NAME....", or "SEQ -- NONE". */
static void seq_line(int name_cursor)
{
    ui_print(1, 0, "SEQ", UI_ORANGE);
    const struct dd_chord_seq *s = current();
    if (!s) {
        ui_print(1, 4, "-- NONE", UI_DIM);
        ui_clear_to_end(1, 11);
        return;
    }
    char n[2] = {(char)('0' + dd_preset.armed_sequence), 0};
    ui_print(1, 4, n, UI_BLUE);
    ui_print(1, 5, " ", UI_BLUE);
    for (unsigned i = 0; i < DD_SEQ_NAME; ++i) {
        char c[2] = {s->name[i] ? s->name[i] : ' ', 0};
        int at = (int)i == name_cursor;
        ui_print_colors(1, 6 + i, c, at ? UI_BLACK : UI_WHITE, at ? UI_BLUE : UI_BLACK);
    }
    ui_print(1, 14, " ", UI_BLUE);
}

/* Row 14: a message for 3 s, the REC confirmation, or the hint. */
static void footer(const struct ui_input *in, const char *hint)
{
    const char *text = save.armed ? "REC AGAIN TO SAVE" : hint;
    uint16_t color = save.armed ? UI_AMBER : UI_DIM;
    if (message[0] && in->now - message_at < 3000U) {
        text = message;
        color = message[0] == 'S' ? UI_GREEN : UI_RED;
    }
    ui_print(14, 0, text, color);
    ui_clear_to_end(14, (unsigned)strlen(text));
}

/* KNOB 1 (the sequence) and REC (save), on both pages. */
static void common_input(const struct ui_input *in)
{
    int k1 = in->encoders[ENC_KNOB1];
    if (k1) {
        dd_preset.armed_sequence = (uint8_t)clamp(dd_preset.armed_sequence + k1, 0, (int)DD_SEQS);
        save.armed = 0;
    }
    if ((in->pressed & UI_BUTTON(BTN_REC)) && ui_confirm_press(&save, 1, in->now)) {
        strcpy(message, dd_store_library_save(2) == 0 ? "SAVED TO FLASH" : "FLASH ERROR");
        message_at = in->now;
    }
    (void)ui_confirm_press(&save, 0, in->now);
    ui_led(BTN_REC, ui_confirm_led(&save, in->now, 0));
}

static void enter_common(void)
{
    ui_clear();
    save.armed = 0;
    message[0] = 0;
}

/* ---- Chord Sequencer ------------------------------------------------------------- */
enum { F_LEN, F_KEY, F_MODE, F_DEG, F_TYPE, STEP_FIELDS, STEP_TOP = 3 };
static unsigned section, cursor; /* cursor: step x STEP_FIELDS + field */
static const uint8_t field_col[STEP_FIELDS] = {1, 4, 7, 12, 16};

static void chordseq_enter(void)
{
    enter_common();
    ui_print(2, 1, "LN", UI_DIM);
    ui_print(2, 4, "KY", UI_DIM);
    ui_print(2, 7, "MODE", UI_DIM);
    ui_print(2, 12, "DEG", UI_DIM);
    ui_print(2, 16, "TYPE", UI_DIM);
    ui_row_style(2, UI_BLACK, 1, UI_DIM);
    ui_row_style(10, UI_BLACK, 1, UI_DIM);
    ui_print(13, 0, "K1 SEQ  K2 SECTION", UI_DIM);
}

/* A step's key and mode as they will play: KEEP looks back through the
 * section to the preset's harmony. */
static struct dd_harmony_settings resolved(const struct dd_chord_seq *s, unsigned k)
{
    struct dd_harmony_settings h;
    dd_song_home(&dd_seq, &h);
    for (unsigned j = 0; j <= k; ++j) {
        const struct dd_chord_step *st = &s->step[section][j];
        if (!st->duration && j != k) continue;
        if (st->key < 12U) h.key = st->key;
        if (st->mode < DD_MODES) h.mode = st->mode;
    }
    h.degree = s->step[section][k].degree;
    h.type = s->step[section][k].type;
    return h;
}

static void edit_step(struct dd_chord_step *st, unsigned field, int d)
{
    switch (field) {
    case F_LEN: st->duration = (uint8_t)clamp(st->duration + d, 0, (int)DD_STEP_EIGHTHS_MAX); break;
    case F_KEY: { /* --, C .. B */
        int v = st->key < 12U ? st->key + 1 : 0;
        v = wrap(v + d, 13);
        st->key = (uint8_t)(v ? v - 1 : (int)DD_KEEP);
        break;
    }
    case F_MODE: {
        int v = st->mode < DD_MODES ? st->mode + 1 : 0;
        v = wrap(v + d, (int)DD_MODES + 1);
        st->mode = (uint8_t)(v ? v - 1 : (int)DD_KEEP);
        break;
    }
    case F_DEG: st->degree = (uint8_t)wrap(st->degree + d, 7); break;
    default: st->type = (uint8_t)wrap(st->type + d, DD_TYPES); break;
    }
}

static void step_row(const struct dd_chord_seq *s, unsigned k, int playing)
{
    const struct dd_chord_step *st = &s->step[section][k];
    unsigned row = STEP_TOP + k;
    ui_print(row, 0, playing ? ">" : " ", UI_GREEN);
    struct dd_harmony_settings h = resolved(s, k);
    char text[STEP_FIELDS][6];
    if (st->duration) pad2(text[F_LEN], st->duration);
    else strcpy(text[F_LEN], "--");
    strcpy(text[F_KEY], st->key < 12U ? dd_key_name(&h) : "--");
    strcpy(text[F_MODE], st->mode < DD_MODES ? ui_mode_short[st->mode] : "--");
    strcpy(text[F_DEG], dd_degree_names[st->degree % 7U]);
    strcpy(text[F_TYPE], type_short[st->type % DD_TYPES]);
    static const uint8_t width[STEP_FIELDS] = {2, 2, 4, 3, 4};
    for (unsigned f = 0; f < STEP_FIELDS; ++f) {
        char cell[6];
        memset(cell, ' ', sizeof cell);
        size_t n = strlen(text[f]);
        memcpy(cell, text[f], n > width[f] ? width[f] : n);
        cell[width[f]] = 0;
        int at = cursor == k * STEP_FIELDS + f;
        uint16_t ink = st->duration ? UI_BLUE : UI_DIM;
        ui_print_colors(row, field_col[f], cell, at ? UI_BLACK : ink, at ? UI_BLUE : UI_BLACK);
        unsigned end = field_col[f] + width[f];
        if (f + 1U < STEP_FIELDS)
            for (unsigned x = end; x < field_col[f + 1U]; ++x) ui_print(row, x, " ", UI_BLUE);
    }
}

static void chordseq_update(const struct ui_input *in, int redraw)
{
    common_input(in);
    struct dd_chord_seq *s = current();
    int k2 = in->encoders[ENC_KNOB2];
    if (k2) section = (unsigned)clamp((int)section + k2, 0, (int)DD_SECTIONS - 1);
    cursor = ui_focus_move(cursor, DD_SECTION_STEPS * STEP_FIELDS, in);
    int d = ui_step(in);
    if (d && s) edit_step(&s->step[section][cursor / STEP_FIELDS], cursor % STEP_FIELDS, d);
    if (!redraw) return;

    header("CHORD SEQUENCER");
    seq_line(-1);
    ui_print(1, 15, "SEC", UI_ORANGE);
    char sec[3] = {' ', (char)('A' + section), 0};
    ui_print(1, 18, sec, UI_BLUE);
    if (!s) {
        for (unsigned k = 0; k < DD_SECTION_STEPS; ++k) ui_clear_to_end(STEP_TOP + k, 0);
        ui_print(STEP_TOP + 3U, 0, "NO SEQUENCE: TURN K1", UI_DIM);
        ui_clear_to_end(11, 0);
        ui_clear_to_end(12, 0);
        footer(in, "");
        return;
    }
    const struct dd_song *g = &dd_seq.song;
    int here = playing_here() && s->slot[g->slot].section == section;
    for (unsigned k = 0; k < DD_SECTION_STEPS; ++k) step_row(s, k, here && g->step == k);

    /* The step under the cursor, as it will sound. */
    unsigned k = cursor / STEP_FIELDS;
    struct dd_harmony_settings hs = resolved(s, k);
    static struct dd_harmony h;
    dd_harmony_init(&h, &hs);
    char line[UI_COLUMNS + 1] = "STEP ";
    line[5] = (char)('1' + k);
    line[6] = 0;
    ui_print(11, 0, line, UI_ORANGE);
    strcpy(line, dd_key_name(&hs));
    strcat(line, " ");
    strcat(line, dd_mode_names[hs.mode]);
    line[13] = 0;
    ui_print(11, 7, line, UI_WHITE);
    ui_clear_to_end(11, 7U + (unsigned)strlen(line));
    char deg[DD_DEGREE_NAME], chord[DD_CHORD_NAME];
    dd_degree_name(&h, deg);
    dd_chord_name(&h, chord);
    strcpy(line, deg);
    strcat(line, " ");
    strcat(line, chord);
    ui_print(12, 7, line, s->step[section][k].duration ? UI_WHITE : UI_DIM);
    ui_clear_to_end(12, 7U + (unsigned)strlen(line));
    footer(in, "REC: SAVE LIBRARY");
}

/* ---- Song ------------------------------------------------------------------------ */
enum { SLOT_TOP = 4, SLOT_FIELDS = 2 };
static unsigned slot_cursor, name_at;

static void song_enter(void)
{
    enter_common();
    ui_row_style(3, UI_BLACK, 1, UI_DIM);
    ui_row_style(12, UI_BLACK, 1, UI_DIM);
    ui_print(13, 0, "K1 SEQ  K2 LENGTH", UI_DIM);
}

static void edit_name(struct dd_chord_seq *s, const struct ui_input *in)
{
    int k3 = in->encoders[ENC_KNOB3], k4 = in->encoders[ENC_KNOB4];
    if (k3) name_at = (unsigned)wrap((int)name_at + k3, (int)DD_SEQ_NAME);
    if (!k4) return;
    char *c = &s->name[name_at];
    const char *at = strchr(name_chars, *c ? *c : ' ');
    int i = at ? (int)(at - name_chars) : 0;
    *c = name_chars[wrap(i + k4, (int)sizeof name_chars - 1)];
}

static void song_update(const struct ui_input *in, int redraw)
{
    common_input(in);
    struct dd_chord_seq *s = current();
    if (s) {
        int k2 = in->encoders[ENC_KNOB2];
        if (k2) s->song_length = (uint8_t)clamp(s->song_length + k2, 1, (int)DD_SONG_SLOTS);
        edit_name(s, in);
    }
    slot_cursor = ui_focus_move(slot_cursor, DD_SONG_SLOTS * SLOT_FIELDS, in);
    int d = ui_step(in);
    if (d && s) {
        struct dd_song_slot *sl = &s->slot[slot_cursor / SLOT_FIELDS];
        if (slot_cursor % SLOT_FIELDS == 0) sl->section = (uint8_t)wrap(sl->section + d, DD_SECTIONS);
        else sl->repeats = (uint8_t)clamp(sl->repeats + d, 1, (int)DD_REPEATS_MAX);
    }
    if (!redraw) return;

    header("SONG");
    seq_line(s ? (int)name_at : -1);
    const struct dd_song *g = &dd_seq.song;
    static const char *const states[4] = {"OFF", "ARMED", "PLAYING", "ENDING"};
    static const uint16_t state_ink[4] = {UI_DIM, UI_AMBER, UI_GREEN, UI_AMBER};
    ui_print(2, 0, "ARM", UI_ORANGE);
    ui_print(2, 4, states[g->state & 3U], state_ink[g->state & 3U]);
    ui_clear_to_end(2, 4U + (unsigned)strlen(states[g->state & 3U]));
    if (!s) {
        for (unsigned r = SLOT_TOP; r < SLOT_TOP + 8U; ++r) ui_clear_to_end(r, 0);
        ui_print(SLOT_TOP + 3U, 0, "NO SEQUENCE: TURN K1", UI_DIM);
        footer(in, "");
        return;
    }
    ui_print(1, 15, "LEN", UI_ORANGE);
    char len[3];
    pad2(len, s->song_length);
    ui_print(1, 18, len, UI_BLUE);
    int here = playing_here();
    for (unsigned i = 0; i < DD_SONG_SLOTS; ++i) {
        unsigned row = SLOT_TOP + i % 8U, col = i < 8U ? 0U : 10U;
        int used = i < s->song_length;
        char num[3];
        dd_format_padded(num, i + 1U, 2);
        ui_print(row, col, num, here && g->slot == i ? UI_GREEN : used ? UI_ORANGE : UI_DIM);
        ui_print(row, col + 2U, " ", UI_BLUE);
        char sec[2] = {(char)('A' + s->slot[i].section % DD_SECTIONS), 0};
        char rep[3] = {'x', (char)('0' + s->slot[i].repeats % 10U), 0};
        uint16_t ink = used ? UI_BLUE : UI_DIM;
        int at_sec = slot_cursor == i * SLOT_FIELDS, at_rep = slot_cursor == i * SLOT_FIELDS + 1U;
        ui_print_colors(row, col + 3U, sec, at_sec ? UI_BLACK : ink, at_sec ? UI_BLUE : UI_BLACK);
        ui_print(row, col + 4U, " ", UI_BLUE);
        ui_print_colors(row, col + 5U, rep, at_rep ? UI_BLACK : ink, at_rep ? UI_BLUE : UI_BLACK);
        ui_print(row, col + 7U, col ? "" : "   ", UI_BLUE);
        if (col) ui_clear_to_end(row, col + 7U);
    }
    footer(in, "K3 K4: NAME");
}

const struct ui_page chordseq_page = {chordseq_enter, chordseq_update, 0, 0};
const struct ui_page song_page = {song_enter, song_update, 0, 0};
