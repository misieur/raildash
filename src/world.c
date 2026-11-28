#include <string.h>

#include "defines.h"
#include "world.h"

/* Route generator, see docs/worldgen.md:
 *  - a weighted scheduler picks the next section from the entries whose distance window
 *    contains the current anchor, skipping sections placed less than REPEAT_DIST ago;
 *  - a section expands into chunks (random one / sequential / alternating / composite);
 *  - each chunk's node tree is resolved once, applying its randomizers (mirror, pick one,
 *    chance, random lane), into a z-sorted pending queue;
 *  - pending objects become live SPAWN_AHEAD units in front of the player. */

obj_t objs[MAX_OBJS];
uint8_t live[MAX_OBJS];
uint8_t nlive;

static uint32_t rng_state = 0x1234567;

unsigned int rnd(unsigned int n) {
    /* xorshift32 */
    uint32_t x = rng_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rng_state = x;
    return (unsigned int)((x >> 8) & 0xFFFF) % n;
}

void rnd_seed(uint32_t s) { rng_state = s ? s : 0xBEEF; }

/* ------------------------------------------------------------------------ */
/* Scheduler state                                                           */
/* ------------------------------------------------------------------------ */

#define MAX_SECTIONS 32
#define MAX_SCHED    32
#define QUEUE_N      16

static int start_d;                     /* route origin (distances are measured from it) */
static int gen_d;                       /* next chunk anchor */
static bool generating;
static int last_end[MAX_SECTIONS];      /* end distance of the section's last placement */
static int8_t alt_next[MAX_SECTIONS];   /* alternating sections: next index (-1: unset) */
static bool used[MAX_SCHED];            /* unique entries already chosen */
static uint8_t q_chunk[QUEUE_N], q_sec[QUEUE_N];
static uint8_t q_head, q_n;
static int last_power_d;

#define NO_END (-0x7FFFFF)

static void queue_chunk(uint8_t chunk, uint8_t top) {
    if (q_n >= QUEUE_N) return;
    uint8_t i = (uint8_t)((q_head + q_n) % QUEUE_N);
    q_chunk[i] = chunk;
    q_sec[i] = top;
    q_n++;
}

/* Expands a section into queued chunks. `top` is the scheduled section the chunks are
 * credited to for the repeat-distance rule. */
static void expand(uint8_t s, uint8_t top) {
    const section_t *sc = &sections[s];
    switch (sc->kind) {
        case SEC_RANDOM_ONE:
            queue_chunk(sc->list[rnd(sc->n)], top);
            break;
        case SEC_SEQUENTIAL:
            for (uint8_t i = 0; i < sc->n; i++) queue_chunk(sc->list[i], top);
            break;
        case SEC_ALTERNATING: {
            /* first use starts at a random index, then round-robin */
            if (alt_next[s] < 0) alt_next[s] = (int8_t)rnd(sc->n);
            uint8_t i = (uint8_t)alt_next[s];
            queue_chunk(sc->list[i], top);
            alt_next[s] = (int8_t)((i + 1) % sc->n);
            break;
        }
        case SEC_COMPOSITE:
            for (uint8_t i = 0; i < sc->n; i++) expand(sc->list[i], top);
            break;
    }
}

#ifdef FORCE_SECTION
static uint8_t forced_pick(void) { return FORCE_SECTION; }
#endif

/* Scheduler: distance window, unique, repeat distance, then the
 * highest priority present, then a weighted draw. Falls back when nothing qualifies. */
static uint8_t choose_section(int pos) {
#ifdef FORCE_SECTION
    return forced_pick();
#endif
    static uint8_t cand[MAX_SCHED];
    uint8_t nc = 0, top_prio = 0;
    for (uint8_t i = 0; i < n_schedule; i++) {
        const sched_t *e = &schedule[i];
        if (e->min_z > 0 && e->min_z >= pos) continue;
        if (e->max_z > 0 && e->max_z <= pos) continue;
        if (e->unique && used[i]) continue;
        if (last_end[e->section] != NO_END && last_end[e->section] + REPEAT_DIST > pos) continue;
        cand[nc++] = i;
        if (e->priority > top_prio) top_prio = e->priority;
    }
    unsigned int total = 0;
    uint8_t n = 0;
    for (uint8_t k = 0; k < nc; k++) {
        const sched_t *e = &schedule[cand[k]];
        if (e->priority != top_prio || !e->weight) continue;
        cand[n++] = cand[k];
        total += e->weight;
    }
    if (!total) return sec_fallback;
    unsigned int r = rnd(total);
    for (uint8_t k = 0; k < n; k++) {
        const sched_t *e = &schedule[cand[k]];
        if (r < e->weight) {
            if (e->unique) used[cand[k]] = true;
            return e->section;
        }
        r -= e->weight;
    }
    return sec_fallback;
}

