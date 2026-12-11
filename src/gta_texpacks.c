/*
 * gta_texpacks.c - the title's texture packs
 *
 * The toolkit swaps a title texture for a PNG of the same hash from a pack
 * folder (nv2a_texpack.h; this build's PNG reader is src/hostui/
 * texpack_host.c). The title's own pack: the PlayStation button prompts,
 * assets/textures/ps-buttons, our own art for the 26 textures of
 * models/xbxbtns.txd (tools/make_ps_buttons.py draws them and names them by
 * the textures' hashes). GTASA_BUTTONS=xbox keeps the game's own.
 *
 * The folder: GTASA_ASSETS_DIR (the PS5 title folder's assets/), else the
 * source tree's assets/ (GTASA_ASSETS_DEFAULT). The mods' texture packs
 * (mods/<name>/textures, gta_mods.c) go first, so a mod can replace a
 * button too. Read once, at start: the overlay's switch applies at the next
 * start.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gta_mods.h"
#include "gta_settings.h"
#include "gta_texpacks.h"
#include "nv2a_texpack.h"

#ifndef GTASA_ASSETS_DEFAULT
#define GTASA_ASSETS_DEFAULT "assets"
#endif

void gta_texpacks_init(void)
{
    static int done;
    static char dir[1024];
    struct nv2a_texpack_src src[NV2A_TEXPACK_MAX_PACKS];
    char buttons[16];
    const char *assets = getenv("GTASA_ASSETS_DIR");
    unsigned n = 0;
    int keys = 0;

    if (done)
        return;
    done = 1;
    if (!gta_setting("GTASA_BUTTONS", buttons, sizeof buttons))
        snprintf(buttons, sizeof buttons, "ps");
    if (!assets || !*assets)
        assets = GTASA_ASSETS_DEFAULT;
    gta_mods_init();
    n = gta_mods_texpacks(src, NV2A_TEXPACK_MAX_PACKS - 1);
    if (!strcmp(buttons, "ps")) {
        snprintf(dir, sizeof dir, "%s/textures/ps-buttons", assets);
        memset(&src[n], 0, sizeof src[n]);
        src[n].dir = dir;
        src[n].name = "ps-buttons";
        src[n].alpha = NV2A_TEXPACK_ALPHA_PNG;
        src[n].compress = NV2A_TEXPACK_COMPRESS_OFF;
        n++;
    }
    if (n)
        keys = nv2a_texpack_set(src, n);
    if (!strcmp(buttons, "ps"))
        fprintf(stderr, "[TEXPACK] button prompts: PlayStation, %d textures from %s\n", keys, dir);
    else
        fprintf(stderr, "[TEXPACK] button prompts: the game's own (GTASA_BUTTONS=%s)\n", buttons);
}
