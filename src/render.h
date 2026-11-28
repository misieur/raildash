#ifndef RENDER_H
#define RENDER_H

#include "defines.h"

bool render_init(void);
void render_ground_ptr(void);
void render_free(void);
void render_mark(int x0, int y0, int x1, int y1);
void render_invalidate(void);
bool render_hud_damaged(uint8_t *buf);
void render_scene(int cam_d, bool show_player);
void render_player(void);
void render_drone(int x, int y);

/* floor(v / 256) for |v| < 2^23, via byte extraction (the eZ80 has no barrel shifter;
 * a plain >> 8 compiles to a shift-loop libcall). */
static inline int shr8(int v) {
    union { int i; uint8_t b[3]; } u = { .i = v };
    return (int)(int16_t)(u.b[1] | (u.b[2] << 8));
}
#define RECIP_N 640
extern uint16_t recip_tab[RECIP_N];
/* SNUM / z from a table (4-unit steps); exact division only near the camera or far away */
static inline int proj_s(int z) {
    if (z < 128) return SNUM / (z < ZNEAR ? ZNEAR : z);
    if (z >= RECIP_N * 4) return SNUM / z;
    return recip_tab[(unsigned int)z >> 2];
}
static inline int proj_x(int x, int s) { return 160 + shr8(x * s); }
static inline int proj_y(int h, int s) { return HY + shr8((CAM_H - h) * s); }

#ifdef SHOW_FPS
#include <time.h>
/* frame stage timing (debug overlay): logic, wait, restore, objects, player, hud */
extern unsigned int prof_acc[7];   /* [6]: autoplay bot, not shown */
extern clock_t prof_last;
#define PROF_MARK(i) do { clock_t prof_n_ = clock(); prof_acc[i] += (unsigned int)(prof_n_ - prof_last); prof_last = prof_n_; } while (0)
#else
#define PROF_MARK(i) do { } while (0)
#endif

#endif
