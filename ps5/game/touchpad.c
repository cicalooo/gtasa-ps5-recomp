/* Touch pad gestures (Phase 6).
 *
 * A quick one-finger swipe across the pad stands for a button tap, the
 * button chosen by what the player is doing:
 *   on foot     right: next weapon (the Xbox Black button, PS5 L1)
 *               left:  previous weapon (White, R1)
 *   in vehicle  right: next radio station (D-pad up)
 *               left:  previous radio station (D-pad down)
 * A swipe down opens the settings overlay, and up or down closes it.
 * Nothing in menus, the pause menu or cutscenes. The pad's click stays the
 * Xbox Back button (the camera view), set in ps5/sdl/SDL_ps5joystick.c.
 */
#include <stdint.h>
#include <stdio.h>
#include <time.h>

#include "controller.h"
#include "../src/platform.h"
#include "hostui/overlay.h"

/* DualSense touch pad units: 1920 across, 1080 down */
#define SWIPE_MIN_X     450    /* about a quarter of the pad */
#define SWIPE_MIN_Y     300
#define SWIPE_MAX_MS    800
#define TAP_MS          120    /* long enough for a few frames to see it */

enum swipe { SWIPE_NONE, SWIPE_LEFT, SWIPE_RIGHT, SWIPE_UP, SWIPE_DOWN };

struct swipe_tracker {
    int down, spoiled;          /* a finger on the pad; more than one, or it ran long */
    int x0, y0, x, y;
    uint64_t t0;
};

static uint64_t now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u;
}

/* Feed the fingers each frame; a swipe is told once, when the finger lifts. */
static enum swipe swipe_update(struct swipe_tracker *k, const struct pad_touch *t, uint64_t ms)
{
    if (t->count > 0) {
        if (!k->down) {
            k->down = 1;
            k->spoiled = 0;
            k->x0 = k->x = t->x[0];
            k->y0 = k->y = t->y[0];
            k->t0 = ms;
        } else {
            k->x = t->x[0];
            k->y = t->y[0];
        }
        if (t->count > 1 || ms - k->t0 > SWIPE_MAX_MS)
            k->spoiled = 1;
        return SWIPE_NONE;
    }
    if (!k->down)
        return SWIPE_NONE;
    k->down = 0;
    if (k->spoiled)
        return SWIPE_NONE;
    const int dx = k->x - k->x0, dy = k->y - k->y0;
    const int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    if (ax >= SWIPE_MIN_X && ax >= 2 * ay)
        return dx > 0 ? SWIPE_RIGHT : SWIPE_LEFT;
    if (ay >= SWIPE_MIN_Y && ay >= 2 * ax)
        return dy > 0 ? SWIPE_DOWN : SWIPE_UP;
    return SWIPE_NONE;
}

void touchpad_frame(const struct gta_state *s)
{
    static struct swipe_tracker k;
    static const char *const names[] = {"", "left", "right", "up", "down"};
    struct pad_touch t;
    uint32_t button = 0;
    const char *what = "nothing";

    if (!pad_player_touch(0, &t))
        t.count = 0;
    const enum swipe w = swipe_update(&k, &t, now_ms());
    if (w == SWIPE_NONE)
        return;
    if (xbox_OverlayOpen() ? (w == SWIPE_UP || w == SWIPE_DOWN) : w == SWIPE_DOWN) {
        overlay_toggle();
        what = xbox_OverlayOpen() ? "settings open" : "settings closed";
    } else if (!xbox_OverlayOpen() && s->in_game && !s->paused && !s->cutscene && (w == SWIPE_LEFT || w == SWIPE_RIGHT)) {
        if (s->vehicle != GTA_ON_FOOT) {
            button = w == SWIPE_RIGHT ? PAD_UP : PAD_DOWN;
            what = w == SWIPE_RIGHT ? "next radio station" : "previous radio station";
        } else {
            button = w == SWIPE_RIGHT ? PAD_L1 : PAD_R1;
            what = w == SWIPE_RIGHT ? "next weapon" : "previous weapon";
        }
        pad_player_tap(0, button, TAP_MS);
    }
    if (controller_log())
        fprintf(stderr, "[TOUCH] swipe %s: %s\n", names[w], what);
}
