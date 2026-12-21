/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Advanced Sequencer: per-pattern Playhead block (see seq-playhead.h).
 *
 * The block is a reserved tail of the pattern's 6-byte step-value pool:
 *   pattern + 0x6a50 + 0x17e8 * 6 = pattern + 0xf9c0
 * The stock step-value loader is bounded to 0x17e8 rows in base.json; its
 * bitmap words 0xbf..0xff are cleared here so the stock allocator skips the
 * reserved slots after every load/init/paste.
 */
#include <stdint.h>

#include "asq/core.h"
#include "asq-blocks.h"
#include "seq-playhead.h"

#define PATTERN_COUNT 128u
#define BLOCK_SIZE 0x3090u
#define BASE_OFF 0x10u
#define LOCKS_OFF 0x90u
#define LOCK_BYTES 6u
#define TRACK_STRIDE 0x6A5u


/* The stock note-pool mirror; see project-mirror.c in the base.  Every block
 * write marks the live pool dirty so the page's LED hook can copy it into the
 * arena before a power cycle. */
void poc_mram_mark(void);
void poc_mram_sync(void);

#define HEADER_MAGIC 0x41535131u /* ASQ1 */
#define HEADER_VERSION CORE_PLAYHEAD_BLOCK_VERSION
#define HEADER_SIZE 16u

static uint8_t *block_of(const void *pattern);
static uint8_t *base_of(const void *pattern);

volatile uint32_t core_playhead_base_seed = 0x243F6A88u;
volatile uint8_t core_playhead_enabled = 0;
volatile uint8_t core_playhead_engine_on = 0;
/* The base carries the storage hooks even when the engine package is absent.
 * Until the engine package enables storage, leave a pattern without a saved
 * Playhead block exactly as the stock loader built it. */
volatile uint8_t core_playhead_storage_on = 0;

void core_playhead_enable(int on)
{
    core_playhead_enabled = on ? 1 : 0;
}

void core_playhead_engine_enable(int on)
{
    core_playhead_engine_on = on ? 1 : 0;
}

void core_playhead_storage_enable(int on)
{
    uint8_t next = on ? 1 : 0;

    if (core_playhead_storage_on != next) {
        core_playhead_storage_on = next;
        core_blocks_storage_changed();
    }
}

static int in_pattern_array(const void *pattern)
{
    uintptr_t base = (uintptr_t)ASQ_FW_PATTERNS;
    uintptr_t p = (uintptr_t)pattern;
    uint32_t stride = (uint32_t)(uintptr_t)ASQ_FW_PATTERN_SIZE;

    return p >= base && stride && (p - base) % stride == 0 &&
           (p - base) / stride < PATTERN_COUNT;
}

static uint8_t *block_of(const void *pattern)
{
    return core_block_get((void *)pattern, HEADER_MAGIC);
}

static uint8_t *base_of(const void *pattern)
{
    uint8_t *b = block_of(pattern);

    return b ? b + BASE_OFF : 0;
}

static uint8_t *locks_of(const void *pattern)
{
    uint8_t *b = block_of(pattern);

    return b ? b + LOCKS_OFF : 0;
}

static uint8_t *lock_at(const void *pattern, int track, int step)
{
    uint8_t *l = locks_of(pattern);

    if (!l)
        return 0;
    return l + (uint32_t)(track * CORE_PLAYHEAD_STEPS + step) * LOCK_BYTES;
}

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static void fill(uint8_t *p, uint8_t v, uint32_t n)
{
    while (n--)
        *p++ = v;
}

static void copy_bytes(uint8_t *d, const uint8_t *s, uint32_t n)
{
    while (n--)
        *d++ = *s++;
}

/* CRC-32 (reflected, polynomial 0xedb88320), nibble table. */
static const uint32_t crc_nibble[16] = {
    0x00000000u, 0x1db71064u, 0x3b6e20c8u, 0x26d930acu,
    0x76dc4190u, 0x6b6b51f4u, 0x4db26158u, 0x5005713cu,
    0xedb88320u, 0xf00f9344u, 0xd6d6a3e8u, 0xcb61b38cu,
    0x9b64c2b0u, 0x86d3d2d4u, 0xa00ae278u, 0xbdbdf21cu,
};

static uint32_t crc32(const uint8_t *p, uint32_t n)
{
    uint32_t c = 0xffffffffu;
    while (n--) {
        c ^= *p++;
        c = (c >> 4) ^ crc_nibble[c & 15u];
        c = (c >> 4) ^ crc_nibble[c & 15u];
    }
    return ~c;
}