/* ------------------------------------------------------------------------ */
/* Pending objects                                                           */
/* ------------------------------------------------------------------------ */

/* Pending objects, compact (BSS is tight): z-sorted per chunk, spawned in order. */
typedef struct {
    int16_t x;
    int16_t len;
    int d;
    uint8_t h;
    uint8_t type, flags, sub, spd;
} pend_t;

#define PEND_N 160
#define CHUNK_MAX 100           /* room kept free before resolving a chunk */
static pend_t pend[PEND_N];
static uint8_t p_head, p_n;     /* live range: pend[p_head .. p_n) */
static uint8_t c_n;             /* objects of the chunk being resolved, at pend[p_n ..] */

static pend_t *emit(uint8_t type, int d, int x, int h, int len) {
    if (p_n + c_n >= PEND_N) return NULL;
    pend_t *o = &pend[p_n + c_n++];
    o->type = type;
    o->d = d;
    o->x = (int16_t)x;
    o->h = (uint8_t)h;
    o->len = (int16_t)len;
    o->flags = o->sub = o->spd = 0;
    return o;
}

static void begin_chunk(void) {
    if (p_head && p_n + CHUNK_MAX > PEND_N) {
        memmove(pend, pend + p_head, (size_t)(p_n - p_head) * sizeof(pend_t));
        p_n -= p_head;
        p_head = 0;
    }
    c_n = 0;
}

/* sorts the resolved chunk by distance and appends it to the queue: shell sort on an
 * index array, then the records are permuted in place by following cycles (an insertion
 * sort moving the 12-byte records took up to ~100 ms on big chunks).
 * minsize, noinline: ez80 clang v15 reused IX (the frame pointer) here when inlined. */
__attribute__((minsize, noinline)) static void flush_chunk(void) {
    static uint8_t ix[PEND_N];
    pend_t *c = &pend[p_n];
    uint8_t n = c_n;
    bool sorted = true;
    for (uint8_t i = 0; i < n; i++) {
        ix[i] = i;
        if (i && c[i].d < c[i - 1].d) sorted = false;
    }
    if (!sorted) {
        static const uint8_t gaps[] = { 23, 10, 4, 1 };
        for (uint8_t gi = 0; gi < sizeof(gaps); gi++) {
            uint8_t gap = gaps[gi];
            for (uint8_t i = gap; i < n; i++) {
                uint8_t iv = ix[i], j = i;
                int kv = c[iv].d;
                while (j >= gap && c[ix[j - gap]].d > kv) {
                    ix[j] = ix[j - gap];
                    j -= gap;
                }
                ix[j] = iv;
            }
        }
        /* position i takes record ix[i] */
        for (uint8_t i = 0; i < n; i++) {
            if (ix[i] == i) continue;
            pend_t t = c[i];
            uint8_t j = i;
            for (;;) {
                uint8_t k = ix[j];
                ix[j] = j;
                if (k == i) { c[j] = t; break; }
                c[j] = c[k];
                j = k;
            }
        }
    }
    p_n += c_n;
    c_n = 0;
}

static uint8_t spawn_hint;

static bool spawn_live(const pend_t *src, int pd) {
    for (int n = 0; n < MAX_OBJS; n++) {
        uint8_t i = spawn_hint;
        spawn_hint = (uint8_t)((spawn_hint + 1) % MAX_OBJS);
        obj_t *o = &objs[i];
        if (o->type == T_NONE) {
            live[nlive++] = i;
            o->type = src->type;
            o->flags = src->flags;
            o->sub = src->sub;
            o->spd = src->spd;
            o->x = src->x;
            o->h = src->h;
            o->len = src->len;
            o->ad = src->d;
            o->d = (src->flags & F_MOVING) ? src->d + (((src->d - pd) * src->spd) >> 1) : src->d;
            return true;
        }
    }
    return false;
}

