/* gta_mods.h - the mods/ folder (gta_mods.c) */
#ifndef GTA_MODS_H
#define GTA_MODS_H

#include <stddef.h>

#include "nv2a_texpack.h"

/* Once, at start, before the game opens a file: indexes the mods folder. */
void gta_mods_init(void);

/* The toolkit's file overlay hook (patch 0024): a mod's copy of a game file. */
int xbox_FileOverlay(const char *xbox_path, char *host_path, size_t n);

/* The mods' texture packs in their order (at most max): for gta_texpacks.c,
 * in front of the port's own. Valid after gta_mods_init. */
unsigned gta_mods_texpacks(struct nv2a_texpack_src *out, unsigned max);

#endif
