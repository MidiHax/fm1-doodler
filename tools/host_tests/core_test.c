/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * Host tests of Doodler's core (src/app/dd_core.h): harmony, factory
 * content, the MOTIF engine, the sequencer tick, the event queue and the
 * router. Built and run by run.bat. */
#include "dd_core.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures, checks;

#define CHECK(cond) check_((cond), #cond, __FILE__, __LINE__)
static void check_(int ok, const char *what, const char *file, int line)
{
    ++checks;
    if (!ok) {
        ++failures;
        printf("FAIL %s:%d: %s\n", file, line, what);
    }
}
#define CHECK_STR(a, b) check_str_((a), (b), __FILE__, __LINE__)
static void check_str_(const char *a, const char *b, const char *file, int line)
{
    ++checks;
    if (strcmp(a, b)) {
        ++failures;
        printf("FAIL %s:%d: \"%s\" != \"%s\"\n", file, line, a, b);
    }
}

static struct dd_harmony_settings settings(unsigned key, unsigned mode, unsigned degree, unsigned type)
{
    struct dd_harmony_settings s = {0};
    s.key = (uint8_t)key;
    s.mode = (uint8_t)mode;
    s.degree = (uint8_t)degree;
    s.type = (uint8_t)type;
    s.quantize = DD_Q_BAR;
    return s;
}

static const char *name_of(unsigned key, unsigned mode, unsigned degree, unsigned type)
{
    static char out[DD_CHORD_NAME];
    static struct dd_harmony h;
    struct dd_harmony_settings s = settings(key, mode, degree, type);
    dd_harmony_init(&h, &s);
    dd_chord_name(&h, out);
    CHECK(strlen(out) < DD_CHORD_NAME);
    return out;
}

static const char *numeral_of(unsigned key, unsigned mode, unsigned degree, unsigned type)
{
    static char out[DD_DEGREE_NAME];
    static struct dd_harmony h;
    struct dd_harmony_settings s = settings(key, mode, degree, type);
    dd_harmony_init(&h, &s);
    dd_degree_name(&h, out);
    return out;
}

static const char *key_of(unsigned key, unsigned mode)
{
    struct dd_harmony_settings s = settings(key, mode, 0, DD_TRIAD);
    return dd_key_name(&s);
}

#define FL DD_FLAT

static void test_harmony(void)
{
    struct dd_harmony h;
    struct dd_harmony_settings s = settings(0, DD_MAJOR, 0, DD_TRIAD);
    dd_harmony_init(&h, &s);
    CHECK(h.scale_size == 7);
    CHECK(h.chord_size == 3 && h.chord[0] == 0 && h.chord[1] == 4 && h.chord[2] == 7);
    CHECK(h.chord_pcs == ((1 << 0) | (1 << 4) | (1 << 7)));
    CHECK(h.chord_pool[0] == 0 && h.chord_pool[1] == 4 && h.chord_pool[2] == 7 && h.chord_pool[3] == 12);

    /* Diatonic names in C major. */
    CHECK_STR(name_of(0, DD_MAJOR, 0, DD_TRIAD), "C");
    CHECK_STR(name_of(0, DD_MAJOR, 1, DD_TRIAD), "Dm");
    CHECK_STR(name_of(0, DD_MAJOR, 6, DD_TRIAD), "B" DD_DIM);
    CHECK_STR(name_of(0, DD_MAJOR, 4, DD_7TH), "G7");
    CHECK_STR(name_of(0, DD_MAJOR, 0, DD_7TH), "Cmaj7");
    CHECK_STR(name_of(0, DD_MAJOR, 1, DD_7TH), "Dm7");
    CHECK_STR(name_of(0, DD_MAJOR, 6, DD_7TH), "Bm7" FL "5");
    CHECK_STR(name_of(0, DD_MAJOR, 4, DD_SUS4), "Gsus4");
    CHECK_STR(name_of(0, DD_MAJOR, 3, DD_6TH), "F6");
    CHECK_STR(name_of(0, DD_MAJOR, 1, DD_6TH), "Dm6");
    CHECK_STR(name_of(0, DD_MAJOR, 4, DD_9TH), "G9");
    CHECK_STR(name_of(9, DD_MINOR, 0, DD_TRIAD), "Am");
    CHECK_STR(name_of(9, DD_HARMONIC_MINOR, 6, DD_7TH), "G#" DD_DIM "7");
    CHECK_STR(name_of(9, DD_HARMONIC_MINOR, 0, DD_7TH), "AmM7");
    CHECK_STR(name_of(9, DD_HARMONIC_MINOR, 2, DD_TRIAD), "C+");
    CHECK_STR(name_of(9, DD_HARMONIC_MINOR, 2, DD_7TH), "C+maj7");
    CHECK_STR(name_of(9, DD_HARMONIC_MINOR, 4, DD_9TH), "E7" FL "9");
    CHECK_STR(name_of(4, DD_PHRYGIAN, 0, DD_9TH), "Em7" FL "9");
    CHECK_STR(name_of(0, DD_MAJOR, 2, DD_9TH), "Em7" FL "9");

    /* Spelling follows the key signature. */
    CHECK_STR(name_of(2, DD_MINOR, 5, DD_TRIAD), "B" FL);      /* D minor: VI = Bb */
    CHECK_STR(name_of(4, DD_MAJOR, 2, DD_TRIAD), "G#m");       /* E major: iii = G#m */
    CHECK_STR(name_of(3, DD_MAJOR, 4, DD_7TH), "B" FL "7");    /* Eb major: V7 = Bb7 */
    CHECK_STR(name_of(1, DD_DORIAN, 0, DD_TRIAD), "C#m");      /* C# Dorian (parent B) */
    CHECK_STR(key_of(10, DD_MAJOR), "B" FL);
    CHECK_STR(key_of(1, DD_MAJOR), "D" FL);
    CHECK_STR(key_of(1, DD_MINOR), "C#");
    CHECK_STR(key_of(6, DD_MAJOR), "F#");
    CHECK_STR(key_of(3, DD_MINOR), "D#");
    CHECK_STR(key_of(10, DD_MINOR), "B" FL);
    CHECK_STR(key_of(0, DD_MAJOR), "C");

    /* Roman numerals carry the chord's quality. */
    static const char *const triads[7] = {"I", "ii", "iii", "IV", "V", "vi", "vii" DD_DIM};
    for (unsigned d = 0; d < 7; ++d) CHECK_STR(numeral_of(0, DD_MAJOR, d, DD_TRIAD), triads[d]);
    CHECK_STR(numeral_of(0, DD_MAJOR, 6, DD_7TH), "vii" DD_HALFDIM);
    CHECK_STR(numeral_of(9, DD_HARMONIC_MINOR, 6, DD_7TH), "vii" DD_DIM);
    CHECK_STR(numeral_of(9, DD_HARMONIC_MINOR, 2, DD_TRIAD), "III+");
    CHECK_STR(numeral_of(9, DD_MINOR, 0, DD_TRIAD), "i");
    CHECK_STR(numeral_of(0, DD_MAJOR, 1, DD_SUS4), "II");

    /* Appendix A examples. */
    static const char *const alt_a[7] = {"Cmaj9", "Dm7", "Em7", "F6", "G7", "Am9", "B" DD_DIM};
    static const char *const alt_b[7] = {"Csus2", "Dsus4", "Em7", "Fsus2", "Gsus4", "Am7", "Bm7" FL "5"};
    for (unsigned d = 0; d < 7; ++d) {
        CHECK_STR(name_of(0, DD_MAJOR, d, DD_ALT_A), alt_a[d]);
        CHECK_STR(name_of(0, DD_MAJOR, d, DD_ALT_B), alt_b[d]);
    }

    /* Every key, mode, degree and type gives a name that fits. */
    for (unsigned k = 0; k < 12; ++k)
        for (unsigned m = 0; m < DD_MODES; ++m)
            for (unsigned d = 0; d < 7; ++d)
                for (unsigned t = 0; t < DD_TYPES; ++t) {
                    (void)name_of(k, m, d, t);
                    CHECK(strlen(numeral_of(k, m, d, t)) < DD_DEGREE_NAME);
                }

    /* A 5-note scale wraps: degree VI of C major pentatonic is C again. */
    s = settings(0, DD_MAJOR_PENTATONIC, 5, DD_TRIAD);
    dd_harmony_init(&h, &s);
    CHECK(h.chord_root == 0);

    /* Quantized degree change at the bar; key/type armed until then. */
    s = settings(0, DD_MAJOR, 0, DD_TRIAD);
    dd_harmony_init(&h, &s);
    dd_harmony_request_type(&h, DD_7TH);
    CHECK(h.now.type == DD_TRIAD && dd_harmony_has_pending(&h));
    dd_harmony_request_degree(&h, 4);
    CHECK(!dd_harmony_quantize_tick(&h, 100, 384));
    CHECK(h.now.degree == 0);
    CHECK(dd_harmony_quantize_tick(&h, 384, 384));
    CHECK(h.now.degree == 4 && h.now.type == DD_7TH && !dd_harmony_has_pending(&h));
    /* Quantize OFF applies at once. */
    dd_harmony_set_quantize(&h, DD_Q_OFF);
    dd_harmony_request_degree(&h, 1);
    CHECK(h.now.degree == 1);
    /* 1/8: only on 48-tick boundaries. */
    dd_harmony_set_quantize(&h, DD_Q_8);
    dd_harmony_request_degree(&h, 2);
    CHECK(!dd_harmony_quantize_tick(&h, 47, 384));
    CHECK(dd_harmony_quantize_tick(&h, 48, 384));

    /* Pools: CHORD starts at the chord root in the octave, SCALE at the key. */
    s = settings(0, DD_MAJOR, 4, DD_TRIAD); /* G major chord in C */
    dd_harmony_init(&h, &s);
    CHECK(dd_pool_note(&h, DD_POOL_CHORD, 4, 0, 1) == 67);
    CHECK(dd_pool_note(&h, DD_POOL_CHORD, 4, 0, 2) == 71);
    CHECK(dd_pool_note(&h, DD_POOL_CHORD, 4, 0, 4) == 79);
    CHECK(dd_pool_note(&h, DD_POOL_SCALE, 4, 0, 1) == 60);
    CHECK(dd_pool_note(&h, DD_POOL_SCALE, 4, 0, 3) == 64);
    CHECK(dd_pool_note(&h, DD_POOL_CHROMATIC, 4, 0, 8) == 67);
    CHECK(dd_pool_note(&h, DD_POOL_CHORD, 9, 0, 9) == -1); /* off the top */
}

static void test_factory(void)
{
    const struct dd_pattern *p = dd_pattern(1);
    CHECK(p && !strcmp(p->name, "UP") && p->length == 4 && p->value[4] == 1);
    CHECK(dd_pattern(24) && dd_pattern(25) && dd_pattern(65) == NULL && dd_pattern(0) == NULL);
    const struct dd_rhythm *r = dd_rhythm(10);
    CHECK(r && r->length == 8 && r->beat[0] == 120 && r->beat[1] == DD_TIE && r->beat[4] == 90);
    uint8_t b[DD_RHYTHM_BEATS];
    dd_rhythm_beats(dd_rhythm(23), b); /* E 3/8: x..x..x. */
    CHECK(b[0] == 100 && !b[1] && !b[2] && b[3] == 100 && !b[4] && !b[5] && b[6] == 100 && !b[7]);
    dd_rhythm_beats(dd_rhythm(24), b); /* E 5/8 */
    unsigned hits = 0;
    for (unsigned i = 0; i < 8; ++i) hits += b[i] != 0;
    CHECK(hits == 5);

    struct dd_preset p00;
    dd_preset_p00(&p00);
    CHECK(p00.track[0].engine == DD_PAD && p00.track[1].engine == DD_DRONE);
    CHECK(p00.track[2].motif.pattern == 1 && p00.track[2].motif.pattern_len == 4);
    CHECK(p00.track[13].motif.divide == DD_DIV_8T && p00.track[13].motif.rhythm == 12);
    CHECK(p00.track[10].motif.pattern == DD_PATTERN_NZ && p00.track[10].motif.lane == 20);
    for (unsigned i = 0; i < DD_TRACKS; ++i) CHECK(!p00.track[i].play && p00.track[i].channel == i);
}

static void test_variations(void)
{
    static const struct { unsigned v; unsigned seq[12]; } cases[] = {
        {DD_FWD, {0, 1, 2, 3, 0, 1, 2, 3, 0, 1, 2, 3}},
        {DD_BWD, {3, 2, 1, 0, 3, 2, 1, 0, 3, 2, 1, 0}},
        {DD_PINGPONG, {0, 1, 2, 3, 2, 1, 0, 1, 2, 3, 2, 1}},
        {DD_PINGPONG_PLUS, {0, 1, 2, 3, 3, 2, 1, 0, 0, 1, 2, 3}},
        {DD_ODD_EVEN, {0, 2, 1, 3, 0, 2, 1, 3, 0, 2, 1, 3}},
    };
    for (unsigned c = 0; c < sizeof cases / sizeof cases[0]; ++c)
        for (unsigned n = 0; n < 12; ++n) {
            uint8_t walk = 0;
            uint32_t rng = 1;
            CHECK(dd_variation_index(cases[c].v, 4, n, &walk, &rng) == cases[c].seq[n]);
        }
    /* WALK moves by one step at a time and stays in range. */
    uint8_t walk = 0;
    uint32_t rng = 12345;
    unsigned prev = dd_variation_index(DD_WALK, 5, 0, &walk, &rng);
    CHECK(prev == 0);
    for (unsigned n = 1; n < 200; ++n) {
        unsigned i = dd_variation_index(DD_WALK, 5, n, &walk, &rng);
        CHECK(i < 5 && (i == prev + 1 || i + 1 == prev));
        prev = i;
    }
    for (unsigned n = 0; n < 200; ++n) CHECK(dd_variation_index(DD_RANDOM, 7, n, &walk, &rng) < 7);
}

/* ---- Note capture ---------------------------------------------------------- */
static struct dd_note notes[512];
static unsigned note_count;
static void capture(void *context, const struct dd_note *n)
{
    (void)context;
    if (note_count < 512) notes[note_count++] = *n;
}

static const struct dd_noise noise = {0, 50, 50, 50};
static void run_motif(struct dd_track *t, const struct dd_harmony *h, uint32_t ticks)
{
    struct dd_motif_state s;
    note_count = 0;
    dd_motif_reset(&s, 0, 1);
    for (uint32_t tick = 0; tick < ticks; ++tick) dd_motif_tick(&s, t, 2, h, &noise, tick, 4U * DD_PPQN, capture, NULL);
}

static void test_motif(void)
{
    struct dd_preset p;
    dd_preset_p00(&p);
    struct dd_harmony h;
    dd_harmony_init(&h, &p.harmony);
    struct dd_track t = p.track[2]; /* UP / EVEN / octave 4 / 1/8 / gate 50 */

    run_motif(&t, &h, 384);
    static const uint8_t up[8] = {60, 64, 67, 72, 60, 64, 67, 72};
    CHECK(note_count == 8);
    for (unsigned i = 0; i < note_count && i < 8; ++i) {
        CHECK(notes[i].pitch == up[i]);
        CHECK(notes[i].tick == i * 48U);
        CHECK(notes[i].length == 24);
        CHECK(notes[i].velocity == 90);
    }

    /* Ties extend, then the gate applies: HOLDS = X___x_x_. */
    dd_motif_select_rhythm(&t.motif, 10);
    run_motif(&t, &h, 384);
    CHECK(note_count == 3);
    CHECK(notes[0].tick == 0 && notes[0].length == 3 * 48 + 24 && notes[0].velocity == 120);
    CHECK(notes[1].tick == 4 * 48 && notes[1].length == 48 + 24 && notes[1].pitch == 64);
    CHECK(notes[2].tick == 6 * 48 && notes[2].length == 72 && notes[2].pitch == 67);

    /* Rests don't move the pattern on: OFFBEAT = -x-x-x-x. */
    dd_motif_select_rhythm(&t.motif, 4);
    run_motif(&t, &h, 384);
    CHECK(note_count == 4);
    for (unsigned i = 0; i < note_count && i < 4; ++i) {
        CHECK(notes[i].pitch == up[i]);
        CHECK(notes[i].tick == (2 * i + 1) * 48U);
    }

    /* LEGATO: each note lasts until the next starts, across rests. */
    t.motif.gate = DD_GATE_LEGATO;
    run_motif(&t, &h, 384);
    CHECK(note_count == 4 && notes[0].length == 96);

    /* FIXED accent uses the track velocity; 1/16 divide halves the spacing. */
    t.motif.gate = 50;
    t.motif.accent = DD_ACCENT_FIXED;
    t.velocity = 77;
    dd_motif_select_rhythm(&t.motif, 1);
    t.motif.divide = DD_DIV_16;
    run_motif(&t, &h, 96);
    CHECK(note_count == 4 && notes[1].tick == 24 && notes[0].velocity == 77 && notes[0].length == 12);

    /* Triplets: 1/8T = 32 ticks. */
    t.motif.divide = DD_DIV_8T;
    run_motif(&t, &h, 96);
    CHECK(note_count == 3 && notes[2].tick == 64);

    /* The pattern's pool: THIRDS is SCALE: C E D F E G F A. */
    dd_motif_select_pattern(&t.motif, 7);
    t.motif.divide = DD_DIV_8;
    run_motif(&t, &h, 384);
    static const uint8_t thirds[8] = {60, 64, 62, 65, 64, 67, 65, 69};
    CHECK(note_count == 8);
    for (unsigned i = 0; i < note_count && i < 8; ++i) CHECK(notes[i].pitch == thirds[i]);

    /* NZ: the noise value for each step indexes the track's own pool. */
    run_motif(&p.track[10], &h, 384); /* lane 20, SCALE, octave 4, rhythm 1 at 1/8 */
    CHECK(note_count == 8);
    for (unsigned i = 0; i < note_count && i < 8; ++i)
        CHECK(notes[i].pitch == dd_pool_note(&h, DD_POOL_SCALE, 4, 0, dd_noise_value(&noise, 20, i)));
}