/* ------------------------------------------------------------------------ */
/* Chunk resolution                                                          */
/* ------------------------------------------------------------------------ */

#define COIN_GAP    90          /* coin lines: 90 units apart */
#define JUMP_FRAMES 27          /* airtime of a plain jump (2 * JUMP_V / GRAV) */

static void coin_line(int d, int x, int n, int h, uint8_t flags, uint8_t spd) {
    for (int i = 0; i < n; i++) {
        pend_t *o = emit(T_COIN, d + i * COIN_GAP, x, h, 4);
        if (!o) return;
        o->flags = flags;
        o->spd = spd;
    }
}

/* 7 coins along the jump parabola, centred on the obstacle. The
 * arc is stretched to the jump length at the current
 * run speed (it is resolved ~2.5 s before it is reached, the speed barely changes). */
static void coin_arc(int d, int x) {
    static const uint8_t hgt[7] = { 0, 23, 37, 42, 37, 23, 0 };
    int step = (JUMP_FRAMES * (int)(g.spd16 >> 4)) / 6;
    for (int i = 0; i < 7; i++) emit(T_COIN, d + (i - 3) * step, x, COIN_H + hgt[i], 4);
}

static void pickup(int d, int x, int h, uint8_t group) {
    /* power-up odds per spawn group */
    static const uint8_t odds[4] = { 0, 12, 25, 6 };
    if (d - last_power_d < 2400 || rnd(100) >= odds[group]) return;
    pend_t *o = emit(T_POWER, d, x, h ? h : 18, 6);
    if (!o) return;
    o->sub = (uint8_t)rnd(PW_COUNT);
    last_power_d = d;
}

static void train(int d, int x, uint8_t a, uint8_t b, bool moving) {
    int cars = a & TR_CARS;
    int len = cars * CAR_LEN;
    pend_t *o = emit(T_TRAIN, d, x, 0, len);
    if (!o) return;
    o->sub = b >= 3 ? (uint8_t)rnd(3) : b;
    if (moving) {
        o->flags = F_MOVING;
        o->spd = b;
        o->sub = 1;                 /* oncoming trains are red with headlights */
    }
    if (a & TR_RAMP) {
        o->flags |= F_RAMP;
        o->sub = 2;                 /* ramp trains are yellow freight */
        for (int i = 0; i < 3; i++) {
            int z = 20 + i * 40;
            emit(T_COIN, d - RAMP_LEN + z, x, COIN_H + (TRAIN_H * z) / RAMP_LEN, 4);
        }
    }
    if (a & TR_COINS)
        coin_line(d + 45, x, (len - 60) / COIN_GAP + 1, TRAIN_H + COIN_H,
                  moving ? F_MOVING : 0, moving ? b : 0);
}

static void blocker(int d, int x, bool coins) {
    unsigned int k = rnd(3);
    if (k == 0) emit(T_LOW, d, x, 0, LOW_D);
    else if (k == 1) emit(T_HIGH, d, x, 0, HIGH_D);
    else emit(T_MID, d, x, 0, MID_D);
    if (!coins) return;
    /* jump: arc over it; roll: line through it; standard: either */
    if (k == 0 || (k == 2 && rnd(2))) coin_arc(d + LOW_D / 2, x);
    else coin_line(d - 2 * COIN_GAP, x, 5, COIN_H, 0, 0);
}

static uint8_t mirror_mask(uint8_t m) {
    return (uint8_t)((m & 2) | ((m & 1) << 2) | ((m & 4) >> 2));
}

static const cnode_t *skip(const cnode_t *n) {
    if (n->op >= G_AT && n->op <= G_LANES) {
        n++;
        while (n->op != N_END) n = skip(n);
    }
    return n + 1;
}

static const cnode_t *resolve(const cnode_t *n, int bd, int bx, int8_t sign, bool on);

/* children of a group node, up to its N_END; returns the node after it */
static const cnode_t *children(const cnode_t *n, int bd, int bx, int8_t sign, bool on) {
    while (n->op != N_END) n = resolve(n, bd, bx, sign, on);
    return n + 1;
}

