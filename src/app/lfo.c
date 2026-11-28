/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * LFOs (design §7.1): the shapes, synced and free rates, probability and
 * phase reset. MOD 1-4 (Appendix E) are LFOs with fixed settings, set up in
 * modmatrix.c. Pure C: no SDK calls.
 *
 * Values are -1000..1000 for SINE (bipolar) and 0..1000 for the others. An
 * LFO steps once per sequencer tick. A synced LFO counts ticks; a free one
 * adds a phase step worked out from its period in seconds and the tempo. */
#include "dd_core.h"

const char *const dd_lfo_shape_names[DD_LFO_SHAPES] = {"SINE", "TRI", "RAMP UP", "RAMP DN", "SQUARE",
                                                       "PULSE", "S&H", "SMOOTH", "PATTERN"};
const uint16_t dd_lfo_sync_ticks[DD_LFO_SYNC_RATES] = {
    DD_PPQN / 4U, DD_PPQN / 2U, DD_PPQN * 3U / 4U, DD_PPQN, DD_PPQN * 3U / 2U, 2U * DD_PPQN, 3U * DD_PPQN,
    4U * DD_PPQN, 6U * DD_PPQN, 8U * DD_PPQN, 12U * DD_PPQN, 16U * DD_PPQN, 24U * DD_PPQN, 32U * DD_PPQN,
    48U * DD_PPQN, 64U * DD_PPQN};
const char *const dd_lfo_sync_names[DD_LFO_SYNC_RATES] = {"1/4", "1/2", "3/4", "1", "1.5", "2", "3", "4",
                                                          "6", "8", "12", "16", "24", "32", "48", "64"};

/* sin(i x pi / 128) x 1000, a quarter wave. */
static const int16_t quarter_sine[65] = {
    0, 25, 49, 74, 98, 122, 147, 171, 195, 219, 243, 267, 290, 314, 337, 360, 383, 405, 428, 450, 471, 493,
    514, 535, 556, 576, 596, 615, 634, 653, 672, 690, 707, 724, 741, 757, 773, 788, 803, 818, 831, 845, 858,
    870, 882, 893, 904, 914, 924, 933, 942, 950, 957, 964, 970, 976, 981, 985, 989, 992, 995, 997, 999,
    1000, 1000};

static int quarter(uint32_t w) /* 0..16384 */
{
    uint32_t i = w >> 8, fraction = w & 255U;
    if (i >= 64U) return 1000;
    return quarter_sine[i] + (quarter_sine[i + 1U] - quarter_sine[i]) * (int)fraction / 256;
}

int dd_sine1000(uint32_t phase16)
{
    uint32_t p = phase16 & 0xffffU, within = p & 0x3fffU;
    switch (p >> 14) {
    case 0: return quarter(within);
    case 1: return quarter(16384U - within);
    case 2: return -quarter(within);
    default: return -quarter(16384U - within);
    }
}

uint32_t dd_lfo_free_inc(unsigned rate10, unsigned bpm10)
{
    /* One tick lasts 6.25 / bpm10 s, so a cycle of rate10 / 10 s takes
     * 62.5 / (bpm10 x rate10) of a cycle per tick. */
    if (rate10 < DD_LFO_FREE_MIN) rate10 = DD_LFO_FREE_MIN;
    if (bpm10 < 100U) bpm10 = 100U;
    return (uint32_t)((625ULL << 32) / (10ULL * bpm10 * rate10));
}

static int random1000(struct dd_lfo_state *s) { return (int)(dd_rand(&s->rng) % 1001U); }

void dd_lfo_reset(struct dd_lfo_state *s, uint32_t seed, int restart)
{
    s->rng = seed ? seed : 1U;
    if (restart) {
        s->phase = 0;
        s->pos = 0;
        s->value = 0;
    }
    s->to = (int16_t)random1000(s);
    s->from = s->to;
    s->skip = 0;
    s->fresh = 1;
}

static void start_cycle(struct dd_lfo_state *s, unsigned shape, unsigned probability)
{
    int run = probability >= 100U || dd_rand(&s->rng) % 100U < probability;
    if (shape == DD_LFO_SH || shape == DD_LFO_SMOOTH) {
        /* A skipped cycle keeps the last value (S&H) or holds still (SMOOTH). */
        s->from = shape == DD_LFO_SMOOTH ? s->to : s->from;
        if (run) s->to = (int16_t)random1000(s);
        if (shape == DD_LFO_SMOOTH && !run) s->from = s->to;
        s->skip = 0;
        return;
    }
    s->skip = (uint8_t)!run;
}

static int pattern_value(const struct dd_pattern *p, uint32_t f16)
{
    if (!p) return 0;
    unsigned len = p->length < 1U ? 1U : p->length > DD_PATTERN_STEPS ? DD_PATTERN_STEPS : p->length;
    unsigned lo = 255U, hi = 0;
    for (unsigned i = 0; i < len; ++i) {
        if (p->value[i] < lo) lo = p->value[i];
        if (p->value[i] > hi) hi = p->value[i];
    }
    unsigned v = p->value[(f16 * len) >> 16];
    return hi > lo ? (int)((v - lo) * 1000U / (hi - lo)) : 500;
}

static int shape_value(const struct dd_lfo_state *s, unsigned shape, uint32_t phase, const struct dd_pattern *p)
{
    uint32_t f = phase >> 16; /* 0..65535 */
    switch (shape) {
    case DD_LFO_SINE: return dd_sine1000(f);
    case DD_LFO_TRI: return (int)((f < 32768U ? 2U * f : 2U * (65535U - f)) * 1000U >> 16);
    case DD_LFO_RAMP_UP: return (int)(f * 1000U >> 16);
    case DD_LFO_RAMP_DOWN: return 1000 - (int)(f * 1000U >> 16);
    case DD_LFO_SQUARE: return f < 32768U ? 1000 : 0;
    case DD_LFO_PULSE: return f < 13107U ? 1000 : 0; /* 20 % */
    case DD_LFO_SH: return s->to;
    case DD_LFO_SMOOTH: {
        int64_t t = f, ease = (3 * t * t - (2 * t * t >> 16) * t) >> 16; /* 3t^2 - 2t^3 */
        return s->from + (int)((s->to - s->from) * ease >> 16);
    }
    case DD_LFO_PATTERN: return pattern_value(p, f);
    default: return 0;
    }
}

int dd_lfo_step(struct dd_lfo_state *s, unsigned shape, uint32_t period, uint32_t inc, unsigned probability,
                const struct dd_pattern *pattern)
{
    uint32_t phase;
    int new_cycle = s->fresh;
    if (period) {
        if (s->pos >= period) s->pos %= period; /* the rate changed */
        /* 16-bit phase in 32-bit arithmetic: periods are at most 2^16 ticks
         * (64 beats is 6,144; MOD 4 at 16 beats a bar is 49,152). */
        phase = period <= 65536U ? (s->pos * 65536U / period) << 16 : (uint32_t)(((uint64_t)s->pos << 32) / period);
        new_cycle |= s->pos == 0;
    } else {
        phase = s->phase;
    }
    s->fresh = 0;
    if (new_cycle) start_cycle(s, shape, probability);
    if (!s->skip) s->value = (int16_t)shape_value(s, shape, phase, pattern);

    if (period) {
        if (++s->pos >= period) s->pos = 0;
    } else {
        uint32_t before = s->phase;
        s->phase += inc;
        if (s->phase < before) s->fresh = 1; /* wrapped: a new cycle */
    }
    return s->value;
}
