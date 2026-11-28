#ifndef WORLD_H
#define WORLD_H

#include "defines.h"

/* ---- Route generation (see docs/worldgen.md) ----
 * scheduler entries -> sections -> chunks -> node trees with randomizers */

/* Chunk node. Group nodes (G_*) are followed by their children and closed by N_END; their
 * x/z offset the whole subtree. Item nodes emit objects. x and z are in world units, z
 * relative to the chunk start. */
typedef struct {
    uint8_t op;
    int8_t x;
    int16_t z;
    uint8_t a;
    uint8_t b;
} cnode_t;

enum {
    N_END = 0,
    /* groups */
    G_AT,           /* plain offset */
    G_MIRROR,       /* a: % chance to mirror the subtree in x */
    G_PICK,         /* a: % chance that one random child is active (else none) */
    G_CHANCE,       /* a: % chance the children are active */
    G_LANES,        /* a: lane mask (1 left, 2 middle, 4 right): subtree moves to one lane */
    /* items */
    N_TRAIN,        /* a: cars | TR_RAMP | TR_COINS, b: color (3 = random) */
    N_MOVER,        /* a: cars | TR_COINS, b: speed in halves of the run speed */
    N_LOW, N_HIGH, N_MID,
    N_BLOCKER,      /* random low / high / standard barrier; a = 1 adds its coins */
    N_DUMP, N_BUSH,
    N_CLUTTER,      /* side clutter: bush (2/3) or dumpster (1/3) */
    N_PILLAR,
    N_POLE,         /* signal post, x between lanes */
    N_GATE,         /* tunnel gate: a = open-lane mask, b = length / 16 */
    N_PLATFORM,     /* a = length / 16 */
    N_COIN,         /* b = height / 2 */
    N_LINE,         /* a = coin count, b = height / 2 (0: ground) */
    N_ARC,          /* 7-coin jump arc centred on z, stretched with the run speed */
    N_PICKUP,       /* a = spawn group (PK_*), b = height / 2 (0: ground) */
};

#define TR_CARS   7
#define TR_RAMP   0x40
#define TR_COINS  0x80

enum { PK_EASY = 1, PK_MEDIUM = 2, PK_SPECIAL = 3 };

typedef struct {
    const cnode_t *nodes;
    int16_t len;
} chunk_t;

enum { SEC_RANDOM_ONE, SEC_SEQUENTIAL, SEC_ALTERNATING, SEC_COMPOSITE };

typedef struct {
    uint8_t kind;
    uint8_t n;
    const uint8_t *list;    /* chunk ids, or section ids for SEC_COMPOSITE */
} section_t;

typedef struct {
    uint8_t section;
    uint8_t priority;
    uint16_t weight;
    int min_z, max_z;       /* distance window from the run start (0: open) */
    bool unique;
} sched_t;

extern const chunk_t chunks[];
extern const section_t sections[];
extern const uint8_t n_sections;
extern const sched_t schedule[];
extern const uint8_t n_schedule;
extern const uint8_t sec_intro, sec_fallback;

#define REPEAT_DIST   5700      /* a section isn't repeated within this distance */
#define GEN_AHEAD     2600      /* place chunks while the next anchor is this close */
#define SPAWN_AHEAD   1900      /* pending objects become live this far ahead */

void world_reset(int pd, bool generate);
void world_update(int pd);
unsigned int rnd(unsigned int n);
void rnd_seed(uint32_t s);

#endif
