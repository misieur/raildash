#include <string.h>

#include "defines.h"
#include "game.h"
#include "world.h"

player_t pl;
game_t g;

static int last_adv;

void game_new_run(void) {
    memset(&pl, 0, sizeof(pl));
    pl.lane = pl.prev_lane = 1;
    pl.grounded = true;
    pl.chase = 2 * FPS;           /* the drone starts right behind you */
    g.pd = 0;
    g.spd16 = SPD_START;
    g.sub16 = 0;
    g.ramp_acc = 0;
    g.score = g.score_acc = 0;
    g.coins = 0;
    g.new_best = false;
    world_reset(g.pd, true);
}

static bool overlap_x(const obj_t *o, int hw) {
    return iabs(pl.px - o->x) < hw + PLAYER_HW - 2;
}

static void crash(void) {
    g.state = ST_CRASH;
    g.timer = 0;
    pl.roll = 0;
}

/* Computes the walkable height below the player (ground, roofs, ramps, platforms). */
static int support_height(int h) {
    int fl = 0;
    for (uint8_t k = 0; k < nlive; k++) {
        const obj_t *o = &objs[live[k]];
        /* sorted by depth key (d, or d - 64 for arches): the rest is out of reach */
        if ((o->type == T_ARCH ? o->d - 64 : o->d) > g.pd + PD + RAMP_LEN) break;
        if (o->flags & F_GHOST) continue;
        if (o->type == T_PLATFORM) {
            /* low enough to step up onto from the ground */
            if (overlap_x(o, PLAT_HW) && g.pd + PD > o->d && g.pd - PD < o->d + o->len &&
                h >= PLAT_H - 22 && fl < PLAT_H) fl = PLAT_H;
            continue;
        }
        if (o->type != T_TRAIN) continue;
        if (!overlap_x(o, TRAIN_HW)) continue;
        if (g.pd + PD > o->d && g.pd - PD < o->d + o->len) {
            if (h >= TRAIN_H - 12 && fl < TRAIN_H) fl = TRAIN_H;
        } else if ((o->flags & F_RAMP) && g.pd >= o->d - RAMP_LEN && g.pd <= o->d + PD) {
            int rh = (TRAIN_H * (g.pd - (o->d - RAMP_LEN))) / RAMP_LEN;
            if (rh > TRAIN_H) rh = TRAIN_H;
            if (h >= rh - 22 && rh > fl) fl = rh;
        }
    }
    return fl;
}

/* Side impact (train flank, barrier edge or the yard wall): the drone closes in, and a
 * second one while it is still chasing gets you caught. Returns true when caught. */
static bool side_bump(void) {
    if (pl.chase > 0 && pl.chase < CHASE_TIME - 15) {
        crash();
        return true;
    }
    pl.chase = CHASE_TIME;
    return false;
}

static void collect_power(uint8_t kind) {
    pl.power[kind] = kind == PW_SHIELD ? 2 * POWER_TIME : POWER_TIME;
}

static void bounce_back(int old_px16) {
    int8_t back = pl.prev_lane;
    pl.prev_lane = pl.lane;
    pl.lane = back;
    pl.px16 = old_px16;
    pl.px = old_px16 >> 4;
}