static void test_seq(void)
{
    struct dd_preset p;
    dd_preset_p00(&p);
    p.track[2].play = 1;
    struct dd_seq q;
    dd_seq_init(&q, &p, 7);
    dd_seq_start(&q);
    note_count = 0;
    for (unsigned i = 0; i < 100; ++i) dd_seq_run_tick(&q, capture, NULL);
    dd_harmony_request_degree(&q.harmony, 4); /* V, at tick 100: lands on the bar */
    int changed_at = -1;
    for (unsigned i = 100; i < 768; ++i)
        if (dd_seq_run_tick(&q, capture, NULL)) changed_at = (int)i;
    CHECK(changed_at == 384);
    CHECK(note_count == 16);
    static const uint8_t expect[16] = {60, 64, 67, 72, 60, 64, 67, 72, 67, 71, 74, 79, 67, 71, 74, 79};
    for (unsigned i = 0; i < note_count && i < 16; ++i) CHECK(notes[i].pitch == expect[i]);

    /* Pause at tick 800, resume at 900: it picks up at the next bar (1152)
     * from where it stopped. */
    note_count = 0;
    while (q.tick < 800) dd_seq_run_tick(&q, capture, NULL);
    unsigned before = note_count;
    p.track[2].play = 0;
    while (q.tick < 900) dd_seq_run_tick(&q, capture, NULL);
    CHECK(note_count == before);
    p.track[2].play = 1;
    while (q.tick < 1200) dd_seq_run_tick(&q, capture, NULL);
    CHECK(note_count == before + 1);
    CHECK(note_count && notes[note_count - 1].tick == 1152);

    /* Every playing track sounds. PAD and DRONE hold
     * their notes: 4 and 2 note-ons in the first bar. */
    dd_preset_p00(&p);
    for (unsigned i = 0; i < DD_TRACKS; ++i) p.track[i].play = 1;
    dd_seq_init(&q, &p, 7);
    dd_seq_start(&q);
    note_count = 0;
    for (unsigned i = 0; i < 384; ++i) dd_seq_run_tick(&q, capture, NULL);
    unsigned per_track[DD_TRACKS] = {0};
    for (unsigned i = 0; i < note_count; ++i) ++per_track[notes[i].track];
    CHECK(per_track[0] == 4 && per_track[1] == 2 && per_track[10] == 8 && per_track[11]);
    CHECK(per_track[2] == 8 && per_track[6] == 16 && per_track[9] == 1); /* WHOLE: one per bar */
}

/* ---- PAD ------------------------------------------------------------------- */
static unsigned voicing_of(unsigned degree, unsigned type, unsigned spread, unsigned position, unsigned range,
                           uint8_t out[DD_PAD_NOTES])
{
    static struct dd_harmony h;
    static struct dd_pad_state s;
    struct dd_harmony_settings hs = settings(0, DD_MAJOR, degree, type);
    dd_harmony_init(&h, &hs);
    dd_pad_reset(&s, 1);
    struct dd_pad p = {0};
    p.position = (uint8_t)position;
    p.range = (uint8_t)range;
    p.spread = (uint8_t)spread;
    return dd_pad_voicing(&s, &p, &h, out);
}

static int notes_are(const uint8_t *v, unsigned n, const uint8_t *expect, unsigned m)
{
    return n == m && !memcmp(v, expect, n);
}

static void test_pad_voicing(void)
{
    uint8_t v[DD_PAD_NOTES];
    unsigned n;
    /* C major, Position 50: centre 66, nearest chord note G4 (67). */
    n = voicing_of(0, DD_TRIAD, DD_SPREAD_CLOSE, 50, 4, v);
    CHECK(notes_are(v, n, (const uint8_t[]){64, 67, 72, 76}, 4));
    n = voicing_of(0, DD_TRIAD, DD_SPREAD_OPEN, 50, 4, v);
    CHECK(notes_are(v, n, (const uint8_t[]){55, 64, 72, 79}, 4));
    n = voicing_of(0, DD_TRIAD, DD_SPREAD_ROOT_CLOSE, 50, 4, v);
    CHECK(notes_are(v, n, (const uint8_t[]){60, 64, 67, 72}, 4));
    n = voicing_of(0, DD_TRIAD, DD_SPREAD_ROOT_5THS, 50, 4, v);
    CHECK(notes_are(v, n, (const uint8_t[]){48, 55, 67, 72}, 4));
    /* G7: root G2 (43, allowed low as the root), then B and F only. */
    n = voicing_of(4, DD_7TH, DD_SPREAD_ROOT_37, 50, 4, v);
    CHECK(notes_are(v, n, (const uint8_t[]){43, 59, 65, 71}, 4));
    /* Low register: at Position 0 only C1 survives; the 3 dropped notes are
     * replaced above with C2, G2 (root, fifth) and C3. */
    n = voicing_of(0, DD_TRIAD, DD_SPREAD_CLOSE, 0, 4, v);
    CHECK(notes_are(v, n, (const uint8_t[]){24, 36, 43, 48}, 4));
    /* Range: 1 and 24 notes, ascending, unique, in the chord. */
    n = voicing_of(0, DD_TRIAD, DD_SPREAD_CLOSE, 50, 1, v);
    CHECK(notes_are(v, n, (const uint8_t[]){67}, 1));
    for (unsigned spread = 0; spread < DD_SPREADS; ++spread)
        for (unsigned pos = 0; pos <= 100; pos += 5)
            for (unsigned range = 1; range <= DD_PAD_NOTES; range += 3) {
                n = voicing_of(1, DD_9TH, spread, pos, range, v);
                CHECK(n >= 1 && n <= range + 1U);
                for (unsigned i = 1; i < n; ++i) CHECK(v[i] > v[i - 1]);
                for (unsigned i = 0; i < n; ++i) CHECK(v[i] <= 127);
            }

    /* SPARSE: a subset of CLOSE, never empty. */
    for (unsigned seed = 1; seed < 50; ++seed) {
        struct dd_harmony h;
        struct dd_harmony_settings hs = settings(0, DD_MAJOR, 0, DD_9TH);
        dd_harmony_init(&h, &hs);
        struct dd_pad_state s;
        dd_pad_reset(&s, seed);
        struct dd_pad p = {50, 8, DD_SPREAD_SPARSE, 0, 0, 0};
        uint8_t close[DD_PAD_NOTES];
        unsigned cn = voicing_of(0, DD_9TH, DD_SPREAD_CLOSE, 50, 8, close);
        n = dd_pad_voicing(&s, &p, &h, v);
        CHECK(n >= 1 && n <= cn);
        for (unsigned i = 0; i < n; ++i) CHECK(memchr(close, v[i], cn) != NULL);
    }

    /* Chord Invert: I then IV, 3 notes. Without it IV is C F A (centre
     * F4); with it, the window nearest C E G... F A C above. */
    {
        struct dd_harmony h;
        struct dd_pad_state s;
        struct dd_pad p = {50, 3, DD_SPREAD_CLOSE, 0, 0, 0};
        struct dd_harmony_settings hs = settings(0, DD_MAJOR, 0, DD_TRIAD);
        dd_harmony_init(&h, &hs);
        dd_pad_reset(&s, 1);
        n = dd_pad_voicing(&s, &p, &h, v);
        CHECK(notes_are(v, n, (const uint8_t[]){64, 67, 72}, 3));
        hs.degree = 3;
        dd_harmony_apply(&h, &hs);
        n = dd_pad_voicing(&s, &p, &h, v);
        CHECK(notes_are(v, n, (const uint8_t[]){60, 65, 69}, 3));
        hs.degree = 0;
        hs.invert = 1;
        dd_harmony_apply(&h, &hs);
        dd_pad_reset(&s, 1);
        (void)dd_pad_voicing(&s, &p, &h, v);
        hs.degree = 3;
        dd_harmony_apply(&h, &hs);
        n = dd_pad_voicing(&s, &p, &h, v);
        CHECK(notes_are(v, n, (const uint8_t[]){65, 69, 72}, 3));
    }
}

/* Notes captured on tick `tick`: count of note-ons and note-offs. */
static void count_at(uint32_t tick, unsigned *ons, unsigned *offs)
{
    *ons = *offs = 0;
    for (unsigned i = 0; i < note_count; ++i)
        if (notes[i].tick == tick) {
            if (notes[i].velocity) ++*ons;
            else ++*offs;
        }
}

static void run_seq(struct dd_seq *q, uint32_t until)
{
    while (q->tick < until) dd_seq_run_tick(q, capture, NULL);
}

static void test_pad_engine(void)
{
    static struct dd_preset p;
    static struct dd_seq q;
    unsigned ons, offs;
    dd_preset_p00(&p);
    p.track[0].play = 1;
    p.harmony.quantize = DD_Q_OFF;
    dd_seq_init(&q, &p, 7);
    dd_seq_start(&q);
    note_count = 0;
    run_seq(&q, 100);
    count_at(0, &ons, &offs);
    CHECK(note_count == 4 && ons == 4 && offs == 0);
    for (unsigned i = 0; i < 4; ++i) CHECK(notes[i].length == DD_NOTE_HOLD && notes[i].velocity == 100);

    /* I -> IV at tick 100 (Harmony Quantize OFF): C E G C' E' becomes
     * C F A C'; only E4, G4 and E5 stop, only C4, F4 and A4 start. */
    dd_harmony_request_degree(&q.harmony, 3);
    note_count = 0;
    run_seq(&q, 200);
    count_at(100, &ons, &offs);
    CHECK(note_count == 6 && ons == 3 && offs == 3);
    for (unsigned i = 0; i < note_count; ++i) {
        if (notes[i].velocity) CHECK(notes[i].pitch == 60 || notes[i].pitch == 65 || notes[i].pitch == 69);
        else CHECK(notes[i].pitch == 64 || notes[i].pitch == 67 || notes[i].pitch == 76);
    }
    /* No change, no events. */
    note_count = 0;
    run_seq(&q, 600);
    CHECK(note_count == 0);

    /* PAD Quantize BAR holds the new voicing to the downbeat. */
    p.track[0].pad.quantize = DD_PQ_BAR;
    dd_harmony_request_degree(&q.harmony, 4);
    note_count = 0;
    run_seq(&q, 800);
    CHECK(note_count > 0 && notes[0].tick == 768);

    /* Retrigger 1/4: every beat, all notes off and on again. */
    p.track[0].pad.quantize = DD_PQ_OFF;
    p.track[0].pad.retrigger = DD_RETRIG_4;
    note_count = 0;
    run_seq(&q, 865);
    count_at(864, &ons, &offs);
    CHECK(ons == 4 && offs == 4 && note_count == 8);
    p.track[0].pad.retrigger = DD_RETRIG_OFF;

    /* Strum 1/16 (24 ticks) over 4 joining notes: 6 ticks apart, low to
     * high, all from a Position change. */
    p.track[0].pad.strum = DD_STRUM_16;
    p.track[0].pad.position = 80;
    note_count = 0;
    run_seq(&q, 900);
    unsigned k = 0;
    uint8_t last = 0;
    for (unsigned i = 0; i < note_count; ++i)
        if (notes[i].velocity) {
            CHECK(notes[i].tick == 865 + 6U * k && notes[i].pitch > last);
            last = notes[i].pitch;
            ++k;
        }
    CHECK(k == 4);
    p.track[0].pad.strum = DD_STRUM_OFF;

    /* Pause: the router stops the notes, and the PAD forgets them; resume
     * plays the voicing again. */
    p.track[0].play = 0;
    run_seq(&q, 910);
    p.track[0].play = 1;
    note_count = 0;
    run_seq(&q, 911);
    count_at(910, &ons, &offs);
    CHECK(ons == 4 && offs == 0);

    /* Switching the engine turns the held notes off. */
    p.track[0].engine = DD_MOTIF;
    note_count = 0;
    run_seq(&q, 912);
    count_at(911, &ons, &offs);
    CHECK(ons == 0 && offs == 4);
}

static void test_drone(void)
{
    struct dd_harmony h;
    struct dd_harmony_settings hs = settings(0, DD_MAJOR, 0, DD_TRIAD);
    dd_harmony_init(&h, &hs);
    struct dd_drone d = {2, DD_DRONE_R5, DD_FOLLOW_CHORD, DD_CAD_HOLD, 50};
    uint8_t v[3];
    CHECK(dd_drone_notes(&d, &h, v) == 2 && v[0] == 36 && v[1] == 43);
    hs.degree = 4;
    dd_harmony_apply(&h, &hs);
    CHECK(dd_drone_notes(&d, &h, v) == 2 && v[0] == 43 && v[1] == 50);
    d.follow = DD_FOLLOW_KEY;
    d.notes = DD_DRONE_R58;
    CHECK(dd_drone_notes(&d, &h, v) == 3 && v[0] == 36 && v[1] == 43 && v[2] == 48);
    hs.degree = 6; /* B dim: CHORD follow uses the chord's own fifth, F */
    dd_harmony_apply(&h, &hs);
    d.follow = DD_FOLLOW_CHORD;
    d.notes = DD_DRONE_R5;
    CHECK(dd_drone_notes(&d, &h, v) == 2 && v[0] == 47 && v[1] == 53);

    /* Cadence grids (Appendix C), 4/4 and 3/4. */
    static const struct { uint8_t cadence; const char *bar44; } grids[] = {
        {DD_CAD_1, "X......."}, {DD_CAD_1_2, "X.X....."}, {DD_CAD_1_3, "X...X..."},
        {DD_CAD_2_4, "..X...X."}, {DD_CAD_1_4, "X.X.X.X."}, {DD_CAD_OFF, ".X.X.X.X"},
        {DD_CAD_4AND, ".......X"}, {DD_CAD_1_2AND, "X..X...."}, {DD_CAD_HOLD, "........"}};
    for (unsigned g = 0; g < sizeof grids / sizeof grids[0]; ++g)
        for (unsigned e = 0; e < 8; ++e)
            CHECK(dd_cadence_hit(grids[g].cadence, e, 0, 4) == (grids[g].bar44[e] == 'X'));
    CHECK(!dd_cadence_hit(DD_CAD_1_3, 4, 0, 3));   /* 3/4: beat 1 only */
    CHECK(dd_cadence_hit(DD_CAD_4AND, 5, 0, 3));   /* the and of beat 3 */
    for (unsigned bar = 0; bar < 15; ++bar) {
        CHECK(dd_cadence_hit(DD_CAD_1OF3, 0, bar, 4) == (bar % 3 == 0));
        CHECK(dd_cadence_hit(DD_CAD_1OF5, 0, bar, 4) == (bar % 5 == 0));
    }

    /* In the sequencer: HOLD moves only what changes. */
    static struct dd_preset p;
    static struct dd_seq q;
    unsigned ons, offs;
    dd_preset_p00(&p);
    p.track[1].play = 1;
    dd_seq_init(&q, &p, 7);
    dd_seq_start(&q);
    note_count = 0;
    run_seq(&q, 100);
    CHECK(note_count == 2 && notes[0].pitch == 36 && notes[1].pitch == 43);
    dd_harmony_request_degree(&q.harmony, 4); /* V at the bar: C2 G2 -> G2 D3 */
    note_count = 0;
    run_seq(&q, 400);
    count_at(384, &ons, &offs);
    CHECK(note_count == 2 && ons == 1 && offs == 1);
    for (unsigned i = 0; i < note_count; ++i)
        CHECK(notes[i].velocity ? notes[i].pitch == 50 : notes[i].pitch == 36);
    /* Follow KEY: a chord change moves nothing. */
    p.track[1].drone.follow = DD_FOLLOW_KEY;
    note_count = 0;
    run_seq(&q, 401); /* back to C */
    dd_harmony_request_degree(&q.harmony, 1);
    run_seq(&q, 800);
    count_at(768, &ons, &offs);
    CHECK(ons == 0 && offs == 0);

    /* Cadence 1 at 50 %: a note every bar, half a bar long; the held notes
     * stop when the cadence takes over. */
    p.track[1].drone.cadence = DD_CAD_1;
    note_count = 0;
    run_seq(&q, 1152 + 1);
    count_at(800, &ons, &offs);
    CHECK(offs == 2);
    count_at(1152, &ons, &offs);
    CHECK(ons == 2);
    for (unsigned i = 0; i < note_count; ++i)
        if (notes[i].tick == 1152) CHECK(notes[i].length == 192);
    /* 1 OF 5 at 50 %: 2.5 bars. */
    p.track[1].drone.cadence = DD_CAD_1OF5;
    note_count = 0;
    run_seq(&q, 5 * 384 + 1);
    CHECK(note_count == 2 && notes[0].tick == 5 * 384 && notes[0].length == 960);
}

/* ---- Whole pipeline: sequencer -> queue -> router -------------------------- */
/* The firmware's transport in miniature: due times are ticks, and each
 * tick's due events are dispatched after it runs. Router output is logged
 * as text lines for the golden file. */
static struct dd_queue sim_queue;
static struct dd_router sim_router;
static struct dd_preset *sim_preset;
static uint32_t sim_tick;
static char sim_log[1 << 20];
static size_t sim_len;
static unsigned sim_on[16][128];  /* sounding per channel/note, from the wire */
static unsigned sim_bad;          /* note-ons for a note already sounding on its channel */

static void sim_out(unsigned ports, const uint8_t *m, unsigned n)
{
    (void)n;
    if (sim_len + 40 < sizeof sim_log)
        sim_len += (size_t)sprintf(sim_log + sim_len, "%u %u %02X %u %u\n", sim_tick, ports, m[0], m[1], m[2]);
    unsigned ch = m[0] & 15U;
    if ((m[0] & 0xf0) == 0x90) {
        if (sim_on[ch][m[1]]) ++sim_bad;
        ++sim_on[ch][m[1]];
    } else if ((m[0] & 0xf0) == 0x80 && sim_on[ch][m[1]]) {
        --sim_on[ch][m[1]];
    }
}

/* Due times are in 1/100 ticks, so swing's shifts are kept. */
static uint32_t sim_due(unsigned track, uint32_t tick)
{
    const struct dd_preset *p = sim_preset;
    uint32_t shift = p->track[track].swing ? dd_swing_shift100(tick, p->swing, DD_SWING_GRID(p->swing_grid)) : 0;
    return tick * 100U + shift;
}

