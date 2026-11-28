/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * Time-ordered event queue (design §8.2): a binary min-heap on due time.
 * Events due at the same time come out as RAW (clock), then note-offs, then
 * note-ons, so a repeated pitch is never cut by its own previous note-off.
 * Pure C: no SDK calls. */
#include "dd_core.h"

static int before(const struct dd_event *a, const struct dd_event *b)
{
    int32_t d = (int32_t)(a->due - b->due);
    if (d) return d < 0;
    return a->kind < b->kind;
}

void dd_queue_clear(struct dd_queue *q) { q->count = 0; }

unsigned dd_queue_free(const struct dd_queue *q) { return DD_QUEUE - q->count; }

int dd_queue_push(struct dd_queue *q, const struct dd_event *e)
{
    if (q->count >= DD_QUEUE) return -1;
    unsigned i = q->count++;
    while (i) {
        unsigned parent = (i - 1U) / 2U;
        if (!before(e, &q->e[parent])) break;
        q->e[i] = q->e[parent];
        i = parent;
    }
    q->e[i] = *e;
    return 0;
}

const struct dd_event *dd_queue_peek(const struct dd_queue *q)
{
    return q->count ? &q->e[0] : 0;
}

void dd_queue_pop(struct dd_queue *q, struct dd_event *out)
{
    if (!q->count) return;
    *out = q->e[0];
    struct dd_event last = q->e[--q->count];
    unsigned i = 0, n = q->count;
    for (;;) {
        unsigned child = 2U * i + 1U;
        if (child >= n) break;
        if (child + 1U < n && before(&q->e[child + 1U], &q->e[child])) ++child;
        if (!before(&q->e[child], &last)) break;
        q->e[i] = q->e[child];
        i = child;
    }
    if (n) q->e[i] = last;
}

void dd_queue_remove_notes(struct dd_queue *q)
{
    unsigned n = q->count, k = 0;
    q->count = 0;
    for (unsigned i = 0; i < n; ++i)
        if (q->e[i].kind == DD_EV_RAW) {
            struct dd_event e = q->e[i];
            q->e[k++] = e; /* k <= i: never overwrites one not yet read */
        }
    for (unsigned i = 0; i < k; ++i) {
        struct dd_event e = q->e[i];
        (void)dd_queue_push(q, &e); /* re-heap in place: push only reads below count */
    }
}
