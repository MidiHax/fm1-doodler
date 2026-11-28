/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * Doodler core: the musical model, with no SDK or hardware calls.
 *
 * Everything declared here is plain C99, so it builds both for the FM-1 and
 * on a PC for tools/host_tests. Time inside the core is in sequencer ticks
 * (96 per quarter note); the firmware's transport turns ticks into real time.
 * Design references (§) are to analysis/design.md. */
#ifndef DD_CORE_H
#define DD_CORE_H
#include <stddef.h>
#include <stdint.h>

#define DD_TRACKS 16U          /* design §11.2 / Q1: the one track-count constant */
#define DD_PPQN 96U            /* sequencer ticks per quarter note (§8.2) */
#define DD_CLOCK_DIVIDE 4U     /* MIDI clock: one F8 every 4 ticks (24 PPQN) */

/* ---- Harmony (harmony.c, §4.1) ------------------------------------------- */
enum dd_mode {
    DD_MAJOR, DD_DORIAN, DD_PHRYGIAN, DD_LYDIAN, DD_MIXOLYDIAN, DD_MINOR, DD_LOCRIAN,
    DD_HARMONIC_MINOR, DD_MELODIC_MINOR, DD_HUNGARIAN_MINOR, DD_MAJOR_PENTATONIC,
    DD_MINOR_PENTATONIC, DD_BLUES, DD_WHOLE_TONE, DD_DIMINISHED, DD_CHROMATIC, DD_MODES
};
enum dd_chord_type { DD_TRIAD, DD_7TH, DD_SUS2, DD_SUS4, DD_6TH, DD_9TH, DD_ALT_A, DD_ALT_B, DD_TYPES };
enum dd_quantize { DD_Q_OFF, DD_Q_16, DD_Q_8, DD_Q_4, DD_Q_BAR, DD_QUANTIZES };
extern const char *const dd_mode_names[DD_MODES];
extern const char *const dd_type_names[DD_TYPES];
extern const char *const dd_quantize_names[DD_QUANTIZES];
extern const char *const dd_degree_names[7];   /* I .. VII */

/* Music symbols in the display font (screen.c), as string pieces. Sharp is
 * the ordinary '#' glyph, which is already drawn as a sharp. */
#define DD_FLAT "\x01"     /* flat */
#define DD_DIM "\x02"      /* degree sign: diminished */
#define DD_HALFDIM "\x03"  /* slashed o: half-diminished */
#define DD_DELTA "\x04"    /* triangle: major seventh (jazz shorthand) */
#define DD_SHARP "#"

struct dd_harmony_settings {
    uint8_t key;      /* 0..11, C = 0 */
    uint8_t mode;     /* enum dd_mode */
    uint8_t degree;   /* 0..6 = I..VII */
    uint8_t type;     /* enum dd_chord_type */
    uint8_t invert;   /* 0/1, used by PAD voicing (Appendix B) */
    uint8_t quantize; /* enum dd_quantize, Harmony Quantize */
};

#define DD_MAX_CHORD 5U
/* Modulation offsets for the harmony (§7.2): key, mode, degree, type. */
enum { DD_HMOD_KEY, DD_HMOD_MODE, DD_HMOD_DEGREE, DD_HMOD_TYPE, DD_HMODS };
struct dd_harmony {
    struct dd_harmony_settings now;     /* in effect: base plus modulation */
    struct dd_harmony_settings base;    /* in effect, as set (no modulation) */
    /* Pending changes (§4.1): key, mode and type wait for the next degree
     * change; a degree change waits for the next quantize point. */
    struct dd_harmony_settings next;
    uint8_t degree_pending;
    int8_t mod[DD_HMODS], mod_now[DD_HMODS]; /* wanted, and in effect */
    /* Derived from `now`. */
    uint8_t scale_size;                 /* notes per octave in the mode */
    uint8_t scale[12];                  /* semitones above the key */
    uint8_t chord_size;
    uint8_t chord[DD_MAX_CHORD];        /* semitones above the key, ascending, may pass 12 */
    uint8_t chord_type;                 /* resolved type (ALT A/B looked up) */
    uint8_t chord_root;                 /* pitch class 0..11 */
    uint16_t chord_pcs, scale_pcs;      /* bit per pitch class */
    uint8_t chord_pool[128], scale_pool[128]; /* MIDI notes, ascending */
    uint8_t chord_pool_size, scale_pool_size;
    uint16_t serial;                    /* changes whenever `now` is applied */
};
void dd_harmony_init(struct dd_harmony *h, const struct dd_harmony_settings *s);
/* Apply settings now (preset load, quantize OFF). */
void dd_harmony_apply(struct dd_harmony *h, const struct dd_harmony_settings *s);
/* Requests from keys, pages or MIDI. Key, mode, type and invert are armed
 * for the next degree change; a degree is applied at the next quantize point
 * (dd_harmony_quantize_tick), or at once with quantize OFF. Pressing the
 * current degree again also counts as a change, so armed settings land. */
void dd_harmony_request_degree(struct dd_harmony *h, unsigned degree);
void dd_harmony_request_key(struct dd_harmony *h, unsigned key);
void dd_harmony_request_mode(struct dd_harmony *h, unsigned mode);
void dd_harmony_request_type(struct dd_harmony *h, unsigned type);
void dd_harmony_request_invert(struct dd_harmony *h, unsigned on);
void dd_harmony_set_quantize(struct dd_harmony *h, unsigned quantize);
/* At sequencer tick `tick` (from START) with `bar_ticks` per bar: apply a
 * pending degree change if this tick is a quantize point. Returns 1 if the
 * chord changed. */
int dd_harmony_quantize_tick(struct dd_harmony *h, uint32_t tick, uint32_t bar_ticks);
/* Anything armed or pending that hasn't taken effect yet (shown in amber).
 * Modulation is not counted. */
int dd_harmony_has_pending(const struct dd_harmony *h);
/* Modulation offsets (key, mode, degree, type), added to the settings and
 * clamped to their ranges. A change lands at the next quantize point, like
 * a degree change (at once with quantize OFF). */
void dd_harmony_modulate(struct dd_harmony *h, const int8_t offset[DD_HMODS]);
/* Drop every modulation offset at once (transport stop, preset load). */
void dd_harmony_unmodulate(struct dd_harmony *h);
/* Spelling: a key's notes use flats when its parent major scale (the major
 * scale sharing its key signature) is F, Bb, Eb, Ab or Db; otherwise sharps.
 * So D minor shows Bb, E major shows G#, and D Dorian shows C, not B#. */
