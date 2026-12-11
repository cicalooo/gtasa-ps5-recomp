/* What the player is doing, for the controller (Phase 6).
 *
 * Read once a frame on the game thread, from the present step
 * (src/gta_framerate.c), into a snapshot the controller's thread copies under
 * a sequence count: that thread never reads game memory itself, and a copy
 * never mixes two frames.
 *
 * Addresses and offsets were found in the locked USA Rev 0 XBE (Ghidra
 * project, analysis/54540082.toml) and checked against the lifted code; the
 * game structures have the PC layout:
 *   CCutsceneMgr::ms_running 0x5F2395 (set by SetupCutsceneToStart 0x14BD1D
 *     after its two CTimer::Update calls; cleared by DeleteCutsceneData)
 *   CTimer::m_CodePause 0x56B750, m_UserPause 0x56B751 (CTimer::Update 0x11044F
 *     zeroes the time step while either is set; the pause menu sets the user's)
 *   TheCamera's widescreen flag 0x6C42CD (StartCutscene 0x14BCB6 and the
 *     script's widescreen command set it, with the switch-off request at 0x6C42CC)
 *   CPed: +0x46D bit 0 in a vehicle, +0x58C the vehicle (FindPlayerVehicle
 *     0x103072), +0x540 health, +0x5A0 weapons (0x1C each: type +0, clip +8,
 *     total +0xC), +0x718 the active slot
 *   CVehicle: +0x460 driver, +0x49C gas pedal, +0x4A0 brake pedal, +0x594 the
 *     subtype the class constructors store (monster truck 1 ... trailer 11)
 *   CPhysical: +0x44 move speed, in units per 1/50 s
 *
 * GTASA_STATELOG=1 prints a line whenever the snapshot changes in a way that
 * matters (not speed or pedals alone), and one every 5 s while moving.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "gta_addrs.h"
#include "gta_state.h"
#include "hostui/overlay.h"

size_t xbox_GetMappedSize(void);
/* The controller's use of each snapshot: the PS5 build's adaptive triggers
 * (ps5/game/triggers.c); absent elsewhere. */
void gta_controller_frame(const struct gta_state *s) __attribute__((weak));

#define CUT_RUNNING      0x005F2395u
#define TIMER_CODE_PAUSE 0x0056B750u
#define TIMER_USER_PAUSE 0x0056B751u
#define CAM_WIDESCREEN   0x006C42CDu

#define PED_FLAGS_46D    0x46Du
#define PED_VEHICLE      0x58Cu
#define PED_HEALTH       0x540u
#define PED_WEAPONS      0x5A0u
#define PED_WEAPON_SIZE  0x1Cu
#define PED_WEAPON_SLOTS 13u
#define PED_ACTIVE_SLOT  0x718u
#define WEAPON_TYPE      0x0u
#define WEAPON_CLIP      0x8u
#define WEAPON_TOTAL     0xCu
#define VEH_DRIVER       0x460u
#define VEH_GAS          0x49Cu
#define VEH_BRAKE        0x4A0u
#define VEH_SUBTYPE      0x594u

/* A guest object pointer read out of guest memory: inside the mapped range,
 * with room for the object's fields this file reads. */
static int guest_ok(uint32_t p, uint32_t len)
{
    static size_t mapped;

    if (!mapped)
        mapped = xbox_GetMappedSize();
    return p >= 0x10000u && (p & 3u) == 0 && (size_t)p + len <= mapped;
}

static float speed_kmh(uint32_t physical)
{
    const float x = MEMF(physical + GTA_PHYS_MOVESPEED);
    const float y = MEMF(physical + GTA_PHYS_MOVESPEED + 4);
    const float z = MEMF(physical + GTA_PHYS_MOVESPEED + 8);
    const float v = sqrtf(x * x + y * y + z * z) * 50.0f * 3.6f;

    return isfinite(v) ? v : 0.0f;
}

static void read_state(struct gta_state *s)
{
    uint32_t ped, veh, slot, w;

    memset(s, 0, sizeof *s);
    s->vehicle = GTA_ON_FOOT;
    ped = MEM32(GTA_PLAYERS);
    if (MEM32(GTA_GAME_STATE) != GTA_GS_IN_GAME || !guest_ok(ped, PED_ACTIVE_SLOT + 1))
        return;
    s->in_game = 1;
    s->paused = MEM8(TIMER_USER_PAUSE) || MEM8(TIMER_CODE_PAUSE);
    s->cutscene = MEM8(CUT_RUNNING) != 0;
    s->widescreen = MEM8(CAM_WIDESCREEN) != 0;
    s->health = MEMF(ped + PED_HEALTH);
    s->speed_kmh = speed_kmh(ped);

    slot = MEM8(ped + PED_ACTIVE_SLOT);
    if (slot < PED_WEAPON_SLOTS) {
        w = ped + PED_WEAPONS + slot * PED_WEAPON_SIZE;
        s->weapon = (int32_t)MEM32(w + WEAPON_TYPE);
        s->clip = (int32_t)MEM32(w + WEAPON_CLIP);
        s->ammo = (int32_t)MEM32(w + WEAPON_TOTAL);
    }

    veh = MEM32(ped + PED_VEHICLE);
    if ((MEM8(ped + PED_FLAGS_46D) & 1u) && guest_ok(veh, VEH_SUBTYPE + 4)) {
        const uint32_t kind = MEM32(veh + VEH_SUBTYPE);

        s->vehicle = kind <= GTA_TRAILER ? (int8_t)kind : GTA_CAR;
        s->driver = MEM32(veh + VEH_DRIVER) == ped;
        s->speed_kmh = speed_kmh(veh);
        s->gas = MEMF(veh + VEH_GAS);
        s->brake = MEMF(veh + VEH_BRAKE);
        if (!isfinite(s->gas))
            s->gas = 0.0f;
        if (!isfinite(s->brake))
            s->brake = 0.0f;
    }
}

