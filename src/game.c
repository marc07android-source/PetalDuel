/* PETAL DUEL - game logic (platform independent). */
#include "internal.h"

/* ------------------------------------------------------------ helpers */
float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
float lerpf(float a, float b, float t) { return a + (b - a) * t; }
float sat(float v) { return clampf(v, 0.0f, 1.0f); }
float smooth(float t) { t = sat(t); return t * t * (3.0f - 2.0f * t); }
float angdiff(float a, float b) {
    float d = fmodf(b - a + PI, TAU);
    if (d < 0) d += TAU;
    return d - PI;
}
static uint32_t rng_s = 2463534242u;
float frand(void) {
    rng_s ^= rng_s << 13; rng_s ^= rng_s >> 17; rng_s ^= rng_s << 5;
    return (float)(rng_s & 0xFFFFFF) / 16777216.0f;
}

#define COL(r, g, b) (0xFF000000u | ((uint32_t)(b) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(r))

/* ------------------------------------------------------------ state */
Player P;
Boss B;
Zone ZN[NZN];
Proj PJ[NPJ];
Part PT[220];
int scene = S_TITLE, menu_sel = 0, show_help = 0;
float scene_t, gtime, shake, cam_yaw, cam_back = 9, cam_lift = 4;
V3 cam_eye, cam_tgt;
int hitstop;
float banner_t;
GameInfo stats;
unsigned long frame_no;

static Input I;
static float press_t[16];      /* frames since each button was pressed (buffering) */
static float cross_held;
static int start_phase = 1;
int diff = 0, deaths = 0;
float hp_ghost, bhp_ghost, dmg_acc, dmg_acc_t;
static int god_mode;
/* Difficulty tiers: boss hp, damage dealt to you, speed, attack pause, lifesteal, poise, parry window (s).
   Every tier starts at phase 1 and has at least two phases; harder tiers have more. */
static const struct { float hp, dmg, spd, cd, ls, poise, parry; } DF[NDIFF] = {
    /* NORMAL     */ {0.75f, 0.60f, 0.90f, 1.50f, 0.40f, 0.80f, 0.32f},
    /* HARD       */ {1.00f, 1.00f, 1.00f, 1.00f, 1.00f, 1.00f, 0.25f},
    /* VERY HARD  */ {1.30f, 1.30f, 1.10f, 0.75f, 1.30f, 1.20f, 0.22f},
    /* EXTREME    */ {1.70f, 1.75f, 1.22f, 0.50f, 1.90f, 1.40f, 0.18f},
    /* NIGHTMARE  */ {1.80f, 2.20f, 1.30f, 0.40f, 2.20f, 1.60f, 0.16f},
    /* CALAMITY   */ {1.90f, 2.70f, 1.38f, 0.32f, 2.50f, 1.80f, 0.14f},
    /* APOCALYPSE */ {2.00f, 3.40f, 1.46f, 0.25f, 3.00f, 2.00f, 0.12f},
};
static const int NPH[NDIFF] = {2, 2, 3, 3, 4, 5, 6};   /* phases per tier */
static const int MB[NDIFF]  = {0, 0, 0, 1, 1, 2, 2};   /* moves borrowed from later phases */
void game_set_difficulty(int d) { diff = d < 0 ? 0 : (d >= NDIFF ? NDIFF - 1 : d); }
int game_get_difficulty(void) { return diff; }
int boss_phases(void) { return NPH[diff]; }
static int boss_eff(void) { int e = B.phase + MB[diff]; return e > MAXPH ? MAXPH : e; }
static float phase_hp(int ph) {
    static const float base[MAXPH + 1] = {0, 1800, 2200, 1500, 1500, 1500, 1500};
    return base[ph] * DF[diff].hp;
}
static float phase_spd(int ph) {
    float s = (ph >= 2 ? 1.12f + 0.05f * (float)(ph - 2) : 1.0f) * DF[diff].spd;
    return s > 1.85f ? 1.85f : s;
}
static float phase_poise(int ph) { return (150.0f + 40.0f * (float)(ph - 1)) * DF[diff].poise; }


/* ------------------------------------------------------------ boss moves */
static Step STEP_BUF[NATK][48];
const Step *STEPS[NATK];
int NSTEPS[NATK];

static void add_step(int a, float dur, float hit, float dmg, float range, float arc, float move,
                     float track, int pose, int flags, int kind, float aux, float rotb) {
    Step *s = &STEP_BUF[a][NSTEPS[a]++];
    s->dur = dur; s->hit_t = hit; s->dmg = dmg; s->range = range; s->arc = arc; s->move = move;
    s->track = track; s->pose = (uint8_t)pose; s->flags = (uint8_t)flags; s->kind = (uint8_t)kind;
    s->aux = aux; s->rotb = rotb;
}
/* pose ids */

/* The flurry: wind-up, then bursts of fast slashes that creep towards you. */
static void build_dance(int a, int bursts, int zones) {
    add_step(a, zones ? 0.80f : 0.90f, -1, 0, 0, 0, -2.0f, 4.0f, PO_CROUCH, 0, K_NORMAL, 0, 0);
    for (int b = 0; b < bursts; b++) {
        for (int s = 0; s < 4; s++) {
            int last = (b == bursts - 1 && s == 3);
            add_step(a, last ? 0.34f : 0.17f, last ? 0.16f : 0.08f, last ? 62 : 36, last ? 3.9f : 3.4f, 160,
                     last ? 7.0f : 6.0f, 2.2f, PO_FLURRY, 0, K_NORMAL, 0, zones ? 8.0f : 0);
        }
        if (b < bursts - 1) add_step(a, 0.32f, -1, 0, 0, 0, 0, 5.0f, PO_CROUCH, 0, K_NORMAL, 0, 0);
    }
    if (zones >= 1) add_step(a, 0.9f, -1, 0, 0, 0, 0, 0, PO_RAISE, 0, K_ZONE_SELF, 0.7f, 0);
    if (zones >= 2) add_step(a, 0.6f, -1, 0, 5.0f, 0, 0, 0, PO_RAISE, 0, K_ZONE_PLAYER, 1.1f, 0);
    add_step(a, zones ? 0.8f : 1.0f, -1, 0, 0, 0, 0, 0, PO_STANCE, 0, K_NORMAL, 0, 0);
}

