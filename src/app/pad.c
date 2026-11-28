/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * PAD engine (design §5.2, Appendix B) and the held-note set it shares with
 * DRONE HOLD. Pure C: no SDK calls. */
#include "dd_core.h"
#include <string.h>

const char *const dd_spread_names[DD_SPREADS] = {"CLOSE", "OPEN", "R+CLOSE", "R+5THS", "R+3/7", "SPARSE"};
const char *const dd_strum_names[DD_STRUMS] = {"OFF", "1/32", "1/16", "1/8T", "1/8", "1/4T", "1/4"};
const uint8_t dd_strum_ticks[DD_STRUMS] = {0, DD_PPQN / 8U, DD_PPQN / 4U, DD_PPQN / 3U, DD_PPQN / 2U,
                                           DD_PPQN * 2U / 3U, DD_PPQN};
const char *const dd_pad_quantize_names[DD_PAD_QUANTIZES] = {"OFF", "1/8", "1/4", "BAR"};
const char *const dd_retrigger_names[DD_RETRIGGERS] = {"OFF", "1/4", "1/2", "BAR"};

static int contains(const uint8_t *notes, unsigned n, unsigned note)
{
    for (unsigned i = 0; i < n; ++i)
        if (notes[i] == note) return 1;
    return 0;
}

/* ---- Held notes ------------------------------------------------------------ */
void dd_held_move(struct dd_held *held, const uint8_t *want, unsigned n, uint32_t tick, unsigned strum,
                  unsigned velocity, unsigned track, int all, dd_note_sink sink, void *context)
{
    struct dd_note note;
    memset(&note, 0, sizeof note);
    note.track = (uint8_t)track;
    note.length = DD_NOTE_HOLD;

    /* Offs first: they sort before ons at the same time. A note whose
     * strummed note-on is still ahead is stopped just after it starts. */
    unsigned keep = 0;
    for (unsigned i = 0; i < held->count; ++i) {
        if (!all && contains(want, n, held->note[i])) {
            held->note[keep] = held->note[i];
            held->on_tick[keep] = held->on_tick[i];
            ++keep;
            continue;
        }
        note.pitch = held->note[i];
        note.velocity = 0;
        note.tick = (int32_t)(held->on_tick[i] - tick) >= 0 ? held->on_tick[i] + 1U : tick;
        sink(context, &note);
    }
    held->count = (uint8_t)keep;

    unsigned joining = 0;
    for (unsigned j = 0; j < n; ++j)
        if (!contains(held->note, keep, want[j])) ++joining;
    unsigned k = 0;
    for (unsigned j = 0; j < n && held->count < DD_PAD_NOTES; ++j) {
        if (contains(held->note, keep, want[j])) continue;
        note.pitch = want[j];
        note.velocity = (uint8_t)(velocity ? velocity : 1U);
        note.tick = tick + (joining ? strum * k / joining : 0U);
        ++k;
        sink(context, &note);
        held->note[held->count] = want[j];
        held->on_tick[held->count] = note.tick;
        ++held->count;
    }
}

static int same_set(const struct dd_held *held, const uint8_t *want, unsigned n)
{
    if (held->count != n) return 0;
    for (unsigned j = 0; j < n; ++j)
        if (!contains(held->note, held->count, want[j])) return 0;
    return 1;
}

/* ---- Voicing (Appendix B) ---------------------------------------------------- */
static void sort(uint8_t *v, unsigned n)
{
    for (unsigned i = 1; i < n; ++i) {
        uint8_t x = v[i];
        unsigned j = i;
        while (j && v[j - 1U] > x) { v[j] = v[j - 1U]; --j; }
        v[j] = x;
    }
}

static unsigned nearest_index(const uint8_t *pool, unsigned size, unsigned note)
{
    unsigned best = 0, best_d = 255;
    for (unsigned i = 0; i < size; ++i) {
        unsigned d = pool[i] > note ? pool[i] - note : note - pool[i];
        if (d < best_d) { best = i; best_d = d; } /* ties keep the lower note */
    }
    return best;
}

/* First index of a window of n pool notes holding index c. */
static unsigned window_start(unsigned size, unsigned c, unsigned n, unsigned below)
{
    if (n >= size) return 0;
    unsigned lo = c >= below ? c - below : 0;
    if (lo + n > size) lo = size - n;
    return lo;
}

/* CLOSE (B): the n pool notes nearest pool[c], taking the next note above,
 * then below, in turn. With `prev` (n notes), Chord Invert: of the windows
 * that hold pool[c], the one whose notes move least from prev. */
