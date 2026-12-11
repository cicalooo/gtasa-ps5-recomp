/* Host test of ps5/game/triggers.c: game states in, trigger effects out.
 * Build and run: ps5/tests/triggers_test.sh */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../game/controller.h"
#include "../src/platform.h"

int controller_log(void) { return 0; }

static struct pad_trigger got[2];
static int sends;

void pad_player_triggers(int player, const struct pad_trigger *l2, const struct pad_trigger *r2)
{
    (void)player;
    got[0] = *l2;
    got[1] = *r2;
    sends++;
}

static int failures;

static void expect(const char *what, int l2_mode, int r2_mode, int r2_strength)
{
    const int ok = got[0].mode == l2_mode && got[1].mode == r2_mode
                   && (r2_strength < 0 || got[1].strength == r2_strength);
    printf("%s  %s: L2 mode %d, R2 mode %d strength %d\n", ok ? "ok  " : "FAIL", what,
           got[0].mode, got[1].mode, got[1].strength);
    failures += !ok;
}

static struct gta_state base(void)
{
    struct gta_state s;
    memset(&s, 0, sizeof s);
    s.frame = 1;
    s.in_game = 1;
    s.vehicle = GTA_ON_FOOT;
    s.health = 100.0f;
    return s;
}

int main(void)
{
    struct gta_state s = base();
    enum { OFF = PAD_TRIGGER_OFF, RES = PAD_TRIGGER_RESIST, CLK = PAD_TRIGGER_WEAPON, VIB = PAD_TRIGGER_VIBRATE };

    s.in_game = 0; triggers_frame(&s); expect("title screen", OFF, OFF, -1);
    s = base(); triggers_frame(&s); expect("fists", OFF, OFF, -1);
    s.weapon = 22; s.clip = 17; s.ammo = 35; triggers_frame(&s); expect("pistol", RES, CLK, 4);
    s.clip = 0; triggers_frame(&s); expect("pistol, empty clip", OFF, OFF, -1);
    s.weapon = 30; s.clip = 30; triggers_frame(&s); expect("AK-47", RES, VIB, 6);
    s.paused = 1; triggers_frame(&s); expect("AK-47, paused", OFF, OFF, -1);
    s.paused = 0; s.cutscene = 1; triggers_frame(&s); expect("AK-47, cutscene", OFF, OFF, -1);
    s = base(); s.weapon = 9; triggers_frame(&s); expect("chainsaw", OFF, VIB, 5);
    s = base(); s.vehicle = GTA_CAR; s.driver = 1; triggers_frame(&s); expect("car, standing", RES, RES, 2);
    s.speed_kmh = 120.0f; s.gas = 1.0f; triggers_frame(&s); expect("car, 120 km/h", RES, RES, 5);
    s.speed_kmh = 300.0f; triggers_frame(&s); expect("car, 300 km/h (capped)", RES, RES, 6);
    s.speed_kmh = 10.0f; s.gas = -1.0f; triggers_frame(&s);
    expect("car, reversing", RES, RES, 2);
    printf("      L2 while reversing: strength %d (light)\n", got[0].strength);
    failures += got[0].strength != 2;
    s.driver = 0; triggers_frame(&s); expect("car, passenger", OFF, OFF, -1);
    s = base(); s.vehicle = GTA_BMX; s.driver = 1; triggers_frame(&s); expect("BMX", RES, RES, 3);
    s = base(); s.vehicle = GTA_BIKE; s.driver = 1; s.speed_kmh = 100.0f; triggers_frame(&s); expect("bike, 100 km/h", RES, RES, 3);
    s = base(); s.vehicle = GTA_TRAILER; s.driver = 1; triggers_frame(&s); expect("trailer", OFF, OFF, -1);
    printf("%d failure(s)\n", failures);
    return failures != 0;
}