static const cnode_t *resolve(const cnode_t *n, int bd, int bx, int8_t sign, bool on) {
    if (!on) return skip(n);
    int d = bd + n->z;
    int x = bx + sign * n->x;
    switch (n->op) {
        case G_AT:
            return children(n + 1, d, x, sign, true);
        case G_MIRROR:
            return children(n + 1, d, x, rnd(100) < n->a ? (int8_t)-sign : sign, true);
        case G_CHANCE:
            return children(n + 1, d, x, sign, rnd(100) < n->a);
        case G_PICK: {
            /* PICK: one random child, active with probability a */
            uint8_t cnt = 0;
            for (const cnode_t *c = n + 1; c->op != N_END; c = skip(c)) cnt++;
            bool act = rnd(100) < n->a;
            uint8_t k = cnt ? (uint8_t)rnd(cnt) : 0;
            const cnode_t *c = n + 1;
            for (uint8_t i = 0; c->op != N_END; i++) c = resolve(c, d, x, sign, act && i == k);
            return c + 1;
        }
        case G_LANES: {
            uint8_t m = sign < 0 ? mirror_mask(n->a) : n->a;
            uint8_t opts[3], no = 0;
            for (uint8_t l = 0; l < 3; l++) if (m & (1 << l)) opts[no++] = l;
            int lx = no ? lane_x(opts[rnd(no)]) : 0;
            return children(n + 1, d, bx + lx, sign, true);
        }
        case N_TRAIN: train(d, x, n->a, n->b, false); break;
        case N_MOVER: train(d, x, n->a, n->b, true); break;
        case N_LOW: emit(T_LOW, d, x, 0, LOW_D); break;
        case N_HIGH: emit(T_HIGH, d, x, 0, HIGH_D); break;
        case N_MID: emit(T_MID, d, x, 0, MID_D); break;
        case N_BLOCKER: blocker(d, x, n->a); break;
        case N_DUMP: emit(T_DUMP, d, x, 0, DUMP_D); break;
        case N_BUSH: emit(T_BUSH, d, x, 0, BUSH_D); break;
        case N_CLUTTER:
            if (rnd(3)) emit(T_BUSH, d, x, 0, BUSH_D);
            else emit(T_DUMP, d, x, 0, DUMP_D);
            break;
        case N_PILLAR: emit(T_PILLAR, d, x, 0, PILLAR_D); break;
        case N_POLE: emit(T_POLE, d, x, 0, POLE_D); break;
        case N_GATE: {
            uint8_t open = sign < 0 ? mirror_mask(n->a) : n->a;
            uint8_t closed = (uint8_t)(~open & 7);
            int len = n->b * 16;
            for (uint8_t l = 0; l < 3; l++) {
                pend_t *o = emit((closed & (1 << l)) ? T_GATE : T_ARCH, d, lane_x(l), 0, len);
                if (o) o->sub = closed;
            }
            break;
        }
        case N_PLATFORM: emit(T_PLATFORM, d, x, 0, n->a * 16); break;
        case N_COIN: emit(T_COIN, d, x, n->b * 2, 4); break;
        case N_LINE: coin_line(d, x, n->a, n->b ? n->b * 2 : COIN_H, 0, 0); break;
        case N_ARC: coin_arc(d, x); break;
        case N_PICKUP: pickup(d, x, n->b * 2, n->a); break;
    }
    return n + 1;
}

/* asks the scheduler for the next section at the current anchor and queues its chunks */
static void schedule_next(void) {
    int pos = gen_d - start_d;
    uint8_t s = choose_section(pos);
    expand(s, s);
}

static void place_next_chunk(void) {
    if (!q_n) schedule_next();
    uint8_t i = q_head;
    uint8_t id = q_chunk[i], top = q_sec[i];
    q_head = (uint8_t)((q_head + 1) % QUEUE_N);
    q_n--;
    const chunk_t *c = &chunks[id];
    begin_chunk();
    children(c->nodes, gen_d, 0, 1, true);
    flush_chunk();
    gen_d += c->len;
    if (top != 0xFF) last_end[top] = gen_d - start_d;
}

