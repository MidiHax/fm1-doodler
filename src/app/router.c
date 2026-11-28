/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * Output router and note tracker (design §6.1, §6.2). Pure C: no SDK calls;
 * the firmware passes its MIDI send function in as `out`.
 *
 * Each track sends to one channel (Q2) on its ports. The tracker counts
 * note-ons per (port, channel, note), so two tracks sharing a channel never
 * cut each other's notes: a note-off is sent only when the count reaches 0.
 * Each track also lists what it is sounding, so it can stop exactly its own
 * notes. A track that strikes a note it is still sounding (a motif whose
 * Clock divide was just modulated shorter) restarts it: off, then on. The
 * older note's note-off is then absorbed, and the newer one ends the note. */
#include "dd_core.h"
#include <string.h>

void dd_router_init(struct dd_router *r, dd_out_fn out)
{
    memset(r, 0, sizeof *r);
    r->out = out;
}

int dd_router_pitch(const struct dd_track *t, unsigned pitch)
{
    int p = (int)pitch + t->transpose;
    int lo = t->range_lo, hi = t->range_hi;
    if (lo > hi) { int x = lo; lo = hi; hi = x; }
    while (p < lo) p += 12;
    while (p > hi) p -= 12;
    return p >= lo && p >= 0 && p <= 127 ? p : -1;
}

void dd_router_note_on(struct dd_router *r, const struct dd_track *t, unsigned track,
                       unsigned pitch, unsigned velocity)
{
    if (track >= DD_TRACKS || t->mute || !(t->ports & 3U)) return; /* silenced on purpose */
    int p = dd_router_pitch(t, pitch);
    if (p < 0) { ++r->dropped; return; }
    unsigned ch = t->channel & 15U, ports = t->ports & 3U;
    for (unsigned i = 0; i < r->sounding_count[track]; ++i) {
        struct dd_sounding *s = &r->sounding[track][i];
        if (s->orig != pitch || s->note != (unsigned)p || s->channel != ch || s->ports != ports) continue;
        if (s->stack < 255U) ++s->stack;
        unsigned off = 0;
        for (unsigned port = 0; port < 2U; ++port)
            if ((ports >> port) & 1U && r->count[port][ch][p] == 1U) off |= 1U << port;
        uint8_t m[3] = {(uint8_t)(0x80U | ch), (uint8_t)p, 0};
        if (off) r->out(off, m, 3);
        m[0] = (uint8_t)(0x90U | ch);
        m[2] = (uint8_t)(velocity ? velocity > 127U ? 127U : velocity : 1U);
        r->out(ports, m, 3);
        return;
    }
    if (r->sounding_count[track] >= DD_TRACK_NOTES) { ++r->dropped; return; }
    for (unsigned port = 0; port < 2U; ++port)
        if ((t->ports >> port) & 1U && r->count[port][ch][p] < 255U) ++r->count[port][ch][p];
    struct dd_sounding *s = &r->sounding[track][r->sounding_count[track]++];
    s->ports = (uint8_t)ports;
    s->stack = 0;
    s->channel = (uint8_t)ch;
    s->note = (uint8_t)p;
    s->orig = (uint8_t)pitch;
    uint8_t m[3] = {(uint8_t)(0x90U | ch), (uint8_t)p, (uint8_t)(velocity ? velocity > 127U ? 127U : velocity : 1U)};
    r->out(s->ports, m, 3);
}

/* Release entry i of a track's list. */
static void release(struct dd_router *r, unsigned track, unsigned i)
{
    struct dd_sounding s = r->sounding[track][i];
    r->sounding[track][i] = r->sounding[track][--r->sounding_count[track]];
    unsigned ports = 0;
    for (unsigned port = 0; port < 2U; ++port) {
        if (!((s.ports >> port) & 1U)) continue;
        uint8_t *c = &r->count[port][s.channel][s.note];
        if (*c) --*c;
        if (!*c) ports |= 1U << port;
    }
    if (ports) {
        uint8_t m[3] = {(uint8_t)(0x80U | s.channel), s.note, 0};
        r->out(ports, m, 3);
    }
}

void dd_router_note_off(struct dd_router *r, const struct dd_track *t, unsigned track, unsigned pitch)
{
    (void)t;
    if (track >= DD_TRACKS) return;
    for (unsigned i = 0; i < r->sounding_count[track]; ++i)
        if (r->sounding[track][i].orig == pitch) {
            if (r->sounding[track][i].stack) --r->sounding[track][i].stack; /* a restruck note goes on */
            else release(r, track, i);
            return;
        }
}

void dd_router_track_off(struct dd_router *r, unsigned track)
{
    if (track >= DD_TRACKS) return;
    while (r->sounding_count[track]) release(r, track, r->sounding_count[track] - 1U);
}

void dd_router_panic(struct dd_router *r)
{
    for (unsigned t = 0; t < DD_TRACKS; ++t) dd_router_track_off(r, t);
    memset(r->count, 0, sizeof r->count);
    for (unsigned ch = 0; ch < 16U; ++ch) {
        uint8_t m[3] = {(uint8_t)(0xb0U | ch), 123, 0};
        r->out(DD_PORT_USB | DD_PORT_BLE, m, 3);
    }
}
