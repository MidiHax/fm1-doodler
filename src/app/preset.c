/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * Preset body, version 1 (design Appendix H.1, H.2). Pure C: no SDK calls.
 * The same 1,232 bytes go to Flash and, 7-bit packed, to SysEx.
 *
 * Decoding checks every field before anything is applied; a body with an
 * unknown version or an out-of-range value is rejected whole. An LFO record
 * of all zeros (saved before Phase 5 gave LFOs meaning) loads as that LFO's
 * default. */
#include "dd_core.h"
#include <string.h>

enum {
    VERSION = 1,
    O_NAME = 1, O_TRACK_COUNT = 13, O_HARMONY = 14, O_CLOCK = 22, O_MIDI = 32, O_NOISE = 40, O_ARMED = 46,
    O_TRACKS = 48, TRACK_BYTES = 64, O_MODS = 1072, MOD_BYTES = 8, O_LFOS = 1200, LFO_BYTES = 8,
    /* Track record (H.2) */
    T_ENGINE = 0, T_FLAGS = 1, T_PORTS = 2, T_CHANNEL = 3, T_OUT_MODE = 4, T_VELOCITY = 5, T_HUMANIZE = 6,
    T_TRANSPOSE = 7, T_LOW = 8, T_HIGH = 9, T_NAME = 10, T_PAD = 16, T_DRONE = 24, T_MOTIF = 32,
    F_PLAY = 1, F_MOD = 2, F_SWING = 4,
    ACCENTS = DD_ACCENTS, /* RHYTHM, HUMAN, FIXED, then 8 masks (Appendix D) */
};
_Static_assert(O_TRACKS + TRACK_BYTES * DD_TRACKS == O_MODS, "tracks");
_Static_assert(O_LFOS + LFO_BYTES * DD_LFOS == DD_PRESET_BODY, "preset body size");

static int name_char_ok(uint8_t c)
{
    return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == ' ';
}

/* Names are stored padded with spaces; a NUL in RAM becomes a space. */
static void put_name(uint8_t *out, const char *name, unsigned n)
{
    for (unsigned i = 0; i < n; ++i) {
        uint8_t c = (uint8_t)name[i];
        out[i] = name_char_ok(c) ? c : ' ';
        if (!name[i]) { memset(out + i, ' ', n - i); return; }
    }
}

static void encode_track(const struct dd_track *t, uint8_t *e)
{
    memset(e, 0, TRACK_BYTES);
    e[T_ENGINE] = t->engine;
    e[T_FLAGS] = (uint8_t)((t->play ? F_PLAY : 0) | (t->mod ? F_MOD : 0) | (t->swing ? F_SWING : 0));
    e[T_PORTS] = t->ports;
    e[T_CHANNEL] = t->channel;
    e[T_OUT_MODE] = t->out_mode;
    e[T_VELOCITY] = t->velocity;
    e[T_HUMANIZE] = t->humanize;
    e[T_TRANSPOSE] = (uint8_t)t->transpose;
    e[T_LOW] = t->range_lo;
    e[T_HIGH] = t->range_hi;
    put_name(e + T_NAME, t->name, DD_TRACK_NAME);
    const struct dd_pad *p = &t->pad;
    const uint8_t pad[6] = {p->position, p->range, p->spread, p->strum, p->quantize, p->retrigger};
    memcpy(e + T_PAD, pad, sizeof pad);
    const struct dd_drone *d = &t->drone;
    const uint8_t drone[5] = {d->octave, d->notes, d->follow, d->cadence, d->gate};
    memcpy(e + T_DRONE, drone, sizeof drone);
    const struct dd_motif *m = &t->motif;
    const uint8_t motif[15] = {m->pattern, m->pool, m->octave, m->step, m->pattern_len, m->variation,
                               m->rhythm, m->rhythm_len, m->divide, m->gate, m->accent, m->vel_low,
                               m->offset, m->probability, m->lane};
    memcpy(e + T_MOTIF, motif, sizeof motif);
}

