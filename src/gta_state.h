/* What the player is doing, for the controller (Phase 6): read from the
 * game's memory once a frame on the game thread, kept as a snapshot that any
 * thread may copy. Offsets: src/gta_state.c. */
#ifndef GTA_STATE_H
#define GTA_STATE_H

#include <stdint.h>

/* CVehicle subtypes (+0x594), as the game numbers them */
enum gta_vehicle_kind {
    GTA_ON_FOOT = -1,
    GTA_CAR = 0, GTA_MONSTER_TRUCK = 1, GTA_QUAD = 2, GTA_HELI = 3, GTA_PLANE = 4,
    GTA_BOAT = 5, GTA_TRAIN = 6, GTA_BIKE = 9, GTA_BMX = 10, GTA_TRAILER = 11,
};

struct gta_state {
    uint32_t frame;      /* snapshots taken so far; 0 = none yet */
    uint8_t in_game;     /* the main loop is in game and there is a player */
    uint8_t paused;      /* the pause menu is up, or the game stopped its clock */
    uint8_t cutscene;    /* a cutscene is playing */
    uint8_t widescreen;  /* the camera's cinematic bars (cutscenes, scripted shots) */
    int8_t vehicle;      /* enum gta_vehicle_kind */
    uint8_t driver;      /* the player drives it (not a passenger) */
    float speed_kmh;     /* the player's, or the vehicle's, speed */
    float gas;           /* vehicle pedals: gas -1..1 (negative reverses), brake 0..1 */
    float brake;
    int32_t weapon;      /* weapon type in the active slot (0 = fists) */
    int32_t clip;        /* rounds in the clip */
    int32_t ammo;        /* rounds in all */
    float health;
};

/* Once a frame, on the game thread (src/gta_framerate.c). */
void gta_state_frame(void);

/* Copies the latest snapshot; any thread. */
void gta_state_get(struct gta_state *out);

#endif
