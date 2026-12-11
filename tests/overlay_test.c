/* Host test of the settings overlay's menu, settings file and picture
 * (src/hostui/overlay.c, src/gta_settings.c, src/gta_options.c), without
 * Vulkan. Writes the picture as BMP files for a look. Run: tests/overlay_test.sh */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hostui/overlay.h"
#include "gta_settings.h"

static unsigned char pic[OVERLAY_W * OVERLAY_H * 4];
static int failures;

static void expect(const char *what, int ok)
{
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    failures += !ok;
}

/* 32-bit BMP over a checker, so transparency shows */
static void bmp(const char *path)
{
    FILE *f = fopen(path, "wb");
    unsigned char h[54] = {'B', 'M'};
    const unsigned size = 54 + OVERLAY_W * OVERLAY_H * 3;
    if (!f)
        return;
    h[2] = size & 255; h[3] = (size >> 8) & 255; h[4] = (size >> 16) & 255; h[10] = 54; h[14] = 40;
    h[18] = OVERLAY_W & 255; h[19] = OVERLAY_W >> 8; h[22] = OVERLAY_H & 255; h[23] = OVERLAY_H >> 8;
    h[26] = 1; h[28] = 24;
    fwrite(h, 1, 54, f);
    for (int y = OVERLAY_H - 1; y >= 0; y--)
        for (int x = 0; x < OVERLAY_W; x++) {
            const unsigned char *p = &pic[(y * OVERLAY_W + x) * 4];
            const int bg = ((x / 16 + y / 16) & 1) ? 90 : 60;
            unsigned char o[3];
            for (int c = 0; c < 3; c++)
                o[2 - c] = (unsigned char)((p[c] * p[3] + bg * (255 - p[3])) / 255);
            fwrite(o, 1, 3, f);
        }
    fclose(f);
}

static int file_has(const char *path, const char *line)
{
    char buf[256];
    FILE *f = fopen(path, "r");
    int found = 0;
    while (f && fgets(buf, sizeof buf, f))
        found |= strstr(buf, line) != NULL;
    if (f)
        fclose(f);
    return found;
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    char path[512], file[512], buf[48];
    unsigned gen = 0;

    snprintf(file, sizeof file, "%s/settings.toml", dir);
    remove(file);
    setenv("GTASA_SETTINGS_FILE", file, 1);
    unsetenv("GTASA_FPS");
    setenv("GTASA_ASPECT", "16:9", 1);
    gta_settings_load();

    expect("closed at start", !xbox_OverlayOpen());
    overlay_toggle();
    expect("open after toggle", xbox_OverlayOpen() && xbox_OverlayWants());
    expect("first picture copied", overlay_picture(pic, &gen) == 1);
    expect("same picture not copied again", overlay_picture(pic, &gen) == 0);
    snprintf(path, sizeof path, "%s/overlay_0.bmp", dir);
    bmp(path);

    overlay_actions(OV_RIGHT);                 /* frame rate: 60 -> 30 */
    expect("frame rate set to 30", gta_setting("GTASA_FPS", buf, sizeof buf) && !strcmp(buf, "30"));
    expect("file written", file_has(file, "GTASA_FPS = \"30\""));
    expect("picture changed", overlay_picture(pic, &gen) == 1);
    overlay_actions(OV_LEFT);                  /* back to 60 */
    expect("frame rate back to 60", gta_setting("GTASA_FPS", buf, sizeof buf) && !strcmp(buf, "60"));

    overlay_actions(OV_DOWN);
    overlay_actions(OV_DOWN);                  /* adaptive triggers */
    overlay_actions(OV_ACCEPT);                /* Medium -> High */
    expect("triggers High (150)", gta_setting_int("PS5_TRIGGER_STRENGTH", -1) == 150);
    overlay_actions(OV_UP);
    overlay_actions(OV_UP);
    overlay_actions(OV_UP);                    /* wraps to the last line: aspect */
    overlay_actions(OV_RIGHT);
    expect("aspect 4:3 (over the environment's 16:9)",
           gta_setting("GTASA_ASPECT", buf, sizeof buf) && !strcmp(buf, "4:3"));
    overlay_picture(pic, &gen);
    snprintf(path, sizeof path, "%s/overlay_1.bmp", dir);
    bmp(path);

    overlay_actions(OV_BACK);
    expect("closed by back", !xbox_OverlayOpen());
    printf("%d failure(s)\n", failures);
    return failures != 0;
}
