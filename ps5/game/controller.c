/* The weak hook src/gta_state.c calls each frame, in the PS5 build. */
#include <stdlib.h>

#include "controller.h"
#include "gta_settings.h"
#include "../src/platform.h"

void gta_controller_frame(const struct gta_state *s);

int controller_log(void)
{
    static int on = -1;

    if (on < 0) {
        const char *e = getenv("GTASA_STATELOG");
        on = e && *e && *e != '0';
    }
    return on;
}

void gta_controller_frame(const struct gta_state *s)
{
    static unsigned gen = ~0u;

    if (gen != gta_settings_gen()) {
        /* the settings overlay's "Vibration", percent */
        const int v = gta_setting_int("PS5_VIBRATION", 100);
        gen = gta_settings_gen();
        pad_vibration_scale(v < 0 ? 0.0f : v > 100 ? 1.0f : v / 100.0f);
    }
    triggers_frame(s);
    touchpad_frame(s);
}
