/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * User patterns and rhythms 25..64 (design §5.4, H.3). Pure C: no SDK calls.
 * dd_library_defaults also resets the chord sequences (chordseq.c).
 *
 * Library bodies hold no names: a user item is always called "USER nn". */
#include "dd_core.h"
#include <string.h>

struct dd_pattern dd_user_patterns[DD_USER_ITEMS];
struct dd_rhythm dd_user_rhythms[DD_USER_ITEMS];
static int ready;

enum { VERSION = 1, PATTERN_VALUE_MAX = 64 };

static void user_name(char *out, unsigned number)
{
    memcpy(out, "USER ", 5);
    out[5] = (char)('0' + number / 10U);
    out[6] = (char)('0' + number % 10U);
    out[7] = 0;
}

/* A user pattern starts as a plain run up the pool: 1..8 over the chord. */
void dd_pattern_default(unsigned number, struct dd_pattern *p)
{
    memset(p, 0, sizeof *p);
    user_name(p->name, number);
    p->pool = DD_POOL_CHORD;
    p->length = 8;
    for (unsigned k = 0; k < DD_PATTERN_STEPS; ++k) p->value[k] = (uint8_t)(k % 8U + 1U);
}

/* A user rhythm starts as 8 even beats at velocity 100. */
void dd_rhythm_default(unsigned number, struct dd_rhythm *r)
{
    memset(r, 0, sizeof *r);
    user_name(r->name, number);
    r->type = DD_RHYTHM_NORMAL;
    r->length = 8;
    for (unsigned k = 0; k < 8U; ++k) r->beat[k] = 100;
    r->hits = 3;
    r->velocity = 100;
}

void dd_library_defaults(void)
{
    for (unsigned i = 0; i < DD_USER_ITEMS; ++i) {
        dd_pattern_default(DD_USER_FIRST + i, &dd_user_patterns[i]);
        dd_rhythm_default(DD_USER_FIRST + i, &dd_user_rhythms[i]);
    }
    dd_chord_seq_defaults();
    ready = 1;
}

struct dd_pattern *dd_user_pattern(unsigned number)
{
    if (!ready) dd_library_defaults();
    return number >= DD_USER_FIRST && number <= DD_LIBRARY_LAST ? &dd_user_patterns[number - DD_USER_FIRST] : 0;
}

struct dd_rhythm *dd_user_rhythm(unsigned number)
{
    if (!ready) dd_library_defaults();
    return number >= DD_USER_FIRST && number <= DD_LIBRARY_LAST ? &dd_user_rhythms[number - DD_USER_FIRST] : 0;
}

/* ---- Bodies ------------------------------------------------------------------- */
void dd_pattern_library_encode(uint8_t out[DD_PATTERN_LIBRARY_BODY])
{
    if (!ready) dd_library_defaults();
    out[0] = VERSION;
    for (unsigned i = 0; i < DD_USER_ITEMS; ++i) {
        uint8_t *e = out + 1U + i * DD_PATTERN_ENTRY;
        /* Clamped, so a body we write always decodes. */
        const struct dd_pattern *p = &dd_user_patterns[i];
        e[0] = p->pool < DD_POOLS ? p->pool : DD_POOL_CHORD;
        e[1] = p->length < 1U ? 1U : p->length > DD_PATTERN_STEPS ? DD_PATTERN_STEPS : p->length;
        for (unsigned k = 0; k < DD_PATTERN_STEPS; ++k)
            e[2 + k] = p->value[k] > PATTERN_VALUE_MAX ? PATTERN_VALUE_MAX : p->value[k];
    }
}

static int pattern_entry_ok(const uint8_t *e)
{
    if (e[0] >= DD_POOLS || e[1] < 1U || e[1] > DD_PATTERN_STEPS) return 0;
    for (unsigned k = 0; k < DD_PATTERN_STEPS; ++k)
        if (e[2 + k] > PATTERN_VALUE_MAX) return 0;
    return 1;
}