void dd_preset_encode(const struct dd_preset *p, uint8_t b[DD_PRESET_BODY])
{
    memset(b, 0, DD_PRESET_BODY);
    b[0] = VERSION;
    put_name(b + O_NAME, p->name, DD_PRESET_NAME);
    b[O_TRACK_COUNT] = DD_TRACKS;
    const struct dd_harmony_settings *h = &p->harmony;
    const uint8_t harmony[6] = {h->key, h->mode, h->degree, h->type, h->invert, h->quantize};
    memcpy(b + O_HARMONY, harmony, sizeof harmony);
    uint8_t *c = b + O_CLOCK;
    c[0] = (uint8_t)p->bpm10;
    c[1] = (uint8_t)(p->bpm10 >> 8);
    c[2] = p->swing;
    c[3] = p->swing_grid;
    c[4] = p->clock_source;
    c[5] = p->follow_ticks;
    c[6] = p->clock_out_ports;
    c[7] = p->transport_out_ports;
    c[8] = p->beats_per_bar;
    const uint8_t midi[6] = {p->control_channel, p->transpose_channel, p->keyboard_mode,
                             p->program_change, p->thru, p->harmony_out};
    memcpy(b + O_MIDI, midi, sizeof midi);
    uint8_t *z = b + O_NOISE;
    z[0] = (uint8_t)p->noise_x;
    z[1] = (uint8_t)(p->noise_x >> 8);
    z[2] = p->noise_zoom;
    z[3] = p->noise_ruff;
    z[4] = p->noise_persistence;
    b[O_ARMED] = p->armed_sequence;
    for (unsigned i = 0; i < DD_TRACKS; ++i) encode_track(&p->track[i], b + O_TRACKS + i * TRACK_BYTES);
    for (unsigned i = 0; i < DD_MOD_SLOTS; ++i) {
        const struct dd_mod_slot *m = &p->mod[i];
        const uint8_t slot[6] = {m->source, m->dest, m->amount, m->track, m->on, m->cc};
        memcpy(b + O_MODS + i * MOD_BYTES, slot, sizeof slot);
    }
    for (unsigned i = 0; i < DD_LFOS; ++i) {
        const struct dd_lfo *l = &p->lfo[i];
        const uint8_t lfo[7] = {l->shape, l->sync, (uint8_t)l->rate, (uint8_t)(l->rate >> 8), l->probability,
                                l->reset, l->pattern};
        memcpy(b + O_LFOS + i * LFO_BYTES, lfo, sizeof lfo);
    }
}

/* ---- Checking ------------------------------------------------------------------ */
static int names_ok(const uint8_t *s, unsigned n)
{
    for (unsigned i = 0; i < n; ++i)
        if (!name_char_ok(s[i])) return 0;
    return 1;
}

static int in(unsigned v, unsigned lo, unsigned hi) { return v >= lo && v <= hi; }
static int channel_or_off(unsigned v) { return v <= 15U || v == 0xffU; }

static int track_ok(const uint8_t *e)
{
    int8_t transpose = (int8_t)e[T_TRANSPOSE];
    if (e[T_ENGINE] >= DD_ENGINES || (e[T_FLAGS] & ~(F_PLAY | F_MOD | F_SWING)) || !in(e[T_PORTS], 1, 3) ||
        e[T_CHANNEL] > 15U || e[T_OUT_MODE] != 0 || !in(e[T_VELOCITY], 1, 127) || e[T_HUMANIZE] > 100U ||
        transpose < -24 || transpose > 24 || e[T_LOW] > 127U || e[T_HIGH] > 127U ||
        !names_ok(e + T_NAME, DD_TRACK_NAME))
        return 0;
    const uint8_t *p = e + T_PAD;
    if (p[0] > 100U || !in(p[1], 1, DD_PAD_NOTES) || p[2] >= DD_SPREADS || p[3] >= DD_STRUMS ||
        p[4] >= DD_PAD_QUANTIZES || p[5] >= DD_RETRIGGERS)
        return 0;
    const uint8_t *d = e + T_DRONE;
    if (d[0] > 6U || d[1] >= DD_DRONE_NOTES || d[2] >= DD_FOLLOWS || d[3] >= DD_CADENCES || !in(d[4], 5, 100))
        return 0;
    const uint8_t *m = e + T_MOTIF;
    return m[0] <= DD_LIBRARY_LAST && m[1] < DD_POOLS && m[2] <= 6U && m[3] <= 15U &&
           in(m[4], 1, DD_PATTERN_STEPS) && m[5] < DD_VARIATIONS && in(m[6], 1, DD_LIBRARY_LAST) &&
           in(m[7], 1, DD_RHYTHM_BEATS) && m[8] < DD_DIVIDES && (m[9] == DD_GATE_LEGATO || in(m[9], 5, 100)) &&
           m[10] < ACCENTS && in(m[11], 1, 100) && m[12] <= 15U && m[13] <= 100U && m[14] <= 100U;
}

