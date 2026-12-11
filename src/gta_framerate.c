/* Frame rate (Phase 3.1): the game's own 30 fps limiter, made a choice.
 *
 * The Xbox build's present step (0x273678) waits, while the game state word
 * (0x5ECE48) is 7 (in game), until the vblank counter its vblank callback
 * moves (0x5F2534) is two past the value it saved at the last present
 * (0x5F4A28). It then shows the frame with vsync (RenderWare's camera show
 * raster, presentation interval ONE) and saves the counter again: two 60 Hz
 * vblanks a frame, 30 fps. The frontend and loading screens never wait here.
 *
 * GTASA_FPS=60 makes it one vblank: before the original runs, the saved value
 * is moved back by one, so the game's own loop waits for the next vblank
 * after the last present instead of the one after that. Everything else in
 * the step is the original's. GTASA_FPS=30 (the default) leaves it alone.
 * A few scripts hold 30 fps at 60 (gta_script_wants_30).
 *
 * The game's clock (CTimer) measures real time, so its time step halves at
 * 60 fps; the mechanics that assume 30 are src/gta_physics60.c's.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>   /* strcasecmp */
#include <stdint.h>
#include <time.h>      /* clock_gettime */

#define RECOMP_GENERATED_CODE 1
#include "recomp_types.h"     /* MEM32 */
#include "gta_addrs.h"
#include "gta_framerate.h"
#include "gta_state.h"
#include "gta_drawdist.h"
#include "gta_settings.h"

/* 30 or 60, from GTASA_FPS: read again when the settings overlay changes it. */
unsigned gta_fps(void)
{
    static unsigned s_fps, s_gen;
    const unsigned gen = gta_settings_gen();

    if (!s_fps || gen != s_gen) {
        char buf[16];
        const char *e = gta_setting("GTASA_FPS", buf, sizeof buf);
        const unsigned was = s_fps;
        s_gen = gen;
        s_fps = 30;
        if (e && *e) {
            if (!strcmp(e, "60"))
                s_fps = 60;
            else if (strcmp(e, "30"))
                fprintf(stderr, "[FRAMERATE] GTASA_FPS=%s: 30 or 60; using 30\n", e);
        }
        if (s_fps != was)
            fprintf(stderr, "[FRAMERATE] in game: %u fps (%u vblank%s a frame)\n", s_fps,
                    s_fps == 60 ? 1u : 2u, s_fps == 60 ? "" : "s");
    }
    return s_fps;
}

/* Scripts that want 30 fps even when GTASA_FPS=60, as Framerate Vigilante's
 * automatic limit has them (its other cases ask for 60 or more, which 60
 * already is): the pool and girlfriend minigames, and Big Smoke's walk in
 * DRUGS1 indoors, which can stop at a high rate (Framerate Vigilante asks
 * for 50 there; here it is 30 or 60). The name of the script that holds the
 * rate, or NULL. GTASA_FPS_AUTO=0 leaves the rate at 60 throughout;
 * GTASA_FPS_AUTO=log also prints the running scripts' names as they change. */
static const char *gta_script_wants_30(void)
{
    static int on = -1;
    static char s_last[1024];
    char all[1024];
    const char *why = NULL;
    size_t len = 0;
    uint32_t s;
    int n;

    if (on < 0) {
        const char *e = getenv("GTASA_FPS_AUTO");
        on = !(e && !strcmp(e, "0")) + (e && !strcmp(e, "log"));
    }
    if (!on)
        return NULL;
    all[0] = 0;
    for (s = MEM32(GTA_ACTIVE_SCRIPTS), n = 0; s && n < 256; s = MEM32(s), n++) {
        char name[GTA_SCRIPT_NAME_LEN + 1];
        int i;

        for (i = 0; i < GTA_SCRIPT_NAME_LEN; i++)
            name[i] = (char)MEM8(s + GTA_SCRIPT_NAME + i);
        name[GTA_SCRIPT_NAME_LEN] = 0;
        if (on > 1 && len + sizeof name + 1 < sizeof all)
            len += (size_t)snprintf(all + len, sizeof all - len, " %s", name);
        if (why)
            continue;
        if (!strcasecmp(name, "POOL2"))
            why = "POOL2";
        else if (!strcasecmp(name, "GFSEX"))
            why = "GFSEX";
        else if (!strcasecmp(name, "DRUGS1")) {
            uint32_t ped = MEM32(GTA_PLAYERS);
            if (ped && MEM8(ped + GTA_ENT_AREA) != 0)
                why = "DRUGS1";
        }
    }
    if (on > 1 && strcmp(all, s_last)) {
        fprintf(stderr, "[FRAMERATE] scripts:%s\n", all);
        memcpy(s_last, all, sizeof s_last);
    }
    return why;
}

