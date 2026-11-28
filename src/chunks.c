#include "defines.h"
#include "world.h"

/* Rail Dash's own chunk layouts, sections and scheduler table. The structure (sections,
 * randomizers, distance-gated weighted scheduler) is described in
 * docs/worldgen.md; the layouts below are original.
 *
 * Coordinates: lanes at x = -60 / 0 / 60, z in world units from the chunk start.
 * Movement budget when designing: a lane change needs ~90 units of z, a plain jump covers
 * ~300 (start) to ~600 (top speed) units, roofs are reachable only by ramp (or boots). */

#define L (-60)
#define M 0
#define R 60
#define LM 1
#define MM 2
#define RM 4

#define END            { N_END, 0, 0, 0, 0 }
#define AT(x, z)       { G_AT, x, z, 0, 0 }
#define MIRROR         { G_MIRROR, 0, 0, 50, 0 }
#define PICK           { G_PICK, 0, 0, 100, 0 }
#define CHANCE(p)      { G_CHANCE, 0, 0, p, 0 }
#define LANES(m, z)    { G_LANES, 0, z, m, 0 }
#define TRAIN(x, z, c)  { N_TRAIN, x, z, c, 3 }
#define TRAINC(x, z, c) { N_TRAIN, x, z, (c) | TR_COINS, 3 }
#define TRAINR(x, z, c) { N_TRAIN, x, z, (c) | TR_RAMP | TR_COINS, 2 }
#define MOVER(x, z, c, s)  { N_MOVER, x, z, c, s }
#define MOVERC(x, z, c, s) { N_MOVER, x, z, (c) | TR_COINS, s }
#define LOW(x, z)      { N_LOW, x, z, 0, 0 }
#define HIGH(x, z)     { N_HIGH, x, z, 0, 0 }
#define MID(x, z)      { N_MID, x, z, 0, 0 }
#define BLOCK(x, z)    { N_BLOCKER, x, z, 0, 0 }
#define BLOCKC(x, z)   { N_BLOCKER, x, z, 1, 0 }
#define CLUTTER(x, z)  { N_CLUTTER, x, z, 0, 0 }
#define PILLAR(x, z)   { N_PILLAR, x, z, 0, 0 }
#define POLE(x, z)     { N_POLE, x, z, 0, 0 }
#define GATE(open, z, len)  { N_GATE, 0, z, open, (len) / 16 }
#define PLATFORM(x, z, len) { N_PLATFORM, x, z, (len) / 16, 0 }
#define COIN(x, z)     { N_COIN, x, z, 0, COIN_H / 2 }
#define LINE(x, z, n)  { N_LINE, x, z, n, 0 }
#define ROOFLINE(x, z, n) { N_LINE, x, z, n, (TRAIN_H + COIN_H) / 2 }
#define PLATLINE(x, z, n) { N_LINE, x, z, n, (PLAT_H + COIN_H) / 2 }
#define ARC(x, z)      { N_ARC, x, z, 0, 0 }
#define PICKUP(x, z, g)     { N_PICKUP, x, z, g, 0 }
#define ROOFPICKUP(x, z, g) { N_PICKUP, x, z, g, (TRAIN_H + 18) / 2 }
#define PLATPICKUP(x, z, g) { N_PICKUP, x, z, g, (PLAT_H + 18) / 2 }

/* ---- opening / filler ---- */

static const cnode_t c_intro[] = {
    LINE(M, 250, 8),
    PICKUP(L, 950, PK_EASY),
    MIRROR, TRAIN(R, 800, 2), END,
    END,
};

static const cnode_t c_fallback[] = {
    LANES(LM | MM | RM, 100), LINE(0, 0, 5), END,
    END,
};

/* ---- early layouts ---- */

/* trains staggered left / right, a coin trail weaving between them */
static const cnode_t c_weave[] = {
    MIRROR,
        TRAIN(L, 300, 3),
        TRAIN(R, 620, 3),
        LINE(M, 260, 4),
        COIN(-30, 830), COIN(L, 920), COIN(L, 1010), COIN(L, 1100),
        TRAIN(M, 1300, 2),
        BLOCKC(L, 1450),
        PICKUP(R, 1450, PK_EASY),
        LINE(M, 1700, 4),
        POLE(30, 1880),
    END,
    END,
};

