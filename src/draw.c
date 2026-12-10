/* PETAL DUEL - rendering. Low-poly, Gouraud-shaded, sunset-lit arena in the spirit of
   early-PlayStation-era arcade racers: saturated colours, hard gradients, hazy distance. */
#include "internal.h"

#define COL(r, g, b) (0xFF000000u | ((uint32_t)(b) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(r))
#define FOV 56.0f
#define FOG_COL COL(238, 150, 130)

/* ------------------------------------------------------------ colour helpers */
static uint32_t cmul(uint32_t c, float f) {
    float r = (float)(c & 255) * f, g = (float)((c >> 8) & 255) * f, b = (float)((c >> 16) & 255) * f;
    if (r > 255) r = 255;
    if (g > 255) g = 255;
    if (b > 255) b = 255;
    return (c & 0xFF000000u) | ((uint32_t)b << 16) | ((uint32_t)g << 8) | (uint32_t)r;
}
static uint32_t cmix(uint32_t a, uint32_t b, float t) {
    t = sat(t);
    float ar = a & 255, ag = (a >> 8) & 255, ab = (a >> 16) & 255, br = b & 255, bg = (b >> 8) & 255, bb = (b >> 16) & 255;
    return COL((int)(ar + (br - ar) * t), (int)(ag + (bg - ag) * t), (int)(ab + (bb - ab) * t));
}
static uint32_t calpha(uint32_t c, float a) { return (c & 0x00FFFFFFu) | ((uint32_t)(sat(a) * 255.0f) << 24); }
static V3 v3(float x, float y, float z) { V3 v = {x, y, z}; return v; }
static V3 vadd(V3 a, V3 b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
static V3 vsub(V3 a, V3 b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
static V3 vmul(V3 a, float s) { return v3(a.x * s, a.y * s, a.z * s); }
static float vdot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static V3 vcross(V3 a, V3 b) { return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
static V3 vnorm(V3 a) { float l = sqrtf(vdot(a, a)); return l > 1e-6f ? vmul(a, 1.0f / l) : v3(0, 1, 0); }

/* ------------------------------------------------------------ camera */
static V3 g_eye, g_tgt, g_f, g_r, g_u;
void camera_basis(V3 *f, V3 *r, V3 *u) { *f = g_f; *r = g_r; *u = g_u; }
static void setup_cam(void) {
    float sh = shake * 0.35f;
    g_eye = cam_eye;
    g_eye.x += sinf(gtime * 83.0f) * sh; g_eye.y += sinf(gtime * 71.0f + 1.0f) * sh; g_eye.z += sinf(gtime * 59.0f + 2.0f) * sh;
    g_tgt = cam_tgt;
    g_f = vnorm(vsub(g_tgt, g_eye));
    g_r = vnorm(vcross(g_f, v3(0, 1, 0)));
    g_u = vcross(g_r, g_f);
}
int project_pt(V3 p, float *sx, float *sy) {
    V3 rel = vsub(p, g_eye);
    float z = vdot(rel, g_f);
    if (z < 0.3f) return 0;
    float fl = (SCR_H * 0.5f) / tanf(FOV * 0.5f * PI / 180.0f);
    *sx = SCR_W * 0.5f + vdot(rel, g_r) / z * fl;
    *sy = SCR_H * 0.5f - vdot(rel, g_u) / z * fl;
    return 1;
}

/* ------------------------------------------------------------ transform stack */
typedef struct { float r[9]; V3 t; } Xf;
static Xf stk[24];
static int sp;
static void x_reset(void) { sp = 0; memset(&stk[0], 0, sizeof(Xf)); stk[0].r[0] = stk[0].r[4] = stk[0].r[8] = 1; }
static void x_push(void) { stk[sp + 1] = stk[sp]; sp++; }
static void x_pop(void) { sp--; }
static V3 x_pt(V3 p) {
    const Xf *m = &stk[sp];
    return v3(m->r[0] * p.x + m->r[1] * p.y + m->r[2] * p.z + m->t.x,
              m->r[3] * p.x + m->r[4] * p.y + m->r[5] * p.z + m->t.y,
              m->r[6] * p.x + m->r[7] * p.y + m->r[8] * p.z + m->t.z);
}
static V3 x_dir(V3 p) {
    const Xf *m = &stk[sp];
    return vnorm(v3(m->r[0] * p.x + m->r[1] * p.y + m->r[2] * p.z,
                    m->r[3] * p.x + m->r[4] * p.y + m->r[5] * p.z,
                    m->r[6] * p.x + m->r[7] * p.y + m->r[8] * p.z));
}
static void x_trans(float x, float y, float z) { stk[sp].t = x_pt(v3(x, y, z)); }
static void x_mul(const float *b) {
    float *a = stk[sp].r, o[9];
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++)
        o[i * 3 + j] = a[i * 3] * b[j] + a[i * 3 + 1] * b[3 + j] + a[i * 3 + 2] * b[6 + j];
    memcpy(a, o, sizeof o);
}
static void x_rotY(float a) { float c = cosf(a), s = sinf(a); float m[9] = {c, 0, s, 0, 1, 0, -s, 0, c}; x_mul(m); }
static void x_rotX(float a) { float c = cosf(a), s = sinf(a); float m[9] = {1, 0, 0, 0, c, -s, 0, s, c}; x_mul(m); }
static void x_rotZ(float a) { float c = cosf(a), s = sinf(a); float m[9] = {c, -s, 0, s, c, 0, 0, 0, 1}; x_mul(m); }
static void x_scale(float s) { for (int i = 0; i < 9; i++) stk[sp].r[i] *= s; }

/* ------------------------------------------------------------ lit primitives */
static float shade(V3 n) {
    static const V3 LD = {0.42f, 0.78f, 0.46f};
    float d = vdot(n, LD);
    float s = 0.44f + 0.56f * (d > 0 ? d : 0);
    if (n.y < -0.5f) s *= 0.78f;
    float h = d > 0 ? d : 0;
    h *= h; h *= h; h *= h;
    return s + 0.16f * h;
}
static void quad4(V3 a, V3 b, V3 c, V3 d, uint32_t ca, uint32_t cb, uint32_t cc, uint32_t cd) {
    gfx_tri(a, b, c, ca, cb, cc);
    gfx_tri(a, c, d, ca, cc, cd);
}
static void draw_box(float cx, float cy, float cz, float hx, float hy, float hz, uint32_t col) {
    static const int F[6][4] = {{1, 3, 7, 5}, {0, 4, 6, 2}, {2, 6, 7, 3}, {0, 1, 5, 4}, {4, 5, 7, 6}, {0, 2, 3, 1}};
    static const V3 N[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    V3 w[8]; float tint[8];
    for (int i = 0; i < 8; i++) {
        w[i] = x_pt(v3(cx + ((i & 1) ? hx : -hx), cy + ((i & 2) ? hy : -hy), cz + ((i & 4) ? hz : -hz)));
        tint[i] = (i & 2) ? 1.08f : 0.86f;
    }
    for (int f = 0; f < 6; f++) {
        V3 n = x_dir(N[f]);
        V3 ctr = vmul(vadd(w[F[f][0]], w[F[f][2]]), 0.5f);
        if (vdot(n, vsub(g_eye, ctr)) <= 0) continue;
        float s = shade(n);
        quad4(w[F[f][0]], w[F[f][1]], w[F[f][2]], w[F[f][3]],
              cmul(col, s * tint[F[f][0]]), cmul(col, s * tint[F[f][1]]), cmul(col, s * tint[F[f][2]]), cmul(col, s * tint[F[f][3]]));
    }
}
static void draw_frustum(float cx, float cy, float cz, float rb, float rt, float h, int n, uint32_t col) {
    V3 bot[16], top[16];
    if (n > 16) n = 16;
    for (int i = 0; i < n; i++) {
        float a = (float)i * TAU / n, c = cosf(a), s = sinf(a);
        bot[i] = x_pt(v3(cx + c * rb, cy, cz + s * rb));
        top[i] = x_pt(v3(cx + c * rt, cy + h, cz + s * rt));
    }
    for (int i = 0; i < n; i++) {
        int j = (i + 1) % n;
        float am = ((float)i + 0.5f) * TAU / n;
        V3 nl = x_dir(v3(cosf(am), (rb - rt) / h, sinf(am)));
        V3 ctr = vmul(vadd(bot[i], top[j]), 0.5f);
        if (vdot(nl, vsub(g_eye, ctr)) <= 0) continue;
        float s = shade(nl);
        quad4(bot[i], bot[j], top[j], top[i], cmul(col, s * 0.82f), cmul(col, s * 0.82f), cmul(col, s * 1.1f), cmul(col, s * 1.1f));
    }
    if (rt > 0.01f && rt <= rb + 0.001f) {
        V3 tc = x_pt(v3(cx, cy + h, cz));
        V3 up = x_dir(v3(0, 1, 0));
        if (vdot(up, vsub(g_eye, tc)) > 0) {
            uint32_t c = cmul(col, shade(up) * 1.1f);
            for (int i = 0; i < n; i++) gfx_tri(tc, top[i], top[(i + 1) % n], c, c, c);
        }
    }
}
static void draw_ball(float cx, float cy, float cz, float r, uint32_t col) {
    enum { LA = 4, LO = 8 };
    V3 p[LA + 1][LO]; uint32_t cc[LA + 1][LO];
    for (int i = 0; i <= LA; i++) {
        float phi = -PI * 0.5f + (float)i * PI / LA;
        for (int j = 0; j < LO; j++) {
            float th = (float)j * TAU / LO;
            V3 d = v3(cosf(th) * cosf(phi), sinf(phi), sinf(th) * cosf(phi));
            p[i][j] = x_pt(v3(cx + d.x * r, cy + d.y * r, cz + d.z * r));
            cc[i][j] = cmul(col, shade(x_dir(d)));
        }
    }
    for (int i = 0; i < LA; i++) for (int j = 0; j < LO; j++) {
        int k = (j + 1) % LO;
        quad4(p[i][j], p[i][k], p[i + 1][k], p[i + 1][j], cc[i][j], cc[i][k], cc[i + 1][k], cc[i + 1][j]);
    }
}
/* double-sided lit quad given in local space (a,b,c,d around the perimeter) */
static void draw_quad_l(V3 a, V3 b, V3 c, V3 d, uint32_t c0, uint32_t c1) {
    V3 wa = x_pt(a), wb = x_pt(b), wc = x_pt(c), wd = x_pt(d);
    V3 n = vnorm(vcross(vsub(wb, wa), vsub(wc, wa)));
    if (vdot(n, vsub(g_eye, wa)) < 0) n = vmul(n, -1);
    float s = shade(n);
    quad4(wa, wb, wc, wd, cmul(c0, s), cmul(c0, s), cmul(c1, s), cmul(c1, s));
}
static void draw_petal(float len, float wid, uint32_t root, uint32_t tip) {
    draw_quad_l(v3(0, 0, 0), v3(wid, len * 0.38f, 0), v3(0, len, 0), v3(-wid, len * 0.38f, 0), root, tip);
}

/* soft additive helpers (world space) */
static void glow(V3 c, float size, uint32_t col, float a) {
    gfx_mode(GM_ADD);
    V3 rr = vmul(g_r, size), uu = vmul(g_u, size);
    uint32_t in = calpha(col, a), out = calpha(col, 0);
    V3 pts[6];
    for (int i = 0; i < 6; i++) {
        float t = (float)i * TAU / 6.0f;
        pts[i] = vadd(c, vadd(vmul(rr, cosf(t)), vmul(uu, sinf(t))));
    }
    for (int i = 0; i < 6; i++) gfx_tri(c, pts[i], pts[(i + 1) % 6], in, out, out);
}
static void spark(V3 c, float size, uint32_t col) {
    gfx_mode(GM_ADD);
    V3 rr = vmul(g_r, size), uu = vmul(g_u, size);
    V3 a = vsub(vsub(c, rr), uu), b = vsub(vadd(c, rr), uu), d = vadd(vsub(c, rr), uu), e = vadd(vadd(c, rr), uu);
    gfx_tri(a, b, e, col, col, col);
    gfx_tri(a, e, d, col, col, col);
}
static void flat_ring(float r0, float r1, float y, int n, uint32_t col, float a) {
    gfx_mode(GM_ADD);
    uint32_t c = calpha(col, a);
    for (int i = 0; i < n; i++) {
        float a0 = (float)i * TAU / n, a1 = (float)(i + 1) * TAU / n;
        V3 p0 = v3(cosf(a0) * r0, y, sinf(a0) * r0), p1 = v3(cosf(a0) * r1, y, sinf(a0) * r1);
        V3 p2 = v3(cosf(a1) * r1, y, sinf(a1) * r1), p3 = v3(cosf(a1) * r0, y, sinf(a1) * r0);
        gfx_tri(p0, p1, p2, c, c, c); gfx_tri(p0, p2, p3, c, c, c);
    }
}
static void shadow(float x, float z, float r, float a) {
    gfx_mode(GM_ALPHA);
    uint32_t c = calpha(COL(30, 10, 40), a), e = calpha(COL(30, 10, 40), 0);
    for (int i = 0; i < 10; i++) {
        float a0 = (float)i * TAU / 10, a1 = (float)(i + 1) * TAU / 10;
        gfx_tri(v3(x, 0.05f, z), v3(x + cosf(a0) * r, 0.05f, z + sinf(a0) * r), v3(x + cosf(a1) * r, 0.05f, z + sinf(a1) * r), c, e, e);
    }
}

/* ------------------------------------------------------------ sky and scenery */
static uint32_t sky_col(float t) {
    static const struct { float t; uint8_t r, g, b; } K[] = {
        {0.00f, 238, 150, 130}, {0.08f, 252, 140, 110}, {0.22f, 226, 84, 138}, {0.45f, 130, 60, 160}, {0.75f, 52, 44, 130}, {1.0f, 18, 22, 76}};
    for (int i = 0; i < 5; i++)
        if (t <= K[i + 1].t) {
            float k = (t - K[i].t) / (K[i + 1].t - K[i].t);
            return COL((int)(K[i].r + (K[i + 1].r - K[i].r) * k), (int)(K[i].g + (K[i + 1].g - K[i].g) * k), (int)(K[i].b + (K[i + 1].b - K[i].b) * k));
        }
    return COL(18, 22, 76);
}
static void draw_sky(void) {
    gfx_mode(GM_SKY);
    enum { RI = 9, SG = 24 };
    V3 p[RI + 1][SG]; uint32_t c[RI + 1][SG];
    for (int i = 0; i <= RI; i++) {
        float e = -0.30f + (float)i * (PI * 0.5f + 0.30f) / RI;
        float t = e <= 0 ? 0 : powf(e / (PI * 0.5f), 0.7f);
        for (int j = 0; j < SG; j++) {
            float a = (float)j * TAU / SG;
            p[i][j] = vadd(g_eye, v3(cosf(e) * cosf(a) * 120, sinf(e) * 120, cosf(e) * sinf(a) * 120));
            c[i][j] = sky_col(t);
        }
    }
    for (int i = 0; i < RI; i++) for (int j = 0; j < SG; j++) {
        int k = (j + 1) % SG;
        quad4(p[i][j], p[i][k], p[i + 1][k], p[i + 1][j], c[i][j], c[i][k], c[i + 1][k], c[i + 1][j]);
    }
}
static void draw_far(void) {
    /* sun, haze and cloud streaks: additive, far away so mountains cover them */
    V3 sun = vadd(g_eye, vmul(vnorm(v3(-0.30f, 0.12f, 1.0f)), 320.0f));
    glow(sun, 150, COL(255, 120, 80), 0.45f);
    glow(sun, 70, COL(255, 190, 110), 0.7f);
    glow(sun, 30, COL(255, 245, 200), 1.0f);
    gfx_mode(GM_ADD);
    for (int i = 0; i < 9; i++) {
        float a = (float)i * 0.7f + 0.3f, e = 0.05f + 0.045f * (float)(i % 4);
        V3 dir = v3(cosf(a) * cosf(e), sinf(e), sinf(a) * cosf(e));
        V3 cp = vadd(g_eye, vmul(dir, 330.0f));
        V3 tan_ = vnorm(v3(-sinf(a), 0, cosf(a)));
        float w = 70.0f + 25.0f * (float)(i % 3), h = 4.0f + (float)(i % 2) * 2.5f;
        V3 t = vmul(tan_, w), u = v3(0, h, 0);
        uint32_t in = calpha(COL(255, 130, 140), 0.45f), out = calpha(COL(255, 130, 140), 0);
        gfx_tri(vsub(cp, t), vadd(cp, u), vadd(cp, t), out, in, out);
        gfx_tri(vsub(cp, t), vadd(cp, t), vsub(cp, u), out, out, out);
        gfx_tri(vsub(cp, t), vsub(cp, u), vadd(cp, t), out, out, out);
    }
    /* sun glitter on the sea */
    for (int i = 0; i < 6; i++) {
        V3 d = vnorm(v3(-0.30f, 0, 1.0f));
        float dist = 90.0f + (float)i * 38.0f;
        V3 cp = vadd(v3(g_eye.x, -15.8f, g_eye.z), vmul(d, dist));
        float w = 3.0f + (float)i * 1.4f, l = 9.0f + (float)i * 4.0f;
        V3 side = v3(d.z, 0, -d.x);
        uint32_t cc = calpha(COL(255, 200, 150), 0.22f);
        V3 a = vsub(vsub(cp, vmul(side, w)), vmul(d, l)), b = vsub(vadd(cp, vmul(side, w)), vmul(d, l));
        V3 e = vadd(vadd(cp, vmul(side, w)), vmul(d, l)), f = vadd(vsub(cp, vmul(side, w)), vmul(d, l));
        gfx_tri(a, b, e, cc, cc, cc); gfx_tri(a, e, f, cc, cc, cc);
    }
}
static void draw_backdrop(void) {
    gfx_mode(GM_SOLID);
    /* sea */
    V3 ctr = v3(g_eye.x, -16.0f, g_eye.z);
    uint32_t sc = COL(40, 80, 150);
    for (int i = 0; i < 16; i++) {
        float a0 = (float)i * TAU / 16, a1 = (float)(i + 1) * TAU / 16;
        gfx_tri(ctr, vadd(ctr, v3(cosf(a0) * 500, 0, sinf(a0) * 500)), vadd(ctr, v3(cosf(a1) * 500, 0, sinf(a1) * 500)), sc, sc, sc);
    }
    /* distant crags */
    x_reset();
    for (int i = 0; i < 16; i++) {
        float a = (float)i * TAU / 16 + 0.2f * sinf((float)i * 3.1f);
        float r = 235.0f + 25.0f * sinf((float)i * 1.7f), h = 38.0f + 30.0f * (0.5f + 0.5f * sinf((float)i * 2.3f));
        x_push(); x_trans(cosf(a) * r, -16.0f, sinf(a) * r);
        draw_frustum(0, 0, 0, 26.0f + 8.0f * sinf((float)i), 1.5f, h + 16.0f, 5, COL(110, 70, 150));
        x_pop();
    }
    /* island cliff under the arena */
    draw_frustum(0, -16.0f, 0, 12.0f, 26.8f, 16.0f, 16, COL(120, 78, 100));
}
static void draw_arena(void) {
    gfx_mode(GM_SOLID);
    x_reset();
    static const float R[6] = {0, 4.5f, 9.0f, 14.5f, 20.0f, 26.0f};
    const int SEG = 24;
    uint32_t ca = COL(232, 206, 178), cb = COL(218, 182, 172);
    for (int i = 1; i < 6; i++) {
        for (int j = 0; j < SEG; j++) {
            float a0 = (float)j * TAU / SEG, a1 = (float)(j + 1) * TAU / SEG;
            uint32_t base = ((i + j) & 1) ? ca : cb;
            float v0 = 1.05f - 0.30f * (R[i - 1] / 26.0f), v1 = 1.05f - 0.30f * (R[i] / 26.0f);
            V3 p00 = v3(cosf(a0) * R[i - 1], 0, sinf(a0) * R[i - 1]), p01 = v3(cosf(a1) * R[i - 1], 0, sinf(a1) * R[i - 1]);
            V3 p10 = v3(cosf(a0) * R[i], 0, sinf(a0) * R[i]), p11 = v3(cosf(a1) * R[i], 0, sinf(a1) * R[i]);
            if (i == 1) gfx_tri(p00, p10, p11, cmul(base, v0), cmul(base, v1), cmul(base, v1));
            else quad4(p00, p10, p11, p01, cmul(base, v0), cmul(base, v1), cmul(base, v1), cmul(base, v0));
        }
    }
    /* low parapet, inner face and top */
    uint32_t wc = COL(196, 130, 150);
    for (int j = 0; j < SEG; j++) {
        float a0 = (float)j * TAU / SEG, a1 = (float)(j + 1) * TAU / SEG;
        V3 i0 = v3(cosf(a0) * 26.0f, 0, sinf(a0) * 26.0f), i1 = v3(cosf(a1) * 26.0f, 0, sinf(a1) * 26.0f);
        V3 t0 = v3(cosf(a0) * 26.0f, 1.1f, sinf(a0) * 26.0f), t1 = v3(cosf(a1) * 26.0f, 1.1f, sinf(a1) * 26.0f);
        V3 o0 = v3(cosf(a0) * 26.9f, 1.1f, sinf(a0) * 26.9f), o1 = v3(cosf(a1) * 26.9f, 1.1f, sinf(a1) * 26.9f);
        quad4(i0, i1, t1, t0, cmul(wc, 0.75f), cmul(wc, 0.75f), cmul(wc, 1.0f), cmul(wc, 1.0f));
        quad4(t0, t1, o1, o0, cmul(wc, 1.12f), cmul(wc, 1.12f), cmul(wc, 1.12f), cmul(wc, 1.12f));
    }
    /* pillars with banners and lanterns */
    static const float PH[12] = {15, 12, 15.5f, 9, 14, 15, 11, 15.5f, 13, 15, 8.5f, 14};
    for (int k = 0; k < 12; k++) {
        float a = ((float)k + 0.5f) * TAU / 12;
        float h = PH[k];
        x_push();
        x_trans(cosf(a) * 29.5f, -1.5f, sinf(a) * 29.5f);
        x_rotY(atan2f(-cosf(a), -sinf(a)));
        draw_box(0, 0.4f, 0, 1.7f, 0.4f, 1.7f, COL(170, 110, 130));
        draw_frustum(0, 0.8f, 0, 1.35f, 1.05f, h, 8, COL(226, 186, 170));
        draw_box(0, 0.8f + h + 0.2f, 0, 1.55f, 0.25f, 1.55f, COL(200, 150, 150));
        if (h > 14) {
            float sw = sinf(gtime * 1.3f + (float)k) * 0.25f;
            draw_quad_l(v3(-0.85f, 11.5f, 1.25f), v3(0.85f, 11.5f, 1.25f), v3(0.85f + sw, 5.8f, 1.5f + sw), v3(-0.85f + sw, 5.8f, 1.5f + sw), COL(210, 30, 70), COL(130, 20, 90));
            draw_quad_l(v3(-0.25f, 10.4f, 1.28f), v3(0.25f, 10.4f, 1.28f), v3(0.25f + sw, 8.4f, 1.45f + sw), v3(-0.25f + sw, 8.4f, 1.45f + sw), COL(255, 210, 120), COL(255, 170, 80));
        }
        x_pop();
    }
    /* floor markings */
    float pulse = 0.55f + 0.25f * sinf(gtime * 2.0f);
    flat_ring(8.85f, 9.15f, 0.03f, 48, COL(255, 120, 170), pulse);
    flat_ring(19.85f, 20.15f, 0.03f, 64, COL(255, 150, 120), pulse);
    flat_ring(14.4f, 14.6f, 0.03f, 56, COL(255, 210, 150), pulse * 0.7f);
    gfx_mode(GM_ADD);
    for (int k = 0; k < 6; k++) {   /* six-pointed star */
        for (int s = 0; s < 2; s++) {
            float a0 = (float)k * TAU / 6 + (float)s * TAU / 3 * 0, a1 = a0 + TAU / 3;
            if (s) { a0 += PI / 6; a1 = a0 + TAU / 3; }
            V3 p = v3(cosf(a0) * 9.0f, 0.04f, sinf(a0) * 9.0f), q = v3(cosf(a1) * 9.0f, 0.04f, sinf(a1) * 9.0f);
            V3 d = vnorm(vsub(q, p)), n = v3(-d.z * 0.1f, 0, d.x * 0.1f);
            uint32_t c = calpha(COL(255, 120, 170), pulse * 0.8f);
            gfx_tri(vsub(p, n), vadd(p, n), vadd(q, n), c, c, c); gfx_tri(vsub(p, n), vadd(q, n), vsub(q, n), c, c, c);
            if (!s) break;
        }
    }
    for (int k = 0; k < 12; k++) {
        float a = ((float)k + 0.5f) * TAU / 12;
        float h = PH[k];
        glow(v3(cosf(a) * 29.5f, h + 1.0f, sinf(a) * 29.5f), 2.6f, COL(255, 170, 80), 0.9f);
    }
    /* drifting petals */
    for (int i = 0; i < 34; i++) {
        float t = gtime * (0.25f + 0.08f * (float)(i % 5)) + (float)i * 1.7f;
        float ph = t - floorf(t);
        float a = (float)i * 2.399f + gtime * 0.05f;
        float r = 6.0f + 17.0f * (0.5f + 0.5f * sinf((float)i * 1.3f));
        V3 pos = v3(cosf(a) * r + sinf(t * 2.0f) * 1.2f, 12.0f * (1.0f - ph), sinf(a) * r + cosf(t * 1.7f) * 1.2f);
        float sz = 0.13f + 0.04f * (float)(i % 3);
        gfx_mode(GM_ALPHA);
        x_reset(); x_trans(pos.x, pos.y, pos.z); x_rotY(t * 3.0f + (float)i); x_rotX(t * 2.2f);
        V3 a0 = v3(-sz, 0, 0), a1 = v3(0, sz * 1.6f, 0), a2 = v3(sz, 0, 0), a3 = v3(0, -sz * 1.2f, 0);
        V3 w0 = x_pt(a0), w1 = x_pt(a1), w2 = x_pt(a2), w3 = x_pt(a3);
        uint32_t pc = calpha(i & 1 ? COL(255, 130, 170) : COL(255, 190, 200), 0.85f);
        quad4(w0, w1, w2, w3, pc, pc, pc, pc);
    }
    x_reset();
}

/* ------------------------------------------------------------ characters */
typedef struct { float x, y, z, yaw, scale; uint32_t armor, trim, cloth, skin, hair, blade, glow; int skirt, cape, wings, hairlong, crest; float bladeLen; } Rig;
typedef struct {
    float lean, twist, crouch, legL, legR, kneeL, kneeR, armR_p, armR_z, elbowR, armL_p, armL_z, elbowL;
    float roll, yoff, cape, sword_pitch, flap;
    int flask, shield, twohand;
} Pose;
typedef struct { V3 a[10], b[10]; int n; } Trail;
static Trail trP, trB;
static void trail_push(Trail *t, V3 a, V3 b, int on) {
    if (on) {
        if (t->n < 10) t->n++;
        for (int i = t->n - 1; i > 0; i--) { t->a[i] = t->a[i - 1]; t->b[i] = t->b[i - 1]; }
        t->a[0] = a; t->b[0] = b;
    } else if (t->n > 0) t->n--;
}
static void trail_draw(const Trail *t, uint32_t col) {
    gfx_mode(GM_ADD);
    for (int i = 0; i + 1 < t->n; i++) {
        float k0 = 1.0f - (float)i / 10.0f, k1 = 1.0f - (float)(i + 1) / 10.0f;
        uint32_t c0 = calpha(col, 0.75f * k0), c1 = calpha(col, 0.75f * k1);
        gfx_tri(t->a[i], t->b[i], t->b[i + 1], c0, c0, c1);
        gfx_tri(t->a[i], t->b[i + 1], t->a[i + 1], c0, c1, c1);
    }
}

static void humanoid(const Rig *R, const Pose *p, Trail *tr, int trail_on) {
    gfx_mode(GM_SOLID);
    x_reset();
    x_trans(R->x, R->y + p->yoff, R->z);
    x_rotY(R->yaw);
    x_scale(R->scale);
    x_trans(0, 0.9f, 0); x_rotX(p->roll); x_trans(0, -0.9f, 0);
    float hipY = 0.92f - p->crouch;

    /* legs */
    for (int side = -1; side <= 1; side += 2) {
        float sw = side < 0 ? p->legR : p->legL, kn = side < 0 ? p->kneeR : p->kneeL;
        x_push();
        x_trans(side * 0.15f, hipY, 0);
        x_rotX(-sw);
        draw_box(0, -0.23f, 0, 0.095f, 0.25f, 0.10f, R->cloth);
        x_trans(0, -0.47f, 0);
        x_rotX(kn);
        draw_box(0, -0.22f, 0, 0.085f, 0.24f, 0.09f, R->armor);
        draw_box(0, -0.45f, 0.06f, 0.095f, 0.055f, 0.15f, R->trim);
        x_pop();
    }
    if (R->skirt) {
        x_push(); x_trans(0, hipY - 0.50f, 0);
        draw_frustum(0, 0, 0, 0.46f + 0.04f * sinf(gtime * 2.0f), 0.24f, 0.62f, 8, R->cloth);
        draw_frustum(0, 0.15f, 0, 0.42f, 0.25f, 0.45f, 8, R->trim);
        x_pop();
    }

    /* upper body */
    x_push();
    x_trans(0, hipY, 0);
    x_rotX(p->lean);
    x_rotY(p->twist);
    draw_box(0, 0.12f, 0, 0.21f, 0.12f, 0.14f, R->cloth);
    draw_box(0, 0.50f, 0, 0.25f, 0.30f, 0.16f, R->armor);
    draw_box(0, 0.52f, 0.15f, 0.19f, 0.21f, 0.03f, R->trim);
    draw_box(0, 0.26f, 0.15f, 0.22f, 0.04f, 0.03f, R->trim);
    draw_box(0, 0.88f, 0, 0.065f, 0.06f, 0.065f, R->skin);
    draw_ball(0, 1.06f, 0.0f, 0.17f, R->armor);
    draw_box(0, 1.04f, 0.14f, 0.11f, 0.035f, 0.03f, R->glow);       /* visor */
    if (R->crest) { draw_box(0, 1.27f, -0.02f, 0.03f, 0.13f, 0.12f, R->trim); }
    if (R->hairlong) {
        float sw = 0.18f + p->cape * 0.5f;
        x_push(); x_trans(0, 1.10f, -0.14f); x_rotX(sw);
        draw_box(0, -0.30f, 0, 0.16f, 0.32f, 0.04f, R->hair);
        x_trans(0, -0.55f, 0); x_rotX(sw * 0.8f);
        draw_box(0, -0.22f, 0, 0.12f, 0.24f, 0.035f, R->hair);
        x_pop();
        draw_box(0, 1.18f, 0.0f, 0.18f, 0.09f, 0.19f, R->hair);
    }
    draw_ball(-0.31f, 0.76f, 0, 0.13f, R->trim);
    draw_ball(0.31f, 0.76f, 0, 0.13f, R->trim);
    if (R->cape) {
        float sway = 0.12f + p->cape * 0.35f + 0.05f * sinf(gtime * 3.0f);
        draw_quad_l(v3(-0.24f, 0.80f, -0.17f), v3(0.24f, 0.80f, -0.17f), v3(0.34f, -0.40f, -0.20f - sway), v3(-0.34f, -0.40f, -0.20f - sway), R->hair, cmul(R->hair, 0.65f));
    }
    if (R->wings) {
        for (int side = -1; side <= 1; side += 2) {
            for (int i = 0; i < R->wings; i++) {
                x_push();
                x_trans(side * 0.12f, 0.62f, -0.2f);
                x_rotZ(-side * (0.45f + 0.30f * (float)i * (5.0f / (float)R->wings) + 0.12f * sinf(gtime * 2.2f + (float)i)));
                x_rotX(-0.35f - p->flap * 0.3f);
                x_rotY(side * 0.35f);
                draw_petal(1.05f + 0.2f * (float)(i % 3), 0.20f + 0.02f * (float)i, cmul(R->glow, 0.8f), cmix(R->glow, COL(255, 255, 255), 0.5f));
                x_pop();
            }
        }
    }
    /* sword arm (character's right = -X) */
    x_push();
    x_trans(-0.33f, 0.72f, 0);
    x_rotX(-p->armR_p); x_rotZ(-p->armR_z);
    draw_box(0, -0.15f, 0, 0.065f, 0.17f, 0.065f, R->armor);
    x_trans(0, -0.32f, 0); x_rotX(-p->elbowR);
    draw_box(0, -0.14f, 0, 0.055f, 0.15f, 0.055f, R->trim);
    x_trans(0, -0.30f, 0);
    x_rotX(-p->sword_pitch);
    draw_box(0, 0, 0, 0.04f, 0.06f, 0.04f, R->skin);
    draw_box(0, -0.07f, 0, 0.12f, 0.02f, 0.03f, R->trim);           /* guard */
    draw_box(0, -0.11f - R->bladeLen * 0.5f, 0, 0.03f, R->bladeLen * 0.5f, 0.012f, R->blade);
    draw_box(0, 0.10f, 0, 0.03f, 0.04f, 0.03f, R->trim);            /* pommel */
    V3 tip = x_pt(v3(0, -0.11f - R->bladeLen, 0)), base = x_pt(v3(0, -0.15f, 0));
    trail_push(tr, base, tip, trail_on);
    x_pop();
    /* off arm */
    x_push();
    x_trans(0.33f, 0.72f, 0);
    x_rotX(-p->armL_p); x_rotZ(p->armL_z);
    draw_box(0, -0.15f, 0, 0.065f, 0.17f, 0.065f, R->armor);
    x_trans(0, -0.32f, 0); x_rotX(-p->elbowL);
    draw_box(0, -0.14f, 0, 0.055f, 0.15f, 0.055f, R->trim);
    if (p->shield) draw_box(0.0f, -0.10f, 0.11f, 0.20f, 0.24f, 0.035f, R->trim);
    if (p->shield) draw_box(0.0f, -0.10f, 0.14f, 0.05f, 0.09f, 0.02f, R->glow);
    if (p->flask) {
        x_trans(0, -0.30f, 0.05f);
        draw_box(0, 0, 0, 0.05f, 0.08f, 0.05f, COL(255, 200, 90));
    }
    x_pop();
    x_pop();
}

static void player_pose(Pose *p) {
    memset(p, 0, sizeof *p);
    p->sword_pitch = 1.0f; p->armR_p = 0.25f; p->elbowR = 0.5f; p->armL_p = 0.1f; p->armL_z = 0.12f; p->elbowL = 0.3f;
    float spd = clampf(P.speed / 4.6f, 0, 1.7f);
    float sw = sinf(P.walk) * spd * 0.75f;
    p->legL = sw; p->legR = -sw;
    p->kneeL = fmaxf(0, -sw) * 1.0f; p->kneeR = fmaxf(0, sw) * 1.0f;
    p->armL_p -= sw * 0.4f;
    p->yoff = fabsf(cosf(P.walk)) * 0.035f * spd;
    p->lean = 0.05f + (P.sprint ? 0.32f : 0.0f);
    p->cape = clampf(P.speed * 0.08f, 0, 0.7f);
    if (P.guarding) { p->armL_p = 1.25f; p->elbowL = 1.35f; p->armL_z = -0.05f; p->shield = 1; p->crouch = 0.06f; p->armR_p = 1.0f; p->elbowR = 1.0f; p->sword_pitch = 0.4f; p->lean = 0.12f; }
    else p->shield = 1;
    float t = P.t;
    switch (P.state) {
    case P_ROLL: {
        float u = sat(t / 0.62f);
        p->roll = u * TAU * 0.98f; p->crouch = 0.48f; p->kneeL = p->kneeR = 1.7f; p->legL = p->legR = 1.1f;
        p->armR_p = 1.0f; p->elbowR = 1.6f; p->armL_p = 1.0f; p->elbowL = 1.6f; p->yoff = -0.1f; p->cape = 0.7f;
        break;
    }
    case P_BACKSTEP: p->lean = -0.25f; p->crouch = 0.18f; p->legL = 0.5f; p->legR = -0.3f; p->kneeL = 0.5f; break;
    case P_ATK: {
        const float W[] = {0.18f, 0.16f, 0.22f, 0.34f, 0.18f, 0.16f};
        float wnd = P.atk <= AT_HEAVY ? W[P.atk] : (P.atk == AT_CHARGED ? 0.18f : 0.16f);
        float u = smooth((t - wnd * 0.2f) / (wnd + 0.14f));
        p->legL = 0.5f; p->legR = -0.4f; p->kneeR = 0.5f; p->crouch = 0.08f;
        switch (P.atk) {
        case AT_L1: p->armR_p = 1.5f; p->armR_z = lerpf(1.4f, -0.9f, u); p->twist = lerpf(0.8f, -0.8f, u); p->lean = 0.2f; p->elbowR = 0.2f; p->sword_pitch = 0.2f; break;
        case AT_L2: p->armR_p = 1.5f; p->armR_z = lerpf(-0.9f, 1.4f, u); p->twist = lerpf(-0.8f, 0.8f, u); p->lean = 0.2f; p->elbowR = 0.2f; p->sword_pitch = 0.2f; break;
        case AT_L3: p->armR_p = lerpf(2.9f, 0.9f, u); p->elbowR = lerpf(0.3f, 0.0f, u); p->lean = lerpf(-0.1f, 0.5f, u); p->sword_pitch = 0.1f; p->crouch = 0.15f; break;
        case AT_HEAVY: p->armR_p = lerpf(3.0f, 0.5f, u); p->elbowR = 0.0f; p->armL_p = p->armR_p; p->armL_z = 0.3f; p->lean = lerpf(-0.2f, 0.6f, u); p->sword_pitch = 0.1f; p->crouch = 0.2f; break;
        case AT_CHARGED: p->armR_p = 1.5f; p->armR_z = 1.5f; p->twist = -TAU * u; p->lean = 0.15f; p->elbowR = 0.1f; p->sword_pitch = 0.1f; p->crouch = 0.12f; break;
        case AT_ROLL: p->armR_p = 1.5f; p->armR_z = lerpf(1.2f, -0.8f, u); p->twist = lerpf(0.6f, -0.7f, u); p->lean = 0.5f; p->crouch = 0.3f; p->sword_pitch = 0.2f; break;
        }
        break;
    }
    case P_CHARGE: p->armR_p = 2.6f; p->elbowR = 0.3f; p->lean = -0.15f - clampf(P.t, 0, 1) * 0.15f; p->crouch = 0.15f; p->sword_pitch = 0.1f; p->armL_p = 2.2f; break;
    case P_SKILL:
        if (t < 0.22f) { p->lean = 0.7f; p->armR_p = 1.55f; p->elbowR = 0; p->sword_pitch = 0.0f; p->legL = 0.9f; p->legR = -0.8f; p->crouch = 0.3f; }
        else { float u = smooth((t - 0.22f) / 0.16f); p->armR_p = 1.5f; p->armR_z = lerpf(1.2f, -1.0f, u); p->twist = lerpf(0.7f, -0.8f, u); p->lean = 0.3f; p->sword_pitch = 0.2f; p->crouch = 0.2f; }
        break;
    case P_HEAL: case P_FPHEAL:
        p->crouch = 0.2f; p->armL_p = 1.9f; p->elbowL = 1.6f; p->flask = 1; p->lean = 0.15f; p->shield = 0; p->armR_p = 0.4f;
        break;
    case P_STUN: p->lean = -0.4f; p->armL_p = -0.5f; p->armR_p = -0.3f; p->armL_z = 0.9f; p->armR_z = 0.9f; p->crouch = 0.12f; break;
    case P_GUARDBREAK: p->lean = -0.5f; p->armL_z = 1.2f; p->armR_z = 1.0f; p->armL_p = 0; p->crouch = 0.3f; p->shield = 0; break;
    case P_JUMP:
        p->kneeL = p->kneeR = 0.9f; p->legL = 0.6f; p->legR = 0.2f;
        if (P.airatk) { p->armR_p = 2.7f; p->elbowR = 0; p->sword_pitch = 0; p->lean = 0.3f; }
        else p->armR_p = 1.0f;
        break;
    case P_RIPOSTE: {
        float u = smooth(t / 0.5f);
        p->armR_p = 1.5f; p->elbowR = lerpf(1.8f, 0, u); p->sword_pitch = 0.0f; p->lean = lerpf(0.0f, 0.55f, u); p->legL = 0.9f; p->legR = -0.7f; p->crouch = 0.25f;
        break;
    }
    case P_DEAD: {
        float u = smooth(t / 0.7f);
        p->roll = -1.5f * u; p->yoff = -0.62f * u; p->armL_z = 1.0f * u; p->armR_z = 1.0f * u; p->crouch = 0.1f * u;
        break;
    }
    }
}

static void boss_pose(Pose *p) {
    memset(p, 0, sizeof *p);
    p->sword_pitch = 0.5f; p->armR_p = 0.9f; p->elbowR = 0.8f; p->armL_p = 0.3f; p->armL_z = 1.0f; p->elbowL = 0.6f;
    p->lean = 0.1f; p->cape = 0.2f; p->legL = 0.25f; p->legR = -0.25f; p->kneeR = 0.3f;
    p->flap = 0.5f + 0.5f * sinf(gtime * 3.0f);
    float bob = sinf(gtime * 2.4f);
    p->yoff = 0.03f * bob;
    const Step *s = (B.state == B_ATK) ? &STEPS[B.atk][B.step] : 0;
    float u = s ? sat(B.st_t / s->dur) : 0;
    switch (B.pose) {
    case PO_STANCE:
        if (B.state == B_IDLE) { float w = sinf(gtime * 5.0f) * 0.4f; p->legL = 0.25f + w; p->legR = -0.25f - w; }
        break;
    case PO_WIND: p->armR_p = 2.0f; p->armR_z = 1.2f; p->twist = 0.8f; p->lean = -0.1f; p->elbowR = 0.5f; p->armL_z = 1.4f; break;
    case PO_SLASH: p->armR_p = 1.5f; p->armR_z = lerpf(1.3f, -1.0f, smooth(u * 1.6f)); p->twist = lerpf(0.9f, -0.9f, smooth(u * 1.6f)); p->lean = 0.25f; p->elbowR = 0.2f; p->sword_pitch = 0.1f; p->legL = 0.7f; p->legR = -0.5f; break;
    case PO_REWIND: p->armR_p = 1.1f; p->elbowR = 1.8f; p->lean = -0.2f; p->twist = 0.5f; p->legL = -0.2f; p->legR = 0.5f; p->sword_pitch = 0.2f; break;
    case PO_THRUST: p->armR_p = 1.55f; p->elbowR = 0; p->sword_pitch = 0; p->lean = 0.55f; p->legL = 1.0f; p->legR = -0.8f; p->crouch = 0.25f; p->twist = -0.3f; p->armL_z = 1.5f; break;
    case PO_CROUCH: p->crouch = 0.38f; p->lean = 0.45f; p->kneeL = p->kneeR = 1.1f; p->legL = 0.7f; p->legR = 0.4f; p->armR_p = 1.0f; p->armR_z = 1.0f; p->twist = 0.5f; break;
    case PO_FLURRY: {
        float dir = (B.step & 1) ? 1.0f : -1.0f;
        p->armR_p = 1.5f; p->armR_z = dir * lerpf(1.3f, -1.3f, u); p->twist = dir * lerpf(0.9f, -0.9f, u); p->lean = 0.3f; p->elbowR = 0.2f; p->sword_pitch = 0.1f;
        p->legL = 0.8f * dir; p->legR = -0.8f * dir; p->crouch = 0.15f; p->armL_z = 1.6f;
        break;
    }
    case PO_LEAP: p->kneeL = p->kneeR = 1.2f; p->legL = 0.8f; p->legR = 0.8f; p->armR_p = 2.7f; p->elbowR = 0.2f; p->lean = 0.35f; p->armL_p = 2.2f; p->armL_z = 0.5f; p->sword_pitch = 0.1f; if (u > 0.75f) { p->armR_p = 0.9f; p->lean = 0.6f; } break;
    case PO_SPIN: p->armR_p = 1.5f; p->armR_z = 1.5f; p->elbowR = 0; p->sword_pitch = 0; p->lean = 0.2f; p->armL_p = 1.5f; p->armL_z = 1.5f; p->crouch = 0.1f; break;
    case PO_RAISE: p->armR_p = 2.8f; p->elbowR = 0.2f; p->sword_pitch = 0.1f; p->armL_p = 1.5f; p->armL_z = 1.1f; p->lean = -0.15f; break;
    case PO_STAGGER: p->lean = -0.45f; p->armR_z = 1.2f; p->armR_p = 0.2f; p->armL_z = 1.3f; p->crouch = 0.3f; p->kneeL = p->kneeR = 0.8f; break;
    case PO_DOWN: { float k = smooth(B.t / 1.0f); p->roll = -1.5f * k; p->yoff = -0.7f * k; p->armR_z = 1.0f; p->armL_z = 1.0f; break; }
    }
    if (B.state == B_TRANS) { p->armR_p = 2.8f; p->armL_p = 2.0f; p->armL_z = 1.4f; p->lean = -0.2f; }
    if (B.state == B_INTRO) { p->armR_p = lerpf(2.8f, 0.9f, smooth((B.t - 1.2f) / 1.0f)); p->lean = lerpf(-0.1f, 0.1f, smooth((B.t - 1.2f) / 1.0f)); }
}

/* boss look per phase: armour, accent light, bar colours */
static const uint32_t PH_ARMOR[7] = {0, COL(226, 40, 70), COL(228, 44, 104), COL(140, 60, 200), COL(34, 150, 168), COL(226, 196, 116), COL(40, 12, 48)};
static const uint32_t PH_ACC[7]   = {0, COL(255, 200, 90), COL(255, 70, 150), COL(176, 100, 255), COL(70, 236, 210), COL(255, 232, 160), COL(255, 40, 50)};
static const uint32_t PH_BAR1[7]  = {0, COL(196, 36, 36), COL(226, 70, 160), COL(150, 90, 240), COL(60, 200, 180), COL(236, 200, 100), COL(250, 236, 236)};
static const uint32_t PH_BAR2[7]  = {0, COL(104, 12, 12), COL(120, 20, 100), COL(70, 30, 140), COL(20, 100, 100), COL(130, 96, 30), COL(150, 20, 20)};
static const char *ROMAN[7] = {"", "I", "II", "III", "IV", "V", "VI"};
static const char *PH_TITLE[8] = {"", "", "THE BLOOM OPENS", "THE THORNS RISE", "THE SKY BURNS", "THE LAST PETAL FALLS", "BEYOND THE BLOOM", ""};

static void draw_player(void) {
    Rig r = {0};
    r.x = P.x; r.y = P.y; r.z = P.z; r.yaw = P.yaw; r.scale = 1.0f;
    r.armor = COL(70, 120, 220); r.trim = COL(236, 230, 214); r.cloth = COL(40, 60, 130); r.skin = COL(240, 190, 150);
    r.hair = COL(30, 160, 150); r.blade = COL(230, 240, 255); r.glow = COL(255, 210, 100);
    r.cape = 1; r.crest = 1; r.bladeLen = 1.05f;
    Pose p; player_pose(&p);
    humanoid(&r, &p, &trP, P.trail > 0.05f || P.state == P_SKILL);
    if (P.state == P_HEAL || P.state == P_FPHEAL) {
        V3 c = v3(P.x + sinf(P.yaw) * 0.3f, 1.4f, P.z + cosf(P.yaw) * 0.3f);
        glow(c, 0.9f, P.state == P_HEAL ? COL(255, 190, 70) : COL(90, 150, 255), 0.8f);
    }
    if (P.rot_t > 0) glow(v3(P.x, 1.0f, P.z), 1.4f, COL(210, 50, 130), 0.5f);
    shadow(P.x, P.z, 0.9f, 0.45f);
}
static void draw_boss(void) {
    Rig r = {0};
    int ph = B.phase < 1 ? 1 : (B.phase > MAXPH ? MAXPH : B.phase);
    r.x = B.x; r.y = B.y; r.z = B.z; r.yaw = B.yaw + B.spin; r.scale = 1.18f + 0.03f * (float)(ph - 1);
    int flash = B.flash > 0;
    r.armor = flash ? COL(255, 255, 255) : PH_ARMOR[ph]; r.trim = flash ? COL(255, 255, 255) : (ph == 6 ? COL(200, 190, 210) : COL(250, 236, 220));
    r.cloth = flash ? COL(255, 220, 220) : cmul(PH_ARMOR[ph], 0.65f); r.skin = COL(246, 206, 180);
    r.hair = ph >= 3 ? cmix(COL(255, 150, 60), PH_ACC[ph], 0.6f) : COL(255, 150, 60);
    r.blade = COL(255, 235, 240); r.glow = PH_ACC[ph];
    r.skirt = 1; r.hairlong = 1; r.bladeLen = 1.5f;
    r.wings = (ph >= 2 || B.state == B_TRANS) ? (ph >= 2 ? 3 + ph : 5) : 0;
    Pose p; boss_pose(&p);
    humanoid(&r, &p, &trB, B.trail > 0.05f);
    glow(v3(B.x, 1.1f + B.y, B.z), 2.6f + 0.3f * (float)ph, PH_ACC[ph], ph >= 2 ? 0.24f + 0.03f * (float)ph : 0.12f);
    shadow(B.x, B.z, 1.4f * (1.0f - clampf(B.y / 8.0f, 0, 0.6f)), 0.5f);
}

static void draw_hazards(void) {
    for (int i = 0; i < NZN; i++) {
        const Zone *z = &ZN[i];
        if (!z->live) continue;
        if (!z->popped) {
            float fill = sat(1.0f - z->delay / 1.3f);
            float pu = 0.5f + 0.5f * sinf(gtime * 18.0f);
            flat_ring(z->r - 0.35f, z->r, 0.06f, 40, COL(255, 60, 150), 0.7f + 0.3f * pu);
            flat_ring(0.0f + 0.01f, z->r * fill, 0.05f, 40, COL(255, 40, 120), 0.30f);
            x_reset();
            glow(v3(z->x, 0.3f, z->z), z->r * 0.5f * fill, COL(255, 60, 150), 0.4f);
        } else {
            float k = z->t / 0.6f;
            x_reset();
            glow(v3(z->x, 0.6f, z->z), z->r * (0.5f + k), COL(255, 100, 170), 0.8f * (1 - k));
            flat_ring(z->r * (0.7f + 0.4f * k), z->r * (0.8f + 0.5f * k), 0.1f, 40, COL(255, 120, 190), 0.9f * (1 - k));
        }
    }
    for (int i = 0; i < NPJ; i++) {
        if (!PJ[i].live) continue;
        glow(v3(PJ[i].x, PJ[i].y, PJ[i].z), 0.9f, COL(255, 80, 150), 0.9f);
        spark(v3(PJ[i].x, PJ[i].y, PJ[i].z), 0.22f, calpha(COL(255, 220, 230), 0.9f));
    }
    for (int i = 0; i < 220; i++) {
        const Part *p = &PT[i];
        if (!p->live) continue;
        float k = p->life / p->max;
        spark(v3(p->x, p->y, p->z), p->size * (0.5f + k), calpha(p->col, k));
    }
}

/* ------------------------------------------------------------ HUD */
static float xf_ax = 0, xf_ay = 0, xf_s = 1;
static void hud_xf(float ax, float ay, float s) { xf_ax = ax; xf_ay = ay; xf_s = s; }
static void q2(float x0, float y0, uint32_t c0, float x1, float y1, uint32_t c1, float x2, float y2, uint32_t c2, float x3, float y3, uint32_t c3) {
    float a = xf_ax, b = xf_ay, k = xf_s;
    gfx_quad2d(a + (x0 - a) * k, b + (y0 - b) * k, c0, a + (x1 - a) * k, b + (y1 - b) * k, c1,
               a + (x2 - a) * k, b + (y2 - b) * k, c2, a + (x3 - a) * k, b + (y3 - b) * k, c3);
}
#define gfx_quad2d q2
static void rect(float x, float y, float w, float h, uint32_t c) { gfx_quad2d(x, y, c, x + w, y, c, x + w, y + h, c, x, y + h, c); }
static void rectg(float x, float y, float w, float h, uint32_t ct, uint32_t cb) { gfx_quad2d(x, y, ct, x + w, y, ct, x + w, y + h, cb, x, y + h, cb); }
static const struct { char c; uint8_t r[7]; } FONT[] = {
    {'A', {14, 17, 17, 31, 17, 17, 17}}, {'B', {30, 17, 17, 30, 17, 17, 30}}, {'C', {14, 17, 16, 16, 16, 17, 14}},
    {'D', {30, 17, 17, 17, 17, 17, 30}}, {'E', {31, 16, 16, 30, 16, 16, 31}}, {'F', {31, 16, 16, 30, 16, 16, 16}},
    {'G', {14, 17, 16, 23, 17, 17, 15}}, {'H', {17, 17, 17, 31, 17, 17, 17}}, {'I', {14, 4, 4, 4, 4, 4, 14}},
    {'J', {7, 2, 2, 2, 2, 18, 12}}, {'K', {17, 18, 20, 24, 20, 18, 17}}, {'L', {16, 16, 16, 16, 16, 16, 31}},
    {'M', {17, 27, 21, 21, 17, 17, 17}}, {'N', {17, 25, 21, 19, 17, 17, 17}}, {'O', {14, 17, 17, 17, 17, 17, 14}},
    {'P', {30, 17, 17, 30, 16, 16, 16}}, {'Q', {14, 17, 17, 17, 21, 18, 13}}, {'R', {30, 17, 17, 30, 20, 18, 17}},
    {'S', {15, 16, 16, 14, 1, 1, 30}}, {'T', {31, 4, 4, 4, 4, 4, 4}}, {'U', {17, 17, 17, 17, 17, 17, 14}},
    {'V', {17, 17, 17, 17, 17, 10, 4}}, {'W', {17, 17, 17, 21, 21, 27, 17}}, {'X', {17, 17, 10, 4, 10, 17, 17}},
    {'Y', {17, 17, 10, 4, 4, 4, 4}}, {'Z', {31, 1, 2, 4, 8, 16, 31}},
    {'0', {14, 17, 19, 21, 25, 17, 14}}, {'1', {4, 12, 4, 4, 4, 4, 14}}, {'2', {14, 17, 1, 2, 4, 8, 31}},
    {'3', {30, 1, 1, 14, 1, 1, 30}}, {'4', {2, 6, 10, 18, 31, 2, 2}}, {'5', {31, 16, 30, 1, 1, 17, 14}},
    {'6', {6, 8, 16, 30, 17, 17, 14}}, {'7', {31, 1, 2, 4, 8, 8, 8}}, {'8', {14, 17, 17, 14, 17, 17, 14}},
    {'9', {14, 17, 17, 15, 1, 2, 12}}, {'.', {0, 0, 0, 0, 0, 0, 4}}, {':', {0, 4, 0, 0, 0, 4, 0}},
    {'-', {0, 0, 0, 31, 0, 0, 0}}, {'/', {1, 1, 2, 4, 8, 16, 16}}, {'+', {0, 4, 4, 31, 4, 4, 0}},
    {'>', {16, 8, 4, 2, 4, 8, 16}}, {'<', {1, 2, 4, 8, 4, 2, 1}}, {'?', {14, 17, 1, 2, 4, 0, 4}}, {'!', {4, 4, 4, 4, 4, 0, 4}}, {'(', {2, 4, 8, 8, 8, 4, 2}}, {')', {8, 4, 2, 2, 2, 4, 8}}, {',', {0, 0, 0, 0, 4, 4, 8}},
};
static const uint8_t *glyph(char c) {
    if (c >= 'a' && c <= 'z') c = (char)(c - 32);
    for (unsigned i = 0; i < sizeof FONT / sizeof FONT[0]; i++) if (FONT[i].c == c) return FONT[i].r;
    return 0;
}
static void vignette(float a, uint32_t tint) {
    uint32_t rgb = tint & 0x00FFFFFFu, c1 = rgb | ((uint32_t)(sat(a) * 255.0f) << 24), c0 = rgb;
    gfx_quad2d(0, 0, c1, 480, 0, c1, 480, 72, c0, 0, 72, c0);
    gfx_quad2d(0, 272, c1, 480, 272, c1, 480, 196, c0, 0, 196, c0);
    gfx_quad2d(0, 0, c1, 96, 0, c0, 96, 272, c0, 0, 272, c1);
    gfx_quad2d(480, 0, c1, 384, 0, c0, 384, 272, c0, 480, 272, c1);
}
static void band(float y0, float y1, float soft, float a) {        /* dark band with soft edges */
    uint32_t d = COL(0, 0, 0), s = calpha(d, a), t = calpha(d, 0);
    gfx_quad2d(0, y0, t, 480, y0, t, 480, y0 + soft, s, 0, y0 + soft, s);
    gfx_quad2d(0, y0 + soft, s, 480, y0 + soft, s, 480, y1 - soft, s, 0, y1 - soft, s);
    gfx_quad2d(0, y1 - soft, s, 480, y1 - soft, s, 480, y1, t, 0, y1, t);
}

/* ---- colours and gradients ---- */
static uint32_t cgrad(uint32_t a, uint32_t b, float t) {
    t = sat(t);
    uint32_t o = 0;
    for (int s = 0; s < 32; s += 8) {
        float va = (float)((a >> s) & 255), vb = (float)((b >> s) & 255);
        o |= ((uint32_t)(va + (vb - va) * t) & 255u) << s;
    }
    return o;
}
#define GOLD_HI COL(244, 218, 150)
#define GOLD    COL(188, 154, 86)
#define GOLD_LO COL(92, 68, 34)
#define CREAM   COL(238, 230, 210)
#define INK     COL(8, 6, 6)

/* ---- text: pixel font with letter spacing and optional vertical gradient ---- */
static float text_w_sp(const char *s, float sc, float sp) { return (float)strlen(s) * (5.0f + sp) * sc - sp * sc; }
static float text_w(const char *s, float sc) { return text_w_sp(s, sc, 1.0f); }
static void text1g(float x, float y, const char *s, float sc, float sp, uint32_t ct, uint32_t cb) {
    for (; *s; s++, x += (5.0f + sp) * sc) {
        const uint8_t *g = glyph(*s);
        if (!g) continue;
        for (int row = 0; row < 7; row++) {
            uint32_t col = cgrad(ct, cb, (float)row / 6.0f);
            int bits = g[row], c = 0;
            while (c < 5) {
                if (!(bits & (16 >> c))) { c++; continue; }
                int e = c;
                while (e < 5 && (bits & (16 >> e))) e++;
                rect(x + (float)c * sc, y + (float)row * sc, (float)(e - c) * sc, sc, col);
                c = e;
            }
        }
    }
}
static void text_gsp(float x, float y, const char *s, float sc, float sp, uint32_t ct, uint32_t cb) {
    if (sc >= 1.9f) { uint32_t sh = ((uint32_t)((float)(ct >> 24) * 0.85f)) << 24; text1g(x + sc, y + sc, s, sc, sp, sh, sh); }
    text1g(x, y, s, sc, sp, ct, cb);
}
static void text_sp(float x, float y, const char *s, float sc, float sp, uint32_t col) { text_gsp(x, y, s, sc, sp, col, col); }
static void text(float x, float y, const char *s, float sc, uint32_t col) { text_sp(x, y, s, sc, 1.0f, col); }
static void text_c_sp(float cx, float y, const char *s, float sc, float sp, uint32_t col) { text_sp(cx - text_w_sp(s, sc, sp) * 0.5f, y, s, sc, sp, col); }
static void text_gc(float cx, float y, const char *s, float sc, float sp, uint32_t ct, uint32_t cb) { text_gsp(cx - text_w_sp(s, sc, sp) * 0.5f, y, s, sc, sp, ct, cb); }

static void num(char *buf, int v) {
    char t[12]; int n = 0;
    if (v < 0) v = 0;
    if (v == 0) t[n++] = '0';
    while (v > 0) { t[n++] = (char)('0' + v % 10); v /= 10; }
    int k = 0;
    while (n > 0) buf[k++] = t[--n];
    buf[k] = 0;
}

/* ---- 2D primitives ---- */
static void tri2d(float x0, float y0, float x1, float y1, float x2, float y2, uint32_t c) {
    gfx_quad2d(x0, y0, c, x1, y1, c, x2, y2, c, x2, y2, c);
}
static void disc(float cx, float cy, float r, uint32_t cin, uint32_t cout) {
    for (int i = 0; i < 10; i++) {
        float a0 = (float)i * TAU / 10.0f, a1 = (float)(i + 1) * TAU / 10.0f;
        float x1 = cx + cosf(a0) * r, y1 = cy + sinf(a0) * r, x2 = cx + cosf(a1) * r, y2 = cy + sinf(a1) * r;
        gfx_quad2d(cx, cy, cin, x1, y1, cout, x2, y2, cout, x2, y2, cout);
    }
}
static void ring2d(float cx, float cy, float r0, float r1, uint32_t c) {
    for (int i = 0; i < 12; i++) {
        float a0 = (float)i * TAU / 12.0f, a1 = (float)(i + 1) * TAU / 12.0f;
        gfx_quad2d(cx + cosf(a0) * r0, cy + sinf(a0) * r0, c, cx + cosf(a0) * r1, cy + sinf(a0) * r1, c,
                   cx + cosf(a1) * r1, cy + sinf(a1) * r1, c, cx + cosf(a1) * r0, cy + sinf(a1) * r0, c);
    }
}
static void line2d(float x0, float y0, float x1, float y1, float th, uint32_t c) {
    float dx = x1 - x0, dy = y1 - y0, l = sqrtf(dx * dx + dy * dy);
    if (l < 0.001f) return;
    float nx = -dy / l * th * 0.5f, ny = dx / l * th * 0.5f;
    gfx_quad2d(x0 + nx, y0 + ny, c, x1 + nx, y1 + ny, c, x1 - nx, y1 - ny, c, x0 - nx, y0 - ny, c);
}
static void diamond(float cx, float cy, float r, uint32_t c) {
    gfx_quad2d(cx, cy - r, c, cx + r, cy, c, cx, cy + r, c, cx - r, cy, c);
}
static void diamond_g(float cx, float cy, float r, uint32_t ct, uint32_t cm, uint32_t cb) {
    gfx_quad2d(cx, cy - r, ct, cx + r, cy, cm, cx, cy + r, cb, cx - r, cy, cm);
}
static void gem(float cx, float cy, float r, uint32_t col) {
    diamond(cx, cy, r + 1.6f, INK);
    diamond_g(cx, cy, r + 1.0f, GOLD_HI, GOLD, GOLD_LO);
    diamond_g(cx, cy, r - 0.2f, cmul(col, 1.35f), col, cmul(col, 0.45f));
}

/* ---- frames and bars ---- */
static void bevel(float x, float y, float w, float h) {
    rectg(x - 2, y - 2, w + 4, h + 4, GOLD_HI, GOLD_LO);
    rect(x - 1, y - 1, w + 2, h + 2, COL(18, 12, 10));
    rectg(x, y, w, h, COL(40, 27, 25), COL(11, 8, 8));
}
static void caps(float x, float y, float w, float h) {              /* pointed gold wings at both ends */
    float m = y + h * 0.5f;
    gfx_quad2d(x - 3, y - 3, GOLD_HI, x - 3, y + h + 3, GOLD_LO, x - 14, m, GOLD, x - 14, m, GOLD);
    tri2d(x - 3, y - 0.5f, x - 3, y + h + 0.5f, x - 10.5f, m, COL(26, 17, 14));
    float r = x + w;
    gfx_quad2d(r + 3, y - 3, GOLD_HI, r + 3, y + h + 3, GOLD_LO, r + 14, m, GOLD, r + 14, m, GOLD);
    tri2d(r + 3, y - 0.5f, r + 3, y + h + 0.5f, r + 10.5f, m, COL(26, 17, 14));
}
/* glass bar: gloss, leading edge, tick marks, and the pale trail of recent damage */
static void obar(float x, float y, float w, float h, float frac, float ghost, uint32_t c1, uint32_t c2, int ticks) {
    bevel(x, y, w, h);
    if (ghost > frac) rectg(x + w * sat(frac), y, w * (sat(ghost) - sat(frac)), h, COL(240, 196, 104), COL(164, 104, 44));
    if (frac > 0) {
        float fw = w * sat(frac);
        rectg(x, y, fw, h, c1, c2);
        rectg(x, y, fw, h * 0.45f, 0x58FFFFFF, 0x0AFFFFFF);
        rect(x, y + h - 1, fw, 1, 0x48000000);
        rect(x + fw - 1, y, 1, h, 0xA0FFFFFF);
    }
    for (int i = 1; i < ticks; i++) rect(x + w * (float)i / (float)ticks, y, 1, h, 0x34000000);
}
static void rhomb(float cx, float cy, float d, int active) {
    diamond(cx, cy, d + 4.5f, 0xE0040303);
    diamond_g(cx, cy, d + 3.5f, GOLD_HI, GOLD, GOLD_LO);
    diamond(cx, cy, d + 1.6f, COL(16, 11, 10));
    diamond_g(cx, cy, d, active ? COL(86, 66, 56) : COL(52, 40, 38), active ? COL(42, 31, 29) : COL(28, 21, 21), COL(9, 6, 6));
    diamond(cx, cy - d - 4, 2.2f, GOLD_HI); diamond(cx + d + 4, cy, 2.2f, GOLD);
    diamond(cx, cy + d + 4, 2.2f, GOLD_LO); diamond(cx - d - 4, cy, 2.2f, GOLD);
}
static void flourish(float cx, float y, float w, float a) {            /* divider line with a jewel */
    uint32_t g = calpha(GOLD_HI, a), t = calpha(GOLD, 0);
    gfx_quad2d(cx - w * 0.5f, y, t, cx, y, g, cx, y + 1, g, cx - w * 0.5f, y + 1, t);
    gfx_quad2d(cx, y, g, cx + w * 0.5f, y, t, cx + w * 0.5f, y + 1, t, cx, y + 1, g);
    diamond(cx, y + 0.5f, 4.5f, calpha(INK, a));
    diamond_g(cx, y + 0.5f, 3.4f, calpha(GOLD_HI, a), calpha(GOLD, a), calpha(GOLD_LO, a));
    diamond(cx - 13, y + 0.5f, 1.8f, calpha(GOLD, a)); diamond(cx + 13, y + 0.5f, 1.8f, calpha(GOLD, a));
}
static void corner(float x, float y, float dx, float dy) {
    rect(dx > 0 ? x : x - 34, dy > 0 ? y : y - 2, 34, 2, GOLD);
    rect(dx > 0 ? x : x - 2, dy > 0 ? y : y - 34, 2, 34, GOLD);
    rect(dx > 0 ? x + 6 : x - 22, dy > 0 ? y + 5 : y - 7, 16, 1, GOLD_LO);
    diamond(x + dx * 3, y + dy * 3, 4, GOLD_HI);
}

/* ---- icons ---- */
static void icon_flask(float x, float y, float s, uint32_t liquid, float k) {
    rect(x + s * 0.34f, y + s * 0.04f, s * 0.32f, s * 0.09f, calpha(COL(146, 100, 62), k));
    rect(x + s * 0.38f, y + s * 0.13f, s * 0.24f, s * 0.18f, calpha(COL(206, 198, 178), k));
    gfx_quad2d(x + s * 0.38f, y + s * 0.30f, calpha(COL(120, 110, 112), k), x + s * 0.62f, y + s * 0.30f, calpha(COL(120, 110, 112), k),
               x + s * 0.82f, y + s * 0.88f, calpha(COL(70, 62, 66), k), x + s * 0.18f, y + s * 0.88f, calpha(COL(70, 62, 66), k));
    gfx_quad2d(x + s * 0.30f, y + s * 0.52f, calpha(cmul(liquid, 1.2f), k), x + s * 0.70f, y + s * 0.52f, calpha(cmul(liquid, 1.2f), k),
               x + s * 0.78f, y + s * 0.84f, calpha(cmul(liquid, 0.5f), k), x + s * 0.22f, y + s * 0.84f, calpha(cmul(liquid, 0.5f), k));
    rect(x + s * 0.30f, y + s * 0.38f, s * 0.07f, s * 0.36f, calpha(0x66FFFFFF, k));
}
static void icon_blade(float x, float y, float s, float k) {
    uint32_t c = calpha(COL(226, 232, 246), k), c2 = calpha(COL(150, 160, 190), k), g = calpha(COL(214, 176, 92), k);
    gfx_quad2d(x + s * 0.20f, y + s * 0.80f, c2, x + s * 0.12f, y + s * 0.72f, c2, x + s * 0.80f, y + s * 0.10f, c, x + s * 0.90f, y + s * 0.20f, c);
    gfx_quad2d(x + s * 0.16f, y + s * 0.56f, g, x + s * 0.30f, y + s * 0.46f, g, x + s * 0.54f, y + s * 0.70f, g, x + s * 0.44f, y + s * 0.84f, g);
    line2d(x + s * 0.14f, y + s * 0.86f, x + s * 0.26f, y + s * 0.74f, s * 0.12f, calpha(COL(120, 80, 50), k));
}
static void btn_icon(float cx, float cy, float r, int kind) {
    static const uint32_t C[4] = {COL(120, 168, 246), COL(246, 110, 120), COL(238, 154, 216), COL(116, 226, 176)};
    disc(cx, cy, r + 1.5f, COL(8, 6, 8), COL(8, 6, 8));
    disc(cx, cy, r, COL(70, 62, 74), COL(22, 18, 28));
    ring2d(cx, cy, r - 0.9f, r, GOLD);
    float k = r * 0.5f, t = r * 0.26f;
    switch (kind) {
    case 0: line2d(cx - k, cy - k, cx + k, cy + k, t, C[0]); line2d(cx + k, cy - k, cx - k, cy + k, t, C[0]); break;
    case 1: ring2d(cx, cy, r * 0.30f, r * 0.58f, C[1]); break;
    case 2: line2d(cx - k, cy - k, cx + k, cy - k, t, C[2]); line2d(cx + k, cy - k, cx + k, cy + k, t, C[2]);
            line2d(cx + k, cy + k, cx - k, cy + k, t, C[2]); line2d(cx - k, cy + k, cx - k, cy - k, t, C[2]); break;
    case 3: line2d(cx, cy - k * 1.1f, cx + k * 1.1f, cy + k * 0.8f, t, C[3]); line2d(cx + k * 1.1f, cy + k * 0.8f, cx - k * 1.1f, cy + k * 0.8f, t, C[3]);
            line2d(cx - k * 1.1f, cy + k * 0.8f, cx, cy - k * 1.1f, t, C[3]); break;
    case 4: text(cx - 2.5f, cy - 3.5f, "R", 1, GOLD_HI); break;
    case 5: text(cx - 2.5f, cy - 3.5f, "L", 1, GOLD_HI); break;
    case 6: disc(cx, cy, r * 0.5f, COL(200, 196, 210), COL(110, 106, 124)); break;
    case 7: tri2d(cx, cy - k * 1.1f, cx + k, cy + k * 0.8f, cx - k, cy + k * 0.8f, GOLD_HI); break;
    case 8: tri2d(cx - k * 1.1f, cy, cx + k * 0.8f, cy - k, cx + k * 0.8f, cy + k, GOLD_HI); break;
    case 10: tri2d(cx + k * 1.1f, cy, cx - k * 0.8f, cy - k, cx - k * 0.8f, cy + k, GOLD_HI); break;
    default: text(cx - 4.5f, cy - 3.5f, "ST", 1, GOLD_HI); break;
    }
}
static void reticle(float x, float y) {
    ring2d(x, y, 8.0f, 11.0f, 0xB0050303);
    ring2d(x, y, 8.8f, 10.2f, COL(236, 84, 64));
    for (int i = 0; i < 4; i++) {
        float a = gtime * 1.4f + (float)i * PI * 0.5f;
        diamond(x + cosf(a) * 14.0f, y + sinf(a) * 14.0f, 2.2f, GOLD_HI);
    }
    diamond(x, y, 2.0f, COL(255, 214, 190));
}

/* ---- tiers ---- */
static const char *DIFF_NAME[NDIFF] = {"NORMAL", "HARD", "VERY HARD", "EXTREME", "NIGHTMARE", "CALAMITY", "APOCALYPSE"};
static const char *DIFF_DESC[NDIFF] = {
    "FORGIVING. LIGHT DAMAGE, SLOWER FOE, LONGER PAUSES.",
    "THE STANDARD DUEL.",
    "TOUGHER, FASTER, HITS HARD AND HEALS MORE.",
    "RELENTLESS. LATER-PHASE MOVES FROM THE START.",
    "RAIN OF ROT AND PETAL STORMS. NO SAFE GROUND.",
    "BLOWS THAT FELL YOU IN TWO. A SIEGE OF PETALS.",
    "SIX PHASES. NO MERCY. ONLY THE FEARLESS."};
static const uint32_t DIFF_COL[NDIFF] = {COL(150, 205, 150), COL(225, 205, 130), COL(235, 140, 70), COL(215, 50, 50), COL(214, 70, 160), COL(165, 96, 240), COL(255, 244, 226)};
static const int DIFF_PH[NDIFF] = {2, 2, 3, 3, 4, 5, 6};

static void draw_hud(void) {
    gfx_mode(GM_HUD);
    int ingame = scene == S_FIGHT || scene == S_PAUSE || scene == S_DEAD || scene == S_WIN;
    char b[24];
    float pulse = 0.5f + 0.5f * sinf(gtime * 6.0f);
    int low = ingame && P.hp < PMAX * 0.3f && P.state != P_DEAD;
    vignette(0.55f, COL(0, 0, 0));
    if (low) vignette(0.12f + 0.30f * pulse * (1.0f - P.hp / (PMAX * 0.3f)), COL(130, 0, 0));

    if (ingame) {
        hud_xf(0, 0, 0.78f);
        /* ---- medallion with the hero's emblem ---- */
        float mx = 34, my = 37;
        disc(mx, my, 27, 0xE0040303, 0xE0040303);
        disc(mx, my, 25.5f, GOLD_HI, GOLD_LO);
        disc(mx, my, 22.5f, COL(14, 9, 9), COL(14, 9, 9));
        disc(mx, my, 21, COL(78, 92, 150), COL(16, 20, 46));
        ring2d(mx, my, 17.5f, 18.3f, 0x50FFFFFF);
        icon_blade(mx - 15, my - 15, 30, 1.0f);
        diamond(mx, my - 29, 3, GOLD_HI); diamond(mx, my + 29, 2.4f, GOLD); diamond(mx - 29, my, 2.4f, GOLD); diamond(mx + 29, my, 2.4f, GOLD);
        if (low) ring2d(mx, my, 23, 26, calpha(COL(240, 40, 40), 0.35f + 0.5f * pulse));

        /* ---- life, focus, stamina ---- */
        float hx = 82, hy = 17;
        uint32_t hc1 = (low && pulse > 0.5f) ? COL(248, 90, 84) : COL(220, 48, 46);
        obar(hx, hy, 186, 12, P.hp / PMAX, hp_ghost / PMAX, hc1, COL(118, 16, 22), 5);
        caps(hx, hy, 186, 12);
        gem(hx - 6, hy + 6, 3.2f, COL(232, 52, 62));
        obar(hx, hy + 18, 128, 8, P.fp / FMAX, P.fp / FMAX, COL(94, 150, 252), COL(34, 58, 168), 4);
        caps(hx, hy + 18, 128, 8);
        gem(hx - 6, hy + 22, 2.8f, COL(80, 140, 250));
        float sf = P.st / SMAX;
        int exhausted = P.st < 14;
        obar(hx, hy + 31, 166, 9, sf, sf, exhausted ? COL(236, 196, 84) : COL(128, 214, 90), exhausted ? COL(150, 96, 30) : COL(44, 122, 50), 6);
        caps(hx, hy + 31, 166, 9);
        gem(hx - 6, hy + 35.5f, 3.0f, COL(110, 210, 90));
        if (P.rot > 1 || P.rot_t > 0) {
            obar(hx, hy + 47, 78, 6, P.rot_t > 0 ? P.rot_t / 10.0f : P.rot / 100.0f, 0, COL(240, 92, 188), COL(124, 26, 112), 5);
            gem(hx - 6, hy + 50, 2.6f, COL(236, 80, 180));
            text(hx + 86, hy + 45, P.rot_t > 0 ? "ROTTING" : "ROT", 1.25f, COL(246, 140, 208));
        }

        hud_xf(0, 272, 0.78f);
        /* ---- quick slots: three jewelled diamonds, bottom left ---- */
        float cy0 = 241;
        rhomb(26, cy0 + 9, 15, P.fpflasks > 0);
        icon_flask(26 - 11, cy0 + 9 - 12, 22, COL(90, 150, 255), P.fpflasks > 0 ? 1.0f : 0.3f);
        rhomb(64, cy0, 21, P.flasks > 0);
        icon_flask(64 - 15, cy0 - 17, 30, COL(255, 188, 72), P.flasks > 0 ? 1.0f : 0.3f);
        rhomb(102, cy0 + 9, 15, P.fp >= 12);
        icon_blade(102 - 11, cy0 + 9 - 11, 22, P.fp >= 12 ? 1.0f : 0.3f);
        btn_icon(26, cy0 - 12, 5.5f, 8);
        btn_icon(64, cy0 - 33, 5.5f, 1);
        btn_icon(102, cy0 - 12, 5.5f, 3);
        disc(26 + 12, cy0 + 9 + 12, 6.2f, COL(6, 4, 4), COL(6, 4, 4)); ring2d(26 + 12, cy0 + 21, 5.2f, 6.2f, GOLD);
        num(b, P.fpflasks); text(26 + 12 - 3, cy0 + 21 - 4.4f, b, 1.25f, CREAM);
        disc(64 + 17, cy0 + 17, 7.0f, COL(6, 4, 4), COL(6, 4, 4)); ring2d(64 + 17, cy0 + 17, 6.0f, 7.0f, GOLD);
        num(b, P.flasks); text(64 + 17 - 3, cy0 + 17 - 4.4f, b, 1.25f, CREAM);

        hud_xf(480, 0, 0.78f);
        /* ---- deaths, top right ---- */
        num(b, deaths);
        float dw = text_w(b, 1.4f) + 30;
        bevel(480 - 18 - dw, 16, dw, 15);
        gem(480 - 18 - dw + 9, 23.5f, 3.2f, COL(190, 204, 240));
        text(480 - 18 - dw + 19, 19.5f, b, 1.4f, CREAM);
        text(480 - 18 - dw - 62, 19, "DEATHS", 1.25f, COL(168, 152, 120));
    }

    if (scene != S_TITLE) {
        hud_xf(240, 272, 0.78f);
        /* ---- boss: ornate bar, bottom centre ---- */
        int bph = B.phase < 1 ? 1 : (B.phase > MAXPH ? MAXPH : B.phase);
        float bx = 128, bw = 224, by = 247, bh = 11;
        rectg(bx - 40, by - 26, bw + 80, 5, 0x00000000, 0x00000000);
        hud_xf(0, 0, 1); band(220, 272, 14, 0.5f); hud_xf(240, 272, 0.78f);
        obar(bx, by, bw, bh, B.hpmax > 0 ? B.hp / B.hpmax : 0, B.hpmax > 0 ? bhp_ghost / B.hpmax : 0, PH_BAR1[bph], PH_BAR2[bph], 4);
        caps(bx, by, bw, bh);
        /* crest above the centre of the bar */
        float cxm = bx + bw * 0.5f;
        diamond_g(cxm, by - 6, 5.5f, GOLD_HI, GOLD, GOLD_LO);
        diamond(cxm, by - 6, 2.6f, PH_ACC[bph]);
        tri2d(cxm - 8, by - 6, cxm - 20, by - 2, cxm - 8, by - 2, GOLD); tri2d(cxm + 8, by - 6, cxm + 20, by - 2, cxm + 8, by - 2, GOLD);
        text_gsp(bx, by - 19, "VESPERA", 1.5f, 1.5f, GOLD_HI, GOLD);
        if (boss_phases() > 1) text(bx + text_w_sp("VESPERA", 1.5f, 1.5f) + 8, by - 19, ROMAN[bph], 1.5f, PH_ACC[bph]);
        if (dmg_acc > 0.5f) { num(b, (int)dmg_acc); text(bx + bw - text_w(b, 1.5f), by - 19, b, 1.5f, COL(255, 255, 255)); }
        text(bx, by + 14, DIFF_NAME[diff], 1.25f, DIFF_COL[diff]);
        for (int i = 1; i <= boss_phases(); i++) {            /* one jewel per phase: lit once reached */
            float px = bx + bw - 3 - (float)(boss_phases() - i) * 12;
            if (i <= B.phase) gem(px, by + 18, 3.3f, PH_ACC[i]);
            else { diamond(px, by + 18, 4.2f, INK); diamond_g(px, by + 18, 3.2f, COL(70, 60, 56), COL(40, 34, 32), COL(20, 16, 16)); }
        }
    }

    hud_xf(0, 0, 1);
    if (ingame) {
        float sx, sy;
        if (B.state != B_DEAD && project_pt(v3(B.x, 3.0f + B.y, B.z), &sx, &sy)) reticle(sx, sy);
        if (scene == S_FIGHT && B.state == B_STAGGER && P.state != P_RIPOSTE) {
            bevel(176, 196, 128, 18);
            btn_icon(192, 205, 6.0f, 0);
            text_gsp(204, 201, "RIPOSTE", 1.5f, 1.5f, GOLD_HI, GOLD);
        }
    }

    /* ---- banners ---- */
    if (scene == S_FIGHT && B.state == B_INTRO) {
        float a = sat(B.t / 0.5f) * (1.0f - smooth((B.t - 1.8f) / 0.6f));
        band(132, 232, 28, 0.66f * a);
        flourish(240, 150, 260, a);
        text_gc(240, 162, "VESPERA", 4, 3, calpha(GOLD_HI, a), calpha(COL(214, 174, 96), a));
        text_c_sp(240, 197, "BLADE OF THE BLOOM", 1.5f, 2, calpha(COL(200, 186, 160), a));
        text_c_sp(240, 214, DIFF_NAME[diff], 1, 2, calpha(DIFF_COL[diff], a));
        flourish(240, 228, 200, a);
    }
    if (scene == S_FIGHT && B.state == B_TRANS) {
        float a = sat(B.t / 0.6f) * (1.0f - smooth((B.t - 3.2f) / 0.8f));
        int np = B.phase + 1 > MAXPH ? MAXPH : B.phase + 1;
        band(88, 168, 22, 0.6f * a);
        flourish(240, 104, 240, a);
        text_gc(240, 116, PH_TITLE[np], 2.5f, 2, calpha(PH_ACC[np], a), calpha(cmul(PH_ACC[np], 0.6f), a));
        text_c_sp(240, 142, ROMAN[np], 1.5f, 3, calpha(CREAM, a));
        flourish(240, 158, 200, a);
    }
    if (scene == S_DEAD) {
        float k = sat(banner_t / 1.6f);
        rect(0, 0, 480, 272, calpha(COL(0, 0, 0), 0.5f * k));
        band(84, 168, 24, 0.82f * k);
        text_gc(240, 108, "YOU DIED", 6, 3, calpha(COL(190, 26, 26), k), calpha(COL(100, 8, 8), k));
        if (banner_t > 2.4f) {
            float a = sat((banner_t - 2.4f) / 0.6f);
            flourish(240, 180, 240, a);
            btn_icon(150, 196, 6, 0); text_c_sp(196, 192, "TRY AGAIN", 1, 2, calpha(CREAM, a));
            btn_icon(286, 196, 6, 3); text_c_sp(326, 192, "MENU", 1, 2, calpha(CREAM, a));
        }
    }
    if (scene == S_WIN) {
        float k = sat(banner_t / 1.4f);
        band(78, 176, 26, 0.72f * k);
        flourish(240, 96, 300, k);
        text_gc(240, 108, "VICTORY ACHIEVED", 3, 2, calpha(GOLD_HI, k), calpha(COL(222, 168, 70), k));
        text_c_sp(240, 140, DIFF_NAME[diff], 1.5f, 2, calpha(DIFF_COL[diff], k));
        flourish(240, 160, 300, k);
        if (banner_t > 2.0f) {
            btn_icon(152, 196, 6, 0); text_c_sp(196, 192, "DUEL AGAIN", 1, 2, CREAM);
            btn_icon(300, 196, 6, 3); text_c_sp(336, 192, "MENU", 1, 2, CREAM);
        }
    }
    if (scene == S_PAUSE) {
        rect(0, 0, 480, 272, 0xB0000000);
        bevel(140, 52, 200, 168);
        text_gc(240, 66, "PAUSED", 3, 3, GOLD_HI, GOLD);
        flourish(240, 96, 160, 1);
        btn_icon(166, 124, 6, 9); text(184, 120, "RESUME", 1.5f, CREAM);
        text(166 + 4, 146, "SELECT", 1, GOLD); text(184 + 40, 146, "RESTART DUEL", 1.5f, CREAM);
        btn_icon(166, 176, 6, 3); text(184, 172, "MAIN MENU", 1.5f, CREAM);
    }

    if (scene == S_TITLE) {
        rectg(0, 0, 480, 272, 0x60000000, 0xE6000000);
        vignette(0.6f, COL(0, 0, 0));
        corner(10, 10, 1, 1); corner(470, 10, -1, 1); corner(10, 262, 1, -1); corner(470, 262, -1, -1);
        flourish(240, 24, 300, 1);
        text_gc(240, 34, "PETAL DUEL", 5, 3, GOLD_HI, COL(206, 160, 84));
        flourish(240, 80, 300, 1);
        text_c_sp(240, 92, "BOSS DUEL TRAINER", 1.5f, 3, COL(166, 152, 128));
        static const char *rows[3] = {"BEGIN DUEL", "DIFFICULTY", "CONTROLS"};
        for (int i = 0; i < 3; i++) {
            float y = 122 + (float)i * 24;
            int sel = i == menu_sel;
            if (sel) {                                           /* soft gold selection plate */
                uint32_t gc = 0x38D8B060, tc = 0x00D8B060;
                gfx_quad2d(90, y - 5, tc, 240, y - 5, gc, 240, y + 19, gc, 90, y + 19, tc);
                gfx_quad2d(240, y - 5, gc, 390, y - 5, tc, 390, y + 19, tc, 240, y + 19, gc);
                rect(110, y - 5, 260, 1, 0x60D8B060); rect(110, y + 19, 260, 1, 0x60D8B060);
                gem(130, y + 7, 4, DIFF_COL[diff]);
            }
            uint32_t ct = sel ? GOLD_HI : COL(150, 140, 124), cb = sel ? COL(226, 190, 110) : COL(104, 96, 86);
            text_gsp(150, y, rows[i], 2, 1, ct, cb);
            if (i == 1) {
                float vx = 150 + text_w_sp("DIFFICULTY", 2, 1) + 34;
                uint32_t dc = sel ? DIFF_COL[diff] : cmul(DIFF_COL[diff], 0.6f);
                if (sel) { tri2d(vx - 20, y + 7, vx - 12, y, vx - 12, y + 14, GOLD_HI); }
                text_sp(vx, y, DIFF_NAME[diff], 2, 1, dc);
                if (sel) { float ex = vx + text_w_sp(DIFF_NAME[diff], 2, 1) + 10; tri2d(ex + 8, y + 7, ex, y, ex, y + 14, GOLD_HI); }
            }
        }
        for (int i = 0; i < NDIFF; i++) {                       /* difficulty ladder */
            float gx = 240 + ((float)i - 3.0f) * 22.0f;
            if (i <= diff) gem(gx, 204, i == diff ? 4.6f : 3.4f, DIFF_COL[i]);
            else { diamond(gx, 204, 3.8f, INK); diamond_g(gx, 204, 2.8f, COL(66, 58, 54), COL(36, 30, 28), COL(18, 14, 14)); }
        }
        { char pb[24]; pb[0] = (char)('0' + DIFF_PH[diff]); pb[1] = 0; strcat(pb, " PHASES");
          text_c_sp(240, 216, pb, 1.5f, 3, DIFF_COL[diff]); }
        text_c_sp(240, 234, DIFF_DESC[diff], 1, 1, cmul(DIFF_COL[diff], 0.9f));
        btn_icon(150, 256, 5.5f, 0); text(160, 253, "CONFIRM", 1, COL(170, 158, 134));
        btn_icon(268, 256, 5.5f, 8); text(278, 253, "/", 1, COL(170, 158, 134)); btn_icon(298, 256, 5.5f, 10);
        text(309, 253, "CHANGE", 1, COL(170, 158, 134));
        if (show_help) {
            rect(0, 0, 480, 272, 0xD0000000);
            bevel(30, 14, 420, 244);
            text_gc(240, 24, "CONTROLS", 2.5f, 3, GOLD_HI, GOLD);
            flourish(240, 46, 260, 1);
            static const struct { int k; const char *t; } L[] = {
                {6, "MOVE. THE CAMERA STAYS LOCKED ON THE BOSS"}, {4, "ROLL TOWARDS THE STICK. HOLD AFTER: SPRINT"},
                {0, "LIGHT ATTACK, 3-HIT COMBO"}, {2, "HEAVY ATTACK. HOLD TO CHARGE"},
                {3, "PHANTOM STEP (12 FP)"}, {1, "HEALING FLASK"},
                {5, "GUARD. TAP JUST BEFORE A HIT TO PARRY"}, {7, "JUMP, THEN LIGHT ATTACK TO STRIKE DOWN"},
                {8, "FP FLASK"}, {0, "RIPOSTE A STAGGERED FOE"}, {9, "PAUSE.  SELECT: RESTART"}};
            for (int i = 0; i < 11; i++) {
                float ly = 62 + (float)i * 16.5f;
                btn_icon(58, ly + 3.5f, 6, L[i].k);
                text(76, ly, L[i].t, 1, i % 2 ? COL(214, 204, 184) : CREAM);
            }
            btn_icon(212, 244, 5.5f, 1); text(222, 241, "CLOSE", 1, GOLD);
        }
    }
}

void draw_scene(void) {
    setup_cam();
    gfx_begin();
    gfx_camera(g_eye, g_tgt, FOV);
    gfx_fog(FOG_COL, 40.0f, 380.0f);
    draw_sky();
    draw_far();
    draw_backdrop();
    draw_arena();
    x_reset();
    gfx_mode(GM_SOLID);
    draw_boss();
    draw_player();
    trail_draw(&trP, COL(170, 220, 255));
    trail_draw(&trB, PH_ACC[B.phase < 1 ? 1 : (B.phase > MAXPH ? MAXPH : B.phase)]);
    draw_hazards();
    draw_hud();
    gfx_end();
}
