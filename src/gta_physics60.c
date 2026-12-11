/* 60 fps physics (Phase 3.2): the per-frame arithmetic that assumes 30 fps.
 *
 * CTimer's step (0x56B764) is in 1/50 s, 5/3 at 30 fps and 5/6 at 60. Most of
 * the game multiplies by it; the places below don't, and at 60 fps they run
 * twice as often with the same per-frame amount. Each is an instruction hook
 * (`at_XXXXXXXX`, toolkit patch 0016) that scales one value by the step's
 * ratio to the 30 fps one, k = step / (5/3), so that per second the game does
 * what it does at 30. The places and the corrections are the ones Framerate
 * Vigilante makes on PC 1.0 US (https://github.com/GTAmodding/FramerateVigilante,
 * MIT, by Junior_Djjr and contributors), found here in the Xbox build by the
 * same arithmetic; the Xbox addresses are this file's own. Two are exact
 * where it approximates (door damping, the burnout's force), and the Xbox
 * door code has three of its four damping cases. Where the game emits
 * effects every frame (swimming's wake, bubbles and splashes) a wrapper on
 * the emitting function drops each such call with chance 1 - k, as Framerate
 * Vigilante does, so that per second as many are made as at 30.
 *
 * With GTASA_FPS=30 (the default) every hook returns at once, so the game is
 * the original at 30 fps; GTASA_PHYSFIX=0 does the same at 60, to compare.
 *
 * Test aids, off unless set:
 *   GTASA_DEBUG_WARP=x,y,z  once the player is outdoors, puts them at x,y,z
 *                           (once), e.g. in the sea to measure swimming.
 *   GTASA_PHYSLOG=1         once a game second while the player swims: speed
 *                           across and up from the position, the swim state
 *                           and the mean time step.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RECOMP_GENERATED_CODE 1
#include "recomp_types.h"     /* MEM32, MEMF, xmm0.., g_ebp, ebx */
#include "gta_addrs.h"
#include "gta_framerate.h"

#define STEP_30 (50.0f / 30.0f)

/* k: the step over the 30 fps step, or 0 when the fixes are off. */
static float step_ratio(void)
{
    static int on = -1;
    float k;

    if (on < 0) {
        const char *e = getenv("GTASA_PHYSFIX");
        on = gta_fps() == 60 && !(e && !strcmp(e, "0"));
        fprintf(stderr, "[PHYS] 60 fps physics fixes: %s\n", on ? "on" : "off");
    }
    if (!on)
        return 0.0f;
    k = MEMF(GTA_TIMESTEP) / STEP_30;
    return k < 0.05f ? 0.05f : k;
}

/* ---- CTaskSimpleSwim::ProcessSwimmingResistance (0x1E32C8) --------------
 * ebx is the ped, [ebp+8] the task. The target velocity, at ebp-0x14/-0x10/
 * -0xC, is built from the animation's shift, a distance a frame, and blended
 * into the move speed by the step: at 60 fps it asks for half the speed. */
static void swim_log(void);
static uint32_t s_fx_seen, s_fx_kept;   /* swim effect calls, for GTASA_PHYSLOG */

/* Diving: z is the animation's progress * -0.1, a speed already; cancel the
 * conversion below for it. */
void at_001E34D3(void)
{
    float k = step_ratio();
    if (k)
        xmm0.f[0] *= k;
}

/* Sprinting under water: likewise the +0.01 that brings the ped up. */
void at_001E3438(void)
{
    float k = step_ratio();
    if (k)
        MEMF(g_ebp - 0xC) += 0.01f * (k - 1.0f);
}

/* Every state: the target, a distance a frame, to the 30 fps one. */
void at_001E35C0(void)
{
    float k = step_ratio();

    swim_log();
    if (k) {
        float s = 1.0f / k;
        MEMF(g_ebp - 0x14) *= s;
        MEMF(g_ebp - 0x10) *= s;
        MEMF(g_ebp - 0xC) *= s;
    }
}