static void sim_sink(void *context, const struct dd_note *n)
{
    (void)context;
    struct dd_event e = {0};
    e.track = n->track;
    e.data[0] = n->pitch;
    e.data[1] = n->velocity;
    e.due = sim_due(n->track, n->tick);
    e.kind = n->velocity ? DD_EV_ON : DD_EV_OFF;
    CHECK(dd_queue_push(&sim_queue, &e) == 0);
    if (n->velocity && n->length != DD_NOTE_HOLD) {
        e.kind = DD_EV_OFF;
        e.due = sim_due(n->track, n->tick + n->length);
        CHECK(dd_queue_push(&sim_queue, &e) == 0);
    }
}

static unsigned sim_ccs;
static void sim_cc(void *context, unsigned track, unsigned cc, unsigned value, uint32_t tick)
{
    (void)context;
    struct dd_event e = {0};
    e.track = (uint8_t)track;
    e.kind = DD_EV_CC;
    e.data[0] = (uint8_t)cc;
    e.data[1] = (uint8_t)value;
    e.due = tick * 100U;
    CHECK(dd_queue_push(&sim_queue, &e) == 0);
    ++sim_ccs;
}

static void sim_dispatch(void)
{
    const struct dd_event *top;
    while ((top = dd_queue_peek(&sim_queue)) && (int32_t)(sim_tick * 100U - top->due) >= 0) {
        struct dd_event e;
        dd_queue_pop(&sim_queue, &e);
        const struct dd_track *t = &sim_preset->track[e.track];
        if (e.kind == DD_EV_ON) {
            if (t->play) dd_router_note_on(&sim_router, t, e.track, e.data[0], e.data[1]);
        } else if (e.kind == DD_EV_CC) {
            uint8_t m[3] = {(uint8_t)(0xb0U | t->channel), e.data[0], e.data[1]};
            if (!t->mute) sim_out(t->ports, m, 3);
        } else {
            dd_router_note_off(&sim_router, t, e.track, e.data[0]);
        }
    }
}

struct pipe_step { uint32_t tick; uint8_t what, arg; };

/* Play preset p for 16 bars with a script of panel actions; check that no
 * note is left sounding or started twice, and compare with a golden file. */
static void run_pipeline(struct dd_preset *p, const struct pipe_step *script, unsigned steps,
                         const char *golden_dir, const char *name)
{
    static struct dd_seq q;
    sim_preset = p;
    dd_seq_init(&q, p, 11);
    q.cc = sim_cc;
    dd_seq_start(&q);
    dd_queue_clear(&sim_queue);
    dd_router_init(&sim_router, sim_out);
    memset(sim_on, 0, sizeof sim_on);
    sim_bad = 0;
    sim_len = 0;
    sim_ccs = 0;
    unsigned next = 0;
    for (sim_tick = 0; sim_tick < 16U * 384U; ++sim_tick) {
        while (next < steps && script[next].tick == sim_tick) {
            unsigned a = script[next].arg;
            switch (script[next].what) {
            case 'd': dd_harmony_request_degree(&q.harmony, a); break;
            case 't': dd_harmony_request_type(&q.harmony, a); break;
            case 'k': dd_harmony_request_key(&q.harmony, a); break;
            case 'i': dd_harmony_request_invert(&q.harmony, a); break;
            case 'p': /* as dd_track_toggle_play */
                p->track[a].play = !p->track[a].play;
                if (!p->track[a].play) dd_router_track_off(&sim_router, a);
                break;
            case 'm': /* as dd_track_toggle_mute */
                p->track[a].mute = !p->track[a].mute;
                dd_router_track_off(&sim_router, a);
                dd_seq_forget(&q, a);
                break;
            case 'e': p->track[a].engine = DD_PAD; break;
            case 'r': dd_seq_resync(&q); break;
            case 'A': q.mod_all = !q.mod_all; break;             /* MOD ALL */
            case 'M': p->track[a].mod = !p->track[a].mod; break; /* SEL + white key */
            default: break;
            }
            ++next;
        }
        dd_seq_run_tick(&q, sim_sink, NULL);
        sim_dispatch();
    }
    /* Stop: everything off; nothing may be left sounding. */
    for (unsigned i = 0; i < DD_TRACKS; ++i) dd_router_track_off(&sim_router, i);
    unsigned left = 0;
    for (unsigned ch = 0; ch < 16; ++ch)
        for (unsigned n = 0; n < 128; ++n) {
            left += sim_on[ch][n];
            if (sim_on[ch][n]) printf("pipeline: still sounding: channel %u note %u\n", ch + 1, n);
        }
    CHECK(left == 0);
    CHECK(sim_bad == 0);
    CHECK(sim_router.dropped == 0);
    CHECK(sim_len > 1000);

    char path[1024];
    snprintf(path, sizeof path, "%s/%s", golden_dir ? golden_dir : ".", name);
    FILE *f = fopen(path, "rb");
    if (!f) {
        f = fopen(path, "wb");
        CHECK(f != NULL);
        if (f) {
            fwrite(sim_log, 1, sim_len, f);
            fclose(f);
            printf("golden: wrote %s (%u bytes): check it, then keep it\n", path, (unsigned)sim_len);
        }
        return;
    }
    static char want[1 << 20];
    size_t wn = fread(want, 1, sizeof want, f);
    fclose(f);
    int same = wn == sim_len && !memcmp(want, sim_log, wn);
    CHECK(same);
    if (!same) {
        size_t i = 0;
        while (i < wn && i < sim_len && want[i] == sim_log[i]) ++i;
        while (i && sim_log[i - 1] != '\n') --i;
        printf("golden: %s differs from line \"%.30s\"\n", path, sim_log + i);
    }
}

static void test_pipeline(const char *golden_dir)
{
    static struct dd_preset p;
    dd_preset_p00(&p);
    for (unsigned i = 0; i < DD_TRACKS; ++i) p.track[i].play = 1;
    p.track[0].pad.strum = DD_STRUM_8;
    p.track[0].pad.retrigger = DD_RETRIG_2;
    p.track[3].engine = DD_DRONE;
    p.track[3].drone.cadence = DD_CAD_1_2AND;
    /* 16 bars: chord changes, a pause and resume, a mute, an engine change
     * and a resync along the way. */
    static const struct pipe_step script[] = {
        {300, 'd', 3}, {700, 'd', 4}, {1000, 't', DD_SUS2}, {1100, 'd', 5}, {1500, 'p', 4},
        {1700, 'p', 4}, {1900, 'm', 0}, {2300, 'm', 0}, {2500, 'e', 5}, {2700, 'r', 0},
        {3000, 'd', 0}, {4000, 'k', 2 /* D */}, {4100, 'd', 1}, {5000, 'i', 1}, {5100, 'd', 4},
    };
    run_pipeline(&p, script, sizeof script / sizeof script[0], golden_dir, "p00_16bars.txt");
    CHECK(sim_ccs == 0);

    /* The same with Phase 5 at work: modulation of every kind, swing,
     * humanize, probability, offset and accent masks. */
    dd_preset_p00(&p);
    for (unsigned i = 0; i < DD_TRACKS; ++i) p.track[i].play = 1;
    p.track[0].pad.strum = DD_STRUM_16;
    p.track[3].engine = DD_DRONE;
    p.track[3].drone.cadence = DD_CAD_1_4;
    p.track[3].swing = 0;
    p.swing = 66;
    p.track[0].humanize = 30;
    p.track[2].humanize = 50;
    p.track[2].motif.accent = DD_ACCENT_HUMAN;
    p.track[10].humanize = 40;
    p.track[12].motif.probability = 60;
    p.track[13].motif.offset = 3;
    p.track[14].motif.accent = DD_ACCENT_MASK1;     /* DOWN */
    p.track[15].motif.accent = DD_ACCENT_MASK1 + 7; /* PAIRS */
    p.track[15].motif.vel_low = 40;
    p.lfo[3].rate = 20; /* LFO 4: smooth random every 2 s */
    static const struct dd_mod_slot slots[] = {
        {DD_SRC_LFO1, DD_DST_POSITION, 40, 0, 1, 0},
        {DD_SRC_MOD1 + 1, DD_DST_VELOCITY, 30, DD_MOD_ALL_TRACKS, 1, 0},
        {DD_SRC_LFO1 + 2, DD_DST_PATTERN, 10, 4, 1, 0},
        {DD_SRC_LFO1 + 1, DD_DST_PLAY, 100, 5, 1, 0},
        {DD_SRC_LFO1 + 1, DD_DST_PLAY, 100, 1, 1, 0},
        {DD_SRC_LFO1, DD_DST_CC, 100, 6, 1, 74},
        {DD_SRC_MOD1, DD_DST_NOISE_X, 50, 0, 1, 0},
        {DD_SRC_MOD1 + 2, DD_DST_DEGREE, 50, 0, 1, 0},
        {DD_SRC_LFO1 + 3, DD_DST_GATE, 30, DD_MOD_ALL_TRACKS, 1, 0},
        {DD_SRC_LFO1, DD_DST_OFFSET, 50, 8, 1, 0},
        {DD_SRC_LFO1 + 2, DD_DST_DIVIDE, 30, 9, 1, 0},
        {DD_SRC_LFO1 + 1, DD_DST_SPREAD, 100, 0, 1, 0},
        {DD_SRC_LFO1 + 2, DD_DST_RANGE, 30, 0, 1, 0},
        {DD_SRC_MOD1 + 3, DD_DST_CADENCE, 60, 3, 1, 0},
        {DD_SRC_LFO1 + 2, DD_DST_STRUM, 50, 0, 1, 0},
        {DD_SRC_LFO1 + 1, DD_DST_PROBABILITY, 80, 11, 1, 0},
    };
    memcpy(p.mod, slots, sizeof slots);
    static const struct pipe_step mod_script[] = {
        {700, 'd', 4}, {1200, 'A', 0}, {1700, 'A', 0}, {2000, 'M', 0}, {2600, 'M', 0}, {2900, 'm', 6},
        {3300, 'm', 6}, {3500, 'p', 5}, {3800, 'p', 5}, {4200, 'r', 0}, {5000, 'k', 9}, {5100, 'd', 2},
    };
    run_pipeline(&p, mod_script, sizeof mod_script / sizeof mod_script[0], golden_dir, "p00_mod_16bars.txt");
    CHECK(sim_ccs > 20);
    static struct dd_preset base;
    dd_preset_p00(&base);
    CHECK(p.track[0].pad.position == base.track[0].pad.position); /* modulation never writes the preset */
}

static void test_queue(void)
{
    static struct dd_queue q;
    dd_queue_clear(&q);
    srand(3);
    for (unsigned i = 0; i < 400; ++i) {
        struct dd_event e = {0};
        e.due = 0xfffff000U + (uint32_t)(rand() % 20000); /* crosses the wrap */
        e.kind = (uint8_t)(rand() % 3);
        CHECK(dd_queue_push(&q, &e) == 0);
    }
    struct dd_event prev, e;
    dd_queue_pop(&q, &prev);
    while (dd_queue_peek(&q)) {
        dd_queue_pop(&q, &e);
        int32_t d = (int32_t)(e.due - prev.due);
        CHECK(d > 0 || (d == 0 && e.kind >= prev.kind));
        prev = e;
    }
    for (unsigned i = 0; i < DD_QUEUE; ++i) {
        struct dd_event x = {0};
        CHECK(dd_queue_push(&q, &x) == 0);
    }
    struct dd_event x = {0};
    CHECK(dd_queue_push(&q, &x) == -1 && dd_queue_free(&q) == 0);

    /* Loading a preset drops the notes and keeps the clock, still in order. */
    dd_queue_clear(&q);
    unsigned raw = 0;
    for (unsigned i = 0; i < 300; ++i) {
        struct dd_event ev = {0};
        ev.due = 0xfffff000U + (uint32_t)(rand() % 20000);
        ev.kind = (uint8_t)(rand() % 3);
        raw += ev.kind == DD_EV_RAW;
        CHECK(dd_queue_push(&q, &ev) == 0);
    }
    dd_queue_remove_notes(&q);
    CHECK(q.count == raw);
    dd_queue_pop(&q, &prev);
    while (dd_queue_peek(&q)) {
        dd_queue_pop(&q, &e);
        CHECK(e.kind == DD_EV_RAW && (int32_t)(e.due - prev.due) >= 0);
        prev = e;
    }
}

/* ---- Router ---------------------------------------------------------------- */
static uint8_t sent[256][4];
static unsigned sent_count;
static void out(unsigned ports, const uint8_t *m, unsigned n)
{
    (void)n;
    if (sent_count < 256) {
        sent[sent_count][0] = (uint8_t)ports;
        memcpy(&sent[sent_count][1], m, 3);
        ++sent_count;
    }
}

static void test_router(void)
{
    static struct dd_router r;
    struct dd_preset p;
    dd_preset_p00(&p);
    struct dd_track a = p.track[2], b = p.track[3];
    b.channel = a.channel; /* share a channel */
    dd_router_init(&r, out);

    sent_count = 0;
    dd_router_note_on(&r, &a, 2, 60, 100);
    dd_router_note_on(&r, &b, 3, 60, 90);
    dd_router_note_off(&r, &a, 2, 60);
    CHECK(sent_count == 2); /* B still holds C4: no note-off yet */
    dd_router_note_off(&r, &b, 3, 60);
    CHECK(sent_count == 3 && sent[2][1] == (0x80 | a.channel) && sent[2][2] == 60);

    /* Transpose and range fold; the note-off still names the engine pitch. */
    a.transpose = 12;
    a.range_lo = 48;
    a.range_hi = 71;
    sent_count = 0;
    dd_router_note_on(&r, &a, 2, 64, 100); /* 76 folds to 64 */
    CHECK(sent_count == 1 && sent[0][2] == 64);
    a.transpose = 0;
    dd_router_note_off(&r, &a, 2, 64);
    CHECK(sent_count == 2 && sent[1][2] == 64 && (sent[1][1] & 0xf0) == 0x80);

    /* Mute silences note-ons (on purpose: not counted as dropped). */
    a.mute = 1;
    sent_count = 0;
    dd_router_note_on(&r, &a, 2, 60, 100);
    CHECK(sent_count == 0 && r.dropped == 0);
    a.mute = 0;

    /* Track off and panic. */
    sent_count = 0;
    dd_router_note_on(&r, &a, 2, 60, 100);
    dd_router_note_on(&r, &a, 2, 67, 100);
    dd_router_track_off(&r, 2);
    CHECK(sent_count == 4 && r.sounding_count[2] == 0);
    dd_router_note_on(&r, &a, 2, 60, 100);
    sent_count = 0;
    dd_router_panic(&r);
    CHECK(sent_count == 17 && sent[16][1] == 0xbf && sent[16][2] == 123);

    /* Two ports: counted separately. */
    a.ports = DD_PORT_USB | DD_PORT_BLE;
    sent_count = 0;
    dd_router_note_on(&r, &a, 2, 62, 100);
    dd_router_note_off(&r, &a, 2, 62);
    CHECK(sent_count == 2 && sent[0][0] == 3 && sent[1][0] == 3);
}

/* ---- Preset bodies (H.1, H.2) --------------------------------------------- */
static uint32_t test_rng = 12345;
static unsigned rnd(unsigned n) { return dd_rand(&test_rng) % n; }

/* A preset with every field random within its range. */
static void random_preset(struct dd_preset *p)
{
    static const char chars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789- ";
    dd_preset_p00(p);
    for (unsigned i = 0; i < DD_PRESET_NAME; ++i) p->name[i] = chars[rnd(sizeof chars - 1)];
    p->harmony = (struct dd_harmony_settings){(uint8_t)rnd(12), (uint8_t)rnd(DD_MODES), (uint8_t)rnd(7),
                                              (uint8_t)rnd(DD_TYPES), (uint8_t)rnd(2), (uint8_t)rnd(DD_QUANTIZES)};
    p->bpm10 = (uint16_t)(100 + rnd(2901));
    p->beats_per_bar = (uint8_t)(1 + rnd(16));
    p->swing = (uint8_t)(50 + rnd(26));
    p->swing_grid = (uint8_t)rnd(2);
    p->clock_source = (uint8_t)rnd(4);
    p->control_channel = rnd(2) ? (uint8_t)rnd(16) : 0xff;
    p->noise_x = (uint16_t)rnd(DD_NOISE_X_MAX + 1);
    p->armed_sequence = (uint8_t)rnd(9);
    for (unsigned i = 0; i < DD_MOD_SLOTS; ++i) {
        struct dd_mod_slot *m = &p->mod[i];
        m->source = (uint8_t)rnd(DD_SOURCES);
        m->dest = (uint8_t)rnd(DD_DESTS);
        m->amount = (uint8_t)rnd(101);
        m->track = m->dest != DD_DST_CC && rnd(4) == 0 ? DD_MOD_ALL_TRACKS : (uint8_t)rnd(DD_TRACKS);
        m->on = (uint8_t)rnd(2);
        m->cc = (uint8_t)rnd(DD_MOD_CC_MAX + 1);
    }
    for (unsigned i = 0; i < DD_LFOS; ++i) {
        struct dd_lfo *l = &p->lfo[i];
        l->shape = (uint8_t)rnd(DD_LFO_SHAPES);
        l->sync = (uint8_t)rnd(2);
        l->rate = (uint16_t)(l->sync ? rnd(DD_LFO_SYNC_RATES) : DD_LFO_FREE_MIN + rnd(DD_LFO_FREE_MAX - 1));
        l->probability = (uint8_t)(1 + rnd(100));
        l->reset = (uint8_t)rnd(2);
        l->pattern = (uint8_t)(1 + rnd(64));
    }
    for (unsigned i = 0; i < DD_TRACKS; ++i) {
        struct dd_track *t = &p->track[i];
        t->engine = (uint8_t)rnd(DD_ENGINES);
        t->play = (uint8_t)rnd(2);
        t->mod = (uint8_t)rnd(2);
        t->swing = (uint8_t)rnd(2);
        t->ports = (uint8_t)(1 + rnd(3));
        t->channel = (uint8_t)rnd(16);
        t->velocity = (uint8_t)(1 + rnd(127));
        t->humanize = (uint8_t)rnd(101);
        t->transpose = (int8_t)((int)rnd(49) - 24);
        t->range_lo = (uint8_t)rnd(128);
        t->range_hi = (uint8_t)rnd(128);
        for (unsigned k = 0; k < DD_TRACK_NAME; ++k) t->name[k] = chars[rnd(sizeof chars - 1)];
        t->pad = (struct dd_pad){(uint8_t)rnd(101), (uint8_t)(1 + rnd(24)), (uint8_t)rnd(DD_SPREADS),
                                 (uint8_t)rnd(DD_STRUMS), (uint8_t)rnd(DD_PAD_QUANTIZES), (uint8_t)rnd(DD_RETRIGGERS)};
        t->drone = (struct dd_drone){(uint8_t)rnd(7), (uint8_t)rnd(DD_DRONE_NOTES), (uint8_t)rnd(2),
                                     (uint8_t)rnd(DD_CADENCES), (uint8_t)(5 + rnd(96))};
        struct dd_motif *m = &t->motif;
        m->pattern = (uint8_t)rnd(65);
        m->pool = (uint8_t)rnd(DD_POOLS);
        m->octave = (uint8_t)rnd(7);
        m->step = (uint8_t)rnd(16);
        m->pattern_len = (uint8_t)(1 + rnd(16));
        m->variation = (uint8_t)rnd(DD_VARIATIONS);
        m->rhythm = (uint8_t)(1 + rnd(64));
        m->rhythm_len = (uint8_t)(1 + rnd(32));
        m->divide = (uint8_t)rnd(DD_DIVIDES);
        m->gate = rnd(4) ? (uint8_t)(5 + rnd(96)) : DD_GATE_LEGATO;
        m->accent = (uint8_t)rnd(11);
        m->vel_low = (uint8_t)(1 + rnd(100));
        m->offset = (uint8_t)rnd(16);
        m->probability = (uint8_t)rnd(101);
        m->lane = (uint8_t)rnd(101);
    }
}

