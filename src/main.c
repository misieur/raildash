/*
 * Rail Dash - an endless three-lane runner for the TI-83 Premium CE / TI-84 Plus CE.
 */
#include <graphx.h>
#include <keypadc.h>
#include <fileioc.h>
#include <time.h>
#include <ti/getcsc.h>
#include <string.h>


#include "defines.h"
#include "gfx.h"
#include "render.h"
#include "world.h"
#include "game.h"

#define SAVE_NAME "RDASHSAV"
#define SAVE_VER  1
#define FRAME_TICKS (CLOCKS_PER_SEC / FPS)

typedef struct {
    uint8_t ver;
    uint32_t best;
    uint32_t bank;
} save_t;

static unsigned int frame_ticks;   /* last frame's measured work time */
#ifdef SHOW_FPS
static unsigned int max_ticks, sum_ticks, n_ticks, avg_ms;
/* real display rate, measured swap to swap: average and worst over 32 frames, worst ever */
static clock_t last_swap;
static unsigned int win_sum, win_max, win_n, fps_avg, fps_lo, fps_worst = 99;
static unsigned int prof_ms[6];
static unsigned int init_cs;      /* render_init time, 1/100 s */
static unsigned int prof_snap[6], worst_iv, worst_st[6], worst_pd;
/* read back by tools/fpsstat.sh through a memory dump (layout must match) */
struct {
    uint16_t hist[64];      /* play frames by swap-to-swap time in ms (63 = 63+) */
    uint16_t worst_ms, worst_pd;
    uint16_t worst_st[6];   /* stages of the worst frame, 0.1 ms */
    uint16_t avg_st[6];     /* last 32-frame stage averages, 0.1 ms */
    uint16_t slow_n;        /* frames over 40 ms ... */
    uint32_t slow_st[6];    /* ... and their summed stages, 0.1 ms */
} dbg_stats;   /* stages of the worst frame (ticks) */   /* per-stage average, 0.1 ms */
#endif

static void load_save(void) {
    save_t s;
    g.best = 0;
    g.bank = 0;
    uint8_t f = ti_Open(SAVE_NAME, "r");
    if (!f) return;
    if (ti_Read(&s, sizeof(s), 1, f) == 1 && s.ver == SAVE_VER) {
        g.best = s.best;
        g.bank = s.bank;
    }
    ti_Close(f);
}

static void write_save(void) {
    save_t s = { SAVE_VER, g.best, g.bank };
    uint8_t f = ti_Open(SAVE_NAME, "w");
    if (f) {
        ti_Write(&s, sizeof(s), 1, f);
        ti_SetArchiveStatus(true, f);
        ti_Close(f);
    }
    render_ground_ptr();   /* RAM variables may have moved */
}

/* ------------------------------------------------------------------------ */
/* Text helpers                                                              */
/* ------------------------------------------------------------------------ */

static void text_shadow(const char *s, int x, int y, uint8_t c) {
    render_mark(x, y, x + (int)gfx_GetStringWidth(s) + 1, y + 25);
    gfx_SetTextFGColor(C_BLACK);
    gfx_PrintStringXY(s, x + 1, y + 1);
    gfx_SetTextFGColor(c);
    gfx_PrintStringXY(s, x, y);
}

static void text_center(const char *s, int y, uint8_t c) {
    text_shadow(s, 160 - (int)gfx_GetStringWidth(s) / 2, y, c);
}

/* Decimal conversion by repeated subtraction (no 32-bit division on the eZ80). */
static void u32_to_str(uint32_t v, char *buf, uint8_t min_digits) {
    static const uint32_t pow10[10] = { 1000000000, 100000000, 10000000, 1000000, 100000,
                                        10000, 1000, 100, 10, 1 };
    int n = 0;
    for (int i = 0; i < 10; i++) {
        char d = '0';
        while (v >= pow10[i]) { v -= pow10[i]; d++; }
        if (n || d != '0' || 10 - i <= min_digits || i == 9) buf[n++] = d;
    }
    buf[n] = 0;
}

/* Persistent HUD boxes are repainted every frame at the same place, so they don't need
 * to be restored from the background: only transient panels are marked dirty. */
static void panel_draw(int x, int y, int w, int h) {
    gfx_SetColor(C_HUDBG);
    gfx_FillRectangle_NoClip(x, y, w, h);
    gfx_SetColor(C_YELLOW);
    gfx_Rectangle_NoClip(x, y, w, h);
}

