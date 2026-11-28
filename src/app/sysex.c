/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * Preset and library SysEx (design Appendix H.5), from FM1-MidiProc's
 * sysex.c. Pure C: the firmware passes in a dd_sysex_host for the bodies,
 * the device ID and sending.
 *
 *   F0 7D <device> 12 <command> <data> F7
 *   00 preset dump           object 1..16, or 7F = edit buffer
 *   01 all presets dump      objects 1..16
 *   02 pattern library dump  object 0
 *   03 rhythm library dump   object 0
 *   04 chord sequence dump   object 0 (Phase 6)
 *   05 everything dump       objects 1..16, then 20 patterns, 21 rhythms,
 *                            22 chord sequences
 *   10..15 request for 00..05; 10 carries the object (0..16 or 7F)
 *
 * A dump is a series of packets, each a whole SysEx message of at most 122
 * bytes (the SDK sends at most 128): object, index, count, up to 98 body
 * bytes 7-bit packed into up to 112, checksum. Nothing partial is ever
 * passed on: a missing, repeated or bad packet drops the object. */
#include "dd_core.h"
#include <string.h>

enum {
    MANUFACTURER = 0x7d, HEADER = 5, BODY_PER_PACKET = 98, PAYLOAD_MAX = 112,
    MAX_PACKETS = (DD_RECORD_BODY_MAX + BODY_PER_PACKET - 1) / BODY_PER_PACKET,
    RX_TIMEOUT_MS = 1000, PACKETS_PER_POLL = 2, PLAN_MAX = 20
};
_Static_assert(HEADER + 3 + PAYLOAD_MAX + 2 <= DD_SYSEX_MESSAGE_MAX, "packet size");

static const struct dd_sysex_host *host;
static struct dd_sysex_counts counts;

/* ---- 7-bit packing ---------------------------------------------------------- */
unsigned dd_sysex_pack(const uint8_t *in, unsigned n, uint8_t *out)
{
    unsigned w = 0;
    for (unsigned g = 0; g < n; g += 7U) {
        unsigned top = w++, len = n - g < 7U ? n - g : 7U;
        out[top] = 0;
        for (unsigned i = 0; i < len; ++i) {
            out[top] |= (uint8_t)((in[g + i] >> 7) << i);
            out[w++] = in[g + i] & 0x7fU;
        }
    }
    return w;
}

int dd_sysex_unpack(const uint8_t *in, unsigned n, uint8_t *out)
{
    unsigned w = 0;
    for (unsigned g = 0; g < n; g += 8U) {
        unsigned len = n - g < 8U ? n - g : 8U;
        if (len < 2U) return -1;
        uint8_t top = in[g];
        if (top >> (len - 1U)) return -1;
        for (unsigned i = 1; i < len; ++i) {
            if (in[g + i] & 0x80U) return -1;
            out[w++] = (uint8_t)(in[g + i] | (((top >> (i - 1U)) & 1U) << 7));
        }
    }
    return (int)w;
}

static uint8_t checksum(const uint8_t *p, unsigned n)
{
    unsigned sum = 0;
    while (n--) sum += *p++;
    return (uint8_t)((128U - sum % 128U) % 128U);
}

/* Is `object` valid for dump `command`? */
static int object_ok(unsigned command, unsigned object)
{
    switch (command) {
    case DD_SX_PRESET: return (object >= 1U && object <= DD_PRESETS) || object == DD_SX_EDIT;
    case DD_SX_ALL_PRESETS: return object >= 1U && object <= DD_PRESETS;
    case DD_SX_PATTERNS:
    case DD_SX_RHYTHMS:
    case DD_SX_SEQUENCES: return object == 0;
    case DD_SX_EVERYTHING:
        return (object >= 1U && object <= DD_PRESETS) || (object >= DD_SX_OBJ_PATTERNS && object <= DD_SX_OBJ_SEQUENCES);
    default: return 0;
    }
}

/* ---- Receiving -------------------------------------------------------------- */
static struct {
    uint8_t active, command, object, next, count;
    unsigned length;
    uint32_t last_ms;
    uint8_t body[DD_RECORD_BODY_MAX];
} rx;

/* This packet (and any object in progress) is rejected. */
static void fail(void)
{
    ++counts.rejected;
    rx.active = 0;
}

static void receive_packet(unsigned command, const uint8_t *d, unsigned n, uint32_t now)
{
    /* d: object, index, count, payload..., checksum */
    rx.last_ms = now;
    if (n < 5U || n - 4U > PAYLOAD_MAX) { fail(); return; }
    unsigned object = d[0], index = d[1], count = d[2], payload = n - 4U;
    if (!object_ok(command, object) || count < 1U || count > MAX_PACKETS || index >= count ||
        checksum(d, n - 1U) != d[n - 1U]) {
        fail();
        return;
    }
    if (index == 0) {
        if (rx.active) ++counts.rejected; /* an unfinished object before this one */
        rx.active = 1;
        rx.command = (uint8_t)command;
        rx.object = (uint8_t)object;
        rx.count = (uint8_t)count;
        rx.next = 0;
        rx.length = 0;
    } else if (!rx.active || command != rx.command || object != rx.object || count != rx.count || index != rx.next) {
        fail(); /* missing, repeated or out-of-order packet */
        return;
    }
    uint8_t bytes[BODY_PER_PACKET + 7];
    int got = dd_sysex_unpack(d + 3, payload, bytes);
    int last = index + 1U == count;
    if (got <= 0 || got > BODY_PER_PACKET || (!last && got != BODY_PER_PACKET) ||
        rx.length + (unsigned)got > DD_RECORD_BODY_MAX) {
        fail();
        return;
    }
    memcpy(rx.body + rx.length, bytes, (unsigned)got);
    rx.length += (unsigned)got;
    rx.next = (uint8_t)(index + 1U);
    if (!last) return;
    rx.active = 0;
    if (host->received(command, object, rx.body, rx.length) == 0) ++counts.received;
    else ++counts.rejected;
}

