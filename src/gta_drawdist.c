/*
 * gta_drawdist.c - the draw distance option
 *
 * The PC game's draw distance slider sets CRenderer::ms_lodDistScale (0.925
 * to 1.8, 1.2 by default); the Xbox game has no slider and leaves it at 1.0
 * (GTA_LOD_DIST_SCALE). The camera multiplies every model's draw distance by
 * it each frame (70 / FOV times the scale), so a larger scale keeps the
 * detailed buildings and their low-detail stand-ins on screen further out.
 * The far clip and fog stay the time cycle's: what the scale changes is how
 * far detail reaches inside them.
 *
 * GTASA_DRAW_DISTANCE: the scale, 1.0 (the Xbox's, the default) to 2.0. Live:
 * the overlay's change shows on the next frame. More detail streams in at a
 * larger scale, against the same guest streaming memory (the Xbox's 64 MB).
 *
 * Traffic and pedestrians: the camera sets a second multiplier beside the
 * draw distances', the one the cars' and peds' creation and removal
 * distances use (TheCamera's generation multiplier, 70 / FOV, without the
 * scale; the PC game leaves it so too). With only the draw distance larger,
 * cars and people appeared in plain view at the Xbox's distances (user,
 * PS5). The camera step (0xE13AF) is wrapped and that multiplier takes the
 * same scale, so they come and go as far out, relative to what is drawn,
 * as on the Xbox. The pools are the Xbox's: the same number of cars and
 * people spread over the larger area.
 */
#include <stdio.h>
#include <stdlib.h>

#include "recomp_types.h"     /* MEMF */
#include "gta_addrs.h"
#include "gta_drawdist.h"
#include "gta_settings.h"

void gta_drawdist_frame(void)
{
    static unsigned s_gen = ~0u;
    static float s_want;
    unsigned gen = gta_settings_gen();
    if (gen != s_gen) {
        char buf[32];
        float v = 1.0f;
        s_gen = gen;
        if (gta_setting("GTASA_DRAW_DISTANCE", buf, sizeof buf))
            v = strtof(buf, NULL);
        if (!(v >= 1.0f))
            v = 1.0f;
        if (v > 2.0f)
            v = 2.0f;
        if (v != s_want)
            fprintf(stderr, "[DRAWDIST] detail distance %.2fx (the Xbox's 1.00x)\n", v);
        s_want = v;
    }
    if (MEMF(GTA_LOD_DIST_SCALE) != s_want)
        MEMF(GTA_LOD_DIST_SCALE) = s_want;
}

/* The camera step that sets both multipliers each frame (0xE13AF: the LOD
 * one as 70/FOV, or 1.0, times GTA_LOD_DIST_SCALE, the generation one
 * unscaled). After it the generation one is the LOD one over the scale; it
 * becomes that times the draw distance. Set from the LOD one, so a second
 * call in a frame changes nothing. */
extern void sub_000E13AF_gen(void);
void sub_000E13AF(void)
{
    float lod, scale;

    sub_000E13AF_gen();
    scale = MEMF(GTA_LOD_DIST_SCALE);
    if (scale > 1.0f && scale <= 2.0f) {
        static float s_said;
        lod = MEMF(GTA_CAM_LODDISTMUL);
        if (scale != s_said) {
            s_said = scale;
            fprintf(stderr, "[DRAWDIST] traffic and pedestrians %.2fx too (generation"
                            " multiplier %.3f -> %.3f)\n", (double)scale,
                    (double)MEMF(GTA_CAM_GENDISTMUL), (double)lod);
        }
        MEMF(GTA_CAM_GENDISTMUL) = lod;      /* (lod / scale) * scale */
    }
}