static void build_moves(void) {
    memset(NSTEPS, 0, sizeof NSTEPS);
    int a;
    /* Two-beat slash then a lunging thrust (both can be parried). */
    a = A_COMBO;
    add_step(a, 0.60f, -1, 0, 0, 0, 1.5f, 6.0f, PO_WIND, 0, K_NORMAL, 0, 0);
    add_step(a, 0.38f, 0.16f, 85, 3.7f, 130, 5.0f, 1.5f, PO_SLASH, HF_PARRY, K_NORMAL, 0, 0);
    add_step(a, 0.36f, -1, 0, 0, 0, 0, 6.0f, PO_REWIND, 0, K_NORMAL, 0, 0);
    add_step(a, 0.42f, 0.22f, 110, 4.6f, 60, 9.0f, 1.0f, PO_THRUST, HF_PARRY, K_NORMAL, 0, 0);
    add_step(a, 0.75f, -1, 0, 0, 0, 0, 0, PO_STANCE, 0, K_NORMAL, 0, 0);
    build_dance(A_DANCE, 3, 0);
    build_dance(A_DANCE2, 4, 1);
    build_dance(A_DANCE3, 6, 2);
    /* Leaping dive. */
    a = A_DIVE;
    add_step(a, 0.45f, -1, 0, 0, 0, 0, 5.0f, PO_CROUCH, 0, K_NORMAL, 0, 0);
    add_step(a, 0.75f, 0.73f, 120, 4.3f, 360, 0, 0, PO_LEAP, HF_AOE, K_LEAP, 4.0f, 0);
    add_step(a, 0.85f, -1, 0, 0, 0, 0, 0, PO_STANCE, 0, K_NORMAL, 0, 0);
    /* Spin slash. */
    a = A_SPIN;
    add_step(a, 0.50f, -1, 0, 0, 0, 0, 5.0f, PO_CROUCH, 0, K_NORMAL, 0, 0);
    add_step(a, 0.45f, 0.20f, 90, 3.9f, 360, 3.0f, 0, PO_SPIN, HF_AOE, K_NORMAL, 0, 0);
    add_step(a, 0.75f, -1, 0, 0, 0, 0, 0, PO_STANCE, 0, K_NORMAL, 0, 0);
    /* Gap-closing lunge. */
    a = A_LUNGE;
    add_step(a, 0.40f, -1, 0, 0, 0, 0, 6.0f, PO_REWIND, 0, K_NORMAL, 0, 0);
    add_step(a, 0.32f, 0.26f, 85, 4.2f, 50, 16.0f, 0.5f, PO_THRUST, HF_PARRY, K_NORMAL, 0, 0);
    add_step(a, 0.60f, -1, 0, 0, 0, 0, 0, PO_STANCE, 0, K_NORMAL, 0, 0);
    /* Rot bloom under your feet. */
    a = A_BLOOM;
    add_step(a, 0.70f, -1, 0, 0, 0, 0, 0, PO_RAISE, 0, K_NORMAL, 0, 0);
    add_step(a, 0.30f, -1, 0, 0, 0, 0, 0, PO_RAISE, 0, K_ZONE_PLAYER, 1.3f, 0);
    add_step(a, 0.90f, -1, 0, 0, 0, 0, 0, PO_STANCE, 0, K_NORMAL, 0, 0);
    /* Petal volley. */
    a = A_PETALS;
    add_step(a, 0.60f, -1, 0, 0, 0, 0, 6.0f, PO_RAISE, 0, K_NORMAL, 0, 0);
    add_step(a, 0.35f, 0.10f, 0, 0, 0, 0, 0, PO_SLASH, 0, K_PETALS, 0, 0);
    add_step(a, 0.70f, -1, 0, 0, 0, 0, 0, PO_STANCE, 0, K_NORMAL, 0, 0);
    /* Rain of rot: four blooms chase you one after another (third phase on). */
    a = A_RAIN;
    add_step(a, 0.60f, -1, 0, 0, 0, 0, 4.0f, PO_RAISE, 0, K_NORMAL, 0, 0);
    for (int i = 0; i < 4; i++) add_step(a, 0.38f, -1, 0, 4.3f, 0, 0, 0, PO_RAISE, 0, K_ZONE_PLAYER, 1.0f, 0);
    add_step(a, 0.90f, -1, 0, 0, 0, 0, 0, PO_STANCE, 0, K_NORMAL, 0, 0);
    /* Petal storm: three expanding rings of petals (fourth phase on). */
    a = A_STORM;
    add_step(a, 0.70f, -1, 0, 0, 0, 0, 5.0f, PO_RAISE, 0, K_NORMAL, 0, 0);
    for (int r = 0; r < 3; r++) {
        add_step(a, 0.36f, 0.10f, 0, 0, 0, 0, 0, PO_SLASH, 0, K_RING, 0, 0);
        if (r < 2) add_step(a, 0.34f, -1, 0, 0, 0, 0, 4.0f, PO_RAISE, 0, K_NORMAL, 0, 0);
    }
    add_step(a, 0.90f, -1, 0, 0, 0, 0, 0, PO_STANCE, 0, K_NORMAL, 0, 0);
    for (int i = 0; i < NATK; i++) STEPS[i] = STEP_BUF[i];
}

/* ------------------------------------------------------------ particles */
void spawn_part(float x, float y, float z, float spd, int n, uint32_t col, float life, float size, float up) {
    for (int k = 0; k < n; k++) {
        for (int i = 0; i < 220; i++) {
            if (PT[i].live) continue;
            Part *p = &PT[i];
            float a = frand() * TAU, e = frand() * 1.4f;
            p->x = x; p->y = y; p->z = z;
            p->vx = cosf(a) * spd * (0.4f + frand()); p->vz = sinf(a) * spd * (0.4f + frand());
            p->vy = (e - 0.2f) * spd * 0.6f + up;
            p->life = p->max = life * (0.6f + frand() * 0.6f); p->size = size * (0.6f + frand() * 0.8f);
            p->col = col; p->live = 1;
            break;
        }
    }
}

/* ------------------------------------------------------------ player */
static const struct { float wind, act, rec, dmg, poise, range, arc, move, stam; } ATK[] = {
    /* L1 */ {0.18f, 0.10f, 0.30f, 55, 14, 3.0f, 120, 2.6f, 14},
    /* L2 */ {0.16f, 0.10f, 0.30f, 55, 14, 3.0f, 120, 2.6f, 14},
    /* L3 */ {0.22f, 0.12f, 0.42f, 85, 22, 3.2f, 140, 3.2f, 16},
    /* HV */ {0.34f, 0.12f, 0.52f, 135, 34, 3.3f, 130, 3.2f, 24},
    /* CH */ {0.18f, 0.14f, 0.62f, 240, 62, 3.6f, 150, 4.2f, 30},
    /* RL */ {0.16f, 0.10f, 0.36f, 80, 18, 3.1f, 110, 4.5f, 16},
    /* SK */ {0.00f, 0.12f, 0.34f, 125, 46, 3.5f, 120, 0.0f, 0},
    /* JP */ {0.00f, 0.00f, 0.00f, 125, 30, 3.2f, 360, 0.0f, 0},
    /* RP */ {0.00f, 0.00f, 0.00f, 650, 0, 4.0f, 360, 0.0f, 0},
};

static void boss_hurt(float dmg, float poise);
static void boss_stagger(int parry);

static void player_dir_to_boss(float *fx, float *fz, float *d) {
    float dx = B.x - P.x, dz = B.z - P.z, dd = sqrtf(dx * dx + dz * dz);
    if (dd < 0.01f) { dx = 0; dz = 1; dd = 1; }
    *fx = dx / dd; *fz = dz / dd; *d = dd;
}

/* Stick relative to the boss: up = towards her, right = clockwise round her view. */
static void stick_world(float *mx, float *mz, float *mag) {
    float fx, fz, d;
    player_dir_to_boss(&fx, &fz, &d);
    float rx = -fz, rz = fx;
    float m = sqrtf(I.sx * I.sx + I.sy * I.sy);
    if (m < 0.22f) { *mx = *mz = *mag = 0; return; }
    float sx = I.sx / m, sy = I.sy / m;
    float k = clampf((m - 0.22f) / 0.70f, 0, 1);
    *mx = (rx * sx + fx * sy); *mz = (rz * sx + fz * sy); *mag = k;
}