static int mod_ok(const uint8_t *m)
{
    if (m[0] >= DD_SOURCES || m[1] >= DD_DESTS || m[2] > 100U || m[4] > 1U || m[5] > DD_MOD_CC_MAX) return 0;
    if (m[3] == DD_MOD_ALL_TRACKS) return m[1] != DD_DST_CC; /* a CC goes to one track's channel */
    return m[3] < DD_TRACKS;
}

static int all_zero(const uint8_t *b, unsigned n)
{
    for (unsigned i = 0; i < n; ++i)
        if (b[i]) return 0;
    return 1;
}

static int lfo_ok(const uint8_t *l)
{
    if (all_zero(l, LFO_BYTES)) return 1; /* saved before Phase 5: the default */
    unsigned rate = l[2] | (unsigned)l[3] << 8;
    if (l[0] >= DD_LFO_SHAPES || l[1] > 1U || !in(l[4], 1, 100) || l[5] > 1U || !in(l[6], 1, DD_LIBRARY_LAST))
        return 0;
    return l[1] ? rate < DD_LFO_SYNC_RATES : in(rate, DD_LFO_FREE_MIN, DD_LFO_FREE_MAX);
}

static int body_ok(const uint8_t *b, unsigned n)
{
    if (n != DD_PRESET_BODY || b[0] != VERSION || b[O_TRACK_COUNT] != DD_TRACKS ||
        !names_ok(b + O_NAME, DD_PRESET_NAME))
        return 0;
    const uint8_t *h = b + O_HARMONY;
    if (h[0] > 11U || h[1] >= DD_MODES || h[2] > 6U || h[3] >= DD_TYPES || h[4] > 1U || h[5] >= DD_QUANTIZES)
        return 0;
    const uint8_t *c = b + O_CLOCK;
    unsigned bpm10 = c[0] | (unsigned)c[1] << 8;
    if (!in(bpm10, 100, 3000) || !in(c[2], 50, 75) || c[3] > 1U || c[4] > 3U || c[5] > 1U || c[6] > 3U ||
        c[7] > 3U || !in(c[8], 1, 16))
        return 0;
    const uint8_t *mi = b + O_MIDI;
    if (!channel_or_off(mi[0]) || !channel_or_off(mi[1]) || mi[2] > 3U || mi[3] > 1U || mi[4] > 1U || mi[5] > 1U)
        return 0;
    const uint8_t *z = b + O_NOISE;
    if ((z[0] | (unsigned)z[1] << 8) > DD_NOISE_X_MAX || z[2] > 100U || z[3] > 100U || z[4] > 100U ||
        b[O_ARMED] > 8U)
        return 0;
    for (unsigned i = 0; i < DD_TRACKS; ++i)
        if (!track_ok(b + O_TRACKS + i * TRACK_BYTES)) return 0;
    for (unsigned i = 0; i < DD_MOD_SLOTS; ++i)
        if (!mod_ok(b + O_MODS + i * MOD_BYTES)) return 0;
    for (unsigned i = 0; i < DD_LFOS; ++i)
        if (!lfo_ok(b + O_LFOS + i * LFO_BYTES)) return 0;
    return 1;
}

