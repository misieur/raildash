#include <graphx.h>
#include <string.h>
#include <fileioc.h>

#include "defines.h"
#include "render.h"
#include "gfx.h"

/* ------------------------------------------------------------------------ */
/* Static background                                                         */
/* ------------------------------------------------------------------------ */

/* The whole environment (sky, side walls, walkways, track) is one static image built at
 * startup: rows 0..HY-1 live in `sky`, rows HY..239 in a temporary RAM appvar. Everything
 * that has to scroll uses palette slots chosen by its depth (ties, walkway seams, fence
 * posts, windows); the slots are recoloured every frame, so the scenery moves without
 * drawing a pixel. Slots stay <= 4 world units long so the motion stays smooth. */
#define GROUND_ROWS (240 - HY)
#define GROUND_BYTES (GROUND_ROWS * 320)
#define BG_BYTES GROUND_BYTES
#define BG_VAR "RDASHBG"

static uint8_t *ground;   /* rows HY..239 of the background (NULL if there is no RAM) */
static uint8_t sky[HY * 320];

/* 2x scaled player sprites, built at init so they can be drawn clipped */
static uint8_t big_run0_data[2 + 32 * 48];
static gfx_sprite_t *const big_run0 = (gfx_sprite_t *)big_run0_data;
static uint8_t big_run1_data[2 + 32 * 48];
static gfx_sprite_t *const big_run1 = (gfx_sprite_t *)big_run1_data;
static uint8_t big_jump_data[2 + 32 * 48];
static gfx_sprite_t *const big_jump = (gfx_sprite_t *)big_jump_data;
static uint8_t big_roll0_data[2 + 32 * 48];
static gfx_sprite_t *const big_roll0 = (gfx_sprite_t *)big_roll0_data;
static uint8_t big_roll1_data[2 + 32 * 48];
static gfx_sprite_t *const big_roll1 = (gfx_sprite_t *)big_roll1_data;
static uint8_t big_drone_data[2 + 48 * 24];
static gfx_sprite_t *const big_drone = (gfx_sprite_t *)big_drone_data;

/* --- builder (runs once; per-pixel work kept to table lookups and memsets) --- */

enum { K_WALK, K_CURB, K_CURBDK, K_GRAV0, K_GRAV1, K_BED, K_RAIL, K_RAILDK };

/* track cross-section, z independent: kind of the floor at lateral position xw */
static uint8_t floor_kind(int xw) {
    int ax = iabs(xw);
    if (ax >= CURB_X) return K_WALK;
    if (ax >= TRACK_HW) return ax < TRACK_HW + 3 ? K_CURBDK : K_CURB;
    int lx = xw < -LANEW / 2 ? -LANEW : (xw > LANEW / 2 ? LANEW : 0);
    int ar = iabs(xw - lx), d = ar - RAIL_OFF;
    if (d >= -2 && d < 1) return K_RAIL;
    if (d >= 1 && d < 3) return K_RAILDK;
    if (ar <= BED_HW) return K_BED;
    return ar > BED_HW + 3 ? K_GRAV0 : K_GRAV1;
}

/* wall layers by height: static colours, or W_* for the per-column ones */
enum { W_PLANK = 250, W_WIN, W_FAC };
static uint8_t wall_layer(int h) {
    if (h < 5) return C_BASE;
    if (h < FENCE_H) return (h - 5) % 12 < 2 ? C_PLANK_DK : W_PLANK;
    if (h < LEDGE_H) return h < LEDGE_H - 2 ? C_LEDGE : C_LEDGE_DK;
    if (h < FAC_TOP) {
        int fh = (h - LEDGE_H) % FLOOR_H;
        if (fh >= FLOOR_H - 3) return C_LEDGE_DK;
        if (fh >= 10 && fh < 13) return C_LEDGE;       /* window sills */
        if (fh >= 13 && fh < 34) return W_WIN;
        return W_FAC;
    }
    return h < WALL_H - 3 ? C_ROOF : C_ROOF_LT;
}

static inline uint8_t *bg_px(int x, int y) {
    return y < HY ? sky + y * 320 + x : ground + (y - HY) * 320 + x;
}

/* sky above the walls: gradient, clouds, distant towers */
static const int16_t clouds[][4] = {     /* cx, cy, rx, ry */
    { 112, 18, 22, 7 }, { 128, 12, 14, 7 }, { 196, 28, 26, 6 }, { 214, 22, 13, 6 },
    { 150, 40, 16, 4 }, { 98, 34, 10, 3 },
};
static const int16_t towers[][3] = {     /* x, width, top row */
    { 128, 12, 52 }, { 141, 7, 60 }, { 149, 10, 46 }, { 160, 6, 56 }, { 167, 12, 50 },
    { 180, 8, 58 }, { 189, 11, 54 },
};

static void build_sky(void) {
    for (int y = 0; y < HY; y++)
        memset(sky + y * 320, y < 22 ? C_SKY0 : (y < 46 ? C_SKY1 : C_SKY2), 320);
    for (unsigned i = 0; i < sizeof(towers) / sizeof(towers[0]); i++)
        for (int y = towers[i][2]; y < HY; y++)
            memset(sky + y * 320 + towers[i][0], (i & 1) ? C_CITY1 : C_CITY0, towers[i][1]);
    for (unsigned i = 0; i < sizeof(clouds) / sizeof(clouds[0]); i++) {
        int cx = clouds[i][0], cy = clouds[i][1], rx = clouds[i][2], ry = clouds[i][3];
        for (int dy = -ry; dy <= ry; dy++) {
            /* half width of the ellipse on this row */
            int w = 0;
            while (w < rx && (long)(w + 1) * (w + 1) * ry * ry + (long)dy * dy * rx * rx <= (long)rx * rx * ry * ry) w++;
            memset(sky + (cy + dy) * 320 + cx - w, dy > ry / 2 ? C_CLOUD_DK : C_CLOUD, 2 * w + 1);
        }
    }
}

/* minsize, noinline: ez80 clang v15 reuses IX (the frame pointer) here otherwise */
__attribute__((minsize, noinline)) static void build_background(void) {
    build_sky();

    /* ground rows: the cross-section as segments of world x, mapped to screen x */
    static int16_t seg_x[48];
    static uint8_t seg_k[48];
    int nseg = 0;
    uint8_t prev = 0xFF;
    for (int xw = -WALL_X; xw < WALL_X; xw++) {
        uint8_t k = floor_kind(xw);
        if (k != prev && nseg < 47) { seg_x[nseg] = (int16_t)xw; seg_k[nseg++] = k; prev = k; }
    }
    seg_x[nseg] = WALL_X;
    for (int y = HY; y < 240; y++) {
        int dy2 = 2 * (y - HY) + 1;
        int z = (2 * CAM_H * FOC) / dy2;
        int sc = (dy2 * 128) / CAM_H;         /* SNUM / z */
        uint8_t col[8];
        col[K_WALK] = z > 335 ? C_WALK0 : (uint8_t)(G_WALK + ((z >> 2) & 15));
        col[K_CURB] = C_CURB;
        col[K_CURBDK] = C_CURB_DK;
        col[K_GRAV0] = C_GRAVEL0;
        col[K_GRAV1] = C_GRAVEL1;
        col[K_BED] = z > 290 ? C_TIE_FAR : (uint8_t)(G_TIE + ((z >> 1) & 15));
        col[K_RAIL] = C_RAIL;
        col[K_RAILDK] = z < 320 ? C_RAIL_DK : C_RAIL;
        uint8_t *row = ground + (y - HY) * 320;
        memset(row, col[K_WALK], 320);       /* beyond the walls: overwritten below */
        for (int i = 0; i < nseg; i++) {
            int x0 = 160 + (int)(((long)seg_x[i] * sc) >> 8), x1 = 160 + (int)(((long)seg_x[i + 1] * sc) >> 8);
            if (x1 <= x0) {
                if (seg_k[i] != K_RAIL) continue;
                x1 = x0 + 1;                  /* far rails stay a pixel wide */
            }
            if (x1 <= 0 || x0 >= 320) continue;
            if (x0 < 0) x0 = 0;
            if (x1 > 320) x1 = 320;
            memset(row + x0, col[seg_k[i]], x1 - x0);
        }
    }

    /* walls, column by column: rows where the ray meets the wall plane at height 0..WALL_H */
    static uint8_t layer[WALL_H + 1];
    for (int h = 0; h <= WALL_H; h++) layer[h] = wall_layer(h);
    for (int x = 0; x < 320; x++) {
        int dx2 = 2 * x - 319, a = iabs(dx2);
        int z = (2 * WALL_X * FOC) / a;
        int side = dx2 < 0 ? -1 : 1;
        int zz = side > 0 ? z + 64 : z;      /* the two sides don't line up */
        uint8_t fac = side < 0 ? C_FAC_A : C_FAC_B;
        uint8_t cplank = z > 620 ? C_PLANK : (uint8_t)(G_PLANK + ((zz >> 2) & 31));
        uint8_t cwin = z > 876 ? fac : (uint8_t)((side < 0 ? G_WINL : G_WINR) + ((zz >> 2) & 31));
        /* h(y) = CAM_H - (2 (y - HY) + 1) * z / (2 FOC), in 16.8 stepped per row */
        long hk = ((long)z << 8) / FOC;
        long hf = ((long)CAM_H << 8) - (((long)(2 * (0 - HY) + 1) * hk) >> 1);
        for (int y = 0; y < 240; y++, hf -= hk) {
            if (hf > ((long)WALL_H << 8) + 255) continue;
            if (hf < 0) break;
            uint8_t c = layer[(int)(hf >> 8)];
            if (c >= W_PLANK) c = c == W_PLANK ? cplank : (c == W_WIN ? cwin : fac);
            *bg_px(x, y) = c;
        }
    }
}