static void interact(int old_px16) {
    int h = pl.hf >> 4;
    int top = h + (pl.roll ? ROLL_TALL : PLAYER_TALL);
    for (uint8_t k = 0; k < nlive; k++) {
        obj_t *o = &objs[live[k]];
        int dz = o->d - g.pd;
        if (dz > 464) break;                     /* sorted by depth (key >= d - 64) */
        if (dz > 400) continue;
        if (o->type == T_NONE || (o->flags & F_GHOST)) continue;
        if (o->d + o->len < g.pd - 40) continue;
        /* how far the object closed in this frame: moving ones come at you */
        int approach = last_adv;
        if (o->flags & F_MOVING) approach += (last_adv * o->spd) >> 1;

        if (o->type == T_COIN || o->type == T_POWER) {
            int ch = h + 18;
            if (o->type == T_COIN && pl.power[PW_MAGNET] && dz < 380 && dz > -30)
                o->flags = (uint8_t)((o->flags | F_PULL) & ~F_MOVING);
            if (o->flags & F_PULL) {
                o->x += (pl.px - o->x) / 3;
                o->h += (ch - o->h) / 3;
                o->d -= dz / 3 + 2;
                dz = o->d - g.pd;
            }
            /* swept along z, so fast oncoming coins can't skip through the window */
            if (iabs(pl.px - o->x) < 26 && dz < 22 && dz > -22 - approach && iabs(o->h - ch) < 32) {
                if (o->type == T_COIN) {
                    g.coins++;
                    g.score_acc += 8u * 5u * (pl.power[PW_MULT] ? 2u : 1u);
                } else {
                    collect_power(o->sub);
                }
                o->type = T_NONE;
            }
            continue;
        }

        int hw;
        bool hit;
        switch (o->type) {
            case T_TRAIN:  hw = TRAIN_HW;  hit = h < TRAIN_H - 12; break;
            case T_GATE:   hw = GATE_HW;   hit = true; break;
            case T_PILLAR: hw = PILLAR_HW; hit = true; break;
            case T_LOW:    hw = BAR_HW;    hit = h < LOW_H; break;
            case T_DUMP:   hw = DUMP_HW;   hit = h < LOW_H; break;
            case T_HIGH:   hw = BAR_HW;    hit = top > HIGH_B && h < HIGH_T; break;
            case T_MID:    hw = BAR_HW;    hit = top > MID_B && h < MID_T; break;
            case T_BUSH:   hw = BAR_HW;    hit = h < BUSH_H; break;
            case T_POLE:   hw = POLE_HW;   hit = h < POLE_H; break;
            default: continue;             /* arches, platforms: no collision */
        }
        if (!overlap_x(o, hw)) continue;
        if (!(g.pd + PD > o->d && g.pd - PD < o->d + o->len)) continue;
        if (!hit || pl.invuln) continue;

        if (o->type == T_BUSH) {
            /* stumble: the drone closes in, you keep running */
            o->flags |= F_GHOST;
            if (side_bump()) return;
            continue;
        }
        if (o->type == T_POLE) {
            /* signal posts stand between lanes: you clip them mid lane change */
            bounce_back(old_px16);
            if (side_bump()) return;
            continue;
        }
        bool frontal = (g.pd + PD - o->d) <= approach + 3;
        if (frontal) {
            if (pl.power[PW_SHIELD]) {
                pl.power[PW_SHIELD] = 0;
                pl.invuln = 40;
                o->flags |= F_GHOST;
            } else {
                crash();
                return;
            }
        } else {
            /* side swipe: bounce back to the previous lane */
            bounce_back(old_px16);
            if (side_bump()) return;
        }
    }
}

void game_step(uint8_t in) {
#ifdef TESTSCENE
    (void)in;
    pl.anim++;
#if TESTSCENE == 4
    pl.hf = TRAIN_H * 16;
    pl.floor = TRAIN_H;
#endif
    return;   /* frozen scene for profiling */
#endif
    /* ---- input ---- */
    if (in & (IN_LEFT | IN_RIGHT)) {
        int8_t dir = (in & IN_LEFT) ? -1 : 1;
        int tx = lane_x(pl.lane);
        bool moving_same_way = dir < 0 ? pl.px > tx : pl.px < tx;
        if (pl.lane + dir < 0 || pl.lane + dir > 2) {
            /* swiping into the yard wall is a side impact, once per lane change */
            if (!pl.wall_bumped) {
                pl.wall_bumped = true;
                if (side_bump()) return;
            }
        } else if (!moving_same_way || pl.lane_travel >= LANE_TRAVEL_MIN) {
            /* reversing mid-change is always allowed; a second change the same way
             * needs a little forward travel first */
            pl.prev_lane = pl.lane;
            pl.lane += dir;
            pl.lane_travel = 0;
            pl.wall_bumped = false;
        }
    }
    if (in & IN_UP) {
        /* the first jump also works for a short while after leaving the ground
         * (stepping off a roof or ramp edge), and replaces any fall speed */
        if ((pl.grounded || pl.air_frames < COYOTE_FRAMES) && pl.jump_count == 0) {
            pl.vh = pl.power[PW_BOOTS] ? BOOST_V : JUMP_V;
            pl.grounded = false;
            pl.jump_count = 1;
            pl.roll = 0;
            pl.roll_queued = false;
        }
    }
    if (in & IN_DOWN) {
        if (pl.grounded) pl.roll = ROLL_FRAMES;
        else { pl.vh = -SLAM_V; pl.roll_queued = true; }
    }

    /* ---- forward motion: linear time ramp ---- */
    if (g.spd16 < SPD_END) {
        g.ramp_acc += SPD_END - SPD_START;
        if (g.ramp_acc >= SPD_RAMP) { g.ramp_acc -= SPD_RAMP; g.spd16++; }
    }
    g.sub16 += g.spd16;
    last_adv = (int)(g.sub16 >> 4);
    g.sub16 &= 15;
    g.pd += last_adv;
    g.score_acc += (uint32_t)last_adv * (pl.power[PW_MULT] ? 2u : 1u);
    g.score = g.score_acc >> 3;

    /* ---- lateral motion: constant speed that scales with run speed, so a lane
     * change takes 0.27 s at start speed and half that at top speed ---- */
    int old_px16 = pl.px16;
    int tx16 = lane_x(pl.lane) * 16;
    int step16 = (int)((g.spd16 * LANE_K) >> 6);
    if (pl.px16 < tx16) { pl.px16 += step16; if (pl.px16 > tx16) pl.px16 = tx16; }
    else if (pl.px16 > tx16) { pl.px16 -= step16; if (pl.px16 < tx16) pl.px16 = tx16; }
    pl.px = pl.px16 >> 4;
    if (pl.lane_travel < LANE_TRAVEL_MIN) pl.lane_travel += last_adv;

    world_update(g.pd);

    /* ---- vertical motion ---- */
    pl.floor = support_height(pl.hf >> 4);
    int fl16 = pl.floor << 4;
    if (pl.grounded) {
        if (pl.hf < fl16) pl.hf = fl16;              /* walking up a ramp */
        else if (pl.hf > fl16) { pl.grounded = false; pl.vh = 0; }  /* walked off an edge */
    }
    if (!pl.grounded) {
        pl.vh -= GRAV;
        pl.hf += pl.vh;
        if (pl.hf <= fl16) {
            pl.hf = fl16;
            pl.vh = 0;
            pl.grounded = true;
            pl.jump_count = 0;
            if (pl.roll_queued) { pl.roll = ROLL_FRAMES; pl.roll_queued = false; }
        }
    }
    if (pl.grounded) pl.air_frames = 0;
    else if (pl.air_frames < 255) pl.air_frames++;
    if (pl.roll) pl.roll--;

    interact(old_px16);

    /* ---- timers ---- */
    for (int i = 0; i < PW_COUNT; i++) if (pl.power[i]) pl.power[i]--;
    if (pl.invuln) pl.invuln--;
    if (pl.chase) pl.chase--;
    pl.anim += (uint8_t)(1 + (last_adv >> 2));
}

