/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * Pattern and Rhythm editors (ARP), design §9.5.
 *
 * KNOB 1 picks the number (1..64). User items 25..64 are edited in place,
 * so tracks using them change as you edit; REC twice saves the library to
 * Flash. Factory items 1..24 can't be changed: REC twice copies one to the
 * SAVE> number (KNOB 4) and opens the copy. SELECT moves along the steps,
 * ALGORITHM (coarse) and OCT-/OCT+ (fine) change the value under the cursor.
 * The USED BY line lists the presets whose MOTIF tracks use this number. */
#include "doodler.h"
#include <string.h>

enum { BAR_COL = 2, VALUE_MAX = 32 };

static unsigned number = DD_USER_FIRST, target = DD_USER_FIRST, cursor;
static struct ui_confirm save;
static char message[UI_COLUMNS + 1];
static uint32_t message_at;

static int user(unsigned n) { return n >= DD_USER_FIRST && n <= DD_LIBRARY_LAST; }

static void put2(char *out, unsigned v)
{
    out[0] = (char)('0' + v / 10U);
    out[1] = (char)('0' + v % 10U);
    out[2] = 0;
}

static void header(const char *kind, const char *name, int rhythm)
{
    char t[UI_COLUMNS + 1];
    strcpy(t, kind);
    strcat(t, " ");
    put2(t + strlen(t), number);
    ui_header(t, 11);
    char n[10];
    strncpy(n, name, 8);
    n[8] = 0;
    ui_print_colors(0, 11, n, user(number) ? UI_WHITE : UI_DIM, UI_PANEL);
    for (unsigned c = 11U + (unsigned)strlen(n); c < 19U; ++c) ui_print_colors(0, c, " ", UI_WHITE, UI_PANEL);
    ui_print_colors(0, 19, user(number) && dd_store_library_dirty(rhythm ? 1U : 0U) ? "*" : " ", UI_AMBER,
                    UI_PANEL);
}

/* "USED BY P00 P03 EDIT +2", or "USED BY: none". */
static void used_by(unsigned row, int rhythm)
{
    uint32_t who = dd_store_used_by(rhythm, number);
    char line[UI_COLUMNS + 1] = "USED BY";
    if (!who) {
        strcat(line, ": none");
    } else {
        unsigned shown = 0, more = 0;
        for (unsigned p = 0; p <= DD_STORE_EDIT_BIT; ++p) {
            if (!((who >> p) & 1U)) continue;
            if (shown < 3U) {
                char item[6] = " P";
                if (p == DD_STORE_EDIT_BIT) strcpy(item, " EDIT");
                else put2(item + 2, p);
                strcat(line, item);
                ++shown;
            } else {
                ++more;
            }
        }
        if (more) {
            char m[8] = " +";
            dd_format_uint(m + 2, more);
            strcat(line, m);
        }
    }
    ui_print(row, 0, line, UI_DIM);
    ui_clear_to_end(row, (unsigned)strlen(line));
}

static void footer(const struct ui_input *in)
{
    const char *text = save.armed ? "REC AGAIN TO SAVE" : user(number) ? "REC: SAVE LIBRARY" : "REC: COPY TO SAVE>";
    uint16_t color = save.armed ? UI_AMBER : UI_DIM;
    if (message[0] && in->now - message_at < 3000U) { text = message; color = UI_GREEN; }
    ui_print(14, 0, text, color);
    ui_clear_to_end(14, (unsigned)strlen(text));
}

static void knob_line(unsigned row, unsigned col, const char *knob, const char *value, int editable)
{
    ui_print(row, col, knob, UI_ORANGE);
    ui_print(row, col + 3U, value, editable ? UI_BLUE : UI_DIM);
    ui_clear_to_end(row, col + 3U + (unsigned)strlen(value));
}