void core_playhead_pattern_reserve(void *pattern)
{
    core_blocks_pattern_reserve(pattern);
}

static void playhead_write_header(uint8_t *b)
{
    put32(b, HEADER_MAGIC);
    b[4] = (uint8_t)(HEADER_VERSION >> 8);
    b[5] = (uint8_t)HEADER_VERSION;
    b[6] = (uint8_t)(HEADER_SIZE >> 8);
    b[7] = (uint8_t)HEADER_SIZE;
    put32(b + 8, BLOCK_SIZE);
    put32(b + 12, crc32(b + HEADER_SIZE, BLOCK_SIZE - HEADER_SIZE));
    poc_mram_mark();
}

static int playhead_header_ok(const uint8_t *b)
{
    if (!b)
        return 0;
    if (get32(b) != HEADER_MAGIC)
        return 0;
    if (((uint32_t)b[4] << 8 | b[5]) != HEADER_VERSION)
        return 0;
    if (((uint32_t)b[6] << 8 | b[7]) != HEADER_SIZE)
        return 0;
    return get32(b + 8) == BLOCK_SIZE;
}

static int playhead_valid_block(const uint8_t *b)
{
    if (!playhead_header_ok(b))
        return 0;
    return get32(b + 12) == crc32(b + HEADER_SIZE, BLOCK_SIZE - HEADER_SIZE);
}

int core_playhead_valid(const void *pattern)
{
    return playhead_valid_block(block_of(pattern));
}

void core_playhead_commit(void *pattern)
{
    uint8_t *b = block_of(pattern);

    if (b)
        playhead_write_header(b);
}

/* The base table keeps the proven 8-byte layout.  The direction algorithm
 * values live in otherwise unused bits of those bytes. */
#define ALG_WRAP_F_MASK 0x03u
#define ALG_WRAP_R_MASK 0x03u
#define ALG_EDGE_MASK 0x03u
#define ALG_PROB_MASK 0x7Fu
#define ALG_MEM_MASK 0x0Fu
#define ALG_BLOCK_MASK 0x07u

static uint32_t algo_bits_get(const uint8_t *b, int direction)
{
    switch (direction) {
    case CORE_PLAYHEAD_DIRECTION_FWD:
        return (b[0] >> 3) & ALG_WRAP_F_MASK;
    case CORE_PLAYHEAD_DIRECTION_REV:
        return (b[0] >> 5) & ALG_WRAP_R_MASK;
    case CORE_PLAYHEAD_DIRECTION_PEN:
        return ((b[0] >> 7) & 1u) | (((b[3] >> 2) & 1u) << 1);
    case CORE_PLAYHEAD_DIRECTION_BRN:
        return b[7] & ALG_PROB_MASK;
    case CORE_PLAYHEAD_DIRECTION_RND:
        return (b[3] >> 3) & ALG_MEM_MASK;
    case CORE_PLAYHEAD_DIRECTION_SHUFFLE:
        return ((b[3] >> 7) & 1u) | (((b[7] >> 7) & 1u) << 1) |
               (((b[1] >> 7) & 1u) << 2);
    default:
        return 0;
    }
}

static void algo_bits_set(uint8_t *b, int direction, uint32_t value)
{
    switch (direction) {
    case CORE_PLAYHEAD_DIRECTION_FWD:
        b[0] = (uint8_t)((b[0] & 0xE7u) |
                         ((value & ALG_WRAP_F_MASK) << 3));
        break;
    case CORE_PLAYHEAD_DIRECTION_REV:
        b[0] = (uint8_t)((b[0] & 0x9Fu) |
                         ((value & ALG_WRAP_R_MASK) << 5));
        break;
    case CORE_PLAYHEAD_DIRECTION_PEN:
        b[0] = (uint8_t)((b[0] & 0x7Fu) | ((value & 1u) << 7));
        b[3] = (uint8_t)((b[3] & 0xFBu) | (((value >> 1) & 1u) << 2));
        break;
    case CORE_PLAYHEAD_DIRECTION_BRN:
        b[7] = (uint8_t)((b[7] & 0x80u) | (value & ALG_PROB_MASK));
        break;
    case CORE_PLAYHEAD_DIRECTION_RND:
        b[3] = (uint8_t)((b[3] & 0x87u) |
                         ((value & ALG_MEM_MASK) << 3));
        break;
    case CORE_PLAYHEAD_DIRECTION_SHUFFLE:
        b[3] = (uint8_t)((b[3] & 0x7Fu) | ((value & 1u) << 7));
        b[7] = (uint8_t)((b[7] & 0x7Fu) | (((value >> 1) & 1u) << 7));
        b[1] = (uint8_t)((b[1] & 0x7Fu) | (((value >> 2) & 1u) << 7));
        break;
    default:
        break;
    }
}