/* (Re)locates the RAM appvar holding the background. RAM variables can move when other
 * variables are created or archived, so this is called again after saving. */
void render_ground_ptr(void) {
    uint8_t f = ti_Open(BG_VAR, "r+");
    if (f && ti_GetSize(f) != BG_BYTES && ti_Resize(BG_BYTES, f) != BG_BYTES) {
        ti_Close(f);      /* left over from another version and can't grow: start over */
        ti_Delete(BG_VAR);
        f = 0;
    }
    if (!f) {
        f = ti_Open(BG_VAR, "w");
        if (f && ti_Resize(BG_BYTES, f) != BG_BYTES) {
            ti_Close(f);
            ti_Delete(BG_VAR);
            f = 0;
        }
    }
    ground = f ? (uint8_t *)ti_GetDataPtr(f) : NULL;
    if (f) ti_Close(f);
}

void render_free(void) {
    ti_Delete(BG_VAR);
}

/* Colour sequences for the scrolling palette groups, stored twice so any window starting
 * at the scroll phase is contiguous: one memcpy per group per frame. */
static uint16_t seq_tie[2 * G_TIE_N], seq_walk[2 * G_WALK_N], seq_plank[2 * G_PLANK_N];
static uint16_t seq_winl[2 * G_WINL_N], seq_winr[2 * G_WINR_N];

__attribute__((minsize, noinline)) static void build_seqs(void) {
    for (int i = 0; i < 32; i++) {
        int t = i & 15;
        seq_tie[i] = game_palette[t == 0 ? C_TIE_DK : (t <= 4 ? C_TIE : (t == 5 ? C_BALLAST_DK : C_BALLAST))];
        seq_walk[i] = game_palette[(t & 7) == 0 ? C_WALKLINE : (t < 8 ? C_WALK0 : C_WALK1)];
    }
    for (int i = 0; i < 64; i++) {
        int t = i & 31;
        seq_plank[i] = game_palette[t == 0 ? C_POST_DK : (t < 4 ? C_POST : C_PLANK)];
        bool glass = t >= 9 && t < 23, frame = t == 8 || t == 23;
        seq_winl[i] = game_palette[glass ? C_GLASS : (frame ? C_LEDGE : C_FAC_A)];
        seq_winr[i] = game_palette[glass ? C_GLASS : (frame ? C_LEDGE : C_FAC_B)];
    }
}

static void scroll_palette(int cam_d) {
    uint16_t *pal = (uint16_t *)0xE30200;
    unsigned int q1 = ((unsigned int)cam_d >> 1) & 15, q2 = ((unsigned int)cam_d >> 2) & 15;
    unsigned int q3 = ((unsigned int)cam_d >> 2) & 31;
    memcpy(pal + G_TIE, seq_tie + q1, 2 * G_TIE_N);
    memcpy(pal + G_WALK, seq_walk + q2, 2 * G_WALK_N);
    memcpy(pal + G_PLANK, seq_plank + q3, 2 * G_PLANK_N);
    memcpy(pal + G_WINL, seq_winl + q3, 2 * G_WINL_N);
    memcpy(pal + G_WINR, seq_winr + q3, 2 * G_WINR_N);
}

static void build_coins(void);
uint16_t recip_tab[RECIP_N];
static uint16_t recip16[256];   /* 65535 / n: edge slopes without a division */

__attribute__((minsize)) bool render_init(void) {
    render_ground_ptr();
    if (!ground) return false;
    for (int i = 1; i < 256; i++) recip16[i] = (uint16_t)(65535u / (unsigned int)i);
    for (int i = 0; i < RECIP_N; i++) {
        int z = i * 4 + 2;
        recip_tab[i] = (uint16_t)(SNUM / (z < ZNEAR ? ZNEAR : z));
    }
    big_run0_data[0] = big_run1_data[0] = big_jump_data[0] = big_roll0_data[0] = big_roll1_data[0] = 32;
    big_run0_data[1] = big_run1_data[1] = big_jump_data[1] = big_roll0_data[1] = big_roll1_data[1] = 48;
    big_drone_data[0] = 48;
    big_drone_data[1] = 24;
    build_background();
    build_seqs();
    build_coins();
    gfx_ScaleSprite(spr_run0, big_run0);
    gfx_ScaleSprite(spr_run1, big_run1);
    gfx_ScaleSprite(spr_jump, big_jump);
    gfx_ScaleSprite(spr_roll, big_roll0);
    gfx_ScaleSprite(spr_roll1, big_roll1);
    gfx_ScaleSprite(spr_drone, big_drone);
    return true;
}

/* ------------------------------------------------------------------------ */
/* Raster helpers                                                            */
/* ------------------------------------------------------------------------ */

static uint8_t *vb;

/* ------------------------------------------------------------------------ */
/* Dirty rectangles: the background (sky + ground image) is static, so each   */
/* buffer only needs the areas drawn into it last time restored.             */
/* ------------------------------------------------------------------------ */

#define MAX_DIRTY 128
typedef struct { int16_t x0, y0, x1, y1; } drect_t;
static drect_t dirty[2][MAX_DIRTY];
static bool hud_dmg[2] = { true, true };   /* something drew over / restored the HUD */

/* HUD boxes: top-left pause button + power-up column, top-right score / coins */
static inline bool hits_hud(int x0, int y0, int x1) {
    return y0 <= 100 && (x0 <= 70 || x1 >= 188);
}
static uint8_t ndirty[2];
static bool full_redraw[2] = { true, true };
static uint8_t cur_buf;
static int bbx0 = 9999, bby0 = 9999, bbx1 = -1, bby1 = -1;
extern void copy_rect(uint8_t *dst, const uint8_t *src, unsigned int w, unsigned int h);

static inline void bb_add(int x0, int y0, int x1, int y1) {
    if (x0 < bbx0) bbx0 = x0;
    if (y0 < bby0) bby0 = y0;
    if (x1 > bbx1) bbx1 = x1;
    if (y1 > bby1) bby1 = y1;
}

/* Commits the current bounding box as a dirty rect. Big rects that overlap enough
 * (their union is no bigger than the two apart) are merged, so stacked objects such as
 * trains side by side are restored once instead of two or three times. */
