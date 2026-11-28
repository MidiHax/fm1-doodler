/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * SysEx input. Future home of preset and library dumps (design Appendix H).
 *
 * Build.ps1 compiles this file without LTO (by name), which keeps the
 * fm1_app_sysex override from losing to the SDK's weak default, and its
 * firmware check requires a real fm1_app_sysex. Keep the file name.
 *
 * Firmware-update SysEx is handled by the SDK before fm1_app_sysex, so
 * nothing here can block re-flashing. */
#include "doodler.h"

static volatile uint32_t sysex_count, sysex_lost;

/* Our SysEx (F0 7D ...), up to 128 bytes each, queued from the routing task
 * to the control task: a 2-byte length, then the bytes. 8 KB holds about
 * 65 dump packets, so a host can send a whole dump without pausing. */
enum { RING = 8192 };
static struct {
    volatile unsigned read, write;
    uint8_t data[RING];
} ring;

static void barrier(void) { __asm__ volatile("csync" ::: "memory"); }

/* Routing task. Maximum 1024 bytes. Copy or queue; no Flash, UI, blocking.
 * Counted, apart from the timing diagnostics (transport.c). */
void fm1_app_sysex(const uint8_t *m, size_t n)
{
    if (!m || n < 2 || m[0] != 0xf0 || m[n - 1] != 0xf7) return;
    if (dd_diag_receive(m, n)) return; /* timing diagnostics, not counted */
    sysex_count = sysex_count + 1U;
    if (n < 6 || m[1] != 0x7d || n > DD_SYSEX_MESSAGE_MAX) return; /* not ours */
    unsigned w = ring.write;
    if (RING - (w - ring.read) < n + 2U) { sysex_lost = sysex_lost + 1U; return; }
    ring.data[w & (RING - 1U)] = (uint8_t)n;
    ring.data[(w + 1U) & (RING - 1U)] = (uint8_t)(n >> 8);
    for (size_t i = 0; i < n; ++i) ring.data[(w + 2U + i) & (RING - 1U)] = m[i];
    barrier();
    ring.write = w + 2U + (unsigned)n;
    fm1_control_request();
}

/* Control task. The next queued message, or 0. */
unsigned dd_sysex_pop(uint8_t *out, unsigned max)
{
    unsigned r = ring.read;
    if (r == ring.write) return 0;
    barrier();
    unsigned n = ring.data[r & (RING - 1U)] | (unsigned)ring.data[(r + 1U) & (RING - 1U)] << 8;
    for (unsigned i = 0; i < n && i < max; ++i) out[i] = ring.data[(r + 2U + i) & (RING - 1U)];
    barrier();
    ring.read = r + 2U + n;
    return n <= max ? n : 0;
}

uint32_t dd_sysex_count(void) { return sysex_count; }
uint32_t dd_sysex_lost(void) { return sysex_lost; }

/* Build.ps1 requires these library symbols in the linked image. With
 * --gc-sections they would be discarded, so this table keeps them without
 * calling them. It must be referenced from live code (groove_transfer_init). */
extern void groove_tuning_capture(void);
extern void groove_tuning_apply(void);
extern void groove_project_apply_edit(void);
__attribute__((used)) static const void *const keep_runtime_symbols[] = {
    (const void *)fm1_ble_set_role,
    (const void *)fm1_ble_scan,
    (const void *)fm1_ble_connect,
    (const void *)fm1_ble_disconnect,
    (const void *)fm1_ble_get_status,
    (const void *)fm1_ble_get_device,
    (const void *)fm1_bluetooth_configure,
    (const void *)fm1_bluetooth_get_status,
    (const void *)groove_tuning_capture,
    (const void *)groove_tuning_apply,
    (const void *)groove_project_apply_edit,
};

/* SDK hooks (called by the engine library). */
void groove_transfer_init(void)
{
    __asm__ volatile("" : : "r"(keep_runtime_symbols) : "memory");
}
/* Between the library's own polls: another chance to move MIDI along. */
void groove_transfer_poll(void) { dd_service(); }
