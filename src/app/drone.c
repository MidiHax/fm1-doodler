/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * DRONE engine (design §5.3, Appendix C). Pure C: no SDK calls.
 *
 * HOLD keeps its notes sounding and moves them only when they change (a new
 * key, or a new chord root with Follow CHORD). The other cadences play
 * notes on an eighth-note grid counted from the bar, with bars counted from
 * START, so drones on the same cadence always land together. */
#include "dd_core.h"
#include <string.h>

const char *const dd_drone_notes_names[DD_DRONE_NOTES] = {"R", "R+8VE", "R+5", "R+5+8VE"};
const char *const dd_follow_names[DD_FOLLOWS] = {"KEY", "CHORD"};
const char *const dd_cadence_names[DD_CADENCES] = {
    "HOLD", "1", "1+2", "1+3", "2+4", "1-4", "1 OF 3", "1 OF 5", "OFF", "4&", "1+2&"};

enum { EIGHTH = DD_PPQN / 2U };

unsigned dd_drone_notes(const struct dd_drone *d, const struct dd_harmony *h, uint8_t out[3])
{
    int chord = d->follow == DD_FOLLOW_CHORD;
    unsigned root = chord ? h->chord_root : h->now.key % 12U;
    unsigned fifth = chord && h->chord_size > 2U ? (unsigned)(h->chord[2] - h->chord[0]) : 7U;
    unsigned octave = d->octave > 6U ? 6U : d->octave;
    unsigned base = (octave + 1U) * 12U + root, n = 0;
    out[n++] = (uint8_t)base;
    if (d->notes == DD_DRONE_R5 || d->notes == DD_DRONE_R58) out[n++] = (uint8_t)(base + fifth);
    if (d->notes == DD_DRONE_R8 || d->notes == DD_DRONE_R58) out[n++] = (uint8_t)(base + 12U);
    return n;
}

int dd_cadence_hit(unsigned cadence, unsigned e, unsigned bar, unsigned beats_per_bar)
{
    unsigned beat = e / 2U, on = e % 2U == 0;
    switch (cadence) {
    case DD_CAD_1: return e == 0;
    case DD_CAD_1_2: return e == 0 || (e == 2U && beats_per_bar >= 2U);
    case DD_CAD_1_3: return e == 0 || (e == 4U && beats_per_bar >= 4U);
    case DD_CAD_2_4: return on && beat % 2U == 1U;
    case DD_CAD_1_4: return on;
    case DD_CAD_1OF3: return e == 0 && bar % 3U == 0;
    case DD_CAD_1OF5: return e == 0 && bar % 5U == 0;
    case DD_CAD_OFF: return !on;
    case DD_CAD_4AND: return e == 2U * beats_per_bar - 1U;
    case DD_CAD_1_2AND: return e == 0 || (e == 3U && beats_per_bar >= 2U);
    default: return 0; /* HOLD */
    }
}

void dd_drone_reset(struct dd_drone_state *s) { memset(s, 0, sizeof *s); }
void dd_drone_forget(struct dd_drone_state *s) { s->held.count = 0; }

void dd_drone_tick(struct dd_drone_state *s, const struct dd_track *t, unsigned track, const struct dd_harmony *h,
                   uint32_t tick, uint32_t bar_ticks, dd_note_sink sink, void *context)
{
    const struct dd_drone *d = &t->drone;
    uint8_t notes[3];
    unsigned n = dd_drone_notes(d, h, notes);
    if (d->cadence == DD_CAD_HOLD || d->cadence >= DD_CADENCES) {
        int same = s->held.count == n;
        for (unsigned i = 0; same && i < n; ++i) {
            same = 0;
            for (unsigned j = 0; j < s->held.count; ++j)
                if (s->held.note[j] == notes[i]) same = 1;
        }
        if (!same) dd_held_move(&s->held, notes, n, tick, 0, t->velocity, track, 0, sink, context);
        return;
    }
    if (s->held.count) /* switched from HOLD */
        dd_held_move(&s->held, notes, 0, tick, 0, 0, track, 0, sink, context);
    if (!bar_ticks || tick % EIGHTH) return;
    unsigned beats = bar_ticks / DD_PPQN ? bar_ticks / DD_PPQN : 1U, eighths = 2U * beats;
    unsigned e = (unsigned)(tick % bar_ticks) / EIGHTH, bar = (unsigned)(tick / bar_ticks);
    if (!dd_cadence_hit(d->cadence, e, bar, beats)) return;
    /* Gate is a share of the time to the next hit (at most 5 bars away). */
    unsigned gap = 1;
    while (gap < 5U * eighths) {
        unsigned f = e + gap;
        if (dd_cadence_hit(d->cadence, f % eighths, bar + f / eighths, beats)) break;
        ++gap;
    }
    unsigned gate = d->gate < 5U ? 5U : d->gate > 100U ? 100U : d->gate;
    uint32_t length = (uint32_t)gap * EIGHTH * gate / 100U;
    struct dd_note note;
    memset(&note, 0, sizeof note);
    note.track = (uint8_t)track;
    note.velocity = t->velocity;
    note.tick = tick;
    note.length = length ? length : 1U;
    for (unsigned i = 0; i < n; ++i) {
        note.pitch = notes[i];
        sink(context, &note);
    }
}
