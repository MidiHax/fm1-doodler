/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * The mod matrix (design §7.2, Appendix E). Pure C: no SDK calls.
 *
 * Every tick, the sources (LFO 1-4, MOD 1-4, the MIDI sources) are stepped,
 * then each slot that is on adds source x amount to its destination. The
 * sums are kept per track and destination in 1/100000 of the parameter's
 * range, so slots aimed at the same parameter add up. The engines read
 * q->eff: the preset's tracks with the sums applied and clamped. The preset
 * itself is never changed.
 *
 * A track's Mod OFF freezes the sums that reach it; MOD ALL off freezes them
 * all, global ones included. Play is a gate: a playing track is silent while
 * the slot's source is below Amount / 2 (of its 0..1 range). CC slots send
 * on the track's channel only when the value changes. */
#include "dd_core.h"
#include <string.h>

const char *const dd_source_names[DD_SOURCES] = {"LFO1", "LFO2", "LFO3", "LFO4", "DRFT", "SWEL",
                                                 "STEP", "RISE", "VEL", "MW", "BEND", "AT"};
const char *const dd_dest_names[DD_DESTS] = {
    "KEY", "MODE", "DEG", "TYPE", "NZ X", "NZZM", "NZRF", "POS", "RNG", "SPRD", "STRM", "VEL", "PLAY",
    "PAT", "PLEN", "VAR", "RHY", "DIV", "GATE", "ACC", "PROB", "OFFS", "LANE", "DNOT", "CAD", "CC"};

/* MOD 1-4 (Appendix E): shape, bars per cycle, probability, restart on START. */
static const struct { uint8_t shape, bars, probability, restart; } fixed[4] = {
    {DD_LFO_SMOOTH, 4, 100, 0},  /* DRIFT */
    {DD_LFO_SINE, 8, 100, 1},    /* SWELL */
    {DD_LFO_SH, 1, 50, 0},       /* STEPS */
    {DD_LFO_RAMP_UP, 32, 100, 1} /* RISE */
};

void dd_lfo_default(struct dd_lfo *l, unsigned n)
{
    /* LFO 1 a slow sine, 2 a triangle, 3 a stepped random, 4 a free drift. */
    static const struct dd_lfo defaults[DD_LFOS] = {
        {DD_LFO_SINE, 1, 11, 100, 1, 1},   /* 16 beats */
        {DD_LFO_TRI, 1, 9, 100, 1, 1},     /* 8 beats */
        {DD_LFO_SH, 1, 3, 100, 1, 1},      /* 1 beat */
        {DD_LFO_SMOOTH, 0, 100, 100, 0, 1} /* 10 s */
    };
    *l = defaults[n % DD_LFOS];
}

void dd_mod_slot_default(struct dd_mod_slot *s, unsigned n)
{
    s->source = DD_SRC_LFO1;
    s->dest = DD_DST_POSITION;
    s->amount = 25;
    s->track = (uint8_t)(n % DD_TRACKS);
    s->on = 0;
    s->cc = 74;
}

int dd_source_bipolar(const struct dd_preset *p, unsigned source)
{
    if (source < DD_SRC_MOD1) return p->lfo[source].shape == DD_LFO_SINE;
    return source == DD_SRC_MOD1 + 1U || source == DD_SRC_BEND;
}

static int offset(int32_t frac, int span)
{
    int64_t x = (int64_t)frac * span;
    return (int)((x >= 0 ? x + 50000 : x - 50000) / 100000);
}

int dd_mod_apply(int base, int32_t frac, int lo, int hi)
{
    int v = base + offset(frac, hi - lo);
    return v < lo ? lo : v > hi ? hi : v;
}

#define F(d) f[(d) - DD_DST_FIRST_TRACK]
#define MOD(field, d, lo, hi) (field) = (uint8_t)dd_mod_apply((field), F(d), (lo), (hi))

