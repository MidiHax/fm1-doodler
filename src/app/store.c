/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * Presets, libraries and global settings on the FM-1 (design §11, Appendix
 * H): the edit buffer, load and save, the user libraries, SysEx dumps and
 * the Flash writes they lead to. The formats are in preset.c, library.c,
 * storage.c and sysex.c, which the PC tests cover.
 *
 * The edit buffer is dd_preset, the live state every page edits. It is
 * "dirty" when its body differs from the preset as last loaded or saved.
 *
 * Flash writes pause the control task (tens of ms), so MIDI waits:
 * - Saves from the panel (REC) happen when asked, running or not; the
 *   pages say so.
 * - Writes caused by SysEx dumps, and the global settings, wait until the
 *   transport is stopped and no dump packet has arrived for 100 ms.
 *
 * Control task only. */
#include "doodler.h"
#include <string.h>

enum { GLOBAL_VERSION = 1, GLOBAL_BYTES = 11, QUIET_MS = 100 };

static int ok;
static unsigned current;                  /* 0..16 */
static uint8_t clean[DD_PRESET_BODY];     /* the edit buffer as loaded or saved */
static uint8_t scratch[DD_RECORD_BODY_MAX];
static struct dd_preset temp;

/* What's stored, read at boot and kept up to date. Index 0 is P00. */
static char stored_name[DD_PRESETS + 1U][DD_PRESET_NAME + 1U];
static uint32_t stored_mask;              /* bit n: Pn holds a valid preset */
static uint64_t uses[2][DD_PRESETS + 1U]; /* [0] patterns, [1] rhythms */

static uint8_t lib_clean_patterns[DD_PATTERN_LIBRARY_BODY];
static uint8_t lib_clean_rhythms[DD_RHYTHM_LIBRARY_BODY];
static uint8_t lib_clean_seqs[DD_SEQ_LIBRARY_BODY];

static struct globals {
    uint8_t device_id, allow_dump, last_preset;
    struct dd_metronome metronome;
} globals = {0, 1, 0, {0, 0, 1000, 1500}}, saved_globals;

static int globals_differ(void)
{
    const struct globals *a = &globals, *b = &saved_globals;
    return a->device_id != b->device_id || a->allow_dump != b->allow_dump || a->last_preset != b->last_preset ||
           a->metronome.enabled != b->metronome.enabled || a->metronome.time_base != b->metronome.time_base ||
           a->metronome.click_hz != b->metronome.click_hz || a->metronome.accent_hz != b->metronome.accent_hz;
}

/* Waiting for Flash (from SysEx, or the global settings). */
static uint8_t pending_body[DD_PRESETS][DD_PRESET_BODY];
static uint32_t pending_presets;          /* bit n-1: Pn */
static uint8_t pending_libs;              /* bit 0 patterns, bit 1 rhythms, bit 2 chord sequences */
static int last_error;
static uint32_t write_ms;

/* ---- Edit buffer --------------------------------------------------------- */
/* The edit buffer's body. Harmony is taken from the sequencer, where the
 * panel changes it (with any armed change included). */
static void edit_body(uint8_t out[DD_PRESET_BODY])
{
    dd_song_home(&dd_seq, &dd_preset.harmony); /* a playing song's chords aren't edits */
    dd_preset.harmony.quantize = dd_seq.harmony.now.quantize;
    dd_preset_encode(&dd_preset, out);
}

int dd_store_dirty(void)
{
    edit_body(scratch);
    return memcmp(scratch, clean, DD_PRESET_BODY) != 0;
}

unsigned dd_store_current(void) { return current; }
int dd_store_ok(void) { return ok; }
int dd_store_last_error(void) { return last_error; }
uint32_t dd_store_write_ms(void) { return write_ms; }

static void note_stored(unsigned number, const struct dd_preset *p)
{
    memcpy(stored_name[number], p->name, DD_PRESET_NAME);
    stored_name[number][DD_PRESET_NAME] = 0;
    stored_mask |= 1UL << number;
    uses[0][number] = dd_preset_patterns_used(p);
    uses[1][number] = dd_preset_rhythms_used(p);
}

const char *dd_store_name(unsigned number)
{
    return number <= DD_PRESETS && ((stored_mask >> number) & 1U) ? stored_name[number] : 0;
}