static void test_preset_body(void)
{
    static uint8_t a[DD_PRESET_BODY], b[DD_PRESET_BODY];
    static struct dd_preset p, q;
    dd_preset_p00(&p);
    dd_preset_encode(&p, a);
    CHECK(dd_preset_decode(&q, a, DD_PRESET_BODY) == 0);
    dd_preset_encode(&q, b);
    CHECK(!memcmp(a, b, DD_PRESET_BODY));
    CHECK(a[0] == 1 && a[13] == 16 && !memcmp(a + 1, "P00 INIT    ", 12));
    CHECK(a[22] == (1200 & 0xff) && a[23] == (1200 >> 8)); /* BPM x 10, little-endian */
    CHECK(a[48 + 64 * 0 + 0] == DD_PAD && a[48 + 64 * 1 + 0] == DD_DRONE && a[48 + 64 * 2 + 32] == 1);
    CHECK(q.track[2].motif.pattern == 1 && q.track[10].motif.pattern == 0 && q.track[10].motif.lane == 20);

    /* Random presets survive encode -> decode -> encode exactly. */
    for (unsigned n = 0; n < 300; ++n) {
        random_preset(&p);
        dd_preset_encode(&p, a);
        CHECK(dd_preset_decode(&q, a, DD_PRESET_BODY) == 0);
        dd_preset_encode(&q, b);
        CHECK(!memcmp(a, b, DD_PRESET_BODY));
        CHECK(q.bpm10 == p.bpm10 && q.track[5].transpose == p.track[5].transpose &&
              q.track[15].motif.lane == p.track[15].motif.lane && !memcmp(q.lfo, p.lfo, sizeof p.lfo));
    }

    /* A bad body is rejected whole, and the preset is left as it was. */
    dd_preset_p00(&p);
    dd_preset_encode(&p, a);
    random_preset(&q);
    dd_preset_encode(&q, b);
    static uint8_t before[DD_PRESET_BODY], after[DD_PRESET_BODY], bad[DD_PRESET_BODY];
    memcpy(before, b, DD_PRESET_BODY);
    static const struct { unsigned at; uint8_t v; } wrong[] = {
        {0, 2}, {1, 'a'}, {13, 15}, {14, 12}, {15, 16}, {16, 7}, {23, 0x0c} /* 324.8 BPM */, {24, 49}, {30, 0},
        {30, 17}, {32, 16}, {46, 9}, {48 + 0, 3}, {48 + 1, 8}, {48 + 2, 0}, {48 + 4, 1}, {48 + 5, 0},
        {48 + 7, 25}, {48 + 7, 0xe7}, {48 + 10, '_'}, {48 + 17, 0}, {48 + 17, 25}, {48 + 28, 4},
        {48 + 32, 65}, {48 + 38, 0}, {48 + 41, 4}, {48 + 64 * 15 + 43, 101}, {48 + 64 * 15 + 32 + 6, 65}};
    for (unsigned i = 0; i < sizeof wrong / sizeof wrong[0]; ++i) {
        memcpy(bad, a, DD_PRESET_BODY);
        bad[wrong[i].at] = wrong[i].v;
        CHECK(dd_preset_decode(&q, bad, DD_PRESET_BODY) == -1);
        dd_preset_encode(&q, after);
        CHECK(!memcmp(before, after, DD_PRESET_BODY));
    }
    CHECK(dd_preset_decode(&q, a, DD_PRESET_BODY - 1) == -1);
    CHECK(dd_preset_decode(&q, NULL, DD_PRESET_BODY) == -1);
    /* Every single-byte change either decodes to exactly those bytes, or is
     * rejected: no field is half-checked. */
    for (unsigned at = 0; at < DD_PRESET_BODY; ++at)
        for (unsigned v = 0; v < 256; v += 51) {
            memcpy(bad, a, DD_PRESET_BODY);
            bad[at] = (uint8_t)v;
            if (dd_preset_decode(&q, bad, DD_PRESET_BODY) == 0) {
                dd_preset_encode(&q, after);
                /* Reserved bytes are written back as zero; play/mod/swing flags
                 * as 0/1; everything else must match. */
                int reserved = (at >= 20 && at < 22) || at == 31 || (at >= 38 && at < 40) || at == 45 || at == 47;
                if (at >= 48 && at < 1072) {
                    unsigned k = (at - 48) % 64;
                    reserved = (k >= 22 && k < 24) || (k >= 29 && k < 32) || k >= 47;
                }
                if (at >= 1072 && at < 1200) reserved = (at - 1072) % 8 >= 6;
                if (at >= 1200) reserved = (at - 1200) % 8 == 7;
                CHECK(reserved ? after[at] == 0 : after[at] == bad[at]);
            }
        }

    /* A name with a NUL is stored padded with spaces. */
    dd_preset_p00(&p);
    memcpy(p.name, "SONG\0", 5);
    dd_preset_encode(&p, a);
    CHECK(!memcmp(a + 1, "SONG        ", 12));
    dd_preset_default(&p, 7);
    CHECK(!memcmp(p.name, "PRESET 07   ", 12));

    /* Patterns and rhythms in use: MOTIF tracks only. */
    dd_preset_p00(&p);
    uint64_t used = dd_preset_patterns_used(&p);
    CHECK((used & 1) && (used >> 23 & 1) && !(used >> 1 & 1));
    p.track[0].motif.pattern = 2; /* a PAD track: not counted */
    CHECK(!(dd_preset_patterns_used(&p) >> 1 & 1));
    CHECK(dd_preset_rhythms_used(&p) >> 19 & 1);
}

static void test_library(void)
{
    static uint8_t a[DD_RHYTHM_LIBRARY_BODY], b[DD_RHYTHM_LIBRARY_BODY];
    dd_library_defaults();
    CHECK(dd_pattern(25) && !strcmp(dd_pattern(25)->name, "USER 25") && dd_pattern(64) && !dd_pattern(65));
    CHECK(dd_rhythm(64) && dd_rhythm(64)->length == 8 && !dd_rhythm(0));
    CHECK(dd_pattern(24) && !strcmp(dd_pattern(24)->name, "ARC"));

    dd_user_pattern(30)->length = 3;
    dd_user_pattern(30)->value[2] = 17;
    dd_user_pattern(30)->pool = DD_POOL_SCALE;
    dd_pattern_library_encode(a);
    CHECK(a[0] == 1 && a[1 + 5 * 18] == DD_POOL_SCALE && a[1 + 5 * 18 + 1] == 3 && a[1 + 5 * 18 + 4] == 17);
    dd_library_defaults();
    CHECK(dd_pattern(30)->length == 8);
    CHECK(dd_pattern_library_decode(a, DD_PATTERN_LIBRARY_BODY) == 0);
    CHECK(dd_pattern(30)->length == 3 && dd_pattern(30)->value[2] == 17 && !strcmp(dd_pattern(30)->name, "USER 30"));
    dd_pattern_library_encode(b);
    CHECK(!memcmp(a, b, DD_PATTERN_LIBRARY_BODY));
    a[1 + 7 * 18 + 1] = 0; /* length 0: rejected, library unchanged */
    CHECK(dd_pattern_library_decode(a, DD_PATTERN_LIBRARY_BODY) == -1 && dd_pattern(30)->length == 3);

    struct dd_rhythm *r = dd_user_rhythm(40);
    r->type = DD_RHYTHM_EUCLID;
    r->length = 7;
    r->hits = 3;
    r->rotate = 2;
    r->velocity = 99;
    struct dd_rhythm *s = dd_user_rhythm(41);
    s->length = 5;
    s->beat[1] = DD_TIE;
    s->beat[2] = 0;
    s->beat[3] = 127;
    dd_rhythm_library_encode(a);
    dd_library_defaults();
    CHECK(dd_rhythm_library_decode(a, DD_RHYTHM_LIBRARY_BODY) == 0);
    r = dd_user_rhythm(40);
    s = dd_user_rhythm(41);
    CHECK(r->type == DD_RHYTHM_EUCLID && r->length == 7 && r->hits == 3 && r->rotate == 2 && r->velocity == 99);
    CHECK(s->length == 5 && s->beat[1] == DD_TIE && s->beat[2] == 0 && s->beat[3] == 127);
    dd_rhythm_library_encode(b);
    CHECK(!memcmp(a, b, DD_RHYTHM_LIBRARY_BODY));
    static const struct { unsigned at; uint8_t v; } wrong[] = {
        /* version; entry 0 type, length; rhythm 40 (EUCLID, 7 long): hits 8,
         * rotate 7, velocity 0; rhythm 41: a beat of 0x81 */
        {0, 2}, {1, 2}, {2, 0}, {2, 33}, {1 + 34 * 15 + 2, 8}, {1 + 34 * 15 + 3, 7}, {1 + 34 * 15 + 4, 0},
        {1 + 34 * 16 + 4, 0x81}};
    for (unsigned i = 0; i < sizeof wrong / sizeof wrong[0]; ++i) {
        memcpy(b, a, DD_RHYTHM_LIBRARY_BODY);
        b[wrong[i].at] = wrong[i].v;
        CHECK(dd_rhythm_library_decode(b, DD_RHYTHM_LIBRARY_BODY) == -1);
    }
    /* What the editors leave in RAM is clamped on the way out, so a saved
     * library always loads. */
    r->rotate = 9;
    r->hits = 12;
    r->velocity = 0;
    dd_user_pattern(25)->length = 0;
    dd_user_pattern(25)->value[0] = 200;
    dd_rhythm_library_encode(a);
    CHECK(dd_rhythm_library_decode(a, DD_RHYTHM_LIBRARY_BODY) == 0);
    dd_pattern_library_encode(a);
    CHECK(dd_pattern_library_decode(a, DD_PATTERN_LIBRARY_BODY) == 0);

    /* A MOTIF plays a user pattern. */
    dd_library_defaults();
    struct dd_preset p;
    dd_preset_p00(&p);
    struct dd_harmony h;
    dd_harmony_init(&h, &p.harmony);
    dd_motif_select_pattern(&p.track[2].motif, 25);
    run_motif(&p.track[2], &h, 384);
    CHECK(note_count == 8 && notes[4].pitch == 76 && notes[7].pitch == 88); /* chord steps 5 and 8 */
    dd_library_defaults();
}

/* ---- Flash records ------------------------------------------------------- */
enum { SECTOR = 4096 };
static uint8_t fake_flash[DD_STORAGE_SECTORS * SECTOR];
static int fail_next_write, erase_count, write_count;

static int fake_read(uint32_t at, void *data, size_t n)
{
    if (at + n > sizeof fake_flash) return -1;
    memcpy(data, fake_flash + at, n);
    return 0;
}
static int fake_erase(uint32_t at)
{
    if (at % SECTOR || at >= sizeof fake_flash) return -1;
    memset(fake_flash + at, 0xff, SECTOR);
    ++erase_count;
    return 0;
}
static int fake_write(uint32_t at, const void *data, size_t n)
{
    if (at + n > sizeof fake_flash) return -1;
    ++write_count;
    if (fail_next_write) { /* power cut half-way through the write */
        fail_next_write = 0;
        memcpy(fake_flash + at, data, n / 2);
        return -2;
    }
    for (size_t i = 0; i < n; ++i) {
        if ((fake_flash[at + i] & ((const uint8_t *)data)[i]) != ((const uint8_t *)data)[i]) return -4; /* 0 -> 1 */
        fake_flash[at + i] = ((const uint8_t *)data)[i];
    }
    return 0;
}

static void test_storage(void)
{
    struct dd_flash_ops ops = {fake_read, fake_write, fake_erase, NULL, sizeof fake_flash, SECTOR};
    static uint8_t body[DD_RECORD_BODY_MAX], got[DD_RECORD_BODY_MAX];
    /* The stock firmware's data: random bytes. Nothing reads as a record. */
    for (unsigned i = 0; i < sizeof fake_flash; ++i) fake_flash[i] = (uint8_t)rnd(256);
    dd_storage_init(&ops);
    CHECK(dd_storage_ok());
    for (unsigned s = 1; s <= DD_PRESETS; ++s) CHECK(dd_storage_read(DD_REC_PRESET, s, got, sizeof got) == -1);
    CHECK(dd_storage_read(DD_REC_GLOBAL, 0, got, sizeof got) == -1);
    CHECK(dd_storage_read(DD_REC_PATTERNS, 0, got, sizeof got) == -1);

    /* Presets: one sector each, slot 1..16 only. */
    static struct dd_preset p, q;
    random_preset(&p);
    dd_preset_encode(&p, body);
    CHECK(dd_storage_write(DD_REC_PRESET, 3, body, DD_PRESET_BODY) == 0);
    CHECK(dd_storage_read(DD_REC_PRESET, 3, got, sizeof got) == DD_PRESET_BODY && !memcmp(body, got, DD_PRESET_BODY));
    CHECK(dd_preset_decode(&q, got, DD_PRESET_BODY) == 0 && q.bpm10 == p.bpm10);
    CHECK(dd_storage_read(DD_REC_PRESET, 4, got, sizeof got) == -1);
    CHECK(dd_storage_write(DD_REC_PRESET, 0, body, DD_PRESET_BODY) != 0);  /* P00 is in code */
    CHECK(dd_storage_write(DD_REC_PRESET, 17, body, DD_PRESET_BODY) != 0);
    CHECK(!memcmp(fake_flash + 4 * SECTOR, "DODL", 4)); /* P03 in sector 4 */
    CHECK(dd_storage_read(DD_REC_PRESET, 3, got, DD_PRESET_BODY - 1) == -1); /* too big for the caller */

    /* A/B: the newest write wins, also after a reboot. */
    for (unsigned k = 1; k <= 3; ++k) {
        memset(body, (int)k, DD_PATTERN_LIBRARY_BODY);
        CHECK(dd_storage_write(DD_REC_PATTERNS, 0, body, DD_PATTERN_LIBRARY_BODY) == 0);
    }
    CHECK(dd_storage_read(DD_REC_PATTERNS, 0, got, sizeof got) == DD_PATTERN_LIBRARY_BODY && got[0] == 3);
    dd_storage_init(&ops);
    CHECK(dd_storage_read(DD_REC_PATTERNS, 0, got, sizeof got) == DD_PATTERN_LIBRARY_BODY && got[0] == 3);
    memset(body, 4, DD_PATTERN_LIBRARY_BODY);
    CHECK(dd_storage_write(DD_REC_PATTERNS, 0, body, DD_PATTERN_LIBRARY_BODY) == 0);
    CHECK(dd_storage_read(DD_REC_PATTERNS, 0, got, sizeof got) == DD_PATTERN_LIBRARY_BODY && got[0] == 4);

    /* A power cut during a write keeps the previous copy... */
    memset(body, 5, DD_PATTERN_LIBRARY_BODY);
    fail_next_write = 1;
    CHECK(dd_storage_write(DD_REC_PATTERNS, 0, body, DD_PATTERN_LIBRARY_BODY) != 0);
    CHECK(dd_storage_read(DD_REC_PATTERNS, 0, got, sizeof got) == DD_PATTERN_LIBRARY_BODY && got[0] == 4);
    dd_storage_init(&ops);
    CHECK(dd_storage_read(DD_REC_PATTERNS, 0, got, sizeof got) == DD_PATTERN_LIBRARY_BODY && got[0] == 4);
    /* ...and the next write succeeds and wins. */
    CHECK(dd_storage_write(DD_REC_PATTERNS, 0, body, DD_PATTERN_LIBRARY_BODY) == 0);
    dd_storage_init(&ops);
    CHECK(dd_storage_read(DD_REC_PATTERNS, 0, got, sizeof got) == DD_PATTERN_LIBRARY_BODY && got[0] == 5);
    /* A corrupted newest copy falls back to the older one. */
    unsigned newest = !memcmp(fake_flash + 18 * SECTOR + 12, body, 16) ? 18 : 19;
    fake_flash[newest * SECTOR + 100] ^= 1;
    dd_storage_init(&ops);
    CHECK(dd_storage_read(DD_REC_PATTERNS, 0, got, sizeof got) == DD_PATTERN_LIBRARY_BODY && got[0] == 4);
    /* The libraries and globals don't disturb each other or the presets. */
    memset(body, 9, 16);
    CHECK(dd_storage_write(DD_REC_GLOBAL, 0, body, 16) == 0);
    CHECK(dd_storage_write(DD_REC_RHYTHMS, 0, body, 16) == 0);
    CHECK(dd_storage_read(DD_REC_GLOBAL, 0, got, sizeof got) == 16 && got[15] == 9);
    CHECK(dd_storage_read(DD_REC_PATTERNS, 0, got, sizeof got) == DD_PATTERN_LIBRARY_BODY && got[0] == 4);
    dd_preset_encode(&p, body);
    CHECK(dd_storage_read(DD_REC_PRESET, 3, got, sizeof got) == DD_PRESET_BODY && !memcmp(body, got, DD_PRESET_BODY));

    /* Too small a partition: nothing is written. */
    struct dd_flash_ops small = ops;
    small.size = 23 * SECTOR;
    dd_storage_init(&small);
    erase_count = 0;
    CHECK(!dd_storage_ok() && dd_storage_write(DD_REC_PRESET, 1, body, 10) != 0 && erase_count == 0);
    dd_storage_init(&ops);
}