int dd_spell_flats(const struct dd_harmony_settings *s);
const char *dd_note_name(unsigned pitch_class, int flats); /* "C", "D#" or "Eb" (with DD_FLAT) */
const char *dd_key_name(const struct dd_harmony_settings *s);
/* Chord name in plain lead-sheet spelling: "C", "Dm", "B°", "Cmaj7",
 * "Dm7", "Bm7b5", "G#°7", "AmM7", "Gsus4", "F6", "Am9", "Em7b9", "C+maj7"
 * (b, ° from DD_FLAT, DD_DIM). At most 11 characters plus the terminator. */
#define DD_CHORD_NAME 12U
void dd_chord_name(const struct dd_harmony *h, char out[DD_CHORD_NAME]);
/* Roman numeral for the chord: upper case for major, lower for minor, with
 * ° (diminished), ø (half-diminished seventh) or + (augmented): "I", "ii",
 * "vii°", "viiø", "III+". At most 4 characters plus the terminator. */
#define DD_DEGREE_NAME 6U
void dd_degree_name(const struct dd_harmony *h, char out[DD_DEGREE_NAME]);
/* Resolved chord type for a type setting and degree (ALT A/B, Appendix A). */
unsigned dd_resolve_type(unsigned type, unsigned degree);

/* ---- Patterns and rhythms (factory.c, Appendix G) ------------------------- */
enum dd_pool { DD_POOL_CHORD, DD_POOL_SCALE, DD_POOL_CHROMATIC, DD_POOLS };
extern const char *const dd_pool_names[DD_POOLS];
#define DD_PATTERN_STEPS 16U
#define DD_RHYTHM_BEATS 32U
#define DD_FACTORY_PATTERNS 24U
#define DD_FACTORY_RHYTHMS 24U
#define DD_PATTERN_NZ 0U          /* pattern number 0 = Perlin noise (§5.4.2) */
struct dd_pattern {
    char name[9];
    uint8_t pool;                 /* enum dd_pool */
    uint8_t length;               /* 1..16 */
    uint8_t value[DD_PATTERN_STEPS]; /* 1-based pool positions */
};
#define DD_REST 0U
#define DD_TIE 0x80U
enum dd_rhythm_type { DD_RHYTHM_NORMAL, DD_RHYTHM_EUCLID };
struct dd_rhythm {
    char name[10];
    uint8_t type;                 /* enum dd_rhythm_type */
    uint8_t length;               /* 1..32 */
    uint8_t hits, rotate, velocity; /* EUCLID only */
    uint8_t beat[DD_RHYTHM_BEATS];  /* NORMAL: 0 rest, 1..127 velocity, 0x80 tie */
};
/* Number 1..24 (factory) or 25..64 (user library); NULL otherwise. */
const struct dd_pattern *dd_pattern(unsigned number);
const struct dd_rhythm *dd_rhythm(unsigned number);
/* The beats a rhythm plays (Euclidean ones expanded, Bjorklund spacing). */
void dd_rhythm_beats(const struct dd_rhythm *r, uint8_t beat[DD_RHYTHM_BEATS]);

/* ---- Tracks and presets (§5) ---------------------------------------------- */
enum dd_engine { DD_PAD, DD_DRONE, DD_MOTIF, DD_ENGINES };
extern const char *const dd_engine_short[DD_ENGINES]; /* "PAD", "DRN", "MOT" */
enum dd_variation { DD_FWD, DD_BWD, DD_PINGPONG, DD_PINGPONG_PLUS, DD_ODD_EVEN, DD_RANDOM, DD_WALK, DD_VARIATIONS };
extern const char *const dd_variation_names[DD_VARIATIONS];
enum dd_divide { DD_DIV_1, DD_DIV_2, DD_DIV_4, DD_DIV_8, DD_DIV_16, DD_DIV_32,
                 DD_DIV_4T, DD_DIV_8T, DD_DIV_16T, DD_DIVIDES };
extern const char *const dd_divide_names[DD_DIVIDES];
extern const uint16_t dd_divide_ticks[DD_DIVIDES];
/* RHYTHM, HUMAN, FIXED, then the 8 accent masks of Appendix D. */
enum dd_accent { DD_ACCENT_RHYTHM, DD_ACCENT_HUMAN, DD_ACCENT_FIXED, DD_ACCENT_MASK1, DD_ACCENTS = DD_ACCENT_MASK1 + 8 };
extern const char *const dd_accent_names[DD_ACCENTS];
/* Appendix D: is eighth `e` of the bar (from 0) high in mask m (0..7)? */
int dd_accent_high(unsigned mask, unsigned e);
/* Velocity with humanize (0..100 %): up to +-amount/2 % of it, 1..127. */
unsigned dd_humanize(unsigned velocity, unsigned amount, uint32_t *rng);
#define DD_GATE_LEGATO 0U
#define DD_PORT_USB 1U
#define DD_PORT_BLE 2U

/* PAD (§5.2, Appendix B). */
enum dd_spread { DD_SPREAD_CLOSE, DD_SPREAD_OPEN, DD_SPREAD_ROOT_CLOSE, DD_SPREAD_ROOT_5THS,
                 DD_SPREAD_ROOT_37, DD_SPREAD_SPARSE, DD_SPREADS };
enum dd_strum { DD_STRUM_OFF, DD_STRUM_32, DD_STRUM_16, DD_STRUM_8T, DD_STRUM_8, DD_STRUM_4T,
                DD_STRUM_4, DD_STRUMS };
