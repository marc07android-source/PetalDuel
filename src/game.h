#ifndef GAME_H
#define GAME_H
#include <stdint.h>

typedef struct { float x, y, z; } V3;

/* ---- input (filled by the platform layer, 60 Hz) ---- */
enum {
    BTN_CROSS = 1 << 0, BTN_CIRCLE = 1 << 1, BTN_SQUARE = 1 << 2, BTN_TRI = 1 << 3,
    BTN_L = 1 << 4, BTN_R = 1 << 5, BTN_UP = 1 << 6, BTN_DOWN = 1 << 7,
    BTN_LEFT = 1 << 8, BTN_RIGHT = 1 << 9, BTN_START = 1 << 10, BTN_SELECT = 1 << 11
};
typedef struct {
    unsigned held, pressed, released;
    float sx, sy;               /* analog stick, -1..1, sx right, sy up */
} Input;

/* ---- renderer interface (implemented by psp_main.c and host/host_gfx.c) ---- */
enum { GM_SKY, GM_SOLID, GM_ALPHA, GM_ADD, GM_HUD };
#define SCR_W 480
#define SCR_H 272
void gfx_begin(void);
void gfx_camera(V3 eye, V3 target, float fov_deg);
void gfx_fog(uint32_t color, float nearz, float farz);
void gfx_mode(int mode);                                  /* where the next triangles go */
void gfx_tri(V3 a, V3 b, V3 c, uint32_t ca, uint32_t cb, uint32_t cc);   /* world space, ABGR */
void gfx_quad2d(float x0, float y0, uint32_t c0, float x1, float y1, uint32_t c1,
                float x2, float y2, uint32_t c2, float x3, float y3, uint32_t c3); /* screen px */
void gfx_end(void);

/* ---- game ---- */
void game_init(void);
void game_update(const Input *in);
void game_draw(void);

typedef struct {
    int nphases, scene, phase, pstate, bstate, batk, bstep, flasks, fpflasks, riposte_ready, rotted;
    float php, pmax, pst, pfp, pinv, rot, bhp, bhpmax, px, pz, bx, bz, dist, hit_in, bposs;
    int hit_parry;
    unsigned long frames;
    int dodged, parried, blocked, hits_taken, hits_landed;
} GameInfo;
void game_info(GameInfo *gi);
void game_set_difficulty(int d);   /* 0 normal .. 6 apocalypse (see DF[] in game.c) */
int game_get_difficulty(void);
void game_debug_start(int phase);   /* tests only: start a duel straight in a given phase */
void game_debug_hurt_boss(float dmg);
void game_debug_god(int on);
#endif
