/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * Doodler: shared declarations.
 *
 * The MIDI I/O, time, text display, panel input and page framework come from
 * FM1-MidiProc (midi_router.c, screen.c), trimmed to what Doodler uses.
 * The design is in analysis/design.md. */
#ifndef DOODLER_H
#define DOODLER_H
#include <stddef.h>
#include <stdint.h>
#include "fm1.h"
#include "dd_core.h" /* the musical model: harmony, engines, router, queue */

/* ------------------------------------------------------------------------
 * MIDI events
 * ------------------------------------------------------------------------ */
/* One complete short message (length 1..3). source is FM1_MIDI_DIN (TRS),
 * FM1_MIDI_USB or FM1_MIDI_BLE. */
struct dd_midi_in {
    uint8_t source, length;
    uint8_t data[3];
    uint32_t stamp; /* TIMER4 (dd_t4) on arrival (routing task) */
};
/* Bytes in a short message with this status (1..3). */
unsigned dd_message_length(uint8_t status);

/* ------------------------------------------------------------------------
 * MIDI I/O (midi_router.c). Control task only unless noted.
 * Active Sensing (FE) and the undefined statuses F4, F5, F9, FD are dropped
 * on arrival.
 * ------------------------------------------------------------------------ */
/* Microseconds, wrapping at 2^32. Any task. */
uint32_t dd_time_us(void);
/* Queue a message for the output ports (DD_PORT_USB, DD_PORT_BLE) and push
 * it out. Returns 0, or -1 if the queue is full. */
int dd_send(unsigned ports, const uint8_t *message, unsigned length);
/* The same without pushing it out: a burst is queued, then dd_flush sends
 * it in as few SDK calls as possible. */
int dd_queue_send(unsigned ports, const uint8_t *message, unsigned length);
void dd_flush(void);
/* Received input, one message at a time (input.c): system messages go to
 * the clock, channel messages to the control and transpose channels and
 * thru (midiin.c). dd_input_poll runs from the main loop: Harmony out, and
 * Program Changes (a preset load must not run inside a Flash write's
 * service calls). */
void dd_input(const struct dd_midi_in *event);
void dd_input_poll(void);
/* The last channel message received, for the MIDI In page: 0 if none. */
unsigned dd_input_last(uint8_t message[3], unsigned *source);
uint32_t dd_input_count(void);
struct dd_stats {
    uint32_t received;    /* messages taken from the input queue */
    uint32_t sent;        /* messages accepted by a transport */
    uint32_t lost_input;  /* input queue overflows (routing task) */
    uint32_t lost_output; /* output queue overflows or transport errors */
    uint32_t sysex;       /* complete SysEx messages received */
};
void dd_stats_read(struct dd_stats *stats);
/* Input waiting (diagnostic 0A): wake-up fix found, messages, mean and max
 * microseconds from arrival to handling, how many waited over 2 ms. */
#define DD_INPUT_WAIT_VALUES 8U /* + mean and max iteration us, per mille busy */
void dd_input_wait(uint32_t out[DD_INPUT_WAIT_VALUES]);
void dd_input_wait_reset(void);
/* Drain pending input and output now. Safe to call from UI code on the
 * control task (not re-entrant with itself). */
void dd_service(void);
/* Last call of every control iteration (end of groove_screen_control). */
void dd_end_of_iteration(void);

/* SysEx (transfer.c): complete messages received from any port. */
uint32_t dd_sysex_count(void);
uint32_t dd_sysex_lost(void); /* our SysEx dropped: the input queue was full */

/* ------------------------------------------------------------------------
 * Transport, scheduler and wake-ups (transport.c). Control task only unless
 * noted. The live preset (edit buffer) and sequencer state are global.
 * ------------------------------------------------------------------------ */