static void common_input(const struct ui_input *in, unsigned *n)
{
    int k1 = in->encoders[ENC_KNOB1], k4 = in->encoders[ENC_KNOB4];
    if (k1) {
        int v = (int)*n + k1;
        *n = (unsigned)(v < 1 ? 1 : v > (int)DD_LIBRARY_LAST ? (int)DD_LIBRARY_LAST : v);
        if (user(*n)) target = *n;
        save.armed = 0;
    }
    if (k4) {
        int v = (int)target + k4;
        target = (unsigned)(v < (int)DD_USER_FIRST ? (int)DD_USER_FIRST : v > (int)DD_LIBRARY_LAST ? (int)DD_LIBRARY_LAST : v);
    }
}

/* REC twice: copy to the target if it isn't this one, then save the library. */
static void save_input(const struct ui_input *in, int rhythm)
{
    if ((in->pressed & UI_BUTTON(BTN_REC)) && ui_confirm_press(&save, 1, in->now)) {
        if (target != number) {
            char *name;
            if (rhythm) {
                *dd_user_rhythm(target) = *dd_rhythm(number);
                name = dd_user_rhythm(target)->name;
            } else {
                *dd_user_pattern(target) = *dd_pattern(number);
                name = dd_user_pattern(target)->name;
            }
            memcpy(name, "USER ", 5); /* the copy is named for its slot */
            put2(name + 5, target);
            number = target;
        }
        int r = dd_store_library_save(rhythm ? 1U : 0U);
        strcpy(message, r == 0 ? "SAVED TO FLASH" : "FLASH ERROR");
        message_at = in->now;
    }
    (void)ui_confirm_press(&save, 0, in->now);
    ui_led(BTN_REC, ui_confirm_led(&save, in->now, 0));
}

/* ---- Pattern Editor ---------------------------------------------------------------- */
static void pattern_enter(void)
{
    ui_clear();
    save.armed = 0;
    message[0] = 0;
    ui_print(6, 0, "STEP", UI_ORANGE);
    ui_print(6, 9, "VALUE", UI_ORANGE);
}

static void pattern_update(const struct ui_input *in, int redraw)
{
    common_input(in, &number);
    const struct dd_pattern *p = dd_pattern(number);
    struct dd_pattern *w = dd_user_pattern(number);
    if (cursor >= p->length) cursor = p->length - 1U;
    cursor = ui_focus_move(cursor, p->length, in);
    if (w) {
        int k2 = in->encoders[ENC_KNOB2], k3 = in->encoders[ENC_KNOB3], d = ui_step(in);
        if (k2) w->pool = (uint8_t)(((int)w->pool + k2 % 3 + 3) % 3);
        if (k3) {
            int len = (int)w->length + k3;
            w->length = (uint8_t)(len < 1 ? 1 : len > (int)DD_PATTERN_STEPS ? (int)DD_PATTERN_STEPS : len);
        }
        if (d) {
            int v = (int)w->value[cursor] + d;
            w->value[cursor] = (uint8_t)(v < 0 ? 0 : v > VALUE_MAX ? VALUE_MAX : v);
        }
    }
    save_input(in, 0);
    if (!redraw) return;

    header("PATTERN", p->name, 0);
    char v[12];
    put2(v, number);
    knob_line(1, 0, "K1 ", v, 1);
    knob_line(1, 10, "K2 ", dd_pool_names[p->pool], w != 0);
    dd_format_uint(v, p->length);
    knob_line(2, 0, "K3 ", v, w != 0);
    strcpy(v, "SAVE>");
    put2(v + 5, target);
    knob_line(2, 10, "K4 ", v, 1);

    /* Bars, two rows high, scaled to the tallest value (at least 16). */
    unsigned top = 16;
    for (unsigned k = 0; k < p->length; ++k)
        if (p->value[k] > top) top = p->value[k];
    for (unsigned k = 0; k < DD_PATTERN_STEPS; ++k) {
        char hi[2] = {' ', 0}, lo[2] = {' ', 0};
        if (k < p->length) {
            unsigned level = (p->value[k] * 14U + top / 2U) / top;
            if (p->value[k] && !level) level = 1;
            if (!p->value[k]) lo[0] = '-';
            else {
                lo[0] = UI_BAR(level > 7U ? 7U : level);
                if (level > 7U) hi[0] = UI_BAR(level - 7U);
            }
        } else {
            lo[0] = '.';
        }
        int at = k == cursor;
        uint16_t ink = k < p->length ? (w ? UI_GREEN : UI_DIM) : UI_DIM, bg = at ? UI_PANEL : UI_BLACK;
        ui_print_colors(3, BAR_COL + k, hi, ink, bg);
        ui_print_colors(4, BAR_COL + k, lo, at ? UI_WHITE : ink, bg);
    }
    dd_format_uint(v, cursor + 1U);
    ui_print(6, 5, v, UI_BLUE);
    ui_clear_to_end(6, 5U + (unsigned)strlen(v));
    ui_print(6, 9, "VALUE", UI_ORANGE);
    if (p->value[cursor]) dd_format_uint(v, p->value[cursor]);
    else strcpy(v, "REST");
    ui_field(6, 15, v, w != 0);
    ui_clear_to_end(6, 15U + (unsigned)strlen(v));
    used_by(8, 0);
    ui_print(10, 0, w ? "SELECT: STEP" : "FACTORY: READ ONLY", UI_DIM);
    ui_clear_to_end(10, w ? 12U : 18U);
    footer(in);
}