/* Diving pitch rate, damped by 0.95 a frame: 0.95 a 30 fps frame. */
static void swim_pitch_damping(void)
{
    float k = step_ratio();
    if (k)
        xmm1.f[0] *= powf(0.95f, k) / 0.95f;
}
void at_001E37AC(void) { swim_pitch_damping(); }
void at_001E3803(void) { swim_pitch_damping(); }
void at_001E3879(void) { swim_pitch_damping(); }

/* Holding the surface: the speed towards the water level is clamped to
 * +-step * 0.1, a speed scaled as a distance; clamp to the 30 fps value.
 * xmm0 holds the step for both bounds, then for the +-step * 0.02 change a
 * frame that follows, which is right as it is. */
void at_001E38A5(void)
{
    if (step_ratio())
        xmm0.f[0] = STEP_30;
}
void at_001E38CB(void)
{
    if (step_ratio())
        xmm0.f[0] = MEMF(GTA_TIMESTEP);
}

/* ---- cBuoyancy::CalcBuoyancyForce (0x21255C) ----------------------------
 * The lift is cut when mass * move speed z passes 4 * the lift, and the lift
 * is a frame's (it has the step in it): at 60 fps the cut came at half the
 * rising speed. Compare with 4 * the 30 fps lift. */
void at_002125E5(void)
{
    float k = step_ratio();
    if (k)
        xmm3.f[0] /= k;
}

/* ---- CVehicle::ProcessWheel (0x222D99), ProcessBikeWheel (0x2234BE) -----
 * With no throttle the wheels brake by the handling manager's wheel friction
 * over the mass, a frame's braking without the step: at 60 fps cars rolled
 * to a stop twice as fast. Scale each read of it. */
static void wheel_friction(RecompXmm *x)
{
    float k = step_ratio();
    if (k)
        x->f[0] *= k;
}
void at_00222FF4(void) { wheel_friction(&xmm1); }
void at_00223039(void) { wheel_friction(&xmm1); }
void at_0022373F(void) { wheel_friction(&xmm2); }
void at_00223766(void) { wheel_friction(&xmm2); }
void at_00223795(void) { wheel_friction(&xmm2); }

/* ---- CDoor::Process (0x2114D7) -------------------------------------------
 * ebx is the door; its angle is at +0xC and its swing speed at +0x14. Doors
 * flagged 0x40 damp the speed by pow(f, step) already; the rest damp it by
 * a factor a frame (a boat's 0.98, the fire truck ladder's 0.92, any other
 * 0.97), and every door adds its speed to its angle once a frame. */
static void door_damping(float f)
{
    float k = step_ratio();
    if (k)
        xmm0.f[0] *= powf(f, k) / f;
}
void at_002117D5(void) { door_damping(0.98f); }
void at_002117F4(void) { door_damping(0.92f); }
void at_0021180A(void) { door_damping(0.97f); }

/* angle += speed: a 30 fps frame's worth. */
void at_00211864(void)
{
    float k = step_ratio();
    if (k)
        xmm0.f[0] *= k;
}

/* ---- Helicopter rotor start (0x21475E) -----------------------------------
 * ebx is the heli. Below 0.22 the rotor speeds up by 0.001 a frame (0.003
 * for the RC Raider and RC Goblin, models 0x1D1 and 0x1F5): at 60 fps it
 * reached flying speed in half the time. xmm0 is the sum about to be
 * stored. */
void at_00214826(void)
{
    float k = step_ratio();
    if (k) {
        uint16_t m = MEM16(ebx + 0x22);
        float inc = (m == 0x1D1 || m == 0x1F5) ? 0.003f : 0.001f;
        xmm0.f[0] += inc * (k - 1.0f);
    }
}

/* ---- CVehicle::ApplyBoatWaterResistance (0x229B4C) -----------------------
 * The Skimmer's resistance from its immersion is multiplied by 30; Framerate
 * Vigilante's correction, found in play on PC, is 30 * k (the Skimmer could
 * not take off). On the Skimmer's path only. */
