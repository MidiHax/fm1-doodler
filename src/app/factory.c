/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * Factory patterns and rhythms 1..24 and the built-in preset P00
 * (design Appendix G, §5.5). Pure C: no SDK calls. */
#include "dd_core.h"
#include <string.h>

const char *const dd_pool_names[DD_POOLS] = {"CHORD", "SCALE", "CHROM"};
const char *const dd_engine_short[DD_ENGINES] = {"PAD", "DRN", "MOT"};
const char *const dd_variation_names[DD_VARIATIONS] = {"FWD", "BWD", "PING", "PING+", "ODD/EV", "RANDOM", "WALK"};
const char *const dd_divide_names[DD_DIVIDES] = {"1/1", "1/2", "1/4", "1/8", "1/16", "1/32", "1/4T", "1/8T", "1/16T"};
const uint16_t dd_divide_ticks[DD_DIVIDES] = {
    4U * DD_PPQN, 2U * DD_PPQN, DD_PPQN, DD_PPQN / 2U, DD_PPQN / 4U, DD_PPQN / 8U,
    DD_PPQN * 2U / 3U, DD_PPQN / 3U, DD_PPQN / 6U};

/* Appendix G.1. Steps beyond a pattern's length repeat it, so lengthening
 * a pattern on a track carries on its shape. */
#define C DD_POOL_CHORD
#define S DD_POOL_SCALE
#define X DD_POOL_CHROMATIC
static const struct { const char *name; uint8_t pool, length; uint8_t steps[16]; } patterns[DD_FACTORY_PATTERNS] = {
    {"UP", C, 4, {1, 2, 3, 4}},
    {"DOWN", C, 4, {4, 3, 2, 1}},
    {"UPDOWN", C, 6, {1, 2, 3, 4, 3, 2}},
    {"PUMP", C, 8, {1, 3, 1, 4, 1, 3, 1, 5}},
    {"BROKEN", C, 8, {1, 3, 2, 4, 3, 5, 4, 6}},
    {"LEAPS", C, 8, {1, 5, 2, 6, 3, 7, 4, 8}},
    {"THIRDS", S, 8, {1, 3, 2, 4, 3, 5, 4, 6}},
    {"STEPS", S, 8, {1, 2, 3, 4, 5, 4, 3, 2}},
    {"RUN", S, 16, {1, 2, 3, 4, 5, 6, 7, 8, 9, 8, 7, 6, 5, 4, 3, 2}},
    {"TURN", S, 8, {3, 2, 3, 4, 3, 2, 1, 2}},
    {"PEDAL", S, 8, {1, 5, 1, 6, 1, 5, 1, 4}},
    {"WALK", C, 4, {1, 2, 3, 2}},
    {"OCTAVE", C, 4, {1, 4, 1, 4}},
    {"CLIMB", C, 16, {1, 2, 3, 4, 5, 6, 7, 8, 7, 6, 5, 4, 3, 2, 1, 2}},
    {"CALL", S, 8, {5, 5, 6, 5, 3, 2, 1, 1}},
    {"REPLY", S, 8, {3, 2, 1, 2, 3, 5, 6, 5}},
    {"FIFTHS", X, 4, {1, 8, 13, 8}},
    {"APPROACH", X, 4, {12, 13, 7, 8}},
    {"ZIGZAG", C, 6, {1, 3, 2, 4, 3, 5}},
    {"SPARKLE", C, 8, {5, 1, 6, 2, 7, 3, 8, 4}},
    {"FIVE", S, 5, {1, 2, 3, 5, 6}},
    {"FALL", S, 8, {8, 7, 6, 5, 4, 3, 2, 1}},
    {"HOOK", S, 7, {1, 1, 3, 1, 5, 4, 3}},
    {"ARC", C, 12, {1, 2, 3, 4, 5, 6, 7, 6, 5, 4, 3, 2}},
};
#undef C
#undef S
#undef X

/* Appendix G.2: X = 120, x = 90, o = 60, - = rest, _ = tie. A string
 * starting with 'E' is Euclidean: "E hits length rotate velocity". */
static const struct { const char *name; const char *beats; } rhythms[DD_FACTORY_RHYTHMS] = {
    {"EVEN", "xxxxxxxx"},
    {"PULSE", "XxoxXxox"},
    {"GALLOP", "X-xxX-xx"},
    {"OFFBEAT", "-x-x-x-x"},
    {"LONGSHORT", "X_xX_x"},
    {"3-3-2", "X__x__x_"},
    {"SPARSE", "X-----x---X-----"},
    {"STUTTER", "Xx--Xx--"},
    {"PUSH", "x-x-x-X_"},
    {"HOLDS", "X___x_x_"},
    {"SYNC", "-X_x-xX-"},
    {"SHUFFLE", "X-xX-x"},
    {"BUSY", "XxoxXoxoXxoxXoxx"},
    {"GAPS", "X-x--x-x--X-x---"},
    {"HALVES", "X_x_"},
    {"WHOLE", "X___"},
    {"DRUNK", "Xx-x--xX-xx-"},
    {"THREE", "X-x-x-"},
    {"FIVE", "Xx-x-Xx-x-"},
    {"BUILD", "o---o-o-x-xxXxXX"},
    {"FADE", "XXxXxx-xo-o---o-"},
    {"GHOST", "Xooxooxo"},
    {"E 3/8", "E 3 8 0 100"},
    {"E 5/8", "E 5 8 0 100"},
};

