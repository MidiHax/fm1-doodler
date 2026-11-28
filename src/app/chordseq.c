/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * Chord sequences and the song (design §4.2, H.3). Pure C: no SDK calls.
 *
 * A sequence has sections A-D of up to 8 steps; a step holds a chord for a
 * number of eighths (0 skips it) and may change key and mode. The song
 * plays up to 16 slots, each a section repeated 1-8 times, and loops.
 *
 * The song's steps land on their own ticks, not at the Harmony Quantize
 * point. A degree key pressed while the song plays overrides the chord
 * until the next step (Q5): it takes the ordinary quantized path. */
#include "dd_core.h"
#include <string.h>

struct dd_chord_seq dd_chord_seqs[DD_SEQS];
static int ready;

enum { VERSION = 1, EIGHTH = DD_PPQN / 2U, STEP_BYTES = 5, O_STEPS = DD_SEQ_NAME,
       O_SONG_LENGTH = O_STEPS + DD_SECTIONS * DD_SECTION_STEPS * STEP_BYTES, O_SLOTS = O_SONG_LENGTH + 1,
       O_END = O_SLOTS + 2 * DD_SONG_SLOTS };
_Static_assert(O_END + 7 == DD_SEQ_ENTRY, "chord sequence entry is 208 bytes");

/* ---- The library ----------------------------------------------------------- */
void dd_chord_seq_default(unsigned number, struct dd_chord_seq *s)
{
    /* Four starter progressions in section A, one per bar of 4/4 (5-8 repeat
     * them): I vi IV V; ii7 V7 Imaj7; i VI III VII in minor; I V vi IV. */
    static const struct { uint8_t degree[4], length[4], type, minor; } starters[4] = {
        {{0, 5, 3, 4}, {8, 8, 8, 8}, DD_TRIAD, 0},
        {{1, 4, 0, 0}, {8, 8, 16, 0}, DD_7TH, 0},
        {{0, 5, 2, 6}, {8, 8, 8, 8}, DD_TRIAD, 1},
        {{0, 4, 5, 3}, {8, 8, 8, 8}, DD_TRIAD, 0},
    };
    memset(s, 0, sizeof *s);
    memcpy(s->name, "SEQ     ", DD_SEQ_NAME);
    s->name[4] = (char)('0' + number % 10U);
    for (unsigned c = 0; c < DD_SECTIONS; ++c)
        for (unsigned k = 0; k < DD_SECTION_STEPS; ++k) {
            struct dd_chord_step *st = &s->step[c][k];
            st->key = st->mode = DD_KEEP;
            st->type = DD_TRIAD;
        }
    const unsigned i = (number + 3U) % 4U;
    for (unsigned k = 0; k < 4U; ++k) {
        struct dd_chord_step *st = &s->step[0][k];
        st->duration = starters[i].length[k];
        st->degree = starters[i].degree[k];
        st->type = starters[i].type;
    }
    if (starters[i].minor) s->step[0][0].mode = DD_MINOR;
    s->song_length = 1;
    for (unsigned k = 0; k < DD_SONG_SLOTS; ++k) {
        s->slot[k].section = 0;
        s->slot[k].repeats = 1;
    }
}

void dd_chord_seq_defaults(void)
{
    for (unsigned i = 0; i < DD_SEQS; ++i) dd_chord_seq_default(i + 1U, &dd_chord_seqs[i]);
    ready = 1;
}

struct dd_chord_seq *dd_chord_seq(unsigned number)
{
    if (!ready) dd_chord_seq_defaults();
    return number >= 1U && number <= DD_SEQS ? &dd_chord_seqs[number - 1U] : 0;
}

unsigned dd_section_length(const struct dd_chord_seq *s, unsigned section)
{
    unsigned n = 0;
    for (unsigned k = 0; k < DD_SECTION_STEPS; ++k)
        if (s->step[section % DD_SECTIONS][k].duration) n = k + 1U;
    return n;
}

/* ---- Bodies ------------------------------------------------------------------- */
static uint8_t clamp8(unsigned v, unsigned lo, unsigned hi) { return (uint8_t)(v < lo ? lo : v > hi ? hi : v); }
static int name_char_ok(uint8_t c) { return c >= 0x20U && c < 0x7fU; }