static int algo_range(int direction, int *lo, int *hi, int *def)
{
    switch (direction) {
    case CORE_PLAYHEAD_DIRECTION_FWD:
    case CORE_PLAYHEAD_DIRECTION_REV:
        *lo = 0; *hi = 3; *def = 0; return 1; /* WRAP */
    case CORE_PLAYHEAD_DIRECTION_PEN:
        *lo = 0; *hi = 3; *def = 0; return 1; /* EDGE */
    case CORE_PLAYHEAD_DIRECTION_BRN:
        *lo = 0; *hi = 100; *def = 50; return 1; /* PROB */
    case CORE_PLAYHEAD_DIRECTION_RND:
        *lo = 0; *hi = 8; *def = 0; return 1; /* MEM */
    case CORE_PLAYHEAD_DIRECTION_SHUFFLE:
        *lo = 1; *hi = 4; *def = 1; return 1; /* BLOCK */
    default:
        *lo = 0; *hi = 0; *def = 0; return 0;
    }
}

int core_playhead_algo_default(int direction)
{
    int lo, hi, def;

    (void)lo;
    (void)hi;
    return algo_range(direction, &lo, &hi, &def) ? def : 0;
}

static int base_get_field(const uint8_t *b, int param)
{
    switch (param) {
    case CORE_PLAYHEAD_PARAM_DIRECTION:
        return b[0] & 0x07u;
    case CORE_PLAYHEAD_PARAM_OFFSET:
        return b[1] & 0x7Fu;
    case CORE_PLAYHEAD_PARAM_WINDOW:
        return b[2];
    case CORE_PLAYHEAD_PARAM_RESET:
        return b[3] & 0x03u;
    case CORE_PLAYHEAD_PARAM_DIV:
        return b[4] & 0x07u;
    case CORE_PLAYHEAD_PARAM_SWING:
        return b[5] & 0x1Fu;
    case CORE_PLAYHEAD_PARAM_STRIDE:
        return b[6] & 0x7Fu;
    default:
        return 0;
    }
}

static void base_set_field(uint8_t *b, int param, int value)
{
    switch (param) {
    case CORE_PLAYHEAD_PARAM_DIRECTION:
        b[0] = (uint8_t)((b[0] & 0xF8u) | (value & 0x07u));
        break;
    case CORE_PLAYHEAD_PARAM_OFFSET:
        b[1] = (uint8_t)((b[1] & 0x80u) | (value & 0x7Fu));
        break;
    case CORE_PLAYHEAD_PARAM_WINDOW:
        b[2] = (uint8_t)value;
        break;
    case CORE_PLAYHEAD_PARAM_RESET:
        b[3] = (uint8_t)((b[3] & 0xFCu) | (value & 0x03u));
        break;
    case CORE_PLAYHEAD_PARAM_DIV:
        b[4] = (uint8_t)((b[4] & 0xF8u) | (value & 0x07u));
        break;
    case CORE_PLAYHEAD_PARAM_SWING:
        b[5] = (uint8_t)((b[5] & 0xE0u) | (value & 0x1Fu));
        break;
    case CORE_PLAYHEAD_PARAM_STRIDE:
        b[6] = (uint8_t)((b[6] & 0x80u) | (value & 0x7Fu));
        break;
    default:
        break;
    }
}

int core_playhead_algo_get(const void *pattern, int track, int direction)
{
    uint8_t *base;
    int lo, hi, def, value;

    if (!pattern || track < 0 || track >= CORE_PLAYHEAD_TRACKS ||
        !algo_range(direction, &lo, &hi, &def))
        return CORE_PLAYHEAD_NONE;
    core_playhead_pattern_ready((void *)pattern);
    base = base_of(pattern);
    if (!base)
        return CORE_PLAYHEAD_NONE;
    base += (uint32_t)track * CORE_PLAYHEAD_PARAMS;
    value = (int)algo_bits_get(base, direction);
    if (value < lo)
        value = lo;
    if (value > hi)
        value = hi;
    return value;
}