static void decode_track(struct dd_track *t, const uint8_t *e)
{
    memset(t, 0, sizeof *t);
    t->engine = e[T_ENGINE];
    t->play = (e[T_FLAGS] & F_PLAY) != 0;
    t->mod = (e[T_FLAGS] & F_MOD) != 0;
    t->swing = (e[T_FLAGS] & F_SWING) != 0;
    t->ports = e[T_PORTS];
    t->channel = e[T_CHANNEL];
    t->out_mode = e[T_OUT_MODE];
    t->velocity = e[T_VELOCITY];
    t->humanize = e[T_HUMANIZE];
    t->transpose = (int8_t)e[T_TRANSPOSE];
    t->range_lo = e[T_LOW];
    t->range_hi = e[T_HIGH];
    memcpy(t->name, e + T_NAME, DD_TRACK_NAME);
    const uint8_t *p = e + T_PAD;
    t->pad = (struct dd_pad){p[0], p[1], p[2], p[3], p[4], p[5]};
    const uint8_t *d = e + T_DRONE;
    t->drone = (struct dd_drone){d[0], d[1], d[2], d[3], d[4]};
    const uint8_t *m = e + T_MOTIF;
    struct dd_motif *o = &t->motif;
    o->pattern = m[0];
    o->pool = m[1];
    o->octave = m[2];
    o->step = m[3];
    o->pattern_len = m[4];
    o->variation = m[5];
    o->rhythm = m[6];
    o->rhythm_len = m[7];
    o->divide = m[8];
    o->gate = m[9];
    o->accent = m[10];
    o->vel_low = m[11];
    o->offset = m[12];
    o->probability = m[13];
    o->lane = m[14];
}

int dd_preset_decode(struct dd_preset *p, const uint8_t *b, unsigned n)
{
    if (!b || !body_ok(b, n)) return -1;
    memset(p, 0, sizeof *p);
    memcpy(p->name, b + O_NAME, DD_PRESET_NAME);
    const uint8_t *h = b + O_HARMONY;
    p->harmony = (struct dd_harmony_settings){h[0], h[1], h[2], h[3], h[4], h[5]};
    const uint8_t *c = b + O_CLOCK;
    p->bpm10 = (uint16_t)(c[0] | c[1] << 8);
    p->swing = c[2];
    p->swing_grid = c[3];
    p->clock_source = c[4];
    p->follow_ticks = c[5];
    p->clock_out_ports = c[6];
    p->transport_out_ports = c[7];
    p->beats_per_bar = c[8];
    const uint8_t *mi = b + O_MIDI;
    p->control_channel = mi[0];
    p->transpose_channel = mi[1];
    p->keyboard_mode = mi[2];
    p->program_change = mi[3];
    p->thru = mi[4];
    p->harmony_out = mi[5];
    const uint8_t *z = b + O_NOISE;
    p->noise_x = (uint16_t)(z[0] | z[1] << 8);
    p->noise_zoom = z[2];
    p->noise_ruff = z[3];
    p->noise_persistence = z[4];
    p->armed_sequence = b[O_ARMED];
    for (unsigned i = 0; i < DD_TRACKS; ++i) decode_track(&p->track[i], b + O_TRACKS + i * TRACK_BYTES);
    for (unsigned i = 0; i < DD_MOD_SLOTS; ++i) {
        const uint8_t *m = b + O_MODS + i * MOD_BYTES;
        p->mod[i] = (struct dd_mod_slot){m[0], m[1], m[2], m[3], m[4], m[5]};
    }
    for (unsigned i = 0; i < DD_LFOS; ++i) {
        const uint8_t *l = b + O_LFOS + i * LFO_BYTES;
        if (all_zero(l, LFO_BYTES)) dd_lfo_default(&p->lfo[i], i);
        else p->lfo[i] = (struct dd_lfo){l[0], l[1], (uint16_t)(l[2] | l[3] << 8), l[4], l[5], l[6]};
    }
    return 0;
}

void dd_preset_default(struct dd_preset *p, unsigned number)
{
    dd_preset_p00(p);
    memcpy(p->name, "PRESET 00   ", DD_PRESET_NAME);
    p->name[7] = (char)('0' + number / 10U);
    p->name[8] = (char)('0' + number % 10U);
}

uint64_t dd_preset_patterns_used(const struct dd_preset *p)
{
    uint64_t used = 0;
    for (unsigned i = 0; i < DD_TRACKS; ++i) {
        unsigned n = p->track[i].motif.pattern;
        if (p->track[i].engine == DD_MOTIF && n >= 1U && n <= 64U) used |= (uint64_t)1 << (n - 1U);
    }
    return used;
}

uint64_t dd_preset_rhythms_used(const struct dd_preset *p)
{
    uint64_t used = 0;
    for (unsigned i = 0; i < DD_TRACKS; ++i) {
        unsigned n = p->track[i].motif.rhythm;
        if (p->track[i].engine == DD_MOTIF && n >= 1U && n <= 64U) used |= (uint64_t)1 << (n - 1U);
    }
    return used;
}