void at_00229B86(void)
{
    float k = step_ratio();
    if (k)
        xmm1.f[0] *= k;
}

/* ---- CAutomobile::ProcessCarWheelPair (0x20150C) -------------------------
 * A burnout turns the car by a turn force applied once a frame without the
 * step, -0.002 * min(turn mass, 3000) * steer: scale it. (Framerate
 * Vigilante scales the 3000, which comes to the same above a turn mass of
 * 3000 and corrects less below it.) */
void at_00201681(void)
{
    float k = step_ratio();
    if (k)
        xmm1.f[0] *= k;
}

/* ---- CTaskSimpleUseGun::ControlGunMove (0x19C941) ------------------------
 * Walking while aiming: the move command follows the stick by at most
 * step * 0.07 a frame. Framerate Vigilante makes that 0.07 * 5/3 a frame
 * whatever the rate ("walk aiming bug fix"), the same as here. */
void at_0019C956(void)
{
    float k = step_ratio();
    if (k)
        xmm1.f[0] /= k;
}

/* ---- CTaskSimpleClimb::ProcessPed (0x1D80F5) -----------------------------
 * Pulling up onto a wall, the ped is moved to the grip point by a speed of
 * distance / step. Far from it (squared distance 0.1 or more) a quarter of
 * the distance, bounded to 0.2; near it the whole distance and no bound:
 * under 0.317, so at most 0.19 at 30 fps, but 0.38 at 60, past the 0.375 at
 * which the landing check stops counting the ped as standing (and past 0.6,
 * above about 94 fps, the 500-point landing damage: the wall death of high
 * frame rates). The same bound as the far case, before the climbed
 * entity's own speed is added; eax is the ped's move speed (+0x44). The
 * analysis is gta-reversed's (CTaskSimpleClimb_ProcessPed_SettleSpeedFrameRate). */
static int physlog_on(void);

void at_001D8448(void)
{
    float x = MEMF(eax), y = MEMF(eax + 4), z = MEMF(eax + 8);
    float m = sqrtf(x * x + y * y + z * z), k = step_ratio();

    if (m > 0.19f && physlog_on())
        fprintf(stderr, "[PHYS] climb: settling at %.3f%s\n", m, k && m > 0.2f ? ", bounded to 0.2" : "");
    if (!k)
        return;
    if (m > 0.2f) {
        float s = 0.2f / m;
        MEMF(eax) = x * s; MEMF(eax + 4) = y * s; MEMF(eax + 8) = z * s;
    }
}

/* ---- CAutomobile::ProcessControl (0x1F7CA6), a car on rails ---------------
 * A car the traffic code moves (STATUS_SIMPLE, the distant ones) turns its
 * four wheels (+0x828..+0x834) by CVehicle::ProcessWheelRotation (0x222D4B)
 * of its move speed, a per-frame angle: in xmm0 when the call returns. */
void at_001F8219(void)
{
    float k = step_ratio();

    if (k)
        xmm0.f[0] *= k;
}

/* ---- CPhysical::ApplyCollision (0xF82DF), a ped against a turnable body ----
 * When this entity has no turn force (a ped) and the other has (a car), the
 * other gets a collision force through CPhysical::ApplyForce (0xF601F, at
 * 0xF91CC) once a frame the two touch: a ped walking into a car pushes it
 * twice as hard a second at 60. The force is at ebp-0x60 (x, y, z); both
 * paths to the call meet here. */
void at_000F91B2(void)
{
    float k = step_ratio();

    if (k) {
        MEMF(g_ebp - 0x60) *= k;
        MEMF(g_ebp - 0x5C) *= k;
        MEMF(g_ebp - 0x58) *= k;
    }
}

