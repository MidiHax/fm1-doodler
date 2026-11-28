/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * SAVE pages (design §9.5, §11): Presets, Libraries and SysEx.
 *
 * Presets: SELECT picks a slot, PLAY loads it (twice if the edit buffer has
 * unsaved changes), REC twice saves the edit buffer to it. KNOB 1 moves
 * through the name and KNOB 2 changes the letter.
 * Libraries: SELECT picks patterns, rhythms or chord sequences, REC twice
 * saves, PLAY twice goes back to what's in Flash.
 * SysEx: device ID, requests, and PLAY sends the chosen dump. */
#include "doodler.h"
#include <string.h>

static void put_number(char *out, unsigned v)
{
    out[0] = (char)('0' + v / 10U);
    out[1] = (char)('0' + v % 10U);
    out[2] = 0;
}

/* Header: title, then the current preset with '*' for unsaved edits. */
static void header(const char *title)
{
    ui_header(title, 14);
    char p[6] = "P";
    put_number(p + 1, dd_store_current());
    p[3] = dd_store_dirty() ? '*' : ' ';
    p[4] = 0;
    ui_print_colors(0, 15, p, UI_WHITE, UI_PANEL);
}

static char message[UI_COLUMNS + 1];
static uint16_t message_color;
static uint32_t message_at;

static void say(const char *text, uint16_t color, uint32_t now)
{
    strncpy(message, text, UI_COLUMNS);
    message[UI_COLUMNS] = 0;
    message_color = color;
    message_at = now;
}

/* The result of a Flash write: "SAVED P03 38MS" or the error. */
static void say_result(const char *what, int r, uint32_t now)
{
    char text[24];
    if (r) {
        strcpy(text, r == -6 ? "NO FLASH STORAGE" : "FLASH ERROR ");
        if (r != -6) {
            char n[12];
            dd_format_uint(n, (uint32_t)-r);
            strcat(text, "-");
            strcat(text, n);
        }
        say(text, UI_RED, now);
        return;
    }
    strcpy(text, what);
    char ms[12];
    dd_format_uint(ms, dd_store_write_ms());
    strcat(text, " ");
    strcat(text, ms);
    strcat(text, "MS");
    say(text, UI_GREEN, now);
}

/* Row 14: a message for 3 s, else the hint. */
static void footer(const char *hint, uint32_t now, int armed, const char *armed_text)
{
    if (armed) {
        ui_print(14, 0, armed_text, UI_AMBER);
        ui_clear_to_end(14, (unsigned)strlen(armed_text));
    } else if (message[0] && now - message_at < 3000U) {
        ui_print(14, 0, message, message_color);
        ui_clear_to_end(14, (unsigned)strlen(message));
    } else {
        message[0] = 0;
        ui_print(14, 0, hint, UI_DIM);
        ui_clear_to_end(14, (unsigned)strlen(hint));
    }
}