__attribute__((noinline, minsize)) static void bb_commit(void) {
    if (bbx1 >= 0 && bby1 >= 0 && bbx0 <= 319 && bby0 <= 239 && bbx1 >= bbx0 && bby1 >= bby0) {
        int x0 = bbx0 < 0 ? 0 : bbx0, y0 = bby0 < 0 ? 0 : bby0;
        int x1 = bbx1 > 319 ? 319 : bbx1;
#ifdef SHOW_FPS
        int y1 = bby1 > 211 ? 211 : bby1;   /* keep the debug overlay */
#else
        int y1 = bby1 > 239 ? 239 : bby1;
#endif
        drect_t *list = dirty[cur_buf];
        uint8_t n = ndirty[cur_buf];
        if (y1 >= y0) {
            int area = (x1 - x0 + 1) * (y1 - y0 + 1);
            if (area >= 1024) {
                for (int i = 0; i < n; i++) {
                    drect_t *r = &list[i];
                    int ra = (r->x1 - r->x0 + 1) * (r->y1 - r->y0 + 1);
                    if (ra < 1024 || r->x0 > x1 || r->x1 < x0 || r->y0 > y1 || r->y1 < y0) continue;
                    int ux0 = r->x0 < x0 ? r->x0 : x0, uy0 = r->y0 < y0 ? r->y0 : y0;
                    int ux1 = r->x1 > x1 ? r->x1 : x1, uy1 = r->y1 > y1 ? r->y1 : y1;
                    int ua = (ux1 - ux0 + 1) * (uy1 - uy0 + 1);
                    if (ua > area + ra) continue;
                    x0 = ux0; y0 = uy0; x1 = ux1; y1 = uy1; area = ua;
                    list[i] = list[--n];
                    i = -1;                      /* the union may now meet others */
                }
            }
            if (hits_hud(x0, y0, x1)) hud_dmg[cur_buf] = true;
            if (n >= MAX_DIRTY) {
                full_redraw[cur_buf] = true;
            } else {
                drect_t *r = &list[n++];
                r->x0 = (int16_t)x0;
                r->y0 = (int16_t)y0;
                r->x1 = (int16_t)x1;
                r->y1 = (int16_t)y1;
            }
            ndirty[cur_buf] = n;
        }
    }
    bbx0 = bby0 = 9999;
    bbx1 = bby1 = -1;
}

void render_mark(int x0, int y0, int x1, int y1) {
    bb_add(x0, y0, x1, y1);
    bb_commit();
}

void render_invalidate(void) {
    full_redraw[0] = full_redraw[1] = true;
}

/* true when the HUD in the buffer being drawn must be repainted in full; clears it */
bool render_hud_damaged(uint8_t *buf) {
    bool d = hud_dmg[cur_buf];
    hud_dmg[cur_buf] = false;
    *buf = cur_buf;
    return d;
}

static void restore_rect(const drect_t *r) {
    int x0 = r->x0, w = r->x1 - r->x0 + 1;
    int y = r->y0, y1 = r->y1;
    if (y < HY) {
        int ye = y1 < HY - 1 ? y1 : HY - 1;
        copy_rect(vb + y * 320 + x0, sky + y * 320 + x0, w, ye - y + 1);
        y = ye + 1;
    }
    if (y > y1) return;
    copy_rect(vb + y * 320 + x0, ground + (y - HY) * 320 + x0, w, y1 - y + 1);
}

/* Span job consumed by src/span.s (field order/offsets must match). Edge x values are
 * biased so they stay positive, and kept in 16.8 fixed point. */
#define SPAN_BIAS 2048
typedef struct {
    uint8_t *pb;
    int lfx, dl;
    int rfx, dr;
    int clo, chi;
    uint8_t rows;
    uint8_t c;
} span_t;
extern void span_fill(const span_t *job);
extern void span_fill_fast(const span_t *job);

/* fixed-point x of the line (xa,ya)-(xb,yb) at row ystart, and its per-row delta */
static void span_edge(int *fx, int *dx, int xa, int ya, int xb, int yb, int ystart) {
    int dy = yb - ya, ddx = xb - xa, d;
    if (dy < 0) { dy = -dy; ddx = -ddx; }
    if (!dy) d = 0;
    else if (dy < 256) {
        /* ddx * 256 / dy via the reciprocal table (one 32-bit multiply, no division) */
        long p = (long)(ddx < 0 ? -ddx : ddx) * recip16[dy];
        d = (int)((p + 128) >> 8);
        if (ddx < 0) d = -d;
    } else d = (ddx * 256) / dy;
    *dx = d;
    *fx = (xa + SPAN_BIAS) * 256 + 128 + (int)((long)(ystart - ya) * d);
}

static void span_run(span_t *j, int y0, int y1) {
    j->pb = vb + y0 * 320 - SPAN_BIAS;
    j->rows = (uint8_t)(y1 - y0 + 1);
    /* edges inside the clamps on the first and last row (they are straight lines, so
     * on every row): use the clamp-free loop */
    long n = y1 - y0;
    long lo = ((long)j->clo << 8), hi = ((long)j->chi << 8) + 255;
    long l1 = j->lfx + n * j->dl, r1 = j->rfx + n * j->dr;
    if (j->lfx >= lo && l1 >= lo && j->lfx <= hi && l1 <= hi &&
        j->rfx >= lo && r1 >= lo && j->rfx <= hi && r1 <= hi)
        span_fill_fast(j);
    else
        span_fill(j);
}

/* Horizontal-edged trapezoid: row y0 spans [xl0,xr0], row y1 spans [xl1,xr1]. */
static void fill_trap(int y0, int xl0, int xr0, int y1, int xl1, int xr1, uint8_t c) {
    if (y1 < y0 || y1 < 0 || y0 > 239) return;
    int ys = y0 < 0 ? 0 : y0, ye = y1 > 239 ? 239 : y1;
    span_t j;
    span_edge(&j.lfx, &j.dl, xl0, y0, xl1, y1, ys);
    span_edge(&j.rfx, &j.dr, xr0, y0, xr1, y1, ys);
    bb_add(xl0 < xl1 ? xl0 : xl1, ys, xr0 > xr1 ? xr0 : xr1, ye);
    j.clo = SPAN_BIAS;
    j.chi = SPAN_BIAS + 319;
    j.c = c;
    span_run(&j, ys, ye);
}

/* Column job consumed by src/side.s (field order/offsets must match). */
#define SIDE_BIAS 2048
typedef struct {
    uint8_t *pcol;
    const uint8_t *cls;
    int ncols;
    int y[5];
    int dy[5];
    uint8_t col[3][4];
} side_t;
extern void side_fill(const side_t *job);
typedef struct {
    uint8_t *pcol;
    const uint8_t *cls;
    int ncols;              /* groups of 3 columns */
    int y[5];
    int dy[5];              /* per group */
    uint24_t col[3][4];     /* colour x 0x010101 */
} side3_t;
extern void side_fill3(const side3_t *job);

static uint8_t colcls[320];         /* per-column class for the face being drawn */
static const uint8_t no_cls[320];   /* all zero */

/* Vertical face between screen columns xa and xb (inclusive), drawn column by column.
 * Boundary k runs from (xa, ya[k]) to (xb, yb[k]), top to bottom; band k uses
 * cs[cls[x]][k]. */
static int side_clip0 = 0, side_clip1 = 319;   /* column window for side_face / vquad */
static void vquad(int xa, int xb, int ta, int tb, int ba, int bb, uint8_t c);

static void side_face(int xa, const int *ya, int xb, const int *yb,
                      uint8_t cs[3][4], const uint8_t *cls) {
    if (xa > xb) {
        int t = xa; xa = xb; xb = t;
        const int *tp = ya; ya = yb; yb = tp;
    }
    if (xb < side_clip0 || xa > side_clip1 || xb == xa) return;
    int x0 = xa < side_clip0 ? side_clip0 : xa, x1 = xb > side_clip1 ? side_clip1 : xb;
    if (x0 < 0) x0 = 0;
    if (x1 > 319) x1 = 319;
    if (x1 < x0) return;
    int dx = xb - xa;
    long r = dx < 256 ? (long)recip16[dx] + 1 : 65536L / dx;
    int off = x0 - xa;
    side_t j;
    for (uint8_t k = 0; k <= 4; k++) {
        int d = (int)(((long)(yb[k] - ya[k]) * r) >> 8);
        j.dy[k] = d;
        j.y[k] = (int)((long)(ya[k] + SIDE_BIAS) * 256 + 128 + (long)off * d);
    }
    int top = ya[0] < yb[0] ? ya[0] : yb[0], bot = ya[4] > yb[4] ? ya[4] : yb[4];
    if (top < 0) top = 0;
    if (bot > 239) bot = 239;
    if (bot < top) return;
    bb_add(x0, top, x1, bot);
    int n = x1 - x0 + 1;
    if (n >= 24) {
        /* wide (near) face: 3 columns per step, boundaries sampled at the middle one */
        static side3_t t;
        int g = n / 3;
        for (uint8_t k = 0; k <= 4; k++) {
            t.y[k] = j.y[k] + j.dy[k];
            t.dy[k] = 3 * j.dy[k];
        }
        for (uint8_t c = 0; c < 3; c++)
            for (uint8_t k = 0; k < 4; k++) t.col[c][k] = (uint24_t)cs[c][k] * 0x010101u;
        t.pcol = vb + x0;
        t.cls = cls + x0 + 1;
        t.ncols = g;
        side_fill3(&t);
        int done = 3 * g;
        if (done == n) return;
        for (uint8_t k = 0; k <= 4; k++) j.y[k] += (int)((long)done * j.dy[k]);
        x0 += done;
        n -= done;
    }
    memcpy(j.col, cs, sizeof(j.col));
    j.pcol = vb + x0;
    j.cls = cls + x0;
    j.ncols = n;
    side_fill(&j);
}