/* ---- SysEx --------------------------------------------------------------- */
static uint8_t sx_out[400][DD_SYSEX_MESSAGE_MAX];
static unsigned sx_out_len[400], sx_out_count, sx_busy;
static unsigned sx_device = 5;
static int sx_allow = 1;
static struct { uint8_t command, object; unsigned n; uint8_t body[DD_RECORD_BODY_MAX]; } sx_in[40];
static unsigned sx_in_count;
static int sx_refuse;

static unsigned sx_device_id(void) { return sx_device; }
static int sx_allow_requests(void) { return sx_allow; }

/* Objects to send: preset n is P00 named "TEST nn"; the libraries are the
 * current ones. */
static unsigned sx_read(unsigned command, unsigned object, uint8_t *out)
{
    if (command == DD_SX_PATTERNS || object == DD_SX_OBJ_PATTERNS) {
        dd_pattern_library_encode(out);
        return DD_PATTERN_LIBRARY_BODY;
    }
    if (command == DD_SX_RHYTHMS || object == DD_SX_OBJ_RHYTHMS) {
        dd_rhythm_library_encode(out);
        return DD_RHYTHM_LIBRARY_BODY;
    }
    if (command == DD_SX_SEQUENCES || object == DD_SX_OBJ_SEQUENCES) {
        dd_seq_library_encode(out);
        return DD_SEQ_LIBRARY_BODY;
    }
    struct dd_preset p;
    dd_preset_p00(&p);
    memcpy(p.name, "TEST 00     ", 12);
    p.name[5] = (char)('0' + (object % 100) / 10);
    p.name[6] = (char)('0' + object % 10);
    p.bpm10 = (uint16_t)(1000 + object);
    dd_preset_encode(&p, out);
    return DD_PRESET_BODY;
}
static int sx_received(unsigned command, unsigned object, const uint8_t *body, unsigned n)
{
    if (sx_refuse || sx_in_count >= 40) return -1;
    sx_in[sx_in_count].command = (uint8_t)command;
    sx_in[sx_in_count].object = (uint8_t)object;
    sx_in[sx_in_count].n = n;
    memcpy(sx_in[sx_in_count].body, body, n);
    ++sx_in_count;
    return 0;
}
static int sx_send(const uint8_t *m, unsigned n)
{
    if (sx_busy) { --sx_busy; return -1; }
    if (sx_out_count >= 400) return -1;
    memcpy(sx_out[sx_out_count], m, n);
    sx_out_len[sx_out_count++] = n;
    return 0;
}

/* Run the sender to the end, then feed everything back in. */
static void sx_loop(uint32_t *now)
{
    for (unsigned i = 0; i < 1000 && dd_sysex_sending(); ++i) dd_sysex_poll(++*now);
    for (unsigned i = 0; i < sx_out_count; ++i) dd_sysex_receive(sx_out[i], sx_out_len[i], ++*now);
}

static void test_sysex(void)
{
    static uint8_t in[2000], packed[2400], out[2000];
    for (unsigned n = 0; n < 300; ++n) {
        unsigned len = 1 + rnd(1500);
        for (unsigned i = 0; i < len; ++i) in[i] = (uint8_t)rnd(256);
        unsigned p = dd_sysex_pack(in, len, packed);
        CHECK(p == len + (len + 6) / 7);
        for (unsigned i = 0; i < p; ++i) CHECK(packed[i] < 0x80);
        CHECK(dd_sysex_unpack(packed, p, out) == (int)len && !memcmp(in, out, len));
    }

    static const struct dd_sysex_host host = {sx_device_id, sx_allow_requests, sx_read, sx_received, sx_send};
    dd_sysex_init(&host);
    dd_library_defaults();
    uint32_t now = 0;
    struct dd_sysex_counts c;

    /* One preset (the edit buffer): 13 packets, each at most 122 bytes. */
    sx_out_count = sx_in_count = 0;
    CHECK(dd_sysex_send(DD_SX_PRESET, DD_SX_EDIT) == 0);
    CHECK(dd_sysex_send(DD_SX_PRESET, 1) == -1); /* busy */
    sx_busy = 3; /* the output is full for a while: it waits */
    sx_loop(&now);
    CHECK(sx_out_count == 13);
    for (unsigned i = 0; i < sx_out_count; ++i) {
        CHECK(sx_out_len[i] <= 122 && sx_out[i][0] == 0xf0 && sx_out[i][1] == 0x7d && sx_out[i][2] == 5);
        CHECK(sx_out[i][3] == 0x12 && sx_out[i][4] == 0 && sx_out[i][5] == 0x7f && sx_out[i][6] == i);
        CHECK(sx_out[i][7] == 13 && sx_out[i][sx_out_len[i] - 1] == 0xf7);
        for (unsigned k = 1; k + 1 < sx_out_len[i]; ++k) CHECK(sx_out[i][k] < 0x80);
    }
    CHECK(sx_in_count == 1 && sx_in[0].object == 0x7f && sx_in[0].n == DD_PRESET_BODY);
    sx_read(0, 0x7f, out);
    CHECK(!memcmp(sx_in[0].body, out, DD_PRESET_BODY));

    /* Everything: 16 presets, then the three libraries. */
    sx_out_count = sx_in_count = 0;
    CHECK(dd_sysex_send(DD_SX_EVERYTHING, 0) == 0);
    sx_loop(&now);
    CHECK(sx_out_count == 16 * 13 + 8 + 14 + 17); /* 721 bytes: 8 packets; 1,361: 14; 1,665: 17 */
    CHECK(sx_in_count == 19);
    for (unsigned i = 0; i < 16 && i < sx_in_count; ++i) {
        CHECK(sx_in[i].command == DD_SX_EVERYTHING && sx_in[i].object == i + 1);
        sx_read(DD_SX_EVERYTHING, i + 1, out);
        CHECK(!memcmp(sx_in[i].body, out, DD_PRESET_BODY));
    }
    CHECK(sx_in[16].object == DD_SX_OBJ_PATTERNS && sx_in[16].n == DD_PATTERN_LIBRARY_BODY);
    CHECK(sx_in[17].object == DD_SX_OBJ_RHYTHMS && sx_in[17].n == DD_RHYTHM_LIBRARY_BODY);
    CHECK(sx_in[18].object == DD_SX_OBJ_SEQUENCES && sx_in[18].n == DD_SEQ_LIBRARY_BODY);
    dd_seq_library_encode(out);
    CHECK(!memcmp(sx_in[18].body, out, DD_SEQ_LIBRARY_BODY));
    CHECK(dd_seq_library_decode(sx_in[18].body, sx_in[18].n) == 0);

    /* Requests start dumps; refused when requests aren't allowed. */
    static const uint8_t req_p3[] = {0xf0, 0x7d, 5, 0x12, 0x10, 3, 0xf7};
    static const uint8_t req_rhythms[] = {0xf0, 0x7d, 5, 0x12, 0x13, 0xf7};
    static const uint8_t req_p0[] = {0xf0, 0x7d, 5, 0x12, 0x10, 0, 0xf7};
    sx_out_count = sx_in_count = 0;
    CHECK(dd_sysex_receive(req_p3, sizeof req_p3, ++now) == 1);
    sx_loop(&now);
    CHECK(sx_in_count == 1 && sx_in[0].command == 0 && sx_in[0].object == 3);
    sx_out_count = sx_in_count = 0;
    CHECK(dd_sysex_receive(req_rhythms, sizeof req_rhythms, ++now) == 1);
    sx_loop(&now);
    CHECK(sx_in_count == 1 && sx_in[0].command == DD_SX_RHYTHMS && sx_in[0].object == 0);
    /* P00 can be read, but its dump is refused by the receiver's checks. */
    sx_out_count = sx_in_count = 0;
    CHECK(dd_sysex_receive(req_p0, sizeof req_p0, ++now) == 1);
    for (unsigned i = 0; i < 100 && dd_sysex_sending(); ++i) dd_sysex_poll(++now);
    CHECK(sx_out_count == 13 && sx_out[0][5] == 0);
    dd_sysex_counts(&c);
    uint32_t rejected = c.rejected;
    for (unsigned i = 0; i < sx_out_count; ++i) dd_sysex_receive(sx_out[i], sx_out_len[i], ++now);
    dd_sysex_counts(&c);
    CHECK(sx_in_count == 0 && c.rejected == rejected + 13);
    sx_allow = 0;
    sx_out_count = 0;
    CHECK(dd_sysex_receive(req_p3, sizeof req_p3, ++now) == 1);
    sx_loop(&now);
    CHECK(sx_out_count == 0);
    sx_allow = 1;

    /* Another device ID or model: not ours. */
    static const uint8_t other_dev[] = {0xf0, 0x7d, 6, 0x12, 0x10, 3, 0xf7};
    static const uint8_t other_model[] = {0xf0, 0x7d, 5, 0x11, 0x10, 3, 0xf7};
    CHECK(dd_sysex_receive(other_dev, sizeof other_dev, ++now) == 0);
    CHECK(dd_sysex_receive(other_model, sizeof other_model, ++now) == 0);

    /* A bad checksum in packet 4 of preset 2 drops preset 2 only. */
    sx_out_count = sx_in_count = 0;
    CHECK(dd_sysex_send(DD_SX_ALL_PRESETS, 0) == 0);
    for (unsigned i = 0; i < 1000 && dd_sysex_sending(); ++i) dd_sysex_poll(++now);
    CHECK(sx_out_count == 16 * 13);
    sx_out[13 + 4][20] ^= 1;
    for (unsigned i = 0; i < sx_out_count; ++i) dd_sysex_receive(sx_out[i], sx_out_len[i], ++now);
    CHECK(sx_in_count == 15 && sx_in[0].object == 1 && sx_in[1].object == 3);
    sx_out[13 + 4][20] ^= 1;
    /* A missing packet drops it too; so does a repeated one. */
    sx_in_count = 0;
    for (unsigned i = 0; i < 13; ++i)
        if (i != 6) dd_sysex_receive(sx_out[i], sx_out_len[i], ++now);
    CHECK(sx_in_count == 0);
    for (unsigned i = 0; i < 13; ++i) {
        dd_sysex_receive(sx_out[i], sx_out_len[i], ++now);
        if (i == 6) dd_sysex_receive(sx_out[i], sx_out_len[i], ++now);
    }
    CHECK(sx_in_count == 0);
    /* Stalled packets time out after 1 s; a fresh start then works. */
    for (unsigned i = 0; i < 5; ++i) dd_sysex_receive(sx_out[i], sx_out_len[i], ++now);
    CHECK(dd_sysex_receiving());
    dd_sysex_poll(now + 1001);
    CHECK(!dd_sysex_receiving());
    now += 1001;
    for (unsigned i = 0; i < 13; ++i) dd_sysex_receive(sx_out[i], sx_out_len[i], ++now);
    CHECK(sx_in_count == 1 && sx_in[0].object == 1);
    /* A body the receiver refuses is counted as rejected. */
    sx_refuse = 1;
    dd_sysex_counts(&c);
    rejected = c.rejected;
    for (unsigned i = 0; i < 13; ++i) dd_sysex_receive(sx_out[i], sx_out_len[i], ++now);
    dd_sysex_counts(&c);
    CHECK(c.rejected == rejected + 1);
    sx_refuse = 0;
}

/* ---- Phase 5: LFOs, noise, swing, accents, the mod matrix ------------------ */
static int lfo_run(struct dd_lfo_state *s, unsigned shape, uint32_t period, uint32_t inc, unsigned prob,
                   const struct dd_pattern *pat, int *out, unsigned n)
{
    int lo = 100000, hi = -100000;
    for (unsigned i = 0; i < n; ++i) {
        int v = dd_lfo_step(s, shape, period, inc, prob, pat);
        if (out) out[i] = v;
        if (v < lo) lo = v;
        if (v > hi) hi = v;
    }
    return hi - lo;
}

static void test_lfo(void)
{
    /* The sine table against sin(). */
    for (uint32_t f = 0; f < 65536U; f += 97U) {
        double want = 1000.0 * sin(6.283185307179586 * f / 65536.0);
        CHECK(fabs(dd_sine1000(f) - want) <= 2.0);
    }
    CHECK(dd_sine1000(0) == 0 && dd_sine1000(16384) == 1000 && dd_sine1000(49152) == -1000);

    static int v[4096];
    struct dd_lfo_state s;
    /* Synced shapes over one 96-tick cycle: value at tick k is shape(k / 96). */
    dd_lfo_reset(&s, 1, 1);
    lfo_run(&s, DD_LFO_SINE, 96, 0, 100, 0, v, 192);
    CHECK(v[0] == 0 && v[24] == 1000 && v[48] == 0 && v[72] == -1000 && v[96] == 0 && v[120] == 1000);
    dd_lfo_reset(&s, 1, 1);
    lfo_run(&s, DD_LFO_TRI, 96, 0, 100, 0, v, 96);
    CHECK(v[0] == 0 && v[48] > 990 && abs(v[24] - 500) <= 1 && abs(v[72] - 500) <= 11);
    dd_lfo_reset(&s, 1, 1);
    lfo_run(&s, DD_LFO_RAMP_UP, 96, 0, 100, 0, v, 97);
    CHECK(v[0] == 0 && abs(v[48] - 500) <= 1 && v[95] > 980 && v[96] == 0);
    dd_lfo_reset(&s, 1, 1);
    lfo_run(&s, DD_LFO_RAMP_DOWN, 96, 0, 100, 0, v, 96);
    CHECK(v[0] == 1000 && v[95] < 20);
    dd_lfo_reset(&s, 1, 1);
    lfo_run(&s, DD_LFO_SQUARE, 96, 0, 100, 0, v, 96);
    CHECK(v[0] == 1000 && v[47] == 1000 && v[48] == 0 && v[95] == 0);
    dd_lfo_reset(&s, 1, 1);
    lfo_run(&s, DD_LFO_PULSE, 100, 0, 100, 0, v, 100);
    unsigned high = 0;
    for (unsigned i = 0; i < 100; ++i) high += v[i] == 1000;
    CHECK(high == 20);
    /* S&H: one value per cycle, and it changes between cycles. */
    dd_lfo_reset(&s, 5, 1);
    lfo_run(&s, DD_LFO_SH, 24, 0, 100, 0, v, 24 * 40);
    unsigned changes = 0;
    for (unsigned i = 1; i < 24 * 40; ++i) {
        if (i % 24) CHECK(v[i] == v[i - 1]);
        else changes += v[i] != v[i - 1];
        CHECK(v[i] >= 0 && v[i] <= 1000);
    }
    CHECK(changes >= 38);
    /* SMOOTH RANDOM glides: small steps, reaching each target at the cycle end. */
    dd_lfo_reset(&s, 9, 1);
    lfo_run(&s, DD_LFO_SMOOTH, 96, 0, 100, 0, v, 96 * 20);
    int worst = 0;
    for (unsigned i = 1; i < 96 * 20; ++i)
        if (abs(v[i] - v[i - 1]) > worst) worst = abs(v[i] - v[i - 1]);
    CHECK(worst <= 20);
    CHECK(lfo_run(&s, DD_LFO_SMOOTH, 96, 0, 100, 0, 0, 96 * 20) > 300);
    /* PATTERN: UP (1 2 3 4) as a 4-step staircase from 0 to 1000. */
    dd_lfo_reset(&s, 1, 1);
    lfo_run(&s, DD_LFO_PATTERN, 96, 0, 100, dd_pattern(1), v, 96);
    CHECK(v[0] == 0 && v[23] == 0 && v[24] == 333 && v[48] == 666 && v[95] == 1000);

    /* Free rate: 1.0 s at 120 BPM is 192 ticks (one tick is 1/192 s). */
    uint32_t inc = dd_lfo_free_inc(10, 1200);
    dd_lfo_reset(&s, 1, 1);
    lfo_run(&s, DD_LFO_RAMP_UP, 0, inc, 100, 0, v, 400);
    CHECK(v[0] == 0 && v[191] > 980 && v[193] < 20 && v[385] < 20);
    CHECK(dd_lfo_free_inc(2, 3000) > dd_lfo_free_inc(400, 100));

    /* Probability: about half the cycles of a 50 % square are held. */
    dd_lfo_reset(&s, 3, 1);
    lfo_run(&s, DD_LFO_SQUARE, 8, 0, 50, 0, v, 8 * 400);
    unsigned ran = 0;
    for (unsigned c = 1; c < 400; ++c) ran += v[c * 8 + 1] == 1000; /* a held cycle stays at 0 */
    CHECK(ran > 150 && ran < 250);
    /* Reset on START replays exactly; FREE keeps its phase. */
    static int w[512];
    dd_lfo_reset(&s, 77, 1);
    lfo_run(&s, DD_LFO_SH, 16, 0, 60, 0, v, 512);
    dd_lfo_reset(&s, 77, 1);
    lfo_run(&s, DD_LFO_SH, 16, 0, 60, 0, w, 512);
    CHECK(!memcmp(v, w, 512 * sizeof v[0]));
    dd_lfo_reset(&s, 1, 1);
    lfo_run(&s, DD_LFO_RAMP_UP, 96, 0, 100, 0, v, 30);
    dd_lfo_reset(&s, 1, 0);
    lfo_run(&s, DD_LFO_RAMP_UP, 96, 0, 100, 0, v, 1);
    CHECK(v[0] > 300);
}

