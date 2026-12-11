/* gta_drawdist.h - the draw distance option (gta_drawdist.c) */
#ifndef GTA_DRAWDIST_H
#define GTA_DRAWDIST_H

/* Once a frame, on the game thread: puts GTASA_DRAW_DISTANCE into the game's
 * LOD distance scale. */
void gta_drawdist_frame(void);

#endif
