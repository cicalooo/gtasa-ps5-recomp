/* DualSense adaptive triggers from what the player is doing (Phase 6).
 *
 * The Xbox layout this port keeps: R2 is the right trigger (gas, fire), L2
 * the left (brake and reverse, aim). Called once a frame on the game thread
 * with the snapshot src/gta_state.c takes; the platform sends only changes.
 *
 *   driving   R2 resists like a throttle, firmer as the vehicle gathers speed;
 *             L2 resists like a brake, firmer at speed, light when it reverses
 *   on foot   single-shot guns give a click R2 breaks through; automatic ones,
 *             the flamethrower and the chainsaw vibrate R2 while it is held;
 *             L2 (aim) has a light stop with a gun
 *   free      in menus, cutscenes and the pause menu, as a passenger, with
 *             fists, melee or thrown weapons, and with an empty clip
 *
 * PS5_TRIGGERS=0 turns them off; PS5_TRIGGER_STRENGTH=0..200 (percent, 100 by
 * default; 0 is off) scales every strength: the settings overlay's
 * "Adaptive triggers", read again when it changes. GTASA_STATELOG=1 also says each change of
 * effect kind.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "controller.h"
#include "gta_settings.h"
#include "../src/platform.h"

/* SA's weapon types (eWeaponType) */
enum {
    W_CHAINSAW = 9,
    W_PISTOL = 22, W_PISTOL_SILENCED = 23, W_DESERT_EAGLE = 24,
    W_SHOTGUN = 25, W_SAWNOFF = 26, W_COMBAT_SHOTGUN = 27,
    W_UZI = 28, W_MP5 = 29, W_AK47 = 30, W_M4 = 31, W_TEC9 = 32,
    W_COUNTRY_RIFLE = 33, W_SNIPER = 34, W_ROCKET = 35, W_HEATSEEKER = 36,
    W_FLAMETHROWER = 37, W_MINIGUN = 38,
    W_SPRAYCAN = 41, W_EXTINGUISHER = 42, W_CAMERA = 43,
};

static struct pad_trigger resist(int start, int strength)
{
    return (struct pad_trigger){.mode = PAD_TRIGGER_RESIST, .start = (uint8_t)start,
                                .strength = (uint8_t)strength};
}

static struct pad_trigger click(int start, int end, int strength)
{
    return (struct pad_trigger){.mode = PAD_TRIGGER_WEAPON, .start = (uint8_t)start,
                                .end = (uint8_t)end, .strength = (uint8_t)strength};
}

static struct pad_trigger buzz(int start, int amplitude, int hz)
{
    return (struct pad_trigger){.mode = PAD_TRIGGER_VIBRATE, .start = (uint8_t)start,
                                .strength = (uint8_t)amplitude, .frequency = (uint8_t)hz};
}

/* base + one step per `per` km/h, at most `top` */
static int by_speed(float kmh, int base, float per, int top)
{
    const int v = base + (int)(kmh / per);
    return v > top ? top : v;
}

static void drive(const struct gta_state *s, struct pad_trigger *l2, struct pad_trigger *r2)
{
    const float v = s->speed_kmh;
    const int reversing = s->gas < -0.05f;

    switch (s->vehicle) {
    case GTA_CAR:
    case GTA_MONSTER_TRUCK:
    case GTA_QUAD:
        *r2 = resist(2, by_speed(v, 2, 40.0f, 6));
        *l2 = reversing ? resist(2, 2) : resist(3, by_speed(v, 4, 50.0f, 7));
        break;
    case GTA_BIKE:
        *r2 = resist(2, by_speed(v, 1, 50.0f, 4));
        *l2 = reversing ? resist(2, 2) : resist(3, by_speed(v, 3, 60.0f, 6));
        break;
    case GTA_BMX:
        *r2 = resist(1, 3);    /* pedalling */
        *l2 = resist(3, 3);
        break;
    case GTA_BOAT:
        *r2 = resist(2, by_speed(v, 2, 40.0f, 5));
        *l2 = resist(2, 2);
        break;
    case GTA_HELI:
    case GTA_PLANE:
        *r2 = resist(1, 2);
        *l2 = resist(1, 2);
        break;
    case GTA_TRAIN:
        *r2 = resist(2, 5);
        *l2 = resist(3, 6);
        break;
    default:
        break;
    }
}