static void test_noise_and_swing(void)
{
    /* Gradient noise is 0 on the lattice, bounded, and repeats every 256 cells. */
    CHECK(dd_perlin2(0, 0) == 0 && dd_perlin2(5 << 16, 9 << 16) == 0);
    int32_t lo = 0, hi = 0;
    for (int32_t i = 0; i < 50000; ++i) {
        int32_t n = dd_perlin2(i * 397 + 123, i * 211 + 77);
        if (n < lo) lo = n;
        if (n > hi) hi = n;
        if (i < 2000) CHECK(n == dd_perlin2(i * 397 + 123 + (256 << 16), i * 211 + 77));
    }
    CHECK(lo > -65536 && hi < 65536 && lo < -30000 && hi > 30000);

    struct dd_noise n = {300, 50, 100, 50};
    unsigned seen = 0;
    for (unsigned lane = 0; lane <= 100; ++lane)
        for (unsigned step = 0; step < 16; ++step) {
            unsigned v = dd_noise_value(&n, lane, step);
            CHECK(v >= 1 && v <= DD_NOISE_VALUES);
            seen |= 1U << v;
            CHECK(v == dd_noise_value(&n, lane, step)); /* the same settings, the same notes */
        }
    unsigned kinds = 0;
    for (unsigned b = 1; b <= DD_NOISE_VALUES; ++b) kinds += (seen >> b) & 1U;
    CHECK(kinds >= 13);
    /* Ruff 0 is flat; lanes 1 apart are related, lanes far apart are not. */
    n.ruff = 0;
    for (unsigned step = 0; step < 16; ++step) CHECK(dd_noise_value(&n, 40, step) == 1);
    n.ruff = 100;
    unsigned near = 0, far = 0;
    for (unsigned lane = 0; lane < 90; ++lane)
        for (unsigned step = 0; step < 16; ++step) {
            near += (unsigned)abs((int)dd_noise_value(&n, lane, step) - (int)dd_noise_value(&n, lane + 1, step));
            far += (unsigned)abs((int)dd_noise_value(&n, lane, step) - (int)dd_noise_value(&n, lane + 10, step));
        }
    CHECK(near * 2 < far);
    /* Moving X a little changes the line a little: at Zoom 50 a step is half
     * a cell, so X + 8 shifts the line by about one step. */
    n.zoom = 50;
    unsigned match = 0;
    for (unsigned step = 0; step + 1 < 16; ++step) {
        struct dd_noise m = n;
        m.x = (uint16_t)(n.x + 8);
        match += abs((int)dd_noise_value(&m, 20, step) - (int)dd_noise_value(&n, 20, step + 1)) <= 1;
    }
    CHECK(match >= 13);

    /* Swing: 50 % is straight; at 75 % on 1/16 the off-beat moves to 3/4 of
     * the pair (+12 ticks); the warp never runs backwards. */
    for (uint32_t t = 0; t < 400; ++t) CHECK(dd_swing_shift100(t, 50, 24) == 0);
    CHECK(dd_swing_shift100(0, 75, 24) == 0 && dd_swing_shift100(48, 75, 24) == 0);
    CHECK(dd_swing_shift100(24, 75, 24) == 1200 && dd_swing_shift100(72, 75, 24) == 1200);
    CHECK(dd_swing_shift100(48, 66, 48) == 1536 && dd_swing_shift100(24, 60, 24) == 480);
    for (unsigned sw = 50; sw <= 75; ++sw)
        for (uint32_t t = 1; t < 200; ++t)
            CHECK(t * 100 + dd_swing_shift100(t, sw, 24) > (t - 1) * 100 + dd_swing_shift100(t - 1, sw, 24));
    CHECK(DD_SWING_GRID(0) == 24 && DD_SWING_GRID(1) == 48);
}

static void test_motif_phase5(void)
{
    struct dd_preset p;
    dd_preset_p00(&p);
    struct dd_harmony h;
    dd_harmony_init(&h, &p.harmony);
    struct dd_track t = p.track[2]; /* UP, rhythm 1: 8 even beats, 1/8 */

    /* Accent masks: DOWN at 1/8 is H L L L H L L L; L = Velocity low. */
    t.velocity = 110;
    t.motif.vel_low = 50;
    t.motif.accent = DD_ACCENT_MASK1;
    run_motif(&t, &h, 384);
    CHECK(note_count == 8);
    for (unsigned i = 0; i < note_count; ++i) CHECK(notes[i].velocity == (i % 4 == 0 ? 110 : 55));
    /* At 1/16 two beats share each eighth's entry. */
    t.motif.divide = DD_DIV_16;
    t.motif.accent = DD_ACCENT_MASK1 + 3; /* OFFS */
    run_motif(&t, &h, 384);
    for (unsigned i = 0; i < note_count && i < 16; ++i) CHECK(notes[i].velocity == ((i / 2) % 2 ? 110 : 55));
    for (unsigned m = 0; m < 8; ++m) {
        static const char *const rows[8] = {"HLLLHLLL", "LLHLLLHL", "HLHLHLHL", "LHLHLHLH",
                                            "HLLHLLHL", "LLLHLLLH", "LLLLLHHH", "HHLLHHLL"};
        for (unsigned e = 0; e < 8; ++e) CHECK(dd_accent_high(m, e) == (rows[m][e] == 'H'));
    }
    CHECK_STR(dd_accent_names[DD_ACCENT_MASK1 + 4], "3-3-2");
    /* Humanize: within +-amount/2 % of the velocity; 0 changes nothing. */
    uint32_t rng = 5;
    unsigned lo = 127, hi = 0;
    for (unsigned i = 0; i < 2000; ++i) {
        unsigned v = dd_humanize(100, 40, &rng);
        if (v < lo) lo = v;
        if (v > hi) hi = v;
    }
    CHECK(lo == 80 && hi == 120);
    CHECK(dd_humanize(100, 0, &rng) == 100 && dd_humanize(127, 100, &rng) <= 127 && dd_humanize(1, 100, &rng) >= 1);
    t.motif.accent = DD_ACCENT_RHYTHM;
    t.motif.divide = DD_DIV_8;
    run_motif(&t, &h, 384);
    uint8_t rhythm_velocity[8];
    for (unsigned i = 0; i < 8; ++i) rhythm_velocity[i] = notes[i].velocity;
    t.motif.accent = DD_ACCENT_HUMAN;
    t.humanize = 0;
    run_motif(&t, &h, 384);
    for (unsigned i = 0; i < note_count; ++i) CHECK(notes[i].velocity == rhythm_velocity[i]);
    t.humanize = 100;
    run_motif(&t, &h, 384);
    unsigned differ = 0;
    for (unsigned i = 0; i < note_count; ++i) differ += notes[i].velocity != rhythm_velocity[i];
    CHECK(differ >= 5);

    /* Probability: 0 plays nothing; 50 about half; the pattern still moves
     * on, so each note that plays has its own step's pitch. */
    t.motif.accent = DD_ACCENT_RHYTHM;
    t.motif.probability = 0;
    run_motif(&t, &h, 384);
    CHECK(note_count == 0);
    t.motif.probability = 50;
    t.motif.divide = DD_DIV_32;
    run_motif(&t, &h, 6000); /* 500 beats (the capture keeps 512) */
    CHECK(note_count > 200 && note_count < 300);
    static const uint8_t up[4] = {60, 64, 67, 72};
    for (unsigned i = 0; i < note_count; ++i) CHECK(notes[i].pitch == up[(notes[i].tick / 12U) % 4U]);

    /* Offset: 3 sixteenths later, same notes. */
    t.motif.probability = 100;
    t.motif.divide = DD_DIV_8;
    t.motif.offset = 3;
    run_motif(&t, &h, 384 + 72);
    CHECK(note_count == 8 && notes[0].tick == 72 && notes[7].tick == 72 + 7 * 48 && notes[1].pitch == 64);
}

static unsigned cc_hook_count, cc_hook_last, cc_hook_track, cc_hook_number;
static void cc_hook(void *context, unsigned track, unsigned cc, unsigned value, uint32_t tick)
{
    (void)context;
    (void)tick;
    ++cc_hook_count;
    cc_hook_last = value;
    cc_hook_track = track;
    cc_hook_number = cc;
}

static void test_mod_matrix(void)
{
    CHECK(dd_mod_apply(50, 100000, 0, 100) == 100 && dd_mod_apply(50, -100000, 0, 100) == 0);
    CHECK(dd_mod_apply(3, 50000, 0, 6) == 6 && dd_mod_apply(3, 25000, 0, 6) == 5);
    CHECK(dd_mod_apply(3, -8000, 0, 6) == 3 && dd_mod_apply(3, -9000, 0, 6) == 2);

    static struct dd_preset p;
    static struct dd_seq q;
    dd_preset_p00(&p);
    p.track[0].play = 1; /* PAD */
    for (unsigned i = 0; i < DD_LFOS; ++i) CHECK(p.lfo[i].probability == 100 && p.lfo[i].pattern == 1);
    for (unsigned i = 0; i < DD_MOD_SLOTS; ++i) CHECK(!p.mod[i].on && p.mod[i].track == i);
    /* LFO 1 a square, 1 beat: track 1's PAD position swings up by Amount. */
    p.lfo[0] = (struct dd_lfo){DD_LFO_SQUARE, 1, 3, 100, 1, 1};
    p.mod[0] = (struct dd_mod_slot){DD_SRC_LFO1, DD_DST_POSITION, 30, 0, 1, 0};
    dd_seq_init(&q, &p, 3);
    dd_seq_start(&q);
    note_count = 0;
    dd_seq_run_tick(&q, capture, NULL);
    CHECK(q.eff[0].pad.position == 80 && p.track[0].pad.position == 50);
    CHECK(q.eff[1].pad.position == 50); /* another track */
    while (q.tick < 60) dd_seq_run_tick(&q, capture, NULL);
    CHECK(q.eff[0].pad.position == 50);
    /* Two slots on one destination add up, clamped to the range. */
    p.mod[1] = (struct dd_mod_slot){DD_SRC_LFO1, DD_DST_POSITION, 40, DD_MOD_ALL_TRACKS, 1, 0};
    while (q.tick < 100) dd_seq_run_tick(&q, capture, NULL); /* high again */
    CHECK(q.eff[0].pad.position == 100 && q.eff[5].pad.position == 90 && q.eff[5].motif.octave == p.track[5].motif.octave + 2);
    /* Track Mod OFF freezes it; MOD ALL off freezes everything. */
    p.track[5].mod = 0;
    while (q.tick < 150) dd_seq_run_tick(&q, capture, NULL); /* low */
    CHECK(q.eff[0].pad.position == 50 && q.eff[5].pad.position == 90);
    p.track[5].mod = 1;
    q.mod_all = 0;
    while (q.tick < 200) dd_seq_run_tick(&q, capture, NULL); /* high */
    CHECK(q.eff[0].pad.position == 50);
    q.mod_all = 1;
    dd_seq_run_tick(&q, capture, NULL);
    CHECK(q.eff[0].pad.position == 100);
    /* Every slot off: back to the base values. */
    p.mod[0].on = p.mod[1].on = 0;
    dd_seq_run_tick(&q, capture, NULL);
    CHECK(q.eff[0].pad.position == 50 && q.eff[5].motif.octave == p.track[5].motif.octave);

    /* Bipolar (SINE) swings either side; pattern modulation skips NZ. */
    dd_preset_p00(&p);
    p.lfo[0] = (struct dd_lfo){DD_LFO_SINE, 1, 3, 100, 1, 1};
    p.mod[0] = (struct dd_mod_slot){DD_SRC_LFO1, DD_DST_PATTERN, 10, DD_MOD_ALL_TRACKS, 1, 0};
    dd_seq_init(&q, &p, 3);
    dd_seq_start(&q);
    int plo = 99, phi = 0;
    for (unsigned i = 0; i < 96; ++i) {
        dd_seq_run_tick(&q, capture, NULL);
        if (q.eff[2].motif.pattern < plo) plo = q.eff[2].motif.pattern;
        if (q.eff[2].motif.pattern > phi) phi = q.eff[2].motif.pattern;
        CHECK(q.eff[10].motif.pattern == 0);
    }
    CHECK(plo == 1 && phi == 1 + 6); /* pattern 1, +-6 of 63 */
    CHECK(dd_source_bipolar(&p, DD_SRC_LFO1) && !dd_source_bipolar(&p, DD_SRC_LFO1 + 1) &&
          dd_source_bipolar(&p, DD_SRC_MOD1 + 1) && dd_source_bipolar(&p, DD_SRC_BEND));

    /* Play is a gate: a motif is silent while a square LFO is low, and
     * keeps its place (the notes that play are those of their beats). */
    dd_preset_p00(&p);
    p.track[2].play = 1;
    p.lfo[1] = (struct dd_lfo){DD_LFO_SQUARE, 1, 7, 100, 1, 1}; /* 4 beats */
    p.mod[0] = (struct dd_mod_slot){DD_SRC_LFO1 + 1, DD_DST_PLAY, 100, 2, 1, 0};
    dd_seq_init(&q, &p, 3);
    dd_seq_start(&q);
    note_count = 0;
    while (q.tick < 768) dd_seq_run_tick(&q, capture, NULL);
    CHECK(note_count == 8);
    for (unsigned i = 0; i < note_count; ++i) CHECK(notes[i].tick == (i / 4) * 384 + (i % 4) * 48);
    /* A PAD lets go while gated and sounds again after. */
    dd_preset_p00(&p);
    p.track[0].play = 1;
    p.lfo[1] = (struct dd_lfo){DD_LFO_SQUARE, 1, 7, 100, 1, 1};
    p.mod[0] = (struct dd_mod_slot){DD_SRC_LFO1 + 1, DD_DST_PLAY, 100, 0, 1, 0};
    dd_seq_init(&q, &p, 3);
    dd_seq_start(&q);
    note_count = 0;
    while (q.tick < 768) dd_seq_run_tick(&q, capture, NULL);
    unsigned ons = 0, offs = 0;
    for (unsigned i = 0; i < note_count; ++i) {
        if (notes[i].velocity) {
            ++ons;
        } else {
            ++offs;
            CHECK(notes[i].tick == 192 || notes[i].tick == 576);
        }
    }
    CHECK(ons == 8 && offs == 8);

    /* Global destinations: the degree moves at the harmony's quantize point,
     * and Noise X feeds q->noise. The armed-change display is unaffected. */
    dd_preset_p00(&p);
    p.lfo[0] = (struct dd_lfo){DD_LFO_SQUARE, 1, 9, 100, 1, 1}; /* 8 beats */
    p.mod[0] = (struct dd_mod_slot){DD_SRC_LFO1, DD_DST_DEGREE, 70, 0, 1, 0};
    p.mod[1] = (struct dd_mod_slot){DD_SRC_LFO1, DD_DST_NOISE_X, 50, 0, 1, 0};
    dd_seq_init(&q, &p, 3);
    dd_seq_start(&q);
    dd_seq_run_tick(&q, capture, NULL);
    CHECK(q.harmony.now.degree == 4 && q.harmony.base.degree == 0 && !dd_harmony_has_pending(&q.harmony));
    CHECK(q.noise.x == 512);
    while (q.tick < 384 + 1) dd_seq_run_tick(&q, capture, NULL);
    CHECK(q.harmony.now.degree == 0); /* fell at 384, landed on that bar */
    while (q.tick < 380 + 768) dd_seq_run_tick(&q, capture, NULL);
    CHECK(q.harmony.now.degree == 4); /* rose at 768: on its bar */
    dd_harmony_request_degree(&q.harmony, 2);
    while (q.tick < 1153) dd_seq_run_tick(&q, capture, NULL);
    CHECK(q.harmony.base.degree == 2 && q.harmony.now.degree == 2); /* LFO low again at 1152 */
    while (q.tick < 1537) dd_seq_run_tick(&q, capture, NULL);
    CHECK(q.harmony.now.degree == 6); /* 2 + 4, clamped to VII */

    /* Loading a preset (here one without slots) drops the old offsets at
     * once: a degree key then lands on its own degree, stopped or not. */
    memset(p.mod, 0, sizeof p.mod);
    dd_seq_load(&q);
    CHECK(q.harmony.now.degree == p.harmony.degree && q.mod.global[DD_DST_DEGREE] == 0 && q.noise.x == p.noise_x);
    dd_harmony_request_degree(&q.harmony, 3);
    dd_harmony_apply(&q.harmony, &q.harmony.next); /* as a stopped key press settles */
    CHECK(q.harmony.now.degree == 3);
    /* Stopping does the same, with the slot still on. */
    p.mod[0] = (struct dd_mod_slot){DD_SRC_LFO1, DD_DST_DEGREE, 70, 0, 1, 0};
    dd_seq_start(&q);
    while (q.tick < 300) dd_seq_run_tick(&q, capture, NULL); /* LFO high since tick 0 */
    CHECK(q.harmony.now.degree == 6);
    dd_mod_clear(&q);
    CHECK(q.harmony.now.degree == 3 && q.eff[0].pad.position == p.track[0].pad.position);

    /* CC: sent on change only, with the value scaled to 0..127. */
    dd_preset_p00(&p);
    p.lfo[0] = (struct dd_lfo){DD_LFO_RAMP_UP, 1, 3, 100, 1, 1};
    p.mod[0] = (struct dd_mod_slot){DD_SRC_LFO1, DD_DST_CC, 100, 4, 1, 21};
    dd_seq_init(&q, &p, 3);
    q.cc = cc_hook;
    dd_seq_start(&q);
    while (q.tick < 96) dd_seq_run_tick(&q, capture, NULL);
    CHECK(cc_hook_count >= 90 && cc_hook_count <= 96 && cc_hook_last >= 125 && cc_hook_track == 4 &&
          cc_hook_number == 21);
    p.mod[0].amount = 0;
    cc_hook_count = 0;
    while (q.tick < 300) dd_seq_run_tick(&q, capture, NULL);
    CHECK(cc_hook_count == 1 && cc_hook_last == 0);

    /* Preset bodies: a slot sending CC to ALL tracks is refused; an LFO
     * record of zeros (saved before Phase 5) loads as the default. */
    static uint8_t b[DD_PRESET_BODY];
    static struct dd_preset r;
    dd_preset_p00(&p);
    dd_preset_encode(&p, b);
    b[1072 + 1] = DD_DST_CC;
    b[1072 + 3] = DD_MOD_ALL_TRACKS;
    CHECK(dd_preset_decode(&r, b, DD_PRESET_BODY) == -1);
    dd_preset_encode(&p, b);
    memset(b + 1200 + 8, 0, 8);
    CHECK(dd_preset_decode(&r, b, DD_PRESET_BODY) == 0 && !memcmp(&r.lfo[1], &p.lfo[1], sizeof r.lfo[1]));
    b[1200 + 2] = 1; /* LFO 1 synced at rate 1: fine */
    CHECK(dd_preset_decode(&r, b, DD_PRESET_BODY) == 0);
    b[1200 + 2] = DD_LFO_SYNC_RATES;
    CHECK(dd_preset_decode(&r, b, DD_PRESET_BODY) == -1);
    dd_preset_encode(&p, b);
    b[40] = 0x00;
    b[41] = 0x04; /* Noise X 1024 */
    CHECK(dd_preset_decode(&r, b, DD_PRESET_BODY) == -1);
}