void dd_seq_library_encode(uint8_t out[DD_SEQ_LIBRARY_BODY])
{
    if (!ready) dd_chord_seq_defaults();
    out[0] = VERSION;
    for (unsigned i = 0; i < DD_SEQS; ++i) {
        uint8_t *e = out + 1U + i * DD_SEQ_ENTRY;
        const struct dd_chord_seq *s = &dd_chord_seqs[i];
        memset(e, 0, DD_SEQ_ENTRY);
        /* Clamped, so a body we write always decodes. */
        for (unsigned k = 0; k < DD_SEQ_NAME; ++k)
            e[k] = name_char_ok((uint8_t)s->name[k]) ? (uint8_t)s->name[k] : (uint8_t)' ';
        uint8_t *p = e + O_STEPS;
        for (unsigned c = 0; c < DD_SECTIONS; ++c)
            for (unsigned k = 0; k < DD_SECTION_STEPS; ++k, p += STEP_BYTES) {
                const struct dd_chord_step *st = &s->step[c][k];
                p[0] = clamp8(st->duration, 0, DD_STEP_EIGHTHS_MAX);
                p[1] = st->key < 12U ? st->key : (uint8_t)DD_KEEP;
                p[2] = st->mode < DD_MODES ? st->mode : (uint8_t)DD_KEEP;
                p[3] = clamp8(st->degree, 0, 6);
                p[4] = st->type < DD_TYPES ? st->type : (uint8_t)DD_TRIAD;
            }
        e[O_SONG_LENGTH] = clamp8(s->song_length, 1, DD_SONG_SLOTS);
        for (unsigned k = 0; k < DD_SONG_SLOTS; ++k) {
            e[O_SLOTS + 2U * k] = s->slot[k].section < DD_SECTIONS ? s->slot[k].section : 0U;
            e[O_SLOTS + 2U * k + 1U] = clamp8(s->slot[k].repeats, 1, DD_REPEATS_MAX);
        }
    }
}

static int entry_ok(const uint8_t *e)
{
    for (unsigned k = 0; k < DD_SEQ_NAME; ++k)
        if (!name_char_ok(e[k])) return 0;
    const uint8_t *p = e + O_STEPS;
    for (unsigned k = 0; k < DD_SECTIONS * DD_SECTION_STEPS; ++k, p += STEP_BYTES)
        if (p[0] > DD_STEP_EIGHTHS_MAX || (p[1] >= 12U && p[1] != DD_KEEP) || (p[2] >= DD_MODES && p[2] != DD_KEEP) ||
            p[3] > 6U || p[4] >= DD_TYPES)
            return 0;
    if (e[O_SONG_LENGTH] < 1U || e[O_SONG_LENGTH] > DD_SONG_SLOTS) return 0;
    for (unsigned k = 0; k < DD_SONG_SLOTS; ++k)
        if (e[O_SLOTS + 2U * k] >= DD_SECTIONS || e[O_SLOTS + 2U * k + 1U] < 1U ||
            e[O_SLOTS + 2U * k + 1U] > DD_REPEATS_MAX)
            return 0;
    return 1;
}

int dd_seq_library_decode(const uint8_t *b, unsigned n)
{
    if (n != DD_SEQ_LIBRARY_BODY || b[0] != VERSION) return -1;
    for (unsigned i = 0; i < DD_SEQS; ++i)
        if (!entry_ok(b + 1U + i * DD_SEQ_ENTRY)) return -1;
    for (unsigned i = 0; i < DD_SEQS; ++i) {
        const uint8_t *e = b + 1U + i * DD_SEQ_ENTRY;
        struct dd_chord_seq *s = &dd_chord_seqs[i];
        memset(s, 0, sizeof *s);
        memcpy(s->name, e, DD_SEQ_NAME);
        const uint8_t *p = e + O_STEPS;
        for (unsigned c = 0; c < DD_SECTIONS; ++c)
            for (unsigned k = 0; k < DD_SECTION_STEPS; ++k, p += STEP_BYTES) {
                struct dd_chord_step *st = &s->step[c][k];
                st->duration = p[0];
                st->key = p[1];
                st->mode = p[2];
                st->degree = p[3];
                st->type = p[4];
            }
        s->song_length = e[O_SONG_LENGTH];
        for (unsigned k = 0; k < DD_SONG_SLOTS; ++k) {
            s->slot[k].section = e[O_SLOTS + 2U * k];
            s->slot[k].repeats = e[O_SLOTS + 2U * k + 1U];
        }
    }
    ready = 1;
    return 0;
}

/* ---- The song ----------------------------------------------------------------- */
/* Move (slot, repeat, step) forward to the first step that plays, at or
 * after where it is, looping through the song. 0 if no step plays at all. */