static int buffered(unsigned btn, float frames) {
    for (int i = 0; i < 12; i++)
        if (btn == (1u << i)) return press_t[i] <= frames;
    return 0;
}
static void consume(unsigned btn) {
    for (int i = 0; i < 12; i++)
        if (btn == (1u << i)) press_t[i] = 999;
}

static void face_boss(void) {
    float fx, fz, d;
    player_dir_to_boss(&fx, &fz, &d);
    P.yaw = atan2f(fx, fz);
}

static void p_begin_atk(int a) {
    P.state = P_ATK; P.atk = a; P.t = 0; P.hit_done = 0; P.trail = 1;
    P.st = fmaxf(0, P.st - ATK[a].stam); P.st_delay = 0.7f;
    if (a <= AT_L3) P.combo = a;
    face_boss();
}

static void p_begin_roll(void) {
    float mx, mz, mag;
    stick_world(&mx, &mz, &mag);
    float fx, fz, d;
    player_dir_to_boss(&fx, &fz, &d);
    P.t = 0; P.hit_done = 0;
    if (mag > 0.1f) {
        P.state = P_ROLL; P.dx = mx / sqrtf(mx * mx + mz * mz); P.dz = mz / sqrtf(mx * mx + mz * mz);
        P.st = fmaxf(0, P.st - 14); P.inv = 0;
    } else {
        P.state = P_BACKSTEP; P.dx = -fx; P.dz = -fz;
        P.st = fmaxf(0, P.st - 10);
    }
    P.st_delay = 0.6f;
    P.yaw = atan2f(P.dx, P.dz);
    if (P.state == P_BACKSTEP) face_boss();
    P.trail = 0;
}

static int try_hit_boss(int a, float dmgscale) {
    float dx = B.x - P.x, dz = B.z - P.z, d = sqrtf(dx * dx + dz * dz);
    if (d - 1.1f > ATK[a].range) return 0;
    if (ATK[a].arc < 359) {
        float ang = atan2f(dx, dz);
        if (fabsf(angdiff(P.yaw, ang)) > ATK[a].arc * 0.5f * PI / 180.0f) return 0;
    }
    boss_hurt(ATK[a].dmg * dmgscale, ATK[a].poise);
    return 1;
}

/* outcome: 0 dodged, 1 hit, 2 blocked, 3 parried */
static int p_take_hit(float dmg, float rotb, int flags, float sx, float sz) {
    if (P.state == P_DEAD || scene != S_FIGHT) return 0;
    if (god_mode) return 0;
    if (P.inv > 0) { stats.dodged++; return 0; }
    float raw = dmg;
    dmg *= DF[diff].dmg; rotb *= DF[diff].dmg;
    float ang = atan2f(sx - P.x, sz - P.z);
    int front = fabsf(angdiff(P.yaw, ang)) < 1.75f;
    if (P.guarding && P.state == P_IDLE && !(flags & HF_NOBLOCK) && (front || (flags & HF_AOE))) {
        if (P.guard_t < DF[diff].parry && (flags & HF_PARRY)) {
            stats.parried++;
            boss_stagger(1);
            hitstop = 9; shake = 0.5f;
            spawn_part(P.x + sinf(P.yaw) * 1.2f, 1.2f, P.z + cosf(P.yaw) * 1.2f, 6, 26, COL(255, 240, 160), 0.5f, 0.2f, 1);
            P.inv = 0.25f;
            return 3;
        }
        stats.blocked++;
        P.st -= dmg * 0.55f; P.st_delay = 1.0f;
        P.hp -= dmg * 0.10f; P.rot += rotb * 0.3f;
        spawn_part(P.x + sinf(P.yaw) * 1.0f, 1.2f, P.z + cosf(P.yaw) * 1.0f, 4, 12, COL(255, 210, 120), 0.35f, 0.15f, 0.5f);
        shake = fmaxf(shake, 0.12f);
        if (P.st <= 0) { P.st = 0; P.state = P_GUARDBREAK; P.t = 0; P.heal_done = 1; }
        if (P.hp <= 0) { P.hp = 0; P.state = P_DEAD; P.t = 0; }
        return 2;
    }
    stats.hits_taken++;
    P.hp -= dmg; P.rot += rotb;
    float ls = (B.phase >= 2 ? 0.28f + 0.03f * (float)(B.phase - 2) : 0.18f) * raw * DF[diff].ls;     /* she drinks your blood */
    if (B.state != B_TRANS && B.state != B_DEAD) {
        B.hp = fminf(B.hpmax, B.hp + ls);
        spawn_part(B.x, 2.0f, B.z, 2, 8, COL(255, 70, 90), 0.8f, 0.18f, 2.5f);
    }
    spawn_part(P.x, 1.2f, P.z, 5, 18, COL(255, 60, 60), 0.5f, 0.16f, 1);
    shake = fmaxf(shake, dmg > 80 ? 0.45f : 0.25f);
    hitstop = dmg > 80 ? 5 : 3;
    if (P.hp <= 0) { P.hp = 0; P.state = P_DEAD; P.t = 0; P.vy = 0; return 1; }
    if (P.state != P_JUMP && (P.stun_cd <= 0 || dmg >= 100)) {
        P.stun_cd = 1.0f;
        float ox = P.x - sx, oz = P.z - sz, od = sqrtf(ox * ox + oz * oz);
        if (od < 0.01f) od = 1;
        P.dx = ox / od; P.dz = oz / od;
        P.state = P_STUN; P.t = 0; P.heal_done = 1; P.hit_done = 1;
        P.guard_t = 99; P.trail = 0;
    }
    return 1;
}

static void p_clamp(void) {
    if (!(P.state == P_ROLL && P.inv > 0)) {
        float dx = P.x - B.x, dz = P.z - B.z, d = sqrtf(dx * dx + dz * dz);
        if (d < 1.55f && d > 0.001f && P.y < 1.0f) { P.x = B.x + dx / d * 1.55f; P.z = B.z + dz / d * 1.55f; }
    }
    float r = sqrtf(P.x * P.x + P.z * P.z);      /* the wall wins over the boss push */
    if (r > ARENA_R - 0.6f) { P.x *= (ARENA_R - 0.6f) / r; P.z *= (ARENA_R - 0.6f) / r; }
}