uint32_t dd_store_used_by(int rhythm, unsigned number)
{
    if (number < 1U || number > 64U) return 0;
    uint64_t bit = (uint64_t)1 << (number - 1U);
    uint32_t who = 0;
    for (unsigned p = 0; p <= DD_PRESETS; ++p)
        if (((stored_mask >> p) & 1U) && (uses[rhythm ? 1 : 0][p] & bit)) who |= 1UL << p;
    uint64_t edit = rhythm ? dd_preset_rhythms_used(&dd_preset) : dd_preset_patterns_used(&dd_preset);
    if (edit & bit) who |= 1UL << DD_STORE_EDIT_BIT;
    return who;
}

/* The body of a stored preset (a received one waiting for Flash counts),
 * or an empty slot's default. */
static void preset_body(unsigned number, uint8_t out[DD_PRESET_BODY])
{
    if (number == 0) {
        dd_preset_p00(&temp);
    } else if ((pending_presets >> (number - 1U)) & 1U) {
        memcpy(out, pending_body[number - 1U], DD_PRESET_BODY);
        return;
    } else if (!ok || dd_storage_read(DD_REC_PRESET, number, out, DD_PRESET_BODY) != (int)DD_PRESET_BODY ||
               dd_preset_decode(&temp, out, DD_PRESET_BODY) != 0) {
        dd_preset_default(&temp, number);
    } else {
        return;
    }
    dd_preset_encode(&temp, out);
}

int dd_store_load(unsigned number)
{
    if (number > DD_PRESETS) return -1;
    preset_body(number, scratch);
    if (dd_preset_decode(&temp, scratch, DD_PRESET_BODY) != 0) return -1;
    dd_preset_apply(&temp);
    current = number;
    edit_body(clean);
    globals.last_preset = (uint8_t)number; /* written when the transport stops */
    return 0;
}

int dd_store_save(unsigned number)
{
    if (number < 1U || number > DD_PRESETS) return -1;
    if (!ok) return last_error = -6;
    uint32_t start = fm1_millis();
    edit_body(scratch);
    int r = dd_storage_write(DD_REC_PRESET, number, scratch, DD_PRESET_BODY);
    write_ms = fm1_millis() - start;
    last_error = r;
    if (r != 0) {
        stored_mask &= ~(1UL << number); /* may be half written */
        return r;
    }
    pending_presets &= ~(1UL << (number - 1U)); /* superseded */
    note_stored(number, &dd_preset);
    memcpy(clean, scratch, DD_PRESET_BODY);
    current = number;
    globals.last_preset = (uint8_t)number;
    return 0;
}

/* ---- Libraries ------------------------------------------------------------ */
/* The three libraries: body size, encoder, decoder, record type and the
 * copy last loaded or saved. */
static const struct {
    unsigned bytes, record;
    void (*encode)(uint8_t *out);
    int (*decode)(const uint8_t *body, unsigned n);
    uint8_t *clean;
} libs[DD_STORE_LIBRARIES] = {
    {DD_PATTERN_LIBRARY_BODY, DD_REC_PATTERNS, dd_pattern_library_encode, dd_pattern_library_decode, lib_clean_patterns},
    {DD_RHYTHM_LIBRARY_BODY, DD_REC_RHYTHMS, dd_rhythm_library_encode, dd_rhythm_library_decode, lib_clean_rhythms},
    {DD_SEQ_LIBRARY_BODY, DD_REC_SEQUENCES, dd_seq_library_encode, dd_seq_library_decode, lib_clean_seqs},
};

int dd_store_library_dirty(unsigned which)
{
    if (which >= DD_STORE_LIBRARIES) return 0;
    libs[which].encode(scratch);
    return memcmp(scratch, libs[which].clean, libs[which].bytes) != 0;
}

static int write_library(unsigned which)
{
    if (!ok) return last_error = -6;
    uint32_t start = fm1_millis();
    libs[which].encode(scratch);
    int r = dd_storage_write(libs[which].record, 0, scratch, libs[which].bytes);
    if (r == 0) memcpy(libs[which].clean, scratch, libs[which].bytes);
    write_ms = fm1_millis() - start;
    if (r == 0) pending_libs &= (uint8_t)~(1U << which);
    return last_error = r;
}

