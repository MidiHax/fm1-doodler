/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * MIDI input (design §10, Appendix F): the control channel, the transpose
 * channel and thru, plus Harmony out (§6.3). Pure C: what needs the
 * firmware (transport, presets, tempo, sending) goes through the host's
 * callbacks, so the PC tests cover all of it.
 *
 * Control channel:
 *   notes          degree and type, as set by Keyboard mode
 *   CCs            Appendix F
 *   Program Change loads P00..P16 (when allowed)
 *   velocity, CC 1, pitch bend, aftertouch: the MIDI mod sources
 * Transpose channel: notes move from C major into the current key and mode
 * (a C is the key's tonic, a D its second degree ...); everything else on
 * the channel passes as it is.
 * Thru: every other channel passes, if the host allows it from that input. */
#include "dd_core.h"
#include <string.h>

const char *const dd_keyboard_names[DD_KB_MODES] = {"WHITE", "WHT+BLK", "KEY", "KEY+"};

void dd_midiin_reset(struct dd_midiin *s)
{
    memset(s, 0, sizeof *s);
    s->tempo_msb = 0xff;
    memset(s->sent, 0xff, sizeof s->sent);
}

/* Appendix F: a setting with n choices takes v as choice v * n / 128. */
static unsigned choice(unsigned v, unsigned n) { return v * n / 128U; }
unsigned dd_cc_value(unsigned i, unsigned n) { return (i * 128U + 64U) / n; }

/* White keys C D E F G A B: 0..6; black keys -1. */
static int white_index(unsigned pc)
{
    static const int8_t w[12] = {0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6};
    return w[pc % 12U];
}

/* The panel's ALT key: ALT A, then ALT B on the next press. */
static unsigned alt_type(const struct dd_harmony *h)
{
    return h->next.type == DD_ALT_A ? DD_ALT_B : DD_ALT_A;
}

/* Type by index, as SEL + the black degree keys pick it: TRIAD 7TH SUS2
 * SUS4 6TH 9TH, then ALT. */
static unsigned panel_type(const struct dd_harmony *h, unsigned i)
{
    return i < 6U ? i : alt_type(h);
}

/* The scale position (0..) of a note in the current key and mode, or -1. */
static int scale_index(const struct dd_harmony *h, unsigned note)
{
    unsigned semis = (note % 12U + 12U - h->now.key) % 12U;
    for (unsigned i = 0; i < h->scale_size; ++i)
        if (h->scale[i] == semis) return (int)i;
    return -1;
}

int dd_transpose_note(const struct dd_harmony *h, unsigned note)
{
    if (note > 127U || !h->scale_size) return -1;
    unsigned pc = note % 12U;
    int w = white_index(pc), extra = 0;
    if (w < 0) { /* a black key: the white key below, a semitone up */
        w = white_index(pc - 1U);
        extra = 1;
    }
    int key = h->now.key > 6U ? (int)h->now.key - 12 : (int)h->now.key; /* move by -5..+6 */
    int out = (int)(note / 12U) * 12 + key + (w / (int)h->scale_size) * 12 + h->scale[(unsigned)w % h->scale_size] + extra;
    return out < 0 || out > 127 ? -1 : out;
}

/* ---- Control channel ------------------------------------------------------ */
static void held_add(struct dd_midiin *s, unsigned note)
{
    for (unsigned i = 0; i < s->held_count; ++i)
        if (s->held[i] == note) return;
    if (s->held_count < sizeof s->held) s->held[s->held_count++] = (uint8_t)note;
}

static void held_remove(struct dd_midiin *s, unsigned note)
{
    for (unsigned i = 0; i < s->held_count; ++i)
        if (s->held[i] == note) {
            s->held[i] = s->held[--s->held_count];
            return;
        }
}

static void control_note(struct dd_midiin *s, struct dd_seq *q, unsigned note, unsigned velocity)
{
    struct dd_harmony *h = &q->harmony;
    if (!velocity) {
        held_remove(s, note);
        return;
    }
    q->mod.midi[0] = (int16_t)(velocity * 1000U / 127U);
    unsigned pc = note % 12U;
    switch (q->preset->keyboard_mode) {
    case DD_KB_WHITE:
        if (white_index(pc) >= 0) dd_harmony_request_degree(h, (unsigned)white_index(pc));
        break;
    case DD_KB_WHITE_BLACK:
        if (white_index(pc) >= 0) {
            dd_harmony_request_degree(h, (unsigned)white_index(pc));
        } else {
            /* C# TRIAD, D# 7TH, F# SUS4, G# 9TH, A# ALT (A, then B). */
            static const uint8_t type[12] = {0, DD_TRIAD, 0, DD_7TH, 0, 0, DD_SUS4, 0, DD_9TH, 0, DD_ALT_A, 0};
            dd_harmony_request_type(h, pc == 10U ? alt_type(h) : type[pc]);
        }
        break;
    default: { /* KEY, KEY+: the key's own degrees */
        int i = scale_index(h, note);
        int second = q->preset->keyboard_mode == DD_KB_KEY_PLUS && s->held_count;
        held_add(s, note);
        if (i < 0 || i > 6) break;
        if (second) {
            /* KEY+: a second key, held with the first, picks the type the
             * way SEL + degree key does, and the chord lands with it. */
            dd_harmony_request_type(h, panel_type(h, (unsigned)i));
            dd_harmony_request_degree(h, h->next.degree);
        } else {
            dd_harmony_request_degree(h, (unsigned)i);
        }
        break;
    }
    }
}

static void control_cc(struct dd_midiin *s, struct dd_seq *q, unsigned cc, unsigned v,
                       const struct dd_midiin_host *host)
{
    struct dd_preset *p = q->preset;
    struct dd_harmony *h = &q->harmony;
    int on = v >= 64U;
    if (cc == 1U) { q->mod.midi[1] = (int16_t)(v * 1000U / 127U); return; }
    if (cc >= 102U && cc <= 117U) { host->track_play(host->context, cc - 102U, on); return; }
    switch (cc) {
    case 14: s->tempo_msb = (uint8_t)v; break;
    case 46:
        if (s->tempo_msb != 0xff) {
            unsigned bpm10 = (unsigned)s->tempo_msb << 7 | v;
            if (bpm10 >= 100U && bpm10 <= 3000U) host->tempo(host->context, bpm10);
            s->tempo_msb = 0xff;
        }
        break;
    case 20: dd_harmony_request_key(h, choice(v, 12)); break;
    case 21: dd_harmony_request_mode(h, choice(v, DD_MODES)); break;
    case 22: dd_harmony_request_degree(h, choice(v, 7)); break;
    case 23: dd_harmony_request_type(h, choice(v, DD_TYPES)); break;
    case 24: dd_harmony_request_invert(h, (unsigned)on); break;
    case 25: dd_harmony_set_quantize(h, choice(v, DD_QUANTIZES)); break;
    case 26: p->swing = (uint8_t)(50U + v * 26U / 128U); break;
    case 27: p->swing_grid = (uint8_t)on; break;
    case 28: host->transport(host->context, on); break;
    case 29: {
        unsigned st = q->song.state;
        if (on ? st == DD_SONG_OFF || st == DD_SONG_STOPPING : st == DD_SONG_ARMED || st == DD_SONG_PLAYING)
            dd_song_arm(q);
        break;
    }
    case 30: host->resync(host->context); break;
    case 31: q->mod_all = (uint8_t)on; break;
    case 85: p->noise_x = (uint16_t)(v * DD_NOISE_X_MAX / 127U); break;
    case 86: p->noise_zoom = (uint8_t)(v * 100U / 127U); break;
    case 87: p->noise_ruff = (uint8_t)(v * 100U / 127U); break;
    case 88: p->noise_persistence = (uint8_t)(v * 100U / 127U); break;
    case 118:
        for (unsigned t = 0; t < DD_TRACKS; ++t) host->track_play(host->context, t, on);
        break;
    case 119:
        if (v == 127U) host->panic(host->context);
        break;
    default: break;
    }
}

static void control(struct dd_midiin *s, struct dd_seq *q, const uint8_t *m, const struct dd_midiin_host *host)
{
    unsigned kind = m[0] & 0xf0U;
    switch (kind) {
    case 0x90: control_note(s, q, m[1], m[2]); break;
    case 0x80: control_note(s, q, m[1], 0); break;
    case 0xb0: control_cc(s, q, m[1], m[2], host); break;
    case 0xc0:
        if (q->preset->program_change && m[1] <= DD_PRESETS) host->program(host->context, m[1]);
        break;
    case 0xe0: {
        int bend = ((int)m[1] | (int)m[2] << 7) - 8192;
        q->mod.midi[2] = (int16_t)(bend >= 0 ? bend * 1000 / 8191 : bend * 1000 / 8192);
        break;
    }
    case 0xd0: q->mod.midi[3] = (int16_t)(m[1] * 1000U / 127U); break;
    case 0xa0: q->mod.midi[3] = (int16_t)(m[2] * 1000U / 127U); break; /* poly pressure: the same source */
    default: break;
    }
}

/* ---- Transpose channel ------------------------------------------------------- */
static void transpose(struct dd_midiin *s, const struct dd_harmony *h, const uint8_t *m, unsigned n,
                      const struct dd_midiin_host *host)
{
    unsigned kind = m[0] & 0xf0U;
    if (kind != 0x90U && kind != 0x80U) {
        host->send(host->context, m, n);
        return;
    }
    unsigned note = m[1] & 0x7fU;
    uint8_t out[3] = {m[0], 0, m[2]};
    if (kind == 0x90U && m[2]) {
        if (s->sent[note] != 0xff) { /* struck again while held: end the old one */
            uint8_t off[3] = {(uint8_t)(0x80U | (m[0] & 15U)), s->sent[note], 0};
            host->send(host->context, off, 3);
        }
        int t = dd_transpose_note(h, note);
        s->sent[note] = t < 0 ? 0xff : (uint8_t)t;
        if (t < 0) return;
        out[1] = (uint8_t)t;
    } else {
        /* The note-off names the note its note-on sent, even if the key or
         * mode changed in between. */
        if (s->sent[note] == 0xff) return;
        out[1] = s->sent[note];
        s->sent[note] = 0xff;
    }
    host->send(host->context, out, n);
}

void dd_midiin_message(struct dd_midiin *s, struct dd_seq *q, const uint8_t *m, unsigned n, int thru_allowed,
                       const struct dd_midiin_host *host)
{
    if (!n || m[0] < 0x80U || m[0] >= 0xf0U) return; /* channel messages only */
    unsigned channel = m[0] & 15U;
    const struct dd_preset *p = q->preset;
    if (channel == p->control_channel) control(s, q, m, host);
    else if (channel == p->transpose_channel) transpose(s, &q->harmony, m, n, host);
    else if (p->thru && thru_allowed) host->send(host->context, m, n);
}

/* ---- Harmony out (§6.3) ------------------------------------------------------- */
unsigned dd_harmony_out(const struct dd_harmony_settings *now, struct dd_harmony_settings *last, int *have,
                        unsigned channel, uint8_t out[4][3])
{
    if (channel > 15U) {
        *have = 0;
        return 0;
    }
    unsigned k = 0;
    const uint8_t status = (uint8_t)(0xb0U | channel);
    int first = !*have;
    if (!first && now->key == last->key && now->mode == last->mode && now->type == last->type &&
        now->degree == last->degree)
        return 0;
    /* Key, mode and type are armed on the receiver; the degree, sent last
     * and always, lands them with it. */
    if (first || now->key != last->key) {
        out[k][0] = status; out[k][1] = 20; out[k][2] = (uint8_t)dd_cc_value(now->key, 12); ++k;
    }
    if (first || now->mode != last->mode) {
        out[k][0] = status; out[k][1] = 21; out[k][2] = (uint8_t)dd_cc_value(now->mode, DD_MODES); ++k;
    }
    if (first || now->type != last->type) {
        out[k][0] = status; out[k][1] = 23; out[k][2] = (uint8_t)dd_cc_value(now->type, DD_TYPES); ++k;
    }
    out[k][0] = status; out[k][1] = 22; out[k][2] = (uint8_t)dd_cc_value(now->degree, 7); ++k;
    *last = *now;
    *have = 1;
    return k;
}