int core_playhead_algo_set(void *pattern, int track, int direction, int value)
{
    uint8_t *base;
    int lo, hi, def;

    if (!pattern || track < 0 || track >= CORE_PLAYHEAD_TRACKS ||
        !algo_range(direction, &lo, &hi, &def))
        return -1;
    if (value < lo)
        value = lo;
    if (value > hi)
        value = hi;
    core_playhead_pattern_ready(pattern);
    base = base_of(pattern);
    if (!base)
        return -1;
    base += (uint32_t)track * CORE_PLAYHEAD_PARAMS;
    algo_bits_set(base, direction, (uint32_t)value);
    core_playhead_commit(pattern);
    /* PARAM is a single base edit; mirror it before returning so a power
     * cut cannot lose the last detent. */
    poc_mram_sync();
    return value;
}

static void track_defaults(void *pattern, int track)
{
    uint8_t *base = base_of(pattern) + (uint32_t)track * CORE_PLAYHEAD_PARAMS;

    /* FWD, OFFSET 0, FULL, PTN RST, DIV OFF, SWING OFF, STRIDE OFF. */
    base[0] = CORE_PLAYHEAD_DIRECTION_FWD;
    base[1] = 0;
    base[2] = CORE_PLAYHEAD_WINDOW_FULL;
    base[3] = CORE_PLAYHEAD_RESET_PTN_RST;
    base[4] = CORE_PLAYHEAD_DIV_OFF;
    base[5] = CORE_PLAYHEAD_SWING_OFF;
    base[6] = CORE_PLAYHEAD_STRIDE_OFF;
    base[7] = 0;
    algo_bits_set(base, CORE_PLAYHEAD_DIRECTION_FWD, 0);
    algo_bits_set(base, CORE_PLAYHEAD_DIRECTION_REV, 0);
    algo_bits_set(base, CORE_PLAYHEAD_DIRECTION_PEN, 0);
    algo_bits_set(base, CORE_PLAYHEAD_DIRECTION_BRN, 50);
    algo_bits_set(base, CORE_PLAYHEAD_DIRECTION_RND, 0);
    algo_bits_set(base, CORE_PLAYHEAD_DIRECTION_SHUFFLE, 1);
}

static void playhead_block_init(void *pattern, uint8_t *b)
{
    int track;

    if (!b)
        return;
    for (track = 0; track < CORE_PLAYHEAD_TRACKS; track++)
        track_defaults(pattern, track);
    fill(b + LOCKS_OFF, 0xFFu,
         (uint32_t)CORE_PLAYHEAD_TRACKS * CORE_PLAYHEAD_STEPS * LOCK_BYTES);
}

static int playhead_block_valid(const void *pattern, const uint8_t *b)
{
    (void)pattern;
    return playhead_valid_block(b);
}

static int playhead_block_header_ok(const void *pattern, const uint8_t *b)
{
    (void)pattern;
    return playhead_header_ok(b);
}

static void playhead_block_commit(void *pattern, uint8_t *b)
{
    (void)pattern;
    playhead_write_header(b);
}

static int playhead_block_enabled(void)
{
    return core_playhead_storage_on != 0;
}

const core_block_t core_playhead_block = {
    HEADER_MAGIC,
    BLOCK_SIZE,
    HEADER_VERSION,
    HEADER_SIZE,
    0xF9C0u,
    10u,
    0u,
    playhead_block_init,
    playhead_block_valid,
    playhead_block_header_ok,
    playhead_block_commit,
    playhead_block_enabled,
};

void core_playhead_pattern_init(void *pattern)
{
    core_blocks_pattern_init(pattern);
}

void core_playhead_adopt_tail(void *pattern)
{
    core_blocks_adopt_tail(pattern);
}

void core_playhead_pattern_ready(void *pattern)
{
    core_blocks_pattern_ready(pattern);
}

void core_playhead_loader_pre(void *step_data)
{
    core_blocks_loader_pre(step_data);
}

void core_playhead_loader_post(void *step_data, uint32_t verdict)
{
    core_blocks_loader_post(step_data, verdict);
}

void core_playhead_init_all(void)
{
    core_blocks_init_all();
}

static int param_min(int param)
{
    switch (param) {
    case CORE_PLAYHEAD_PARAM_STRIDE:
        return CORE_PLAYHEAD_STRIDE_MIN;
    default:
        return 0;
    }
}

