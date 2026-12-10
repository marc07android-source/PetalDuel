# Petal Duel (PSP homebrew boss trainer)

Practise souls-style boss duels on a PSP. The camera is always locked on the boss, so the
stick is only for movement and the face buttons do everything else. Low-poly, Gouraud-shaded,
sunset-lit arena in the spirit of early arcade racers; all geometry is drawn by the GPU, no image
files in the game, no heap allocation.

**Boss 1: Vespera, Blade of the Bloom.** An original duelist built to practise the same skills as
a fast, lifestealing, two-life boss: dodging a long flurry of fast slashes, parrying, punishing
openings, and surviving a bloom of scarlet-rot in the second life. (She is not a copy of any
FromSoftware character.)

## Controls
| Button | Action |
|---|---|
| Analog stick | Move (up = towards the boss, left/right = circle round her) |
| R | Roll in the direction of the stick (backstep away from the boss with no stick). Hold after rolling: sprint |
| Cross | Light attack, 3-hit combo. After a roll: roll attack. In the air: jump attack. On a staggered boss: **riposte** |
| Square | Heavy attack. Hold: charged heavy |
| Circle | Healing flask (5). You are vulnerable while drinking |
| L | Guard. Tap just before a parryable hit: **parry** |
| Triangle | Phantom Step: dash slash (12 FP) |
| D-pad Up / Left | Jump / FP flask (3) |
| Start / Select | Pause / restart |

## Combat rules implemented
Stamina with regen delay, HP, FP, flasks, roll i-frames, hit-stun with a short poise window,
guard with stamina drain and guard break, timed parry and riposte, boss poise and stagger,
boss lifesteal on unblocked hits, scarlet-rot buildup and rot status, a second life with a new
move set (rot blooms on the ground, petal volleys, longer flurry), hit-stop and camera shake.
Numbers are my own balance, not Elden Ring's data (see `src/game.c`, `ATK[]` and `build_moves()`).

## Difficulty and phases (title menu, Left/Right on the DIFFICULTY row)
Every duel starts in phase 1 and every tier has at least two phases. When a phase's health bar empties she
blooms into the next one with a new look (armour colour, wings, glow) and a fresh health bar.

| Tier | Phases | Boss HP | Damage to you | Speed | Attack pauses | Lifesteal | Parry window |
|---|---|---|---|---|---|---|---|
| Normal | 2 | x0.75 | x0.60 | x0.90 | x1.5 | x0.4 | 0.32 s |
| Hard (the standard duel) | 2 | x1.0 | x1.0 | x1.0 | x1.0 | x1.0 | 0.25 s |
| Very Hard | 3 | x1.3 | x1.3 | x1.10 | x0.75 | x1.3 | 0.22 s |
| Extreme | 3 | x1.7 | x1.75 | x1.22 | x0.50 | x1.9 | 0.18 s |
| Nightmare | 4 | x1.8 | x2.2 | x1.30 | x0.40 | x2.2 | 0.16 s |
| Calamity | 5 | x1.9 | x2.7 | x1.38 | x0.32 | x2.5 | 0.14 s |
| Apocalypse | 6 | x2.0 | x3.4 | x1.46 | x0.25 | x3.0 | 0.12 s |

Base health per phase is 1800, 2200, then 1500 for each later phase (times the tier's HP factor); boss speed
also rises with each phase. Harder tiers borrow later-phase moves early (Extreme and Nightmare use the
second-phase set from the start, Calamity and Apocalypse the third).

New attacks by phase: phase 2 rot blooms, petal volleys and a longer flurry; phase 3 **Rain of Rot** (four
blooms chase you); phase 4 **Petal Storm** (three expanding rings); phase 5 **Tempest** (six-burst flurry
ending in two blooms). Tier and phase tables are `DF[]`, `NPH[]`, `MB[]` and `phase_hp()` in `src/game.c`.
There is still one boss; the system is ready for more.

## Interface
Souls-style: framed HP / FP / stamina bars top left with a pale trail showing recent damage, boss bar
at the bottom with a running damage counter, quick slots (FP flask, healing flask, Phantom Step),
death counter, boss name banner on engagement, a darkened "YOU DIED" band, "VICTORY ACHIEVED",
low-health red vignette, and a riposte prompt on a staggered boss.

## Build
**GitHub:** upload the folder (keep `.github`), open *Actions*, download the `PetalDuel` artifact.
**Local:** install PSPDEV and run `make`.
Copy `EBOOT.PBP` to `PSP/GAME/PetalDuel/` (custom firmware needed).

## PC test harness
`sh tests/run.sh` builds `host/` (a software stand-in for the PSP GPU) and checks stamina, flasks,
roll i-frames, dodge, parry and riposte, that every tier starts in phase 1 and plays through all of its
phases to a win, a six-minute stress run of the last phase, and NaN/out-of-arena safety.
`host/test shots DIR` writes screenshots (PPM).

## Honest status
- The PSP build (`src/psp_main.c`) has **not** been compiled with the real PSPSDK or run on
  hardware. It was syntax-checked only against stub headers. Frame rate on a real PSP is untested.
- Difficulty has not been tuned by a human. My test bot cannot win on any tier (it survives about 66 s on
  Normal and 8 s on Apocalypse), so the numbers are a starting point; they are easy to change in `DF[]`.
- No sound.