enum dd_pad_quantize { DD_PQ_OFF, DD_PQ_8, DD_PQ_4, DD_PQ_BAR, DD_PAD_QUANTIZES };
enum dd_retrigger { DD_RETRIG_OFF, DD_RETRIG_4, DD_RETRIG_2, DD_RETRIG_BAR, DD_RETRIGGERS };
extern const char *const dd_spread_names[DD_SPREADS];
extern const char *const dd_strum_names[DD_STRUMS];
extern const uint8_t dd_strum_ticks[DD_STRUMS];
extern const char *const dd_pad_quantize_names[DD_PAD_QUANTIZES];
extern const char *const dd_retrigger_names[DD_RETRIGGERS];
#define DD_PAD_NOTES 24U
struct dd_pad {
    uint8_t position;     /* 0..100: centre note 24 + 0.84 x position */
    uint8_t range;        /* 1..24 notes */
    uint8_t spread;       /* enum dd_spread */
    uint8_t strum;        /* enum dd_strum: note-ons spread over this, low to high */
    uint8_t quantize;     /* enum dd_pad_quantize: when a new voicing starts */
    uint8_t retrigger;    /* enum dd_retrigger */
};
/* DRONE (§5.3, Appendix C). */
enum dd_drone_notes { DD_DRONE_R, DD_DRONE_R8, DD_DRONE_R5, DD_DRONE_R58, DD_DRONE_NOTES };
enum dd_follow { DD_FOLLOW_KEY, DD_FOLLOW_CHORD, DD_FOLLOWS };
enum dd_cadence { DD_CAD_HOLD, DD_CAD_1, DD_CAD_1_2, DD_CAD_1_3, DD_CAD_2_4, DD_CAD_1_4, DD_CAD_1OF3,
                  DD_CAD_1OF5, DD_CAD_OFF, DD_CAD_4AND, DD_CAD_1_2AND, DD_CADENCES };
extern const char *const dd_drone_notes_names[DD_DRONE_NOTES];
extern const char *const dd_follow_names[DD_FOLLOWS];
extern const char *const dd_cadence_names[DD_CADENCES];
struct dd_drone {
    uint8_t octave;       /* 0..6 */
    uint8_t notes;        /* enum dd_drone_notes */
    uint8_t follow;       /* enum dd_follow */
    uint8_t cadence;      /* enum dd_cadence */
    uint8_t gate;         /* 5..100 % of the time to the next hit */
};
struct dd_motif {
    uint8_t pattern;      /* 0 = NZ, 1..64 */
    uint8_t pool;         /* NZ only; otherwise the pattern's own pool */
    uint8_t octave;       /* 0..6 */
    uint8_t step;         /* extra steps up the pool from the octave's start */
    uint8_t pattern_len;  /* 1..16 */
    uint8_t variation;    /* enum dd_variation */
    uint8_t rhythm;       /* 1..64 */
    uint8_t rhythm_len;   /* 1..32 */
    uint8_t divide;       /* enum dd_divide */
    uint8_t gate;         /* 0 = LEGATO, else 5..100 % */
    uint8_t accent;       /* enum dd_accent */
    uint8_t vel_low;      /* % of velocity, accent masks */
    uint8_t offset;       /* sixteenths, 0..15 */
    uint8_t probability;  /* 0..100 % */
    uint8_t lane;         /* NZ lane 0..100 */
};
struct dd_track {
    uint8_t engine;       /* enum dd_engine */
    uint8_t play;         /* playing (or armed while the transport is stopped) */
    uint8_t mute;         /* not stored (§9.2) */
    uint8_t mod, swing;
    uint8_t ports;        /* DD_PORT_* mask */
    uint8_t channel;      /* 0..15 */
    uint8_t out_mode;     /* 0 = SINGLE, the only mode in v1 (Q2) */
    uint8_t velocity;     /* 1..127 */
    uint8_t humanize;     /* 0..100 % */
    int8_t transpose;     /* -24..+24 */
    uint8_t range_lo, range_hi;
    char name[7];
    struct dd_pad pad;
    struct dd_drone drone;
    struct dd_motif motif;
};
#define DD_PRESET_NAME 12U
#define DD_TRACK_NAME 6U

/* ---- Modulation settings (§7, H.1) ----------------------------------------- */
#define DD_MOD_SLOTS 16U
#define DD_LFOS 4U
enum dd_lfo_shape { DD_LFO_SINE, DD_LFO_TRI, DD_LFO_RAMP_UP, DD_LFO_RAMP_DOWN, DD_LFO_SQUARE, DD_LFO_PULSE,
                    DD_LFO_SH, DD_LFO_SMOOTH, DD_LFO_PATTERN, DD_LFO_SHAPES };
extern const char *const dd_lfo_shape_names[DD_LFO_SHAPES];
#define DD_LFO_SYNC_RATES 16U
extern const uint16_t dd_lfo_sync_ticks[DD_LFO_SYNC_RATES]; /* 1/4 beat .. 64 beats */
extern const char *const dd_lfo_sync_names[DD_LFO_SYNC_RATES];
#define DD_LFO_FREE_MIN 2U   /* 0.2 s, in 0.1 s steps */
#define DD_LFO_FREE_MAX 400U /* 40 s */
struct dd_lfo {
    uint8_t shape;        /* enum dd_lfo_shape */
    uint8_t sync;         /* 0 = free (rate in 0.1 s), 1 = synced (rate indexes dd_lfo_sync_ticks) */
    uint16_t rate;
    uint8_t probability;  /* 1..100 %: chance that a cycle runs; a skipped one holds the last value */
    uint8_t reset;        /* 0 = FREE, 1 = on START */
    uint8_t pattern;      /* 1..64, for PATTERN */
};
/* Sources: LFO 1-4, MOD 1-4 (Appendix E), then the MIDI sources (Phase 7). */
enum dd_mod_source { DD_SRC_LFO1, DD_SRC_MOD1 = DD_SRC_LFO1 + 4, DD_SRC_VELOCITY = DD_SRC_MOD1 + 4,
                     DD_SRC_MODWHEEL, DD_SRC_BEND, DD_SRC_AFTERTOUCH, DD_SOURCES };