/* ---- CTaskSimpleSwim::ProcessEffects (0x1E3AA1): effects every frame -------
 * The wake of a surface sprint and the bubbles under water (FxPrt_c::
 * AddParticle, 0x8E8E1, called from 0x1E3D3C and 0x1E3E03) and the four
 * "water_swim" splashes of a sprint (FxManager_c::CreateFxSystem, 0x8E057,
 * from 0x1E3EEC, 0x1E3F33, 0x1E3F7A, 0x1E3FC1; a null system makes the
 * caller skip playing it and its sound) are made every frame. Calls from
 * those sites (their return addresses) go through with chance k, each on
 * its own; the rest of the game's calls are untouched, the ripple system
 * included (made once, then moved). A dropped call returns as the original
 * would: AddParticle pops 0x20 bytes of arguments, CreateFxSystem 0x10 and
 * returns 0. */
static int emit_this_frame(void)
{
    static uint32_t rng = 0x9E3779B9u;
    float k = step_ratio();

    if (!k || k >= 1.0f)
        return 1;
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return (float)(rng >> 8) * (1.0f / 16777216.0f) < k;
}

extern void sub_0008E8E1_gen(void);
void sub_0008E8E1(void)
{
    uint32_t r = MEM32(esp);

    if (r == 0x001E3D41u || r == 0x001E3E08u) {
        s_fx_seen++;
        if (!emit_this_frame()) {
            esp += 4 + 0x20;
            return;
        }
        s_fx_kept++;
    }
    sub_0008E8E1_gen();
}

extern void sub_0008E057_gen(void);
void sub_0008E057(void)
{
    uint32_t r = MEM32(esp);

    if (r == 0x001E3EF1u || r == 0x001E3F38u || r == 0x001E3F7Fu || r == 0x001E3FC6u) {
        s_fx_seen++;
        if (!emit_this_frame()) {
            esp += 4 + 0x10;
            eax = 0;
            return;
        }
        s_fx_kept++;
    }
    sub_0008E057_gen();
}

/* ---- CPlayerPed::HandlePlayerBreath (0x18E8F4), drowning -----------------
 * Breath (player data +0x44) drains by the step, so it lasts as long at 60.
 * Once it is out, each frame asks for step * multiplier * 3 drowning damage
 * (weapon 0x35), truncated to an integer (cvttss2si here; xmm2 holds the
 * amount), and health falls by the damage given. At 30 fps that is 10.0 a
 * frame, which the step's rounding makes 9 about half the time (about 304 a
 * second given of 320 asked: health -10.1 a second); at 60 it is 5.0, made 4
 * as often (about 285: -9.25 a second, drowning 8% slower). Carrying the
 * fraction would give all 320 (-10.55, 4.5% faster). So at 60 the frames
 * are paired, each pair truncated as one 30 fps frame is: the first frame
 * gives (int)a1, the second (int)(a1 + a2) less that, both still a damage
 * event of their own. Measured (GTASA_PHYSLOG): -10.1 a second at 30. */
static void drown_log(float asked);
static uint32_t player_ped(void);

void at_0018E94D(void)
{
    static int second;
    static float a1;
    static int g1;
    static uint32_t tl;
    float k = step_ratio(), v = xmm2.f[0];
    uint32_t t = MEM32(GTA_TIME_MS);
    int g;

    drown_log(v);
    if (!k || k > 0.75f || !(v >= 0.0f) || v > 1e6f)
        return;                         /* not 60 fps: the original */
    if (second && (t < tl || t - tl > 200u))
        second = 0;                     /* a gap: start a new pair */
    tl = t;
    if (!second) {
        g = (int)v;
        a1 = v;
        g1 = g;
    } else {
        g = (int)(a1 + v) - g1;
        if (g < 0)
            g = 0;
    }
    second = !second;
    xmm2.f[0] = (float)g;
}

/* GTASA_PHYSLOG: the drowning damage asked for (as the game would truncate
 * it, and as given) each game second the player drowns. */