/* barrier rows with one train breaking the pattern */
static const cnode_t c_barriers[] = {
    BLOCK(L, 450), BLOCKC(M, 450), BLOCK(R, 450),
    MIRROR,
        TRAIN(L, 950, 2),
        BLOCKC(M, 1150),
        LINE(R, 950, 4),
        MID(R, 1400),
        PICKUP(M, 1350, PK_EASY),
    END,
    PICK,
        AT(0, 0), BLOCKC(M, 1800), BLOCK(L, 1850), BLOCK(R, 1850), END,
        AT(0, 0), LOW(L, 1800), HIGH(M, 1800), LOW(R, 1800), ARC(M, 1650), END,
    END,
    END,
};

/* parked trains with a barrier between them, then a ramp onto a roof */
static const cnode_t c_yard[] = {
    MIRROR,
        TRAIN(L, 150, 4),
        TRAIN(R, 300, 3),
        BLOCKC(M, 520),
        LANES(LM | RM, 1100), TRAINR(0, 0, 3), ROOFPICKUP(0, 380, PK_MEDIUM), END,
        TRAIN(M, 1250, 2),
        LINE(M, 1700, 5),
        POLE(-30, 1950),
    END,
    END,
};

/* rooftop run: ramps into the three lanes, the middle roof line is continuous */
static const cnode_t c_roofs[] = {
    MIRROR,
        TRAINR(M, 300, 3),
        TRAINC(M, 800, 4),
        TRAINC(M, 1460, 3),
        TRAIN(M, 1960, 2),
        BLOCKC(L, 450),
        TRAINR(L, 900, 4),
        LINE(L, 1650, 5),
        MID(L, 2150),
        TRAINR(R, 1000, 3),
        TRAIN(R, 1500, 4),
        ROOFPICKUP(M, 1700, PK_MEDIUM),
    END,
    END,
};

/* station: raised platforms on the side lanes, a slow train through the middle */
static const cnode_t c_station[] = {
    PLATFORM(L, 300, 544), PLATFORM(R, 300, 544),
    MIRROR,
        PLATLINE(L, 360, 5),
        PLATPICKUP(R, 560, PK_MEDIUM),
    END,
    MOVER(M, 820, 3, 1),
    POLE(30, 1100), POLE(-30, 1100),
    MIRROR,
        TRAIN(M, 1300, 3),
        BLOCKC(L, 1500),
        PLATFORM(R, 1300, 544),
        PLATLINE(R, 1360, 5),
    END,
    END,
};

/* ---- oncoming traffic ---- */

static const cnode_t c_oncoming[] = {
    MIRROR,
        TRAIN(L, 300, 5),
        MOVER(M, 900, 3, 2),
        LINE(R, 400, 6),
        BLOCKC(R, 1250),
        TRAINR(M, 1750, 2),
        LANES(LM | RM, 1950), MOVERC(0, 0, 3, 3), END,
    END,
    END,
};

/* tunnel gate: closed lanes are solid, a train comes at you once you are through */
static const cnode_t c_tunnel[] = {
    PICK,
        AT(0, 0),                               /* both sides open */
            GATE(LM | RM, 500, 384),
            LINE(L, 560, 4),
            LANES(LM | RM, 1250), MOVER(0, 0, 3, 2), END,
            PICKUP(M, 1600, PK_EASY),
        END,
        AT(0, 0),                               /* middle open */
            GATE(MM, 500, 384),
            LINE(M, 560, 4),
            MOVERC(M, 1250, 3, 2),
            BLOCK(L, 1550),
        END,
        MIRROR,                                 /* one side open */
            GATE(LM, 500, 384),
            TRAIN(R, 150, 1),
            LINE(L, 560, 4),
            MOVER(L, 1250, 3, 2),
            PICKUP(R, 1450, PK_MEDIUM),
        END,
    END,
    POLE(30, 1750),
    LINE(M, 1850, 4),
    END,
};

/* ---- composite "colonnade": pillars down the middle, traffic on the sides ---- */

static const cnode_t c_col_start[] = {
    LINE(M, 150, 4),
    PILLAR(M, 650),
    LANES(LM | RM, 650), MOVER(0, 0, 3, 2), END,
    END,
};

static const cnode_t c_col_mid_a[] = {
    PILLAR(M, 300),
    LANES(LM | RM, 300), MOVER(0, 0, 3, 2), END,
    LINE(M, 450, 5),
    PICKUP(M, 950, PK_SPECIAL),
    END,
};

static const cnode_t c_col_mid_b[] = {
    PILLAR(M, 300),
    LANES(LM | RM, 180), TRAIN(0, 0, 2), END,
    BLOCKC(M, 700),
    LINE(M, 850, 3),
    END,
};

static const cnode_t c_col_end[] = {
    PILLAR(M, 150),
    LINE(L, 300, 3), LINE(R, 300, 3),
    END,
};

/* ---- composite "single line": one busy middle track, clutter on the sides ---- */

