/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * MIDI I/O: routing-task input queue, control-task input handling and the
 * USB/BLE output queue. From FM1-MidiProc's midi_router.c, without the
 * processing pipeline, monitor and latency statistics.
 *
 * Build.ps1 compiles this file without LTO (by name), which keeps the
 * fm1_app_midi_received override from losing to the SDK's weak default.
 * Keep the file name. */
#include "doodler.h"
#include "engine.h"
#include <string.h>

static void barrier(void)
{
    __asm__ volatile("csync" ::: "memory");
}

unsigned dd_message_length(uint8_t status)
{
    if (status >= 0xf8) return 1;                       /* real time */
    if (status == 0xf1 || status == 0xf3) return 2;     /* MTC QF, song select */
    if (status == 0xf2) return 3;                       /* song position */
    if (status >= 0xf0) return 1;                       /* tune request etc. */
    return (status & 0xe0U) == 0xc0U ? 2 : 3;           /* PC / channel AT */
}

/* ---- Time ---------------------------------------------------------------
 * fm1_millis() is the 10 ms OS tick plus an interpolation from the tick
 * timer's counter. Reading that counter directly gives microseconds. The
 * register addresses are the ones fm1_millis reads (count, then period). */
#define TICK_COUNT (*(volatile uint32_t *)0x1eef0f0)
#define TICK_PERIOD (*(volatile uint32_t *)0x1eef0f4)

uint32_t dd_time_us(void)
{
    for (unsigned tries = 0; tries < 4U; ++tries) {
        uint32_t before = TICK_COUNT;
        uint32_t ms = fm1_millis();
        uint32_t count = TICK_COUNT, period = TICK_PERIOD;
        if (!period) break;
        if (count >= before) /* no tick boundary while reading */
            return ms / 10U * 10000U + (uint32_t)((uint64_t)count * 10000U / period);
    }
    return fm1_millis() * 1000U;
}

/* ---- Input: routing task (producer) -> control task (consumer) ---------- */
enum { IN_QUEUE = 256 };
static struct {
    volatile unsigned read, write, lost;
    uint32_t data[IN_QUEUE];
    uint32_t stamp[IN_QUEUE]; /* TIMER4 on arrival */
} input __attribute__((aligned(32)));

/* How long input waits between arriving and being handled, and how long
 * control iterations take (diagnostic 0A). */
static struct {
    uint32_t count, sum_us, max_us, over_2ms;
    uint32_t iterations, busy_us, iter_max_us, t0;  /* control iterations: their length */
} in_wait;
static uint32_t iteration_start;

/* Entry: status | d1 << 8 | d2 << 16 | length << 24 | source << 28. */
void fm1_app_midi_received(unsigned source, const uint8_t *m, size_t n)
{
    if (!m || !n || n > 3 || source > FM1_MIDI_BLE || m[0] < 0x80) return;
    if (m[0] == 0xfe || m[0] == 0xf4 || m[0] == 0xf5 || m[0] == 0xf9 || m[0] == 0xfd) return;
    if (input.write - input.read >= IN_QUEUE) { ++input.lost; return; }
    unsigned w = input.write;
    input.data[w & (IN_QUEUE - 1)] = (uint32_t)m[0] | ((uint32_t)(n > 1 ? m[1] : 0) << 8) |
        ((uint32_t)(n > 2 ? m[2] : 0) << 16) | ((uint32_t)n << 24) | ((uint32_t)source << 28);
    input.stamp[w & (IN_QUEUE - 1)] = dd_t4();
    barrier();
    input.write = w + 1U;
    fm1_control_request();
}

static int input_pop(struct dd_midi_in *e)
{
    unsigned r = input.read;
    if (r == input.write) return 0;
    barrier();
    uint32_t v = input.data[r & (IN_QUEUE - 1)];
    e->stamp = input.stamp[r & (IN_QUEUE - 1)];
    barrier();
    input.read = r + 1U;
    e->data[0] = (uint8_t)v;
    e->data[1] = (uint8_t)(v >> 8);
    e->data[2] = (uint8_t)(v >> 16);
    e->length = (uint8_t)((v >> 24) & 3U);
    e->source = (uint8_t)(v >> 28);
    return 1;
}

/* ---- Output: control task only ----------------------------------------- */
/* Entry: status | d1 << 8 | d2 << 16 | length << 24 | ports << 28. A message
 * for both ports is sent to each; a port that isn't connected is skipped. */
enum { OUT_QUEUE = 512 };
static uint32_t output[OUT_QUEUE];
static unsigned out_read, out_write;
static uint8_t out_done; /* ports of the head entry already sent */
static struct dd_stats stats;