/* ---- the snapshot ---------------------------------------------------------
 * One writer (the game thread). An odd count means a copy is under way; a
 * reader retries until it sees the same even count before and after. */
static struct gta_state s_snap;
static volatile uint32_t s_seq;

static void publish(const struct gta_state *s)
{
    const uint32_t seq = __atomic_load_n(&s_seq, __ATOMIC_RELAXED);

    __atomic_store_n(&s_seq, seq + 1u, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    memcpy(&s_snap, s, sizeof *s);
    __atomic_store_n(&s_seq, seq + 2u, __ATOMIC_RELEASE);
}

void gta_state_get(struct gta_state *out)
{
    for (;;) {
        const uint32_t a = __atomic_load_n(&s_seq, __ATOMIC_ACQUIRE);

        if (!(a & 1u)) {
            memcpy(out, &s_snap, sizeof *out);
            __atomic_thread_fence(__ATOMIC_ACQUIRE);
            if (__atomic_load_n(&s_seq, __ATOMIC_RELAXED) == a)
                return;
        }
        __builtin_ia32_pause();
    }
}

/* ---- GTASA_STATELOG -------------------------------------------------------- */
static const char *kind_name(int k)
{
    switch (k) {
    case GTA_ON_FOOT: return "on foot";
    case GTA_CAR: return "car";
    case GTA_MONSTER_TRUCK: return "monster truck";
    case GTA_QUAD: return "quad";
    case GTA_HELI: return "helicopter";
    case GTA_PLANE: return "plane";
    case GTA_BOAT: return "boat";
    case GTA_TRAIN: return "train";
    case GTA_BIKE: return "bike";
    case GTA_BMX: return "BMX";
    case GTA_TRAILER: return "trailer";
    default: return "vehicle";
    }
}

static void log_state(const struct gta_state *s)
{
    static int on = -1;
    static struct gta_state last;
    static uint32_t last_t;
    const uint32_t t = MEM32(GTA_TIME_MS);

    if (on < 0) {
        const char *e = getenv("GTASA_STATELOG");
        on = e && *e && *e != '0';
    }
    if (!on)
        return;
    if (s->in_game == last.in_game && s->paused == last.paused && s->cutscene == last.cutscene
        && s->widescreen == last.widescreen && s->vehicle == last.vehicle
        && s->driver == last.driver && s->weapon == last.weapon && s->clip == last.clip
        && !(s->speed_kmh > 1.0f && t - last_t >= 5000u))
        return;
    last = *s;
    last_t = t;
    if (!s->in_game) {
        fprintf(stderr, "[STATE] not in game\n");
        return;
    }
    fprintf(stderr, "[STATE] %s%s%s%s%s, %.0f km/h, gas %.2f brake %.2f, weapon %d (%d in clip, %d in all),"
            " health %.0f\n",
            kind_name(s->vehicle), s->vehicle != GTA_ON_FOOT ? (s->driver ? " (driving)" : " (passenger)") : "",
            s->paused ? ", paused" : "", s->cutscene ? ", cutscene" : "",
            s->widescreen ? ", widescreen" : "", s->speed_kmh, s->gas, s->brake,
            (int)s->weapon, (int)s->clip, (int)s->ammo, s->health);
}

/* The settings overlay pauses the game while it is up, as the pause menu
 * does (CTimer's user pause: the time step is 0), unless the game is paused
 * already; it lets go of only the pause it took. */
static void overlay_pause(void)
{
    static int held;
    const int open = xbox_OverlayOpen();

    if (open && !held && MEM32(GTA_GAME_STATE) == GTA_GS_IN_GAME && !MEM8(TIMER_USER_PAUSE)) {
        MEM8(TIMER_USER_PAUSE) = 1;
        held = 1;
    } else if (!open && held) {
        MEM8(TIMER_USER_PAUSE) = 0;
        held = 0;
    }
}

void gta_state_frame(void)
{
    static uint32_t frame;
    struct gta_state s;

    overlay_pause();

    read_state(&s);
    s.frame = ++frame;
    publish(&s);
    log_state(&s);
    if (gta_controller_frame)
        gta_controller_frame(&s);
}