/* GTASA_FRAMETIME=1: where a frame's time goes, once per 600 frames in game.
 * "Game work" is from one present step's end to the next one's start (the
 * game's update and its drawing calls, and any wait for pushbuffer room in
 * between); "present" is the step itself (the hand-off and the vblank wait,
 * which the game spins on). The guest CPU's own load cannot tell the two
 * apart: the vblank wait is a loop in guest code. The waits on the executor
 * (D3D's fence wait and its write-combine flush, src/gta_d3d.c) are added up
 * over the same frames, wherever they fall; what is left of game work is the
 * game's own computing. */
static uint64_t ft_now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

extern uint64_t gta_d3d_fence_wait_ns, gta_d3d_flush_ns;   /* src/gta_d3d.c */
extern unsigned gta_d3d_fence_waits, gta_d3d_flushes;

static void frametime(uint64_t enter, uint64_t leave)
{
    static int on = -1;
    static uint64_t last_leave, work_ns, present_ns, worst_ns;
    static unsigned frames, over;
    uint64_t work;

    if (on < 0)
        on = getenv("GTASA_FRAMETIME") && *getenv("GTASA_FRAMETIME") != '0';
    if (!on)
        return;
    if (MEM32(GTA_GAME_STATE) != GTA_GS_IN_GAME || !last_leave) {
        last_leave = leave;
        gta_d3d_fence_wait_ns = gta_d3d_flush_ns = 0;
        gta_d3d_fence_waits = gta_d3d_flushes = 0;
        return;
    }
    work = enter - last_leave;
    last_leave = leave;
    work_ns += work;
    present_ns += leave - enter;
    if (work > worst_ns)
        worst_ns = work;
    if (work > 16667000u)
        over++;
    if (++frames == 600) {
        fprintf(stderr, "[FRAMETIME] 600 frames: game work %.2f ms a frame (worst %.1f,"
                " %u over 16.7), present and vblank wait %.2f ms; waits on the executor:"
                " fences %.2f ms (%u), flushes %.2f ms (%u)\n",
                work_ns / 600e6, worst_ns / 1e6, over, present_ns / 600e6,
                gta_d3d_fence_wait_ns / 600e6, gta_d3d_fence_waits,
                gta_d3d_flush_ns / 600e6, gta_d3d_flushes);
        gta_d3d_fence_wait_ns = gta_d3d_flush_ns = 0;
        gta_d3d_fence_waits = gta_d3d_flushes = 0;
        frames = over = 0;
        work_ns = present_ns = worst_ns = 0;
    }
}

/* The present step (0x273678): the original, waiting one vblank at 60 fps. */
extern void sub_00273678_gen(void);
void sub_00273678(void)
{
    uint64_t enter;

    gta_state_frame();
    gta_drawdist_frame();
    if (MEM32(GTA_GAME_STATE) == GTA_GS_IN_GAME) {
        gta_physics_debug_frame();
        if (gta_fps() == 60) {
            static const char *s_held;
            const char *why = gta_script_wants_30();

            if (why != s_held) {
                if (why)
                    fprintf(stderr, "[FRAMERATE] 30 fps while %s runs\n", why);
                else
                    fprintf(stderr, "[FRAMERATE] back to 60 fps\n");
                s_held = why;
            }
            if (!why)
                MEM32(GTA_LAST_PRESENT_VBLANK) = MEM32(GTA_LAST_PRESENT_VBLANK) - 1u;
        }
    }
    enter = ft_now_ns();
    sub_00273678_gen();
    frametime(enter, ft_now_ns());
}