static void p_update(void) {
    float mx, mz, mag, fx, fz, d;
    stick_world(&mx, &mz, &mag);
    player_dir_to_boss(&fx, &fz, &d);
    float want_yaw = atan2f(fx, fz);

    if (P.inv > 0) P.inv -= DT;
    if (P.stun_cd > 0) P.stun_cd -= DT;
    if (P.land > 0) P.land -= DT;
    P.trail = fmaxf(0, P.trail - DT * 3);

    /* R: press = roll towards the stick; keep holding after the roll = sprint */
    if (I.held & BTN_R) cross_held += DT; else cross_held = 0;
    /* guard */
    int lheld = (I.held & BTN_L) != 0;
    if (I.pressed & BTN_L) P.guard_t = 0;
    P.guarding = lheld && (P.state == P_IDLE);
    if (lheld) P.guard_t += DT; else P.guard_t = 99;

    /* rot */
    if (P.rot_t > 0) {
        P.rot_t -= DT;
        P.hp -= 14.0f * DT;
        if ((int)(gtime * 12) % 3 == 0) spawn_part(P.x, 1.5f, P.z, 1.5f, 1, COL(200, 60, 120), 0.7f, 0.12f, 1.2f);
        if (P.hp <= 0 && P.state != P_DEAD) { P.hp = 0; P.state = P_DEAD; P.t = 0; }
    } else {
        if (P.rot >= 100) { P.rot = 0; P.rot_t = 10; shake = 0.4f; P.hp -= 40; }
        else P.rot = fmaxf(0, P.rot - 5.0f * DT);
    }

    /* stamina */
    int spending = (P.state == P_ROLL || P.state == P_BACKSTEP || P.state == P_ATK || P.state == P_SKILL || P.sprint);
    if (P.st_delay > 0) P.st_delay -= DT;
    else if (!spending && P.state != P_GUARDBREAK) P.st = fminf(SMAX, P.st + (P.guarding ? 18.0f : 38.0f) * DT);

    P.sprint = 0;
    float spd_vis = 0;

    switch (P.state) {
    case P_DEAD: P.t += DT; break;

    case P_STUN: {
        P.t += DT;
        if (P.t < 0.22f) { P.x += P.dx * 3.0f * DT; P.z += P.dz * 3.0f * DT; }
        if (P.t > 0.5f) P.state = P_IDLE;
        break;
    }
    case P_GUARDBREAK:
        P.t += DT;
        if (P.t < 0.3f) { P.x -= fx * 2.0f * DT; P.z -= fz * 2.0f * DT; }
        if (P.t > 1.0f) { P.state = P_IDLE; P.st = fmaxf(P.st, 20); }
        break;

    case P_ROLL: case P_BACKSTEP: {
        float dur = P.state == P_ROLL ? 0.62f : 0.46f;
        float i0 = P.state == P_ROLL ? 0.03f : 0.0f, i1 = P.state == P_ROLL ? 0.42f : 0.22f;
        P.t += DT;
        P.inv = (P.t >= i0 && P.t < i1) ? 0.05f : 0;
        float sp = (P.state == P_ROLL ? 8.2f : 6.2f) * (1.0f - 0.65f * sat(P.t / dur));
        P.x += P.dx * sp * DT; P.z += P.dz * sp * DT;
        if (P.state == P_BACKSTEP) P.yaw = want_yaw;
        spd_vis = sp;
        /* roll attack: Square near the end of a roll */
        if (P.state == P_ROLL && P.t > 0.25f && buffered(BTN_CROSS, 14) && P.st > 0) {
            consume(BTN_CROSS); P.inv = 0; p_begin_atk(AT_ROLL); break;
        }
        if (P.t >= dur) { P.state = P_IDLE; P.inv = 0; }
        break;
    }

    case P_ATK: {
        const __typeof__(ATK[0]) *a = &ATK[P.atk];
        P.t += DT;
        float act0 = a->wind, act1 = a->wind + a->act, tot = act1 + a->rec;
        if (P.t < act1) {
            float k = 1.0f - P.t / act1;
            P.x += fx * a->move * k * DT; P.z += fz * a->move * k * DT;
            if (d < 1.8f) { P.x -= fx * a->move * k * DT; P.z -= fz * a->move * k * DT; }
        }
        if (!P.hit_done && P.t >= act0 && P.t < act1) {
            float sc = 1.0f;
            if (P.atk == AT_CHARGED) sc = 0.65f + 0.35f * sat(P.charge / 1.0f) + 0.0f;
            if (try_hit_boss(P.atk, sc)) P.hit_done = 1;
        }
        P.yaw += clampf(angdiff(P.yaw, want_yaw), -0.06f, 0.06f) * (P.t < act0 ? 1.0f : 0.0f);
        if (P.t > act1) {
            if (buffered(BTN_R, 12) && P.st > 0 && P.t > act1 + 0.05f) { consume(BTN_R); p_begin_roll(); break; }
            if (P.atk <= AT_L3 && P.t > act1 + a->rec * 0.30f && buffered(BTN_CROSS, 14) && P.st > 0) {
                consume(BTN_CROSS); p_begin_atk(P.atk == AT_L3 ? AT_L1 : P.atk + 1); break;
            }
            if (P.t > act1 + a->rec * 0.45f && buffered(BTN_SQUARE, 10) && P.st > 0 && P.atk <= AT_L3) {
                consume(BTN_SQUARE); P.state = P_CHARGE; P.t = 0; P.charge = 0; break;
            }
        }
        if (P.t >= tot) { P.state = P_IDLE; if (P.atk > AT_L3) P.combo = 0; }
        break;
    }

    case P_CHARGE: {
        P.t += DT; P.charge = P.t;
        P.x += mx * 1.2f * mag * DT; P.z += mz * 1.2f * mag * DT;
        P.yaw += clampf(angdiff(P.yaw, want_yaw), -0.2f, 0.2f);
        if (!(I.held & BTN_SQUARE) || P.t > 1.2f) {
            if (P.t < 0.22f) p_begin_atk(AT_HEAVY); else p_begin_atk(AT_CHARGED);
        } else if (buffered(BTN_R, 3)) { consume(BTN_R); p_begin_roll(); }
        break;
    }

    case P_HEAL: case P_FPHEAL: {
        float dur = P.state == P_HEAL ? 1.35f : 1.1f, at = P.state == P_HEAL ? 0.8f : 0.6f;
        P.t += DT;
        P.x += mx * 1.3f * mag * DT; P.z += mz * 1.3f * mag * DT;
        P.yaw += clampf(angdiff(P.yaw, want_yaw), -0.2f, 0.2f);
        spd_vis = 1.3f * mag;
        if (!P.heal_done && P.t >= at) {
            P.heal_done = 1;
            if (P.state == P_HEAL) { P.hp = fminf(PMAX, P.hp + 270); spawn_part(P.x, 1.2f, P.z, 2.5f, 22, COL(255, 190, 70), 0.9f, 0.18f, 2); }
            else { P.fp = fminf(FMAX, P.fp + 40); spawn_part(P.x, 1.2f, P.z, 2.5f, 22, COL(90, 150, 255), 0.9f, 0.18f, 2); }
        }
        if (P.t >= dur) P.state = P_IDLE;
        break;
    }

    case P_SKILL: {
        P.t += DT;
        if (P.t < 0.22f) {
            P.inv = 0.05f;
            float sp = 15.0f * (1.0f - 0.4f * P.t / 0.22f);
            if (d > 2.0f || (P.dx * fx + P.dz * fz) < 0.5f) { P.x += P.dx * sp * DT; P.z += P.dz * sp * DT; }
            P.trail = 1;
        } else if (P.t < 0.36f) {
            if (P.t >= 0.24f && !P.hit_done) {
                face_boss();
                if (try_hit_boss(AT_SKILL, 1.0f)) P.hit_done = 1;
                P.trail = 1;
            }
        }
        if (P.t >= 0.70f) P.state = P_IDLE;
        break;
    }

    case P_RIPOSTE: {
        P.t += DT; P.inv = 0.1f;
        if (P.t >= 0.55f && !P.hit_done) {
            P.hit_done = 1;
            boss_hurt(ATK[AT_RIPOSTE].dmg, 0);
            hitstop = 8; shake = 0.7f;
            spawn_part(B.x, 1.5f, B.z, 7, 40, COL(255, 230, 140), 0.7f, 0.22f, 1);
            B.parry_stagger = 0;
            if (B.state == B_STAGGER) { B.state = B_IDLE; B.cd = 0.9f; B.immune = 3.0f; }
        }
        if (P.t >= 1.25f) { P.state = P_IDLE; P.inv = 0; }
        break;
    }

    case P_JUMP: {
        P.t += DT;
        P.vy -= 18.0f * DT; P.y += P.vy * DT;
        P.x += P.dx * 4.2f * DT; P.z += P.dz * 4.2f * DT;
        if (!P.airatk && buffered(BTN_CROSS, 8) && P.st > 0) {
            consume(BTN_CROSS); P.airatk = 1; P.st = fmaxf(0, P.st - 16); P.st_delay = 0.7f; P.hit_done = 0; P.trail = 1;
        }
        if (P.airatk && !P.hit_done && P.y < 1.6f && P.vy < 0) {
            face_boss();
            if (try_hit_boss(AT_JUMP, 1.0f)) P.hit_done = 1;
        }
        P.yaw += clampf(angdiff(P.yaw, want_yaw), -0.15f, 0.15f);
        if (P.y <= 0 && P.vy < 0) { P.y = 0; P.vy = 0; P.state = P_IDLE; P.land = P.airatk ? 0.35f : 0.15f; }
        break;
    }

    case P_IDLE: default: {
        /* movement */
        int sprint = (cross_held > 0.35f) && mag > 0.3f && P.st > 0 && !P.guarding;
        float sp = (P.guarding ? 2.6f : 4.6f) * mag;
        if (sprint) { sp = 7.4f; P.sprint = 1; P.st -= 9.0f * DT; P.st_delay = 0.5f; if (P.st < 0) P.st = 0; }
        if (P.land > 0) sp *= 0.3f;
        P.x += mx * sp * DT; P.z += mz * sp * DT;
        spd_vis = sp;
        if (sprint) P.yaw += clampf(angdiff(P.yaw, atan2f(mx, mz)), -0.3f, 0.3f);
        else P.yaw += clampf(angdiff(P.yaw, want_yaw), -0.25f, 0.25f);
        if (P.land > 0) break;

        /* actions, in priority order */
        if (buffered(BTN_R, 12) && P.st > 0) { consume(BTN_R); p_begin_roll(); break; }
        if (buffered(BTN_CROSS, 10) && B.state == B_STAGGER && d < 4.2f && B.t >= 0) {
            consume(BTN_CROSS);
            P.state = P_RIPOSTE; P.t = 0; P.hit_done = 0;
            P.x = B.x - fx * 1.9f; P.z = B.z - fz * 1.9f; face_boss();
            B.t = fminf(B.t, 0.2f);    /* hold her in the stagger while you strike */
            break;
        }
        if (buffered(BTN_CROSS, 10) && P.st > 0) { consume(BTN_CROSS); p_begin_atk(AT_L1); break; }
        if (buffered(BTN_SQUARE, 6) && P.st > 0) { consume(BTN_SQUARE); P.state = P_CHARGE; P.t = 0; P.charge = 0; break; }
        if (buffered(BTN_CIRCLE, 8) && P.flasks > 0) {
            consume(BTN_CIRCLE); P.flasks--; P.state = P_HEAL; P.t = 0; P.heal_done = 0; break;
        }
        if (buffered(BTN_LEFT, 8) && P.fpflasks > 0) {
            consume(BTN_LEFT); P.fpflasks--; P.state = P_FPHEAL; P.t = 0; P.heal_done = 0; break;
        }
        if (buffered(BTN_TRI, 8) && P.fp >= 12 && P.st > 0) {
            consume(BTN_TRI); P.fp -= 12; P.state = P_SKILL; P.t = 0; P.hit_done = 0;
            if (mag > 0.1f) { float l = sqrtf(mx * mx + mz * mz); P.dx = mx / l; P.dz = mz / l; }
            else { P.dx = fx; P.dz = fz; }
            P.yaw = atan2f(P.dx, P.dz);
            break;
        }
        if (buffered(BTN_UP, 8) && P.st >= 10) {
            consume(BTN_UP); P.st -= 10; P.st_delay = 0.6f;
            P.state = P_JUMP; P.t = 0; P.vy = 6.6f; P.airatk = 0;
            if (mag > 0.1f) { float l = sqrtf(mx * mx + mz * mz); P.dx = mx / l * mag; P.dz = mz / l * mag; }
            else { P.dx = P.dz = 0; }
            break;
        }
        break;
    }
    }

    P.speed += (spd_vis - P.speed) * 0.25f;
    P.walk += P.speed * DT * 2.2f;
    p_clamp();
}