void world_reset(int pd, bool gen) {
    memset(objs, 0, sizeof(objs));
    nlive = 0;
    p_head = p_n = 0;
    c_n = 0;
    begin_chunk();
    q_head = q_n = 0;
    start_d = pd;
    gen_d = pd + 300;
    last_power_d = pd;
    generating = gen;
    for (uint8_t i = 0; i < MAX_SECTIONS; i++) { last_end[i] = NO_END; alt_next[i] = -1; }
    memset(used, 0, sizeof(used));
    if (!gen) return;
#ifdef TESTSCENE
#if TESTSCENE == 6
    static const cnode_t test[] = {     /* canyon: trains passing on both sides */
        { N_TRAIN, -60, -400, 6, 1 },
        { N_TRAIN, 60, -300, 6, 2 },
        { N_LINE, 0, 100, 8, 0 },
        { N_END, 0, 0, 0, 0 },
    };
#elif TESTSCENE == 5
    static const cnode_t test[] = {     /* passing train on the right, train ahead on the left */
        { N_TRAIN, 60, 0, 4, 1 },
        { N_TRAIN, -60, 150, 3, 0 },
        { N_END, 0, 0, 0, 0 },
    };
#elif TESTSCENE == 4
    static const cnode_t test[] = {     /* rooftops: three trains, player on the middle one */
        { N_TRAIN, -60, 0, 5, 0 },
        { N_TRAIN, 0, 0, 6 | TR_COINS, 2 },
        { N_TRAIN, 60, 0, 4, 1 },
        { N_END, 0, 0, 0, 0 },
    };
#elif TESTSCENE == 3
    static const cnode_t test[] = {     /* coin stress: three full lines */
        { N_LINE, -60, 20, 16, 0 },
        { N_LINE, 0, 20, 16, 0 },
        { N_LINE, 60, 20, 16, 0 },
        { N_END, 0, 0, 0, 0 },
    };
#elif TESTSCENE == 2
    static const cnode_t test[] = {     /* close-up: gate, pillar, platform, dumpster */
        { N_GATE, 0, 330, 5, 24 },
        { N_PILLAR, 0, 230, 0, 0 },
        { N_PLATFORM, 60, 40, 20, 0 },
        { N_DUMP, -60, 150, 0, 0 },
        { N_POLE, 30, 120, 0, 0 },
        { N_MOVER, 0, 900, 3, 2 },
        { N_END, 0, 0, 0, 0 },
    };
#else
    static const cnode_t test[] = {
        { N_TRAIN, -60, 300, 3, 0 },
        { N_TRAIN, 60, 520, 2 | TR_RAMP, 2 },
        { N_MID, 0, 200, 0, 0 },
        { N_BUSH, 60, 150, 0, 0 },
        { N_POLE, -30, 420, 0, 0 },
        { N_PILLAR, 0, 700, 0, 0 },
        { N_GATE, 0, 1000, 2, 24 },
        { N_LINE, 0, 60, 3, 0 },
        { N_END, 0, 0, 0, 0 },
    };
#endif
    children(test, pd, 0, 1, true);
    flush_chunk();
    gen_d = pd + 5000;
    generating = false;
    while (p_head < p_n) spawn_live(&pend[p_head++], pd);
#else
    expand(sec_intro, sec_intro);
#endif
}

/* draw-order key: near end distance; gate lintels go over the gate's side faces */
static inline int depth_key(const obj_t *o) {
    return o->type == T_ARCH ? o->d - 64 : o->d;
}

void world_update(int pd) {
    int cam_d = pd - PZ;
    /* move, drop dead / passed objects, and keep the list sorted by depth (it is nearly
     * sorted already: insertion sort is linear) */
    uint8_t n = 0;
    for (uint8_t k = 0; k < nlive; k++) {
        uint8_t i = live[k];
        obj_t *o = &objs[i];
        if (o->type == T_NONE) continue;
        if (o->flags & F_MOVING) {
            /* meets the player exactly at its authored distance ad */
            int gap = o->ad - pd;
            o->d = o->ad + ((gap * o->spd) >> 1);
        }
        if (o->d + o->len < cam_d) { o->type = T_NONE; continue; }
        int key = depth_key(o);
        uint8_t j = n;
        while (j > 0 && depth_key(&objs[live[j - 1]]) > key) { live[j] = live[j - 1]; j--; }
        live[j] = i;
        n++;
    }
    nlive = n;
    while (generating && gen_d < pd + GEN_AHEAD) place_next_chunk();
    while (p_head < p_n && pend[p_head].d < pd + SPAWN_AHEAD) {
        if (!spawn_live(&pend[p_head], pd)) break;
        p_head++;
    }
}