extern const char *const dd_source_names[DD_SOURCES]; /* 4 characters */
/* Destinations: global ones, then per track, then CC (cc number in the slot). */
enum dd_mod_dest {
    DD_DST_KEY, DD_DST_MODE, DD_DST_DEGREE, DD_DST_TYPE, DD_DST_NOISE_X, DD_DST_NOISE_ZOOM, DD_DST_NOISE_RUFF,
    DD_DST_POSITION, DD_DST_RANGE, DD_DST_SPREAD, DD_DST_STRUM, DD_DST_VELOCITY, DD_DST_PLAY, DD_DST_PATTERN,
    DD_DST_PATTERN_LEN, DD_DST_VARIATION, DD_DST_RHYTHM, DD_DST_DIVIDE, DD_DST_GATE, DD_DST_ACCENT,
    DD_DST_PROBABILITY, DD_DST_OFFSET, DD_DST_LANE, DD_DST_DRONE_NOTES, DD_DST_CADENCE, DD_DST_CC, DD_DESTS
};
#define DD_DST_FIRST_TRACK DD_DST_POSITION
#define DD_TRACK_DESTS (DD_DST_CC - DD_DST_FIRST_TRACK)
extern const char *const dd_dest_names[DD_DESTS];   /* 4 characters */
#define DD_MOD_ALL_TRACKS 0x7fU
#define DD_MOD_CC_MAX 119U
struct dd_mod_slot {
    uint8_t source, dest;
    uint8_t amount;       /* 0..100 % */
    uint8_t track;        /* 0..15, or DD_MOD_ALL_TRACKS (not for CC) */
    uint8_t on;
    uint8_t cc;           /* 0..119, for DD_DST_CC */
};
struct dd_preset;
/* Bipolar sources swing either side of the base value: an LFO set to SINE,
 * MOD 2 (SWELL) and pitch bend. */
int dd_source_bipolar(const struct dd_preset *p, unsigned source);
/* Defaults: LFO n and an off slot n aimed at track n. */
void dd_lfo_default(struct dd_lfo *l, unsigned n);
void dd_mod_slot_default(struct dd_mod_slot *s, unsigned n);
struct dd_preset {
    char name[DD_PRESET_NAME + 1U];  /* A-Z 0-9 - and space, padded */
    struct dd_harmony_settings harmony;
    uint16_t bpm10;
    uint8_t beats_per_bar;           /* 1..16 (H.1 clock byte 30) */
    /* Settings for later phases, stored now so presets keep them (H.1). */
    uint8_t swing, swing_grid;       /* 50..75 %, 0 = 1/16, 1 = 1/8 */
    uint8_t clock_source, follow_ticks, clock_out_ports, transport_out_ports;
    uint8_t control_channel, transpose_channel; /* 0..15, or 0xff = OFF */
    uint8_t keyboard_mode, program_change, thru, harmony_out;
    uint16_t noise_x;                /* 0..DD_NOISE_X_MAX */
    uint8_t noise_zoom, noise_ruff, noise_persistence; /* 0..100 */
    uint8_t armed_sequence;          /* 0..8 */
    struct dd_mod_slot mod[DD_MOD_SLOTS];
    struct dd_lfo lfo[DD_LFOS];
    struct dd_track track[DD_TRACKS];
};
/* P00, the built-in preset (§5.5, Appendix G.3). */
void dd_preset_p00(struct dd_preset *p);

/* ---- User libraries (library.c, H.3) ---------------------------------------- */
/* Patterns and rhythms 25..64 live in RAM, start as simple defaults and are
 * replaced from Flash at boot. dd_pattern()/dd_rhythm() return them. */
#define DD_USER_FIRST 25U
#define DD_USER_ITEMS 40U
#define DD_LIBRARY_LAST (DD_USER_FIRST + DD_USER_ITEMS - 1U) /* 64 */
#define DD_PATTERN_ENTRY 18U
#define DD_RHYTHM_ENTRY 34U
#define DD_PATTERN_LIBRARY_BODY (1U + DD_USER_ITEMS * DD_PATTERN_ENTRY) /* 721 */
#define DD_RHYTHM_LIBRARY_BODY (1U + DD_USER_ITEMS * DD_RHYTHM_ENTRY)   /* 1361 */
extern struct dd_pattern dd_user_patterns[DD_USER_ITEMS];
extern struct dd_rhythm dd_user_rhythms[DD_USER_ITEMS];
void dd_library_defaults(void);
void dd_pattern_default(unsigned number, struct dd_pattern *p);
void dd_rhythm_default(unsigned number, struct dd_rhythm *r);
/* Writable entry for a user number (25..64), or NULL. */
struct dd_pattern *dd_user_pattern(unsigned number);
struct dd_rhythm *dd_user_rhythm(unsigned number);
void dd_pattern_library_encode(uint8_t out[DD_PATTERN_LIBRARY_BODY]);
void dd_rhythm_library_encode(uint8_t out[DD_RHYTHM_LIBRARY_BODY]);
/* Check the whole body, then replace the library: 0, or -1 (unchanged). */
int dd_pattern_library_decode(const uint8_t *body, unsigned n);
int dd_rhythm_library_decode(const uint8_t *body, unsigned n);

/* ---- Chord sequences (chordseq.c, §4.2, H.3) ---------------------------------- */
/* Sequences 1..8, each with sections A-D of up to 8 steps and a song of up
 * to 16 slots. A preset names the one it plays (0 = none). */
#define DD_SEQS 8U
#define DD_SECTIONS 4U
#define DD_SECTION_STEPS 8U
#define DD_SONG_SLOTS 16U
#define DD_STEP_EIGHTHS_MAX 64U       /* a step's duration, in 1/8 notes */
#define DD_REPEATS_MAX 8U
#define DD_KEEP 0x7fU                 /* step key or mode: keep the current one */
#define DD_SEQ_NAME 8U
#define DD_SEQ_ENTRY 208U
#define DD_SEQ_LIBRARY_BODY (1U + DD_SEQS * DD_SEQ_ENTRY) /* 1665 */
struct dd_chord_step {
    uint8_t duration;     /* 1/8 notes, 0..64; 0 = skipped */
    uint8_t key, mode;    /* 0..11 / enum dd_mode, or DD_KEEP */
    uint8_t degree;       /* 0..6 */
    uint8_t type;         /* enum dd_chord_type */
};
struct dd_song_slot {
    uint8_t section;      /* 0..3 = A..D */
    uint8_t repeats;      /* 1..8 */
};
struct dd_chord_seq {
    char name[DD_SEQ_NAME + 1U];  /* A-Z 0-9 - and space, padded */
    struct dd_chord_step step[DD_SECTIONS][DD_SECTION_STEPS];
    uint8_t song_length;          /* 1..16 slots */
    struct dd_song_slot slot[DD_SONG_SLOTS];
};
extern struct dd_chord_seq dd_chord_seqs[DD_SEQS];
/* Sequence 1..8, or NULL. */
struct dd_chord_seq *dd_chord_seq(unsigned number);
/* Until saved, sequence n is one of four starter progressions in section A. */
void dd_chord_seq_default(unsigned number, struct dd_chord_seq *s);
void dd_chord_seq_defaults(void);
void dd_seq_library_encode(uint8_t out[DD_SEQ_LIBRARY_BODY]);
int dd_seq_library_decode(const uint8_t *body, unsigned n);
/* Steps in a section up to its last one that plays (0: the section is empty). */
unsigned dd_section_length(const struct dd_chord_seq *s, unsigned section);

