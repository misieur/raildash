#ifndef DEFINES_H
#define DEFINES_H

#include <stdint.h>
#include <stdbool.h>

/* ---- Camera / projection (world units) ----
 * screen_x = 160 + x * FOC / z
 * screen_y = HY + (CAM_H - h) * FOC / z
 * z is the distance from the camera; the player always sits at z = PZ. */
#define HY      76
#define CAM_H   88
#define FOC     160
#define PZ      120
#define ZNEAR   24
#define ZFAR    1600
#define SNUM    (FOC * 256)       /* scale (8.8) = SNUM / z */
#define S_PZ    (SNUM / PZ)

/* ---- Track geometry ---- */
#define LANEW       60
#define BED_HW      34
#define RAIL_OFF    22
#define TRACK_HW    104
#define CURB_X      114           /* walkway starts here */
#define WALL_X      150
/* side walls: wooden fence, ledge, town house floors, cornice */
#define FENCE_H     64
#define LEDGE_H     70
#define FLOOR_H     42
#define FAC_TOP     196
#define WALL_H      206

/* ---- Obstacles ---- */
#define TRAIN_H     56
#define TRAIN_HW    28
#define CAR_LEN     160
#define RAMP_LEN    120
#define LOW_H       24
#define LOW_D       14
#define HIGH_B      32
#define HIGH_T      58
#define HIGH_D      8
#define BAR_HW      26
#define MID_B       20            /* standard barrier: one bar, jump over or roll under */
#define MID_T       30
#define MID_D       8
#define DUMP_HW     24            /* dumpster: solid, as high as a low barrier */
#define DUMP_D      30
#define BUSH_H      14            /* bush: stumble unless jumped */
#define BUSH_D      30
#define PILLAR_HW   21
#define PILLAR_H    210
#define PILLAR_D    42
#define POLE_HW     4             /* signal post standing between two lanes */
#define POLE_H      110
#define POLE_D      12
#define GATE_HW     30            /* tunnel gate: closed lanes are solid blocks */
#define GATE_H      210
#define ARCH_H      132           /* top of a gate opening (above the camera) */
#define PLAT_HW     30            /* station platform: step up and run on top */
#define PLAT_H      18
#define COIN_R      8
#define COIN_H      14

/* ---- Player ---- */
#define PLAYER_HW   10
#define PLAYER_TALL 40
#define ROLL_TALL   16
#define PD          8             /* player half depth */
/* Movement tuning. Timings (see docs/movement.md):
 * jump apex 0.45 s, dive speed = jump launch speed, 0.15 s coyote window, 0.6 s roll,
 * lane change 0.27 s at start speed that shortens as the run speeds up. Heights stay
 * scaled to Rail Dash's own obstacle geometry (a plain jump never reaches a train roof). */
#define GRAV        8             /* *16 units / frame^2 */
#define JUMP_V      108           /* *16 -> 42 units peak (roofs need 44), apex at 0.45 s */
#define BOOST_V     151           /* *16 -> 84 units peak: boots double the jump height */
#define SLAM_V      108           /* air dive: straight down at the jump launch speed */
#define ROLL_FRAMES 18            /* 0.6 s */
#define COYOTE_FRAMES 5           /* first jump still allowed while airborne < 0.15 s */
#define LANE_TRAVEL_MIN 5         /* forward units before a 2nd same-direction lane change */
#define LANE_K      43            /* lateral speed (1/16 u/f) = spd16 * LANE_K / 64 */

#define SPD_START   176           /* *16 -> 11 units / frame */
#define SPD_END     352           /* *16 -> 22 units / frame */
#define SPD_RAMP    (179 * 30)    /* frames for the linear ramp start -> end (179 s) */

#define FPS         30
#define POWER_TIME  (10 * FPS)
#define CHASE_TIME  (4 * FPS)

enum { T_NONE = 0, T_TRAIN, T_LOW, T_HIGH, T_COIN, T_POWER,
       T_MID, T_DUMP, T_BUSH, T_PILLAR, T_POLE, T_GATE, T_ARCH, T_PLATFORM };
enum { PW_MAGNET = 0, PW_BOOTS, PW_MULT, PW_SHIELD, PW_COUNT };

#define F_RAMP    1
#define F_MOVING  2         /* positioned at ad + spd/2 * (ad - pd): meets the player at ad */
#define F_GHOST   8
#define F_PULL    16

typedef struct {
    /* int16 members first: clang aligns them to 2 bytes on the eZ80 */
    int16_t len;    /* depth along the track */
    int16_t x;      /* world x of the center */
    int16_t h;      /* base height (coins / power-ups) */
    int d;          /* world distance of the near end */
    int ad;         /* moving objects: authored distance (where they meet the player) */
    uint8_t type;
    uint8_t flags;
    uint8_t sub;    /* color scheme / power kind / gate closed-lane mask */
    uint8_t spd;    /* moving objects: speed in halves of the player's speed */
} obj_t;

#define MAX_OBJS 128

typedef struct {
    int px;             /* world x */
    int px16;           /* world x * 16 (lateral motion runs in sub-units) */
    int8_t lane;        /* target lane 0..2 */
    int8_t prev_lane;
    int hf;             /* feet height * 16 */
    int vh;             /* vertical speed * 16 */
    int floor;          /* support height under the player */
    uint8_t roll;       /* frames of rolling left */
    bool roll_queued;
    bool grounded;
    uint8_t air_frames; /* frames since last grounded (coyote window) */
    uint8_t jump_count; /* jumps since last landing */
    bool wall_bumped;   /* already bumped the wall since the last lane change */
    int lane_travel;    /* forward distance since the current lane change started */
    uint8_t anim;
    uint16_t power[PW_COUNT];
    uint8_t invuln;
    uint16_t chase;     /* frames the drone keeps chasing */
} player_t;

enum { ST_TITLE, ST_PLAY, ST_CRASH, ST_OVER, ST_PAUSE };

typedef struct {
    int pd;             /* player distance along the track */
    unsigned int spd16; /* speed * 16 units / frame */
    unsigned int sub16; /* fractional distance accumulator */
    unsigned int ramp_acc; /* speed ramp accumulator */
    uint32_t score;
    uint32_t score_acc;
    unsigned int coins;
    unsigned int frame;
    uint8_t state;
    uint8_t timer;
    uint32_t best;
    uint32_t bank;      /* total coins ever collected */
    bool new_best;
} game_t;

extern obj_t objs[MAX_OBJS];
/* indices of the live objects, kept sorted by draw depth (near to far); slots whose type
 * became T_NONE this step are dropped at the next world_update */
extern uint8_t live[MAX_OBJS];
extern uint8_t nlive;
extern player_t pl;
extern game_t g;

static inline int lane_x(int lane) { return (lane - 1) * LANEW; }
static inline int iabs(int v) { return v < 0 ? -v : v; }

#endif
