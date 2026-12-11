/* The settings overlay (Phase 6). The toolkit's Vulkan presenter
 * (fb_present_vulkan.c, built with XBOXRECOMP_HAVE_OVERLAY) asks the first
 * two each present and calls xbox_OverlayVulkanDraw (overlay_vulkan.h). */
#ifndef HOSTUI_OVERLAY_H
#define HOSTUI_OVERLAY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The menu is up: the presenter presents every turn. */
int xbox_OverlayOpen(void);
/* There is something to draw. */
int xbox_OverlayWants(void);

/* Opens or closes it. Any thread. */
void overlay_toggle(void);

/* Menu input while it is open: the actions pressed since the last call. */
enum overlay_action {
    OV_UP = 1, OV_DOWN = 2, OV_LEFT = 4, OV_RIGHT = 8, OV_ACCEPT = 16, OV_BACK = 32,
};
void overlay_actions(unsigned actions);

/* The picture: OVERLAY_W x OVERLAY_H RGBA, the top row first. Copies it into
 * dst and returns 1 when it differs from the one *gen names (and updates
 * *gen); 0 otherwise. */
#define OVERLAY_W 960
#define OVERLAY_H 540
int overlay_picture(uint8_t *dst, unsigned *gen);

/* What the game puts in the menu (src/gta_options.c): each line a switch
 * (gta_settings.h) and its values, the first value the default. */
struct overlay_item {
    const char *label;
    const char *name;                  /* the switch */
    const char *const *values;         /* NULL-terminated */
    const char *const *shown;          /* the values as the menu says them */
    const char *note;                  /* e.g. "next start", or NULL */
};
const struct overlay_item *overlay_items(int *n);

#ifdef __cplusplus
}
#endif

#endif
