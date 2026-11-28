/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * Received MIDI (design §10): system messages go to the clock
 * (transport.c); channel messages to the control channel, the transpose
 * channel and thru (midiin.c, which the PC tests cover). Harmony out
 * (§6.3) sends the chord as CCs whenever it changes.
 *
 * Thru and the transposed notes go to USB. Thru only passes what came in on
 * TRS or Bluetooth: MIDI from the computer is never sent back to it.
 *
 * Control task only. */
#include "doodler.h"

static struct dd_midiin midiin;
static uint8_t last[3], last_length, last_source;
static uint32_t count;
static int program = -1;  /* a Program Change waiting for the main loop */
static struct dd_harmony_settings out_last;
static int out_have;

static void host_send(void *c, const uint8_t *m, unsigned n)
{
    (void)c;
    (void)dd_queue_send(DD_PORT_USB, m, n);
}

static void host_transport(void *c, int on)
{
    (void)c;
    if (on) dd_transport_start();
    else dd_transport_stop();
}

static void host_program(void *c, unsigned preset) { (void)c; program = (int)preset; }
static void host_tempo(void *c, unsigned bpm10) { (void)c; dd_clock_set_bpm10(bpm10); }

static void host_play(void *c, unsigned track, int on)
{
    (void)c;
    if (track < DD_TRACKS && !!dd_preset.track[track].play != !!on) dd_track_toggle_play(track);
}

static void host_resync(void *c) { (void)c; dd_track_resync(); }

static void host_panic(void *c)
{
    (void)c;
    dd_panic();
}

static const struct dd_midiin_host host = {0, host_send, host_transport, host_program, host_tempo,
                                           host_play, host_resync, host_panic};

void dd_input(const struct dd_midi_in *e)
{
    if (!e->length) return;
    if (e->data[0] >= 0xf0U) {
        dd_clock_message(e);
        return;
    }
    if (!count++) dd_midiin_reset(&midiin);
    last[0] = e->data[0];
    last[1] = e->data[1];
    last[2] = e->data[2];
    last_length = e->length;
    last_source = e->source;
    dd_midiin_message(&midiin, &dd_seq, e->data, e->length, e->source != FM1_MIDI_USB, &host);
    dd_harmony_settle(); /* stopped: a degree lands at once */
}

void dd_input_poll(void)
{
    if (program >= 0) {
        unsigned p = (unsigned)program;
        program = -1;
        (void)dd_store_load(p);
    }
    uint8_t cc[4][3];
    unsigned channel = dd_preset.harmony_out ? dd_preset.control_channel : 0xffU;
    unsigned n = dd_harmony_out(&dd_seq.harmony.now, &out_last, &out_have, channel, cc);
    for (unsigned i = 0; i < n; ++i) (void)dd_queue_send(DD_PORT_USB | DD_PORT_BLE, cc[i], 3);
    if (n) dd_flush();
}

unsigned dd_input_last(uint8_t message[3], unsigned *source)
{
    message[0] = last[0];
    message[1] = last[1];
    message[2] = last[2];
    *source = last_source;
    return count ? last_length : 0U;
}

uint32_t dd_input_count(void) { return count; }