int dd_store_library_save(unsigned which) { return which < DD_STORE_LIBRARIES ? write_library(which) : -1; }

void dd_store_library_revert(unsigned which)
{
    if (which >= DD_STORE_LIBRARIES) return;
    (void)libs[which].decode(libs[which].clean, libs[which].bytes);
    pending_libs &= (uint8_t)~(1U << which);
}

/* Which library a SysEx command or EVERYTHING object names, or -1. */
static int sysex_library(unsigned command, unsigned object)
{
    if (command == DD_SX_PATTERNS || (command == DD_SX_EVERYTHING && object == DD_SX_OBJ_PATTERNS)) return 0;
    if (command == DD_SX_RHYTHMS || (command == DD_SX_EVERYTHING && object == DD_SX_OBJ_RHYTHMS)) return 1;
    if (command == DD_SX_SEQUENCES || (command == DD_SX_EVERYTHING && object == DD_SX_OBJ_SEQUENCES)) return 2;
    return -1;
}

/* ---- Global settings ------------------------------------------------------- */
unsigned dd_store_device_id(void) { return globals.device_id; }
int dd_store_allow_requests(void) { return globals.allow_dump; }

void dd_store_set_device(unsigned device_id, int allow)
{
    if (device_id <= 127U) globals.device_id = (uint8_t)device_id;
    globals.allow_dump = (uint8_t)!!allow;
}

void dd_store_metronome_changed(void) { globals.metronome = dd_metronome; }

/* H.4: version, Device ID, Allow Dump Request, last preset, then the
 * metronome: on, time base, click Hz and first-beat Hz (uint16 each), and
 * 1 reserved byte. */
static int write_globals(void)
{
    const struct dd_metronome *m = &globals.metronome;
    uint8_t b[GLOBAL_BYTES] = {GLOBAL_VERSION, globals.device_id, globals.allow_dump, globals.last_preset,
                               m->enabled, m->time_base, (uint8_t)m->click_hz, (uint8_t)(m->click_hz >> 8),
                               (uint8_t)m->accent_hz, (uint8_t)(m->accent_hz >> 8), 0};
    int r = dd_storage_write(DD_REC_GLOBAL, 0, b, GLOBAL_BYTES);
    if (r == 0) saved_globals = globals;
    return last_error = r;
}

static void read_globals(void)
{
    uint8_t b[GLOBAL_BYTES];
    int n = dd_storage_read(DD_REC_GLOBAL, 0, b, sizeof b);
    if (n == GLOBAL_BYTES && b[0] == GLOBAL_VERSION && b[1] <= 127U && b[2] <= 1U && b[3] <= DD_PRESETS) {
        globals.device_id = b[1];
        globals.allow_dump = b[2];
        globals.last_preset = b[3];
        /* The metronome bytes were reserved (zero) before Phase 7: a bad
         * value keeps its default. */
        struct dd_metronome *m = &globals.metronome;
        unsigned click = b[6] | (unsigned)b[7] << 8, accent = b[8] | (unsigned)b[9] << 8;
        if (b[4] <= 1U) m->enabled = b[4];
        if (b[5] < DD_METRONOME_BASES) m->time_base = b[5];
        if (click >= DD_CLICK_HZ_MIN && click <= DD_CLICK_HZ_MAX) m->click_hz = (uint16_t)click;
        if (accent >= DD_CLICK_HZ_MIN && accent <= DD_CLICK_HZ_MAX) m->accent_hz = (uint16_t)accent;
    }
    dd_metronome = globals.metronome;
    saved_globals = globals;
}

/* ---- SysEx host -------------------------------------------------------------- */
static unsigned host_device_id(void) { return globals.device_id; }
static int host_allow(void) { return globals.allow_dump; }

/* Libraries are sent as they are in RAM (what you hear), saved or not. */
static unsigned host_read(unsigned command, unsigned object, uint8_t *out)
{
    int lib = sysex_library(command, object);
    if (lib >= 0) {
        libs[lib].encode(out);
        return libs[lib].bytes;
    }
    if (object == DD_SX_EDIT) {
        edit_body(out);
        return DD_PRESET_BODY;
    }
    if (object > DD_PRESETS) return 0;
    preset_body(object, out);
    return DD_PRESET_BODY;
}