extern struct dd_preset dd_preset;
extern struct dd_seq dd_seq;
/* TIMER4: free-running 24 MHz counter. Any context. */
uint32_t dd_t4(void);
/* From the 10 kHz panel-scan interrupt (board/device.c). */
FM1_AUDIO_CODE void dd_timer_isr(void);
void dd_clock_init(void);
void dd_clock_poll(void);      /* from dd_service */
void dd_clock_iteration(void); /* end of each control iteration */
/* With the internal clock: start and stop. With an external one: arm and
 * disarm every track (§8.1). dd_transport_play is the PLAY button. */
void dd_transport_start(void);
void dd_transport_stop(void);
void dd_transport_play(void);
int dd_transport_running(void);
int dd_clock_external(void);  /* the preset's clock source is an input */
/* A system message (clock, START, STOP, CONTINUE, Song Position) from an
 * input: only the clock source's count. */
void dd_clock_message(const struct dd_midi_in *event);
void dd_transport_position(unsigned *bar, unsigned *beat);
unsigned dd_transport_beat_phase(void); /* 0..95 within the beat */
void dd_clock_set_bpm10(unsigned bpm10); /* 100..3000 */
unsigned dd_clock_bpm10(void);         /* playing: the preset's, or the external clock's (0: none) */
void dd_clock_set_stress(int on);
int dd_clock_stress(void);
void dd_track_toggle_play(unsigned track);
void dd_track_toggle_mute(unsigned track);
/* Make `p` the edit buffer (store.c loads presets through this). */
void dd_preset_apply(const struct dd_preset *p);

/* Presets, libraries and settings on Flash, and SysEx dumps (store.c). */
#define DD_STORE_EDIT_BIT 17U /* dd_store_used_by: the edit buffer */
void dd_store_boot(void);
void dd_store_poll(void);
void dd_store_sysex(const uint8_t *message, unsigned n);
int dd_store_ok(void);
unsigned dd_store_current(void);
int dd_store_dirty(void);
const char *dd_store_name(unsigned number);   /* NULL: empty slot */
int dd_store_load(unsigned number);           /* P00..P16 */
int dd_store_save(unsigned number);           /* P01..P16 */
#define DD_STORE_LIBRARIES 3U
int dd_store_library_dirty(unsigned which);   /* 0 patterns, 1 rhythms, 2 chord sequences */
int dd_store_library_save(unsigned which);
void dd_store_library_revert(unsigned which);
/* Who uses pattern (or rhythm) `number`: bit n = Pn, DD_STORE_EDIT_BIT = edit buffer. */
uint32_t dd_store_used_by(int rhythm, unsigned number);
unsigned dd_store_device_id(void);
int dd_store_allow_requests(void);
void dd_store_set_device(unsigned device_id, int allow);
int dd_store_pending(void);                   /* Flash writes waiting for STOP */
/* The metronome settings are global: written (when stopped) after this. */
void dd_store_metronome_changed(void);
int dd_store_last_error(void);
uint32_t dd_store_write_ms(void);
/* SysEx: output (midi_router.c) and the input queue from the routing task
 * (transfer.c). */
int dd_send_sysex(const uint8_t *message, unsigned n);
unsigned dd_sysex_pop(uint8_t *out, unsigned max);
/* PLAY belongs to the page (Presets, SysEx) instead of the transport. */
void dd_keys_capture_play(int on);

/* RSY: restart every playing motif at the next downbeat (while running). */
void dd_track_resync(void);
int dd_track_resync_pending(void);
void dd_panic(void);
/* Apply pending harmony changes at once while the transport is stopped. */
void dd_harmony_settle(void);
struct dd_clock_stats {
    uint32_t count, mean_us, p50_us, p95_us, p99_us, max_us, over_5ms;
    uint32_t elapsed_ms, iterations, isr, t4_khz, dropped;
};
void dd_clock_stats(struct dd_clock_stats *stats);
/* Diagnostics SysEx: routing task receive (1 if consumed), control task poll. */
int dd_diag_receive(const uint8_t *message, size_t bytes);
void dd_diag_poll(void);

/* Panel keys and transport buttons, on every page (keys.c, design §9.1-9.2). */
struct ui_input;
void dd_keys(const struct ui_input *in);
int dd_mute_mode(void);
unsigned dd_selected_track(void);