static const cnode_t c_line_start[] = {
    MIRROR,
        TRAIN(R, 100, 4),
        CLUTTER(L, 480), ARC(L, 480),
        LINE(L, 150, 3),
    END,
    TRAIN(M, 300, 3),
    END,
};

static const cnode_t c_line_mid_a[] = {
    TRAIN(M, 200, 5),
    MIRROR,
        CLUTTER(L, 400), CLUTTER(R, 700), CLUTTER(L, 1000),
        LINE(R, 300, 3),
        PICKUP(L, 700, PK_EASY),
    END,
    END,
};

static const cnode_t c_line_mid_b[] = {
    MOVERC(M, 750, 3, 1),
    CLUTTER(L, 300), CLUTTER(R, 300),
    MIRROR,
        CLUTTER(R, 900), ARC(L, 900),
        POLE(-30, 1100),
    END,
    END,
};

static const cnode_t c_line_end[] = {
    LINE(M, 100, 4),
    END,
};

/* ---- late layouts ---- */

/* coin-heavy roof run */
static const cnode_t c_bonus[] = {
    TRAINR(L, 300, 4), TRAINR(M, 300, 4), TRAINR(R, 300, 4),
    TRAINC(L, 960, 4), TRAINC(M, 960, 4), TRAINC(R, 960, 4),
    MIRROR,
        TRAINC(M, 1620, 4),
        TRAINC(L, 1620, 3),
        ROOFPICKUP(M, 2000, PK_SPECIAL),
    END,
    END,
};

/* long mixed chunk: barrier squeeze, a gate, oncoming trains and a pillar */
static const cnode_t c_gauntlet[] = {
    MIRROR,
        TRAIN(L, 200, 5),
        BLOCKC(M, 450),
        MOVER(R, 800, 3, 2),
        BLOCK(M, 800),
        GATE(MM | RM, 1400, 384),
        TRAINR(L, 2000, 3),
        LANES(MM | RM, 2150), MOVER(0, 0, 3, 3), END,
        PILLAR(M, 2700),
        TRAIN(R, 2600, 2),
        LINE(L, 2700, 4),
        POLE(-30, 3150),
    END,
    END,
};

/* short dense chunks for long runs */
static const cnode_t c_rush[] = {
    MIRROR,
        MOVER(L, 400, 3, 4),
        TRAIN(R, 300, 2),
        MID(M, 400),
        LANES(LM | RM, 1000), MOVER(0, 0, 3, 3), END,
        BLOCKC(M, 1000),
    END,
    END,
};

static const cnode_t c_choke[] = {
    PILLAR(M, 300),
    LANES(LM | RM, 200), TRAIN(0, 0, 2), END,
    BLOCK(L, 900), BLOCKC(M, 900), BLOCK(R, 900),
    POLE(30, 1200), POLE(-30, 1200),
    END,
};

enum {
    C_INTRO, C_FALLBACK, C_WEAVE, C_BARRIERS, C_YARD, C_ROOFS, C_STATION, C_ONCOMING, C_TUNNEL,
    C_COL_START, C_COL_MID_A, C_COL_MID_B, C_COL_END,
    C_LINE_START, C_LINE_MID_A, C_LINE_MID_B, C_LINE_END,
    C_BONUS, C_GAUNTLET, C_RUSH, C_CHOKE,
};

const chunk_t chunks[] = {
    [C_INTRO] = { c_intro, 1500 },
    [C_FALLBACK] = { c_fallback, 600 },
    [C_WEAVE] = { c_weave, 2160 },
    [C_BARRIERS] = { c_barriers, 2160 },
    [C_YARD] = { c_yard, 2160 },
    [C_ROOFS] = { c_roofs, 2400 },
    [C_STATION] = { c_station, 2160 },
    [C_ONCOMING] = { c_oncoming, 2400 },
    [C_TUNNEL] = { c_tunnel, 2160 },
    [C_COL_START] = { c_col_start, 900 },
    [C_COL_MID_A] = { c_col_mid_a, 1080 },
    [C_COL_MID_B] = { c_col_mid_b, 1080 },
    [C_COL_END] = { c_col_end, 540 },
    [C_LINE_START] = { c_line_start, 900 },
    [C_LINE_MID_A] = { c_line_mid_a, 1260 },
    [C_LINE_MID_B] = { c_line_mid_b, 1260 },
    [C_LINE_END] = { c_line_end, 540 },
    [C_BONUS] = { c_bonus, 2700 },
    [C_GAUNTLET] = { c_gauntlet, 3420 },
    [C_RUSH] = { c_rush, 1440 },
    [C_CHOKE] = { c_choke, 1440 },
};