/* train side: the four livery bands, window pillars and gaps between cars in one column
 * pass (row filling is slower for these diagonal bands: most rows hit the clamps) */
static void train_side(int xa, const int *ya, int xb, const int *yb, const uint8_t *bands,
                       uint8_t cs[3][4], const uint8_t *cls) {
    /* column-filled in one pass: class 0 = plain livery bands */
    for (int k = 0; k < 4; k++) cs[0][k] = bands[k];
    side_face(xa, ya, xb, yb, cs, cls);
}

/* marks columns between pa and pb as class c */
static void mark_cols(int pa, int pb, uint8_t c) {
    if (pa > pb) { int t = pa; pa = pb; pb = t; }
    if (pb < 0 || pa > 319) return;
    if (pa < 0) pa = 0;
    if (pb > 319) pb = 319;
    memset(colcls + pa, c, pb > pa ? pb - pa : 1);
}

/* Quad with vertical sides at columns xa < xb: the top edge runs from (xa, ta) to
 * (xb, tb), the bottom edge from (xa, ba) to (xb, bb). Rows where the top edge can cut
 * the span, rows where neither can and rows where the bottom edge can are filled as at
 * most 3 span jobs. Each sloped edge clips one side of the span: for a perspective face
 * the two never clip the same side on the same row (they meet at the vanishing point). */
static void vquad(int xa, int xb, int ta, int tb, int ba, int bb, uint8_t c) {
    if (xa > xb) {
        int t;
        t = xa; xa = xb; xb = t;
        t = ta; ta = tb; tb = t;
        t = ba; ba = bb; bb = t;
    }
    if (xb < side_clip0 || xa > side_clip1 || xb == xa) return;
    int tmin = ta < tb ? ta : tb, tmax = ta < tb ? tb : ta;
    int bmin = ba < bb ? ba : bb, bmax = ba < bb ? bb : ba;
    int ylo = tmin < 0 ? 0 : tmin, yhi = bmax > 239 ? 239 : bmax;
    if (yhi < ylo) return;
    bb_add(xa, ylo, xb, yhi);
    span_t j;
    j.c = c;
    int c0 = xa < side_clip0 ? side_clip0 : xa, c1 = xb > side_clip1 ? side_clip1 : xb;
    if (c0 < 0) c0 = 0;
    if (c1 > 319) c1 = 319;
    if (c1 < c0) return;
    j.clo = c0 + SPAN_BIAS;
    j.chi = c1 + SPAN_BIAS;
    int cut[4] = { ylo, tmax + 1, bmin, yhi + 1 };
    if (cut[1] > cut[2]) { int t = cut[1]; cut[1] = cut[2]; cut[2] = t; }
    for (int i = 0; i < 3; i++) {
        int y0 = cut[i] < ylo ? ylo : cut[i];
        int y1 = (cut[i + 1] > yhi + 1 ? yhi + 1 : cut[i + 1]) - 1;
        if (y1 < y0) continue;
        int ym = (y0 + y1) >> 1;
        /* default: the vertical sides (the clamps already hold them) */
        j.lfx = j.clo * 256 + 128; j.dl = 0;
        j.rfx = j.chi * 256 + 128; j.dr = 0;
        if (tb != ta && ym <= tmax) {
            if (tb < ta) span_edge(&j.lfx, &j.dl, xa, ta, xb, tb, y0);
            else span_edge(&j.rfx, &j.dr, xa, ta, xb, tb, y0);
        }
        if (bb != ba && ym >= bmin) {
            if (bb < ba) span_edge(&j.rfx, &j.dr, xa, ba, xb, bb, y0);
            else span_edge(&j.lfx, &j.dl, xa, ba, xb, bb, y0);
        }
        span_run(&j, y0, y1);
    }
}

/* face on the plane x = xw between scales sa and sb, heights hta..hba at a and
 * htb..hbb at b */
static void side_plain(int xw, int sa, int sb, int hta, int hba, int htb, int hbb, uint8_t c) {
    vquad(proj_x(xw, sa), proj_x(xw, sb), proj_y(hta, sa), proj_y(htb, sb),
          proj_y(hba, sa), proj_y(hbb, sb), c);
}

/* ell_tab[i] = 255 * sqrt(1 - (i / 64)^2) */
static const uint8_t ell_tab[65] = {
    255,255,255,255,255,254,254,253,253,252,252,251,250,250,249,248,
    247,246,245,244,242,241,239,238,236,235,233,231,229,227,225,223,
    221,218,216,213,211,208,205,202,199,196,192,189,185,181,177,173,
    169,164,159,154,149,143,137,130,123,116,108,99,89,77,63,45,
    0 };

static inline void hspan(int y, int x0, int x1, uint8_t c) {
    if (y < 0 || y > 239) return;
    if (x0 < 0) x0 = 0;
    if (x1 > 319) x1 = 319;
    if (x1 >= x0) memset(vb + y * 320 + x0, c, x1 - x0 + 1);
}

/* Filled ellipse (graphx's ellipse/circle fills clobber IX in this library build). */
static void fill_ellipse(int cx, int cy, int rx, int ry, uint8_t c) {
    if (rx < 1) rx = 1;
    if (ry < 1) ry = 1;
    bb_add(cx - rx, cy - ry, cx + rx, cy + ry);
    int step = (64 << 8) / ry, t = 0;
    for (int dy = 0; dy <= ry; dy++, t += step) {
        int w = (rx * ell_tab[t >> 8] + 128) >> 8;
        hspan(cy + dy, cx - w, cx + w, c);
        if (dy) hspan(cy - dy, cx - w, cx + w, c);
    }
}

/* One-pixel ellipse outline. */
static void ring(int cx, int cy, int rx, int ry, uint8_t c) {
    bb_add(cx - rx, cy - ry, cx + rx, cy + ry);
    int pw = -1;
    int step = (64 << 8) / ry, t = 64 << 8;
    for (int dy = -ry; dy <= 0; dy++, t -= step) {
        int w = (rx * ell_tab[t < 0 ? 0 : t >> 8] + 128) >> 8;
        int a = pw < 0 ? 0 : pw;
        if (w < a) a = w;
        hspan(cy + dy, cx - w, cx - a, c);
        hspan(cy + dy, cx + a, cx + w, c);
        hspan(cy - dy, cx - w, cx - a, c);
        hspan(cy - dy, cx + a, cx + w, c);
        pw = w;
    }
}

static void rect(int x0, int y0, int x1, int y1, uint8_t c) {
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > 320) x1 = 320;
    if (y1 > 240) y1 = 240;
    if (x1 <= x0 || y1 <= y0) return;
    bb_add(x0, y0, x1 - 1, y1 - 1);
    gfx_SetColor(c);
    gfx_FillRectangle_NoClip(x0, y0, x1 - x0, y1 - y0);
}

/* ------------------------------------------------------------------------ */
/* Background                                                                */
/* ------------------------------------------------------------------------ */

/* ------------------------------------------------------------------------ */
/* Objects                                                                   */
/* ------------------------------------------------------------------------ */

/* centre-lane trains this frame (camera z of near / far end): a side face of a train
 * in an outer lane is hidden behind one wherever the camera ray meets the centre train's
 * side plane (x = +-28 for a face at +-32, i.e. at 7/8 of the depth) within its length,
 * except a thin strip along the top (the roof band) */
#define MAX_CTR 4
static int ctr_zr[MAX_CTR], ctr_zf[MAX_CTR];
static uint8_t nctr;