static void drown_log(float asked)
{
    static uint32_t t0;
    static float sum_trunc, sum_raw;
    static unsigned frames;
    uint32_t t = MEM32(GTA_TIME_MS);

    if (!physlog_on())
        return;
    if (frames && (t < t0 || t - t0 > 1500u)) {
        frames = 0;                     /* a gap: start again */
    }
    if (!frames) {
        t0 = t; sum_trunc = sum_raw = 0.0f;
    }
    frames++;
    sum_raw += asked;
    sum_trunc += (float)(int)asked;
    if (t - t0 >= 1000u) {
        uint32_t ped = player_ped();
        fprintf(stderr, "[PHYS] drowning: %u frames in %.2f s, damage %.0f truncated, %.1f asked,"
                " health %.1f\n", frames, (t - t0) / 1000.0, sum_trunc, sum_raw,
                ped ? MEMF(ped + 0x540) : -1.0f);
        frames = 0;
    }
}

/* ---- CVehicle::ProcessSirenAndHorn (0x22EE21) ----------------------------
 * In a vehicle with a siren, pad 0's horn history (the last five frames)
 * decides: a press released within three frames toggles the siren, one held
 * three frames sounds the horn. At 60 fps a toggle needs a press under 50 ms.
 * As Framerate Vigilante does, decide by time instead: a press released
 * within 150 ms toggles, one held 150 ms sounds the horn. The original then
 * runs on a history written to give that outcome, and the pad's own history
 * is put back. Wrapped (the lifted body is sub_0022EE21_gen). */
enum { SIREN_NONE, SIREN_HORN, SIREN_TOGGLE };

extern void sub_0022EE21_gen(void);
void sub_0022EE21(void)
{
    static uint32_t s_press_ms;
    static int s_pressed;
    uint8_t keep[5];
    uint32_t h = GTA_PAD0 + GTA_PAD_HORN_HISTORY, t;
    int cur, now, prev, i, mode;

    if (!step_ratio()) {
        sub_0022EE21_gen();
        return;
    }
    cur = (int)MEM8(GTA_PAD0 + GTA_PAD_HORN_CUR) % 5;
    for (i = 0; i < 5; i++)
        keep[i] = MEM8(h + i);
    now = keep[cur] != 0;
    prev = keep[(cur + 4) % 5] != 0;
    t = MEM32(GTA_TIME_MS);
    if (now && !prev) {
        s_press_ms = t;
        s_pressed = 1;
    }
    if (now && t - s_press_ms >= 150u)
        mode = SIREN_HORN;
    else if (!now && s_pressed && t - s_press_ms < 150u) {
        mode = SIREN_TOGGLE;
        s_pressed = 0;
    } else
        mode = SIREN_NONE;

    for (i = 0; i < 5; i++)
        MEM8(h + i) = 0;
    if (mode == SIREN_HORN) {
        MEM8(h + cur) = 1;
        MEM8(h + (cur + 4) % 5) = 1;
        MEM8(h + (cur + 3) % 5) = 1;
    } else if (mode == SIREN_TOGGLE) {
        MEM8(h + (cur + 4) % 5) = 1;
    }
    sub_0022EE21_gen();
    for (i = 0; i < 5; i++)
        MEM8(h + i) = keep[i];
}

/* ---- Test aids ----------------------------------------------------------- */

static uint32_t player_ped(void)
{
    return MEM32(GTA_PLAYERS);
}

static uint32_t ent_pos(uint32_t e)
{
    uint32_t m = MEM32(e + GTA_ENT_MATRIX);
    return m ? m + GTA_MAT_POS : e + GTA_ENT_POS;
}

static int physlog_on(void)
{
    static int on = -1;

    if (on < 0) {
        const char *e = getenv("GTASA_PHYSLOG");
        on = e && *e && *e != '0';
    }
    return on;
}

/* Called by ProcessSwimmingResistance's hook, for every swimming ped: for
 * the player, a line for each run of one swim state, at most a game second
 * long. */