/* ---- Preset body (preset.c, H.1, H.2) ----------------------------------------- */
#define DD_PRESET_BODY 1232U
#define DD_PRESETS 16U                  /* P01..P16 in Flash */
void dd_preset_encode(const struct dd_preset *p, uint8_t out[DD_PRESET_BODY]);
/* Every field is range-checked first; on -1, *p is unchanged. Mutes are
 * cleared (they aren't stored). */
int dd_preset_decode(struct dd_preset *p, const uint8_t *body, unsigned n);
/* An empty slot: P00's music, named "PRESET nn". */
void dd_preset_default(struct dd_preset *p, unsigned number);
/* Patterns (or rhythms) 1..64 used by a preset's MOTIF tracks: bit n-1. */
uint64_t dd_preset_patterns_used(const struct dd_preset *p);
uint64_t dd_preset_rhythms_used(const struct dd_preset *p);

/* ---- Flash storage (storage.c, H.4) -------------------------------------------- */
/* The Flash is passed in, so the PC tests can use a simulated one. */
struct dd_flash_ops {
    int (*read)(uint32_t offset, void *data, size_t bytes);
    int (*write)(uint32_t offset, const void *data, size_t bytes);
    int (*erase)(uint32_t offset);
    void (*service)(void);   /* called between slow steps (may be NULL) */
    uint32_t size;
    uint32_t sector;         /* 4096 */
};
enum dd_record { DD_REC_GLOBAL = 1, DD_REC_PRESET, DD_REC_PATTERNS, DD_REC_RHYTHMS, DD_REC_SEQUENCES };
#define DD_STORAGE_SECTORS 24U
#define DD_RECORD_BODY_MAX 1700U
void dd_storage_init(const struct dd_flash_ops *ops);
int dd_storage_ok(void);
/* Read a record's body (presets: slot 1..16; others: slot 0, newest valid
 * A/B copy). Returns the length, or -1 if there is no valid record. */
int dd_storage_read(unsigned type, unsigned slot, uint8_t *body, unsigned max);
/* Write a record: a preset rewrites its sector; the others write the older
 * A/B copy, so the newer one survives a failed write. 0, or an error. */
int dd_storage_write(unsigned type, unsigned slot, const uint8_t *body, unsigned n);

/* ---- SysEx (sysex.c, H.5) -------------------------------------------------------- */
enum {
    DD_SX_PRESET = 0x00, DD_SX_ALL_PRESETS, DD_SX_PATTERNS, DD_SX_RHYTHMS, DD_SX_SEQUENCES, DD_SX_EVERYTHING,
    DD_SX_REQUEST = 0x10, /* + the dump command */
    DD_SX_EDIT = 0x7f,    /* object: the edit buffer */
    DD_SX_OBJ_PATTERNS = 0x20, DD_SX_OBJ_RHYTHMS, DD_SX_OBJ_SEQUENCES /* objects inside EVERYTHING */
};
#define DD_SYSEX_MODEL 0x12U
#define DD_SYSEX_MESSAGE_MAX 128U
struct dd_sysex_host {
    unsigned (*device_id)(void);
    int (*allow_requests)(void);
    /* The body of an object to send, into out (DD_RECORD_BODY_MAX); its
     * length, or 0 if there is none. Object: preset 0..16 or DD_SX_EDIT,
     * or 0 for a library under its own command, DD_SX_OBJ_* under
     * EVERYTHING. */
    unsigned (*read_object)(unsigned command, unsigned object, uint8_t *out);
    /* A complete object arrived with good checksums: 0 if accepted. */
    int (*received)(unsigned command, unsigned object, const uint8_t *body, unsigned n);
    /* Send one SysEx message: 0, or -1 to try again later. */
    int (*send)(const uint8_t *message, unsigned n);
};
struct dd_sysex_counts { uint32_t received, rejected, requests, sent; };
void dd_sysex_init(const struct dd_sysex_host *host);
/* A whole SysEx message (F0 .. F7). Returns 1 if it was addressed to us. */
int dd_sysex_receive(const uint8_t *m, unsigned n, uint32_t now_ms);
/* Start sending a dump: command 00..05, object for 00. 0, or -1 if busy or
 * not possible. */
int dd_sysex_send(unsigned command, unsigned object);
/* Send what's due (a few packets) and time out stalled receptions. */
void dd_sysex_poll(uint32_t now_ms);
int dd_sysex_sending(void);
int dd_sysex_receiving(void);
uint32_t dd_sysex_last_packet_ms(void);
void dd_sysex_counts(struct dd_sysex_counts *c);
/* 7-bit packing and the packet checksum (H.5), for tests. */
unsigned dd_sysex_pack(const uint8_t *in, unsigned n, uint8_t *out);
int dd_sysex_unpack(const uint8_t *in, unsigned n, uint8_t *out);
/* A MOTIF track's settings with a new pattern or rhythm: length follows it. */
void dd_motif_select_pattern(struct dd_motif *m, unsigned number);
void dd_motif_select_rhythm(struct dd_motif *m, unsigned number);

/* ---- Random numbers ------------------------------------------------------- */
/* xorshift32; state must not be 0. */
uint32_t dd_rand(uint32_t *state);

/* ---- Perlin noise patterns (noise.c, §5.4.2) ------------------------------- */
#define DD_NOISE_X_MAX 1023U  /* X moves 1/16 of a noise cell per step */
#define DD_NOISE_VALUES 16U   /* NZ pattern values run 1..16 */
struct dd_noise {
    uint16_t x;           /* 0..DD_NOISE_X_MAX */
    uint8_t zoom;         /* 0..100: distance between steps along the line */
    uint8_t ruff;         /* 0..100: amplitude (0 = flat, 100 = values 1..16) */
    uint8_t persistence;  /* 0..100: weight of the finer octaves */
};
/* 2D gradient noise with Ken Perlin's fixed permutation. Coordinates and
 * result are 16.16 fixed point; the result is within about -1..1. */