/* train liveries: body, body shade, lower band, roof, roof highlight */
static const uint8_t train_cols[3][5] = {
    { C_TRA, C_TRA_DK, C_TRA_LO, C_TRA_RF, C_TRA_RFL },
    { C_TRB, C_TRB_DK, C_TRB_LO, C_TRB_RF, C_TRB_RFL },
    { C_TRC, C_TRC_DK, C_TRC_LO, C_TRC_RF, C_TRC_RFL },
};
/* side bands, top to bottom: body, windows, body, lower livery band */
static const int16_t train_bands[5] = { TRAIN_H, 46, 28, 18, 0 };
/* one car seen from the side, from its near end: pillar / window ... pillar / gap */
static const int16_t car_marks[11] = { 0, 10, 36, 46, 72, 82, 108, 118, 144, 154, CAR_LEN };

/* Ramps side by side (same start) are drawn as one wide ramp: same pixels, a third of
 * the per-row cost. The group's last train to be drawn draws it, over all their fronts. */
#define MAX_RAMPS 6
static int ramp_d[MAX_RAMPS], ramp_gx0[MAX_RAMPS], ramp_gx1[MAX_RAMPS];
static uint8_t ramp_left[MAX_RAMPS];    /* members not drawn yet this frame */
static uint8_t nramps;

static void gather_ramps(void) {
    nramps = 0;
    for (uint8_t k = 0; k < nlive; k++) {
        const obj_t *o = &objs[live[k]];
        if (o->type != T_TRAIN || !(o->flags & F_RAMP)) continue;
        int x0 = o->x - TRAIN_HW, x1 = o->x + TRAIN_HW;
        uint8_t i;
        for (i = 0; i < nramps; i++)
            if (ramp_d[i] == o->d && x0 <= ramp_gx1[i] + 2 * (LANEW - 2 * TRAIN_HW) &&
                x1 >= ramp_gx0[i] - 2 * (LANEW - 2 * TRAIN_HW)) break;
        if (i < nramps) {
            if (x0 < ramp_gx0[i]) ramp_gx0[i] = x0;
            if (x1 > ramp_gx1[i]) ramp_gx1[i] = x1;
            ramp_left[i]++;
        } else if (nramps < MAX_RAMPS) {
            ramp_d[nramps] = o->d;
            ramp_gx0[nramps] = x0;
            ramp_gx1[nramps] = x1;
            ramp_left[nramps++] = 1;
        }
    }
}

static void draw_ramp(const obj_t *o, int cam_d, int x0, int x1) {
    int zs = o->d - RAMP_LEN - cam_d;
    if (zs + RAMP_LEN <= ZNEAR) return;
    for (uint8_t i = 0; i < nramps; i++) {
        if (ramp_d[i] != o->d || x0 > ramp_gx1[i] || x1 < ramp_gx0[i]) continue;
        if (--ramp_left[i]) return;
        x0 = ramp_gx0[i];
        x1 = ramp_gx1[i];
        break;
    }
    /* 4 striped segments, far to near */
    int pz[5], ph[5];
    for (int i = 0; i <= 4; i++) {
        int z = zs + (RAMP_LEN * i) / 4;
        int h = (TRAIN_H * i) / 4;
        if (z < ZNEAR) {
            h = (TRAIN_H * (ZNEAR - zs)) / RAMP_LEN;
            z = ZNEAR;
        }
        pz[i] = z;
        ph[i] = h;
    }
    for (int i = 3; i >= 0; i--) {
        if (pz[i + 1] <= ZNEAR) break;
        int sa = proj_s(pz[i + 1]), sb = proj_s(pz[i]);
        fill_trap(proj_y(ph[i + 1], sa), proj_x(x0, sa), proj_x(x1, sa),
                  proj_y(ph[i], sb), proj_x(x0, sb), proj_x(x1, sb),
                  (i & 1) ? C_RAMPDK : C_RAMP);
    }
    /* inner side triangle */
    int xs = 0;
    if (x1 < 0) xs = x1; else if (x0 > 0) xs = x0;
    if (xs) side_plain(xs, proj_s(pz[0]), proj_s(pz[4]), ph[0], 0, ph[4], 0, C_RAMPDK);
}

static void draw_train(const obj_t *o, int cam_d) {
    int zr = o->d - cam_d;
    int zf = zr + o->len;
    if (zf <= ZNEAR || zr > ZFAR) return;
    if (zf > ZFAR + 600) zf = ZFAR + 600;
    int zn = zr < ZNEAR ? ZNEAR : zr;
    int sn = proj_s(zn), sf = proj_s(zf);
    int x0 = o->x - TRAIN_HW, x1 = o->x + TRAIN_HW;
    const uint8_t *col = train_cols[o->sub % 3];
    int xln = proj_x(x0, sn), xrn = proj_x(x1, sn);
    int xlf = proj_x(x0, sf), xrf = proj_x(x1, sf);
    int ybn = proj_y(0, sn), ytn = proj_y(TRAIN_H, sn);
    int ytf = proj_y(TRAIN_H, sf);

#ifdef PROF_TRAIN
    PROF_MARK(3);
#endif
    /* inner side face: livery bands, windows split by pillars, dark gaps between cars */
    int xs = 0;
    if (x1 < 0) xs = x1;
    else if (x0 > 0) xs = x0;
    if (xs) {
        int xa = proj_x(xs, sn), xb = proj_x(xs, sf);
        int ya[5], yb[5];
        for (int k = 0; k < 5; k++) {
            ya[k] = proj_y(train_bands[k], sn);
            yb[k] = proj_y(train_bands[k], sf);
        }
        /* colour sets per column class: 0 window, 1 pillar (body over the window band),
         * 2 gap between cars */
        static const uint8_t band_cols_ix[4] = { 0, 5, 0, 2 };
        uint8_t bands[4];
        for (int k = 0; k < 4; k++) bands[k] = band_cols_ix[k] == 5 ? C_WINDOW : col[band_cols_ix[k]];
        if (zr >= 700) bands[1] = col[0];   /* far away: no windows */
        /* pillar / gap pass: class 1 paints the window band in body colour, class 2 is
         * a dark gap over the whole height; colour 0 leaves a band alone */
        uint8_t cs[3][4] = {
            { 0, 0, 0, 0 },
            { col[0], col[0], col[0], col[2] },
            { C_UNDER, C_UNDER, C_UNDER, C_UNDER },
        };
        const uint8_t *cls = no_cls;
        if (zr < 700) {
            int lo = xa < xb ? xa : xb, hi = xa < xb ? xb : xa;
            if (lo < 0) lo = 0;
            if (hi > 319) hi = 319;
            if (hi >= lo) {
                memset(colcls + lo, 0, hi - lo + 1);
                for (int zc = zr; zc < zf && zc < 700; zc += CAR_LEN) {
                    if (zc + CAR_LEN <= ZNEAR) continue;
                    int z = zc < ZNEAR ? ZNEAR : zc;
                    int prev = proj_x(xs, proj_s(z));
                    for (int i = 0; i < 10; i++) {
                        z = zc + car_marks[i + 1];
                        if (z < ZNEAR) z = ZNEAR;
                        int px = proj_x(xs, proj_s(z));
                        if (!(i & 1)) mark_cols(prev, px, 1);
                        else if (i == 9 && zc + CAR_LEN < zf) mark_cols(prev, px, 2);
                        prev = px;
                    }
                }
                cls = colcls;
            }
        }
        /* hidden stretch behind a centre train: only a thin strip along the top shows */
        int h0 = 0, h1 = -1;
        for (uint8_t c = 0; c < nctr; c++) {
            int a0 = ctr_zr[c] < 0 ? 0 : ctr_zr[c];
            a0 += a0 >> 3;                       /* * 8/7, close enough: * 9/8 */
            int a1 = ctr_zf[c] + (ctr_zf[c] >> 3) - 8;
            if (a0 < zn) a0 = zn;
            if (a1 > zf) a1 = zf;
            if (a1 - a0 > h1 - h0) { h0 = a0; h1 = a1; }
        }
        if (h1 > h0 + 8) {
            int c0 = proj_x(xs, proj_s(h0)), c1 = proj_x(xs, proj_s(h1));
            if (c0 > c1) { int t = c0; c0 = c1; c1 = t; }
            side_clip1 = c0 - 1;
            train_side(xa, ya, xb, yb, bands, cs, cls);
            side_clip0 = c1 + 1;
            side_clip1 = 319;
            train_side(xa, ya, xb, yb, bands, cs, cls);
            /* the strip along the top: 4 units */
            side_clip0 = c0;
            side_clip1 = c1;
            vquad(xa, xb, ya[0], yb[0], proj_y(TRAIN_H - 4, sn), proj_y(TRAIN_H - 4, sf), col[0]);
            side_clip0 = 0;
            side_clip1 = 319;
        } else {
            train_side(xa, ya, xb, yb, bands, cs, cls);
        }
    }
#ifdef PROF_TRAIN
    PROF_MARK(2);
#endif
    /* roof (a lighter crown stripe looked nice but doubled the roof's per-row cost) */
    fill_trap(ytf, xlf, xrf, ytn, xln, xrn, col[3]);

#ifdef PROF_TRAIN
    PROF_MARK(4);
#endif
    /* front face: roof edge, body, windshield, lower band with headlights, bogies */
    if (zr >= ZNEAR && xrn - xln < 8) {
        int y20 = proj_y(20, sn);
        rect(xln, ytn, xrn + 1, y20, col[0]);
        rect(xln, y20, xrn + 1, ybn, col[2]);
    } else if (zr >= ZNEAR) {
        int w = xrn - xln;
        int y52 = proj_y(52, sn), y20 = proj_y(20, sn), y6 = proj_y(6, sn);
        rect(xln, ytn, xrn + 1, y52, col[3]);
        rect(xln, y52, xrn + 1, y20, col[0]);
        rect(xln, y20, xrn + 1, y6, col[2]);
        rect(xln, y6, xrn + 1, ybn, C_UNDER);
        if (w > 6) {
            /* fractions of the width as multiply + byte shift (divisions are libcalls) */
            int w8 = shr8(w * 32), w10 = shr8(w * 26), w12 = shr8(w * 21), w14 = shr8(w * 18);
            int wy0 = proj_y(48, sn), wy1 = proj_y(29, sn), in = w8 + 1, wh = wy1 - wy0;
            rect(xln + in, wy0, xrn - in + 1, wy1, (o->flags & F_MOVING) ? C_WINLIT : C_WINDSH);
            if (w > 24) rect(xln + in + w12, wy0 + shr8(wh * 51), xln + in + w12 + w14 + 1,
                             wy1 - shr8(wh * 64), C_WIN_LT);
            uint8_t hc = col[1];
            if (o->flags & F_MOVING)
                /* headlights start flashing once the player is within reach (600 units) */
                hc = (o->ad - g.pd < 600) ? ((g.frame & 4) ? C_HEADL : C_WHITE) : C_HEADL;
            int ly0 = proj_y(17, sn), ly1 = proj_y(10, sn), lw = shr8(w * 37) + 1;
            rect(xln + w10, ly0, xln + w10 + lw, ly1, hc);
            rect(xrn - w10 - lw + 1, ly0, xrn - w10 + 1, ly1, hc);
        }
    }
#ifdef PROF_TRAIN
    PROF_MARK(5);
#endif
    if (o->flags & F_RAMP) draw_ramp(o, cam_d, x0, x1);
}