int dd_pattern_library_decode(const uint8_t *b, unsigned n)
{
    if (n != DD_PATTERN_LIBRARY_BODY || b[0] != VERSION) return -1;
    for (unsigned i = 0; i < DD_USER_ITEMS; ++i)
        if (!pattern_entry_ok(b + 1U + i * DD_PATTERN_ENTRY)) return -1;
    for (unsigned i = 0; i < DD_USER_ITEMS; ++i) {
        const uint8_t *e = b + 1U + i * DD_PATTERN_ENTRY;
        struct dd_pattern *p = &dd_user_patterns[i];
        user_name(p->name, DD_USER_FIRST + i);
        p->pool = e[0];
        p->length = e[1];
        memcpy(p->value, e + 2, DD_PATTERN_STEPS);
    }
    ready = 1;
    return 0;
}

void dd_rhythm_library_encode(uint8_t out[DD_RHYTHM_LIBRARY_BODY])
{
    if (!ready) dd_library_defaults();
    out[0] = VERSION;
    for (unsigned i = 0; i < DD_USER_ITEMS; ++i) {
        uint8_t *e = out + 1U + i * DD_RHYTHM_ENTRY;
        const struct dd_rhythm *r = &dd_user_rhythms[i];
        /* Clamped, so a body we write always decodes. */
        unsigned length = r->length < 1U ? 1U : r->length > DD_RHYTHM_BEATS ? DD_RHYTHM_BEATS : r->length;
        memset(e, 0, DD_RHYTHM_ENTRY);
        e[0] = r->type == DD_RHYTHM_EUCLID ? DD_RHYTHM_EUCLID : DD_RHYTHM_NORMAL;
        e[1] = (uint8_t)length;
        if (e[0] == DD_RHYTHM_EUCLID) {
            e[2] = (uint8_t)(r->hits > length ? length : r->hits);
            e[3] = (uint8_t)(r->rotate % length);
            e[4] = r->velocity < 1U ? 1U : r->velocity > 127U ? 127U : r->velocity;
        } else {
            for (unsigned k = 0; k < DD_RHYTHM_BEATS; ++k)
                e[2 + k] = r->beat[k] <= 127U || r->beat[k] == DD_TIE ? r->beat[k] : 127U;
        }
    }
}

static int rhythm_entry_ok(const uint8_t *e)
{
    unsigned length = e[1];
    if (e[0] > DD_RHYTHM_EUCLID || length < 1U || length > DD_RHYTHM_BEATS) return 0;
    if (e[0] == DD_RHYTHM_EUCLID)
        return e[2] <= length && e[3] < length && e[4] >= 1U && e[4] <= 127U;
    for (unsigned k = 0; k < DD_RHYTHM_BEATS; ++k)
        if (e[2 + k] > 127U && e[2 + k] != DD_TIE) return 0;
    return 1;
}

int dd_rhythm_library_decode(const uint8_t *b, unsigned n)
{
    if (n != DD_RHYTHM_LIBRARY_BODY || b[0] != VERSION) return -1;
    for (unsigned i = 0; i < DD_USER_ITEMS; ++i)
        if (!rhythm_entry_ok(b + 1U + i * DD_RHYTHM_ENTRY)) return -1;
    for (unsigned i = 0; i < DD_USER_ITEMS; ++i) {
        const uint8_t *e = b + 1U + i * DD_RHYTHM_ENTRY;
        struct dd_rhythm *r = &dd_user_rhythms[i];
        unsigned number = DD_USER_FIRST + i;
        dd_rhythm_default(number, r);
        r->type = e[0];
        r->length = e[1];
        if (r->type == DD_RHYTHM_EUCLID) {
            memset(r->beat, 0, DD_RHYTHM_BEATS);
            r->hits = e[2];
            r->rotate = e[3];
            r->velocity = e[4];
        } else {
            memcpy(r->beat, e + 2, DD_RHYTHM_BEATS);
        }
    }
    ready = 1;
    return 0;
}