static void test_router_restrike(void)
{
    /* A track striking a note it still sounds: off then on, and the first
     * note-off is absorbed. */
    static struct dd_router r;
    dd_router_init(&r, sim_out);
    sim_tick = 0;
    sim_len = 0;
    memset(sim_on, 0, sizeof sim_on);
    sim_bad = 0;
    struct dd_track t;
    memset(&t, 0, sizeof t);
    t.ports = DD_PORT_USB;
    t.channel = 2;
    t.range_hi = 127;
    dd_router_note_on(&r, &t, 0, 60, 100);
    dd_router_note_on(&r, &t, 0, 60, 90);
    CHECK(sim_bad == 0 && sim_on[2][60] == 1);
    dd_router_note_off(&r, &t, 0, 60);
    CHECK(sim_on[2][60] == 1); /* absorbed */
    dd_router_note_off(&r, &t, 0, 60);
    CHECK(sim_on[2][60] == 0 && r.sounding_count[0] == 0);
    CHECK(strstr(sim_log, "0 1 92 60 100\n0 1 82 60 0\n0 1 92 60 90\n0 1 82 60 0\n") != NULL);
    /* Another track holding the same note on the channel isn't cut. */
    dd_router_note_on(&r, &t, 1, 60, 100);
    dd_router_note_on(&r, &t, 0, 60, 100);
    sim_len = 0;
    dd_router_note_on(&r, &t, 0, 60, 100);
    CHECK(sim_len && strstr(sim_log, "82") == NULL);
    dd_router_track_off(&r, 0);
    dd_router_track_off(&r, 1);
    CHECK(r.sounding_count[0] == 0 && r.count[0][2][60] == 0);
}

/* ---- Chord sequences and the song (Phase 6) ----------------------------------- */
static void run_to(struct dd_seq *q, uint32_t tick)
{
    while (q->tick < tick) dd_seq_run_tick(q, capture, NULL);
}

static void set_steps_empty(struct dd_chord_seq *s)
{
    for (unsigned c = 0; c < DD_SECTIONS; ++c)
        for (unsigned k = 0; k < DD_SECTION_STEPS; ++k)
            s->step[c][k] = (struct dd_chord_step){0, DD_KEEP, DD_KEEP, 0, DD_TRIAD};
}

static void test_chordseq(void)
{
    static uint8_t a[DD_SEQ_LIBRARY_BODY], b[DD_SEQ_LIBRARY_BODY];
    static struct dd_preset p;
    static struct dd_seq q;
    dd_library_defaults();

    /* Defaults: four starter progressions in section A; 5-8 repeat 1-4. */
    const struct dd_chord_seq *s1 = dd_chord_seq(1);
    CHECK(s1 && !dd_chord_seq(0) && !dd_chord_seq(9));
    CHECK(!memcmp(s1->name, "SEQ 1   ", 8) && s1->song_length == 1 && s1->slot[0].section == 0 &&
          s1->slot[0].repeats == 1);
    CHECK(dd_section_length(s1, 0) == 4 && dd_section_length(s1, 1) == 0);
    CHECK(s1->step[0][1].degree == 5 && s1->step[0][1].key == DD_KEEP && s1->step[0][1].duration == 8);
    CHECK(dd_chord_seq(3)->step[0][0].mode == DD_MINOR && dd_chord_seq(3)->step[0][1].mode == DD_KEEP);
    CHECK(dd_chord_seq(6)->step[0][2].type == DD_7TH && dd_chord_seq(2)->step[0][2].duration == 16);
    dd_preset_p00(&p);
    CHECK(p.armed_sequence == 1);

    /* Bodies: a round trip, and every wrong value refuses the whole body. */
    struct dd_chord_seq *s = dd_chord_seq(4);
    s->step[3][7] = (struct dd_chord_step){64, 11, DD_CHROMATIC, 6, DD_ALT_B};
    s->song_length = 16;
    s->slot[15] = (struct dd_song_slot){3, 8};
    memcpy(s->name, "VERSE-2 ", 8);
    dd_seq_library_encode(a);
    CHECK(a[0] == 1);
    dd_chord_seq_defaults();
    CHECK(dd_seq_library_decode(a, DD_SEQ_LIBRARY_BODY) == 0);
    s = dd_chord_seq(4);
    CHECK(s->step[3][7].duration == 64 && s->step[3][7].key == 11 && s->step[3][7].mode == DD_CHROMATIC &&
          s->step[3][7].degree == 6 && s->step[3][7].type == DD_ALT_B);
    CHECK(s->song_length == 16 && s->slot[15].section == 3 && s->slot[15].repeats == 8 &&
          !memcmp(s->name, "VERSE-2 ", 8));
    dd_seq_library_encode(b);
    CHECK(!memcmp(a, b, DD_SEQ_LIBRARY_BODY));
    /* Sequence 4's entry starts at 1 + 3 x 208 = 625: the last step of D at
     * +163, song length at +168, slot 16 at +199. */
    static const struct { unsigned at; uint8_t v; } wrong[] = {
        {0, 2}, {625, 0x7f}, {625 + 163, 65}, {625 + 164, 12}, {625 + 165, 16}, {625 + 166, 7},
        {625 + 167, 8}, {625 + 168, 0}, {625 + 168, 17}, {625 + 199, 4}, {625 + 200, 0}, {625 + 200, 9}};
    for (unsigned i = 0; i < sizeof wrong / sizeof wrong[0]; ++i) {
        memcpy(b, a, DD_SEQ_LIBRARY_BODY);
        b[wrong[i].at] = wrong[i].v;
        CHECK(dd_seq_library_decode(b, DD_SEQ_LIBRARY_BODY) == -1);
    }
    CHECK(dd_seq_library_decode(a, DD_SEQ_LIBRARY_BODY - 1) == -1);
    CHECK(dd_chord_seq(4)->step[3][7].duration == 64); /* unchanged */
    /* Out-of-range values left in RAM are clamped on the way out. */
    s->step[0][0].duration = 200;
    s->step[0][0].key = 40;
    s->song_length = 0;
    s->slot[0].repeats = 0;
    s->name[0] = 0;
    dd_seq_library_encode(b);
    CHECK(dd_seq_library_decode(b, DD_SEQ_LIBRARY_BODY) == 0);
    s = dd_chord_seq(4);
    CHECK(s->step[0][0].duration == 64 && s->step[0][0].key == DD_KEEP && s->song_length == 1 &&
          s->slot[0].repeats == 1 && s->name[0] == ' ');
    dd_library_defaults();

    /* A song. A: I for a bar, IV7 for half a bar, a skipped step (its key
     * must not land), V in D minor for half a bar. B: ii for a bar, in the
     * key and mode A left. Song: A x2, B x1, then it loops. */
    s = dd_chord_seq(2);
    set_steps_empty(s);
    s->step[0][0] = (struct dd_chord_step){8, DD_KEEP, DD_KEEP, 0, DD_TRIAD};
    s->step[0][1] = (struct dd_chord_step){4, DD_KEEP, DD_KEEP, 3, DD_7TH};
    s->step[0][2] = (struct dd_chord_step){0, 5, DD_KEEP, 2, DD_TRIAD};
    s->step[0][3] = (struct dd_chord_step){4, 2, DD_MINOR, 4, DD_TRIAD};
    s->step[1][0] = (struct dd_chord_step){8, DD_KEEP, DD_KEEP, 1, DD_TRIAD};
    s->song_length = 2;
    s->slot[0] = (struct dd_song_slot){0, 2};
    s->slot[1] = (struct dd_song_slot){1, 1};
    dd_preset_p00(&p);
    p.armed_sequence = 2;
    dd_seq_init(&q, &p, 7);
    dd_song_arm(&q);
    CHECK(q.song.state == DD_SONG_ARMED);
    dd_seq_start(&q);
    CHECK(dd_seq_run_tick(&q, capture, NULL) == 1); /* tick 0: the first step lands */
    const struct dd_harmony_settings *now = &q.harmony.now;
    CHECK(q.song.state == DD_SONG_PLAYING && q.song.number == 2 && now->degree == 0 && now->key == 0 &&
          now->mode == DD_MAJOR);
    run_to(&q, 384);
    CHECK(now->degree == 0);
    run_to(&q, 385);
    CHECK(now->degree == 3 && now->type == DD_7TH && now->key == 0); /* on its tick, not at the bar */
    run_to(&q, 577);
    CHECK(now->degree == 4 && now->key == 2 && now->mode == DD_MINOR && now->type == DD_TRIAD);
    run_to(&q, 769);
    CHECK(now->degree == 0 && now->key == 2 && now->mode == DD_MINOR && q.song.slot == 0 && q.song.repeat == 1);
    run_to(&q, 1537);
    CHECK(now->degree == 1 && now->key == 2 && q.song.slot == 1);
    run_to(&q, 1921);
    CHECK(now->degree == 0 && q.song.slot == 0 && q.song.repeat == 0 && q.song.step == 0);
    CHECK(!dd_harmony_has_pending(&q.harmony));
    /* The preset keeps the harmony from before the song. */
    struct dd_harmony_settings home;
    dd_song_home(&q, &home);
    CHECK(home.key == 0 && home.mode == DD_MAJOR && home.degree == 0 && home.quantize == DD_Q_BAR);

    /* A degree key overrides the chord until the next step (Q5): it lands at
     * the Harmony Quantize point as usual. */
    dd_harmony_set_quantize(&q.harmony, DD_Q_4);
    run_to(&q, 1930);
    dd_harmony_request_degree(&q.harmony, 5);
    run_to(&q, 2016);
    CHECK(now->degree == 0);
    run_to(&q, 2017);
    CHECK(now->degree == 5);
    run_to(&q, 2305);
    CHECK(now->degree == 3);

    /* Disarming ends the song with the step; the chord stays. */
    dd_song_arm(&q);
    CHECK(q.song.state == DD_SONG_STOPPING);
    run_to(&q, 2497);
    CHECK(q.song.state == DD_SONG_OFF && now->degree == 3 && !q.song.has_home);
    /* Arming while running starts at the next bar. */
    dd_song_arm(&q);
    run_to(&q, 2688);
    CHECK(q.song.state == DD_SONG_ARMED && now->degree == 3);
    run_to(&q, 2689);
    CHECK(q.song.state == DD_SONG_PLAYING && now->degree == 0 && q.song.step_end == 2688 + 384);
    /* Disarm then re-arm: back to slot 1 at the next bar, cutting the step. */
    run_to(&q, 2700);
    dd_song_arm(&q);
    dd_song_arm(&q);
    CHECK(q.song.state == DD_SONG_ARMED);
    run_to(&q, 3073);
    CHECK(q.song.state == DD_SONG_PLAYING && q.song.slot == 0 && q.song.step == 0 && q.song.step_end == 3072 + 384);
    /* Another sequence picked while playing: it starts from the top at the
     * next bar. */
    run_to(&q, 3100);
    p.armed_sequence = 1;
    run_to(&q, 3457);
    CHECK(q.song.state == DD_SONG_PLAYING && q.song.number == 1 && now->degree == 0);
    run_to(&q, 3841);
    CHECK(now->degree == 5); /* sequence 1: I vi IV V */

    /* Transport stop: a playing song is armed again and restarts with PLAY. */
    dd_song_stop(&q);
    CHECK(q.song.state == DD_SONG_ARMED && q.song.has_home);
    dd_seq_start(&q);
    run_to(&q, 1);
    CHECK(q.song.state == DD_SONG_PLAYING && q.song.slot == 0 && q.song.step == 0 && now->degree == 0);
    /* A stopping song stops with the transport. */
    dd_song_arm(&q);
    dd_song_stop(&q);
    CHECK(q.song.state == DD_SONG_OFF);
    /* Loading a preset disarms. */
    dd_song_arm(&q);
    dd_seq_load(&q);
    CHECK(q.song.state == DD_SONG_OFF);
    /* No sequence (0), or a sequence with nothing to play: off at the bar. */
    p.armed_sequence = 0;
    dd_song_arm(&q);
    run_to(&q, q.tick + 1);
    CHECK(q.song.state == DD_SONG_OFF);
    p.armed_sequence = 2;
    set_steps_empty(s);
    unsigned degree = now->degree;
    dd_song_arm(&q);
    run_to(&q, (q.tick / 384 + 1) * 384 + 1);
    CHECK(q.song.state == DD_SONG_OFF && now->degree == degree);
    /* The bar follows BEATS/BAR: 3/4 starts on a multiple of 288. */
    dd_preset_p00(&p);
    p.beats_per_bar = 3;
    dd_seq_init(&q, &p, 7);
    dd_seq_start(&q);
    run_to(&q, 100);
    dd_song_arm(&q);
    run_to(&q, 288);
    CHECK(q.song.state == DD_SONG_ARMED);
    run_to(&q, 289);
    CHECK(q.song.state == DD_SONG_PLAYING && q.song.step_end == 288 + 384);
    dd_library_defaults();
}

/* ---- Phase 7: MIDI input (midiin.c) ---------------------------------------- */
static struct {
    uint8_t sent[64][3];
    unsigned sent_n, sent_count, transport, transport_on, program, programs, tempo, tempos;
    unsigned play[DD_TRACKS], play_on[DD_TRACKS], plays, resyncs, panics;
} mi;
static void mi_send(void *c, const uint8_t *m, unsigned n)
{
    (void)c;
    if (mi.sent_count < 64U) memcpy(mi.sent[mi.sent_count], m, n);
    mi.sent_n = n;
    ++mi.sent_count;
}
static void mi_transport(void *c, int on) { (void)c; ++mi.transport; mi.transport_on = (unsigned)on; }
static void mi_program(void *c, unsigned p) { (void)c; ++mi.programs; mi.program = p; }
static void mi_tempo(void *c, unsigned b) { (void)c; ++mi.tempos; mi.tempo = b; }
static void mi_play(void *c, unsigned t, int on) { (void)c; ++mi.plays; ++mi.play[t]; mi.play_on[t] = (unsigned)on; }
static void mi_resync(void *c) { (void)c; ++mi.resyncs; }
static void mi_panic(void *c) { (void)c; ++mi.panics; }
static const struct dd_midiin_host mi_host = {0, mi_send, mi_transport, mi_program, mi_tempo, mi_play, mi_resync, mi_panic};

static void mi_msg(struct dd_midiin *s, struct dd_seq *q, unsigned a, unsigned b, unsigned c)
{
    const uint8_t m[3] = {(uint8_t)a, (uint8_t)b, (uint8_t)c};
    dd_midiin_message(s, q, m, (a & 0xf0U) == 0xc0U || (a & 0xf0U) == 0xd0U ? 2U : 3U, 1, &mi_host);
}

static struct dd_harmony_settings hs(unsigned key, unsigned mode)
{
    struct dd_harmony_settings r = {(uint8_t)key, (uint8_t)mode, 0, DD_TRIAD, 0, DD_Q_OFF};
    return r;
}