static void panel(int x, int y, int w, int h) {
    render_mark(x, y, x + w - 1, y + h - 1);
    panel_draw(x, y, w, h);
}

/* ------------------------------------------------------------------------ */
/* HUD                                                                       */
/* ------------------------------------------------------------------------ */

static const gfx_sprite_t *const hud_icons[PW_COUNT] = {
    spr_magnet, spr_boots, spr_mult, spr_shield,
};
static const uint8_t hud_cols[PW_COUNT] = { C_MAGNET, C_BOOTS, C_MULT, C_SHIELD };

/* HUD digits, pre-rendered once from the font so the per-frame HUD is a few opaque
 * sprite copies instead of text rendering (which cost ~4 ms a frame) */
static uint8_t dig_big_data[10][2 + 16 * 16];    /* score: 2x, white */
static uint8_t dig_sm_data[11][2 + 8 * 8];       /* coins: yellow; [10] = 'x' */
#define DIG_BIG(d) ((gfx_sprite_t *)dig_big_data[d])
#define DIG_SM(d) ((gfx_sprite_t *)dig_sm_data[d])

static uint8_t warn_data[2 + 112 * 10];         /* "! WATCH OUT !" banner */
#define WARN_SPR ((gfx_sprite_t *)warn_data)

static void build_digits(void) {
    static uint8_t tmp_data[2 + 8 * 8];
    gfx_sprite_t *tmp = (gfx_sprite_t *)tmp_data;
    gfx_SetMonospaceFont(8);
    gfx_SetTextBGColor(C_HUDBG);
    gfx_SetTextTransparentColor(C_TRANSP);
    for (int i = 0; i < 11; i++) {
        for (int big = 0; big < 2; big++) {
            if (big && i == 10) break;
            gfx_SetColor(C_HUDBG);
            gfx_FillRectangle_NoClip(0, 0, 8, 8);
            gfx_SetTextFGColor(big ? C_WHITE : C_YELLOW);
            gfx_SetTextXY(0, 0);
            gfx_PrintChar(i < 10 ? (char)('0' + i) : 'x');
            gfx_sprite_t *dst = big ? tmp : DIG_SM(i);
            dst->width = 8;
            dst->height = 8;
            gfx_GetSprite(dst, 0, 0);
            if (big) {
                DIG_BIG(i)->width = 16;
                DIG_BIG(i)->height = 16;
                gfx_ScaleSprite(tmp, DIG_BIG(i));
            }
        }
    }
    gfx_SetMonospaceFont(0);
    gfx_SetTextBGColor(255);
    gfx_SetTextTransparentColor(255);
    /* chase warning banner */
    int w = (int)gfx_GetStringWidth("! WATCH OUT !") + 8;
    if (w > 112) w = 112;
    gfx_SetColor(C_HUDBG);
    gfx_FillRectangle_NoClip(0, 0, w, 10);
    gfx_SetTextFGColor(C_DRONE_EYE);
    gfx_PrintStringXY("! WATCH OUT !", 4, 1);
    WARN_SPR->width = (uint8_t)w;
    WARN_SPR->height = 10;
    gfx_GetSprite(WARN_SPR, 0, 0);
}

/* right-aligned number ending at x (exclusive) */
static void hud_number(uint32_t v, uint8_t min_digits, int x, int y, bool big) {
    char buf[12];
    u32_to_str(v, buf, min_digits);
    int w = big ? 16 : 8;
    int n = 0;
    while (buf[n]) n++;
    x -= n * w;
    for (int i = 0; i < n; i++, x += w)
        gfx_Sprite_NoClip(big ? DIG_BIG(buf[i] - '0') : DIG_SM(buf[i] - '0'), x, y);
}

/* What each buffer's HUD shows, so an undamaged HUD only repaints changed digits. */
static char hud_score[2][8];
static uint32_t hud_coins[2];
static uint8_t hud_mult[2];

