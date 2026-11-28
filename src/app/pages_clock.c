/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * GLO pages: Clock, then Metronome (design §8).
 *
 * Clock
 *    CLOCK
 *    BPM        120.0      the preset's tempo (the internal clock's)
 *    BEATS/BAR  4
 *    SWING %    50 (OFF)
 *    SWING ON   1/16
 *    SOURCE     INTERNAL   INTERNAL, TRS, USB, BLE
 *    NO START   WAIT       ticks without START: WAIT or FOLLOW
 *    CLOCK OUT  USB        OFF, USB, BLE, BOTH
 *    START OUT  USB
 *    EXT USB 120.3 RUN     the external clock as received
 *    EVENTS 12345          the scheduler's timing (spike S1), in us late
 *    P95 150  MAX 350
 *    >5MS 0  DROP 0
 *    REC: RESET TIMING
 * SELECT moves between the fields; ALGORITHM or OCT-/OCT+ change them. All
 * of them are part of the preset.
 *
 * Metronome (§8.4): on/off, time base, beats per bar (the preset's, shared
 * with the sequencer: Q9), the click and first-beat frequencies (ALGORITHM
 * 10 Hz, OCT 100 Hz), the MASTER pot's level and the position. REC turns it
 * on or off. The settings are global: written to Flash on leaving the
 * page, once the transport is stopped. */
#include "doodler.h"
#include "fm1_engine_control.h"
#include <string.h>

static const char *const port_names[4] = {"OFF", "USB", "BLE", "BOTH"};
static const char *const source_names[4] = {"INTERNAL", "TRS", "USB", "BLE"};

static void bpm_text(char *out, unsigned b)
{
    if (!b) {
        strcpy(out, "---.-");
        return;
    }
    unsigned n = dd_format_uint(out, b / 10U);
    out[n++] = '.';
    out[n++] = (char)('0' + b % 10U);
    out[n] = 0;
}

static void field_at(unsigned row, unsigned column, const char *text, int focused)
{
    ui_field(row, column, text, focused);
    ui_clear_to_end(row, column + (unsigned)strlen(text));
}

static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* ---- Clock ------------------------------------------------------------------- */
enum { F_BPM, F_BEATS, F_SWING, F_GRID, F_SOURCE, F_TICKS, F_CLOCK_OUT, F_START_OUT, FIELDS };
static unsigned focus;

static void clock_enter(void)
{
    ui_clear();
    ui_header("CLOCK", UI_COLUMNS);
    static const char *const label[FIELDS] = {"BPM", "BEATS/BAR", "SWING %", "SWING ON", "SOURCE", "NO START",
                                              "CLOCK OUT", "START OUT"};
    for (unsigned i = 0; i < FIELDS; ++i) ui_print(1U + i, 0, label[i], UI_ORANGE);
    ui_print(14, 0, "REC: RESET TIMING", UI_DIM);
}

static void line(unsigned row, const char *text, uint16_t color)
{
    ui_print(row, 0, text, color);
    ui_clear_to_end(row, (unsigned)strlen(text));
}

static void clock_update(const struct ui_input *in, int redraw)
{
    struct dd_preset *p = &dd_preset;
    focus = ui_focus_move(focus, FIELDS, in);
    int step = ui_step(in);
    if (step) {
        switch (focus) {
        case F_BPM: dd_clock_set_bpm10((unsigned)clamp((int)p->bpm10 + step * 10, 100, 3000)); break;
        case F_BEATS: p->beats_per_bar = (uint8_t)clamp((int)p->beats_per_bar + step, 1, 16); break;
        case F_SWING: p->swing = (uint8_t)clamp((int)p->swing + step, 50, 75); break;
        case F_GRID: p->swing_grid = (uint8_t)(step > 0); break;
        case F_SOURCE: p->clock_source = (uint8_t)clamp((int)p->clock_source + step, 0, 3); break;
        case F_TICKS: p->follow_ticks = (uint8_t)(step > 0); break;
        case F_CLOCK_OUT: p->clock_out_ports = (uint8_t)clamp((int)p->clock_out_ports + step, 0, 3); break;
        default: p->transport_out_ports = (uint8_t)clamp((int)p->transport_out_ports + step, 0, 3); break;
        }
    }
    if (in->pressed & UI_BUTTON(BTN_REC)) {
        static const uint8_t reset[] = {0xf0, 0x7d, 0x44, 0x44, 0x02, 0xf7};
        (void)dd_diag_receive(reset, sizeof reset);
    }
    if (!redraw) return;
    char text[24];
    bpm_text(text, p->bpm10);
    field_at(1, 11, text, focus == F_BPM);
    dd_format_uint(text, p->beats_per_bar);
    field_at(2, 11, text, focus == F_BEATS);
    dd_format_uint(text, p->swing);
    field_at(3, 11, p->swing <= 50U ? "50 (OFF)" : text, focus == F_SWING);
    field_at(4, 11, p->swing_grid ? "1/8" : "1/16", focus == F_GRID);
    field_at(5, 11, source_names[p->clock_source & 3U], focus == F_SOURCE);
    field_at(6, 11, p->follow_ticks ? "FOLLOW" : "WAIT", focus == F_TICKS);
    field_at(7, 11, port_names[p->clock_out_ports & 3U], focus == F_CLOCK_OUT);
    field_at(8, 11, port_names[p->transport_out_ports & 3U], focus == F_START_OUT);

    if (dd_clock_external()) {
        strcpy(text, "EXT ");
        strcat(text, source_names[p->clock_source & 3U]);
        strcat(text, " ");
        bpm_text(text + strlen(text), dd_clock_bpm10());
        strcat(text, dd_transport_running() ? " RUN" : " STOP");
        line(10, text, dd_clock_bpm10() ? UI_GREEN : UI_AMBER);
    } else {
        line(10, "INTERNAL CLOCK", UI_DIM);
    }
    struct dd_clock_stats s;
    dd_clock_stats(&s);
    strcpy(text, "EVENTS ");
    dd_format_uint(text + strlen(text), s.count);
    line(11, text, UI_BLUE);
    strcpy(text, "P95 ");
    dd_format_uint(text + strlen(text), s.p95_us);
    unsigned k = (unsigned)strlen(text);
    ui_print(12, 0, text, s.p95_us < 1000U ? UI_GREEN : UI_RED);
    strcpy(text, "  MAX ");
    dd_format_uint(text + strlen(text), s.max_us);
    ui_print(12, k, text, s.max_us < 2000U ? UI_GREEN : UI_RED);
    ui_clear_to_end(12, k + (unsigned)strlen(text));
    strcpy(text, ">5MS ");
    dd_format_uint(text + strlen(text), s.over_5ms);
    strcat(text, "  DROP ");
    dd_format_uint(text + strlen(text), s.dropped);
    line(13, text, s.over_5ms || s.dropped ? UI_AMBER : UI_BLUE);
}