static int param_max(int param)
{
    switch (param) {
    case CORE_PLAYHEAD_PARAM_DIRECTION:
        return CORE_PLAYHEAD_DIRECTION_SHUFFLE;
    case CORE_PLAYHEAD_PARAM_OFFSET:
        return 127;
    case CORE_PLAYHEAD_PARAM_WINDOW:
        return 128;
    case CORE_PLAYHEAD_PARAM_RESET:
        return CORE_PLAYHEAD_RESET_FREE;
    case CORE_PLAYHEAD_PARAM_PARAM:
        return CORE_PLAYHEAD_ALGO_MAX;
    case CORE_PLAYHEAD_PARAM_DIV:
        return CORE_PLAYHEAD_DIV_MAX;
    case CORE_PLAYHEAD_PARAM_SWING:
        return CORE_PLAYHEAD_SWING_MAX;
    case CORE_PLAYHEAD_PARAM_STRIDE:
        return CORE_PLAYHEAD_STRIDE_MAX;
    default:
        return -1;
    }
}

static int clamp(int param, int value)
{
    int lo = param_min(param);
    int hi = param_max(param);

    if (hi < 0)
        return -1;
    if (value < lo)
        return lo;
    if (value > hi)
        return hi;
    return value;
}

int core_playhead_base_get(const void *pattern, int track, int param)
{
    const uint8_t *base;
    int v;
    int dir;

    if (!pattern || track < 0 || track >= CORE_PLAYHEAD_TRACKS ||
        param < 0 || param >= CORE_PLAYHEAD_PARAMS)
        return CORE_PLAYHEAD_NONE;
    core_playhead_pattern_ready((void *)pattern);
    base = base_of(pattern);
    if (!base)
        return CORE_PLAYHEAD_NONE;
    base += (uint32_t)track * CORE_PLAYHEAD_PARAMS;
    if (param == CORE_PLAYHEAD_PARAM_PARAM) {
        dir = base[0] & 0x07u;
        if (dir < 0 || dir > CORE_PLAYHEAD_DIRECTION_SHUFFLE)
            dir = CORE_PLAYHEAD_DIRECTION_FWD;
        return core_playhead_algo_get(pattern, track, dir);
    }
    v = base_get_field(base, param);
    return clamp(param, v);
}

int core_playhead_base_set(void *pattern, int track, int param, int value)
{
    uint8_t *base;
    int v;
    int dir;

    if (!pattern || track < 0 || track >= CORE_PLAYHEAD_TRACKS ||
        param < 0 || param >= CORE_PLAYHEAD_PARAMS)
        return -1;
    core_playhead_pattern_ready(pattern);
    base = base_of(pattern);
    if (!base)
        return -1;
    base += (uint32_t)track * CORE_PLAYHEAD_PARAMS;
    if (param == CORE_PLAYHEAD_PARAM_PARAM) {
        dir = base[0] & 0x07u;
        if (dir < 0 || dir > CORE_PLAYHEAD_DIRECTION_SHUFFLE)
            dir = CORE_PLAYHEAD_DIRECTION_FWD;
        return core_playhead_algo_set(pattern, track, dir, value);
    }
    v = clamp(param, value);
    base_set_field(base, param, v);
    core_playhead_commit(pattern);
    poc_mram_sync();
    return v;
}

/* Lock record bit packing; see seq-playhead.h / the design document. */
struct lock_values {
    int direction;
    int reset;
    int div;
    int offset;
    int stride;
    int stride_on;
    int window;
    int param;
    int swing;
};

static void unpack_lock(const uint8_t *b, struct lock_values *v)
{
    v->direction = b[0] & 7u;
    v->reset = (b[0] >> 3) & 3u;
    v->div = (b[0] >> 5) & 7u;
    v->offset = b[1];
    v->stride = b[2] & 0x7Fu;
    v->stride_on = (b[2] & 0x80u) == 0;
    v->window = b[3];
    v->param = b[4];
    v->swing = b[5];
}

static void pack_lock(uint8_t *b, const struct lock_values *v)
{
    b[0] = (uint8_t)((v->direction & 7u) | ((v->reset & 3u) << 3) |
                     ((v->div & 7u) << 5));
    b[1] = (uint8_t)(v->offset & 0xFFu);
    b[2] = (uint8_t)((v->stride & 0x7Fu) | (v->stride_on ? 0u : 0x80u));
    b[3] = (uint8_t)(v->window & 0xFFu);
    b[4] = (uint8_t)v->param;
    b[5] = (uint8_t)(v->swing & 0xFFu);
}

