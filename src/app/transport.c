/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * Transport, scheduler, wake-ups and the metronome (design §8; spike S1).
 *
 * Time is TIMER4, the board's free-running 24 MHz counter. Sequencer ticks
 * (96 PPQN) are turned into TIMER4 times, run up to LOOKAHEAD ahead of
 * their time, and their MIDI goes into a time-ordered queue; each event is
 * sent when it falls due. The 10 kHz panel-scan interrupt asks for a
 * control iteration when the next thing is due (mode ISR, chosen by spike
 * S1: analysis/spike-s1.md).
 *
 * Clock sources (§8.1):
 *   INTERNAL  ticks at the preset's tempo; PLAY starts and stops.
 *   TRS, USB, BLE: only that input's clock messages count. Each incoming
 *     F8 (24 PPQN) is sequencer tick 4k, due when it arrived; ticks 4k+1..
 *     4k+3 follow at a quarter of the measured interval (the average of
 *     the last 24), and the sequencer never runs past 4k+3 until the next
 *     F8 arrives. START plays from the top, STOP stops and keeps the
 *     place, CONTINUE resumes it (or a Song Position Pointer received
 *     while stopped), and a second STOP disarms every track. Ticks without
 *     START are ignored (WAIT) or play from where the sequencer stopped
 *     (FOLLOW, which stops again when ticks stop for 0.5 s). PLAY (and CC
 *     28) arm and disarm every track instead of starting.
 * MIDI clock out (F8) and START/STOP/CONTINUE out go to the preset's ports,
 * but never back to the input the clock comes from.
 *
 * Metronome (§8.4): a click on every beat of the time base while the
 * transport runs, the bar's first louder, posted to the audio ISR for the
 * sample its tick is due (audio_output.c), CLICK_LEAD_US later.
 *
 * Diagnostics over SysEx, F0 7D 44 44 <command> [data] F7:
 *   01        read: reply F0 7D 44 44 01 <values, 5 x 7 bits each> F7: the
 *             statistics, the last Flash write (ms), the sequencer tick, and
 *             the tracks playing (bits 0-15) with the metronome's clicks
 *   02        reset the statistics
 *   03 m      (spike only; ignored: the wake-up mode is always ISR)
 *   04 a b c  BPM x 10 = a | b << 7 | c << 14
 *   05 r      1 = start, 0 = stop (as PLAY: with an external clock, arm/disarm)
 *   06 s      1 = screen stress (redraw every row, every iteration)
 *   07 t p    track t (0..15, or 7F = all) play p (1) or pause (0)
 *   08        the ARM key
 *   09 e      metronome on (1) or off (0), not saved
 *   0B p t    show page p (every group's pages, in order) with track t selected
 *   0C r      read screen row r: two replies F0 7D 44 44 0C r <part> <data> F7
 *             (screen.c's ui_capture_row)
 *   0A        read input waiting: reply F0 7D 44 44 0A <5 values> F7 (wake-up
 *             fix found, messages, mean us, max us, over 2 ms); 02 resets it
 * The statistics cover every event sent: clock ticks and notes. */
#include "doodler.h"
#include <string.h>

#define T4_COUNT (*(volatile uint32_t *)0x10804U)
#define T4_PER_US 24U
enum {
    LOOKAHEAD_US = 5000,
    EXT_STALE_MS = 1000,   /* no F8 for this long: the external tempo is unknown */
    FOLLOW_STOP_MS = 500,  /* FOLLOW TICKS: ticks stopped for this long stops the transport */
    EXT_INTERVALS = 24,    /* the external tempo: the average of a beat's intervals */
    CLICK_LEAD_US = 3000   /* the click sounds this long after its tick is due */
};

struct dd_preset dd_preset;
struct dd_seq dd_seq;
struct dd_metronome dd_metronome = {0, 0, 1000, 1500};
static struct dd_router router;
static struct dd_queue queue;

uint32_t dd_t4(void) { return T4_COUNT; }

/* ---- Interrupt side ------------------------------------------------------- */
static volatile uint32_t wake_at; /* T4 count to request a wake-up at */
static volatile uint8_t wake_armed;
static volatile uint32_t isr_count;

/* From the 10 kHz panel-scan interrupt (board/device.c). Internal RAM only.
 * It keeps asking until the control task re-arms it, because a request made
 * while an iteration is in progress is dropped by the library. */
FM1_AUDIO_CODE void dd_timer_isr(void)
{
    isr_count = isr_count + 1U;
    if (wake_armed && (int32_t)(T4_COUNT - wake_at) >= 0) fm1_control_request();
}

/* ---- Clock ------------------------------------------------------------------ */
static struct {
    uint8_t running, stress;
    uint32_t base_t4;    /* T4 time of tick base_tick */
    uint32_t base_tick;
    /* External clock. */
    uint8_t source;      /* the clock source these fields belong to */
    uint8_t follow;      /* running because ticks arrived (FOLLOW TICKS), not START */
    uint8_t stopped;     /* STOP received while stopped: the next one disarms */
    uint32_t limit;      /* ticks run up to (not including) this one */
    uint32_t next_in;    /* the next F8 is sequencer tick 4 x next_in */
    uint32_t period;     /* T4 per incoming F8, measured; 0 = unknown */
    uint32_t in_t4[EXT_INTERVALS + 1];
    unsigned in_count, in_head;
    uint32_t last_in_ms; /* fm1_millis() of the last F8 */
} clk;

static int external(void) { return dd_preset.clock_source != 0; }

/* The clock input's port mask, to keep clock and transport messages from
 * going back to it. */
static unsigned source_ports(void)
{
    return dd_preset.clock_source == 2U ? DD_PORT_USB : dd_preset.clock_source == 3U ? DD_PORT_BLE : 0U;
}

/* T4 time of sequencer tick n. Internal: 24e6 * 60 / (bpm * 96) =
 * 150e6 / bpm10 each. External: a quarter of an incoming tick each,
 * counted from the last F8 (n may be before it). */
static uint32_t tick_time(uint32_t n)
{
    if (external())
        return clk.base_t4 + (uint32_t)((int64_t)(int32_t)(n - clk.base_tick) * clk.period / DD_CLOCK_DIVIDE);
    return clk.base_t4 + (uint32_t)((uint64_t)(n - clk.base_tick) * 150000000ULL / dd_preset.bpm10);
}

/* T4 per sequencer tick, x100 (for swing). */
static uint64_t tick_t4_100(void)
{
    if (external()) return (uint64_t)clk.period * 100U / DD_CLOCK_DIVIDE;
    return 15000000000ULL / dd_preset.bpm10;
}

/* ---- Statistics (lateness of every event sent) ----------------------------- */
enum { BUCKET_US = 50, BUCKETS = 100 };
static struct {
    uint32_t count, sum_us, max_us, over;
    uint32_t bucket[BUCKETS];
    uint32_t iterations, t0_ms, t4_start, isr_start, dropped;
    uint32_t sends, send_sum_t4, send_max_t4;   /* cost of one event's output */
    uint32_t gen_sum_t4, gen_max_t4, gens;      /* cost of one sequencer tick */
    uint32_t burst_max;                         /* most events sent in one dispatch */
    uint32_t clicks;                            /* metronome clicks posted */
} st;

static void stats_reset(void)
{
    memset(&st, 0, sizeof st);
    st.t0_ms = fm1_millis();
    st.t4_start = T4_COUNT;
    st.isr_start = isr_count;
}

static void record(uint32_t due)
{
    uint32_t late_us = (uint32_t)((int32_t)(T4_COUNT - due) > 0 ? (T4_COUNT - due) / T4_PER_US : 0U);
    ++st.count;
    st.sum_us += late_us;
    if (late_us > st.max_us) st.max_us = late_us;
    if (late_us / BUCKET_US < BUCKETS) ++st.bucket[late_us / BUCKET_US];
    else ++st.over;
}

static uint32_t percentile_us(unsigned p)
{
    if (!st.count) return 0;
    uint32_t target = (uint32_t)(((uint64_t)st.count * p + 99U) / 100U), seen = 0;
    for (unsigned b = 0; b < BUCKETS; ++b) {
        seen += st.bucket[b];
        if (seen >= target) return (b + 1U) * BUCKET_US;
    }
    return st.max_us;
}

void dd_clock_stats(struct dd_clock_stats *s)
{
    s->count = st.count;
    s->mean_us = st.count ? st.sum_us / st.count : 0;
    s->max_us = st.max_us;
    s->p50_us = percentile_us(50);
    s->p95_us = percentile_us(95);
    s->p99_us = percentile_us(99);
    s->over_5ms = st.over;
    s->elapsed_ms = fm1_millis() - st.t0_ms;
    s->iterations = st.iterations;
    s->isr = isr_count - st.isr_start;
    s->t4_khz = s->elapsed_ms ? (T4_COUNT - st.t4_start) / s->elapsed_ms : 0;
    s->dropped = st.dropped + router.dropped;
}

/* ---- Metronome: the audio ISR's frame count against TIMER4 -------------------
 * As in FM1-MidiProc's clock.c, in TIMER4 counts: the ISR adds a block to
 * mp_audio_frames as each block starts, so an observation (now, frames) is
 * never earlier than that block's start; the estimate follows the earliest
 * observations and creeps later slowly, which also tracks drift between the
 * audio and timer clocks. */
static struct {
    uint8_t valid;
    uint32_t frames; /* a frame count ... */
    uint32_t t4;     /* ... and when that frame started */
    uint32_t creep;  /* fraction of a count, in 1/4096 */
} tb;

static int32_t frames_to_t4(int32_t f) { return (int32_t)((int64_t)f * 24000000 / FM1_SAMPLE_RATE); }
static int32_t t4_to_frames(int32_t t) { return (int32_t)((int64_t)t * FM1_SAMPLE_RATE / 24000000); }

static void track_audio(void)
{
    uint32_t frames = mp_audio_frames, now = T4_COUNT;
    if (!tb.valid) {
        tb.valid = 1;
        tb.frames = frames;
        tb.t4 = now;
        tb.creep = 0;
        return;
    }
    int32_t since = (int32_t)(frames - tb.frames);
    int32_t late = (int32_t)(now - (tb.t4 + (uint32_t)frames_to_t4(since)));
    if (late < 0 || late > 2400000) { /* earlier: adopt; or lost track (100 ms) */
        tb.t4 += (uint32_t)late;
        tb.creep = 0;
    } else {
        tb.creep += (uint32_t)late;
        tb.t4 += tb.creep >> 12;
        tb.creep &= 4095U;
    }
    if (since > FM1_SAMPLE_RATE * 60) { /* re-anchor once a minute */
        tb.t4 += (uint32_t)frames_to_t4(since);
        tb.frames = frames;
    }
}

static const uint8_t click_every[DD_METRONOME_BASES] = {96, 48, 24, 12}; /* 1/4 .. 1/32 */

/* Tick `tick`, due at T4 `due`: a click if it's on the time base. */
static void metronome(uint32_t tick, uint32_t due)
{
    const struct dd_metronome *m = &dd_metronome;
    if (!m->enabled || !tb.valid || tick % click_every[m->time_base % DD_METRONOME_BASES]) return;
    int32_t ahead = (int32_t)(due + CLICK_LEAD_US * T4_PER_US - tb.t4);
    mp_click_post(tb.frames + (uint32_t)t4_to_frames(ahead),
                  tick % dd_seq_bar_ticks(&dd_seq) == 0 ? m->accent_hz : m->click_hz);
    ++st.clicks;
}

/* ---- Output ------------------------------------------------------------------ */
static void out(unsigned ports, const uint8_t *m, unsigned n)
{
    (void)dd_queue_send(ports, m, n);
}

/* A one-byte message at `due`, to `ports` (data[1]). */
static void push_raw(uint32_t due, uint8_t status, unsigned ports)
{
    struct dd_event e = {0};
    e.due = due;
    e.kind = DD_EV_RAW;
    e.track = 0xff;
    e.data[0] = status;
    e.data[1] = (uint8_t)ports;
    e.length = 1;
    if (dd_queue_push(&queue, &e)) ++st.dropped;
}

/* START, STOP or CONTINUE out, now. */
static void send_transport(uint8_t status)
{
    unsigned ports = dd_preset.transport_out_ports & ~source_ports() & 3U;
    if (ports) (void)dd_send(ports, &status, 1);
}

/* T4 time of tick n on a track: swing (§8.2) delays the off-beats of
 * tracks that swing. The MIDI clock never swings. */
static uint32_t note_time(const struct dd_track *t, uint32_t n)
{
    uint32_t due = tick_time(n);
    if (!t->swing || dd_preset.swing <= 50U) return due;
    uint32_t shift100 = dd_swing_shift100(n, dd_preset.swing, DD_SWING_GRID(dd_preset.swing_grid));
    return due + (uint32_t)((uint64_t)shift100 * tick_t4_100() / 10000U);
}

/* Note sink for the sequencer. A note with a length posts its note-on and
 * note-off together, or neither (so a note-off is never lost to a full
 * queue). A held note (DD_NOTE_HOLD) posts only its note-on, and a note
 * with velocity 0 is the held note's note-off. A held note-on keeps a slot
 * spare for the note-off that will follow, and a note-off may use it. */
static void note_sink(void *context, const struct dd_note *n)
{
    (void)context;
    struct dd_event e = {0};
    e.track = n->track;
    e.data[0] = n->pitch;
    e.data[1] = n->velocity;
    const struct dd_track *t = &dd_preset.track[n->track % DD_TRACKS];
    e.due = note_time(t, n->tick);
    if (!n->velocity) {
        e.kind = DD_EV_OFF;
        if (dd_queue_push(&queue, &e)) {
            /* No room: stop the note now rather than leave it hanging. */
            dd_router_note_off(&router, &dd_preset.track[n->track], n->track, n->pitch);
            ++st.dropped;
        }
        return;
    }
    if (dd_queue_free(&queue) < 2U) { ++st.dropped; return; }
    e.kind = DD_EV_ON;
    (void)dd_queue_push(&queue, &e);
    if (n->length == DD_NOTE_HOLD) return;
    e.kind = DD_EV_OFF;
    e.due = note_time(t, n->tick + n->length);
    (void)dd_queue_push(&queue, &e);
}

/* CC sink: a mod slot's CC, sent on the track's channel at its tick. */
static void cc_sink(void *context, unsigned track, unsigned cc, unsigned value, uint32_t tick)
{
    (void)context;
    struct dd_event e = {0};
    e.kind = DD_EV_CC;
    e.track = (uint8_t)track;
    e.data[0] = (uint8_t)cc;
    e.data[1] = (uint8_t)value;
    e.due = tick_time(tick);
    if (dd_queue_free(&queue) < 8U || dd_queue_push(&queue, &e)) ++st.dropped; /* notes come first */
}

/* Send everything due: queue the whole burst, push it out in one go, then
 * record each event's lateness at the moment it was handed over. */
enum { BURST_MAX = 64 };
static void dispatch(void)
{
    const struct dd_event *top;
    uint32_t dues[BURST_MAX];
    unsigned burst = 0;
    uint32_t t0 = T4_COUNT;
    while ((top = dd_queue_peek(&queue)) && (int32_t)(T4_COUNT - top->due) >= 0 && burst < BURST_MAX) {
        struct dd_event e;
        dd_queue_pop(&queue, &e);
        if (e.kind == DD_EV_RAW) {
            dues[burst++] = e.due;
            if (e.data[1] & 3U) (void)dd_queue_send(e.data[1] & 3U, e.data, e.length);
            continue;
        }
        const struct dd_track *t = &dd_preset.track[e.track];
        if (e.kind == DD_EV_CC) {
            /* Muted tracks' CCs are muted too (§6.1). */
            uint8_t m[3] = {(uint8_t)(0xb0U | (t->channel & 15U)), e.data[0], e.data[1]};
            if (clk.running && !t->mute) (void)dd_queue_send(t->ports & 3U, m, 3);
            continue;
        }
        if (e.kind == DD_EV_ON) {
            /* A track paused, or the transport stopped, since the note was
             * queued: drop it (its note-off then finds nothing to stop). */
            if (!clk.running || !t->play) continue;
            dues[burst++] = e.due;
            dd_router_note_on(&router, t, e.track, e.data[0], e.data[1]);
        } else {
            dd_router_note_off(&router, t, e.track, e.data[0]);
        }
    }
    dd_flush();
    if (!burst) return;
    for (unsigned i = 0; i < burst; ++i) record(dues[i]);
    uint32_t c = T4_COUNT - t0;
    ++st.sends;
    st.send_sum_t4 += c;
    if (c > st.send_max_t4) st.send_max_t4 = c;
    if (burst > st.burst_max) st.burst_max = burst;
}

/* May tick n run yet? An external clock's ticks wait for their F8. */
static int may_run(uint32_t n)
{
    return clk.running && (!external() || (clk.period && (int32_t)(n - clk.limit) < 0));
}

/* Run every tick that falls within the lookahead. */
static void generate(void)
{
    unsigned n = 0;
    while (may_run(dd_seq.tick) && n < 64U) {
        uint32_t due = tick_time(dd_seq.tick);
        if ((int32_t)(due - T4_COUNT) > (int32_t)(LOOKAHEAD_US * T4_PER_US)) break;
        uint32_t t0 = T4_COUNT, tick = dd_seq.tick;
        if (tick % DD_CLOCK_DIVIDE == 0) {
            unsigned ports = dd_preset.clock_out_ports & ~source_ports() & 3U;
            if (ports) push_raw(due, 0xf8, ports);
        }
        (void)dd_seq_run_tick(&dd_seq, note_sink, 0);
        metronome(tick, due);
        uint32_t c = T4_COUNT - t0;
        ++st.gens;
        st.gen_sum_t4 += c;
        if (c > st.gen_max_t4) st.gen_max_t4 = c;
        ++n;
    }
}

static void arm(void)
{
    const struct dd_event *top = dd_queue_peek(&queue);
    uint32_t when = 0;
    int have = 0;
    if (top) { when = top->due; have = 1; }
    if (may_run(dd_seq.tick)) {
        uint32_t gen = tick_time(dd_seq.tick) - LOOKAHEAD_US * T4_PER_US;
        if (!have || (int32_t)(gen - when) < 0) when = gen;
        have = 1;
    }
    if (!have) { wake_armed = 0; return; } /* an external F8 wakes the control task itself */
    wake_at = when;
    __asm__ volatile("csync" ::: "memory");
    wake_armed = 1;
}

/* ---- Transport -------------------------------------------------------------- */
/* Run from the top: the clock starts at once (internal) or with the first
 * F8 (external). */
static void run_start(void)
{
    send_transport(0xfa);
    dd_queue_clear(&queue);
    dd_seq_start(&dd_seq);
    clk.base_tick = 0;
    clk.base_t4 = T4_COUNT + 1000U * T4_PER_US; /* internal: first tick 1 ms after START */
    clk.next_in = 0;
    clk.limit = 0;
    clk.follow = 0;
    clk.stopped = 0;
    clk.running = 1;
    arm();
}

/* Stop where we are: every note off, back to the unmodulated values. */
static void halt(int send_stop)
{
    if (!clk.running) return;
    clk.running = 0;
    clk.follow = 0;
    if (send_stop) send_transport(0xfc);
    dd_queue_clear(&queue);
    for (unsigned i = 0; i < DD_TRACKS; ++i) dd_router_track_off(&router, i);
    dd_mod_clear(&dd_seq); /* stopped: keys, LEDs and pages show the base values */
    dd_song_stop(&dd_seq); /* the song starts again from slot 1 */
    arm();
}

static void run_stop(void) { halt(1); }

/* External CONTINUE (or ticks with FOLLOW): carry on from the place the
 * sequencer stopped at; PAD and DRONE sound their voicings again. */
static void run_continue(void)
{
    send_transport(0xfb);
    dd_queue_clear(&queue);
    for (unsigned i = 0; i < DD_TRACKS; ++i) dd_seq_forget(&dd_seq, i);
    clk.next_in = (dd_seq.tick + DD_CLOCK_DIVIDE - 1U) / DD_CLOCK_DIVIDE;
    clk.limit = dd_seq.tick; /* nothing runs until the next F8 */
    clk.stopped = 0;
    clk.running = 1;
    arm();
}

/* Every track's play, to arm again with an external clock's PLAY. */
static uint32_t armed_mask;

static uint32_t playing_mask(void)
{
    uint32_t mask = 0;
    for (unsigned i = 0; i < DD_TRACKS; ++i)
        if (dd_preset.track[i].play) mask |= 1UL << i;
    return mask;
}

static void disarm_all(void)
{
    uint32_t mask = playing_mask();
    if (mask) armed_mask = mask;
    for (unsigned i = 0; i < DD_TRACKS; ++i)
        if ((mask >> i) & 1U) dd_track_toggle_play(i);
}

static void arm_all(void)
{
    for (unsigned i = 0; i < DD_TRACKS; ++i)
        if (((armed_mask >> i) & 1U) && !dd_preset.track[i].play) dd_track_toggle_play(i);
}

/* PLAY (and CC 28, diagnostics): internal clock start/stop; with an
 * external clock, arm or disarm every track. */
void dd_transport_start(void)
{
    if (external()) arm_all();
    else if (!clk.running) run_start();
}

void dd_transport_stop(void)
{
    if (external()) disarm_all();
    else run_stop();
}

void dd_transport_play(void)
{
    if (external()) {
        if (playing_mask()) disarm_all();
        else arm_all();
    } else if (clk.running) {
        run_stop();
    } else {
        run_start();
    }
}

int dd_transport_running(void) { return clk.running; }
int dd_clock_external(void) { return external(); }

/* ---- External clock messages ------------------------------------------------- */
static uint32_t ms_since_in(void) { return fm1_millis() - clk.last_in_ms; }

static void measure(uint32_t t4)
{
    if (clk.in_count && ms_since_in() > EXT_STALE_MS) clk.in_count = 0; /* a new run of ticks */
    clk.in_t4[clk.in_head] = t4;
    clk.in_head = (clk.in_head + 1U) % (EXT_INTERVALS + 1U);
    if (clk.in_count < EXT_INTERVALS + 1U) ++clk.in_count;
    clk.last_in_ms = fm1_millis();
    if (clk.in_count < 2U) return;
    unsigned last = (clk.in_head + EXT_INTERVALS) % (EXT_INTERVALS + 1U);
    unsigned first = (clk.in_head + EXT_INTERVALS + 1U - clk.in_count) % (EXT_INTERVALS + 1U);
    uint32_t span = clk.in_t4[last] - clk.in_t4[first];
    if (span) clk.period = span / (clk.in_count - 1U);
}

static void ext_tick(uint32_t t4)
{
    measure(t4);
    if (!clk.running) {
        if (!dd_preset.follow_ticks) return; /* WAIT FOR START */
        run_continue();
        clk.follow = 1;
    }
    if (!clk.period) clk.period = 600000000U / dd_preset.bpm10; /* no tempo yet: guess the preset's */
    clk.base_tick = clk.next_in * DD_CLOCK_DIVIDE;
    clk.base_t4 = t4;
    clk.limit = clk.base_tick + DD_CLOCK_DIVIDE;
    ++clk.next_in;
}

/* Song Position Pointer while stopped: the sequencer moves there (16ths);
 * playing tracks come in at the next bar from it. */
static void ext_locate(unsigned sixteenths)
{
    dd_seq_start(&dd_seq);
    dd_seq.tick = sixteenths * (DD_PPQN / 4U);
    for (unsigned i = 0; i < DD_TRACKS; ++i)
        if (dd_preset.track[i].play) dd_seq_track_resume(&dd_seq, i);
}

/* A system message from an input (input.c). */
void dd_clock_message(const struct dd_midi_in *e)
{
    static const uint8_t port[4] = {0xff, FM1_MIDI_DIN, FM1_MIDI_USB, FM1_MIDI_BLE};
    if (!external() || e->source != port[dd_preset.clock_source & 3U]) return;
    switch (e->data[0]) {
    case 0xf8: ext_tick(e->stamp); break;
    case 0xfa: halt(0); run_start(); break; /* START while running: from the top again */
    case 0xfb:
        if (!clk.running) run_continue();
        break;
    case 0xfc:
        if (clk.running) run_stop();
        else if (clk.stopped) disarm_all(); /* a second STOP */
        clk.stopped = 1;
        break;
    case 0xf2:
        if (!clk.running) ext_locate((unsigned)e->data[1] | (unsigned)e->data[2] << 7);
        break;
    default: break;
    }
}

/* Control task: from dd_service. */
void dd_clock_poll(void)
{
    track_audio();
    if (clk.source != dd_preset.clock_source) { /* the source changed (page, preset load) */
        run_stop();
        clk.source = dd_preset.clock_source;
        clk.in_count = 0;
        clk.period = 0;
        clk.stopped = 0;
    }
    if (external()) {
        int fresh = clk.in_count > 1U && ms_since_in() < EXT_STALE_MS;
        dd_seq.bpm10 = (uint16_t)(fresh && clk.period ? (600000000U + clk.period / 2U) / clk.period : 0U);
        if (clk.running && clk.follow && ms_since_in() > FOLLOW_STOP_MS) run_stop();
    } else {
        dd_seq.bpm10 = 0;
    }
    dispatch();
    generate();
    dispatch();
    arm();
}

/* Bar and beat (from 1) of the tick last run. */
void dd_transport_position(unsigned *bar, unsigned *beat)
{
    uint32_t bar_ticks = dd_seq_bar_ticks(&dd_seq), t = dd_seq.tick ? dd_seq.tick - 1U : 0;
    if (!clk.running && !external()) t = 0;
    *bar = t / bar_ticks + 1U;
    *beat = t % bar_ticks / DD_PPQN + 1U;
}

/* Fraction of the current beat that has passed, 0..95 (for the TAP LED). */
unsigned dd_transport_beat_phase(void)
{
    if (!clk.running) return 0;
    if (external()) return (dd_seq.tick ? dd_seq.tick - 1U : 0U) % DD_PPQN;
    int32_t since = (int32_t)(T4_COUNT - clk.base_t4);
    if (since < 0) return 0;
    uint64_t ticks = (uint64_t)(uint32_t)since * dd_preset.bpm10 / 150000000ULL + clk.base_tick;
    return (unsigned)(ticks % DD_PPQN);
}

void dd_clock_set_bpm10(unsigned bpm10)
{
    if (bpm10 < 100U || bpm10 > 3000U || bpm10 == dd_preset.bpm10) return;
    if (clk.running && !external()) { /* keep the phase: rebase at the next tick */
        clk.base_t4 = tick_time(dd_seq.tick);
        clk.base_tick = dd_seq.tick;
    }
    dd_preset.bpm10 = (uint16_t)bpm10;
}

/* The tempo playing: the preset's, or an external clock's as measured (0
 * when no ticks are arriving). */
unsigned dd_clock_bpm10(void) { return external() ? dd_seq.bpm10 : dd_preset.bpm10; }
void dd_clock_set_stress(int on) { clk.stress = (uint8_t)!!on; }
int dd_clock_stress(void) { return clk.stress; }

/* ---- Tracks and harmony from the panel -------------------------------------- */
void dd_track_toggle_play(unsigned track)
{
    if (track >= DD_TRACKS) return;
    struct dd_track *t = &dd_preset.track[track];
    t->play = !t->play;
    if (!t->play) dd_router_track_off(&router, track);
}

/* A muted track's engine keeps running (§9.2). Muting stops its notes;
 * unmuting makes PAD and DRONE HOLD sound their voicing again at once. */
void dd_track_toggle_mute(unsigned track)
{
    if (track >= DD_TRACKS) return;
    struct dd_track *t = &dd_preset.track[track];
    t->mute = !t->mute;
    dd_router_track_off(&router, track);
    dd_seq_forget(&dd_seq, track);
}

/* Load a preset into the edit buffer (store.c): stop the old one's notes,
 * keep the MIDI clock going, take the new tempo without a jump in phase. */
void dd_preset_apply(const struct dd_preset *p)
{
    for (unsigned i = 0; i < DD_TRACKS; ++i) dd_router_track_off(&router, i);
    dd_queue_remove_notes(&queue);
    unsigned bpm10 = p->bpm10, old = dd_preset.bpm10;
    dd_preset = *p;
    dd_preset.bpm10 = (uint16_t)old;
    dd_clock_set_bpm10(bpm10);
    dd_seq_load(&dd_seq);
    armed_mask = playing_mask();
}

void dd_track_resync(void) { if (clk.running) dd_seq_resync(&dd_seq); }
int dd_track_resync_pending(void) { return dd_seq.resync; }

void dd_panic(void)
{
    dd_queue_clear(&queue);
    dd_router_panic(&router);
    for (unsigned i = 0; i < DD_TRACKS; ++i) dd_seq_forget(&dd_seq, i);
}

/* While stopped there are no quantize points, so harmony requests land at
 * once. */
void dd_harmony_settle(void)
{
    if (!clk.running && dd_harmony_has_pending(&dd_seq.harmony))
        dd_harmony_apply(&dd_seq.harmony, &dd_seq.harmony.next);
}

/* End of each control iteration (dd_end_of_iteration). */
void dd_clock_iteration(void)
{
    ++st.iterations;
}

/* ---- Diagnostics SysEx --------------------------------------------------- */
static volatile uint8_t diag_pending, diag[5];

/* Routing task (fm1_app_sysex). Returns 1 if it was a diagnostic message. */
int dd_diag_receive(const uint8_t *m, size_t n)
{
    if (n < 6 || m[1] != 0x7d || m[2] != 0x44 || m[3] != 0x44) return 0;
    if (diag_pending) return 1; /* one at a time */
    for (unsigned i = 0; i < 5U; ++i) diag[i] = i + 4U < n - 1U ? m[4 + i] : 0;
    __asm__ volatile("csync" ::: "memory");
    diag_pending = 1;
    fm1_control_request();
    return 1;
}

static void diag_reply(void)
{
    struct dd_clock_stats s;
    dd_clock_stats(&s);
    uint32_t values[] = {1 /* ISR */, dd_clock_bpm10(), clk.running, clk.stress, s.count, s.mean_us,
                         s.p50_us, s.p95_us, s.p99_us, s.max_us, s.over_5ms, s.elapsed_ms,
                         s.iterations, s.isr, s.t4_khz, s.dropped,
                         st.sends ? st.send_sum_t4 / st.sends / T4_PER_US : 0, st.send_max_t4 / T4_PER_US,
                         st.gens ? st.gen_sum_t4 / st.gens / T4_PER_US : 0, st.gen_max_t4 / T4_PER_US,
                         st.burst_max, dd_store_write_ms(), dd_seq.tick,
                         playing_mask() | (st.clicks & 0x7ffffU) << 16}; /* 24 values: 126 bytes, the most a reply takes */
    enum { VALUES = sizeof values / sizeof values[0] };
    uint8_t m[6 + 5 * VALUES] = {0xf0, 0x7d, 0x44, 0x44, 0x01};
    unsigned k = 5;
    for (unsigned i = 0; i < VALUES; ++i)
        for (unsigned b = 0; b < 5U; ++b) m[k++] = (uint8_t)((values[i] >> (7U * b)) & 0x7fU);
    m[k++] = 0xf7;
    (void)fm1_midi_send_port(FM1_MIDI_USB, m, k);
}

/* Control task, from dd_service. */
void dd_diag_poll(void)
{
    if (!diag_pending) return;
    __asm__ volatile("csync" ::: "memory");
    switch (diag[0]) {
    case 1: diag_reply(); break;
    case 2: stats_reset(); dd_input_wait_reset(); break;
    case 4: dd_clock_set_bpm10((unsigned)diag[1] | (unsigned)diag[2] << 7 | (unsigned)diag[3] << 14); break;
    case 5: if (diag[1]) dd_transport_start(); else dd_transport_stop(); break;
    case 6: dd_clock_set_stress(diag[1]); break;
    case 7:
        for (unsigned i = 0; i < DD_TRACKS; ++i)
            if ((diag[1] == 0x7f || diag[1] == i) && !!dd_preset.track[i].play != !!diag[2])
                dd_track_toggle_play(i);
        break;
    case 8: dd_song_arm(&dd_seq); break; /* the ARM key */
    case 9: dd_metronome.enabled = (uint8_t)!!diag[1]; break;
    case 11:
        dd_select_track(diag[2]);
        ui_capture_show(diag[1]);
        break;
    case 12:
        for (unsigned part = 0; part < 2U; ++part) {
            uint8_t m[8 + 100] = {0xf0, 0x7d, 0x44, 0x44, 0x0c, diag[1], (uint8_t)part};
            unsigned k = 7 + ui_capture_row(diag[1], part, m + 7);
            m[k++] = 0xf7;
            (void)fm1_midi_send_port(FM1_MIDI_USB, m, k);
        }
        break;
    case 10: {
        uint32_t v[DD_INPUT_WAIT_VALUES];
        dd_input_wait(v);
        uint8_t m[6 + 5 * DD_INPUT_WAIT_VALUES] = {0xf0, 0x7d, 0x44, 0x44, 0x0a};
        unsigned k = 5;
        for (unsigned i = 0; i < DD_INPUT_WAIT_VALUES; ++i)
            for (unsigned b = 0; b < 5U; ++b) m[k++] = (uint8_t)((v[i] >> (7U * b)) & 0x7fU);
        m[k++] = 0xf7;
        (void)fm1_midi_send_port(FM1_MIDI_USB, m, k);
        break;
    }
    default: break;
    }
    diag_pending = 0;
}

void dd_clock_init(void)
{
    wake_armed = 0;
    memset(&clk, 0, sizeof clk);
    tb.valid = 0;
    dd_preset_p00(&dd_preset);
    dd_seq_init(&dd_seq, &dd_preset, 1);
    dd_seq.cc = cc_sink;
    dd_router_init(&router, out);
    dd_queue_clear(&queue);
    armed_mask = playing_mask();
    stats_reset();
}
