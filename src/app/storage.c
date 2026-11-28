/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * Flash records (design Appendix H.4), from FM1-MidiProc's patch.c. Pure C:
 * the Flash is passed in (dd_flash_ops), so the PC tests use a simulated
 * one.
 *
 * Each sector holds one record: magic "DODL", type, slot, body length,
 * sequence number, body, CRC-32 of everything before it. A sector without a
 * valid record reads as empty, which includes the stock firmware's data on
 * first use.
 *
 *   sectors 0, 1    global settings, A/B
 *   sectors 2..17   presets P01..P16
 *   sectors 18, 19  user patterns, A/B
 *   sectors 20, 21  user rhythms, A/B
 *   sectors 22, 23  chord sequences, A/B
 *
 * A/B records: the valid copy with the higher sequence number wins, and a
 * write goes to the other copy, so an interrupted write leaves the previous
 * one. A preset is one item, so it has a single sector. */
#include "dd_core.h"
#include <string.h>

enum { HEADER = 12, CRC_BYTES = 4 };
static const uint8_t magic[4] = {'D', 'O', 'D', 'L'};

static struct dd_flash_ops flash;
static int ok;
static uint8_t record[(HEADER + DD_RECORD_BODY_MAX + CRC_BYTES + 3U) & ~3U];

/* A/B state per record type (index = type). */
static struct { uint8_t known, valid, sector; uint32_t sequence; } ab[DD_REC_SEQUENCES + 1];

static uint32_t crc32(const uint8_t *p, unsigned n)
{
    uint32_t c = 0xffffffffU;
    while (n--) {
        c ^= *p++;
        for (unsigned b = 0; b < 8; ++b) c = (c >> 1) ^ (0xedb88320U & (0U - (c & 1U)));
    }
    return ~c;
}

static void put16(uint8_t *p, unsigned v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static unsigned get16(const uint8_t *p) { return p[0] | (unsigned)p[1] << 8; }
static void put32(uint8_t *p, uint32_t v) { put16(p, v & 0xffffU); put16(p + 2, v >> 16); }
static uint32_t get32(const uint8_t *p) { return get16(p) | (uint32_t)get16(p + 2) << 16; }
static void service(void) { if (flash.service) flash.service(); }

void dd_storage_init(const struct dd_flash_ops *ops)
{
    flash = *ops;
    memset(ab, 0, sizeof ab);
    ok = flash.read && flash.write && flash.erase && flash.sector >= sizeof record &&
         flash.size >= DD_STORAGE_SECTORS * flash.sector;
}

int dd_storage_ok(void) { return ok; }

/* Base sector of a record type and slot, or -1. */
static int sector_of(unsigned type, unsigned slot)
{
    switch (type) {
    case DD_REC_GLOBAL: return slot == 0 ? 0 : -1;
    case DD_REC_PRESET: return slot >= 1U && slot <= DD_PRESETS ? (int)(1U + slot) : -1;
    case DD_REC_PATTERNS: return slot == 0 ? 18 : -1;
    case DD_REC_RHYTHMS: return slot == 0 ? 20 : -1;
    case DD_REC_SEQUENCES: return slot == 0 ? 22 : -1;
    default: return -1;
    }
}

/* The record in `sector` into `record`: its body length, or -1. */
static int read_record(unsigned sector, unsigned type, unsigned slot)
{
    uint32_t at = sector * flash.sector;
    if (flash.read(at, record, HEADER) != 0) return -1;
    unsigned n = get16(record + 6);
    if (memcmp(record, magic, 4) || record[4] != type || record[5] != slot || n > DD_RECORD_BODY_MAX) return -1;
    service();
    if (flash.read(at + HEADER, record + HEADER, n + CRC_BYTES) != 0) return -1;
    if (crc32(record, HEADER + n) != get32(record + HEADER + n)) return -1;
    return (int)n;
}

static int write_record(unsigned sector, unsigned type, unsigned slot, const uint8_t *body, unsigned n,
                        uint32_t sequence)
{
    memcpy(record, magic, 4);
    record[4] = (uint8_t)type;
    record[5] = (uint8_t)slot;
    put16(record + 6, n);
    put32(record + 8, sequence);
    memmove(record + HEADER, body, n);
    put32(record + HEADER + n, crc32(record, HEADER + n));
    unsigned total = HEADER + n + CRC_BYTES, padded = (total + 3U) & ~3U;
    memset(record + total, 0xff, padded - total); /* erased Flash value */
    service();
    int r = flash.erase(sector * flash.sector);
    service();
    if (r == 0) r = flash.write(sector * flash.sector, record, padded);
    service();
    return r;
}

/* Find the newer valid copy of an A/B record; leaves it in `record`. */
static int read_ab(unsigned type, unsigned base)
{
    int best = -1;
    unsigned best_sector = 0;
    uint32_t best_sequence = 0;
    for (unsigned s = 0; s < 2U; ++s) {
        int n = read_record(base + s, type, 0);
        if (n < 0) continue;
        uint32_t sequence = get32(record + 8);
        if (best >= 0 && (int32_t)(sequence - best_sequence) <= 0) continue;
        best = n;
        best_sector = s;
        best_sequence = sequence;
    }
    ab[type].known = 1;
    ab[type].valid = best >= 0;
    ab[type].sector = (uint8_t)best_sector;
    ab[type].sequence = best_sequence;
    if (best >= 0 && best_sector == 0) (void)read_record(base, type, 0); /* the winner back in `record` */
    return best;
}

int dd_storage_read(unsigned type, unsigned slot, uint8_t *body, unsigned max)
{
    int base = sector_of(type, slot);
    if (!ok || base < 0) return -1;
    int n = type == DD_REC_PRESET ? read_record((unsigned)base, type, slot) : read_ab(type, (unsigned)base);
    if (n < 0 || (unsigned)n > max) return -1;
    memcpy(body, record + HEADER, (unsigned)n);
    return n;
}

int dd_storage_write(unsigned type, unsigned slot, const uint8_t *body, unsigned n)
{
    int base = sector_of(type, slot);
    if (!ok) return -6;
    if (base < 0 || n > DD_RECORD_BODY_MAX) return -1;
    if (type == DD_REC_PRESET) return write_record((unsigned)base, type, slot, body, n, 0);
    if (!ab[type].known) {
        /* Learn which copy is newer first (reading reuses `record`). */
        static uint8_t keep[DD_RECORD_BODY_MAX];
        memcpy(keep, body, n);
        (void)read_ab(type, (unsigned)base);
        body = keep;
    }
    unsigned s = ab[type].valid ? ab[type].sector ^ 1U : 0U;
    uint32_t sequence = ab[type].sequence + 1U;
    int r = write_record((unsigned)base + s, type, slot, body, n, sequence);
    if (r == 0) { /* on failure the newer copy is untouched, and stays newest */
        ab[type].valid = 1;
        ab[type].sector = (uint8_t)s;
        ab[type].sequence = sequence;
    }
    return r;
}