/* ---- Presets ------------------------------------------------------------------ */
enum { LIST_TOP = 3, LIST_ROWS = 10 };
static unsigned cursor = 1, scroll, name_at;
static struct ui_confirm save_confirm, load_confirm;
static const char name_chars[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-";

static void presets_enter(void)
{
    ui_clear();
    dd_keys_capture_play(1);
    cursor = dd_store_current();
    save_confirm.armed = load_confirm.armed = 0;
    ui_print(1, 0, "NAME", UI_ORANGE);
    ui_row_style(2, UI_BLACK, 1, UI_DIM);
}

static void presets_leave(void) { dd_keys_capture_play(0); }

static void edit_name(const struct ui_input *in)
{
    int k1 = in->encoders[ENC_KNOB1], k2 = in->encoders[ENC_KNOB2];
    if (k1) name_at = (unsigned)(((int)name_at + k1 % 12 + 12) % 12);
    if (!k2) return;
    char *c = &dd_preset.name[name_at];
    const char *at = strchr(name_chars, *c ? *c : ' ');
    int i = at ? (int)(at - name_chars) : 0, n = (int)sizeof name_chars - 1;
    *c = name_chars[((i + k2) % n + n) % n];
    for (unsigned k = 0; k < DD_PRESET_NAME; ++k)
        if (!dd_preset.name[k]) dd_preset.name[k] = ' '; /* keep it 12 wide */
}

static void presets_update(const struct ui_input *in, int redraw)
{
    cursor = ui_focus_move(cursor, DD_PRESETS + 1U, in);
    edit_name(in);
    int rec = (in->pressed & UI_BUTTON(BTN_REC)) != 0, play = (in->pressed & UI_BUTTON(BTN_PLAY)) != 0;
    if (in->held & UI_BUTTON(BTN_SEL)) play = 0; /* SEL + PLAY is PANIC */
    if (rec) {
        load_confirm.armed = 0;
        if (cursor == 0) {
            say("P00 IS BUILT IN", UI_RED, in->now);
        } else if (ui_confirm_press(&save_confirm, 1, in->now)) {
            char text[12] = "SAVED P";
            put_number(text + 7, cursor);
            say_result(text, dd_store_save(cursor), in->now);
        }
    }
    if (play) {
        save_confirm.armed = 0;
        int dirty = dd_store_dirty();
        if (!dirty || ui_confirm_press(&load_confirm, 1, in->now)) {
            load_confirm.armed = 0;
            char text[12] = "LOADED P";
            put_number(text + 8, cursor);
            say(dd_store_load(cursor) == 0 ? text : "LOAD FAILED", UI_GREEN, in->now);
        }
    }
    (void)ui_confirm_press(&save_confirm, 0, in->now);
    (void)ui_confirm_press(&load_confirm, 0, in->now);
    ui_led(BTN_REC, ui_confirm_led(&save_confirm, in->now, 0));
    ui_led(BTN_PLAY, ui_confirm_led(&load_confirm, in->now, 1));
    if (!redraw) return;

    header("PRESETS");
    for (unsigned i = 0; i < DD_PRESET_NAME; ++i) {
        char c[2] = {dd_preset.name[i] ? dd_preset.name[i] : ' ', 0};
        int at = i == name_at;
        ui_print_colors(1, 6 + i, c, at ? UI_BLACK : UI_BLUE, at ? UI_BLUE : UI_BLACK);
    }
    if (cursor < scroll) scroll = cursor;
    if (cursor >= scroll + LIST_ROWS) scroll = cursor - LIST_ROWS + 1U;
    for (unsigned r = 0; r < LIST_ROWS; ++r) {
        unsigned p = scroll + r, row = LIST_TOP + r;
        char line[UI_COLUMNS + 1];
        memset(line, ' ', UI_COLUMNS);
        line[UI_COLUMNS] = 0;
        line[0] = p == dd_store_current() ? '>' : ' ';
        line[1] = 'P';
        put_number(line + 2, p);
        line[4] = ' ';
        const char *name = dd_store_name(p);
        memcpy(line + 5, name ? name : "empty", name ? DD_PRESET_NAME : 5U);
        int at = p == cursor;
        uint16_t ink = name ? UI_WHITE : UI_DIM;
        ui_print_colors(row, 0, line, at ? UI_BLACK : ink, at ? UI_BLUE : UI_BLACK);
    }
    int running = dd_transport_running();
    footer(running ? "SAVE MAY STUTTER" : "PLAY LOAD  REC SAVE", in->now, save_confirm.armed || load_confirm.armed,
           save_confirm.armed ? "REC AGAIN TO SAVE" : "PLAY AGAIN: LOSE EDITS");
    ui_print(13, 0, "K1 K2: NAME", UI_DIM);
    ui_clear_to_end(13, 11);
}

/* ---- Libraries ------------------------------------------------------------------ */
static unsigned lib_focus;
static struct ui_confirm lib_save, lib_revert;

static void libraries_enter(void)
{
    ui_clear();
    dd_keys_capture_play(1);
    lib_save.armed = lib_revert.armed = 0;
    ui_print(8, 0, "USER PATTERNS AND", UI_DIM);
    ui_print(9, 0, "RHYTHMS ARE 25-64.", UI_DIM);
    ui_print(10, 0, "EDITORS: ARP", UI_DIM);
    ui_print(11, 0, "CHORD SEQS 1-8: SEQ", UI_DIM);
}

static void libraries_update(const struct ui_input *in, int redraw)
{
    static const char *const names[DD_STORE_LIBRARIES] = {"PATTERNS", "RHYTHMS", "CHORD SEQS"};
    lib_focus = ui_focus_move(lib_focus, DD_STORE_LIBRARIES, in);
    int play = (in->pressed & UI_BUTTON(BTN_PLAY)) && !(in->held & UI_BUTTON(BTN_SEL));
    char text[24];
    if ((in->pressed & UI_BUTTON(BTN_REC)) && ui_confirm_press(&lib_save, 1, in->now)) {
        strcpy(text, "SAVED ");
        strcat(text, names[lib_focus]);
        say_result(text, dd_store_library_save(lib_focus), in->now);
    }
    if (play && ui_confirm_press(&lib_revert, 1, in->now)) {
        dd_store_library_revert(lib_focus);
        strcpy(text, names[lib_focus]);
        strcat(text, " REVERTED");
        say(text, UI_GREEN, in->now);
    }
    (void)ui_confirm_press(&lib_save, 0, in->now);
    (void)ui_confirm_press(&lib_revert, 0, in->now);
    ui_led(BTN_REC, ui_confirm_led(&lib_save, in->now, 0));
    ui_led(BTN_PLAY, ui_confirm_led(&lib_revert, in->now, 0));
    if (!redraw) return;
    header("LIBRARIES");
    for (unsigned i = 0; i < DD_STORE_LIBRARIES; ++i) {
        ui_print(3U + i, 0, names[i], UI_ORANGE);
        int dirty = dd_store_library_dirty(i);
        ui_field(3U + i, 11, dirty ? "EDITED" : "SAVED", lib_focus == i);
        ui_clear_to_end(3U + i, dirty ? 17U : 16U);
    }
    footer("REC SAVE  PLAY REVERT", in->now, lib_save.armed || lib_revert.armed,
           lib_save.armed ? "REC AGAIN TO SAVE" : "PLAY AGAIN: REVERT");
}

/* ---- SysEx ------------------------------------------------------------------------ */
enum { F_DEVICE, F_ALLOW, F_SEND, SX_FIELDS };
static unsigned sx_focus, sx_choice;
/* What PLAY sends: the edit buffer, P00..P16, then the bulk dumps. */
enum { CHOICE_EDIT = 0, CHOICE_P00 = 1, CHOICE_ALL = CHOICE_P00 + DD_PRESETS + 1U, CHOICE_PATTERNS,
       CHOICE_RHYTHMS, CHOICE_SEQUENCES, CHOICE_EVERYTHING, CHOICES };

static void choice_name(unsigned c, char *out)
{
    if (c == CHOICE_EDIT) strcpy(out, "EDIT BUFFER");
    else if (c < CHOICE_ALL) { strcpy(out, "P"); put_number(out + 1, c - CHOICE_P00); }
    else if (c == CHOICE_ALL) strcpy(out, "ALL PRESETS");
    else if (c == CHOICE_PATTERNS) strcpy(out, "PATTERNS");
    else if (c == CHOICE_RHYTHMS) strcpy(out, "RHYTHMS");
    else if (c == CHOICE_SEQUENCES) strcpy(out, "CHORDS");
    else strcpy(out, "EVERYTHING");
}

static void sysex_enter(void)
{
    ui_clear();
    dd_keys_capture_play(1);
    static const char *const labels[] = {"DEVICE ID", "REQUESTS", "SEND", "", "RECEIVED", "REJECTED",
                                         "PACKETS OUT", "LOST IN", "STORAGE", "WAITING"};
    for (unsigned i = 0; i < sizeof labels / sizeof labels[0]; ++i) ui_print(2U + i, 0, labels[i], UI_ORANGE);
}

static void value_at(unsigned row, uint32_t v, uint16_t color)
{
    char t[12];
    unsigned n = dd_format_uint(t, v);
    ui_print(row, 12, t, color);
    ui_clear_to_end(row, 12U + n);
}

static void sysex_update(const struct ui_input *in, int redraw)
{
    sx_focus = ui_focus_move(sx_focus, SX_FIELDS, in);
    int d = ui_step(in);
    if (d) {
        unsigned id = dd_store_device_id();
        int allow = dd_store_allow_requests();
        if (sx_focus == F_DEVICE) id = (unsigned)(((int)id + d % 128 + 128) % 128);
        else if (sx_focus == F_ALLOW) allow = !allow;
        else sx_choice = (unsigned)(((int)sx_choice + d % (int)CHOICES + (int)CHOICES) % (int)CHOICES);
        dd_store_set_device(id, allow);
    }
    if ((in->pressed & UI_BUTTON(BTN_PLAY)) && !(in->held & UI_BUTTON(BTN_SEL))) {
        unsigned command = DD_SX_PRESET, object = 0;
        if (sx_choice == CHOICE_EDIT) object = DD_SX_EDIT;
        else if (sx_choice < CHOICE_ALL) object = sx_choice - CHOICE_P00;
        else if (sx_choice == CHOICE_ALL) command = DD_SX_ALL_PRESETS;
        else if (sx_choice == CHOICE_PATTERNS) command = DD_SX_PATTERNS;
        else if (sx_choice == CHOICE_RHYTHMS) command = DD_SX_RHYTHMS;
        else if (sx_choice == CHOICE_SEQUENCES) command = DD_SX_SEQUENCES;
        else command = DD_SX_EVERYTHING;
        say(dd_sysex_send(command, object) == 0 ? "SENDING" : "BUSY: TRY AGAIN", UI_GREEN, in->now);
    }
    ui_led(BTN_PLAY, !dd_sysex_sending());
    if (!redraw) return;
    header("SYSEX");
    char t[16];
    dd_format_uint(t, dd_store_device_id());
    ui_field(2, 12, t, sx_focus == F_DEVICE);
    ui_clear_to_end(2, 12U + (unsigned)strlen(t));
    ui_field(3, 12, dd_store_allow_requests() ? "ANSWER" : "IGNORE", sx_focus == F_ALLOW);
    ui_clear_to_end(3, 18);
    choice_name(sx_choice, t);
    t[8] = 0;
    ui_field(4, 12, t, sx_focus == F_SEND);
    ui_clear_to_end(4, 12U + (unsigned)strlen(t));
    struct dd_sysex_counts c;
    dd_sysex_counts(&c);
    value_at(6, c.received, UI_BLUE);
    value_at(7, c.rejected, c.rejected ? UI_AMBER : UI_BLUE);
    value_at(8, c.sent, UI_BLUE);
    value_at(9, dd_sysex_lost(), dd_sysex_lost() ? UI_RED : UI_BLUE);
    ui_print(10, 12, dd_store_ok() ? "OK" : "NONE", dd_store_ok() ? UI_GREEN : UI_RED);
    ui_clear_to_end(10, dd_store_ok() ? 14U : 16U);
    int pending = dd_store_pending();
    ui_print(11, 12, pending ? (dd_transport_running() ? "AT STOP" : "WRITING") : "-",
             pending ? UI_AMBER : UI_DIM);
    ui_clear_to_end(11, pending ? 19U : 13U);
    footer(dd_sysex_sending() ? "SENDING..." : "PLAY: SEND", in->now, 0, "");
}

const struct ui_page presets_page = {presets_enter, presets_update, presets_leave, 0};
const struct ui_page libraries_page = {libraries_enter, libraries_update, presets_leave, 0};
const struct ui_page sysex_page = {sysex_enter, sysex_update, presets_leave, 0};