static void draw_low(const obj_t *o, int z) {
    int s = proj_s(z), sb = proj_s(z + LOW_D);
    int xl = proj_x(o->x - BAR_HW, s), xr = proj_x(o->x + BAR_HW, s);
    int yt = proj_y(LOW_H, s), yb = proj_y(0, s);
    fill_trap(proj_y(LOW_H, sb), proj_x(o->x - BAR_HW, sb), proj_x(o->x + BAR_HW, sb),
              yt, xl, xr, C_POST_GREY);
    int w = xr - xl + 1;
    if (w < 8) {
        rect(xl, yt, xr + 1, yb, C_BAR_RED);
        return;
    }
    /* 5 stripes: boundaries at w*i/5 stepped with a remainder instead of dividing */
    int sx = xl, acc = 0, q = w / 5, r = w - q * 5, ybs = yb - ((yb - yt) >> 2);
    for (int i = 0; i < 5; i++) {
        int nx = sx + q;
        acc += r;
        if (acc >= 5) { acc -= 5; nx++; }
        rect(sx, yt, nx, ybs, (i & 1) ? C_BAR_WHT : C_BAR_RED);
        sx = nx;
    }
    rect(xl, ybs, xr + 1, yb, C_POST_GREY);
}

static void draw_high(const obj_t *o, int z) {
    int s = proj_s(z);
    int xl = proj_x(o->x - BAR_HW, s), xr = proj_x(o->x + BAR_HW, s);
    int pw = ((4 * s) >> 8) + 1;
    int yt = proj_y(HIGH_T, s), yb = proj_y(0, s), ym = proj_y(HIGH_B, s);
    rect(xl, yt, xl + pw, yb, C_POST_GREY);
    rect(xr - pw + 1, yt, xr + 1, yb, C_POST_GREY);
    int w = xr - xl + 1;
    if (w < 8) {
        rect(xl, yt, xr + 1, ym, C_BAR_RED);
        return;
    }
    int sx = xl, acc = 0, q = w / 6, r = w - q * 6;
    for (int i = 0; i < 6; i++) {
        int nx = sx + q;
        acc += r;
        if (acc >= 6) { acc -= 6; nx++; }
        rect(sx, yt, nx, ym, (i & 1) ? C_BAR_WHT : C_BAR_RED);
        sx = nx;
    }
    rect(xl, ym - 1, xr + 1, ym, C_BLACK);
}


/* Pre-rendered coin sprites: radius 2..COIN_RMAX, 5 distinct spin widths
 * (spin table values 8,7,5,2,1). Built once; drawn with graphx's sprite blitter. */
#define COIN_RMAX 13
#define COIN_PHASES 5
static uint16_t coin_off[COIN_RMAX + 1][COIN_PHASES];   /* sprite offsets in coin_pool */
static uint8_t coin_pool[10600];
static const uint8_t coin_phase_of[8] = { 0, 1, 2, 3, 4, 3, 2, 1 };
static const uint8_t phase_width8[COIN_PHASES] = { 8, 7, 5, 2, 1 };

__attribute__((minsize, noinline)) static void build_coins(void) {
    uint8_t *mem = coin_pool;
    for (int r = 2; r <= COIN_RMAX; r++) {
        for (int ph = 0; ph < COIN_PHASES; ph++) {
            int w = (r * phase_width8[ph]) / 8;
            if (w < 1) w = 1;
            int sw = 2 * w + 1, sh = 2 * r + 1;
            gfx_sprite_t *sp = (gfx_sprite_t *)mem;
            sp->width = (uint8_t)sw;
            sp->height = (uint8_t)sh;
            uint8_t *px = sp->data;
            long rr = (long)r * r, ww = (long)w * w;
            for (int y = -r; y <= r; y++) {
                for (int x = -w; x <= w; x++) {
                    long e = (long)x * x * rr + (long)y * y * ww, lim = rr * ww;
                    uint8_t c = 0;
                    if (e <= lim) {
                        c = C_COIN_DK;
                        /* inner face: ellipse (w-2, r-1) shifted one pixel left */
                        long a2 = (long)(w - 2) * (w - 2), b2 = (long)(r - 1) * (r - 1);
                        if (w > 2 && (long)(x + 1) * (x + 1) * b2 + (long)y * y * a2 <= a2 * b2)
                            c = C_COIN;
                        if (w > 2 && r > 4 && x == -w / 2 && y > -r / 2 && y < r / 3) c = C_COIN_LT;
                    }
                    *px++ = c;
                }
            }
            coin_off[r][ph] = (uint16_t)(mem - coin_pool);
            mem += 2 + sw * sh;
        }
    }
}

/* Far coins are 5-9 pixel dots written straight into the buffer; instead of a dirty
 * rect each, their offsets are listed and those pixels restored next time. */
#define MAX_DOTS 64
static int dot_off[2][MAX_DOTS];
static uint8_t ndots[2];
static const int dot_px[9] = { -640, -320, -2, -1, 0, 1, 2, 320, 640 };

static inline uint8_t bg_at(int off) {
    return off < HY * 320 ? sky[off] : ground[off - HY * 320];
}