static int lock_field(const struct lock_values *v, int param)
{
    switch (param) {
    case CORE_PLAYHEAD_PARAM_DIRECTION: return v->direction;
    case CORE_PLAYHEAD_PARAM_OFFSET: return v->offset;
    case CORE_PLAYHEAD_PARAM_WINDOW: return v->window;
    case CORE_PLAYHEAD_PARAM_RESET: return v->reset;
    case CORE_PLAYHEAD_PARAM_DIV: return v->div;
    case CORE_PLAYHEAD_PARAM_SWING: return v->swing;
    case CORE_PLAYHEAD_PARAM_STRIDE: return v->stride;
    case CORE_PLAYHEAD_PARAM_PARAM: return v->param;
    default: return -1;
    }
}

static int lock_sentinel(const struct lock_values *v, int param)
{
    switch (param) {
    case CORE_PLAYHEAD_PARAM_DIRECTION: return v->direction == 7;
    case CORE_PLAYHEAD_PARAM_OFFSET: return v->offset == 255;
    case CORE_PLAYHEAD_PARAM_WINDOW: return v->window == 255;
    case CORE_PLAYHEAD_PARAM_RESET: return v->reset == 3;
    case CORE_PLAYHEAD_PARAM_DIV: return v->div == 7;
    case CORE_PLAYHEAD_PARAM_SWING: return v->swing == 255;
    case CORE_PLAYHEAD_PARAM_STRIDE: return !v->stride_on;
    case CORE_PLAYHEAD_PARAM_PARAM: return v->param == 255;
    default: return 1;
    }
}

static void lock_set_sentinel(struct lock_values *v, int param)
{
    switch (param) {
    case CORE_PLAYHEAD_PARAM_DIRECTION: v->direction = 7; break;
    case CORE_PLAYHEAD_PARAM_OFFSET: v->offset = 255; break;
    case CORE_PLAYHEAD_PARAM_WINDOW: v->window = 255; break;
    case CORE_PLAYHEAD_PARAM_RESET: v->reset = 3; break;
    case CORE_PLAYHEAD_PARAM_DIV: v->div = 7; break;
    case CORE_PLAYHEAD_PARAM_SWING: v->swing = 255; break;
    case CORE_PLAYHEAD_PARAM_STRIDE: v->stride_on = 0; break;
    case CORE_PLAYHEAD_PARAM_PARAM: v->param = 255; break;
    default: break;
    }
}

static void lock_store(int param, struct lock_values *v, int value)
{
    switch (param) {
    case CORE_PLAYHEAD_PARAM_DIRECTION: v->direction = value; break;
    case CORE_PLAYHEAD_PARAM_OFFSET: v->offset = value; break;
    case CORE_PLAYHEAD_PARAM_WINDOW: v->window = value; break;
    case CORE_PLAYHEAD_PARAM_RESET: v->reset = value; break;
    case CORE_PLAYHEAD_PARAM_DIV: v->div = value; break;
    case CORE_PLAYHEAD_PARAM_SWING: v->swing = value; break;
    case CORE_PLAYHEAD_PARAM_STRIDE: v->stride = value; v->stride_on = 1; break;
    case CORE_PLAYHEAD_PARAM_PARAM: v->param = value; break;
    default: break;
    }
}

int core_playhead_lock_get(const void *pattern, int track, int step, int param)
{
    struct lock_values v;
    uint8_t *l;
    int value;

    if (!pattern || track < 0 || track >= CORE_PLAYHEAD_TRACKS ||
        step < 0 || step >= CORE_PLAYHEAD_STEPS ||
        param < 0 || param >= CORE_PLAYHEAD_PARAMS ||
        (param != CORE_PLAYHEAD_PARAM_DIRECTION &&
         param != CORE_PLAYHEAD_PARAM_PARAM &&
         param != CORE_PLAYHEAD_PARAM_DIV))
        return CORE_PLAYHEAD_NONE;
    core_playhead_pattern_ready((void *)pattern);
    l = lock_at(pattern, track, step);
    if (!l)
        return CORE_PLAYHEAD_NONE;
    unpack_lock(l, &v);
    if (lock_sentinel(&v, param))
        return CORE_PLAYHEAD_NONE;
    value = lock_field(&v, param);
    return clamp(param, value);
}