static void apply_track(struct dd_track *t, const int32_t *f)
{
    if (F(DD_DST_POSITION)) {
        MOD(t->pad.position, DD_DST_POSITION, 0, 100);
        MOD(t->drone.octave, DD_DST_POSITION, 0, 6);
        MOD(t->motif.octave, DD_DST_POSITION, 0, 6);
    }
    if (F(DD_DST_RANGE)) MOD(t->pad.range, DD_DST_RANGE, 1, DD_PAD_NOTES);
    if (F(DD_DST_SPREAD)) MOD(t->pad.spread, DD_DST_SPREAD, 0, DD_SPREADS - 1);
    if (F(DD_DST_STRUM)) MOD(t->pad.strum, DD_DST_STRUM, 0, DD_STRUMS - 1);
    if (F(DD_DST_VELOCITY)) MOD(t->velocity, DD_DST_VELOCITY, 1, 127);
    if (F(DD_DST_PATTERN) && t->motif.pattern != DD_PATTERN_NZ)
        MOD(t->motif.pattern, DD_DST_PATTERN, 1, DD_LIBRARY_LAST);
    if (F(DD_DST_PATTERN_LEN)) MOD(t->motif.pattern_len, DD_DST_PATTERN_LEN, 1, DD_PATTERN_STEPS);
    if (F(DD_DST_VARIATION)) MOD(t->motif.variation, DD_DST_VARIATION, 0, DD_VARIATIONS - 1);
    if (F(DD_DST_RHYTHM)) MOD(t->motif.rhythm, DD_DST_RHYTHM, 1, DD_LIBRARY_LAST);
    if (F(DD_DST_DIVIDE)) MOD(t->motif.divide, DD_DST_DIVIDE, 0, DD_DIVIDES - 1);
    if (F(DD_DST_GATE)) {
        if (t->motif.gate != DD_GATE_LEGATO) MOD(t->motif.gate, DD_DST_GATE, 5, 100);
        MOD(t->drone.gate, DD_DST_GATE, 5, 100);
    }
    if (F(DD_DST_ACCENT)) MOD(t->motif.accent, DD_DST_ACCENT, 0, DD_ACCENTS - 1);
    if (F(DD_DST_PROBABILITY)) MOD(t->motif.probability, DD_DST_PROBABILITY, 0, 100);
    if (F(DD_DST_OFFSET)) MOD(t->motif.offset, DD_DST_OFFSET, 0, 15);
    if (F(DD_DST_LANE)) MOD(t->motif.lane, DD_DST_LANE, 0, 100);
    if (F(DD_DST_DRONE_NOTES)) MOD(t->drone.notes, DD_DST_DRONE_NOTES, 0, DD_DRONE_NOTES - 1);
    if (F(DD_DST_CADENCE)) MOD(t->drone.cadence, DD_DST_CADENCE, 0, DD_CADENCES - 1);
}

void dd_mod_refresh(struct dd_seq *q)
{
    const struct dd_preset *p = q->preset;
    const int32_t *g = q->mod.global;
    memcpy(q->eff, p->track, sizeof q->eff);
    if (q->mod.active)
        for (unsigned i = 0; i < DD_TRACKS; ++i) apply_track(&q->eff[i], q->mod.track[i]);
    q->noise.x = (uint16_t)dd_mod_apply(p->noise_x, g[DD_DST_NOISE_X], 0, DD_NOISE_X_MAX);
    q->noise.zoom = (uint8_t)dd_mod_apply(p->noise_zoom, g[DD_DST_NOISE_ZOOM], 0, 100);
    q->noise.ruff = (uint8_t)dd_mod_apply(p->noise_ruff, g[DD_DST_NOISE_RUFF], 0, 100);
    q->noise.persistence = p->noise_persistence;
}

void dd_mod_clear(struct dd_seq *q)
{
    struct dd_mod_state *m = &q->mod;
    memset(m->track, 0, sizeof m->track);
    memset(m->global, 0, sizeof m->global);
    memset(m->silent, 0, sizeof m->silent);
    m->active = 0;
    dd_harmony_unmodulate(&q->harmony);
    dd_mod_refresh(q);
}

void dd_mod_start(struct dd_seq *q)
{
    struct dd_mod_state *m = &q->mod;
    for (unsigned i = 0; i < 8U; ++i) {
        int restart = i < DD_LFOS ? q->preset->lfo[i].reset != 0 : fixed[i - DD_LFOS].restart;
        dd_lfo_reset(&m->lfo[i], q->seed * 2246822519U + 0x1234567U * (i + 1U), restart);
    }
    memset(m->cc_sent, 0xff, sizeof m->cc_sent);
}

