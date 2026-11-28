/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * Keys and transport buttons that work on every page (design §9.1, §9.2).
 *
 *   White keys 1..16   play/pause the track (or mute it, in mute mode)
 *   SEL + white key    the track's Mod on/off
 *   Black keys I..VII  chord degree; with SEL held, the chord type
 *                      (TRIAD 7TH SUS2 SUS4 6TH 9TH, then ALT A/B in turn)
 *   ARM (A#4)          arms the preset's chord sequence: it starts at the
 *                      next bar or with PLAY (blinks until then, lit while
 *                      the song plays); pressed again it stops at the end
 *                      of the step (blinks until then)
 *   TAP (F#5)          tap tempo (ignored with an external clock); SEL +
 *                      TAP switches the white keys' PLAY/PAUSE and MUTE
 *                      modes. The LED flashes on the beat.
 *   RSY (C#5)          resync: every playing motif restarts at the next
 *                      downbeat (the key blinks until then)
 *   MOD (D#5)          MOD ALL: freezes every mod slot, or lets them run
 *                      again (lit while modulation runs)
 *   PLAY               start/stop (with an external clock: arm or disarm
 *                      every track), except on pages that use it (Presets:
 *                      load; Libraries: revert; SysEx: send); SEL + PLAY
 *                      is PANIC everywhere
 *   PRESETS encoder    selects the track for editing
 */
#include "doodler.h"

enum { KEY_ARM = 7, KEY_RSY = 8, KEY_MOD = 9, KEY_TAP = 10 };
enum { TAP_RESET_MS = 2000, TAP_INTERVALS = 3 };

static uint8_t mute_mode, selected, play_captured;

void dd_keys_capture_play(int on) { play_captured = (uint8_t)!!on; }
static uint32_t tap_last, tap_interval[TAP_INTERVALS];
static unsigned tap_count;

int dd_mute_mode(void) { return mute_mode; }
unsigned dd_selected_track(void) { return selected; }
void dd_select_track(unsigned track) { if (track < DD_TRACKS) selected = (uint8_t)track; }

static void tap(uint32_t now)
{
    if (tap_count && now - tap_last < TAP_RESET_MS) {
        for (unsigned i = TAP_INTERVALS - 1U; i; --i) tap_interval[i] = tap_interval[i - 1U];
        tap_interval[0] = now - tap_last;
        unsigned n = tap_count < TAP_INTERVALS ? tap_count : TAP_INTERVALS;
        uint32_t sum = 0;
        for (unsigned i = 0; i < n; ++i) sum += tap_interval[i];
        if (sum) dd_clock_set_bpm10((unsigned)((600000U * n + sum / 2U) / sum));
        ++tap_count;
    } else {
        tap_count = 1;
    }
    tap_last = now;
}

static void type_key(unsigned k)
{
    struct dd_harmony *h = &dd_seq.harmony;
    unsigned type = k; /* TRIAD .. 9TH */
    if (k == 6U) /* ALT: A, then B on the next press */
        type = h->next.type == DD_ALT_A ? DD_ALT_B : DD_ALT_A;
    dd_harmony_request_type(h, type);
}

void dd_keys(const struct ui_input *in)
{
    int sel = (in->held & UI_BUTTON(BTN_SEL)) != 0;

    for (unsigned k = 0; k < UI_KEYS; ++k) {
        if (!(in->keys_pressed & (1UL << k))) continue;
        int w = ui_white_key_index(k);
        if (w >= 0) {
            struct dd_track *t = &dd_preset.track[w];
            if (sel) t->mod = !t->mod;
            else if (mute_mode) dd_track_toggle_mute((unsigned)w);
            else dd_track_toggle_play((unsigned)w);
            continue;
        }
        int b = ui_black_key_index(k);
        if (b < 7) {
            if (sel) type_key((unsigned)b);
            else dd_harmony_request_degree(&dd_seq.harmony, (unsigned)b);
        } else if (b == KEY_ARM) {
            dd_song_arm(&dd_seq);
        } else if (b == KEY_RSY) {
            dd_track_resync();
        } else if (b == KEY_MOD) {
            dd_seq.mod_all = !dd_seq.mod_all;
        } else if (b == KEY_TAP) {
            if (sel) mute_mode = !mute_mode;
            else if (!dd_clock_external()) tap(in->now); /* an external clock sets the tempo */
        }
    }
    dd_harmony_settle();

    if ((in->pressed & UI_BUTTON(BTN_PLAY)) && (sel || !play_captured)) {
        if (sel) dd_panic(); /* SEL + PLAY is PANIC on every page */
        else dd_transport_play(); /* external clock: arm or disarm every track */
    }
    int d = in->encoders[ENC_PRESETS];
    if (d) selected = (uint8_t)(((int)selected + d % (int)DD_TRACKS + (int)DD_TRACKS) % (int)DD_TRACKS);

    /* LEDs: white keys show play (blinking while armed and stopped) or, in
     * mute mode, which tracks are audible. The current degree is lit. TAP
     * flashes on the beat. PLAY is lit while running. */
    int running = dd_transport_running();
    int blink = (in->now / 400U) & 1U, slots_on = 0;
    for (unsigned i = 0; i < DD_MOD_SLOTS; ++i) slots_on |= dd_preset.mod[i].on;
    for (unsigned n = 0; n < DD_TRACKS; ++n) {
        const struct dd_track *t = &dd_preset.track[n];
        int on = mute_mode ? !t->mute : t->play && (running || blink);
        ui_led(UI_LED_KEY(ui_white_key(n)), on);
    }
    for (unsigned k = 0; k < UI_KEYS; ++k) {
        int b = ui_black_key_index(k);
        if (b < 0) continue;
        int on = 0;
        if (b < 7) on = (unsigned)b == dd_seq.harmony.now.degree;
        else if (b == KEY_TAP) on = running && dd_transport_beat_phase() < DD_PPQN / 4U;
        else if (b == KEY_RSY) on = dd_track_resync_pending() && blink;
        else if (b == KEY_MOD) on = dd_seq.mod_all && slots_on;
        else if (b == KEY_ARM) on = dd_seq.song.state == DD_SONG_PLAYING || (dd_seq.song.state != DD_SONG_OFF && blink);
        ui_led(UI_LED_KEY(k), on);
    }
    if (!play_captured) ui_led(BTN_PLAY, running);
}