static void test_midiin(void)
{
    static struct dd_preset p;
    static struct dd_seq q;
    static struct dd_midiin s;
    struct dd_harmony_settings set;
    dd_library_defaults();
    dd_preset_p00(&p);
    CHECK(p.control_channel == 15 && p.transpose_channel == 0xff && p.keyboard_mode == DD_KB_WHITE_BLACK &&
          p.program_change == 1 && !p.thru && !p.harmony_out);
    p.harmony.quantize = DD_Q_OFF; /* degrees land at once */
    dd_seq_init(&q, &p, 1);
    dd_midiin_reset(&s);
    memset(&mi, 0, sizeof mi);
    struct dd_harmony *h = &q.harmony;

    /* WHITE+BLACK: white keys are degrees in any octave, black keys types. */
    mi_msg(&s, &q, 0x9f, 64, 100); /* E4 */
    CHECK(h->now.degree == 2 && q.mod.midi[0] == 787);
    mi_msg(&s, &q, 0x8f, 64, 0);
    mi_msg(&s, &q, 0x9f, 35, 1);   /* B1 */
    CHECK(h->now.degree == 6 && q.mod.midi[0] == 7);
    mi_msg(&s, &q, 0x9f, 63, 90);  /* D#: 7TH, armed for the next degree */
    CHECK(h->next.type == DD_7TH && h->now.type == DD_TRIAD);
    mi_msg(&s, &q, 0x9f, 60, 90);  /* C */
    CHECK(h->now.degree == 0 && h->now.type == DD_7TH);
    static const uint8_t black[][2] = {{61, DD_TRIAD}, {66, DD_SUS4}, {68, DD_9TH}, {70, DD_ALT_A},
                                       {82, DD_ALT_B}, {58, DD_ALT_A}};
    for (unsigned i = 0; i < sizeof black / sizeof black[0]; ++i) {
        mi_msg(&s, &q, 0x9f, black[i][0], 80);
        CHECK(h->next.type == black[i][1]);
    }
    mi_msg(&s, &q, 0x9f, 62, 0);   /* velocity 0 is a note-off: nothing */
    CHECK(h->now.degree == 0);
    /* WHITE: black keys do nothing. */
    p.keyboard_mode = DD_KB_WHITE;
    mi_msg(&s, &q, 0x9f, 61, 80);
    CHECK(h->next.type == DD_ALT_A);
    mi_msg(&s, &q, 0x9f, 67, 80);
    CHECK(h->now.degree == 4);
    /* KEY: the key's own degrees (D Dorian: D E F G A B C); other notes do nothing. */
    set = hs(2, DD_DORIAN);
    dd_harmony_apply(h, &set);
    p.keyboard_mode = DD_KB_KEY;
    mi_msg(&s, &q, 0x9f, 67, 80);  /* G: IV */
    CHECK(h->now.degree == 3);
    mi_msg(&s, &q, 0x9f, 66, 80);  /* F#: not in the mode */
    CHECK(h->now.degree == 3);
    mi_msg(&s, &q, 0x9f, 48, 80);  /* C: VII */
    CHECK(h->now.degree == 6);
    mi_msg(&s, &q, 0x8f, 67, 0);
    mi_msg(&s, &q, 0x8f, 66, 0);
    mi_msg(&s, &q, 0x8f, 48, 0);
    /* KEY+: a second held key picks the type, as SEL + degree key does, and lands. */
    p.keyboard_mode = DD_KB_KEY_PLUS;
    mi_msg(&s, &q, 0x9f, 64, 80);  /* E: ii */
    CHECK(h->now.degree == 1 && s.held_count == 1);
    mi_msg(&s, &q, 0x9f, 71, 80);  /* + B: index 5 = 9TH */
    CHECK(h->now.degree == 1 && h->now.type == DD_9TH && s.held_count == 2);
    mi_msg(&s, &q, 0x9f, 74, 80);  /* + D: index 0 = TRIAD */
    CHECK(h->now.degree == 1 && h->now.type == DD_TRIAD);
    mi_msg(&s, &q, 0x9f, 72, 80);  /* + C: index 6 = ALT A */
    CHECK(h->now.type == DD_ALT_A);
    mi_msg(&s, &q, 0x8f, 64, 0);
    mi_msg(&s, &q, 0x8f, 71, 0);
    mi_msg(&s, &q, 0x8f, 74, 0);
    mi_msg(&s, &q, 0x9f, 72, 0);   /* note-on at velocity 0 releases too */
    CHECK(s.held_count == 0);
    mi_msg(&s, &q, 0x9f, 69, 80);  /* A alone: V */
    CHECK(h->now.degree == 4 && h->now.type == DD_ALT_A);
    mi_msg(&s, &q, 0x8f, 69, 0);
    /* Bar quantize: a degree waits for the quantize point. */
    dd_harmony_set_quantize(h, DD_Q_BAR);
    p.keyboard_mode = DD_KB_WHITE_BLACK;
    mi_msg(&s, &q, 0x9f, 60, 80);
    CHECK(h->now.degree == 4 && h->next.degree == 0 && dd_harmony_has_pending(h));
    CHECK(dd_harmony_quantize_tick(h, 384, 384) == 1 && h->now.degree == 0);
    dd_harmony_set_quantize(h, DD_Q_OFF);

    /* The MIDI mod sources. */
    mi_msg(&s, &q, 0xbf, 1, 127);
    CHECK(q.mod.midi[1] == 1000);
    mi_msg(&s, &q, 0xbf, 1, 0);
    CHECK(q.mod.midi[1] == 0);
    mi_msg(&s, &q, 0xef, 0x7f, 0x7f);
    CHECK(q.mod.midi[2] == 1000);
    mi_msg(&s, &q, 0xef, 0, 0);
    CHECK(q.mod.midi[2] == -1000);
    mi_msg(&s, &q, 0xef, 0, 0x40);
    CHECK(q.mod.midi[2] == 0);
    mi_msg(&s, &q, 0xdf, 64, 0);
    CHECK(q.mod.midi[3] == 503);
    mi_msg(&s, &q, 0xaf, 60, 127);
    CHECK(q.mod.midi[3] == 1000);
    dd_mod_tick(&q, 0);
    CHECK(q.mod.source[DD_SRC_VELOCITY] == q.mod.midi[0] && q.mod.source[DD_SRC_BEND] == 0 &&
          q.mod.source[DD_SRC_AFTERTOUCH] == 1000 && q.mod.source[DD_SRC_MODWHEEL] == 0);

    /* The CC map (Appendix F). */
    set = hs(0, DD_MAJOR);
    dd_harmony_apply(h, &set);
    mi_msg(&s, &q, 0xbf, 20, dd_cc_value(5, 12));
    mi_msg(&s, &q, 0xbf, 21, dd_cc_value(DD_MINOR, DD_MODES));
    mi_msg(&s, &q, 0xbf, 23, dd_cc_value(DD_SUS2, DD_TYPES));
    CHECK(h->next.key == 5 && h->next.mode == DD_MINOR && h->next.type == DD_SUS2 && h->now.key == 0);
    mi_msg(&s, &q, 0xbf, 22, dd_cc_value(3, 7));
    CHECK(h->now.key == 5 && h->now.mode == DD_MINOR && h->now.type == DD_SUS2 && h->now.degree == 3);
    mi_msg(&s, &q, 0xbf, 22, 127);
    CHECK(h->now.degree == 6);
    mi_msg(&s, &q, 0xbf, 22, 0);
    CHECK(h->now.degree == 0);
    mi_msg(&s, &q, 0xbf, 20, 127);
    mi_msg(&s, &q, 0xbf, 21, 127);
    mi_msg(&s, &q, 0xbf, 23, 127);
    CHECK(h->next.key == 11 && h->next.mode == DD_CHROMATIC && h->next.type == DD_ALT_B);
    mi_msg(&s, &q, 0xbf, 24, 64);
    CHECK(h->next.invert == 1);
    mi_msg(&s, &q, 0xbf, 24, 63);
    CHECK(h->next.invert == 0);
    for (unsigned i = 0; i < DD_QUANTIZES; ++i) {
        mi_msg(&s, &q, 0xbf, 25, dd_cc_value(i, DD_QUANTIZES));
        CHECK(h->now.quantize == i);
    }
    dd_harmony_set_quantize(h, DD_Q_OFF);
    mi_msg(&s, &q, 0xbf, 26, 0);
    CHECK(p.swing == 50);
    mi_msg(&s, &q, 0xbf, 26, 127);
    CHECK(p.swing == 75);
    mi_msg(&s, &q, 0xbf, 26, 64);
    CHECK(p.swing == 63);
    mi_msg(&s, &q, 0xbf, 27, 100);
    CHECK(p.swing_grid == 1);
    mi_msg(&s, &q, 0xbf, 27, 10);
    CHECK(p.swing_grid == 0);
    mi_msg(&s, &q, 0xbf, 28, 127);
    CHECK(mi.transport == 1 && mi.transport_on == 1);
    mi_msg(&s, &q, 0xbf, 28, 0);
    CHECK(mi.transport == 2 && mi.transport_on == 0);
    /* CC 29: 64-127 arms (or re-arms an ending song), 0-63 disarms; nothing toggles back. */
    mi_msg(&s, &q, 0xbf, 29, 127);
    CHECK(q.song.state == DD_SONG_ARMED);
    mi_msg(&s, &q, 0xbf, 29, 127);
    CHECK(q.song.state == DD_SONG_ARMED);
    mi_msg(&s, &q, 0xbf, 29, 0);
    CHECK(q.song.state == DD_SONG_OFF);
    mi_msg(&s, &q, 0xbf, 29, 0);
    CHECK(q.song.state == DD_SONG_OFF);
    mi_msg(&s, &q, 0xbf, 30, 0);
    CHECK(mi.resyncs == 1);
    mi_msg(&s, &q, 0xbf, 31, 0);
    CHECK(q.mod_all == 0);
    mi_msg(&s, &q, 0xbf, 31, 127);
    CHECK(q.mod_all == 1);
    mi_msg(&s, &q, 0xbf, 85, 127);
    mi_msg(&s, &q, 0xbf, 86, 0);
    mi_msg(&s, &q, 0xbf, 87, 127);
    mi_msg(&s, &q, 0xbf, 88, 64);
    CHECK(p.noise_x == DD_NOISE_X_MAX && p.noise_zoom == 0 && p.noise_ruff == 100 && p.noise_persistence == 50);
    mi_msg(&s, &q, 0xbf, 102, 127);
    mi_msg(&s, &q, 0xbf, 117, 0);
    CHECK(mi.plays == 2 && mi.play[0] == 1 && mi.play_on[0] == 1 && mi.play[15] == 1 && mi.play_on[15] == 0);
    mi_msg(&s, &q, 0xbf, 118, 64);
    CHECK(mi.plays == 18 && mi.play[7] == 1 && mi.play_on[7] == 1 && mi.play_on[15] == 1);
    mi_msg(&s, &q, 0xbf, 119, 126);
    CHECK(mi.panics == 0);
    mi_msg(&s, &q, 0xbf, 119, 127);
    CHECK(mi.panics == 1);
    /* Tempo: 14-bit, applied when the LSB arrives; out of range is ignored. */
    mi_msg(&s, &q, 0xbf, 46, 48);
    CHECK(mi.tempos == 0);
    mi_msg(&s, &q, 0xbf, 14, 1200 >> 7);
    CHECK(mi.tempos == 0);
    mi_msg(&s, &q, 0xbf, 46, 1200 & 127);
    CHECK(mi.tempos == 1 && mi.tempo == 1200);
    mi_msg(&s, &q, 0xbf, 14, 3001 >> 7);
    mi_msg(&s, &q, 0xbf, 46, 3001 & 127);
    mi_msg(&s, &q, 0xbf, 14, 0);
    mi_msg(&s, &q, 0xbf, 46, 99);
    CHECK(mi.tempos == 1);
    mi_msg(&s, &q, 0xbf, 14, 0);
    mi_msg(&s, &q, 0xbf, 46, 100);
    CHECK(mi.tempos == 2 && mi.tempo == 100);
    /* Program Change: 0..16, when allowed. */
    mi_msg(&s, &q, 0xcf, 3, 0);
    mi_msg(&s, &q, 0xcf, 0, 0);
    CHECK(mi.programs == 2 && mi.program == 0);
    mi_msg(&s, &q, 0xcf, 17, 0);
    p.program_change = 0;
    mi_msg(&s, &q, 0xcf, 5, 0);
    CHECK(mi.programs == 2);
    /* Other channels: thru when on and allowed from that input; control OFF. */
    unsigned degree = h->now.degree;
    mi_msg(&s, &q, 0x90, 64, 100);
    CHECK(mi.sent_count == 0 && h->now.degree == degree);
    p.thru = 1;
    mi_msg(&s, &q, 0x90, 64, 100);
    CHECK(mi.sent_count == 1 && mi.sent[0][0] == 0x90 && mi.sent[0][1] == 64 && mi.sent[0][2] == 100);
    const uint8_t pc[2] = {0xc3, 9};
    dd_midiin_message(&s, &q, pc, 2, 0, &mi_host);
    CHECK(mi.sent_count == 1);
    dd_midiin_message(&s, &q, pc, 2, 1, &mi_host);
    CHECK(mi.sent_count == 2 && mi.sent_n == 2 && mi.sent[1][1] == 9);
    mi_msg(&s, &q, 0x9f, 60, 100); /* the control channel never passes */
    CHECK(mi.sent_count == 2);
    p.control_channel = 0xff;
    mi_msg(&s, &q, 0x9f, 64, 100); /* control OFF: channel 16 is thru */
    CHECK(mi.sent_count == 3 && h->now.degree == degree);
    p.control_channel = 15;
    p.thru = 0;
    const uint8_t clock[1] = {0xf8};
    dd_midiin_message(&s, &q, clock, 1, 1, &mi_host);
    CHECK(mi.sent_count == 3);

    /* The transpose channel: C major into the key and mode. */
    p.transpose_channel = 0;
    set = hs(0, DD_MAJOR);
    dd_harmony_apply(h, &set);
    unsigned same = 0;
    for (unsigned n = 0; n < 128U; ++n) same += dd_transpose_note(h, n) == (int)n;
    CHECK(same == 128);
    set = hs(2, DD_DORIAN);
    dd_harmony_apply(h, &set);
    CHECK(dd_transpose_note(h, 60) == 62 && dd_transpose_note(h, 64) == 65 && dd_transpose_note(h, 59) == 60 &&
          dd_transpose_note(h, 61) == 63 && dd_transpose_note(h, 72) == 74);
    set = hs(9, DD_MINOR);
    dd_harmony_apply(h, &set);
    CHECK(dd_transpose_note(h, 60) == 57 && dd_transpose_note(h, 62) == 59 && dd_transpose_note(h, 64) == 60 &&
          dd_transpose_note(h, 71) == 67 && dd_transpose_note(h, 0) == -1);
    set = hs(0, DD_MAJOR_PENTATONIC);
    dd_harmony_apply(h, &set);
    CHECK(dd_transpose_note(h, 60) == 60 && dd_transpose_note(h, 65) == 67 && dd_transpose_note(h, 67) == 69 && dd_transpose_note(h, 69) == 72 &&
          dd_transpose_note(h, 71) == 74 && dd_transpose_note(h, 127) == -1);
    set = hs(7, DD_MAJOR);
    dd_harmony_apply(h, &set);
    CHECK(dd_transpose_note(h, 60) == 55 && dd_transpose_note(h, 65) == 60 && dd_transpose_note(h, 71) == 66);
    mi.sent_count = 0;
    mi_msg(&s, &q, 0x90, 65, 99);  /* F -> C (key G moves -5) */
    CHECK(mi.sent_count == 1 && mi.sent[0][0] == 0x90 && mi.sent[0][1] == 60 && mi.sent[0][2] == 99);
    set = hs(0, DD_MAJOR);
    dd_harmony_apply(h, &set);
    mi_msg(&s, &q, 0x80, 65, 40);  /* the key changed: the note-off still names the note sent */
    CHECK(mi.sent_count == 2 && mi.sent[1][0] == 0x80 && mi.sent[1][1] == 60 && mi.sent[1][2] == 40);
    mi_msg(&s, &q, 0x80, 65, 40);  /* nothing held: nothing sent */
    CHECK(mi.sent_count == 2);
    mi_msg(&s, &q, 0x90, 64, 90);
    mi_msg(&s, &q, 0x90, 64, 91);  /* struck again: the old one ends first */
    CHECK(mi.sent_count == 5 && mi.sent[3][0] == 0x80 && mi.sent[3][1] == 64 && mi.sent[4][2] == 91);
    mi_msg(&s, &q, 0x90, 64, 0);   /* note-on, velocity 0: the note-off */
    CHECK(mi.sent_count == 6 && mi.sent[5][0] == 0x90 && mi.sent[5][1] == 64 && mi.sent[5][2] == 0);
    mi_msg(&s, &q, 0xb0, 7, 100);  /* anything else passes as it is */
    CHECK(mi.sent_count == 7 && mi.sent[6][0] == 0xb0 && mi.sent[6][1] == 7);

    /* Harmony out: what changed, the degree always last; a second Doodler
     * reading the CCs ends up with the same harmony. */
    struct dd_harmony_settings last, now = {4, DD_LYDIAN, 2, DD_9TH, 0, DD_Q_OFF};
    int have = 0;
    uint8_t cc[4][3];
    CHECK(dd_harmony_out(&now, &last, &have, 15, cc) == 4 && cc[0][0] == 0xbf && cc[0][1] == 20 &&
          cc[1][1] == 21 && cc[2][1] == 23 && cc[3][1] == 22 && have);
    CHECK(dd_harmony_out(&now, &last, &have, 15, cc) == 0);
    now.degree = 5;
    CHECK(dd_harmony_out(&now, &last, &have, 15, cc) == 1 && cc[0][1] == 22 && cc[0][2] == dd_cc_value(5, 7));
    now.key = 7;
    CHECK(dd_harmony_out(&now, &last, &have, 15, cc) == 2 && cc[0][1] == 20 && cc[1][1] == 22);
    now.invert = 1; /* not sent */
    CHECK(dd_harmony_out(&now, &last, &have, 15, cc) == 0);
    CHECK(dd_harmony_out(&now, &last, &have, 0xff, cc) == 0 && !have);
    static struct dd_preset p2;
    static struct dd_seq q2;
    static struct dd_midiin s2;
    dd_preset_p00(&p2);
    p2.harmony.quantize = DD_Q_OFF;
    p2.control_channel = 4;
    dd_seq_init(&q2, &p2, 1);
    dd_midiin_reset(&s2);
    have = 0;
    unsigned agree = 0, tries = 0;
    for (unsigned key = 0; key < 12U; ++key)
        for (unsigned mode = 0; mode < DD_MODES; mode += 3U)
            for (unsigned type = 0; type < DD_TYPES; ++type)
                for (unsigned d = 0; d < 7U; d += 2U) {
                    now.key = (uint8_t)key;
                    now.mode = (uint8_t)mode;
                    now.degree = (uint8_t)d;
                    now.type = (uint8_t)type;
                    unsigned k = dd_harmony_out(&now, &last, &have, 4, cc);
                    for (unsigned i = 0; i < k; ++i) dd_midiin_message(&s2, &q2, cc[i], 3, 0, &mi_host);
                    const struct dd_harmony_settings *r = &q2.harmony.now;
                    agree += r->key == key && r->mode == mode && r->type == type && r->degree == d;
                    ++tries;
                }
    CHECK(agree == tries);
}

int main(int argc, char **argv)
{
    test_harmony();
    test_factory();
    test_variations();
    test_motif();
    test_seq();
    test_pad_voicing();
    test_pad_engine();
    test_drone();
    test_pipeline(argc > 1 ? argv[1] : NULL);
    test_preset_body();
    test_library();
    test_storage();
    test_sysex();
    test_queue();
    test_router();
    test_lfo();
    test_noise_and_swing();
    test_motif_phase5();
    test_mod_matrix();
    test_router_restrike();
    test_chordseq();
    test_midiin();
    printf("core_test: %d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