static int seek(const struct dd_chord_seq *s, struct dd_song *g)
{
    unsigned length = s->song_length < 1U ? 1U : s->song_length > DD_SONG_SLOTS ? DD_SONG_SLOTS : s->song_length;
    /* Enough to visit every step of every repeat of every slot, plus a lap. */
    for (unsigned guard = 0; guard < 2U * DD_SONG_SLOTS * (DD_REPEATS_MAX + 1U) * (DD_SECTION_STEPS + 1U); ++guard) {
        if (g->slot >= length) {
            g->slot = g->repeat = g->step = 0;
        }
        const struct dd_song_slot *sl = &s->slot[g->slot];
        unsigned repeats = sl->repeats < 1U ? 1U : sl->repeats;
        if (g->repeat >= repeats) {
            ++g->slot;
            g->repeat = g->step = 0;
        } else if (g->step >= DD_SECTION_STEPS) {
            ++g->repeat;
            g->step = 0;
        } else if (s->step[sl->section % DD_SECTIONS][g->step].duration) {
            return 1;
        } else {
            ++g->step;
        }
    }
    return 0;
}

static int play_step(struct dd_seq *q, const struct dd_chord_seq *s)
{
    struct dd_song *g = &q->song;
    const struct dd_chord_step *st = &s->step[s->slot[g->slot].section % DD_SECTIONS][g->step];
    /* Start from what's set (an armed key or mode change rides along, as
     * with a degree key); the step's own key and mode win. */
    struct dd_harmony_settings h = q->harmony.next;
    if (st->key < 12U) h.key = st->key;
    if (st->mode < DD_MODES) h.mode = st->mode;
    h.degree = st->degree;
    h.type = st->type;
    dd_harmony_apply(&q->harmony, &h);
    g->step_end = q->tick + st->duration * EIGHTH;
    return 1;
}

static void off(struct dd_song *g)
{
    g->state = DD_SONG_OFF;
    g->has_home = 0;
}

int dd_song_tick(struct dd_seq *q)
{
    struct dd_song *g = &q->song;
    if (g->state == DD_SONG_OFF) return 0;
    unsigned number = q->preset->armed_sequence;
    const struct dd_chord_seq *s = dd_chord_seq(number);
    if (!s) {
        off(g);
        return 0;
    }
    if (g->state == DD_SONG_PLAYING && number != g->number) g->state = DD_SONG_ARMED; /* another sequence: from the top */
    if (g->state == DD_SONG_ARMED) {
        if (q->tick % dd_seq_bar_ticks(q)) return 0;
        g->number = (uint8_t)number;
        g->slot = g->repeat = g->step = 0;
        if (!seek(s, g)) {
            off(g); /* nothing to play */
            return 0;
        }
        if (!g->has_home) {
            g->home = q->harmony.next;
            g->has_home = 1;
        }
        g->state = DD_SONG_PLAYING;
        return play_step(q, s);
    }
    if ((int32_t)(q->tick - g->step_end) < 0) return 0;
    if (g->state == DD_SONG_STOPPING) {
        off(g); /* the chord stays */
        return 0;
    }
    ++g->step;
    if (!seek(s, g)) { /* emptied while playing */
        off(g);
        return 0;
    }
    return play_step(q, s);
}

void dd_song_arm(struct dd_seq *q)
{
    struct dd_song *g = &q->song;
    switch (g->state) {
    case DD_SONG_OFF: g->state = DD_SONG_ARMED; break;
    case DD_SONG_ARMED: off(g); break;
    case DD_SONG_PLAYING: g->state = DD_SONG_STOPPING; break;
    default: g->state = DD_SONG_ARMED; break; /* re-armed: from slot 1 at the next bar */
    }
}

void dd_song_stop(struct dd_seq *q)
{
    struct dd_song *g = &q->song;
    if (g->state == DD_SONG_PLAYING) g->state = DD_SONG_ARMED;
    else if (g->state == DD_SONG_STOPPING) off(g);
}

void dd_song_off(struct dd_seq *q) { off(&q->song); }

void dd_song_home(const struct dd_seq *q, struct dd_harmony_settings *out)
{
    *out = q->harmony.next;
    if (!q->song.has_home) return;
    out->key = q->song.home.key;
    out->mode = q->song.home.mode;
    out->degree = q->song.home.degree;
    out->type = q->song.home.type;
}
