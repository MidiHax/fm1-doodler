/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * MOTIF engine (design §5.4): a pattern says which notes, a rhythm says
 * when and how loud. Pure C: no SDK calls.
 *
 * A skipped beat (Probability) still moves the pattern on, so the line keeps
 * its shape with notes missing. Offset delays the whole motif by sixteenths:
 * the engine runs on its own clock, `offset` ticks behind the sequencer's. */
#include "dd_core.h"

const char *const dd_accent_names[DD_ACCENTS] = {"RHYTHM", "HUMAN", "FIXED", "DOWN", "BACK", "BEATS",
                                                 "OFFS", "3-3-2", "PUSH", "TAIL", "PAIRS"};

/* Appendix D, eighths 1 & 2 & 3 & 4 &: bit e set = H. */
static const uint8_t masks[8] = {
    0x11, /* DOWN  H L L L H L L L */
    0x44, /* BACK  L L H L L L H L */
    0x55, /* BEATS H L H L H L H L */
    0xaa, /* OFFS  L H L H L H L H */
    0x49, /* 3-3-2 H L L H L L H L */
    0x88, /* PUSH  L L L H L L L H */
    0xe0, /* TAIL  L L L L L H H H */
    0x33, /* PAIRS H H L L H H L L */
};

int dd_accent_high(unsigned mask, unsigned e) { return (masks[mask % 8U] >> (e % 8U)) & 1U; }

unsigned dd_humanize(unsigned velocity, unsigned amount, uint32_t *rng)
{
    if (!amount) return velocity;
    int spread = (int)(velocity * (amount > 100U ? 100U : amount) / 200U);
    int v = (int)velocity + (spread ? (int)(dd_rand(rng) % (2U * (unsigned)spread + 1U)) - spread : 0);
    return (unsigned)(v < 1 ? 1 : v > 127 ? 127 : v);
}

unsigned dd_variation_index(unsigned variation, unsigned length, unsigned n, uint8_t *walk, uint32_t *rng)
{
    if (length <= 1U) return 0;
    unsigned k;
    switch (variation) {
    case DD_BWD:
        return length - 1U - n % length;
    case DD_PINGPONG: /* 0 1 2 3 2 1 | 0 1 ... */
        k = n % (2U * length - 2U);
        return k < length ? k : 2U * length - 2U - k;
    case DD_PINGPONG_PLUS: /* 0 1 2 3 3 2 1 0 | ... ends repeated */
        k = n % (2U * length);
        return k < length ? k : 2U * length - 1U - k;
    case DD_ODD_EVEN: { /* 0 2 4 ... 1 3 5 ... */
        unsigned half = (length + 1U) / 2U;
        k = n % length;
        return k < half ? 2U * k : 2U * (k - half) + 1U;
    }
    case DD_RANDOM:
        return dd_rand(rng) % length;
    case DD_WALK: /* a random step up or down, turning back at the ends */
        if (n == 0) *walk = 0;
        else if (*walk == 0) *walk = 1;
        else if (*walk >= length - 1U) *walk = (uint8_t)(length - 2U);
        else *walk = (uint8_t)(*walk + ((dd_rand(rng) & 1U) ? 1 : -1));
        if (*walk >= length) *walk = (uint8_t)(length - 1U);
        return *walk;
    default: /* DD_FWD */
        return n % length;
    }
}

void dd_motif_reset(struct dd_motif_state *s, uint32_t start_tick, uint32_t seed)
{
    s->next_tick = start_tick;
    s->beat = 0;
    s->note_count = 0;
    s->walk = 0;
    s->running = 1;
    s->rng = seed ? seed : 1U;
    s->chance = s->rng ^ 0x6d2b79f5U;
}