int32_t dd_perlin2(int32_t x, int32_t y);
/* The NZ pattern value (1..DD_NOISE_VALUES) of step `step` in lane 0..100. */
unsigned dd_noise_value(const struct dd_noise *n, unsigned lane, unsigned step);

/* ---- Swing (§8.2) ------------------------------------------------------------ */
/* How much later (in 1/100 ticks) tick `tick` sounds with swing 50..75 % on
 * a grid of `grid` ticks (DD_PPQN/4 or /2): time inside each pair of grid
 * steps is stretched so the off-beat lands at swing % of the pair. 0 at 50 %. */
uint32_t dd_swing_shift100(uint32_t tick, unsigned swing, unsigned grid);
#define DD_SWING_GRID(g) ((g) ? DD_PPQN / 2U : DD_PPQN / 4U) /* 0 = 1/16, 1 = 1/8 */

/* ---- LFOs and the mod matrix (lfo.c, modmatrix.c, §7, Appendix E) ---------- */
/* Source values are -1000..1000 (bipolar) or 0..1000 (unipolar). */
struct dd_lfo_state {
    uint32_t phase;       /* free running: 32-bit phase */
    uint32_t pos;         /* synced: ticks into the cycle */
    uint32_t rng;
    int16_t value;        /* the output */
    int16_t from, to;     /* S&H and SMOOTH RANDOM: the cycle's start and target */
    uint8_t skip;         /* this cycle lost its probability roll: hold */
    uint8_t fresh;        /* the next step starts a cycle */
    uint16_t inc_rate, inc_bpm10; /* free running: the step below is for these */
    uint32_t inc;
};
/* START (or power-up): reseed, and with `restart` go back to phase 0. */
void dd_lfo_reset(struct dd_lfo_state *s, uint32_t seed, int restart);
/* Output for this tick, then advance one tick. `period` is the cycle in
 * ticks (synced), or 0 for free running at `inc` (2^32 per cycle) a tick. */
int dd_lfo_step(struct dd_lfo_state *s, unsigned shape, uint32_t period, uint32_t inc, unsigned probability,
                const struct dd_pattern *pattern);
/* The free-running phase step for a period in 0.1 s at a tempo. */
uint32_t dd_lfo_free_inc(unsigned rate10, unsigned bpm10);
/* Sine of a 16-bit phase, -1000..1000. */
int dd_sine1000(uint32_t phase16);

struct dd_mod_state {
    struct dd_lfo_state lfo[8];          /* LFO 1-4, then MOD 1-4 */
    int16_t source[DD_SOURCES];          /* this tick's values */
    int16_t midi[4];                     /* velocity, mod wheel, bend, aftertouch (Phase 7) */
    int32_t track[DD_TRACKS][DD_TRACK_DESTS]; /* sum of value x amount (1e5 = full range) */
    uint8_t silent[DD_TRACKS];           /* Play modulation is holding the track silent */
    int32_t global[DD_DST_FIRST_TRACK];
    uint8_t cc_sent[DD_MOD_SLOTS];       /* last CC value sent, 0xff = none */
    uint8_t active;                      /* any slot was on last tick */
};
/* A modulated value: base + frac x (hi - lo) / 1e5, rounded, clamped. */
int dd_mod_apply(int base, int32_t frac, int lo, int hi);

/* ---- MOTIF engine (motif.c, §5.4) ------------------------------------------ */
struct dd_motif_state {
    uint32_t next_tick;   /* tick of the next rhythm beat, before the offset */
    uint8_t beat;         /* next rhythm beat 0..rhythm_len-1 */
    uint16_t note_count;  /* notes played: drives the pattern variation */
    uint8_t walk;         /* WALK position */
    uint8_t running;
    uint32_t rng;         /* RANDOM and WALK */
    uint32_t chance;      /* probability and humanize */
};
/* A note for the router: start tick and length in ticks. Length
 * DD_NOTE_HOLD posts only the note-on: the note sounds until the engine
 * posts a note-off, which is a note with velocity 0. */
#define DD_NOTE_HOLD 0U
struct dd_note {
    uint8_t track, pitch, velocity;
    uint32_t tick, length;
};
typedef void (*dd_note_sink)(void *context, const struct dd_note *note);
void dd_motif_reset(struct dd_motif_state *s, uint32_t start_tick, uint32_t seed);
/* Run the engine for tick `tick`; plays any note starting on it. The
 * track's Offset delays everything by whole sixteenths; accent masks count
 * eighths from the bar (`bar_ticks`); NZ patterns read `noise`. */
void dd_motif_tick(struct dd_motif_state *s, const struct dd_track *t, unsigned track,
                   const struct dd_harmony *h, const struct dd_noise *noise, uint32_t tick, uint32_t bar_ticks,
                   dd_note_sink sink, void *context);
/* The pattern step index (0-based) for the n-th note under a variation. */
unsigned dd_variation_index(unsigned variation, unsigned length, unsigned n, uint8_t *walk, uint32_t *rng);
/* Pool note for a 1-based pattern value, or -1 if it falls off the pool. */
int dd_pool_note(const struct dd_harmony *h, unsigned pool, unsigned octave, unsigned step, unsigned value);

/* ---- Held notes (pad.c): PAD and DRONE HOLD voicings ----------------------- */
/* The notes an engine has turned on and not yet off. Moving to a new set
 * turns off only the notes that leave and turns on only the notes that
 * join (§5.2), so common notes keep sounding. */
struct dd_held {
    uint8_t count;
    uint8_t note[DD_PAD_NOTES];
    uint32_t on_tick[DD_PAD_NOTES]; /* a strummed note-on may still be ahead */
};
/* Move to `want` (ascending, `n` notes) at `tick`. Joining notes start at
 * tick, spread over `strum` ticks from low to high. With `all`, every note
 * is restarted (retrigger). */
void dd_held_move(struct dd_held *held, const uint8_t *want, unsigned n, uint32_t tick, unsigned strum,
                  unsigned velocity, unsigned track, int all, dd_note_sink sink, void *context);