static void swim_log(void)
{
    static int state = -1;
    static uint32_t t0, tl, frames;
    static float x0, y0, z0;
    static double steps;
    uint32_t ped = player_ped(), p, t;
    int st;

    if (!physlog_on() || !ped || ebx != ped)
        return;
    p = ent_pos(ped);
    t = MEM32(GTA_TIME_MS);
    st = (int16_t)MEM16(MEM32(g_ebp + 8) + GTA_SWIM_STATE);
    if (state >= 0 && t - tl <= 500u && t >= t0 && (st != state || t - t0 >= 1000u)) {
        double s = (t - t0) / 1000.0;
        double dx = MEMF(p) - x0, dy = MEMF(p + 4) - y0, dz = MEMF(p + 8) - z0;
        if (s > 0.0)
            fprintf(stderr, "[PHYS] swim state %d: %5.2f s, %.2f m/s across, %+.2f m/s up, "
                    "%u frames, step %.3f, effects %u of %u\n", state, s,
                    sqrt(dx * dx + dy * dy) / s, dz / s, frames, frames ? steps / frames : 0.0,
                    s_fx_kept, s_fx_seen);
    } else if (state >= 0 && t - tl <= 500u && t >= t0) {
        frames++;
        steps += MEMF(GTA_TIMESTEP);
        tl = t;
        return;
    }
    state = st; tl = t0 = t; frames = 0; steps = 0.0;
    s_fx_seen = s_fx_kept = 0;
    x0 = MEMF(p); y0 = MEMF(p + 4); z0 = MEMF(p + 8);
}

/* GTASA_PHYSLOG: the player's ground speed (on foot or in a vehicle) from
 * the position, each half second of game time it moves faster than 0.5 m/s. */
static void move_log(void)
{
    static uint32_t t0, tl, frames;
    static float x0, y0, z0;
    static double steps;
    uint32_t ped = player_ped(), p, t;

    if (!physlog_on() || !ped)
        return;
    p = ent_pos(ped);
    t = MEM32(GTA_TIME_MS);
    if (frames && t >= t0 && t - tl <= 500u && t - t0 >= 500u) {
        double s = (t - t0) / 1000.0, dx = MEMF(p) - x0, dy = MEMF(p + 4) - y0;
        double v = sqrt(dx * dx + dy * dy) / s;
        if (v > 0.5)
            fprintf(stderr, "[PHYS] moving: %6.2f m/s toward %+4.0f deg, %+.2f m/s up, %u frames,"
                    " step %.3f, at %.0f, %.0f\n", v, atan2(dy, dx) * 57.29578, (MEMF(p + 8) - z0) / s,
                    frames, steps / frames, MEMF(p), MEMF(p + 4));
        frames = 0;
    } else if (frames && t >= t0 && t - tl <= 500u) {
        frames++;
        steps += MEMF(GTA_TIMESTEP);
        tl = t;
        return;
    }
    t0 = tl = t; frames = 1; steps = MEMF(GTA_TIMESTEP);
    x0 = MEMF(p); y0 = MEMF(p + 4); z0 = MEMF(p + 8);
}

void gta_physics_debug_frame(void)
{
    static int done, parsed;
    static float w[3];
    uint32_t ped, p;

    move_log();
    if (done)
        return;
    if (!parsed) {
        const char *e = getenv("GTASA_DEBUG_WARP");
        parsed = 1;
        if (!e || sscanf(e, "%f,%f,%f", &w[0], &w[1], &w[2]) != 3) {
            done = 1;
            return;
        }
    }
    ped = player_ped();
    if (!ped || MEM8(ped + GTA_ENT_AREA) != 0)
        return;
    p = ent_pos(ped);
    MEMF(p) = w[0]; MEMF(p + 4) = w[1]; MEMF(p + 8) = w[2];
    MEMF(ped + GTA_PHYS_MOVESPEED) = 0.0f;
    MEMF(ped + GTA_PHYS_MOVESPEED + 4) = 0.0f;
    MEMF(ped + GTA_PHYS_MOVESPEED + 8) = 0.0f;
    fprintf(stderr, "[PHYS] warped the player to %.1f, %.1f, %.1f\n", w[0], w[1], w[2]);
    done = 1;
}
