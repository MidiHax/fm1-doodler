/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * Harmony (design §4.1): scales, chord building, note pools and quantized
 * changes. Pure C: no SDK calls (tools/host_tests builds it on a PC). */
#include "dd_core.h"
#include <string.h>

static const char *const sharp_names[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static const char *const flat_names[12] = {
    "C", "D" DD_FLAT, "D", "E" DD_FLAT, "E", "F", "G" DD_FLAT, "G", "A" DD_FLAT, "A", "B" DD_FLAT, "B"};
const char *const dd_degree_names[7] = {"I", "II", "III", "IV", "V", "VI", "VII"};
const char *const dd_mode_names[DD_MODES] = {
    "MAJOR", "DORIAN", "PHRYGIAN", "LYDIAN", "MIXOLYDIAN", "MINOR", "LOCRIAN",
    "HARM MINOR", "MEL MINOR", "HUNG MINOR", "MAJOR PENT", "MINOR PENT",
    "BLUES", "WHOLE TONE", "DIMINISHED", "CHROMATIC"};
const char *const dd_type_names[DD_TYPES] = {"TRIAD", "7TH", "SUS2", "SUS4", "6TH", "9TH", "ALT A", "ALT B"};
const char *const dd_quantize_names[DD_QUANTIZES] = {"OFF", "1/16", "1/8", "1/4", "BAR"};

/* Semitones above the key; 0xff ends a scale shorter than 12. */
static const uint8_t scales[DD_MODES][12] = {
    {0, 2, 4, 5, 7, 9, 11, 0xff},          /* Major */
    {0, 2, 3, 5, 7, 9, 10, 0xff},          /* Dorian */
    {0, 1, 3, 5, 7, 8, 10, 0xff},          /* Phrygian */
    {0, 2, 4, 6, 7, 9, 11, 0xff},          /* Lydian */
    {0, 2, 4, 5, 7, 9, 10, 0xff},          /* Mixolydian */
    {0, 2, 3, 5, 7, 8, 10, 0xff},          /* Minor */
    {0, 1, 3, 5, 6, 8, 10, 0xff},          /* Locrian */
    {0, 2, 3, 5, 7, 8, 11, 0xff},          /* Harmonic minor */
    {0, 2, 3, 5, 7, 9, 11, 0xff},          /* Melodic minor */
    {0, 2, 3, 6, 7, 8, 11, 0xff},          /* Hungarian minor */
    {0, 2, 4, 7, 9, 0xff},                 /* Major pentatonic */
    {0, 3, 5, 7, 10, 0xff},                /* Minor pentatonic */
    {0, 3, 5, 6, 7, 10, 0xff},             /* Blues */
    {0, 2, 4, 6, 8, 10, 0xff},             /* Whole tone */
    {0, 2, 3, 5, 6, 8, 9, 11, 0xff},       /* Diminished, whole-half */
    {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11} /* Chromatic */
};

/* ALT A and ALT B: the type for each degree I..VII (Appendix A). */
static const uint8_t alt_types[2][7] = {
    {DD_9TH, DD_7TH, DD_7TH, DD_6TH, DD_7TH, DD_9TH, DD_TRIAD},
    {DD_SUS2, DD_SUS4, DD_7TH, DD_SUS2, DD_SUS4, DD_7TH, DD_7TH},
};

unsigned dd_resolve_type(unsigned type, unsigned degree)
{
    if (type == DD_ALT_A || type == DD_ALT_B) return alt_types[type - DD_ALT_A][degree % 7U];
    return type < DD_TYPES ? type : DD_TRIAD;
}

/* Scale step i (may pass the octave), in semitones above the key. */
static unsigned step_semitones(const struct dd_harmony *h, unsigned i)
{
    return h->scale[i % h->scale_size] + 12U * (i / h->scale_size);
}

static void build_pool(uint16_t pcs, unsigned key, uint8_t pool[128], uint8_t *size)
{
    unsigned n = 0;
    for (unsigned note = 0; note < 128U; ++note)
        if ((pcs >> ((note + 12U - key % 12U) % 12U)) & 1U) pool[n++] = (uint8_t)note;
    *size = (uint8_t)n;
}

static void derive(struct dd_harmony *h)
{
    const struct dd_harmony_settings *s = &h->now;
    unsigned mode = s->mode < DD_MODES ? s->mode : DD_MAJOR;
    unsigned n = 0;
    while (n < 12U && scales[mode][n] != 0xff) {
        h->scale[n] = scales[mode][n];
        ++n;
    }
    h->scale_size = (uint8_t)n;
    unsigned degree = s->degree % 7U;
    unsigned type = dd_resolve_type(s->type, degree);
    h->chord_type = (uint8_t)type;

    /* Stack every other scale note from the degree (§4.1). Offsets are in
     * scale steps from the chord root. */
    static const uint8_t shapes[6][DD_MAX_CHORD + 1] = {
        /* count, then step offsets */
        {3, 0, 2, 4},        /* TRIAD */
        {4, 0, 2, 4, 6},     /* 7TH */
        {3, 0, 1, 4},        /* SUS2 */
        {3, 0, 3, 4},        /* SUS4 */
        {4, 0, 2, 4, 5},     /* 6TH */
        {5, 0, 2, 4, 6, 8},  /* 9TH */
    };
    const uint8_t *shape = shapes[type];
    h->chord_size = shape[0];
    h->chord_pcs = 0;
    for (unsigned i = 0; i < shape[0]; ++i) {
        unsigned semis = step_semitones(h, degree + shape[1 + i]);
        h->chord[i] = (uint8_t)semis;
        h->chord_pcs |= (uint16_t)(1U << (semis % 12U));
    }
    h->chord_root = (uint8_t)((s->key + h->chord[0]) % 12U);
    h->scale_pcs = 0;
    for (unsigned i = 0; i < n; ++i) h->scale_pcs |= (uint16_t)(1U << h->scale[i]);
    build_pool(h->chord_pcs, s->key, h->chord_pool, &h->chord_pool_size);
    build_pool(h->scale_pcs, s->key, h->scale_pool, &h->scale_pool_size);
}

void dd_harmony_init(struct dd_harmony *h, const struct dd_harmony_settings *s)
{
    memset(h, 0, sizeof *h);
    dd_harmony_apply(h, s);
}

static uint8_t clamp_add(unsigned v, int off, unsigned hi)
{
    int x = (int)v + off;
    return (uint8_t)(x < 0 ? 0 : x > (int)hi ? (int)hi : x);
}

/* now = base + the wanted modulation offsets. */
static void land(struct dd_harmony *h)
{
    h->now = h->base;
    h->now.key = clamp_add(h->base.key, h->mod[DD_HMOD_KEY], 11U);
    h->now.mode = clamp_add(h->base.mode, h->mod[DD_HMOD_MODE], DD_MODES - 1U);
    h->now.degree = clamp_add(h->base.degree, h->mod[DD_HMOD_DEGREE], 6U);
    h->now.type = clamp_add(h->base.type, h->mod[DD_HMOD_TYPE], DD_TYPES - 1U);
    memcpy(h->mod_now, h->mod, sizeof h->mod_now);
    ++h->serial;
    derive(h);
}

static int mod_pending(const struct dd_harmony *h) { return memcmp(h->mod, h->mod_now, sizeof h->mod) != 0; }

void dd_harmony_apply(struct dd_harmony *h, const struct dd_harmony_settings *s)
{
    struct dd_harmony_settings b = *s;
    b.key %= 12U;
    b.degree %= 7U;
    if (b.mode >= DD_MODES) b.mode = DD_MAJOR;
    if (b.type >= DD_TYPES) b.type = DD_TRIAD;
    if (b.quantize >= DD_QUANTIZES) b.quantize = DD_Q_BAR;
    h->base = b;
    h->next = b;
    h->degree_pending = 0;
    land(h);
}

void dd_harmony_modulate(struct dd_harmony *h, const int8_t offset[DD_HMODS])
{
    memcpy(h->mod, offset, sizeof h->mod);
    if (mod_pending(h) && h->base.quantize == DD_Q_OFF) land(h);
}

void dd_harmony_unmodulate(struct dd_harmony *h)
{
    memset(h->mod, 0, sizeof h->mod);
    if (mod_pending(h) || memcmp(&h->now, &h->base, sizeof h->now)) land(h);
}

void dd_harmony_request_degree(struct dd_harmony *h, unsigned degree)
{
    h->next.degree = (uint8_t)(degree % 7U);
    h->degree_pending = 1;
    if (h->base.quantize == DD_Q_OFF) dd_harmony_apply(h, &h->next);
}

void dd_harmony_request_key(struct dd_harmony *h, unsigned key) { h->next.key = (uint8_t)(key % 12U); }
void dd_harmony_request_mode(struct dd_harmony *h, unsigned mode)
{
    if (mode < DD_MODES) h->next.mode = (uint8_t)mode;
}
void dd_harmony_request_type(struct dd_harmony *h, unsigned type)
{
    if (type < DD_TYPES) h->next.type = (uint8_t)type;
}
void dd_harmony_request_invert(struct dd_harmony *h, unsigned on) { h->next.invert = (uint8_t)!!on; }
void dd_harmony_set_quantize(struct dd_harmony *h, unsigned quantize)
{
    if (quantize >= DD_QUANTIZES) return;
    h->now.quantize = h->base.quantize = h->next.quantize = (uint8_t)quantize;
}

int dd_harmony_quantize_tick(struct dd_harmony *h, uint32_t tick, uint32_t bar_ticks)
{
    if (!h->degree_pending && !mod_pending(h)) return 0;
    static const uint16_t grid[DD_QUANTIZES] = {1, DD_PPQN / 4U, DD_PPQN / 2U, DD_PPQN, 0};
    uint32_t g = h->base.quantize == DD_Q_BAR ? bar_ticks : grid[h->base.quantize];
    if (g > 1U && tick % g) return 0;
    /* A degree change lands what was armed with it; a modulation change
     * alone leaves armed key, mode and type changes waiting. */
    if (h->degree_pending) dd_harmony_apply(h, &h->next);
    else land(h);
    return 1;
}

int dd_harmony_has_pending(const struct dd_harmony *h)
{
    return h->degree_pending || h->next.key != h->base.key || h->next.mode != h->base.mode ||
           h->next.type != h->base.type || h->next.invert != h->base.invert;
}

static char *put(char *p, const char *s)
{
    while (*s) *p++ = *s++;
    return p;
}

int dd_spell_flats(const struct dd_harmony_settings *s)
{
    /* Semitones from the mode's tonic down to its parent major's tonic. The
     * minor-flavoured scales take the relative major's signature; the
     * symmetric ones take their own. */
    static const uint8_t parent[DD_MODES] = {0, 2, 4, 5, 7, 9, 11, 9, 9, 9, 0, 9, 9, 0, 0, 0};
    unsigned mode = s->mode < DD_MODES ? s->mode : DD_MAJOR;
    unsigned tonic = (s->key % 12U + 12U - parent[mode]) % 12U;
    return tonic == 5U || tonic == 10U || tonic == 3U || tonic == 8U || tonic == 1U;
}

const char *dd_note_name(unsigned pitch_class, int flats)
{
    return (flats ? flat_names : sharp_names)[pitch_class % 12U];
}

const char *dd_key_name(const struct dd_harmony_settings *s)
{
    return dd_note_name(s->key, dd_spell_flats(s));
}

/* Intervals of the current chord above its root (0 if the chord has no such
 * note). */
struct shape { unsigned third, fifth, seventh, ninth; };
static struct shape chord_shape(const struct dd_harmony *h)
{
    struct shape c = {0, 0, 0, 0};
    unsigned n = h->chord_size, type = h->chord_type;
    if (type == DD_SUS2 || type == DD_SUS4) return c;
    if (n > 1U) c.third = (unsigned)(h->chord[1] - h->chord[0]);
    if (n > 2U) c.fifth = (unsigned)(h->chord[2] - h->chord[0]);
    if (n > 3U && (type == DD_7TH || type == DD_9TH)) c.seventh = (unsigned)(h->chord[3] - h->chord[0]);
    if (n > 4U && type == DD_9TH) c.ninth = (unsigned)(h->chord[4] - h->chord[0]);
    return c;
}

void dd_chord_name(const struct dd_harmony *h, char out[DD_CHORD_NAME])
{
    char *p = put(out, dd_note_name(h->chord_root, dd_spell_flats(&h->now)));
    unsigned type = h->chord_type;
    if (type == DD_SUS2 || type == DD_SUS4) {
        put(p, type == DD_SUS2 ? "sus2" : "sus4")[0] = 0;
        return;
    }
    struct shape c = chord_shape(h);
    int minor = c.third == 3U, major = c.third == 4U;
    int dim = minor && c.fifth == 6U, aug = major && c.fifth == 8U;
    if (type == DD_TRIAD) {
        p = put(p, dim ? DD_DIM : aug ? "+" : minor ? "m" : major ? "" : "?");
        if (major && c.fifth == 6U) p = put(p, DD_FLAT "5");
    } else if (type == DD_6TH) {
        p = put(p, minor ? "m6" : major ? "6" : "?6");
        if (c.fifth == 6U) p = put(p, DD_FLAT "5");
        else if (c.fifth == 8U) p = put(p, "#5");
    } else {
        /* 7TH and 9TH. A natural ninth names the chord a 9; an altered one
         * is added to the seventh chord (m7b9). */
        int nine = type == DD_9TH && c.ninth == 14U;
        const char *ext = nine ? "9" : "7";
        if (dim && c.seventh == 9U) {
            p = put(p, DD_DIM);
            p = put(p, ext);
        } else if (aug) {
            p = put(p, c.seventh == 11U ? "+maj" : "+");
            p = put(p, ext);
        } else {
            p = put(p, minor ? "m" : major ? "" : "?");
            if (c.seventh == 11U) p = put(p, minor ? "M" : "maj");
            p = put(p, ext);
            if (c.fifth == 6U) p = put(p, DD_FLAT "5");
            else if (c.fifth == 8U) p = put(p, "#5");
        }
        if (type == DD_9TH && c.ninth == 13U) p = put(p, DD_FLAT "9");
        else if (type == DD_9TH && c.ninth == 15U) p = put(p, "#9");
    }
    *p = 0;
}

void dd_degree_name(const struct dd_harmony *h, char out[DD_DEGREE_NAME])
{
    static const char *const lower[7] = {"i", "ii", "iii", "iv", "v", "vi", "vii"};
    struct shape c = chord_shape(h);
    int minor = c.third == 3U;
    unsigned degree = h->now.degree % 7U;
    char *p = put(out, (minor ? lower : dd_degree_names)[degree]);
    if (minor && c.fifth == 6U) p = put(p, c.seventh == 10U ? DD_HALFDIM : DD_DIM);
    else if (c.third == 4U && c.fifth == 8U) p = put(p, "+");
    *p = 0;
}

int dd_pool_note(const struct dd_harmony *h, unsigned pool, unsigned octave, unsigned step, unsigned value)
{
    if (!value) return -1;
    if (pool == DD_POOL_CHROMATIC) {
        unsigned note = (octave + 1U) * 12U + h->now.key + step + value - 1U;
        return note < 128U ? (int)note : -1;
    }
    const uint8_t *p = pool == DD_POOL_SCALE ? h->scale_pool : h->chord_pool;
    unsigned size = pool == DD_POOL_SCALE ? h->scale_pool_size : h->chord_pool_size;
    /* CHORD starts from the chord's root in the octave; SCALE from the key's
     * root (§5.4: SCALE and CHROMATIC don't move with the degree). */
    unsigned base = (octave + 1U) * 12U + (pool == DD_POOL_SCALE ? h->now.key : h->chord_root);
    unsigned i = 0;
    while (i < size && p[i] < base) ++i;
    i += step + value - 1U;
    return i < size ? p[i] : -1;
}

uint32_t dd_rand(uint32_t *state)
{
    uint32_t x = *state ? *state : 0x9e3779b9U;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}