static void step_sources(struct dd_seq *q)
{
    const struct dd_preset *p = q->preset;
    struct dd_mod_state *m = &q->mod;
    uint32_t bar = dd_seq_bar_ticks(q);
    for (unsigned i = 0; i < DD_LFOS; ++i) {
        const struct dd_lfo *l = &p->lfo[i];
        uint32_t period = 0, inc = 0;
        if (l->sync) period = dd_lfo_sync_ticks[l->rate < DD_LFO_SYNC_RATES ? l->rate : DD_LFO_SYNC_RATES - 1U];
        else {
            struct dd_lfo_state *st = &m->lfo[i];
            unsigned bpm10 = q->bpm10 ? q->bpm10 : p->bpm10; /* an external clock's tempo, measured */
            if (st->inc_rate != l->rate || st->inc_bpm10 != bpm10 || !st->inc) { /* a division: only on change */
                st->inc = dd_lfo_free_inc(l->rate > DD_LFO_FREE_MAX ? DD_LFO_FREE_MAX : l->rate, bpm10);
                st->inc_rate = l->rate;
                st->inc_bpm10 = (uint16_t)bpm10;
            }
            inc = st->inc;
        }
        const struct dd_pattern *pattern = l->shape == DD_LFO_PATTERN ? dd_pattern(l->pattern) : 0;
        m->source[DD_SRC_LFO1 + i] =
            (int16_t)dd_lfo_step(&m->lfo[i], l->shape, period, inc, l->probability, pattern);
    }
    for (unsigned i = 0; i < 4U; ++i)
        m->source[DD_SRC_MOD1 + i] = (int16_t)dd_lfo_step(&m->lfo[DD_LFOS + i], fixed[i].shape,
                                                          fixed[i].bars * bar, 0, fixed[i].probability, 0);
    for (unsigned i = 0; i < 4U; ++i) m->source[DD_SRC_VELOCITY + i] = m->midi[i];
}

static int track_mod_on(const struct dd_seq *q, unsigned track)
{
    return q->mod_all && q->preset->track[track].mod;
}

void dd_mod_tick(struct dd_seq *q, void *context)
{
    const struct dd_preset *p = q->preset;
    struct dd_mod_state *m = &q->mod;
    step_sources(q);

    int active = 0;
    for (unsigned s = 0; s < DD_MOD_SLOTS; ++s) active |= p->mod[s].on != 0;
    if (!active) {
        /* Nothing is modulated: every value is its base. */
        if (m->active) {
            memset(m->track, 0, sizeof m->track);
            memset(m->global, 0, sizeof m->global);
            memset(m->silent, 0, sizeof m->silent);
        }
    } else {
        /* Sums are worked out again for every track (and the globals) that
         * isn't frozen; frozen ones keep last tick's. */
        for (unsigned i = 0; i < DD_TRACKS; ++i)
            if (track_mod_on(q, i)) {
                memset(m->track[i], 0, sizeof m->track[i]);
                m->silent[i] = 0;
            }
        if (q->mod_all) memset(m->global, 0, sizeof m->global);
        for (unsigned s = 0; s < DD_MOD_SLOTS; ++s) {
            const struct dd_mod_slot *slot = &p->mod[s];
            if (!slot->on || slot->source >= DD_SOURCES || slot->dest >= DD_DESTS) continue;
            int v = m->source[slot->source];
            int bipolar = dd_source_bipolar(p, slot->source);
            unsigned amount = slot->amount > 100U ? 100U : slot->amount;
            int32_t contribution = (int32_t)v * (int32_t)amount;
            if (slot->dest < DD_DST_FIRST_TRACK) {
                if (q->mod_all) m->global[slot->dest] += contribution;
                continue;
            }
            if (slot->dest == DD_DST_CC) {
                unsigned t = slot->track;
                if (t >= DD_TRACKS || !track_mod_on(q, t)) continue;
                int cc = bipolar ? 64 + (int)(contribution * 63 / 100000) : (int)(contribution * 127 / 100000);
                cc = cc < 0 ? 0 : cc > 127 ? 127 : cc;
                if (m->cc_sent[s] != cc && q->cc) q->cc(context, t, slot->cc & 127U, (unsigned)cc, q->tick);
                m->cc_sent[s] = (uint8_t)cc;
                continue;
            }
            for (unsigned i = 0; i < DD_TRACKS; ++i) {
                if ((slot->track != DD_MOD_ALL_TRACKS && slot->track != i) || !track_mod_on(q, i)) continue;
                if (slot->dest == DD_DST_PLAY) {
                    int u = bipolar ? (v + 1000) / 2 : v; /* 0..1000 */
                    if (u < (int)amount * 5) m->silent[i] = 1;
                } else {
                    m->track[i][slot->dest - DD_DST_FIRST_TRACK] += contribution;
                }
            }
        }
    }
    m->active = (uint8_t)active;
    dd_mod_refresh(q);
    int8_t h[DD_HMODS];
    static const uint8_t span[DD_HMODS] = {11, DD_MODES - 1, 6, DD_TYPES - 1};
    for (unsigned i = 0; i < DD_HMODS; ++i) {
        int o = offset(m->global[DD_DST_KEY + i], span[i]);
        h[i] = (int8_t)(o < -16 ? -16 : o > 16 ? 16 : o);
    }
    dd_harmony_modulate(&q->harmony, h);
}