/* ---- PAD engine (pad.c, §5.2, Appendix B) ----------------------------------- */
struct dd_pad_state {
    struct dd_held held;
    uint8_t want[DD_PAD_NOTES], want_count;  /* the voicing to play */
    uint8_t pending;                         /* want differs from held: start at the quantize point */
    uint8_t close[2U * DD_PAD_NOTES], close_count; /* last CLOSE notes, for Chord Invert */
    uint16_t serial;                         /* harmony serial the voicing was built for */
    struct dd_pad seen;                      /* settings the voicing was built for */
    uint8_t built;
    uint32_t rng;
};
void dd_pad_reset(struct dd_pad_state *s, uint32_t seed);
/* Forget the held notes (the router has already stopped them): the voicing
 * is played again at the next quantize point. */
void dd_pad_forget(struct dd_pad_state *s);
/* The voicing for the current chord and settings (Appendix B). `s` gives
 * the previous CLOSE notes for Chord Invert and the RNG for SPARSE, and is
 * updated. Returns the note count; notes ascend. */
unsigned dd_pad_voicing(struct dd_pad_state *s, const struct dd_pad *p, const struct dd_harmony *h,
                        uint8_t out[DD_PAD_NOTES]);
void dd_pad_tick(struct dd_pad_state *s, const struct dd_track *t, unsigned track, const struct dd_harmony *h,
                 uint32_t tick, uint32_t bar_ticks, dd_note_sink sink, void *context);

/* ---- DRONE engine (drone.c, §5.3, Appendix C) ------------------------------- */
struct dd_drone_state {
    struct dd_held held;  /* HOLD only */
};
void dd_drone_reset(struct dd_drone_state *s);
void dd_drone_forget(struct dd_drone_state *s);
/* The drone's notes now (root, fifth, octave as set); returns the count, 1..3. */
unsigned dd_drone_notes(const struct dd_drone *d, const struct dd_harmony *h, uint8_t out[3]);
/* Does cadence `c` hit on eighth `e` of bar `bar` (both from 0)? */
int dd_cadence_hit(unsigned cadence, unsigned e, unsigned bar, unsigned beats_per_bar);
void dd_drone_tick(struct dd_drone_state *s, const struct dd_track *t, unsigned track, const struct dd_harmony *h,
                   uint32_t tick, uint32_t bar_ticks, dd_note_sink sink, void *context);

/* ---- Sequencer (seq.c): one tick of the whole model ----------------------- */
/* A CC from a mod slot, on the track's channel and ports, at `tick`. */
typedef void (*dd_cc_sink)(void *context, unsigned track, unsigned cc, unsigned value, uint32_t tick);
/* The song (§4.2): ARM arms it; it starts at the next bar (or at START),
 * plays its slots in a loop, and on disarm stops at the end of the step. */
enum dd_song_state { DD_SONG_OFF, DD_SONG_ARMED, DD_SONG_PLAYING, DD_SONG_STOPPING };
struct dd_song {
    uint8_t state;        /* enum dd_song_state */
    uint8_t number;       /* the sequence playing, 1..8 */
    uint8_t slot, repeat, step; /* the step playing: song slot, its repeat, step in the section */
    uint8_t has_home;     /* `home` holds the harmony from before the song started */
    uint32_t step_end;    /* tick the step playing ends */
    struct dd_harmony_settings home;
};
struct dd_seq {
    struct dd_preset *preset;
    struct dd_harmony harmony;
    /* What the engines read: the preset's tracks and noise settings with
     * modulation added (§7.2: the stored base values never change). */
    struct dd_track eff[DD_TRACKS];
    struct dd_noise noise;
    struct dd_mod_state mod;
    uint8_t mod_all;      /* MOD ALL (§9.2): 0 freezes every slot */
    dd_cc_sink cc;        /* may be NULL */
    struct dd_motif_state motif[DD_TRACKS];
    struct dd_pad_state pad[DD_TRACKS];
    struct dd_drone_state drone[DD_TRACKS];
    uint32_t human[DD_TRACKS]; /* PAD and DRONE humanize */
    uint8_t was_playing[DD_TRACKS]; /* playing and not silenced by modulation */
    uint8_t was_engine[DD_TRACKS];
    uint8_t resync;       /* RSY pressed: restart the motifs at the next bar */
    struct dd_song song;
    uint16_t bpm10;       /* the tempo of an external clock (free LFOs follow it); 0 = the preset's */
    uint32_t tick;        /* next tick to run, from START */
    uint32_t seed;
};
/* Work out every mod source and slot for tick q->tick and fill q->eff,
 * q->noise and the harmony's offsets (modmatrix.c; dd_seq_run_tick calls
 * it). CC slots are sent through q->cc when their value changes. */
void dd_mod_tick(struct dd_seq *q, void *context);
/* START: LFOs and MOD 1-4 restart (as set) and reseed. */
void dd_mod_start(struct dd_seq *q);
/* q->eff and q->noise from the preset with the current offsets (the pages
 * call this while stopped, so they show what will play). */
void dd_mod_refresh(struct dd_seq *q);
/* Back to the unmodulated values: sums, Play gates and harmony offsets are
 * dropped (transport stop and preset load; a stopped Doodler is unmodulated). */
void dd_mod_clear(struct dd_seq *q);
/* RESYNC (§9.2): every playing motif restarts from step 1 and beat 1 at the
 * next downbeat. */
void dd_seq_resync(struct dd_seq *q);
/* A new preset is in q->preset (its notes already stopped): the harmony
 * takes it at once, and playing tracks start from the top at the next bar
 * (at once if stopped: START restarts everything anyway). */
void dd_seq_load(struct dd_seq *q);
/* A track's notes were stopped from outside (pause, mute, panic): PAD and
 * DRONE HOLD forget them and play their voicing again when next due. */
void dd_seq_forget(struct dd_seq *q, unsigned track);
void dd_seq_init(struct dd_seq *q, struct dd_preset *p, uint32_t seed);
/* START: every playing track restarts from the top at tick 0. */
void dd_seq_start(struct dd_seq *q);
/* Run tick q->tick (harmony quantize, then every playing engine), then
 * advance. Notes go to `sink`. Returns 1 if the chord changed on it. */
int dd_seq_run_tick(struct dd_seq *q, dd_note_sink sink, void *context);
uint32_t dd_seq_bar_ticks(const struct dd_seq *q);
/* A track was switched on while running: it resumes at the next bar. */
void dd_seq_track_resume(struct dd_seq *q, unsigned track);