static void draw_hud(void) {
#ifdef SHOW_FPS
    char buf[12];
#endif
    uint8_t b;
    bool full = render_hud_damaged(&b);
    if (full) {
        /* pause button (top left) and the score / coin boxes */
        gfx_SetColor(C_HUDBLUE);
        gfx_FillRectangle_NoClip(4, 4, 16, 16);
        gfx_SetColor(C_HUDBLUE_LT);
        gfx_Rectangle_NoClip(4, 4, 16, 16);
        gfx_SetColor(C_WHITE);
        gfx_FillRectangle_NoClip(9, 8, 2, 8);
        gfx_FillRectangle_NoClip(13, 8, 2, 8);
        panel_draw(218, 4, 98, 22);
        memset(hud_score[b], 0, sizeof(hud_score[b]));
        hud_mult[b] = 0xFF;
        hud_coins[b] = 0xFFFFFFFF;
    }
    /* score (6 digits, 2x): only the digits that changed */
    char sbuf[12];
    u32_to_str(g.score > 999999 ? 999999 : g.score, sbuf, 6);
    for (int i = 0; i < 6; i++) {
        if (sbuf[i] == hud_score[b][i]) continue;
        gfx_Sprite_NoClip(DIG_BIG(sbuf[i] - '0'), 219 + i * 16, 7);
        hud_score[b][i] = sbuf[i];
    }
    /* multiplier badge */
    uint8_t m = pl.power[PW_MULT] ? 2 : 1;
    if (m != hud_mult[b]) {
        gfx_SetColor(m == 2 ? C_MULT : C_HUDBLUE);
        gfx_FillRectangle_NoClip(194, 7, 20, 16);
        gfx_Sprite_NoClip(DIG_SM(10), 196, 11);
        gfx_Sprite_NoClip(DIG_SM(m), 204, 11);
        hud_mult[b] = m;
    }
    /* coins (under the score) */
    if (g.coins != hud_coins[b]) {
        panel_draw(256, 28, 60, 14);
        gfx_TransparentSprite_NoClip(spr_coin, 259, 30);
        hud_number(g.coins, 1, 313, 31, false);
        hud_coins[b] = g.coins;
    }
    /* power-up timers (left, under the pause button) */
    int y = 24;
    for (int i = 0; i < PW_COUNT; i++) {
        if (!pl.power[i]) continue;
        unsigned int total = i == PW_SHIELD ? 2 * POWER_TIME : POWER_TIME;
        panel(4, y, 64, 16);
        gfx_TransparentSprite_NoClip(hud_icons[i], 6, y + 2);
        gfx_SetColor(hud_cols[i]);
        gfx_FillRectangle_NoClip(20, y + 5, (pl.power[i] * 44u) / total + 1, 6);
        y += 18;
    }
    /* chaser warning */
    if (pl.chase && g.state == ST_PLAY && (g.frame & 8)) {
        int x = 160 - WARN_SPR->width / 2;
        render_mark(x, 30, x + WARN_SPR->width - 1, 39);
        gfx_Sprite_NoClip(WARN_SPR, x, 30);
    }
#ifdef SHOW_FPS
    /* debug overlay: average / worst fps (last 32 frames), worst fps ever, then per-stage
     * times in 0.1 ms. Text is slow, so it is only drawn on the two frames (one per
     * buffer) after the stats change; dirty rects stop above it in SHOW_FPS builds. */
#ifdef NO_OVERLAY
    return;   /* benchmark builds: stats are read from dbg_stats instead */
#endif
    if (win_n >= 2) return;
    gfx_SetColor(C_HUDBG);
    gfx_FillRectangle_NoClip(0, 212, 320, 28);
    for (int i = 0; i < 6; i++) {
        u32_to_str((worst_st[i] * 1250u) >> 12, buf, 2);   /* ticks -> 0.1 ms */
        gfx_PrintStringXY(buf, 66 + i * 30, 215);
    }
    u32_to_str((worst_iv * 125u) >> 12, buf, 2);
    gfx_PrintStringXY(buf, 2, 215);
    u32_to_str(worst_pd, buf, 1);
    gfx_PrintStringXY(buf, 250, 215);
    gfx_SetTextFGColor(C_GREEN);
    u32_to_str(fps_avg, buf, 2);
    gfx_PrintStringXY(buf, 2, 229);
    u32_to_str(fps_lo, buf, 2);
    gfx_PrintStringXY(buf, 22, 229);
    u32_to_str(fps_worst, buf, 2);
    gfx_PrintStringXY(buf, 42, 229);
    for (int i = 0; i < 6; i++) {
        u32_to_str(prof_ms[i], buf, 2);
        gfx_PrintStringXY(buf, 66 + i * 30, 229);
    }
#ifdef AUTOPLAY
    extern unsigned int runs_dbg;
    u32_to_str(runs_dbg, buf, 1);
    gfx_PrintStringXY("r", 290, 229);
    gfx_PrintStringXY(buf, 300, 229);
#endif
#endif
}