/* ---- sections ---- */

enum {
    S_INTRO, S_FALLBACK, S_WEAVE, S_BARRIERS, S_YARD, S_ROOFS, S_STATION, S_ONCOMING, S_TUNNEL,
    S_COLONNADE, S_COL_START, S_COL_MID, S_COL_END,
    S_LINE, S_LINE_START, S_LINE_MID, S_LINE_END,
    S_BONUS, S_GAUNTLET, S_DENSE, S_SHORT, S_COUNT,
};

#define ONE(c) (const uint8_t[]){ c }
static const uint8_t l_col[] = { S_COL_START, S_COL_MID, S_COL_MID, S_COL_END };
static const uint8_t l_col_mid[] = { C_COL_MID_A, C_COL_MID_B };
static const uint8_t l_line[] = { S_LINE_START, S_LINE_MID, S_LINE_MID, S_LINE_END };
static const uint8_t l_line_mid[] = { C_LINE_MID_A, C_LINE_MID_B };
static const uint8_t l_dense[] = { C_RUSH, C_CHOKE };

const section_t sections[] = {
    [S_INTRO] = { SEC_RANDOM_ONE, 1, ONE(C_INTRO) },
    [S_FALLBACK] = { SEC_RANDOM_ONE, 1, ONE(C_FALLBACK) },
    [S_WEAVE] = { SEC_RANDOM_ONE, 1, ONE(C_WEAVE) },
    [S_BARRIERS] = { SEC_RANDOM_ONE, 1, ONE(C_BARRIERS) },
    [S_YARD] = { SEC_RANDOM_ONE, 1, ONE(C_YARD) },
    [S_ROOFS] = { SEC_RANDOM_ONE, 1, ONE(C_ROOFS) },
    [S_STATION] = { SEC_RANDOM_ONE, 1, ONE(C_STATION) },
    [S_ONCOMING] = { SEC_RANDOM_ONE, 1, ONE(C_ONCOMING) },
    [S_TUNNEL] = { SEC_RANDOM_ONE, 1, ONE(C_TUNNEL) },
    [S_COLONNADE] = { SEC_COMPOSITE, 4, l_col },
    [S_COL_START] = { SEC_RANDOM_ONE, 1, ONE(C_COL_START) },
    [S_COL_MID] = { SEC_ALTERNATING, 2, l_col_mid },
    [S_COL_END] = { SEC_RANDOM_ONE, 1, ONE(C_COL_END) },
    [S_LINE] = { SEC_COMPOSITE, 4, l_line },
    [S_LINE_START] = { SEC_RANDOM_ONE, 1, ONE(C_LINE_START) },
    [S_LINE_MID] = { SEC_ALTERNATING, 2, l_line_mid },
    [S_LINE_END] = { SEC_RANDOM_ONE, 1, ONE(C_LINE_END) },
    [S_BONUS] = { SEC_RANDOM_ONE, 1, ONE(C_BONUS) },
    [S_GAUNTLET] = { SEC_RANDOM_ONE, 1, ONE(C_GAUNTLET) },
    [S_DENSE] = { SEC_SEQUENTIAL, 2, l_dense },
    [S_SHORT] = { SEC_RANDOM_ONE, 2, l_dense },
};
const uint8_t n_sections = S_COUNT;
const uint8_t sec_intro = S_INTRO, sec_fallback = S_FALLBACK;

/* Distance-gated weighted table (world units from the run start). The gates follow the
 * staging: easy layouts from 600, tunnels from 9000, long mixed chunks from
 * 12000, coin bonus from 22500, dense short chunks from 36000. Weights are Rail Dash's. */
const sched_t schedule[] = {
    { S_WEAVE,     0, 100,   600,     0, false },
    { S_BARRIERS,  0, 100,   600,     0, false },
    { S_YARD,      0, 100,   600,     0, false },
    { S_ROOFS,     0, 100,  1200,     0, false },
    { S_STATION,   0,  70,  1200, 24000, false },
    { S_ONCOMING,  0, 100,  3000,     0, false },
    { S_TUNNEL,    0, 150,  9000,     0, false },
    { S_COLONNADE, 0, 100, 12000,     0, false },
    { S_LINE,      0, 100, 12000,     0, false },
    { S_GAUNTLET,  0, 120, 12000,     0, false },
    { S_BONUS,     0,  60, 22500,     0, false },
    { S_DENSE,     0, 120, 36000,     0, false },
    { S_SHORT,     0, 150, 36000,     0, false },
};
const uint8_t n_schedule = sizeof(schedule) / sizeof(schedule[0]);