int core_playhead_lock_set(void *pattern, int track, int step, int param, int value)
{
    struct lock_values v;
    uint8_t *l;
    int clamped;

    if (!pattern || track < 0 || track >= CORE_PLAYHEAD_TRACKS ||
        step < 0 || step >= CORE_PLAYHEAD_STEPS ||
        param < 0 || param >= CORE_PLAYHEAD_PARAMS ||
        (param != CORE_PLAYHEAD_PARAM_DIRECTION &&
         param != CORE_PLAYHEAD_PARAM_PARAM &&
         param != CORE_PLAYHEAD_PARAM_DIV))
        return -1;
    clamped = clamp(param, value);
    core_playhead_pattern_ready(pattern);
    l = lock_at(pattern, track, step);
    if (!l)
        return -1;
    unpack_lock(l, &v);
    for (int i = 1; i < CORE_PLAYHEAD_PARAMS; i++) {
        /* DIV is an independent lock.  Keep it when PLAY or PARAM is
         * written, and keep the bundled PARAM when DIV is written. */
        if (i == CORE_PLAYHEAD_PARAM_DIV)
            continue;
        if (param == CORE_PLAYHEAD_PARAM_PARAM &&
            i == CORE_PLAYHEAD_PARAM_PARAM)
            continue;
        if (param == CORE_PLAYHEAD_PARAM_DIV &&
            i == CORE_PLAYHEAD_PARAM_PARAM)
            continue;
        lock_set_sentinel(&v, i);
    }
    lock_store(param, &v, clamped);
    pack_lock(l, &v);
    core_playhead_commit(pattern);
    return clamped;
}

int core_playhead_lock_clear(void *pattern, int track, int step, int param)
{
    struct lock_values v;
    uint8_t *l;

    if (!pattern || track < 0 || track >= CORE_PLAYHEAD_TRACKS ||
        step < 0 || step >= CORE_PLAYHEAD_STEPS ||
        param < 0 || param >= CORE_PLAYHEAD_PARAMS ||
        (param != CORE_PLAYHEAD_PARAM_DIRECTION &&
         param != CORE_PLAYHEAD_PARAM_PARAM &&
         param != CORE_PLAYHEAD_PARAM_DIV))
        return -1;
    core_playhead_pattern_ready(pattern);
    l = lock_at(pattern, track, step);
    if (!l)
        return -1;
    unpack_lock(l, &v);
    if (param == CORE_PLAYHEAD_PARAM_DIRECTION) {
        /* PLAY removes its bundled PARAM but leaves an independent DIV. */
        for (int i = 0; i < CORE_PLAYHEAD_PARAMS; i++) {
            if (i == CORE_PLAYHEAD_PARAM_DIV)
                continue;
            lock_set_sentinel(&v, i);
        }
    } else {
        lock_set_sentinel(&v, param);
    }
    pack_lock(l, &v);
    core_playhead_commit(pattern);
    return 0;
}

/* Rotate one track's lock records with the stock trig move.  The stock move
 * wraps at the track length, so the locks follow the same rotation. */
void core_playhead_move_locks(void *pattern, int track, int dir, int len)
{
    uint8_t *locks;
    uint8_t tmp[LOCK_BYTES];
    int step;

    if (!pattern || track < 0 || track >= CORE_PLAYHEAD_TRACKS ||
        len < 1 || len > CORE_PLAYHEAD_STEPS)
        return;
    core_playhead_pattern_ready(pattern);
    locks = locks_of(pattern);
    if (!locks)
        return;
    locks += (uint32_t)track * CORE_PLAYHEAD_STEPS * LOCK_BYTES;
    if (dir > 0) {
        copy_bytes(tmp, locks + (uint32_t)(len - 1) * LOCK_BYTES, LOCK_BYTES);
        for (step = len - 1; step > 0; step--)
            copy_bytes(locks + (uint32_t)step * LOCK_BYTES,
                       locks + (uint32_t)(step - 1) * LOCK_BYTES, LOCK_BYTES);
        copy_bytes(locks, tmp, LOCK_BYTES);
    } else {
        copy_bytes(tmp, locks, LOCK_BYTES);
        for (step = 0; step < len - 1; step++)
            copy_bytes(locks + (uint32_t)step * LOCK_BYTES,
                       locks + (uint32_t)(step + 1) * LOCK_BYTES, LOCK_BYTES);
        copy_bytes(locks + (uint32_t)(len - 1) * LOCK_BYTES, tmp, LOCK_BYTES);
    }
    core_playhead_commit(pattern);
}

