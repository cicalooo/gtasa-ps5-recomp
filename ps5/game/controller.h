/* The DualSense's game-aware parts (Phase 6), run once a frame on the game
 * thread with the game state snapshot (src/gta_state.c). */
#ifndef PS5_GAME_CONTROLLER_H
#define PS5_GAME_CONTROLLER_H

#include "gta_state.h"

/* Adaptive triggers (triggers.c). */
void triggers_frame(const struct gta_state *s);
/* Touch pad gestures (touchpad.c). */
void touchpad_frame(const struct gta_state *s);
/* GTASA_STATELOG=1: say what these do. */
int controller_log(void);

#endif