/* ------------------------------------------------------------------------
 * Text display (screen.c). Control task only.
 * A 20 x 15 character grid: 5x7 glyphs at 2x scale in 12x16 px cells, so
 * each text row is exactly one 16-row LCD band.
 * ------------------------------------------------------------------------ */
#define UI_COLUMNS 20U
#define UI_ROWS 15U
/* Palette from FM1-MidiProc's design/fm1-screens.json (design §9.6). */
enum {
    UI_BLACK = 0x0000,
    UI_WHITE = 0xef5d,
    UI_DIM = 0x738e,
    UI_PANEL = 0x18e3,  /* header background */
    UI_ACCENT = 0x07ff, /* cyan */
    UI_GREEN = 0x07e0,
    UI_AMBER = 0xfd20,  /* pending changes */
    UI_RED = 0xf800,    /* errors */
    UI_BLUE = 0x3c9f,   /* editable values; focused field background */
    UI_PURPLE = 0xac9f, /* screen titles */
    UI_ORANGE = 0xfba5, /* field labels */
    UI_PINK = 0xed18    /* modulated values */
};
/* Bar glyphs: a cell filled `level` (1..7) of its 7 rows from the bottom. */
#define UI_BAR(level) ((char)(4 + (level)))
void ui_clear(void);
/* Write text at row/column on the row's background, clipped to the row.
 * Codes 1..4 are the music symbols (DD_FLAT etc.). Unchanged cells are not
 * redrawn. */
void ui_print(unsigned row, unsigned column, const char *text, uint16_t color);
void ui_print_colors(unsigned row, unsigned column, const char *text, uint16_t color, uint16_t background);
void ui_clear_to_end(unsigned row, unsigned column);
void ui_row_style(unsigned row, uint16_t background, int line, uint16_t line_color);
/* Row 0: panel background, purple title, dim underline. Columns after the
 * title are cleared up to `keep_from`. */
void ui_header(const char *title, unsigned keep_from);
void ui_field(unsigned row, unsigned column, const char *text, int focused);
void ui_row_bar(unsigned row, unsigned width, uint16_t color, uint16_t track);
/* Up to 10 characters at 4x size, filling rows `row` and `row + 1`. */
void ui_big(unsigned row, const char *text, uint16_t color);
/* Push changed rows to the LCD with non-blocking DMA. Call often. */
void ui_flush(void);

/* Format an unsigned decimal into out (at least 11 bytes); returns length. */
unsigned dd_format_uint(char *out, uint32_t value);
unsigned dd_format_padded(char *out, uint32_t value, unsigned width);
/* Note name with 60 = C4, at most 4 characters ("C#-1"); returns length. */
unsigned dd_format_note(char *out, uint8_t note);

/* ------------------------------------------------------------------------
 * Panel input and pages (screen.c, pages_*.c). Control task only.
 * ------------------------------------------------------------------------ */
enum ui_button {
    BTN_OCT_DOWN, BTN_OCT_UP, BTN_FX, BTN_SEL, BTN_ENV, BTN_LFO, BTN_EDIT,
    BTN_GLO, BTN_HOME, BTN_SAVE, BTN_ARP, BTN_SEQ, BTN_PLAY, BTN_REC,
    UI_BUTTONS
};
#define UI_BUTTON(b) (1UL << (b))
extern const char *const ui_button_names[UI_BUTTONS];
enum ui_encoder {
    ENC_SELECT, ENC_ALGORITHM, ENC_KNOB1, ENC_KNOB2, ENC_KNOB3, ENC_KNOB4, ENC_PRESETS,
    UI_ENCODERS
};
extern const char *const ui_encoder_names[UI_ENCODERS];
struct ui_input {
    uint32_t now;      /* fm1_millis() */
    uint32_t held;     /* buttons down */
    uint32_t pressed;  /* buttons that went down since the last call */
    uint32_t repeat;   /* pressed, plus auto-repeat while held */
    uint32_t keys;          /* note keys down, bit 0 = F3 ... bit 26 = G5 */
    uint32_t keys_pressed;
    uint32_t keys_released;
    int16_t encoders[UI_ENCODERS];
};
#define UI_KEYS 27U
#define UI_KEY_LOWEST_NOTE 53U /* F3, with 60 = C4 */
/* White key index 0..15 (track 1..16), or -1 for a black key. */
int ui_white_key_index(unsigned key);
/* Key number (0..26) of the n-th white key (0..15). */
unsigned ui_white_key(unsigned n);
/* Black key index 0..10 (design §9.2: I..VII, ARM, RSY, MOD, TAP), or -1. */
int ui_black_key_index(unsigned key);
/* LEDs, cached. 0..13 are the buttons, 14..40 the note keys. */
#define UI_LED_KEY(k) (14U + (k))
void ui_led(unsigned led, int on);

