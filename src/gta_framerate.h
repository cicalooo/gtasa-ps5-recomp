/* Frame rate and the physics that depend on it (Phase 3). */
#ifndef GTA_FRAMERATE_H
#define GTA_FRAMERATE_H

/* 30 (the default) or 60, from GTASA_FPS (src/gta_framerate.c). */
unsigned gta_fps(void);

/* Once a frame in game, before the present step: the test aids of
 * src/gta_physics60.c (GTASA_DEBUG_WARP, GTASA_PHYSLOG). */
void gta_physics_debug_frame(void);

#endif