static void draw_chaser(void) {
    /* the drone hovers behind the player while chasing; during a crash it swoops in */
    int s = S_PZ;
    int px = proj_x(pl.px, s);
    if (g.state == ST_CRASH || g.state == ST_OVER) {
        int t = g.timer > 20 ? 20 : g.timer;
        render_drone(px + 30, 238 - t * 3 - ((g.frame & 8) ? 2 : 0));
    } else if (pl.chase) {
        int rise = pl.chase > CHASE_TIME - 20 ? CHASE_TIME - pl.chase : 20;
        if (pl.chase < 20) rise = pl.chase;
        render_drone(px - 26, 252 - rise * 2 + ((g.frame & 8) ? 2 : 0));
    }
}

/* ------------------------------------------------------------------------ */
/* Input                                                                     */
/* ------------------------------------------------------------------------ */

static uint8_t prev_keys;
#ifdef AUTOPLAY
unsigned int runs_dbg;
#endif

static uint8_t read_keys(uint8_t *pressed) {
    kb_Scan();
    uint8_t k = 0;
    kb_key_t arrows = kb_Data[7];
    kb_key_t n4 = kb_Data[4];               /* numpad 5/8 column */
    if ((arrows & kb_Left) || (kb_Data[3] & kb_4)) k |= IN_LEFT;
    if ((arrows & kb_Right) || (kb_Data[5] & kb_6)) k |= IN_RIGHT;
    if ((arrows & kb_Up) || (kb_Data[1] & kb_2nd) || (n4 & kb_8)) k |= IN_UP;
    if ((arrows & kb_Down) || (kb_Data[2] & kb_Alpha) || (n4 & kb_5)) k |= IN_DOWN;
    *pressed = k & ~prev_keys;
    prev_keys = k;
    return k;
}

static bool key_clear(void) { return kb_Data[6] & kb_Clear; }
static bool key_start(void) { return (kb_Data[6] & kb_Enter) || (kb_Data[1] & kb_2nd); }
static bool key_pause(void) { return kb_Data[1] & (kb_Mode | kb_Del); }

static void wait_release(void) {
    do kb_Scan(); while (kb_Data[1] | kb_Data[2] | kb_Data[3] | kb_Data[4] | kb_Data[5] | kb_Data[6] | kb_Data[7]);
}

/* ------------------------------------------------------------------------ */
/* Screens                                                                   */
/* ------------------------------------------------------------------------ */

static void draw_title(void) {
    char buf[16];
    panel(40, 30, 240, 84);
    gfx_SetTextScale(3, 3);
    text_center("RAIL DASH", 40, C_YELLOW);
    gfx_SetTextScale(1, 1);
    text_center("dodge - jump - roll - run!", 72, C_WHITE);
    u32_to_str(g.best, buf, 1);
    gfx_SetTextFGColor(C_POST_GREY);
    gfx_PrintStringXY("BEST", 70, 92);
    gfx_SetTextFGColor(C_WHITE);
    gfx_PrintStringXY(buf, 104, 92);
    gfx_SetTextFGColor(C_POST_GREY);
    gfx_PrintStringXY("BANK", 180, 92);
    gfx_SetTextFGColor(C_YELLOW);
    u32_to_str(g.bank, buf, 1);
    gfx_PrintStringXY(buf, 214, 92);
    if (g.frame & 16) text_center("press [2nd] or [enter] to run", 128, C_WHITE);
    panel(20, 186, 280, 38);
    gfx_SetTextFGColor(C_WHITE);
    render_mark(20, 186, 299, 223);
    gfx_PrintStringXY("<  >  change lane     up/2nd  jump", 30, 192);
    gfx_PrintStringXY("down/alpha  roll      mode  pause", 30, 208);
#ifdef SHOW_FPS
    u32_to_str(init_cs, buf, 1);
    gfx_PrintStringXY("init cs", 30, 170);
    gfx_PrintStringXY(buf, 90, 170);
    render_mark(30, 170, 140, 180);
#endif
}