unsigned ui_focus_move(unsigned focus, unsigned fields, const struct ui_input *in);
int ui_step(const struct ui_input *in);

/* A page: enter draws from scratch, update runs every control iteration
 * (redraw nonzero when the page should repaint), leave tidies up. */
struct ui_page {
    void (*enter)(void);
    void (*update)(const struct ui_input *in, int redraw);
    void (*leave)(void);
    const struct ui_page *parent;
};
void ui_show(const struct ui_page *page);
struct ui_confirm {
    uint8_t armed;
    uint32_t at;
};
int ui_confirm_press(struct ui_confirm *c, int pressed, uint32_t now);
int ui_confirm_led(struct ui_confirm *c, uint32_t now, int idle);
/* Screen capture for the help site (diagnostics 0B, 0C): open page n of
 * every group's pages in order; read a row (part 0 or 1, at most 96 bytes,
 * 7-bit). */
void ui_capture_show(unsigned n);
unsigned ui_capture_row(unsigned row, unsigned part, uint8_t *out);
void dd_select_track(unsigned track);
/* Mark every row for redrawing (the timing spike's screen stress). */
void ui_invalidate_all(void);

extern const struct ui_page perform_page; /* pages_perform.c */
extern const struct ui_page harmony_page; /* pages_harmony.c */
extern const struct ui_page clock_page;   /* pages_clock.c */
extern const struct ui_page track_page;   /* pages_track.c */
extern const struct ui_page track_output_page;
extern const struct ui_page pattern_page; /* pages_editors.c */
extern const struct ui_page rhythm_page;
extern const struct ui_page noise_page;   /* pages_mod.c */
extern const struct ui_page lfo_page;
extern const struct ui_page matrix_page;
extern const struct ui_page presets_page; /* pages_store.c */
extern const struct ui_page libraries_page;
extern const struct ui_page sysex_page;
extern const struct ui_page chordseq_page; /* pages_song.c */
extern const struct ui_page song_page;
/* Mode names in at most 4 characters: MAJ, DOR, HMIN ... (pages_perform.c). */
extern const char *const ui_mode_short[DD_MODES];

/* Metronome (§8.4): global settings, kept with the device settings
 * (H.4). Beats per bar is the preset's (Q9). */
#define DD_METRONOME_BASES 4U  /* 1/4, 1/8, 1/16, 1/32 */
#define DD_CLICK_HZ_MIN 200U
#define DD_CLICK_HZ_MAX 4000U
struct dd_metronome {
    uint8_t enabled, time_base;
    uint16_t click_hz, accent_hz; /* the bar's first click: accent_hz */
};
extern struct dd_metronome dd_metronome;
extern const struct ui_page midi_in_page;   /* pages_midi.c */
extern const struct ui_page metronome_page; /* pages_clock.c */

/* Click synthesis (audio_output.c). mp_click_post: control task; the frame
 * is in the audio ISR's frame count (mp_audio_frames). */
extern volatile uint32_t mp_audio_frames;
void mp_click_init(void);
void mp_click_post(uint32_t frame, unsigned hz);

#endif