static void restore_dots(void) {
    uint8_t n = ndots[cur_buf];
    int *list = dot_off[cur_buf];
    for (uint8_t i = 0; i < n; i++) {
        int off = list[i];
        for (uint8_t k = 0; k < 9; k++) vb[off + dot_px[k]] = bg_at(off + dot_px[k]);
    }
    ndots[cur_buf] = 0;
}

static void draw_coin(const obj_t *o, int z) {
    if (z > 1200) return;                     /* sub-pixel: not worth a dot */
    int s = proj_s(z);
    int cx = proj_x(o->x, s), cy = proj_y(o->h, s);
    int r = shr8(COIN_R * s);
    if (cx < -20 || cx > 340 || cy < -20 || cy > 260) return;
    if (r < 3) {
        /* far coin: a small plus / diamond written straight into the buffer */
        if (cx < 2 || cx > 317 || cy < 2 || cy > 237 || ndots[cur_buf] >= MAX_DOTS) return;
        int off = cy * 320 + cx;
        dot_off[cur_buf][ndots[cur_buf]++] = off;
        uint8_t *p = vb + off;
        p[-320] = p[-1] = p[1] = C_COIN;
        p[0] = C_COIN_LT;
        p[320] = C_COIN_DK;
        if (r == 2) { p[-640] = C_COIN; p[640] = C_COIN_DK; p[-2] = p[2] = C_COIN_DK; }
        return;
    }
    if (r > COIN_RMAX) r = COIN_RMAX;
    const gfx_sprite_t *sp = (const gfx_sprite_t *)(coin_pool +
        coin_off[r][coin_phase_of[(g.frame / 2 + ((unsigned int)o->d >> 5)) & 7]]);
    int x = cx - sp->width / 2, y = cy - r;
    if (x >= 0 && y >= 0 && x + sp->width <= 320 && y + sp->height <= 240)
        gfx_TransparentSprite_NoClip(sp, x, y);
    else
        gfx_TransparentSprite(sp, x, y);
    bb_add(x, y, x + sp->width - 1, y + sp->height - 1);
}

static const gfx_sprite_t *const power_icons[PW_COUNT] = {
    spr_magnet, spr_boots, spr_mult, spr_shield,
};
static const uint8_t power_glow[PW_COUNT] = { C_MAGNET, C_BOOTS, C_MULT, C_SHIELD };

static void draw_power(const obj_t *o, int z) {
    int s = proj_s(z);
    int bob = (g.frame & 16) ? 2 : 0;
    int cx = proj_x(o->x, s), cy = proj_y(o->h + bob, s);
    int r = (11 * s) >> 8;
    if (cx < -30 || cx > 350 || cy < -30 || cy > 270) return;
    if (r < 3) {
        rect(cx - 1, cy - 1, cx + 2, cy + 2, power_glow[o->sub]);
        return;
    }
    fill_ellipse(cx, cy, r, r, C_WHITE);
    ring(cx, cy, r, r, power_glow[o->sub]);
    const gfx_sprite_t *spr = power_icons[o->sub];
    if (s >= 300 && cx >= 12 && cx < 308 && cy >= 12 && cy < 228)
        gfx_ScaledTransparentSprite_NoClip(spr, cx - 12, cy - 12, 2, 2), bb_add(cx - 12, cy - 12, cx + 12, cy + 12);
    else
        gfx_TransparentSprite(spr, cx - 6, cy - 6), bb_add(cx - 6, cy - 6, cx + 6, cy + 6);
}

/* Axis-aligned box from zr to zr + len: inner side face (the one facing the camera's
 * x = 0), top (only if below the camera) and front face. */
static void draw_block(int zr, int len, int x0, int x1, int h, uint8_t cf, uint8_t cs,
                       uint8_t ct, bool side) {
    int zf = zr + len;
    if (zf <= ZNEAR || zr > ZFAR) return;
    if (zf > ZFAR + 600) zf = ZFAR + 600;
    int zn = zr < ZNEAR ? ZNEAR : zr;
    int sn = proj_s(zn), sf = proj_s(zf);
    int xln = proj_x(x0, sn), xrn = proj_x(x1, sn);
    int xlf = proj_x(x0, sf), xrf = proj_x(x1, sf);
    int ybn = proj_y(0, sn), ytn = proj_y(h, sn);
    int ytf = proj_y(h, sf);
    if (side) {
        if (x1 < 0) side_plain(x1, sn, sf, h, 0, h, 0, cs);
        else if (x0 > 0) side_plain(x0, sn, sf, h, 0, h, 0, cs);
    }
    if (h < CAM_H) fill_trap(ytf, xlf, xrf, ytn, xln, xrn, ct);
    if (zr >= ZNEAR) rect(xln, ytn, xrn + 1, ybn, cf);
}

/* n vertical stripes alternating c0 / c1 across [xl, xr] (no division per stripe) */
static void stripes(int xl, int xr, int yt, int yb, int n, uint8_t c0, uint8_t c1) {
    int w = xr - xl + 1;
    if (w < 8) {
        rect(xl, yt, xr + 1, yb, c0);
        return;
    }
    int sx = xl, acc = 0, q = w / n, r = w - q * n;
    for (int i = 0; i < n; i++) {
        int nx = sx + q;
        acc += r;
        if (acc >= n) { acc -= n; nx++; }
        rect(sx, yt, nx, yb, (i & 1) ? c1 : c0);
        sx = nx;
    }
}

/* standard barrier: one yellow / black bar you can jump over or roll under */
static void draw_mid(const obj_t *o, int z) {
    int s = proj_s(z);
    int xl = proj_x(o->x - BAR_HW, s), xr = proj_x(o->x + BAR_HW, s);
    int pw = ((3 * s) >> 8) + 1;
    int yt = proj_y(MID_T, s), yb = proj_y(0, s), ym = proj_y(MID_B, s);
    rect(xl, ym, xl + pw, yb, C_POST_GREY);
    rect(xr - pw + 1, ym, xr + 1, yb, C_POST_GREY);
    stripes(xl, xr, yt, ym, 6, C_YELLOW, C_BLACK);
}

static void draw_bush(const obj_t *o, int z) {
    int s = proj_s(z + BUSH_D / 2);
    int cx = proj_x(o->x, s), cy = proj_y(BUSH_H / 2, s);
    int rx = shr8(22 * s) + 1, ry = shr8(9 * s) + 1;
    if (cx + rx < 0 || cx - rx > 319) return;
    fill_ellipse(cx, cy, rx, ry, C_BUSH_DK);
    fill_ellipse(cx - rx / 3, cy - ry / 3, rx / 2 + 1, ry / 2 + 1, C_BUSH);
    fill_ellipse(cx + rx / 3, cy - ry / 2, rx / 3 + 1, ry / 3 + 1, C_BUSH);
}

static void draw_pole(const obj_t *o, int z) {
    int s = proj_s(z);
    int xp = proj_x(o->x, s);
    int w = shr8(2 * POLE_HW * s) + 1;
    int yt = proj_y(POLE_H, s), yb = proj_y(0, s);
    rect(xp - w / 2, yt, xp + w - w / 2, yb, C_POLE);
    /* signal head with a red lamp */
    int hy = proj_y(POLE_H + 22, s), hw = w + w / 2 + 1;
    rect(xp - hw, hy, xp + hw, yt, C_BLACK);
    int lr = shr8(5 * s) + 1;
    rect(xp - lr / 2, hy + lr / 2, xp + lr - lr / 2, hy + lr / 2 + lr, C_SIG_RED);
}

/* gate edges: the outer lanes' walls reach the yard walls */
static void gate_span(const obj_t *o, int *x0, int *x1) {
    *x0 = o->x - GATE_HW;
    *x1 = o->x + GATE_HW;
    if (o->x < 0) *x0 = -(WALL_X + 14);
    if (o->x > 0) *x1 = WALL_X + 14;
}

static void draw_gate(const obj_t *o, int cam_d) {
    int x0, x1;
    gate_span(o, &x0, &x1);
    int zr = o->d - cam_d;
    /* the face toward the middle shows only if the middle lane is open */
    bool side = o->x != 0 && !(o->sub & 2);
    draw_block(zr, o->len, x0, x1, GATE_H, C_GATE, C_GATE_DK, 0, side);
    if (zr >= ZNEAR) {
        int s = proj_s(zr);
        rect(proj_x(x0, s), proj_y(ARCH_H + 10, s), proj_x(x1, s) + 1, proj_y(ARCH_H, s), C_GATE_TRIM);
        rect(proj_x(x0, s), proj_y(16, s), proj_x(x1, s) + 1, proj_y(0, s), C_GATE_DK);
    }
}

