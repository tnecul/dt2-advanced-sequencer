/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Advanced Sequencer: per-pattern Playhead block (see seq-playhead.h).
 *
 * The block occupies the last rows of the pattern's 6-byte step-value pool at
 * pattern + 0xF000, size 0x3A50 (2488 rows x 6 bytes).  Each physical row is
 * [0xFF][five logical bytes].  The stock pattern loader scans every 6-byte
 * row in the pool and skips a row only when its first byte is 0xFF.  TELOS
 * links the companion after the boot project decode, so this encoding makes
 * the stock scan skip the block; the base hooks stage the same physical rows
 * on later project loads and saves.
 *
 * Logical layout (0x3090 bytes, packed five bytes into each physical row):
 *   0x000  16  header: 'ASQ1', version, header size, block size, CRC32
 *   0x010 128  base table: 16 tracks x 8 bytes
 *   0x090 12288 locks: 16 tracks x 128 steps x 6 bytes
 *   0x3090     end
 */
#include <stdint.h>

#include "asq/core.h"
#include "asq-blocks.h"
#include "seq-playhead.h"

#define PATTERN_COUNT 128u
#define BLOCK_SIZE 0x3090u
#define BLOCK_PHYS_SIZE 0x3A50u
#define BLOCK_ROW_BYTES 6u
#define BLOCK_PAYLOAD 5u
#define BLOCK_ROWS 2488u
#define LEGACY_BLOCK_OFF 0xF9C0u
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

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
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

/* Logical byte access through the 0xFF-marked physical rows. */
static uint8_t lget(const uint8_t *b, uint32_t off)
{
    return b[(off / BLOCK_PAYLOAD) * BLOCK_ROW_BYTES + 1u +
             (off % BLOCK_PAYLOAD)];
}

static void lput(uint8_t *b, uint32_t off, uint8_t v)
{
    b[(off / BLOCK_PAYLOAD) * BLOCK_ROW_BYTES + 1u +
      (off % BLOCK_PAYLOAD)] = v;
}

static uint32_t lget32(const uint8_t *b, uint32_t off)
{
    return (uint32_t)lget(b, off) << 24 | (uint32_t)lget(b, off + 1u) << 16 |
           (uint32_t)lget(b, off + 2u) << 8 | lget(b, off + 3u);
}

static void lput32(uint8_t *b, uint32_t off, uint32_t v)
{
    lput(b, off, (uint8_t)(v >> 24));
    lput(b, off + 1u, (uint8_t)(v >> 16));
    lput(b, off + 2u, (uint8_t)(v >> 8));
    lput(b, off + 3u, (uint8_t)v);
}

static void lfill(uint8_t *b, uint32_t off, uint8_t v, uint32_t n)
{
    while (n--)
        lput(b, off++, v);
}

static uint32_t base_offset(int track)
{
    return BASE_OFF + (uint32_t)track * CORE_PLAYHEAD_PARAMS;
}

static uint32_t lock_offset(int track, int step)
{
    return LOCKS_OFF +
           ((uint32_t)track * CORE_PLAYHEAD_STEPS + (uint32_t)step) *
               LOCK_BYTES;
}

static void base_read(const uint8_t *b, int track, uint8_t *e)
{
    uint32_t off = base_offset(track);
    int i;

    for (i = 0; i < CORE_PLAYHEAD_PARAMS; i++)
        e[i] = lget(b, off + (uint32_t)i);
}

static void base_write(uint8_t *b, int track, const uint8_t *e)
{
    uint32_t off = base_offset(track);
    int i;

    for (i = 0; i < CORE_PLAYHEAD_PARAMS; i++)
        lput(b, off + (uint32_t)i, e[i]);
}

static void lock_read(const uint8_t *b, int track, int step, uint8_t *l)
{
    uint32_t off = lock_offset(track, step);
    int i;

    for (i = 0; i < (int)LOCK_BYTES; i++)
        l[i] = lget(b, off + (uint32_t)i);
}

static void lock_write(uint8_t *b, int track, int step, const uint8_t *l)
{
    uint32_t off = lock_offset(track, step);
    int i;

    for (i = 0; i < (int)LOCK_BYTES; i++)
        lput(b, off + (uint32_t)i, l[i]);
}