static unsigned entry_ports(unsigned i) { return (output[i & (OUT_QUEUE - 1)] >> 28) & 3U; }

/* Returns nonzero if output is still waiting for transport space.
 *
 * A run of messages for one port goes to the SDK in one call, up to
 * BATCH_BYTES: each call costs about 74 us however short the message, so a
 * downbeat with a dozen notes would otherwise spread over a millisecond. */
enum { BATCH_BYTES = 120 };
static int output_flush(void)
{
    unsigned ready = fm1_midi_ready_ports();
    while (out_read != out_write) {
        unsigned ports0 = entry_ports(out_read);
        if (!out_done && (ports0 == DD_PORT_USB || ports0 == DD_PORT_BLE)) {
            unsigned port = ports0 == DD_PORT_USB ? FM1_MIDI_USB : FM1_MIDI_BLE;
            uint8_t buf[BATCH_BYTES];
            unsigned n = 0, k = 0;
            while (out_read + k != out_write && entry_ports(out_read + k) == ports0) {
                uint32_t v = output[(out_read + k) & (OUT_QUEUE - 1)];
                unsigned len = (v >> 24) & 3U;
                if (n + len > BATCH_BYTES) break;
                buf[n++] = (uint8_t)v;
                if (len > 1U) buf[n++] = (uint8_t)(v >> 8);
                if (len > 2U) buf[n++] = (uint8_t)(v >> 16);
                ++k;
            }
            if (ready & (1U << port)) {
                int r = fm1_midi_send_port(port, buf, n);
                if (r == -2) return 1; /* transport ring full: retry next time */
                if (r == 0) stats.sent += k;
                else stats.lost_output += k;
            }
            out_read += k;
            continue;
        }
        uint32_t v = output[out_read & (OUT_QUEUE - 1)];
        uint8_t m[3] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16)};
        unsigned length = (v >> 24) & 3U, ports = (v >> 28) & 3U;
        static const unsigned fm1_port[2] = {FM1_MIDI_USB, FM1_MIDI_BLE};
        for (unsigned p = 0; p < 2U; ++p) {
            unsigned bit = 1U << p;
            if (!(ports & bit) || (out_done & bit)) continue;
            if (!(ready & (1U << fm1_port[p]))) { out_done |= (uint8_t)bit; continue; } /* nobody listening */
            int r = fm1_midi_send_port(fm1_port[p], m, length);
            if (r == -2) return 1; /* transport ring full: retry next time */
            if (r == 0) ++stats.sent;
            else ++stats.lost_output;
            out_done |= (uint8_t)bit;
        }
        out_done = 0;
        ++out_read;
    }
    return 0;
}

int dd_queue_send(unsigned ports, const uint8_t *m, unsigned n)
{
    if (!m || !n || n > 3 || !(ports & 3U)) return -1;
    if (out_write - out_read >= OUT_QUEUE) { ++stats.lost_output; return -1; }
    output[out_write & (OUT_QUEUE - 1)] = (uint32_t)m[0] | ((uint32_t)(n > 1 ? m[1] : 0) << 8) |
        ((uint32_t)(n > 2 ? m[2] : 0) << 16) | ((uint32_t)n << 24) | ((uint32_t)(ports & 3U) << 28);
    ++out_write;
    return 0;
}

void dd_flush(void) { (void)output_flush(); }

/* A SysEx dump packet to USB, only once live MIDI has gone out, so notes
 * never wait behind a dump. Returns -1 to try again later. With nobody
 * listening the packet is dropped. */
int dd_send_sysex(const uint8_t *m, unsigned n)
{
    if (output_flush() || out_read != out_write) return -1;
    if (!(fm1_midi_ready_ports() & (1U << FM1_MIDI_USB))) return 0;
    return fm1_midi_send_port(FM1_MIDI_USB, m, n) == -2 ? -1 : 0;
}

int dd_send(unsigned ports, const uint8_t *m, unsigned n)
{
    int r = dd_queue_send(ports, m, n);
    (void)output_flush();
    return r;
}

void dd_stats_read(struct dd_stats *s)
{
    *s = stats;
    s->lost_input = input.lost;
    s->sysex = dd_sysex_count();
}

/* ---- Control wake-ups ------------------------------------------------------
 * The library runs a control iteration (groove_midi_poll, its own polls,
 * groove_transfer_poll, groove_screen_control) and only then clears its
 * private wake-up-pending flag. A fm1_control_request() made during the
 * iteration sees the flag still set, posts nothing, and waits for the next
 * 10 ms tick. Fix (from FM1-MidiProc): the last app hook clears the flag
 * itself, then checks the input queue one final time. The flag's address is
 * read from fm1_control_request's first load instruction, "c4 ff <address
 * LE32>", checked against the surrounding bytes of the fixed library code.
 * If the code doesn't match, the fix stays off. */
