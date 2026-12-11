/* The settings overlay's lines (Phase 6): the switches a player can change,
 * the first value of each its default. Those read once at start say so; the
 * rest take effect at once (src/gta_framerate.c, src/gta_ps2fx.c, the PS5
 * controller in ps5/game/). */
#include <stddef.h>

#include "hostui/overlay.h"

#define LIST(...) (const char *const[]){__VA_ARGS__, NULL}

static const struct overlay_item s_items[] = {
    {"Frame rate", "GTASA_FPS", LIST("60", "30"), LIST("60 fps", "30 fps"), NULL},
    {"Radiosity glow", "GTASA_RADIOSITY", LIST("1", "0"), LIST("On", "Off"), NULL},
    {"Adaptive triggers", "PS5_TRIGGER_STRENGTH", LIST("100", "150", "0", "50"),
     LIST("Medium", "High", "Off", "Low"), NULL},
    {"Vibration", "PS5_VIBRATION", LIST("100", "0", "50"), LIST("Full", "Off", "Half"), NULL},
    {"Draw distance", "GTASA_DRAW_DISTANCE", LIST("1.0", "1.25", "1.5", "1.8"),
     LIST("Original", "Far", "Farther", "Farthest"), NULL},
    {"Resolution", "RECOMP_RENDER_SCALE", LIST("3", "4", "1", "2"),
     LIST("3x (1440p)", "4x (1920p)", "1x (480p)", "2x (960p)"), "next start"},
    {"Button prompts", "GTASA_BUTTONS", LIST("ps", "xbox"), LIST("PlayStation", "Xbox"),
     "next start"},
    {"Aspect", "GTASA_ASPECT", LIST("16:9", "4:3"), LIST("16:9 wide", "4:3 original"),
     "next start"},
};

const struct overlay_item *overlay_items(int *n)
{
    *n = (int)(sizeof s_items / sizeof s_items[0]);
    return s_items;
}