/* ------------------------------------------------------------ boss */
static void spawn_zone(float x, float z, float r, float delay, float dmg, float rotb) {
    for (int i = 0; i < NZN; i++) if (!ZN[i].live) {
        ZN[i].x = x; ZN[i].z = z; ZN[i].r = r; ZN[i].delay = delay; ZN[i].t = 0;
        ZN[i].dmg = dmg; ZN[i].rotb = rotb; ZN[i].live = 1; ZN[i].popped = 0;
        return;
    }
}
static void spawn_petals(void) {
    float base = atan2f(P.x - B.x, P.z - B.z);
    for (int k = -2; k <= 2; k++) {
        for (int i = 0; i < NPJ; i++) if (!PJ[i].live) {
            float a = base + k * 0.22f;
            PJ[i].x = B.x + sinf(a) * 1.5f; PJ[i].z = B.z + cosf(a) * 1.5f; PJ[i].y = 1.3f;
            PJ[i].vx = sinf(a) * 13.0f; PJ[i].vz = cosf(a) * 13.0f; PJ[i].life = 2.0f; PJ[i].live = 1;
            break;
        }
    }
}

static void spawn_ring(float off) {
    for (int k = 0; k < 12; k++) {
        float a = off + (float)k * TAU / 12.0f;
        for (int i = 0; i < NPJ; i++) if (!PJ[i].live) {
            PJ[i].x = B.x + sinf(a) * 1.6f; PJ[i].z = B.z + cosf(a) * 1.6f; PJ[i].y = 1.0f;
            PJ[i].vx = sinf(a) * 8.5f; PJ[i].vz = cosf(a) * 8.5f; PJ[i].life = 2.8f; PJ[i].live = 1;
            break;
        }
    }
}

static void enter_step(void) {
    const Step *s = &STEPS[B.atk][B.step];
    B.st_t = 0; B.hit_done = 0; B.pose = s->pose;
    float to_p = atan2f(P.x - B.x, P.z - B.z);
    if (s->kind == K_LEAP) {
        float d = sqrtf((P.x - B.x) * (P.x - B.x) + (P.z - B.z) * (P.z - B.z));
        float k = d > 1.2f ? (d - 0.9f) / d : 0;
        B.sx = B.x; B.sz = B.z;
        B.tgx = B.x + (P.x - B.x) * k; B.tgz = B.z + (P.z - B.z) * k;
        B.yaw = to_p;
    }
    if (s->kind == K_ZONE_PLAYER) spawn_zone(P.x, P.z, s->range > 0 ? s->range : 6.5f, s->aux, 95, 70);
    if (s->kind == K_ZONE_SELF) spawn_zone(B.x, B.z, s->range > 0 ? s->range : 6.2f, s->aux, 90, 65);
    if (s->pose == PO_SPIN || s->pose == PO_FLURRY) B.spin = 0;
}

static void boss_start_attack(int id) {
    B.state = B_ATK; B.atk = id; B.step = 0; B.last = id; B.atk_count++;
    enter_step();
}

