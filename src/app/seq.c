/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * One sequencer tick of the whole model (design §3, §8.2): the harmony's
 * quantized changes, then every playing engine. Pure C: no SDK calls. The
 * firmware's transport decides when each tick runs.
 *
 * Modulation (modmatrix.c) runs first and fills q->eff, the tracks as the
 * engines see them. Play/pause, engine changes and mutes use the preset's
 * own tracks; Play modulation only silences a playing track (a motif keeps
 * its place, PAD and DRONE let go of their notes and sound again after). */
#include "dd_core.h"
#include <string.h>

uint32_t dd_seq_bar_ticks(const struct dd_seq *q)
{
    unsigned beats = q->preset->beats_per_bar ? q->preset->beats_per_bar : 4U;
    return beats * DD_PPQN;
}

static uint32_t track_seed(const struct dd_seq *q, unsigned i)
{
    return q->seed * 2654435761U + i + 1U;
}

void dd_seq_init(struct dd_seq *q, struct dd_preset *p, uint32_t seed)
{
    memset(q, 0, sizeof *q);
    q->preset = p;
    q->seed = seed ? seed : 1U;
    q->mod_all = 1;
    dd_harmony_init(&q->harmony, &p->harmony);
    dd_mod_start(q);
    dd_mod_refresh(q);
}

void dd_seq_start(struct dd_seq *q)
{
    q->tick = 0;
    q->resync = 0;
    dd_mod_start(q);
    for (unsigned i = 0; i < DD_TRACKS; ++i) {
        q->human[i] = track_seed(q, i) ^ 0x2545f491U;
        dd_motif_reset(&q->motif[i], 0, track_seed(q, i));
        dd_pad_reset(&q->pad[i], track_seed(q, i) ^ 0x5a5a5a5aU);
        dd_drone_reset(&q->drone[i]);
        q->motif[i].running = q->preset->track[i].play;
        q->was_playing[i] = q->preset->track[i].play;
        q->was_engine[i] = q->preset->track[i].engine;
    }
}

void dd_seq_track_resume(struct dd_seq *q, unsigned track)
{
    if (track >= DD_TRACKS) return;
    uint32_t bar = dd_seq_bar_ticks(q);
    uint32_t next = (q->tick + bar - 1U) / bar * bar; /* this tick if it's a downbeat */
    q->motif[track].next_tick = next;
    q->motif[track].running = 1;
}

void dd_seq_resync(struct dd_seq *q) { q->resync = 1; }

void dd_seq_load(struct dd_seq *q)
{
    dd_harmony_apply(&q->harmony, &q->preset->harmony);
    dd_song_off(q);
    q->resync = 0;
    for (unsigned i = 0; i < DD_TRACKS; ++i) {
        const struct dd_track *t = &q->preset->track[i];
        dd_pad_reset(&q->pad[i], track_seed(q, i) ^ 0x5a5a5a5aU);
        dd_drone_reset(&q->drone[i]);
        dd_motif_reset(&q->motif[i], 0, track_seed(q, i));
        q->motif[i].running = 0;
        if (t->play) dd_seq_track_resume(q, i); /* from the top, at the next bar */
        q->was_playing[i] = t->play;
        q->was_engine[i] = t->engine;
    }
    memset(q->mod.cc_sent, 0xff, sizeof q->mod.cc_sent);
    dd_mod_clear(q); /* the old preset's offsets don't carry over */
}

void dd_seq_forget(struct dd_seq *q, unsigned track)
{
    if (track >= DD_TRACKS) return;
    dd_pad_forget(&q->pad[track]);
    dd_drone_forget(&q->drone[track]);
}

/* Turn off what a PAD or DRONE HOLD is holding (engine changed). */
static void release_held(struct dd_seq *q, unsigned i, struct dd_held *held, dd_note_sink sink, void *context)
{
    dd_held_move(held, 0, 0, q->tick, 0, 0, i, 0, sink, context);
}

/* PAD and DRONE note-ons get the track's humanize. */
struct human {
    dd_note_sink sink;
    void *context;
    unsigned amount;
    uint32_t *rng;
};

static void human_sink(void *context, const struct dd_note *n)
{
    struct human *h = context;
    if (!n->velocity || !h->amount) {
        h->sink(h->context, n);
        return;
    }
    struct dd_note m = *n;
    m.velocity = (uint8_t)dd_humanize(n->velocity, h->amount, h->rng);
    h->sink(h->context, &m);
}

static void discard(void *context, const struct dd_note *n)
{
    (void)context;
    (void)n;
}

int dd_seq_run_tick(struct dd_seq *q, dd_note_sink sink, void *context)
{
    uint32_t bar = dd_seq_bar_ticks(q);
    dd_mod_tick(q, context);
    int changed = dd_song_tick(q); /* a step lands on its own tick */
    changed |= dd_harmony_quantize_tick(&q->harmony, q->tick, bar);
    int resync = q->resync && q->tick % bar == 0;
    if (resync) q->resync = 0;
    for (unsigned i = 0; i < DD_TRACKS; ++i) {
        const struct dd_track *base = &q->preset->track[i];
        const struct dd_track *t = &q->eff[i];
        if (base->engine != q->was_engine[i]) {
            /* A new engine: stop the old one's held notes; a motif joins at
             * the next bar. */
            release_held(q, i, &q->pad[i].held, sink, context);
            release_held(q, i, &q->drone[i].held, sink, context);
            dd_pad_reset(&q->pad[i], track_seed(q, i) ^ 0x5a5a5a5aU);
            dd_drone_reset(&q->drone[i]);
            if (base->engine == DD_MOTIF && base->play) dd_seq_track_resume(q, i);
            q->was_engine[i] = base->engine;
        }
        if (base->play != q->was_playing[i]) {
            /* Paused motifs keep their place and resume at the next bar
             * (§5.4). PAD and DRONE play again when next due (their notes
             * were stopped by whoever paused the track). */
            if (base->play) dd_seq_track_resume(q, i);
            else q->motif[i].running = 0;
            dd_seq_forget(q, i);
            q->was_playing[i] = base->play;
        }
        if (!base->play) continue;
        int silent = q->mod.silent[i];
        if (silent && base->engine != DD_MOTIF) {
            /* Let go of what PAD or DRONE holds; it sounds again once the
             * gate opens (the voicing is due again at once). */
            if (q->pad[i].held.count || q->drone[i].held.count) {
                release_held(q, i, &q->pad[i].held, sink, context);
                release_held(q, i, &q->drone[i].held, sink, context);
                dd_seq_forget(q, i);
            }
            continue;
        }
        struct human hs = {sink, context, t->humanize, &q->human[i]};
        switch (base->engine) {
        case DD_PAD: dd_pad_tick(&q->pad[i], t, i, &q->harmony, q->tick, bar, human_sink, &hs); break;
        case DD_DRONE: dd_drone_tick(&q->drone[i], t, i, &q->harmony, q->tick, bar, human_sink, &hs); break;
        default:
            if (resync) dd_motif_reset(&q->motif[i], q->tick, track_seed(q, i));
            dd_motif_tick(&q->motif[i], t, i, &q->harmony, &q->noise, q->tick, bar, silent ? discard : sink,
                          context);
            break;
        }
    }
    ++q->tick;
    return changed;
}