/* ---- Rhythm Editor ----------------------------------------------------------------- */
/* Beat values in Appendix G's letters: X loud, x medium, o soft, - rest, _ tie. */
static char beat_char(uint8_t b)
{
    if (b == DD_REST) return '-';
    if (b == DD_TIE) return '_';
    return b >= 105U ? 'X' : b >= 75U ? 'x' : 'o';
}

/* ALGORITHM steps through REST, TIE, 30, 60, 90, 120, 127; OCT-/OCT+ by 1. */
static uint8_t coarse(uint8_t b, int d)
{
    static const uint8_t ladder[] = {DD_REST, DD_TIE, 30, 60, 90, 120, 127};
    int i = 0;
    for (int k = 0; k < 7; ++k)
        if (ladder[k] == b || (b != DD_TIE && b != DD_REST && ladder[k] != DD_TIE && ladder[k] <= b)) i = k;
    i += d;
    return ladder[i < 0 ? 0 : i > 6 ? 6 : i];
}

static unsigned euclid_focus;

static void rhythm_enter(void)
{
    ui_clear();
    save.armed = 0;
    message[0] = 0;
}

static void rhythm_update(const struct ui_input *in, int redraw)
{
    common_input(in, &number);
    const struct dd_rhythm *r = dd_rhythm(number);
    struct dd_rhythm *w = dd_user_rhythm(number);
    unsigned length = r->length ? r->length : 1U;
    int euclid = r->type == DD_RHYTHM_EUCLID;
    if (euclid) euclid_focus = ui_focus_move(euclid_focus, 3, in);
    else {
        if (cursor >= length) cursor = length - 1U;
        cursor = ui_focus_move(cursor, length, in);
    }
    if (w) {
        int k2 = in->encoders[ENC_KNOB2], k3 = in->encoders[ENC_KNOB3];
        int alg = in->encoders[ENC_ALGORITHM], fine = 0;
        if (in->repeat & UI_BUTTON(BTN_OCT_UP)) ++fine;
        if (in->repeat & UI_BUTTON(BTN_OCT_DOWN)) --fine;
        if (k2) w->type = w->type == DD_RHYTHM_EUCLID ? DD_RHYTHM_NORMAL : DD_RHYTHM_EUCLID;
        if (k3) {
            int len = (int)w->length + k3;
            w->length = (uint8_t)(len < 1 ? 1 : len > (int)DD_RHYTHM_BEATS ? (int)DD_RHYTHM_BEATS : len);
            if (w->hits > w->length) w->hits = w->length;
            if (w->rotate >= w->length) w->rotate = (uint8_t)(w->length - 1U);
        }
        int d = alg + fine;
        if (d && w->type == DD_RHYTHM_EUCLID) {
            if (euclid_focus == 0) {
                int h = (int)w->hits + d;
                w->hits = (uint8_t)(h < 0 ? 0 : h > (int)w->length ? (int)w->length : h);
            } else if (euclid_focus == 1) {
                w->rotate = (uint8_t)(((int)w->rotate + d % (int)w->length + (int)w->length) % (int)w->length);
            } else {
                int v = (int)w->velocity + (alg ? alg * 10 : fine);
                w->velocity = (uint8_t)(v < 1 ? 1 : v > 127 ? 127 : v);
            }
        } else if (d) {
            uint8_t *b = &w->beat[cursor];
            if (alg) *b = coarse(*b, alg);
            if (fine) {
                int v = *b == DD_TIE || *b == DD_REST ? (fine > 0 ? 1 : 0) : (int)*b + fine;
                *b = (uint8_t)(v < 0 ? 0 : v > 127 ? 127 : v);
            }
        }
    }
    save_input(in, 1);
    if (!redraw) return;

    r = dd_rhythm(number);
    length = r->length ? r->length : 1U;
    euclid = r->type == DD_RHYTHM_EUCLID;
    header("RHYTHM", r->name, 1);
    char v[12];
    put2(v, number);
    knob_line(1, 0, "K1 ", v, 1);
    knob_line(1, 10, "K2 ", euclid ? "EUCLID" : "NORMAL", w != 0);
    dd_format_uint(v, length);
    knob_line(2, 0, "K3 ", v, w != 0);
    strcpy(v, "SAVE>");
    put2(v + 5, target);
    knob_line(2, 10, "K4 ", v, 1);

    /* The beats as letters, 16 per row. */
    uint8_t beats[DD_RHYTHM_BEATS];
    dd_rhythm_beats(r, beats);
    for (unsigned k = 0; k < DD_RHYTHM_BEATS; ++k) {
        char c[2] = {k < length ? beat_char(beats[k]) : ' ', 0};
        int at = !euclid && k == cursor;
        ui_print_colors(4U + k / 16U, BAR_COL + k % 16U, c, at ? UI_BLACK : (w ? UI_GREEN : UI_DIM),
                        at ? UI_BLUE : UI_BLACK);
    }
    if (euclid) {
        static const char *const labels[3] = {"HITS", "ROTATE", "VELOCITY"};
        const unsigned values[3] = {r->hits, r->rotate, r->velocity};
        for (unsigned i = 0; i < 3U; ++i) {
            ui_print(7U + i, 0, labels[i], UI_ORANGE);
            ui_clear_to_end(7U + i, (unsigned)strlen(labels[i]));
            dd_format_uint(v, values[i]);
            ui_field(7U + i, 10, v, w && euclid_focus == i);
            ui_clear_to_end(7U + i, 10U + (unsigned)strlen(v));
        }
    } else {
        char line[UI_COLUMNS + 1] = "BEAT ";
        dd_format_uint(line + 5, cursor + 1U);
        ui_print(7, 0, line, UI_ORANGE);
        ui_clear_to_end(7, (unsigned)strlen(line));
        uint8_t b = r->beat[cursor];
        if (b == DD_REST) strcpy(v, "REST");
        else if (b == DD_TIE) strcpy(v, "TIE");
        else dd_format_uint(v, b);
        ui_print(7, 9, "VEL", UI_ORANGE);
        ui_field(7, 13, v, w != 0);
        ui_clear_to_end(7, 13U + (unsigned)strlen(v));
        ui_clear_to_end(8, 0);
        ui_clear_to_end(9, 0);
    }
    used_by(11, 1);
    footer(in);
}

const struct ui_page pattern_page = {pattern_enter, pattern_update, 0, 0};
const struct ui_page rhythm_page = {rhythm_enter, rhythm_update, 0, 0};
