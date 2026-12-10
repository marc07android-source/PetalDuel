#ifndef INTERNAL_H
#define INTERNAL_H
#include "game.h"
#include <math.h>
#include <string.h>

#define PI 3.14159265f
#define TAU 6.2831853f
#define DT (1.0f / 60.0f)
#define ARENA_R 25.0f
#define PMAX 700.0f
#define SMAX 120.0f
#define FMAX 80.0f

/* ---------- player ---------- */
enum { P_IDLE, P_ROLL, P_BACKSTEP, P_ATK, P_CHARGE, P_HEAL, P_FPHEAL, P_STUN, P_SKILL,
       P_JUMP, P_RIPOSTE, P_GUARDBREAK, P_DEAD };

typedef struct {
    float x, y, z, vy, yaw;
    float hp, fp, st, st_delay;
    int flasks, fpflasks;
    int state, atk, combo;       /* atk: index into the attack table */
    float t;                     /* time in state */
    float dx, dz;                /* roll / dash direction */
    int hit_done, airatk, heal_done;
    float inv;                   /* i-frame time left */
    float guard_t;               /* time L has been held */
    int guarding;
    float rot, rot_t;            /* scarlet-rot buildup (0..100) and rot time left */
    float charge;
    float walk;                  /* walk cycle phase */
    float speed;                 /* visual speed */
    float land;                  /* landing recovery */
    int sprint;
    float trail;                 /* >0 while the blade should leave a trail */
    float stun_cd;               /* poise: no new hit-stun while this is running */
} Player;

/* ---------- boss ---------- */
enum { B_IDLE, B_ATK, B_STAGGER, B_TRANS, B_DEAD, B_INTRO };
enum { A_COMBO, A_DANCE, A_DANCE2, A_DIVE, A_SPIN, A_LUNGE, A_BLOOM, A_PETALS, A_RAIN, A_STORM, A_DANCE3, NATK };
enum { K_NORMAL, K_LEAP, K_ZONE_PLAYER, K_ZONE_SELF, K_PETALS, K_RING };
enum { HF_PARRY = 1, HF_AOE = 2, HF_NOBLOCK = 4 };

typedef struct {
    float dur, hit_t, dmg, range, arc, move, track, aux, rotb;
    uint8_t pose, flags, kind;
} Step;

typedef struct {
    float x, y, z, vy, yaw, spin;
    float hp, hpmax;
    int phase, state, atk, step, pose, last, hit_done, parry_stagger;
    float t, st_t, poise, poise_max, cd, tgx, tgz, sx, sz, strafe, strafe_t, flash, immune, spd;
    float trail;
    int atk_count;
} Boss;

typedef struct { float x, z, r, delay, t, dmg, rotb; int live, popped; } Zone;
typedef struct { float x, y, z, vx, vz, life; int live; } Proj;
typedef struct { float x, y, z, vx, vy, vz, life, max, size; uint32_t col; int live; } Part;

enum { PO_STANCE, PO_SLASH, PO_REWIND, PO_THRUST, PO_CROUCH, PO_FLURRY, PO_LEAP, PO_SPIN, PO_RAISE,
       PO_STAGGER, PO_DOWN, PO_WIND };
enum { AT_L1, AT_L2, AT_L3, AT_HEAVY, AT_CHARGED, AT_ROLL, AT_SKILL, AT_JUMP, AT_RIPOSTE };

enum { S_TITLE, S_FIGHT, S_PAUSE, S_DEAD, S_WIN };

extern Player P;
extern Boss B;
#define NZN 10
#define NPJ 40
#define NDIFF 7
#define MAXPH 6
extern Zone ZN[NZN];
extern Proj PJ[NPJ];
int boss_phases(void);
extern Part PT[220];
extern int scene, menu_sel, show_help;
extern float scene_t, gtime, shake, cam_yaw, cam_back, cam_lift;
extern V3 cam_eye, cam_tgt;
extern int hitstop;
extern float banner_t;
extern GameInfo stats;
extern int diff, deaths;
extern float hp_ghost, bhp_ghost, dmg_acc, dmg_acc_t;
extern unsigned long frame_no;

extern const Step *STEPS[NATK];
extern int NSTEPS[NATK];

float clampf(float v, float a, float b);
float lerpf(float a, float b, float t);
float sat(float v);
float smooth(float t);
float angdiff(float a, float b);
float frand(void);
void spawn_part(float x, float y, float z, float spd, int n, uint32_t col, float life, float size, float up);
void cam_update(int snap);

void draw_scene(void);
void camera_basis(V3 *f, V3 *r, V3 *u);
int project_pt(V3 p, float *sx, float *sy);
#endif
