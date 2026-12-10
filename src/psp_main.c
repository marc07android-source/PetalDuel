/* PETAL DUEL - PSP platform layer: GU renderer, controller, exit callback. */
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspctrl.h>
#include <pspgu.h>
#include <pspgum.h>
#include <string.h>
#include <stdint.h>
#include "game.h"

PSP_MODULE_INFO("PetalDuel", PSP_MODULE_USER, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | THREAD_ATTR_VFPU);

#define BUF_W 512
static unsigned int __attribute__((aligned(16))) list[262144];

typedef struct { uint32_t c; float x, y, z; } Vtx3;
typedef struct { uint32_t c; int16_t x, y, z, pad; } Vtx2;

#define MAX3 { 4500, 20000, 6000, 10000 }
static const int cap3[4] = MAX3;                 /* triangles per 3D pass */
#define CAP2 6000                                /* HUD triangles */
static Vtx3 __attribute__((aligned(16))) v_sky[4500 * 3];
static Vtx3 __attribute__((aligned(16))) v_solid[20000 * 3];
static Vtx3 __attribute__((aligned(16))) v_alpha[6000 * 3];
static Vtx3 __attribute__((aligned(16))) v_add[10000 * 3];
static Vtx2 __attribute__((aligned(16))) v_hud[CAP2 * 3];
static Vtx3 *buf3[4] = { v_sky, v_solid, v_alpha, v_add };
static int n3[4], n2, cur_mode;
static V3 g_eye, g_tgt;
static float g_fov = 56.0f;
static uint32_t g_fogc = 0xFF8296EE;
static float g_fogn = 40, g_fogf = 380;

/* ---------------- renderer interface ---------------- */
void gfx_begin(void) { n3[0] = n3[1] = n3[2] = n3[3] = 0; n2 = 0; cur_mode = GM_SOLID; }
void gfx_camera(V3 eye, V3 target, float fov) { g_eye = eye; g_tgt = target; g_fov = fov; }
void gfx_fog(uint32_t c, float n, float f) { g_fogc = c; g_fogn = n; g_fogf = f; }
void gfx_mode(int m) { cur_mode = m; }
void gfx_tri(V3 a, V3 b, V3 c, uint32_t ca, uint32_t cb, uint32_t cc) {
    if (cur_mode >= GM_HUD) return;
    if (n3[cur_mode] >= cap3[cur_mode]) return;
    Vtx3 *v = buf3[cur_mode] + n3[cur_mode] * 3;
    v[0].c = ca; v[0].x = a.x; v[0].y = a.y; v[0].z = a.z;
    v[1].c = cb; v[1].x = b.x; v[1].y = b.y; v[1].z = b.z;
    v[2].c = cc; v[2].x = c.x; v[2].y = c.y; v[2].z = c.z;
    n3[cur_mode]++;
}
static void hv(Vtx2 *v, float x, float y, uint32_t c) {
    v->c = c; v->x = (int16_t)(x + 0.5f); v->y = (int16_t)(y + 0.5f); v->z = 0; v->pad = 0;
}
void gfx_quad2d(float x0, float y0, uint32_t c0, float x1, float y1, uint32_t c1,
                float x2, float y2, uint32_t c2, float x3, float y3, uint32_t c3) {
    if (n2 + 2 > CAP2) return;
    Vtx2 *v = v_hud + n2 * 3;
    hv(v + 0, x0, y0, c0); hv(v + 1, x1, y1, c1); hv(v + 2, x2, y2, c2);
    hv(v + 3, x0, y0, c0); hv(v + 4, x2, y2, c2); hv(v + 5, x3, y3, c3);
    n2 += 2;
}