static unsigned close_notes(const uint8_t *pool, unsigned size, unsigned c, unsigned n, const uint8_t *prev,
                            unsigned prev_n, uint8_t *out)
{
    if (!size || !n) return 0;
    if (n > size) n = size;
    unsigned lo = window_start(size, c, n, (n - 1U) / 2U);
    if (prev && prev_n == n) {
        unsigned best = ~0U;
        for (unsigned below = 0; below < n; ++below) {
            unsigned start = window_start(size, c, n, below), cost = 0;
            for (unsigned i = 0; i < n; ++i)
                cost += pool[start + i] > prev[i] ? pool[start + i] - prev[i] : prev[i] - pool[start + i];
            if (cost < best || (cost == best && start == lo)) { best = cost; lo = start; }
        }
    }
    memcpy(out, pool + lo, n);
    return n;
}

/* The highest note of pitch class pc at or below `note`, or the lowest one
 * above it if there is none. */
static unsigned pc_at_or_below(unsigned pc, int note)
{
    int r = note - (((note - (int)pc) % 12) + 12) % 12;
    if (r < 0) r += 12;
    return (unsigned)r;
}

unsigned dd_pad_voicing(struct dd_pad_state *s, const struct dd_pad *p, const struct dd_harmony *h,
                        uint8_t out[DD_PAD_NOTES])
{
    const uint8_t *pool = h->chord_pool;
    unsigned size = h->chord_pool_size;
    if (!size) return 0;
    unsigned n = p->range < 1U ? 1U : p->range > DD_PAD_NOTES ? DD_PAD_NOTES : p->range;
    unsigned position = p->position > 100U ? 100U : p->position;
    unsigned centre_note = 24U + (position * 84U + 50U) / 100U;
    unsigned c = nearest_index(pool, size, centre_note);
    unsigned centre = pool[c];
    unsigned root = h->chord_root;
    unsigned fifth_iv = h->chord_size > 2U ? (unsigned)(h->chord[2] - h->chord[0]) : 7U;
    unsigned fifth = (root + fifth_iv) % 12U;
    const uint8_t *prev = h->now.invert ? s->close : 0;

    uint8_t v[2U * DD_PAD_NOTES], tmp[2U * DD_PAD_NOTES];
    unsigned k = 0;
    switch (p->spread) {
    case DD_SPREAD_OPEN: {
        unsigned m = close_notes(pool, size, c, 2U * n, prev, s->close_count, tmp);
        memcpy(s->close, tmp, m);
        s->close_count = (uint8_t)m;
        for (unsigned i = 0; i < m; i += 2U) v[k++] = tmp[i];
        break;
    }
    case DD_SPREAD_ROOT_CLOSE: {
        unsigned m = close_notes(pool, size, c, n - 1U, prev, s->close_count, tmp);
        memcpy(s->close, tmp, m);
        s->close_count = (uint8_t)m;
        int below = (m ? (int)tmp[0] : (int)centre + 1) - 1;
        unsigned r = pc_at_or_below(root, below);
        v[k++] = (uint8_t)r;
        for (unsigned i = 0; i < m; ++i)
            if (tmp[i] != r) v[k++] = tmp[i];
        break;
    }
    case DD_SPREAD_ROOT_5THS: {
        unsigned r = pc_at_or_below(root, (int)centre - 12);
        v[k++] = (uint8_t)r;
        if (n >= 2U && r + fifth_iv <= 127U) v[k++] = (uint8_t)(r + fifth_iv);
        unsigned m = n > 2U ? close_notes(pool, size, c, n - 2U, prev, s->close_count, tmp) : 0U;
        memcpy(s->close, tmp, m);
        s->close_count = (uint8_t)m;
        for (unsigned i = 0; i < m; ++i)
            if (tmp[i] > v[k - 1U]) v[k++] = tmp[i];
        break;
    }
    case DD_SPREAD_ROOT_37: {
        /* Guide tones: the 3rd (or the sus note) and the 7th; a chord
         * without a 7th uses its 5th, a 6TH chord its 6th. */
        unsigned g1 = (h->chord_root + h->chord[1] - h->chord[0]) % 12U;
        unsigned g2 = h->chord_size > 3U ? (h->chord_root + h->chord[3] - h->chord[0]) % 12U : fifth;
        uint8_t guide[128];
        unsigned gs = 0;
        for (unsigned i = 0; i < size; ++i)
            if (pool[i] % 12U == g1 || pool[i] % 12U == g2) guide[gs++] = pool[i];
        unsigned r = pc_at_or_below(root, (int)centre - 12);
        v[k++] = (uint8_t)r;
        unsigned m = n > 1U ? close_notes(guide, gs, nearest_index(guide, gs, centre), n - 1U, prev,
                                          s->close_count, tmp) : 0U;
        memcpy(s->close, tmp, m);
        s->close_count = (uint8_t)m;
        for (unsigned i = 0; i < m; ++i)
            if (tmp[i] > r) v[k++] = tmp[i];
        break;
    }
    default: { /* CLOSE, SPARSE */
        k = close_notes(pool, size, c, n, prev, s->close_count, v);
        memcpy(s->close, v, k);
        s->close_count = (uint8_t)k;
        if (p->spread == DD_SPREAD_SPARSE && k) {
            unsigned kept = 0;
            for (unsigned i = 0; i < k; ++i)
                if (dd_rand(&s->rng) % 100U < 70U) tmp[kept++] = v[i];
            if (!kept) tmp[kept++] = v[dd_rand(&s->rng) % k];
            memcpy(v, tmp, kept);
            k = kept;
        }
        break;
    }
    }

    /* Low register rule: below C3 only root and fifth, below C2 only the
     * root. Each dropped note is replaced by the next allowed pool note
     * above the voicing, up to MIDI 108. */
    unsigned kept = 0, dropped = 0, top = 0;
    for (unsigned i = 0; i < k; ++i) {
        unsigned note = v[i], pc = note % 12U;
        if (note > top) top = note;
        int ok = note >= 48U || (note >= 36U ? pc == root || pc == fifth : pc == root);
        if (ok && !contains(v, kept, (uint8_t)note)) v[kept++] = (uint8_t)note;
        else if (!ok) ++dropped;
    }
    for (unsigned i = 0; i < size && dropped; ++i) {
        unsigned note = pool[i], pc = note % 12U;
        if (note <= top || note > 108U) continue;
        int ok = note >= 48U || (note >= 36U ? pc == root || pc == fifth : pc == root);
        if (!ok || contains(v, kept, (uint8_t)note) || kept >= DD_PAD_NOTES) continue;
        v[kept++] = (uint8_t)note;
        top = note;
        --dropped;
    }
    if (kept > DD_PAD_NOTES) kept = DD_PAD_NOTES;
    sort(v, kept);
    memcpy(out, v, kept);
    return kept;
}