int dd_sysex_receive(const uint8_t *m, unsigned n, uint32_t now_ms)
{
    if (!host || n < HEADER + 1U || m[0] != 0xf0 || m[1] != MANUFACTURER || m[2] != host->device_id() ||
        m[3] != DD_SYSEX_MODEL || m[n - 1U] != 0xf7)
        return 0;
    const uint8_t *d = m + HEADER;
    unsigned dn = n - HEADER - 1U, command = m[4];
    if (command <= DD_SX_EVERYTHING) {
        receive_packet(command, d, dn, now_ms);
        return 1;
    }
    if (command >= DD_SX_REQUEST && command <= DD_SX_REQUEST + DD_SX_EVERYTHING && host->allow_requests()) {
        unsigned dump = command - DD_SX_REQUEST, object = 0;
        if (dump == DD_SX_PRESET) {
            if (dn != 1U || !(d[0] <= DD_PRESETS || d[0] == DD_SX_EDIT)) return 1;
            object = d[0];
        } else if (dn != 0) {
            return 1;
        }
        if (dd_sysex_send(dump, object) == 0) ++counts.requests;
    }
    return 1; /* ours: never passed on */
}

/* ---- Sending ---------------------------------------------------------------- */
static struct {
    uint8_t active, loaded, plan_n, plan_i, index, count;
    struct { uint8_t command, object; } plan[PLAN_MAX];
    unsigned length;
    uint8_t body[DD_RECORD_BODY_MAX];
} tx;

static void plan(unsigned command, unsigned object)
{
    if (tx.plan_n < PLAN_MAX) {
        tx.plan[tx.plan_n].command = (uint8_t)command;
        tx.plan[tx.plan_n].object = (uint8_t)object;
        ++tx.plan_n;
    }
}

int dd_sysex_send(unsigned command, unsigned object)
{
    if (!host || tx.active || command > DD_SX_EVERYTHING) return -1;
    tx.plan_n = tx.plan_i = 0;
    tx.loaded = 0;
    switch (command) {
    case DD_SX_PRESET:
        if (object > DD_PRESETS && object != DD_SX_EDIT) return -1;
        plan(command, object); /* P00 can be read; a dump to it is refused */
        break;
    case DD_SX_ALL_PRESETS:
        for (unsigned p = 1; p <= DD_PRESETS; ++p) plan(command, p);
        break;
    case DD_SX_EVERYTHING:
        for (unsigned p = 1; p <= DD_PRESETS; ++p) plan(command, p);
        plan(command, DD_SX_OBJ_PATTERNS);
        plan(command, DD_SX_OBJ_RHYTHMS);
        plan(command, DD_SX_OBJ_SEQUENCES);
        break;
    default:
        plan(command, 0);
        break;
    }
    tx.active = 1;
    return 0;
}

static int send_packet(void)
{
    uint8_t m[DD_SYSEX_MESSAGE_MAX] = {0xf0, MANUFACTURER, (uint8_t)host->device_id(), DD_SYSEX_MODEL,
                                       tx.plan[tx.plan_i].command};
    unsigned at = tx.index * BODY_PER_PACKET;
    unsigned n = tx.length - at < BODY_PER_PACKET ? tx.length - at : BODY_PER_PACKET;
    uint8_t *d = m + HEADER;
    d[0] = tx.plan[tx.plan_i].object;
    d[1] = tx.index;
    d[2] = tx.count;
    unsigned payload = dd_sysex_pack(tx.body + at, n, d + 3);
    d[3 + payload] = checksum(d, 3U + payload);
    unsigned length = HEADER + 3U + payload + 1U;
    m[length++] = 0xf7;
    return host->send(m, length);
}

void dd_sysex_poll(uint32_t now_ms)
{
    if (rx.active && now_ms - rx.last_ms >= RX_TIMEOUT_MS) fail(); /* packets stopped */
    for (unsigned i = 0; i < PACKETS_PER_POLL && tx.active; ++i) {
        if (!tx.loaded) {
            if (tx.plan_i >= tx.plan_n) { tx.active = 0; return; }
            tx.length = host->read_object(tx.plan[tx.plan_i].command, tx.plan[tx.plan_i].object, tx.body);
            if (!tx.length) { ++tx.plan_i; continue; } /* nothing to send (not built yet) */
            tx.index = 0;
            tx.count = (uint8_t)((tx.length + BODY_PER_PACKET - 1U) / BODY_PER_PACKET);
            tx.loaded = 1;
        }
        if (send_packet() != 0) return; /* no room: next time */
        ++counts.sent;
        if (++tx.index >= tx.count) {
            tx.loaded = 0;
            ++tx.plan_i;
        }
    }
}

int dd_sysex_sending(void) { return tx.active; }
int dd_sysex_receiving(void) { return rx.active; }
uint32_t dd_sysex_last_packet_ms(void) { return rx.last_ms; }
void dd_sysex_counts(struct dd_sysex_counts *c) { *c = counts; }

void dd_sysex_init(const struct dd_sysex_host *h)
{
    host = h;
    memset(&counts, 0, sizeof counts);
    memset(&rx, 0, sizeof rx);
    tx.active = 0;
}