static struct dd_pattern pattern_table[DD_FACTORY_PATTERNS];
static struct dd_rhythm rhythm_table[DD_FACTORY_RHYTHMS];
static int ready;

static unsigned parse_number(const char **s)
{
    while (**s == ' ') ++*s;
    unsigned v = 0;
    while (**s >= '0' && **s <= '9') v = v * 10U + (unsigned)(*(*s)++ - '0');
    return v;
}

static void build_tables(void)
{
    for (unsigned i = 0; i < DD_FACTORY_PATTERNS; ++i) {
        struct dd_pattern *p = &pattern_table[i];
        memset(p, 0, sizeof *p);
        strncpy(p->name, patterns[i].name, sizeof p->name - 1U);
        p->pool = patterns[i].pool;
        p->length = patterns[i].length;
        for (unsigned k = 0; k < DD_PATTERN_STEPS; ++k) p->value[k] = patterns[i].steps[k % p->length];
    }
    for (unsigned i = 0; i < DD_FACTORY_RHYTHMS; ++i) {
        struct dd_rhythm *r = &rhythm_table[i];
        memset(r, 0, sizeof *r);
        strncpy(r->name, rhythms[i].name, sizeof r->name - 1U);
        const char *s = rhythms[i].beats;
        if (s[0] == 'E') {
            ++s;
            r->type = DD_RHYTHM_EUCLID;
            r->hits = (uint8_t)parse_number(&s);
            r->length = (uint8_t)parse_number(&s);
            r->rotate = (uint8_t)parse_number(&s);
            r->velocity = (uint8_t)parse_number(&s);
            continue;
        }
        r->type = DD_RHYTHM_NORMAL;
        unsigned n = 0;
        for (; s[n] && n < DD_RHYTHM_BEATS; ++n) {
            uint8_t b = DD_REST;
            switch (s[n]) {
            case 'X': b = 120; break;
            case 'x': b = 90; break;
            case 'o': b = 60; break;
            case '_': b = DD_TIE; break;
            default: break;
            }
            r->beat[n] = b;
        }
        r->length = (uint8_t)n;
    }
    ready = 1;
}

/* 1..24 factory, 25..64 the user library (library.c). */
const struct dd_pattern *dd_pattern(unsigned number)
{
    if (!ready) build_tables();
    if (number >= 1U && number <= DD_FACTORY_PATTERNS) return &pattern_table[number - 1U];
    return dd_user_pattern(number);
}

const struct dd_rhythm *dd_rhythm(unsigned number)
{
    if (!ready) build_tables();
    if (number >= 1U && number <= DD_FACTORY_RHYTHMS) return &rhythm_table[number - 1U];
    return dd_user_rhythm(number);
}

void dd_rhythm_beats(const struct dd_rhythm *r, uint8_t beat[DD_RHYTHM_BEATS])
{
    if (r->type != DD_RHYTHM_EUCLID) {
        memcpy(beat, r->beat, DD_RHYTHM_BEATS);
        return;
    }
    memset(beat, DD_REST, DD_RHYTHM_BEATS);
    unsigned n = r->length ? r->length : 1U, k = r->hits > n ? n : r->hits;
    /* Evenly spread hits (the Bresenham form of Bjorklund's algorithm). */
    for (unsigned i = 0; i < n; ++i)
        if ((i * k) % n < k) beat[(i + r->rotate) % n] = r->velocity ? r->velocity : 100U;
}

void dd_motif_select_pattern(struct dd_motif *m, unsigned number)
{
    m->pattern = (uint8_t)number;
    const struct dd_pattern *p = dd_pattern(number);
    if (p) m->pattern_len = p->length;
}

void dd_motif_select_rhythm(struct dd_motif *m, unsigned number)
{
    m->rhythm = (uint8_t)number;
    const struct dd_rhythm *r = dd_rhythm(number);
    if (r) m->rhythm_len = r->length;
}

/* Appendix G.3: MOTIF tracks 3..16 as {pattern, rhythm, octave, divide,
 * pool, lane}. Pattern 0 is NZ, with its own pool and lane. */