const struct ui_page clock_page = {clock_enter, clock_update, 0, 0};

/* ---- Metronome ----------------------------------------------------------------- */
enum { M_ENABLED, M_BASE, M_BEATS, M_CLICK, M_ACCENT, M_FIELDS };
static unsigned m_focus;
static struct dd_metronome entered;
static const char *const base_names[DD_METRONOME_BASES] = {"1/4", "1/8", "1/16", "1/32"};

static void metronome_enter(void)
{
    ui_clear();
    ui_header("METRONOME", UI_COLUMNS);
    static const char *const label[M_FIELDS] = {"CLICK", "TIME BASE", "BEATS/BAR", "CLICK HZ", "1ST BEAT HZ"};
    for (unsigned i = 0; i < M_FIELDS; ++i) ui_print(2U + i, 0, label[i], UI_ORANGE);
    ui_print(8, 0, "VOLUME (MASTER)", UI_ORANGE);
    ui_print(14, 0, "REC: CLICK ON/OFF", UI_DIM);
    entered = dd_metronome;
}

static void metronome_leave(void)
{
    const struct dd_metronome *m = &dd_metronome;
    if (m->enabled != entered.enabled || m->time_base != entered.time_base || m->click_hz != entered.click_hz ||
        m->accent_hz != entered.accent_hz)
        dd_store_metronome_changed();
    ui_led(BTN_REC, 0);
}

static uint16_t step_hz(uint16_t hz, const struct ui_input *in)
{
    int d = in->encoders[ENC_ALGORITHM] * 10;
    if (in->repeat & UI_BUTTON(BTN_OCT_UP)) d += 100;
    if (in->repeat & UI_BUTTON(BTN_OCT_DOWN)) d -= 100;
    return (uint16_t)clamp((int)hz + d, DD_CLICK_HZ_MIN, DD_CLICK_HZ_MAX);
}

static void metronome_update(const struct ui_input *in, int redraw)
{
    struct dd_metronome *m = &dd_metronome;
    m_focus = ui_focus_move(m_focus, M_FIELDS, in);
    if (m_focus == M_CLICK) {
        m->click_hz = step_hz(m->click_hz, in);
    } else if (m_focus == M_ACCENT) {
        m->accent_hz = step_hz(m->accent_hz, in);
    } else {
        int step = ui_step(in);
        if (step) {
            if (m_focus == M_ENABLED) m->enabled = (uint8_t)(step > 0);
            else if (m_focus == M_BASE)
                m->time_base = (uint8_t)clamp((int)m->time_base + step, 0, DD_METRONOME_BASES - 1);
            else dd_preset.beats_per_bar = (uint8_t)clamp((int)dd_preset.beats_per_bar + step, 1, 16);
        }
    }
    if (in->pressed & UI_BUTTON(BTN_REC)) m->enabled ^= 1U;
    ui_led(BTN_REC, m->enabled);
    if (!redraw) return;
    char text[24];
    field_at(2, 12, m->enabled ? "ON" : "OFF", m_focus == M_ENABLED);
    field_at(3, 12, base_names[m->time_base % DD_METRONOME_BASES], m_focus == M_BASE);
    dd_format_uint(text, dd_preset.beats_per_bar);
    field_at(4, 12, text, m_focus == M_BEATS);
    dd_format_uint(text, m->click_hz);
    field_at(5, 12, text, m_focus == M_CLICK);
    dd_format_uint(text, m->accent_hz);
    field_at(6, 12, text, m_focus == M_ACCENT);
    unsigned level = fm1_engine_output_level();
    if (level > 127U) level = 127U;
    ui_row_bar(9, level * FM1_SCREEN_WIDTH / 127U, UI_ACCENT, UI_PANEL);
    unsigned bar, beat;
    dd_transport_position(&bar, &beat);
    strcpy(text, "BAR ");
    dd_format_padded(text + 4, bar > 9999U ? 9999U : bar, 4);
    strcat(text, "  BEAT ");
    dd_format_uint(text + strlen(text), beat);
    ui_print(11, 0, text, dd_transport_running() ? UI_WHITE : UI_DIM);
    ui_clear_to_end(11, (unsigned)strlen(text));
    ui_print(12, 0, m->enabled && !level ? "MASTER IS AT 0" : "", UI_AMBER);
    ui_clear_to_end(12, m->enabled && !level ? 14U : 0U);
}

const struct ui_page metronome_page = {metronome_enter, metronome_update, metronome_leave, 0};