void gfx_end(void) {
    sceKernelDcacheWritebackAll();
    sceGuStart(GU_DIRECT, list);
    sceGuClearColor(0xFF000000);
    sceGuClearDepth(0);
    sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);

    sceGumMatrixMode(GU_PROJECTION);
    sceGumLoadIdentity();
    sceGumPerspective(g_fov, 480.0f / 272.0f, 0.3f, 600.0f);
    sceGumMatrixMode(GU_VIEW);
    sceGumLoadIdentity();
    {
        ScePspFVector3 e = { g_eye.x, g_eye.y, g_eye.z }, t = { g_tgt.x, g_tgt.y, g_tgt.z }, u = { 0, 1, 0 };
        sceGumLookAt(&e, &t, &u);
    }
    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();

    const int fmt3 = GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D;
    /* 0: sky, no depth, no fog */
    sceGuDisable(GU_DEPTH_TEST); sceGuDepthMask(GU_TRUE); sceGuDisable(GU_BLEND); sceGuDisable(GU_FOG);
    if (n3[0]) sceGumDrawArray(GU_TRIANGLES, fmt3, n3[0] * 3, 0, v_sky);
    /* 1: solid, depth write, fog */
    sceGuEnable(GU_DEPTH_TEST); sceGuDepthMask(GU_FALSE);
    sceGuFog(g_fogn, g_fogf, g_fogc); sceGuEnable(GU_FOG);
    if (n3[1]) sceGumDrawArray(GU_TRIANGLES, fmt3, n3[1] * 3, 0, v_solid);
    /* 2: alpha blended, no depth write, fog */
    sceGuDepthMask(GU_TRUE);
    sceGuEnable(GU_BLEND); sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    if (n3[2]) sceGumDrawArray(GU_TRIANGLES, fmt3, n3[2] * 3, 0, v_alpha);
    /* 3: additive light, no fog */
    sceGuDisable(GU_FOG);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0xFFFFFFFF);
    if (n3[3]) sceGumDrawArray(GU_TRIANGLES, fmt3, n3[3] * 3, 0, v_add);
    /* 4: HUD in screen pixels */
    sceGuDisable(GU_DEPTH_TEST);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    if (n2) sceGuDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_2D, n2 * 3, 0, v_hud);
    sceGuDepthMask(GU_FALSE);

    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuSwapBuffers();
}

/* ---------------- system ---------------- */
static int exit_cb(int a1, int a2, void *c) { (void)a1; (void)a2; (void)c; sceKernelExitGame(); return 0; }
static int cb_thread(SceSize args, void *argp) {
    (void)args; (void)argp;
    int id = sceKernelCreateCallback("exit", exit_cb, NULL);
    sceKernelRegisterExitCallback(id);
    sceKernelSleepThreadCB();
    return 0;
}
static void setup_callbacks(void) {
    int t = sceKernelCreateThread("cb", cb_thread, 0x11, 0xFA0, 0, 0);
    if (t >= 0) sceKernelStartThread(t, 0, 0);
}

static void gu_setup(void) {
    sceGuInit();
    sceGuStart(GU_DIRECT, list);
    sceGuDrawBuffer(GU_PSM_8888, (void *)0, BUF_W);
    sceGuDispBuffer(480, 272, (void *)0x88000, BUF_W);
    sceGuDepthBuffer((void *)0x110000, BUF_W);
    sceGuOffset(2048 - 240, 2048 - 136);
    sceGuViewport(2048, 2048, 480, 272);
    sceGuDepthRange(0xC350, 0x2710);
    sceGuScissor(0, 0, 480, 272);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDepthFunc(GU_GEQUAL);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuShadeModel(GU_SMOOTH);
    sceGuDisable(GU_CULL_FACE);
    sceGuEnable(GU_CLIP_PLANES);
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);
}

int main(void) {
    setup_callbacks();
    gu_setup();
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
    game_init();

    unsigned prev = 0;
    for (;;) {
        SceCtrlData pad;
        sceCtrlPeekBufferPositive(&pad, 1);
        unsigned h = 0;
        if (pad.Buttons & PSP_CTRL_CROSS) h |= BTN_CROSS;
        if (pad.Buttons & PSP_CTRL_CIRCLE) h |= BTN_CIRCLE;
        if (pad.Buttons & PSP_CTRL_SQUARE) h |= BTN_SQUARE;
        if (pad.Buttons & PSP_CTRL_TRIANGLE) h |= BTN_TRI;
        if (pad.Buttons & PSP_CTRL_LTRIGGER) h |= BTN_L;
        if (pad.Buttons & PSP_CTRL_RTRIGGER) h |= BTN_R;
        if (pad.Buttons & PSP_CTRL_UP) h |= BTN_UP;
        if (pad.Buttons & PSP_CTRL_DOWN) h |= BTN_DOWN;
        if (pad.Buttons & PSP_CTRL_LEFT) h |= BTN_LEFT;
        if (pad.Buttons & PSP_CTRL_RIGHT) h |= BTN_RIGHT;
        if (pad.Buttons & PSP_CTRL_START) h |= BTN_START;
        if (pad.Buttons & PSP_CTRL_SELECT) h |= BTN_SELECT;
        Input in;
        in.held = h; in.pressed = h & ~prev; in.released = prev & ~h;
        in.sx = ((float)pad.Lx - 128.0f) / 127.0f;
        in.sy = -((float)pad.Ly - 128.0f) / 127.0f;
        prev = h;
        game_update(&in);
        game_draw();            /* gfx_end() waits for vblank and flips */
    }
    return 0;
}