/* ---- Engine ------------------------------------------------------------------- */
void dd_pad_reset(struct dd_pad_state *s, uint32_t seed)
{
    memset(s, 0, sizeof *s);
    s->rng = seed ? seed : 1U;
}

void dd_pad_forget(struct dd_pad_state *s)
{
    s->held.count = 0;
    s->pending = s->want_count != 0;
}

void dd_pad_tick(struct dd_pad_state *s, const struct dd_track *t, unsigned track, const struct dd_harmony *h,
                 uint32_t tick, uint32_t bar_ticks, dd_note_sink sink, void *context)
{
    const struct dd_pad *p = &t->pad;
    if (!s->built || s->serial != h->serial || s->seen.position != p->position || s->seen.range != p->range ||
        s->seen.spread != p->spread) {
        s->want_count = (uint8_t)dd_pad_voicing(s, p, h, s->want);
        s->serial = h->serial;
        s->seen = *p;
        s->built = 1;
        s->pending = !same_set(&s->held, s->want, s->want_count);
    }
    unsigned strum = p->strum < DD_STRUMS ? dd_strum_ticks[p->strum] : 0U;
    static const uint8_t grid[DD_PAD_QUANTIZES] = {1, DD_PPQN / 2U, DD_PPQN, 0};
    uint32_t q = p->quantize == DD_PQ_BAR ? bar_ticks : p->quantize < DD_PAD_QUANTIZES ? grid[p->quantize] : 1U;
    if (s->pending && (q <= 1U || tick % q == 0)) {
        dd_held_move(&s->held, s->want, s->want_count, tick, strum, t->velocity, track, 0, sink, context);
        s->pending = 0;
        return;
    }
    static const uint16_t pulse[DD_RETRIGGERS] = {0, DD_PPQN, 2U * DD_PPQN, 0};
    uint32_t r = p->retrigger == DD_RETRIG_BAR ? bar_ticks : p->retrigger < DD_RETRIGGERS ? pulse[p->retrigger] : 0U;
    if (r && tick % r == 0 && s->held.count && !s->pending)
        dd_held_move(&s->held, s->want, s->want_count, tick, strum, t->velocity, track, 1, sink, context);
}