/* The song (chordseq.c). The ARM key: OFF -> ARMED -> OFF; PLAYING ->
 * STOPPING (ends with the step; the chord stays); STOPPING -> ARMED (from
 * slot 1 at the next bar). */
void dd_song_arm(struct dd_seq *q);
/* Transport stopped: a playing song is armed again, so PLAY restarts it
 * from slot 1; a stopping one is off. */
void dd_song_stop(struct dd_seq *q);
/* Off at once (preset load). */
void dd_song_off(struct dd_seq *q);
/* From dd_seq_run_tick, before the harmony quantize: start the song or
 * land a step. Returns 1 if the chord changed. A step's chord lands on its
 * own tick, whatever the Harmony Quantize. */
int dd_song_tick(struct dd_seq *q);
/* What the preset keeps while a song runs: the harmony from before it
 * started, with the current invert and quantize. */
void dd_song_home(const struct dd_seq *q, struct dd_harmony_settings *out);

/* ---- MIDI input (midiin.c, §10, Appendix F) ------------------------------- */
enum dd_keyboard_mode { DD_KB_WHITE, DD_KB_WHITE_BLACK, DD_KB_KEY, DD_KB_KEY_PLUS, DD_KB_MODES };
extern const char *const dd_keyboard_names[DD_KB_MODES];
/* What the control channel asks of the firmware. */
struct dd_midiin_host {
    void *context;
    void (*send)(void *context, const uint8_t *m, unsigned n); /* thru and the transpose channel */
    void (*transport)(void *context, int on);                   /* CC 28 */
    void (*program)(void *context, unsigned preset);            /* Program Change 0..16 */
    void (*tempo)(void *context, unsigned bpm10);               /* CC 14/46 */
    void (*track_play)(void *context, unsigned track, int on);  /* CC 102..118 */
    void (*resync)(void *context);                              /* CC 30 */
    void (*panic)(void *context);                               /* CC 119 = 127 */
};
struct dd_midiin {
    uint8_t tempo_msb;    /* CC 14 waiting for its LSB, 0xff = none */
    uint8_t sent[128];    /* transpose channel: the note sent for each held input note, 0xff = none */
    uint8_t held[8], held_count; /* control-channel notes held (KEY+) */
};
void dd_midiin_reset(struct dd_midiin *s);
/* One channel message from any input. `thru_allowed`: this input may pass
 * through (the firmware allows TRS and BLE, not USB, so a computer never
 * hears its own MIDI back). Velocity, CC 1, bend and aftertouch on the
 * control channel set q->mod.midi. */
void dd_midiin_message(struct dd_midiin *s, struct dd_seq *q, const uint8_t *m, unsigned n, int thru_allowed,
                       const struct dd_midiin_host *host);
/* Transpose channel: a C-major note moved into the current key and mode
 * (white keys are the scale's degrees, a black key is a semitone above the
 * white key below it; the key moves notes by -5..+6), or -1. */
int dd_transpose_note(const struct dd_harmony *h, unsigned note);
/* Appendix F: the value sent for choice i of n (the middle of its band). */
unsigned dd_cc_value(unsigned i, unsigned n);
/* Harmony out (§6.3): the CCs (key 20, mode 21, type 23, then degree 22) for
 * what changed since `last`, on `channel` (> 15: none). Returns how many. */
unsigned dd_harmony_out(const struct dd_harmony_settings *now, struct dd_harmony_settings *last, int *have,
                        unsigned channel, uint8_t out[4][3]);

/* ---- Event queue (sched.c, §8.2) ------------------------------------------- */
/* Same time: RAW, then OFF, then ON, then CC. CC data: number, value. */
enum dd_event_kind { DD_EV_RAW, DD_EV_OFF, DD_EV_ON, DD_EV_CC };
struct dd_event {
    uint32_t due;         /* the transport's time units */
    uint8_t kind, track;  /* track 0xff for RAW */
    uint8_t data[3], length;
};
#define DD_QUEUE 512U
struct dd_queue {
    uint16_t count;
    struct dd_event e[DD_QUEUE];
};
void dd_queue_clear(struct dd_queue *q);
/* 0, or -1 if full. */
int dd_queue_push(struct dd_queue *q, const struct dd_event *e);
/* Earliest event, or NULL. Comparisons are by signed difference, so `due`
 * may wrap. */
const struct dd_event *dd_queue_peek(const struct dd_queue *q);
void dd_queue_pop(struct dd_queue *q, struct dd_event *out);
unsigned dd_queue_free(const struct dd_queue *q);
/* Drop every note event, keeping the RAW ones (MIDI clock). */
void dd_queue_remove_notes(struct dd_queue *q);

/* ---- Router and note tracker (router.c, §6) -------------------------------- */
/* Output callback: ports mask, message, length. */
typedef void (*dd_out_fn)(unsigned ports, const uint8_t *message, unsigned length);
#define DD_TRACK_NOTES 32U
/* A note a track is sounding: where it went, and the engine's pitch that
 * its note-off will name (transpose may change while it sounds). */
struct dd_sounding {
    uint8_t ports, channel, note, orig;
    uint8_t stack;        /* note-offs to absorb: the track struck it again while it sounded */
};
struct dd_router {
    dd_out_fn out;
    uint8_t count[2][16][128];          /* tracked note-ons per (port, channel, note) */
    struct dd_sounding sounding[DD_TRACKS][DD_TRACK_NOTES];
    uint8_t sounding_count[DD_TRACKS];
    uint32_t dropped;                   /* note-ons lost: out of range or the track's list full */
};
void dd_router_init(struct dd_router *r, dd_out_fn out);
/* A note-on from a track: transpose, range fold and mute are applied here. */
void dd_router_note_on(struct dd_router *r, const struct dd_track *t, unsigned track,
                       unsigned pitch, unsigned velocity);
/* The matching note-off: `pitch` as the engine gave it (before transpose). */
void dd_router_note_off(struct dd_router *r, const struct dd_track *t, unsigned track, unsigned pitch);
/* Note-offs for every note a track is sounding. */
void dd_router_track_off(struct dd_router *r, unsigned track);
/* Note-offs for everything, then CC 123 on all channels of every port. */
void dd_router_panic(struct dd_router *r);
/* Final pitch for a track (transpose, then fold into the range), or -1. */
int dd_router_pitch(const struct dd_track *t, unsigned pitch);

#endif