void dd_motif_tick(struct dd_motif_state *s, const struct dd_track *t, unsigned track,
                   const struct dd_harmony *h, const struct dd_noise *noise, uint32_t tick, uint32_t bar_ticks,
                   dd_note_sink sink, void *context)
{
    const struct dd_motif *m = &t->motif;
    uint32_t offset = (m->offset > 15U ? 15U : m->offset) * (DD_PPQN / 4U);
    if (!s->running || tick < offset) return;
    uint32_t local = tick - offset;
    /* Wait for the next beat. If Offset was just lowered past it, play it now. */
    if ((int32_t)(local - s->next_tick) < 0) return;
    unsigned divide = m->divide < DD_DIVIDES ? dd_divide_ticks[m->divide] : DD_PPQN / 2U;
    s->next_tick = local + divide;
    const struct dd_pattern *pattern = m->pattern == DD_PATTERN_NZ ? 0 : dd_pattern(m->pattern);
    const struct dd_rhythm *rhythm = dd_rhythm(m->rhythm);
    if ((!pattern && m->pattern != DD_PATTERN_NZ) || !rhythm) return;

    uint8_t beats[DD_RHYTHM_BEATS];
    dd_rhythm_beats(rhythm, beats);
    unsigned len = m->rhythm_len < 1U ? 1U : m->rhythm_len > DD_RHYTHM_BEATS ? DD_RHYTHM_BEATS : m->rhythm_len;
    unsigned b = s->beat % len;
    s->beat = (uint8_t)((b + 1U) % len);
    uint8_t v = beats[b];
    if (v == DD_REST || v == DD_TIE) return; /* a tie was counted into its note */

    /* Length: ties extend the note by whole beats, then the gate applies to
     * the last one. LEGATO holds until the next note starts. */
    uint32_t length;
    if (m->gate == DD_GATE_LEGATO) {
        unsigned g = 1;
        while (g < len && (beats[(b + g) % len] == DD_TIE || beats[(b + g) % len] == DD_REST)) ++g;
        length = g * divide;
    } else {
        unsigned ties = 0;
        while (ties + 1U < len && beats[(b + ties + 1U) % len] == DD_TIE) ++ties;
        length = ties * divide + divide * (m->gate > 100U ? 100U : m->gate) / 100U;
    }
    if (!length) length = 1;

    unsigned plen = m->pattern_len < 1U ? 1U : m->pattern_len > DD_PATTERN_STEPS ? DD_PATTERN_STEPS : m->pattern_len;
    unsigned index = dd_variation_index(m->variation, plen, s->note_count, &s->walk, &s->rng);
    ++s->note_count;
    if (m->probability < 100U && dd_rand(&s->chance) % 100U >= m->probability) return;
    unsigned pool = pattern ? pattern->pool : m->pool;
    unsigned value = pattern ? pattern->value[index] : dd_noise_value(noise, m->lane, index);
    int pitch = dd_pool_note(h, pool, m->octave, m->step, value);
    if (pitch < 0) return;

    unsigned velocity = v;
    if (m->accent == DD_ACCENT_FIXED) {
        velocity = t->velocity;
    } else if (m->accent >= DD_ACCENT_MASK1 && m->accent < DD_ACCENTS) {
        /* The mask entry for the eighth this beat starts in, from the bar. */
        unsigned e = bar_ticks ? (unsigned)(tick % bar_ticks) / (DD_PPQN / 2U) : 0U;
        velocity = dd_accent_high(m->accent - DD_ACCENT_MASK1, e) ? t->velocity
                                                                   : t->velocity * m->vel_low / 100U;
        velocity = dd_humanize(velocity ? velocity : 1U, t->humanize, &s->chance);
    } else if (m->accent == DD_ACCENT_HUMAN) {
        velocity = dd_humanize(velocity, t->humanize, &s->chance);
    }

    struct dd_note note;
    note.track = (uint8_t)track;
    note.pitch = (uint8_t)pitch;
    note.velocity = (uint8_t)(velocity ? velocity : 1U);
    note.tick = tick;
    note.length = length;
    sink(context, &note);
}