static int pick_attack(float d) {
    int w[NATK];
    memset(w, 0, sizeof w);
    int e = boss_eff();                       /* later phases (and harder tiers) unlock more moves */
    int dn = e >= 5 ? A_DANCE3 : A_DANCE2;
    if (d > 9.0f) {
        w[A_LUNGE] = 5; w[A_DIVE] = 3;
        if (e >= 2) { w[A_PETALS] = 5; w[A_BLOOM] = 2; } else w[A_DANCE] = 1;
        if (e >= 4) w[A_STORM] = 3;
    } else if (d > 4.5f) {
        w[A_COMBO] = 2; w[A_DIVE] = 3; w[A_LUNGE] = 3;
        if (e >= 2) { w[dn] = 4; if (e >= 5) w[A_DANCE2] = 2; w[A_PETALS] = 2; w[A_BLOOM] = 3; } else w[A_DANCE] = 4;
        if (e >= 3) w[A_RAIN] = 3;
        if (e >= 4) w[A_STORM] = 2;
    } else {
        w[A_COMBO] = 4; w[A_SPIN] = 3; w[A_DIVE] = 1;
        if (e >= 2) { w[dn] = 4; w[A_BLOOM] = 2; } else w[A_DANCE] = 3;
        if (e >= 3) w[A_RAIN] = 2;
        if (e >= 6) w[A_STORM] = 2;
    }
    w[B.last] /= 3;
    int sum = 0;
    for (int i = 0; i < NATK; i++) sum += w[i];
    if (sum <= 0) return A_COMBO;
    int r = (int)(frand() * (float)sum);
    for (int i = 0; i < NATK; i++) { if (r < w[i]) return i; r -= w[i]; }
    return A_COMBO;
}

static void boss_stagger(int parry) {
    if (B.state == B_TRANS || B.state == B_DEAD) return;
    B.state = B_STAGGER; B.t = 0; B.parry_stagger = parry; B.poise = 0; B.pose = PO_STAGGER;
    B.immune = 0; B.spin = 0; B.y = 0; B.vy = 0;
}

static void boss_hurt(float dmg, float poise) {
    if (B.state == B_TRANS || B.state == B_DEAD || B.state == B_INTRO) return;
    float mult = B.state == B_STAGGER ? 1.35f : 1.0f;
    B.hp -= dmg * mult; B.flash = 0.12f;
    dmg_acc += dmg * mult; dmg_acc_t = 1.8f;
    B.poise += poise; stats.hits_landed++;
    hitstop = dmg >= 100 ? 5 : 3;
    shake = fmaxf(shake, dmg >= 100 ? 0.35f : 0.15f);
    spawn_part(B.x, 1.6f, B.z, 5, (int)fminf(40.0f, 8 + dmg / 8), COL(255, 225, 120), 0.45f, 0.14f, 0.6f);
    if (B.hp <= 0) {
        B.hp = 0;
        if (B.phase < boss_phases()) {
            B.state = B_TRANS; B.t = 0; B.immune = 99; B.pose = PO_RAISE;
            for (int i = 0; i < NZN; i++) ZN[i].live = 0;
            for (int i = 0; i < NPJ; i++) PJ[i].live = 0;
        } else {
            B.state = B_DEAD; B.t = 0; B.pose = PO_DOWN;
            for (int i = 0; i < NZN; i++) ZN[i].live = 0;
            for (int i = 0; i < NPJ; i++) PJ[i].live = 0;
        }
        return;
    }
    if (B.state != B_STAGGER && B.immune <= 0 && B.poise >= B.poise_max) boss_stagger(0);
}

static void boss_land_hit(const Step *s) {
    if (s->kind == K_PETALS) { spawn_petals(); return; }
    if (s->kind == K_RING) { spawn_ring((float)B.step * 0.26f); return; }
    if (s->dmg <= 0) return;
    float dx = P.x - B.x, dz = P.z - B.z, d = sqrtf(dx * dx + dz * dz);
    if (d - 0.4f > s->range) return;
    if (s->arc < 359) {
        float ang = atan2f(dx, dz);
        if (fabsf(angdiff(B.yaw, ang)) > s->arc * 0.5f * PI / 180.0f) return;
    }
    if (s->kind == K_LEAP) {
        spawn_part(B.x, 0.2f, B.z, 8, 30, COL(255, 150, 120), 0.6f, 0.25f, 1.5f);
        shake = fmaxf(shake, 0.5f);
        if (P.y > 1.0f) return;           /* jump the shockwave */
    }
    p_take_hit(s->dmg, s->rotb, s->flags, B.x, B.z);
}

static void boss_clamp(void) {
    float r = sqrtf(B.x * B.x + B.z * B.z);
    if (r > ARENA_R - 1.2f) { B.x *= (ARENA_R - 1.2f) / r; B.z *= (ARENA_R - 1.2f) / r; }
}