static void draw_over(void) {
    char buf[12];
    panel(60, 50, 200, 120);
    gfx_SetTextScale(2, 2);
    text_center(pl.chase ? "CAUGHT!" : "CRASHED!", 60, C_DRONE_EYE);
    gfx_SetTextScale(1, 1);
    gfx_SetTextFGColor(C_POST_GREY);
    gfx_PrintStringXY("SCORE", 80, 90);
    gfx_PrintStringXY("COINS", 80, 106);
    gfx_PrintStringXY("BEST", 80, 122);
    gfx_SetTextFGColor(C_WHITE);
    u32_to_str(g.score, buf, 1);
    gfx_PrintStringXY(buf, 140, 90);
    gfx_SetTextFGColor(C_YELLOW);
    u32_to_str(g.coins, buf, 1);
    gfx_PrintStringXY(buf, 140, 106);
    gfx_SetTextFGColor(C_WHITE);
    u32_to_str(g.best, buf, 1);
    gfx_PrintStringXY(buf, 140, 122);
    if (g.new_best && (g.frame & 8)) text_shadow("NEW!", 200, 122, C_GREEN);
    text_center("[2nd] run again  [clear] quit", 148, C_WHITE);
}

int main(void) {
    load_save();
    gfx_Begin();
    gfx_SetPalette(game_palette, sizeof(game_palette), 0);
    gfx_SetTransparentColor(C_TRANSP);
    gfx_SetTextTransparentColor(255);
    gfx_SetTextBGColor(255);
#ifdef SHOW_FPS
    clock_t init_t0 = clock();
#endif
    if (!render_init()) {
        /* the background image needs a 52 KB temporary RAM variable */
        gfx_SetDrawScreen();
        gfx_FillScreen(C_HUDBG);
        gfx_SetTextFGColor(C_WHITE);
        gfx_PrintStringXY("Rail Dash needs 53 KB of free RAM.", 24, 100);
        gfx_PrintStringXY("Archive or delete some variables.", 24, 116);
        while (!os_GetCSC());
        gfx_End();
        return 0;
    }
    gfx_SetDrawBuffer();
    build_digits();
    render_invalidate();
#ifdef SHOW_FPS
    init_cs = (unsigned int)(((uint32_t)(clock() - init_t0) * 100u) / CLOCKS_PER_SEC);
#endif
#ifdef AUTOPLAY
    rnd_seed(12345);   /* reproducible soak / benchmark runs */
#else
    rnd_seed(*(volatile uint32_t *)0xF30000 ^ (uint32_t)clock());  /* RTC seconds/minutes/hours */
#endif

    g.state = ST_TITLE;
    world_reset(0, false);
    memset(&pl, 0, sizeof(pl));
    pl.lane = 1;
    pl.grounded = true;
    int title_d = 0;
    wait_release();

    bool running = true;

    /* Game logic runs at a fixed 30 Hz; rendering takes whatever is left. When a frame
     * takes longer than 1/30 s, two logic steps run before the next render, so the game
     * speed doesn't depend on how busy the screen is (unless frames take over 66 ms; a
     * third catch-up step only made the next frame slow too). */
    clock_t last = clock();
    unsigned int acc = 0;
    while (running) {
        clock_t start;
        do start = clock(); while ((unsigned int)(start - last) + acc < FRAME_TICKS);
        acc += (unsigned int)(start - last);
        last = start;
        uint8_t steps = 0;
        while (acc >= FRAME_TICKS && steps < 2) { acc -= FRAME_TICKS; steps++; }
        if (acc >= FRAME_TICKS) acc = 0;   /* drop backlog after a long stall */
        uint8_t start_state = g.state;
#ifdef SHOW_FPS
        prof_last = start;
#endif
        (void)start_state;
        uint8_t pressed;
        read_keys(&pressed);
        g.frame++;

        switch (g.state) {
            case ST_TITLE:
                title_d += 10;
                pl.anim += 3;
                render_scene(title_d - PZ, true);
                draw_title();
#if defined(AUTOPLAY) || defined(TESTSCENE)
                if (g.frame > 20) {     /* headless test builds start on their own */
#else
                if (key_start()) {
#endif
                    game_new_run();
                    g.state = ST_PLAY;
                    wait_release();
                    prev_keys = 0xFF;
                }
                if (key_clear()) running = false;
                break;

            case ST_PLAY:
                for (uint8_t st = 0; st < steps && g.state == ST_PLAY; st++) {
#ifdef AUTOPLAY
                    /* the bot decides every logic step, so a soak run follows the same
                     * path whatever the frame rate (comparable benchmarks) */
                    PROF_MARK(0);
                    pressed = autoplay_input();
                    PROF_MARK(6);
                    game_step(pressed);
#else
                    game_step(st ? 0 : pressed);
#endif
                    if (st) g.frame++;
                }
                render_scene(g.pd - PZ, true);
                draw_chaser();
                draw_hud();
                if (key_pause()) { g.state = ST_PAUSE; wait_release(); }
                if (key_clear()) running = false;
                break;

            case ST_PAUSE:
                render_scene(g.pd - PZ, true);
                draw_hud();
                panel(100, 96, 120, 40);
                text_center("PAUSED", 104, C_YELLOW);
                text_center("[2nd] resume", 120, C_WHITE);
                if (key_start()) { g.state = ST_PLAY; wait_release(); prev_keys = 0xFF; }
                if (key_clear()) running = false;
                break;

            case ST_CRASH:
                for (uint8_t st = 0; st < steps; st++) game_crash_step();
                render_scene(g.pd - PZ, true);
                draw_chaser();
                draw_hud();
                if (g.timer >= 36) {
                    g.bank += g.coins;
                    if (g.score > g.best) { g.best = g.score; g.new_best = true; }
                    write_save();
                    g.state = ST_OVER;
                    g.timer = 0;
                    wait_release();
                }
                break;

            case ST_OVER:
                render_scene(g.pd - PZ, true);
                draw_chaser();
                draw_over();
#ifdef AUTOPLAY
                if (g.timer++ > 20) { runs_dbg++; game_new_run(); g.state = ST_PLAY; }
#else
                if (key_start()) {
                    game_new_run();
                    g.state = ST_PLAY;
                    wait_release();
                    prev_keys = 0xFF;
                }
#endif
                if (key_clear()) running = false;
                break;
        }

        frame_ticks = (unsigned int)(clock() - start);
#ifdef SHOW_FPS
        PROF_MARK(5);
#endif
#ifdef SHOW_FPS
        if (g.state == ST_PLAY && start_state == ST_PLAY) {
            if (frame_ticks > max_ticks) max_ticks = frame_ticks;
            sum_ticks += frame_ticks;
            if (++n_ticks == 64) {
                avg_ms = (unsigned int)(((uint32_t)sum_ticks * 125u) >> 18);
                sum_ticks = n_ticks = 0;
            }
        }
        {
            clock_t now = clock();
            unsigned int iv = (unsigned int)(now - last_swap);
            last_swap = now;
            unsigned int st[6];
            for (int i = 0; i < 6; i++) { st[i] = prof_acc[i] - prof_snap[i]; prof_snap[i] = prof_acc[i]; }
            if (g.state == ST_PLAY && start_state == ST_PLAY && g.frame > 40) {
                if (iv > worst_iv) {
                    worst_iv = iv;
                    worst_pd = (unsigned int)g.pd;
                    dbg_stats.worst_ms = (uint16_t)((iv * 125u) >> 12);
                    dbg_stats.worst_pd = (uint16_t)worst_pd;
                    for (int i = 0; i < 6; i++) {
                        worst_st[i] = st[i];
                        dbg_stats.worst_st[i] = (uint16_t)((st[i] * 1250u) >> 12);
                    }
                }
                {
                    unsigned int ms = (iv * 125u) >> 12;
                    dbg_stats.hist[ms > 63 ? 63 : ms]++;
                    if (ms > 40) {
                        dbg_stats.slow_n++;
                        for (int i = 0; i < 6; i++) dbg_stats.slow_st[i] += (st[i] * 1250u) >> 12;
                    }
#ifdef FREEZE_SLOW
                    /* debug: stop on the first slow frame so a screenshot shows it */
                    if (ms > FREEZE_SLOW && g.pd > FREEZE_D) { gfx_SwapDraw(); for (;;) ; }
#endif
                }
                win_sum += iv;
                if (iv > win_max) win_max = iv;
                if (++win_n == 32) {
                    fps_avg = (unsigned int)(((uint32_t)CLOCKS_PER_SEC * 32 + win_sum / 2) / win_sum);
                    fps_lo = (unsigned int)(((uint32_t)CLOCKS_PER_SEC + win_max / 2) / win_max);
                    if (fps_lo < fps_worst) fps_worst = fps_lo;
                    win_sum = win_max = win_n = 0;
                    for (int i = 0; i < 6; i++) {
                        prof_ms[i] = (unsigned int)(((uint32_t)prof_acc[i] * 10000u / CLOCKS_PER_SEC) / 32);
                        dbg_stats.avg_st[i] = (uint16_t)prof_ms[i];
                        prof_acc[i] = 0;
                        prof_snap[i] = 0;
                    }
                }
            }
        }
#endif
        gfx_SwapDraw();
    }

    gfx_End();
    render_free();
    return 0;
}