static const struct { uint8_t pattern, rhythm, octave, divide, pool, lane; } p00_motifs[14] = {
    {1, 1, 4, DD_DIV_8, 0, 0},       /* 3 */
    {7, 2, 4, DD_DIV_8, 0, 0},       /* 4 */
    {3, 6, 5, DD_DIV_16, 0, 0},      /* 5 */
    {12, 15, 2, DD_DIV_8, 0, 0},     /* 6 */
    {9, 13, 4, DD_DIV_16, 0, 0},     /* 7 */
    {11, 4, 3, DD_DIV_8, 0, 0},      /* 8 */
    {20, 23, 5, DD_DIV_16, 0, 0},    /* 9 */
    {13, 16, 2, DD_DIV_4, 0, 0},     /* 10 */
    {0, 1, 4, DD_DIV_8, DD_POOL_SCALE, 20},  /* 11: NZ */
    {0, 14, 5, DD_DIV_16, DD_POOL_CHORD, 25}, /* 12: NZ */
    {17, 3, 3, DD_DIV_16, 0, 0},     /* 13 */
    {21, 12, 4, DD_DIV_8T, 0, 0},    /* 14 */
    {18, 11, 3, DD_DIV_8, 0, 0},     /* 15 */
    {24, 20, 4, DD_DIV_16, 0, 0},    /* 16 */
};

void dd_preset_p00(struct dd_preset *p)
{
    memset(p, 0, sizeof *p);
    memcpy(p->name, "P00 INIT    ", 12);
    p->harmony.key = 0;
    p->harmony.mode = DD_MAJOR;
    p->harmony.degree = 0;
    p->harmony.type = DD_TRIAD;
    p->harmony.invert = 0;
    p->harmony.quantize = DD_Q_BAR;
    p->bpm10 = 1200;
    p->beats_per_bar = 4;
    p->armed_sequence = 1; /* ARM plays chord sequence 1 */
    /* G.3 and §8, §10 defaults for settings later phases use. */
    p->swing = 50;
    p->swing_grid = 0;
    p->clock_source = 0;      /* INTERNAL */
    p->follow_ticks = 0;      /* WAIT FOR START */
    p->clock_out_ports = DD_PORT_USB;
    p->transport_out_ports = DD_PORT_USB;
    p->control_channel = 15;  /* channel 16 */
    p->transpose_channel = 0xff;
    p->keyboard_mode = 1;     /* WHITE+BLACK */
    p->program_change = 1;
    p->noise_zoom = 50;
    p->noise_ruff = 50;
    p->noise_persistence = 50;
    p->noise_x = 0;
    for (unsigned i = 0; i < DD_LFOS; ++i) dd_lfo_default(&p->lfo[i], i);
    for (unsigned i = 0; i < DD_MOD_SLOTS; ++i) dd_mod_slot_default(&p->mod[i], i);
    for (unsigned i = 0; i < DD_TRACKS; ++i) {
        struct dd_track *t = &p->track[i];
        t->engine = DD_MOTIF;
        t->play = 0;
        t->mod = 1;
        t->swing = 1;
        t->ports = DD_PORT_USB;
        t->channel = (uint8_t)i;
        t->velocity = 100;
        t->range_lo = 0;
        t->range_hi = 127;
        memcpy(t->name, "TRK00 ", DD_TRACK_NAME);
        t->name[3] = (char)('0' + (i + 1U) / 10U);
        t->name[4] = (char)('0' + (i + 1U) % 10U);
        /* G.3: PAD 50 / 4 / CLOSE / strum OFF / quantize OFF; DRONE octave
         * 2, R+5, Follow CHORD, HOLD. Every track keeps all three engines'
         * settings (H.2), so these are the defaults wherever they apply. */
        t->pad.position = 50;
        t->pad.range = 4;
        t->pad.spread = DD_SPREAD_CLOSE;
        t->drone.octave = 2;
        t->drone.notes = DD_DRONE_R5;
        t->drone.follow = DD_FOLLOW_CHORD;
        t->drone.cadence = DD_CAD_HOLD;
        t->drone.gate = 50;
        struct dd_motif *m = &t->motif;
        m->octave = 4;
        m->divide = DD_DIV_8;
        m->gate = 50;
        m->accent = DD_ACCENT_RHYTHM;
        m->vel_low = 50;
        m->probability = 100;
        dd_motif_select_pattern(m, 1);
        dd_motif_select_rhythm(m, 1);
        if (i >= 2U) {
            const unsigned k = i - 2U;
            dd_motif_select_pattern(m, p00_motifs[k].pattern);
            dd_motif_select_rhythm(m, p00_motifs[k].rhythm);
            m->octave = p00_motifs[k].octave;
            m->divide = p00_motifs[k].divide;
            m->pool = p00_motifs[k].pool;
            m->lane = p00_motifs[k].lane;
            if (!m->pattern) m->pattern_len = 8;
        }
    }
    p->track[0].engine = DD_PAD;
    p->track[1].engine = DD_DRONE;
}