static void b_update(void) {
    float dx = P.x - B.x, dz = P.z - B.z, d = sqrtf(dx * dx + dz * dz);
    if (d < 0.01f) { dx = 0; dz = 1; d = 1; }
    float to_p = atan2f(dx, dz);
    if (B.flash > 0) B.flash -= DT;
    if (B.immune > 0 && B.state != B_TRANS) B.immune -= DT;
    B.poise = fmaxf(0, B.poise - 7.0f * DT);
    B.trail = fmaxf(0, B.trail - DT * 3);
    float spd = B.spd;

    switch (B.state) {
    case B_INTRO:
        B.t += DT; B.yaw += clampf(angdiff(B.yaw, to_p), -0.05f, 0.05f);
        if (B.t > 2.4f) { B.state = B_IDLE; B.cd = 0.8f; B.pose = PO_STANCE; }
        break;

    case B_TRANS: {
        B.t += DT;
        float k = sat(B.t / 4.0f);
        B.y = 1.6f * sinf(k * PI) ; B.spin += DT * 3.0f;
        B.hp = phase_hp(B.phase + 1) * smooth(k);
        B.hpmax = phase_hp(B.phase + 1);
        if ((int)(B.t * 30) % 2 == 0) spawn_part(B.x, 0.8f + B.y, B.z, 5, 3, COL(255, 80, 130), 1.0f, 0.3f, 1.5f);
        if (B.t > 4.0f) {
            B.state = B_IDLE; B.phase++; B.hp = phase_hp(B.phase); B.hpmax = B.hp; B.y = 0; B.spin = 0; B.spd = phase_spd(B.phase);
            B.cd = 0.9f; B.immune = 1.0f; B.poise_max = phase_poise(B.phase); B.pose = PO_STANCE; B.last = A_DANCE;
            spawn_part(B.x, 1.0f, B.z, 9, 80, COL(255, 90, 140), 1.2f, 0.4f, 2);
            shake = 0.8f;
        }
        break;
    }
    case B_DEAD:
        B.t += DT;
        if (B.t > 3.5f && scene == S_FIGHT) { scene = S_WIN; scene_t = 0; banner_t = 0; }
        break;

    case B_STAGGER:
        B.t += DT;
        B.pose = PO_STAGGER;
        if (B.t > (B.parry_stagger ? 2.2f : 2.4f)) {
            B.state = B_IDLE; B.cd = 0.5f; B.parry_stagger = 0; B.immune = 4.0f; B.pose = PO_STANCE;
        }
        break;

    case B_ATK: {
        const Step *s = &STEPS[B.atk][B.step];
        float t0 = B.st_t;
        B.st_t += DT * spd;
        if (s->track > 0) B.yaw += clampf(angdiff(B.yaw, to_p), -s->track * DT * spd, s->track * DT * spd);
        if (s->kind == K_LEAP) {
            float u = sat(B.st_t / s->dur);
            B.x = lerpf(B.sx, B.tgx, smooth(u)); B.z = lerpf(B.sz, B.tgz, smooth(u));
            B.y = s->aux * 4.0f * u * (1.0f - u);
            B.yaw = to_p;
        } else if (s->move != 0) {
            float mv = s->move * spd;
            if (mv > 0 && d < 1.7f) mv = 0;
            B.x += sinf(B.yaw) * mv * DT; B.z += cosf(B.yaw) * mv * DT;
        }
        if (s->pose == PO_SPIN || s->pose == PO_FLURRY) B.spin += DT * spd * (s->pose == PO_SPIN ? 14.0f : 0);
        if (s->hit_t >= 0 && !B.hit_done && t0 < s->hit_t && B.st_t >= s->hit_t) {
            B.hit_done = 1;
            if (s->pose != PO_STAGGER) boss_land_hit(s);
            B.trail = 1;
        }
        if (s->pose == PO_FLURRY || s->pose == PO_SLASH || s->pose == PO_THRUST || s->pose == PO_SPIN) B.trail = 1;
        if (B.st_t >= s->dur) {
            B.y = 0;
            B.step++;
            if (B.step >= NSTEPS[B.atk]) {
                B.state = B_IDLE; B.pose = PO_STANCE; B.spin = 0;
                B.cd = ((B.phase >= 2 ? 0.30f : 0.55f) + frand() * (B.phase >= 2 ? 0.55f : 0.75f)) * DF[diff].cd;
                if (B.cd < 0.06f) B.cd = 0.06f;
            } else enter_step();
        }
        break;
    }

    case B_IDLE: default: {
        B.pose = PO_STANCE;
        B.yaw += clampf(angdiff(B.yaw, to_p), -7.0f * DT * spd, 7.0f * DT * spd);
        float mv = 0, sx = 0, sz = 0;
        if (d > 6.0f) { mv = 5.0f * spd; sx = dx / d; sz = dz / d; }
        else if (d < 2.6f) { mv = -2.4f; sx = dx / d; sz = dz / d; }
        else {
            B.strafe_t -= DT;
            if (B.strafe_t <= 0) { B.strafe = frand() < 0.5f ? -1.0f : 1.0f; B.strafe_t = 0.8f + frand(); }
            mv = 2.6f * spd; sx = -dz / d * B.strafe; sz = dx / d * B.strafe;
        }
        B.x += sx * mv * DT; B.z += sz * mv * DT;
        B.t += DT;
        B.cd -= DT * spd;
        if (B.cd <= 0) boss_start_attack(pick_attack(d));
        break;
    }
    }
    if (B.state != B_ATK) B.y = (B.state == B_TRANS) ? B.y : 0;
    boss_clamp();
}

static void hazards_update(void) {
    if (B.phase >= 2 && scene != S_TITLE && (frame_no % 4) == 0 && B.state != B_DEAD)
        spawn_part(B.x + (frand() - 0.5f) * 3, 0.4f + frand() * 2.4f, B.z + (frand() - 0.5f) * 3, 0.5f, 1, COL(255, 100, 170), 1.4f, 0.14f, 0.6f);
    for (int i = 0; i < NZN; i++) {
        Zone *z = &ZN[i];
        if (!z->live) continue;
        if (!z->popped) {
            z->delay -= DT;
            if (z->delay <= 0) {
                z->popped = 1; z->t = 0;
                float dx = P.x - z->x, dz = P.z - z->z;
                spawn_part(z->x, 0.3f, z->z, z->r * 1.2f, 50, COL(255, 70, 140), 0.9f, 0.3f, 3.0f);
                shake = fmaxf(shake, 0.4f);
                if (sqrtf(dx * dx + dz * dz) < z->r && P.y < 0.8f) p_take_hit(z->dmg, z->rotb, HF_AOE, z->x, z->z);
            }
        } else {
            z->t += DT;
            if (z->t > 0.6f) z->live = 0;
        }
    }
    for (int i = 0; i < NPJ; i++) {
        Proj *p = &PJ[i];
        if (!p->live) continue;
        p->x += p->vx * DT; p->z += p->vz * DT; p->life -= DT;
        float dx = P.x - p->x, dz = P.z - p->z;
        if (p->life <= 0 || sqrtf(p->x * p->x + p->z * p->z) > ARENA_R + 2) { p->live = 0; continue; }
        if (dx * dx + dz * dz < 0.9f * 0.9f && P.y < 1.4f) {
            if (p_take_hit(55, 22, HF_AOE, p->x - p->vx * 0.1f, p->z - p->vz * 0.1f) || P.inv <= 0) p->live = 0;
        }
    }
    for (int i = 0; i < 220; i++) {
        Part *p = &PT[i];
        if (!p->live) continue;
        p->life -= DT;
        if (p->life <= 0) { p->live = 0; continue; }
        p->x += p->vx * DT; p->y += p->vy * DT; p->z += p->vz * DT;
        p->vy -= 4.0f * DT; p->vx *= 0.985f; p->vz *= 0.985f;
        if (p->y < 0.05f) { p->y = 0.05f; p->vy *= -0.3f; }
    }
}

/* ------------------------------------------------------------ camera */
void cam_update(int snap) {
    float dx = B.x - P.x, dz = B.z - P.z, d = sqrtf(dx * dx + dz * dz);
    if (d < 0.1f) { dx = 0; dz = 1; d = 1; }
    float ang = atan2f(dx, dz);
    if (snap) cam_yaw = ang; else cam_yaw += angdiff(cam_yaw, ang) * 0.14f;
    float close = clampf(9.0f - d, 0, 9);
    float wb = 4.8f + close * 0.30f, wl = 2.5f + close * 0.14f;
    if (snap) { cam_back = wb; cam_lift = wl; } else { cam_back += (wb - cam_back) * 0.07f; cam_lift += (wl - cam_lift) * 0.07f; }
    float sy = sinf(cam_yaw), cy = cosf(cam_yaw);
    V3 eye = { P.x - sy * cam_back + (-cy) * 0.9f, cam_lift + 0.4f + P.y * 0.5f, P.z - cy * cam_back + sy * 0.9f };
    float er = sqrtf(eye.x * eye.x + eye.z * eye.z);
    if (er > 27.0f) { eye.x *= 27.0f / er; eye.z *= 27.0f / er; }
    V3 tg = { P.x + dx * 0.5f, 1.3f + P.y * 0.4f + B.y * 0.3f, P.z + dz * 0.5f };
    if (snap) { cam_eye = eye; cam_tgt = tg; }
    else {
        cam_eye.x += (eye.x - cam_eye.x) * 0.25f; cam_eye.y += (eye.y - cam_eye.y) * 0.25f; cam_eye.z += (eye.z - cam_eye.z) * 0.25f;
        cam_tgt.x += (tg.x - cam_tgt.x) * 0.3f; cam_tgt.y += (tg.y - cam_tgt.y) * 0.3f; cam_tgt.z += (tg.z - cam_tgt.z) * 0.3f;
    }
    shake *= 0.88f;
}