/* CRC-32 (reflected, polynomial 0xedb88320), nibble table. */
static const uint32_t crc_nibble[16] = {
    0x00000000u, 0x1db71064u, 0x3b6e20c8u, 0x26d930acu,
    0x76dc4190u, 0x6b6b51f4u, 0x4db26158u, 0x5005713cu,
    0xedb88320u, 0xf00f9344u, 0xd6d6a3e8u, 0xcb61b38cu,
    0x9b64c2b0u, 0x86d3d2d4u, 0xa00ae278u, 0xbdbdf21cu,
};

static uint32_t crc32_logical(const uint8_t *b)
{
    uint32_t c = 0xffffffffu;
    uint32_t off;

    for (off = HEADER_SIZE; off < BLOCK_SIZE; off++) {
        c ^= lget(b, off);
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
    lput32(b, 0, HEADER_MAGIC);
    lput(b, 4, (uint8_t)(HEADER_VERSION >> 8));
    lput(b, 5, (uint8_t)HEADER_VERSION);
    lput(b, 6, (uint8_t)(HEADER_SIZE >> 8));
    lput(b, 7, (uint8_t)HEADER_SIZE);
    lput32(b, 8, BLOCK_SIZE);
    lput32(b, 12, crc32_logical(b));
    poc_mram_mark();
}

static int playhead_header_ok(const uint8_t *b)
{
    if (!b)
        return 0;
    if (lget32(b, 0) != HEADER_MAGIC)
        return 0;
    if (((uint32_t)lget(b, 4) << 8 | lget(b, 5)) != HEADER_VERSION)
        return 0;
    if (((uint32_t)lget(b, 6) << 8 | lget(b, 7)) != HEADER_SIZE)
        return 0;
    return lget32(b, 8) == BLOCK_SIZE;
}

static int playhead_valid_block(const uint8_t *b)
{
    uint32_t row;

    if (!playhead_header_ok(b))
        return 0;
    for (row = 0; row < BLOCK_ROWS; row++) {
        if (b[row * BLOCK_ROW_BYTES] != 0xFFu)
            return 0;
    }
    return lget32(b, 12) == crc32_logical(b);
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
    uint8_t entry[CORE_PLAYHEAD_PARAMS];
    const uint8_t *b;
    int lo, hi, def, value;

    if (!pattern || track < 0 || track >= CORE_PLAYHEAD_TRACKS ||
        !algo_range(direction, &lo, &hi, &def))
        return CORE_PLAYHEAD_NONE;
    core_playhead_pattern_ready((void *)pattern);
    b = block_of(pattern);
    if (!b)
        return CORE_PLAYHEAD_NONE;
    base_read(b, track, entry);
    value = (int)algo_bits_get(entry, direction);
    if (value < lo)
        value = lo;
    if (value > hi)
        value = hi;
    return value;
}

int core_playhead_algo_set(void *pattern, int track, int direction, int value)
{
    uint8_t entry[CORE_PLAYHEAD_PARAMS];
    uint8_t *b;
    int lo, hi, def;

    if (!pattern || track < 0 || track >= CORE_PLAYHEAD_TRACKS ||
        !algo_range(direction, &lo, &hi, &def))
        return -1;
    if (value < lo)
        value = lo;
    if (value > hi)
        value = hi;
    core_playhead_pattern_ready(pattern);
    b = block_of(pattern);
    if (!b)
        return -1;
    base_read(b, track, entry);
    algo_bits_set(entry, direction, (uint32_t)value);
    base_write(b, track, entry);
    core_playhead_commit(pattern);
    /* PARAM is a single base edit; mirror it before returning so a power
     * cut cannot lose the last detent. */
    poc_mram_sync();
    return value;
}

static void track_defaults_block(uint8_t *b, int track)
{
    uint8_t entry[CORE_PLAYHEAD_PARAMS];

    fill(entry, 0, sizeof(entry));
    /* FWD, OFFSET 0, FULL, PTN RST, DIV OFF, SWING OFF, STRIDE OFF. */
    entry[0] = CORE_PLAYHEAD_DIRECTION_FWD;
    entry[1] = 0;
    entry[2] = CORE_PLAYHEAD_WINDOW_FULL;
    entry[3] = CORE_PLAYHEAD_RESET_PTN_RST;
    entry[4] = CORE_PLAYHEAD_DIV_OFF;
    entry[5] = CORE_PLAYHEAD_SWING_OFF;
    entry[6] = CORE_PLAYHEAD_STRIDE_OFF;
    entry[7] = 0;
    algo_bits_set(entry, CORE_PLAYHEAD_DIRECTION_FWD, 0);
    algo_bits_set(entry, CORE_PLAYHEAD_DIRECTION_REV, 0);
    algo_bits_set(entry, CORE_PLAYHEAD_DIRECTION_PEN, 0);
    algo_bits_set(entry, CORE_PLAYHEAD_DIRECTION_BRN, 50);
    algo_bits_set(entry, CORE_PLAYHEAD_DIRECTION_RND, 0);
    algo_bits_set(entry, CORE_PLAYHEAD_DIRECTION_SHUFFLE, 1);
    base_write(b, track, entry);
}

static void track_defaults(void *pattern, int track)
{
    uint8_t *b = block_of(pattern);

    if (b)
        track_defaults_block(b, track);
}

static void playhead_block_init(void *pattern, uint8_t *b)
{
    int track;

    if (!b)
        return;
    fill(b, 0xFFu, BLOCK_PHYS_SIZE);
    for (track = 0; track < CORE_PLAYHEAD_TRACKS; track++)
        track_defaults_block(b, track);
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
    BLOCK_PHYS_SIZE,
    HEADER_VERSION,
    HEADER_SIZE,
    0xF000u,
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

/* The version 3 block was stored raw at pattern + 0xF9C0.  The new physical
 * range starts at 0xF000 and covers it.  Save the raw block when its v3
 * header is recognizable (even if the stock boot scan already made its CRC
 * stale), clear the old rows so tail adoption cannot mistake them for stock
 * p-lock rows, initialize the new layout, then encode the saved bytes and
 * reseal the header under the new version. */
static uint8_t s_old_block[BLOCK_SIZE];

static int legacy_v3_header(const uint8_t *raw)
{
    if (get32(raw) != HEADER_MAGIC)
        return 0;
    if (((uint32_t)raw[4] << 8 | raw[5]) != 3u)
        return 0;
    if (((uint32_t)raw[6] << 8 | raw[7]) != HEADER_SIZE)
        return 0;
    return get32(raw + 8) == BLOCK_SIZE;
}

static void encode_raw_block(uint8_t *b, const uint8_t *raw)
{
    uint32_t off;

    fill(b, 0xFFu, BLOCK_PHYS_SIZE);
    for (off = 0; off < BLOCK_SIZE; off++)
        lput(b, off, raw[off]);
}

void core_playhead_boot_init(void)
{
    uint8_t *p = (uint8_t *)(uintptr_t)ASQ_FW_PATTERNS;
    uint32_t stride = (uint32_t)(uintptr_t)ASQ_FW_PATTERN_SIZE;
    uint32_t i;

    if (!stride)
        return;
    for (i = 0; i < PATTERN_COUNT; i++, p += stride) {
        uint8_t *old = p + LEGACY_BLOCK_OFF;
        int old_header = legacy_v3_header(old);

        if (old_header) {
            /* The old raw block can have lost bytes to the stock row scan
             * before TELOS linked us; keep every surviving field and let the
             * new header/CRC seal it. */
            copy_bytes(s_old_block, old, BLOCK_SIZE);
            fill(old, 0xFFu, BLOCK_SIZE);
        }
        core_blocks_pattern_ready(p);
        if (old_header) {
            uint8_t *b = block_of(p);

            if (b) {
                encode_raw_block(b, s_old_block);
                playhead_write_header(b);
            }
        }
        core_blocks_rebuild_rows(p);
    }
    /* Every pattern now has its block and stock row state validated; let the
     * base mark the project ready without re-running the work. */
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
    uint8_t entry[CORE_PLAYHEAD_PARAMS];
    const uint8_t *b;
    int v;
    int dir;

    if (!pattern || track < 0 || track >= CORE_PLAYHEAD_TRACKS ||
        param < 0 || param >= CORE_PLAYHEAD_PARAMS)
        return CORE_PLAYHEAD_NONE;
    core_playhead_pattern_ready((void *)pattern);
    b = block_of(pattern);
    if (!b)
        return CORE_PLAYHEAD_NONE;
    base_read(b, track, entry);
    if (param == CORE_PLAYHEAD_PARAM_PARAM) {
        dir = entry[0] & 0x07u;
        if (dir < 0 || dir > CORE_PLAYHEAD_DIRECTION_SHUFFLE)
            dir = CORE_PLAYHEAD_DIRECTION_FWD;
        return core_playhead_algo_get(pattern, track, dir);
    }
    v = base_get_field(entry, param);
    return clamp(param, v);
}

int core_playhead_base_set(void *pattern, int track, int param, int value)
{
    uint8_t entry[CORE_PLAYHEAD_PARAMS];
    uint8_t *b;
    int v;
    int dir;

    if (!pattern || track < 0 || track >= CORE_PLAYHEAD_TRACKS ||
        param < 0 || param >= CORE_PLAYHEAD_PARAMS)
        return -1;
    core_playhead_pattern_ready(pattern);
    b = block_of(pattern);
    if (!b)
        return -1;
    base_read(b, track, entry);
    if (param == CORE_PLAYHEAD_PARAM_PARAM) {
        dir = entry[0] & 0x07u;
        if (dir < 0 || dir > CORE_PLAYHEAD_DIRECTION_SHUFFLE)
            dir = CORE_PLAYHEAD_DIRECTION_FWD;
        return core_playhead_algo_set(pattern, track, dir, value);
    }
    v = clamp(param, value);
    base_set_field(entry, param, v);
    base_write(b, track, entry);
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
    uint8_t rec[LOCK_BYTES];
    const uint8_t *b;
    int value;

    if (!pattern || track < 0 || track >= CORE_PLAYHEAD_TRACKS ||
        step < 0 || step >= CORE_PLAYHEAD_STEPS ||
        param < 0 || param >= CORE_PLAYHEAD_PARAMS ||
        (param != CORE_PLAYHEAD_PARAM_DIRECTION &&
         param != CORE_PLAYHEAD_PARAM_PARAM &&
         param != CORE_PLAYHEAD_PARAM_DIV))
        return CORE_PLAYHEAD_NONE;
    core_playhead_pattern_ready((void *)pattern);
    b = block_of(pattern);
    if (!b)
        return CORE_PLAYHEAD_NONE;
    lock_read(b, track, step, rec);
    unpack_lock(rec, &v);
    if (lock_sentinel(&v, param))
        return CORE_PLAYHEAD_NONE;
    value = lock_field(&v, param);
    return clamp(param, value);
}

int core_playhead_lock_set(void *pattern, int track, int step, int param, int value)
{
    struct lock_values v;
    uint8_t rec[LOCK_BYTES];
    uint8_t *b;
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
    b = block_of(pattern);
    if (!b)
        return -1;
    lock_read(b, track, step, rec);
    unpack_lock(rec, &v);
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
    pack_lock(rec, &v);
    lock_write(b, track, step, rec);
    core_playhead_commit(pattern);
    return clamped;
}

int core_playhead_lock_clear(void *pattern, int track, int step, int param)
{
    struct lock_values v;
    uint8_t rec[LOCK_BYTES];
    uint8_t *b;

    if (!pattern || track < 0 || track >= CORE_PLAYHEAD_TRACKS ||
        step < 0 || step >= CORE_PLAYHEAD_STEPS ||
        param < 0 || param >= CORE_PLAYHEAD_PARAMS ||
        (param != CORE_PLAYHEAD_PARAM_DIRECTION &&
         param != CORE_PLAYHEAD_PARAM_PARAM &&
         param != CORE_PLAYHEAD_PARAM_DIV))
        return -1;
    core_playhead_pattern_ready(pattern);
    b = block_of(pattern);
    if (!b)
        return -1;
    lock_read(b, track, step, rec);
    unpack_lock(rec, &v);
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
    pack_lock(rec, &v);
    lock_write(b, track, step, rec);
    core_playhead_commit(pattern);
    return 0;
}

/* Rotate one track's lock records with the stock trig move.  The stock move
 * wraps at the track length, so the locks follow the same rotation. */
void core_playhead_move_locks(void *pattern, int track, int dir, int len)
{
    uint8_t *b;
    uint8_t tmp[LOCK_BYTES];
    uint8_t rec[LOCK_BYTES];
    int step;

    if (!pattern || track < 0 || track >= CORE_PLAYHEAD_TRACKS ||
        len < 1 || len > CORE_PLAYHEAD_STEPS)
        return;
    core_playhead_pattern_ready(pattern);
    b = block_of(pattern);
    if (!b)
        return;
    if (dir > 0) {
        lock_read(b, track, len - 1, tmp);
        for (step = len - 1; step > 0; step--) {
            lock_read(b, track, step - 1, rec);
            lock_write(b, track, step, rec);
        }
        lock_write(b, track, 0, tmp);
    } else {
        lock_read(b, track, 0, tmp);
        for (step = 0; step < len - 1; step++) {
            lock_read(b, track, step + 1, rec);
            lock_write(b, track, step, rec);
        }
        lock_write(b, track, len - 1, tmp);
    }
    core_playhead_commit(pattern);
}

void core_playhead_lock_clear_step(void *pattern, int track, int step)
{
    uint8_t *b;

    if (!pattern || track < 0 || track >= CORE_PLAYHEAD_TRACKS ||
        step < 0 || step >= CORE_PLAYHEAD_STEPS)
        return;
    core_playhead_pattern_ready(pattern);
    b = block_of(pattern);
    if (!b)
        return;
    lfill(b, lock_offset(track, step), 0xFFu, LOCK_BYTES);
    core_playhead_commit(pattern);
}

void core_playhead_lock_clear_track(void *pattern, int track)
{
    uint8_t *b;
    int step;

    if (!pattern || track < 0 || track >= CORE_PLAYHEAD_TRACKS)
        return;
    core_playhead_pattern_ready(pattern);
    b = block_of(pattern);
    if (!b)
        return;
    for (step = 0; step < CORE_PLAYHEAD_STEPS; step++)
        lfill(b, lock_offset(track, step), 0xFFu, LOCK_BYTES);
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
    uint8_t entry[CORE_PLAYHEAD_PARAMS];
    uint8_t *d;
    const uint8_t *s;

    if (!dst || !src || dst_track < 0 || dst_track >= CORE_PLAYHEAD_TRACKS ||
        src_track < 0 || src_track >= CORE_PLAYHEAD_TRACKS)
        return;
    core_playhead_pattern_ready(dst);
    core_playhead_pattern_ready((void *)src);
    d = block_of(dst);
    s = block_of(src);
    if (!d || !s)
        return;
    base_read(s, src_track, entry);
    base_write(d, dst_track, entry);
    core_playhead_commit(dst);
}

void core_playhead_track_copy(void *dst, int dst_track, const void *src, int src_track)
{
    uint8_t rec[LOCK_BYTES];
    uint8_t *d;
    const uint8_t *s;
    int step;

    if (!dst || !src || dst_track < 0 || dst_track >= CORE_PLAYHEAD_TRACKS ||
        src_track < 0 || src_track >= CORE_PLAYHEAD_TRACKS)
        return;
    core_playhead_pattern_ready(dst);
    core_playhead_pattern_ready((void *)src);
    core_playhead_base_copy(dst, dst_track, src, src_track);
    d = block_of(dst);
    s = block_of(src);
    if (!d || !s)
        return;
    for (step = 0; step < CORE_PLAYHEAD_STEPS; step++) {
        lock_read(s, src_track, step, rec);
        lock_write(d, dst_track, step, rec);
    }
    core_playhead_commit(dst);
}