static volatile uint8_t *library_pending;

static volatile uint8_t *find_library_pending(void)
{
    static const uint8_t expect_head[] = {0x75, 0x04, 0xc4, 0xff}; /* push; r4 = imm32 */
    static const uint8_t expect_tail[] = {0x48, 0x40, 0x80, 0x4f}; /* r0 = b[r4]; if r0 != 0 */
    const uint8_t *code = (const uint8_t *)(uintptr_t)&fm1_control_request;
    if (memcmp(code, expect_head, sizeof expect_head) || memcmp(code + 8, expect_tail, sizeof expect_tail))
        return 0;
    uint32_t address = (uint32_t)code[4] | (uint32_t)code[5] << 8 | (uint32_t)code[6] << 16 |
                       (uint32_t)code[7] << 24;
    if (address < 0x1c00000U || address >= 0x1d00000U) return 0; /* internal RAM only */
    return (volatile uint8_t *)(uintptr_t)address;
}

void dd_end_of_iteration(void)
{
    uint32_t us = (dd_t4() - iteration_start) / 24U;
    ++in_wait.iterations;
    in_wait.busy_us += us;
    if (us > in_wait.iter_max_us) in_wait.iter_max_us = us;
    if (library_pending) {
        *library_pending = 0;
        barrier();
    }
    dd_clock_iteration(); /* after the flag is cleared, so a request posts */
    dd_service();
}

/* ---- SDK hooks (called by the closed engine library) -------------------- */
void groove_midi_init(void)
{
    library_pending = find_library_pending();
    memset(&input, 0, sizeof input);
    out_read = out_write = 0;
    out_done = 0;
    memset(&stats, 0, sizeof stats);
    dd_clock_init();
}

/* How long input waits between arriving and being handled (diagnostic
 * 0A). */

void dd_input_wait(uint32_t out[DD_INPUT_WAIT_VALUES])
{
    out[0] = library_pending != 0;
    out[1] = in_wait.count;
    out[2] = in_wait.count ? in_wait.sum_us / in_wait.count : 0;
    out[3] = in_wait.max_us;
    out[4] = in_wait.over_2ms;
    out[5] = in_wait.iterations ? in_wait.busy_us / in_wait.iterations : 0;
    out[6] = in_wait.iter_max_us;
    uint32_t span = (dd_t4() - in_wait.t0) / 24U;
    out[7] = span ? (uint32_t)((uint64_t)in_wait.busy_us * 1000U / span) : 0; /* per mille busy */
}

void dd_input_wait_reset(void)
{
    memset(&in_wait, 0, sizeof in_wait);
    in_wait.t0 = dd_t4();
}

/* Input first, then output, bounded so the UI still runs under a flood. */
void dd_service(void)
{
    struct dd_midi_in e;
    unsigned n = 0;
    dd_clock_poll(); /* timing first */
    while (n < 512U && input_pop(&e)) {
        uint32_t us = (dd_t4() - e.stamp) / 24U;
        ++in_wait.count;
        in_wait.sum_us += us;
        if (us > in_wait.max_us) in_wait.max_us = us;
        if (us > 2000U) ++in_wait.over_2ms;
        ++stats.received;
        dd_input(&e);
        ++n;
    }
    dd_clock_poll();
    dd_diag_poll();
    (void)output_flush();
    if (input.read != input.write) fm1_control_request();
}

/* Control task, first hook of every control iteration. */
void groove_midi_poll(void)
{
    iteration_start = dd_t4();
    dd_service();
}

/* The library's synth/sequencer reports into these. Doodler has no internal
 * instrument, so they are inert. */
void groove_midi_clock_reset(void) {}
void groove_midi_panic(void) {}
FM1_DSP_CODE unsigned groove_midi_mode(unsigned track) { (void)track; return 0; }
FM1_DSP_CODE void groove_midi_note(unsigned track, unsigned note, unsigned velocity)
{ (void)track; (void)note; (void)velocity; }
FM1_DSP_CODE void groove_midi_track_reset(unsigned track) { (void)track; }
FM1_DSP_CODE void groove_midi_transport(unsigned owner, uint8_t status) { (void)owner; (void)status; }
FM1_DSP_CODE void groove_midi_clock(unsigned owner, unsigned tempo) { (void)owner; (void)tempo; }