/* ------------------------------------------------------------ scenes */
static void start_fight(int phase) {
    start_phase = phase;
    memset(&P, 0, sizeof P);
    P.x = 0; P.z = -11; P.yaw = 0; P.hp = PMAX; P.fp = FMAX; P.st = SMAX; P.flasks = 5; P.fpflasks = 3;
    P.state = P_IDLE; P.guard_t = 99;
    memset(&B, 0, sizeof B);
    B.x = 0; B.z = 7; B.yaw = PI; B.phase = phase; B.spd = phase_spd(phase);
    B.hpmax = phase_hp(phase); B.hp = B.hpmax;
    B.poise_max = phase_poise(phase);
    hp_ghost = P.hp; bhp_ghost = B.hp; dmg_acc = 0; dmg_acc_t = 0;
    B.state = B_INTRO; B.pose = PO_RAISE; B.last = A_COMBO; B.immune = 0; B.strafe = 1; B.strafe_t = 1;
    memset(ZN, 0, sizeof ZN); memset(PJ, 0, sizeof PJ); memset(PT, 0, sizeof PT);
    for (int i = 0; i < 16; i++) press_t[i] = 999;
    memset(&stats, 0, sizeof stats);
    hitstop = 0; shake = 0; banner_t = 0; cross_held = 0;
    scene = S_FIGHT; scene_t = 0;
    cam_update(1);
}

void game_debug_hurt_boss(float dmg) { boss_hurt(dmg, 0); }
void game_debug_god(int on) { god_mode = on; }
void game_debug_start(int phase) { start_fight(phase); B.state = B_IDLE; B.cd = 0.5f; }

void game_init(void) {
    build_moves();
    gtime = 0; frame_no = 0;
    start_fight(1);
    scene = S_TITLE; menu_sel = 0; show_help = 0;
    B.state = B_IDLE; B.cd = 99; P.z = -11;
}

static int pressed(unsigned b) { return (I.pressed & b) != 0; }

void game_update(const Input *in) {
    I = *in;
    frame_no++;
    gtime += DT;
    for (int i = 0; i < 12; i++) {
                if (I.pressed & (1u << i)) press_t[i] = 0; else if (press_t[i] < 999) press_t[i] += 1;
    }
    scene_t += DT;

    switch (scene) {
    case S_TITLE:
        cam_yaw += 0.004f;
        B.pose = PO_STANCE; B.yaw += 0.01f; B.x = 0; B.z = 6; P.x = 0; P.z = -9;
        { float r = 13.0f; cam_eye.x = sinf(cam_yaw) * r; cam_eye.z = -cosf(cam_yaw) * r * 0.9f - 2.0f; cam_eye.y = 3.8f;
          cam_tgt.x = 0; cam_tgt.y = 2.0f; cam_tgt.z = 0; }
        if (show_help) { if (pressed(BTN_CIRCLE) || pressed(BTN_CROSS) || pressed(BTN_START)) show_help = 0; return; }
        if (pressed(BTN_UP)) menu_sel = (menu_sel + 2) % 3;
        if (pressed(BTN_DOWN)) menu_sel = (menu_sel + 1) % 3;
        if (menu_sel == 1) {
            if (pressed(BTN_RIGHT)) diff = (diff + 1) % NDIFF;
            if (pressed(BTN_LEFT)) diff = (diff + NDIFF - 1) % NDIFF;
        }
        if (pressed(BTN_CROSS) || pressed(BTN_START)) {
            if (menu_sel == 0) start_fight(1);          /* every duel begins in the first phase */
            else if (menu_sel == 1) diff = (diff + 1) % NDIFF;
            else show_help = 1;
        }
        if (pressed(BTN_CIRCLE)) show_help = 0;
        { /* drifting petals on the title screen */
            if ((int)(gtime * 20) % 3 == 0) spawn_part((frand() - 0.5f) * 30, 7.0f, (frand() - 0.5f) * 30, 0.6f, 1, COL(255, 120, 150), 5.0f, 0.2f, -0.5f);
            hazards_update();
        }
        return;

    case S_PAUSE:
        if (pressed(BTN_START)) scene = S_FIGHT;
        if (pressed(BTN_SELECT)) start_fight(start_phase);
        if (pressed(BTN_TRI)) { scene = S_TITLE; menu_sel = 0; }
        return;

    case S_DEAD:
        banner_t += DT;
        hazards_update();
        if (banner_t > 2.2f) {
            if (pressed(BTN_CROSS) || pressed(BTN_START)) start_fight(start_phase);
            if (pressed(BTN_TRI)) { scene = S_TITLE; menu_sel = 0; }
        }
        cam_update(0);
        return;

    case S_WIN:
        banner_t += DT;
        hazards_update();
        if (banner_t > 2.0f) {
            if (pressed(BTN_CROSS)) start_fight(1);
            if (pressed(BTN_TRI) || pressed(BTN_START)) { scene = S_TITLE; menu_sel = 0; }
        }
        cam_update(0);
        return;
    }

    /* ---- fight ---- */
    if (pressed(BTN_START)) { scene = S_PAUSE; return; }
    if (pressed(BTN_SELECT)) { start_fight(start_phase); return; }
    if (hitstop > 0) { hitstop--; cam_update(0); return; }

    p_update();
    b_update();
    hazards_update();
    cam_update(0);

    if (P.hp > hp_ghost) hp_ghost = P.hp; else hp_ghost += (P.hp - hp_ghost) * 0.025f;
    if (B.hp > bhp_ghost) bhp_ghost = B.hp; else bhp_ghost += (B.hp - bhp_ghost) * 0.025f;
    if (dmg_acc_t > 0) { dmg_acc_t -= DT; if (dmg_acc_t <= 0) dmg_acc = 0; }
    if (P.state == P_DEAD && P.t > 1.4f && scene == S_FIGHT) { scene = S_DEAD; banner_t = 0; deaths++; }
}

void game_info(GameInfo *g) {
    *g = stats;
    g->nphases = boss_phases();
    g->scene = scene; g->phase = B.phase; g->pstate = P.state; g->bstate = B.state; g->batk = B.atk; g->bstep = B.step;
    g->flasks = P.flasks; g->fpflasks = P.fpflasks; g->php = P.hp; g->pmax = PMAX; g->pst = P.st; g->pfp = P.fp;
    g->pinv = P.inv; g->rot = P.rot; g->rotted = P.rot_t > 0; g->bhp = B.hp; g->bhpmax = B.hpmax;
    g->px = P.x; g->pz = P.z; g->bx = B.x; g->bz = B.z;
    g->dist = sqrtf((P.x - B.x) * (P.x - B.x) + (P.z - B.z) * (P.z - B.z));
    g->riposte_ready = B.state == B_STAGGER;
    g->frames = frame_no;
    g->hit_in = 99; g->hit_parry = 0;
    if (B.state == B_ATK) {
        float acc = 0;
        for (int k = B.step; k < NSTEPS[B.atk]; k++) {
            const Step *s = &STEPS[B.atk][k];
            float start = (k == B.step) ? B.st_t : 0;
            if (s->hit_t >= 0 && s->kind != K_PETALS && s->dmg > 0 && start <= s->hit_t && !(k == B.step && B.hit_done)) {
                g->hit_in = (acc + s->hit_t - start) / B.spd; g->hit_parry = (s->flags & HF_PARRY) != 0; break;
            }
            acc += s->dur - start;
        }
    }
}

void game_draw(void) { draw_scene(); }