void game_crash_step(void) {
    /* knock-back + fall to the floor */
    if (!pl.grounded || pl.hf > (pl.floor << 4)) {
        pl.vh -= GRAV;
        pl.hf += pl.vh;
        if (pl.hf <= (pl.floor << 4)) { pl.hf = pl.floor << 4; pl.grounded = true; }
    }
    if (g.timer < 6) g.pd -= 3;
    g.timer++;
}

#ifdef AUTOPLAY
/* Simple bot used for soak tests in the emulator. */
static bool is_solid(const obj_t *o) {
    return o->type == T_TRAIN || o->type == T_GATE || o->type == T_PILLAR;
}

static bool lane_blocked(int lane, int from, int to) {
    int x = lane_x(lane);
    bool high = (pl.hf >> 4) >= TRAIN_H - 12;
    for (uint8_t k = 0; k < nlive; k++) {
        const obj_t *o = &objs[live[k]];
        if (!is_solid(o) || o->x != x || (o->flags & F_GHOST)) continue;
        /* moving trains meet the player at their authored distance */
        int d0 = (o->flags & F_MOVING) ? o->ad : o->d;
        int d1 = d0 + o->len;
        if (o->type == T_TRAIN && !(o->flags & F_MOVING)) {
            if (high) continue;                                         /* roofs are fine */
            if ((o->flags & F_RAMP) && o->d - RAMP_LEN > g.pd + 10) continue;  /* run up */
        }
        if (d0 < to && d1 > from) return true;
    }
    return false;
}

/* a signal post between the current lane and `lane` close ahead */
static bool pole_between(int lane) {
    int xa = lane_x(pl.lane), xb = lane_x(lane);
    if (xa > xb) { int t = xa; xa = xb; xb = t; }
    for (uint8_t k = 0; k < nlive; k++) {
        const obj_t *o = &objs[live[k]];
        if (o->type != T_POLE || o->x <= xa || o->x >= xb) continue;
        if (o->d + o->len > g.pd - 20 && o->d < g.pd + 140) return true;
    }
    return false;
}

static bool can_go(int lane, int reach) {
    if (lane < 0 || lane > 2 || pole_between(lane)) return false;
    return !lane_blocked(lane, g.pd - 30, g.pd + reach);
}

__attribute__((minsize, noinline)) uint8_t autoplay_input(void) {
    uint8_t in = 0;
    int h = pl.hf >> 4;
    if (pl.px == lane_x(pl.lane) && lane_blocked(pl.lane, g.pd - 10, g.pd + 320)) {
        int best = -1;
        for (int d = 1; d <= 2 && best < 0; d++) {
            if (can_go(pl.lane - d, 420) && (d == 1 || can_go(pl.lane - 1, 60))) best = pl.lane - 1;
            else if (can_go(pl.lane + d, 420) && (d == 1 || can_go(pl.lane + 1, 60))) best = pl.lane + 1;
        }
        if (best >= 0) in |= best < pl.lane ? IN_LEFT : IN_RIGHT;
    }
    int x = lane_x(pl.lane);
    int u = last_adv ? last_adv : 11;
    (void)h;
    for (uint8_t k = 0; k < nlive; k++) {
        const obj_t *o = &objs[live[k]];
        if (o->x != x) continue;
        int dz = o->d - g.pd;
        bool jump = o->type == T_LOW || o->type == T_DUMP || o->type == T_BUSH;
        if (jump && dz > 0 && dz < 6 * u && pl.grounded) in |= IN_UP;
        if ((o->type == T_HIGH || o->type == T_MID) && dz > 0 && dz < 4 * u + 8 && !pl.roll)
            in |= IN_DOWN;
    }
    return in;
}
#endif
