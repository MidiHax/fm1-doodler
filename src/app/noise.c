/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * Perlin noise patterns (design §5.4.2) and swing (§8.2). Pure C: no SDK
 * calls.
 *
 * An NZ track samples 2D gradient noise along a line: X moves the line's
 * start, Zoom spaces its steps, the track's Lane sets its height, and
 * Persistence mixes in two finer octaves. Ruff scales the result into
 * pattern values 1..16. Each value is worked out when a note needs it: three
 * noise lookups, cheaper than keeping a cache in step with the settings. The
 * permutation is Ken Perlin's, so the same settings always give the same
 * notes. */
#include "dd_core.h"

static const uint8_t perm[256] = {
    151, 160, 137, 91, 90, 15, 131, 13, 201, 95, 96, 53, 194, 233, 7, 225,
    140, 36, 103, 30, 69, 142, 8, 99, 37, 240, 21, 10, 23, 190, 6, 148,
    247, 120, 234, 75, 0, 26, 197, 62, 94, 252, 219, 203, 117, 35, 11, 32,
    57, 177, 33, 88, 237, 149, 56, 87, 174, 20, 125, 136, 171, 168, 68, 175,
    74, 165, 71, 134, 139, 48, 27, 166, 77, 146, 158, 231, 83, 111, 229, 122,
    60, 211, 133, 230, 220, 105, 92, 41, 55, 46, 245, 40, 244, 102, 143, 54,
    65, 25, 63, 161, 1, 216, 80, 73, 209, 76, 132, 187, 208, 89, 18, 169,
    200, 196, 135, 130, 116, 188, 159, 86, 164, 100, 109, 198, 173, 186, 3, 64,
    52, 217, 226, 250, 124, 123, 5, 202, 38, 147, 118, 126, 255, 82, 85, 212,
    207, 206, 59, 227, 47, 16, 58, 17, 182, 189, 28, 42, 223, 183, 170, 213,
    119, 248, 152, 2, 44, 154, 163, 70, 221, 153, 101, 155, 167, 43, 172, 9,
    129, 22, 39, 253, 19, 98, 108, 110, 79, 113, 224, 232, 178, 185, 112, 104,
    218, 246, 97, 228, 251, 34, 242, 193, 238, 210, 144, 12, 191, 179, 162, 241,
    81, 51, 145, 235, 249, 14, 239, 107, 49, 192, 214, 31, 181, 199, 106, 157,
    184, 84, 204, 176, 115, 121, 50, 45, 127, 4, 150, 254, 138, 236, 205, 93,
    222, 114, 67, 29, 24, 72, 243, 141, 128, 195, 78, 66, 215, 61, 156, 180,
};

enum { ONE = 65536 };

/* 6t^5 - 15t^4 + 10t^3, 16.16. */
static int32_t fade(int32_t t)
{
    int64_t t1 = t;
    int64_t t3 = (t1 * t1 >> 16) * t1 >> 16;
    int64_t inner = ((6 * t1 - 15 * ONE) * t1 >> 16) + 10 * ONE;
    return (int32_t)(t3 * inner >> 16);
}

static int32_t lerp(int32_t a, int32_t b, int32_t t)
{
    return a + (int32_t)((int64_t)(b - a) * t >> 16);
}

static int32_t grad(unsigned hash, int32_t x, int32_t y)
{
    switch (hash & 7U) {
    case 0: return x + y;
    case 1: return y - x;
    case 2: return x - y;
    case 3: return -x - y;
    case 4: return x;
    case 5: return -x;
    case 6: return y;
    default: return -y;
    }
}

int32_t dd_perlin2(int32_t x, int32_t y)
{
    unsigned xi = (unsigned)(x >> 16) & 255U, yi = (unsigned)(y >> 16) & 255U;
    int32_t xf = x & 0xffff, yf = y & 0xffff;
    int32_t u = fade(xf), v = fade(yf);
    unsigned a = perm[xi] + yi, b = perm[(xi + 1U) & 255U] + yi;
    unsigned aa = perm[a & 255U], ab = perm[(a + 1U) & 255U];
    unsigned ba = perm[b & 255U], bb = perm[(b + 1U) & 255U];
    int32_t x1 = lerp(grad(aa, xf, yf), grad(ba, xf - ONE, yf), u);
    int32_t x2 = lerp(grad(ab, xf, yf - ONE), grad(bb, xf - ONE, yf - ONE), u);
    return lerp(x1, x2, v);
}

unsigned dd_noise_value(const struct dd_noise *n, unsigned lane, unsigned step)
{
    unsigned zoom = n->zoom > 100U ? 100U : n->zoom, ruff = n->ruff > 100U ? 100U : n->ruff;
    unsigned p = n->persistence > 100U ? 100U : n->persistence;
    unsigned x0 = n->x > DD_NOISE_X_MAX ? DD_NOISE_X_MAX : n->x;
    /* A step is 0.02 (Zoom 0) to 1 (Zoom 100) noise cells; X is 1/16 of a
     * cell; lanes 10 apart are a cell apart. The small offsets keep the line
     * off the lattice, where gradient noise is always 0. */
    int32_t dx = (int32_t)((2U + 98U * zoom / 100U) * (unsigned)ONE / 100U);
    int32_t x = (int32_t)(x0 * 4096U) + (int32_t)(step % DD_PATTERN_STEPS) * dx + 0x2b2b;
    int32_t y = (int32_t)((lane > 100U ? 100U : lane) * 6554U) + 0x5a5a;
    int64_t w0 = 10000, w1 = 100 * (int64_t)p, w2 = (int64_t)p * p;
    int64_t sum = w0 * dd_perlin2(x, y) + w1 * dd_perlin2(2 * x, 2 * y) + w2 * dd_perlin2(4 * x, 4 * y);
    int64_t v = sum / (w0 + w1 + w2) * 2; /* the noise rarely passes +-0.6: widen */
    if (v > ONE) v = ONE;
    if (v < -ONE) v = -ONE;
    /* 1, up to 1 + 15 x Ruff. */
    unsigned value = 1U + (unsigned)(((v + ONE) * (15 * (int64_t)ruff) / (2 * ONE) + 50) / 100);
    return value > DD_NOISE_VALUES ? DD_NOISE_VALUES : value;
}

uint32_t dd_swing_shift100(uint32_t tick, unsigned swing, unsigned grid)
{
    if (swing <= 50U || !grid) return 0;
    if (swing > 75U) swing = 75U;
    uint32_t p = tick % (2U * grid);
    /* The first grid step stretches to swing % of the pair, the second
     * shrinks to fill the rest: the warp never runs backwards. */
    uint32_t warped = p < grid ? p * 2U * swing : 2U * grid * swing + (p - grid) * (200U - 2U * swing);
    return warped - p * 100U;
}