void core_playhead_lock_clear_step(void *pattern, int track, int step)
{
    uint8_t *l;

    if (!pattern || track < 0 || track >= CORE_PLAYHEAD_TRACKS ||
        step < 0 || step >= CORE_PLAYHEAD_STEPS)
        return;
    core_playhead_pattern_ready(pattern);
    l = lock_at(pattern, track, step);
    if (!l)
        return;
    fill(l, 0xFFu, LOCK_BYTES);
    core_playhead_commit(pattern);
}

void core_playhead_lock_clear_track(void *pattern, int track)
{
    int step;

    if (!pattern || track < 0 || track >= CORE_PLAYHEAD_TRACKS)
        return;
    core_playhead_pattern_ready(pattern);
    for (step = 0; step < CORE_PLAYHEAD_STEPS; step++) {
        uint8_t *l = lock_at(pattern, track, step);
        if (l)
            fill(l, 0xFFu, LOCK_BYTES);
    }
    core_playhead_commit(pattern);
}

/* Clear the Playhead locks for steps whose stock trig disappeared. Called
 * once per Playhead page LED frame. */
void core_playhead_sync_trigs(int track)
{
    static uint32_t last[4];
    static int last_track = -1;
    void *pattern = core_active_pattern();
    uint32_t now[4] = { 0u, 0u, 0u, 0u };
    int step;

    if (!pattern || track < 0 || track >= CORE_PLAYHEAD_TRACKS)
        return;
    for (step = 0; step < CORE_PLAYHEAD_STEPS; step++) {
        uint16_t ev = *(volatile uint16_t *)((uintptr_t)pattern +
                                             (uint32_t)track * TRACK_STRIDE +
                                             (uint32_t)step * 2u);

        if (ev & 0x0005u)
            now[step >> 5] |= 1u << (step & 31u);
    }
    if (track == last_track) {
        for (step = 0; step < CORE_PLAYHEAD_STEPS; step++) {
            uint32_t bit = 1u << (step & 31u);

            if ((last[step >> 5] & bit) && !(now[step >> 5] & bit)) {
                int param;

                for (param = 0; param < CORE_PLAYHEAD_PARAMS; param++)
                    core_playhead_lock_clear(pattern, track, step, param);
                poc_mram_mark();
            }
        }
    }
    last[0] = now[0];
    last[1] = now[1];
    last[2] = now[2];
    last[3] = now[3];
    last_track = track;
}

void core_playhead_track_clear(void *pattern, int track)
{
    if (!pattern || track < 0 || track >= CORE_PLAYHEAD_TRACKS)
        return;
    core_playhead_pattern_ready(pattern);
    track_defaults(pattern, track);
    core_playhead_lock_clear_track(pattern, track);
    core_playhead_commit(pattern);
}

void core_playhead_base_copy(void *dst, int dst_track, const void *src, int src_track)
{
    uint8_t *d;
    const uint8_t *s;
    int i;

    if (!dst || !src || dst_track < 0 || dst_track >= CORE_PLAYHEAD_TRACKS ||
        src_track < 0 || src_track >= CORE_PLAYHEAD_TRACKS)
        return;
    core_playhead_pattern_ready(dst);
    core_playhead_pattern_ready((void *)src);
    d = base_of(dst);
    s = base_of(src);
    if (!d || !s)
        return;
    d += (uint32_t)dst_track * CORE_PLAYHEAD_PARAMS;
    s += (uint32_t)src_track * CORE_PLAYHEAD_PARAMS;
    for (i = 0; i < CORE_PLAYHEAD_PARAMS; i++)
        d[i] = s[i];
    core_playhead_commit(dst);
}

void core_playhead_track_copy(void *dst, int dst_track, const void *src, int src_track)
{
    int step;

    if (!dst || !src || dst_track < 0 || dst_track >= CORE_PLAYHEAD_TRACKS ||
        src_track < 0 || src_track >= CORE_PLAYHEAD_TRACKS)
        return;
    core_playhead_pattern_ready(dst);
    core_playhead_pattern_ready((void *)src);
    core_playhead_base_copy(dst, dst_track, src, src_track);
    for (step = 0; step < CORE_PLAYHEAD_STEPS; step++) {
        const uint8_t *s = lock_at(src, src_track, step);
        uint8_t *d = lock_at(dst, dst_track, step);
        int i;
        if (!s || !d)
            continue;
        for (i = 0; i < (int)LOCK_BYTES; i++)
            d[i] = s[i];
    }
    core_playhead_commit(dst);
}