/* open gate lane: lintel on the front, and for the outer lanes a wall between the
 * opening and the yard wall, so the opening reads as a tunnel mouth */
static void draw_arch(const obj_t *o, int cam_d) {
    int zr = o->d - cam_d;
    if (o->x) {
        int xo = WALL_X + 14, xi = LANEW + GATE_HW;
        if (o->x < 0) draw_block(zr, o->len, -xo, -xi, GATE_H, C_GATE, C_GATE_DK, 0, true);
        else draw_block(zr, o->len, xi, xo, GATE_H, C_GATE, C_GATE_DK, 0, true);
    }
    if (zr <= ZNEAR) return;
    int x0, x1;
    gate_span(o, &x0, &x1);
    int s = proj_s(zr);
    int xl = proj_x(x0, s), xr = proj_x(x1, s) + 1;
    rect(xl, proj_y(GATE_H, s), xr, proj_y(ARCH_H + 10, s), C_GATE);
    rect(xl, proj_y(ARCH_H + 10, s), xr, proj_y(ARCH_H, s), C_GATE_TRIM);
}

static void draw_obj(const obj_t *o, int cam_d) {
    int z = o->d - cam_d;
#ifdef PROF_OBJ
    PROF_MARK(3);
#endif
    switch (o->type) {
        case T_TRAIN: draw_train(o, cam_d); break;
        case T_LOW:   if (z > ZNEAR) draw_low(o, z); break;
        case T_HIGH:  if (z > ZNEAR) draw_high(o, z); break;
        case T_MID:   if (z > ZNEAR) draw_mid(o, z); break;
        case T_COIN:  if (z > ZNEAR) draw_coin(o, z); break;
        case T_POWER: if (z > ZNEAR) draw_power(o, z); break;
        case T_BUSH:  if (z > ZNEAR) draw_bush(o, z); break;
        case T_POLE:  if (z > ZNEAR) draw_pole(o, z); break;
        case T_ARCH:  draw_arch(o, cam_d); break;
        case T_GATE:  draw_gate(o, cam_d); break;
        case T_DUMP:
            draw_block(z, o->len, o->x - DUMP_HW, o->x + DUMP_HW, LOW_H, C_DUMP, C_DUMP_DK, C_DUMP_DK, true);
            break;
        case T_PILLAR:
            draw_block(z, o->len, o->x - PILLAR_HW, o->x + PILLAR_HW, PILLAR_H, C_CONC, C_CONC_DK, 0, true);
            break;
        case T_PLATFORM:
            draw_block(z, o->len, o->x - PLAT_HW, o->x + PLAT_HW, PLAT_H, C_PLAT_DK, C_PLAT_DK, C_PLAT, true);
            if (z >= ZNEAR) {
                int s = proj_s(z);
                rect(proj_x(o->x - PLAT_HW, s), proj_y(PLAT_H, s), proj_x(o->x + PLAT_HW, s) + 1,
                     proj_y(PLAT_H - 3, s) + 1, C_PLAT_EDGE);
            }
            break;
    }
    bb_commit();
#ifdef PROF_OBJ
    PROF_MARK(o->type == T_TRAIN ? 1 : (o->type == T_COIN ? 2 : 4));
#endif
}

/* ------------------------------------------------------------------------ */
/* Player and chaser                                                         */
/* ------------------------------------------------------------------------ */

/* minsize: ez80 clang v15 at -O2/-O3 reuses IX (the frame pointer) as a temp here */
__attribute__((minsize, noinline)) void render_player(void) {
    int sx = proj_x(pl.px, S_PZ);
    int h = pl.hf >> 4;
    int fy = proj_y(h, S_PZ);
    /* shadow on the supporting surface */
    int sy = proj_y(pl.floor, S_PZ);
    int dh = h - pl.floor;
    int rx = 13 - (dh >> 3);
    if (rx < 5) rx = 5;
    fill_ellipse(sx, sy - 1, rx, 4, C_SHADOW);

    if (pl.invuln && (g.frame & 2)) { bb_commit(); return; }  /* blink while invulnerable */
    const gfx_sprite_t *spr;
    if (pl.roll) spr = (pl.anim & 4) ? big_roll1 : big_roll0;
    else if (!pl.grounded) spr = big_jump;
    else spr = (pl.anim & 8) ? big_run1 : big_run0;
    int bob = (pl.grounded && !pl.roll && (pl.anim & 4)) ? 1 : 0;
    int py = fy - 47 - bob;
    if (py >= 0 && py + 48 <= 240 && sx >= 16 && sx + 16 <= 320)
        gfx_TransparentSprite_NoClip(spr, sx - 16, py);
    else
        gfx_TransparentSprite(spr, sx - 16, py);
    bb_add(sx - 16, py, sx + 16, fy + 1);
    if (pl.power[PW_SHIELD]) {
        int r = pl.roll ? 18 : 28;
        ring(sx, fy - (pl.roll ? 12 : 24), r - 4, r, (g.frame & 4) ? C_SHIELD_LT : C_SHIELD);
    }
    bb_commit();
}

void render_drone(int x, int y) {
    gfx_TransparentSprite(big_drone, x - 24, y - 12);
    bb_add(x - 24, y - 12, x + 24, y + 17);
    if (g.frame & 4) fill_ellipse(x, y + 14, 2, 2, C_DRONE_EYE);
    bb_commit();
}

/* ------------------------------------------------------------------------ */
/* Scene                                                                     */
/* ------------------------------------------------------------------------ */


#ifdef SHOW_FPS
unsigned int prof_acc[7];
clock_t prof_last;
#endif

void render_scene(int cam_d, bool show_player) {
    PROF_MARK(0);
    gfx_Wait();
    PROF_MARK(1);
    /* back buffer = whichever half of VRAM the LCD is not scanning out */
    vb = (*(uint8_t *volatile *)0xE30010 == gfx_vram) ? gfx_vram + 320 * 240 : gfx_vram;
    cur_buf = vb == gfx_vram ? 0 : 1;
    if (full_redraw[cur_buf]) {
        hud_dmg[cur_buf] = true;
        memcpy(vb, sky, sizeof(sky));
        memcpy(vb + HY * 320, ground, GROUND_BYTES);
        full_redraw[cur_buf] = false;
    } else {
        for (int i = 0; i < ndirty[cur_buf]; i++) {
            const drect_t *r = &dirty[cur_buf][i];
            if (hits_hud(r->x0, r->y0, r->x1)) hud_dmg[cur_buf] = true;
            restore_rect(r);
        }
        restore_dots();
    }
    ndots[cur_buf] = 0;
    scroll_palette(cam_d);
    PROF_MARK(2);
    ndirty[cur_buf] = 0;
    bbx0 = bby0 = 9999;
    bbx1 = bby1 = -1;

    gather_ramps();
    nctr = 0;
    for (uint8_t k = 0; k < nlive && nctr < MAX_CTR; k++) {
        const obj_t *o = &objs[live[k]];
        if (o->type == T_TRAIN && o->x == 0 && o->d - cam_d < ZFAR) {
            ctr_zr[nctr] = o->d - cam_d;
            ctr_zf[nctr++] = o->d + o->len - cam_d;
        }
    }
    /* the live list is sorted near -> far: walk it backwards. Objects ending behind the
     * player are drawn after the player. */
    int front = cam_d + PZ - PD;
    int far_d = cam_d + ZFAR, near_d = cam_d + ZNEAR;
    for (int k = nlive - 1; k >= 0; k--) {
        const obj_t *o = &objs[live[k]];
        if (o->type == T_NONE || o->d > far_d) continue;
        int e = o->d + o->len;
        if (e >= front) draw_obj(o, cam_d);
    }
    PROF_MARK(3);
    if (show_player) render_player();
    PROF_MARK(4);
    for (int k = nlive - 1; k >= 0; k--) {
        const obj_t *o = &objs[live[k]];
        if (o->type == T_NONE) continue;
        int e = o->d + o->len;
        if (e < front && e >= near_d) draw_obj(o, cam_d);
    }
    PROF_MARK(3);
}