static int host_received(unsigned command, unsigned object, const uint8_t *body, unsigned n)
{
    int lib = sysex_library(command, object);
    if (lib >= 0) {
        if (libs[lib].decode(body, n) != 0) return -1;
        pending_libs |= (uint8_t)(1U << lib);
        return 0;
    }
    if (dd_preset_decode(&temp, body, n) != 0) return -1;
    if (object == DD_SX_EDIT) { /* audition: the edit buffer only */
        dd_preset_apply(&temp);
        return 0;
    }
    if (object < 1U || object > DD_PRESETS) return -1; /* P00 is read-only */
    memcpy(pending_body[object - 1U], body, DD_PRESET_BODY);
    pending_presets |= 1UL << (object - 1U);
    return 0;
}

static const struct dd_sysex_host host = {host_device_id, host_allow, host_read, host_received, dd_send_sysex};

void dd_store_sysex(const uint8_t *m, unsigned n)
{
    (void)dd_sysex_receive(m, n, fm1_millis());
}

int dd_store_pending(void) { return pending_presets != 0 || pending_libs != 0 || globals_differ(); }

/* One Flash write per call, once the transport is stopped and dumps have
 * gone quiet. */
static void write_pending(void)
{
    if (!ok || dd_transport_running() || dd_sysex_receiving() ||
        fm1_millis() - dd_sysex_last_packet_ms() < QUIET_MS)
        return;
    if (pending_presets) {
        unsigned i = 0;
        while (!((pending_presets >> i) & 1U)) ++i;
        pending_presets &= ~(1UL << i);
        uint32_t start = fm1_millis();
        last_error = dd_storage_write(DD_REC_PRESET, i + 1U, pending_body[i], DD_PRESET_BODY);
        write_ms = fm1_millis() - start;
        if (last_error == 0 && dd_preset_decode(&temp, pending_body[i], DD_PRESET_BODY) == 0)
            note_stored(i + 1U, &temp);
        else
            stored_mask &= ~(1UL << (i + 1U));
        return;
    }
    if (pending_libs) {
        unsigned which = 0;
        while (!((pending_libs >> which) & 1U)) ++which;
        (void)write_library(which);
        return;
    }
    if (globals_differ()) (void)write_globals();
}

void dd_store_poll(void)
{
    uint8_t m[DD_SYSEX_MESSAGE_MAX];
    unsigned n, k = 0;
    while (k++ < 64U && (n = dd_sysex_pop(m, sizeof m)) != 0) dd_store_sysex(m, n);
    dd_sysex_poll(fm1_millis());
    write_pending();
}

/* ---- Boot ------------------------------------------------------------------------ */
void dd_store_boot(void)
{
    static const struct dd_flash_ops ops_template = {fm1_flash_read, fm1_flash_write, fm1_flash_erase, dd_service,
                                                     0, FM1_FLASH_SECTOR_BYTES};
    struct dd_flash_ops ops = ops_template;
    ops.size = fm1_flash_size();
    dd_storage_init(&ops);
    ok = dd_storage_ok();
    dd_library_defaults();
    dd_preset_p00(&temp);
    note_stored(0, &temp);
    if (ok) {
        read_globals();
        for (unsigned i = 0; i < DD_STORE_LIBRARIES; ++i) {
            int n = dd_storage_read(libs[i].record, 0, scratch, sizeof scratch);
            if (n > 0) (void)libs[i].decode(scratch, (unsigned)n);
        }
        for (unsigned p = 1; p <= DD_PRESETS; ++p) {
            if (dd_storage_read(DD_REC_PRESET, p, scratch, DD_PRESET_BODY) == (int)DD_PRESET_BODY &&
                dd_preset_decode(&temp, scratch, DD_PRESET_BODY) == 0)
                note_stored(p, &temp);
            dd_service();
        }
    }
    for (unsigned i = 0; i < DD_STORE_LIBRARIES; ++i) libs[i].encode(libs[i].clean);
    dd_sysex_init(&host);
    unsigned last = globals.last_preset;
    (void)dd_store_load(last);
    saved_globals.last_preset = (uint8_t)last; /* loading at boot isn't a change */
}