static void armed(const struct gta_state *s, struct pad_trigger *l2, struct pad_trigger *r2)
{
    const int gun = s->weapon >= W_PISTOL && s->weapon <= W_MINIGUN;

    if (s->weapon >= W_PISTOL && s->weapon <= W_CAMERA && s->clip <= 0)
        return;                /* empty, or reloading: a dead trigger */
    switch (s->weapon) {
    case W_PISTOL:          *r2 = click(4, 6, 4); break;
    case W_PISTOL_SILENCED: *r2 = click(4, 6, 3); break;
    case W_DESERT_EAGLE:    *r2 = click(4, 7, 7); break;
    case W_SHOTGUN:         *r2 = click(3, 6, 7); break;
    case W_SAWNOFF:         *r2 = click(3, 5, 6); break;
    case W_COMBAT_SHOTGUN:  *r2 = click(3, 5, 5); break;
    case W_UZI:
    case W_TEC9:            *r2 = buzz(3, 3, 18); break;
    case W_MP5:             *r2 = buzz(3, 4, 14); break;
    case W_AK47:            *r2 = buzz(3, 6, 10); break;
    case W_M4:              *r2 = buzz(3, 5, 12); break;
    case W_COUNTRY_RIFLE:   *r2 = click(4, 7, 6); break;
    case W_SNIPER:          *r2 = click(5, 7, 8); break;
    case W_ROCKET:
    case W_HEATSEEKER:      *r2 = click(4, 7, 8); break;
    case W_FLAMETHROWER:    *r2 = buzz(2, 2, 30); break;
    case W_MINIGUN:         *r2 = buzz(2, 6, 30); break;
    case W_CHAINSAW:        *r2 = buzz(1, 5, 40); break;
    case W_SPRAYCAN:
    case W_EXTINGUISHER:    *r2 = resist(2, 2); break;
    case W_CAMERA:          *r2 = click(2, 3, 2); break;
    default:
        break;
    }
    if (gun)
        *l2 = resist(2, 1);
}

static void scale(struct pad_trigger *t, int percent)
{
    if (t->mode == PAD_TRIGGER_OFF || percent == 100)
        return;
    t->strength = (uint8_t)fmaxf(1.0f, fminf(8.0f, roundf(t->strength * percent / 100.0f)));
    if (t->strength_end)
        t->strength_end = (uint8_t)fmaxf(1.0f, fminf(8.0f, roundf(t->strength_end * percent / 100.0f)));
}

static const char *mode_name(int mode)
{
    static const char *const names[] = {"free", "resist", "click", "vibrate", "slope"};
    return mode >= 0 && mode <= PAD_TRIGGER_SLOPE ? names[mode] : "?";
}

void triggers_frame(const struct gta_state *s)
{
    static int percent = -1;
    static unsigned gen;
    static uint8_t last_l2 = 0xFF, last_r2 = 0xFF;
    struct pad_trigger l2 = {0}, r2 = {0};

    if (percent < 0 || gen != gta_settings_gen()) {
        const char *on = getenv("PS5_TRIGGERS");
        gen = gta_settings_gen();
        percent = on && *on == '0' ? 0 : gta_setting_int("PS5_TRIGGER_STRENGTH", 100);
        percent = percent < 0 ? 0 : percent > 200 ? 200 : percent;
    }
    if (percent > 0 && s->in_game && !s->paused && !s->cutscene) {
        if (s->vehicle == GTA_ON_FOOT)
            armed(s, &l2, &r2);
        else if (s->driver)
            drive(s, &l2, &r2);
    }
    scale(&l2, percent);
    scale(&r2, percent);
    pad_player_triggers(0, &l2, &r2);
    if (controller_log() && (l2.mode != last_l2 || r2.mode != last_r2)) {
        fprintf(stderr, "[TRIGGERS] L2 %s, R2 %s\n", mode_name(l2.mode), mode_name(r2.mode));
        last_l2 = l2.mode;
        last_r2 = r2.mode;
    }
}
