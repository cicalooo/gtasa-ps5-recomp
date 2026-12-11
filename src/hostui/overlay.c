/* The settings overlay (Phase 6): the menu, its input and its picture.
 *
 * The picture is drawn here on the CPU, 960x540 RGBA with an 8x8 bitmap font
 * (font8x8.h) at twice its size, again only when something changes; the
 * presenter's pass (overlay_vk.c) scales it over the whole screen (4x at
 * 3840x2160, pixel for pixel). Each line is a switch of the player's
 * settings (src/gta_settings.c), its values the game's list
 * (src/gta_options.c); a change is set, and saved, at once.
 *
 * GTASA_OVERLAY_OPEN=1 opens it at start (a test of its picture).
 */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "overlay.h"
#include "font8x8.h"
#include "gta_settings.h"

#define W OVERLAY_W
#define H OVERLAY_H

static pthread_mutex_t s_mu = PTHREAD_MUTEX_INITIALIZER;
static int s_open = -1;            /* -1 until GTASA_OVERLAY_OPEN is read */
static int s_sel;
static unsigned s_gen = 1;         /* the picture's: bumped when it changes */
static unsigned s_drawn;           /* the gen the canvas shows */
static unsigned s_settings_seen;   /* gta_settings_gen when last drawn */
static uint8_t s_canvas[W * H * 4];

static int is_open(void)
{
    if (s_open < 0) {
        const char *e = getenv("GTASA_OVERLAY_OPEN");
        s_open = e && *e == '1';
    }
    return s_open;
}

int xbox_OverlayOpen(void)
{
    return __atomic_load_n(&s_open, __ATOMIC_ACQUIRE) == 1 || (s_open < 0 && is_open());
}

int xbox_OverlayWants(void)
{
    return xbox_OverlayOpen();
}

void overlay_toggle(void)
{
    pthread_mutex_lock(&s_mu);
    __atomic_store_n(&s_open, is_open() ? 0 : 1, __ATOMIC_RELEASE);
    s_gen++;
    pthread_mutex_unlock(&s_mu);
    fprintf(stderr, "[OVERLAY] %s\n", s_open ? "open" : "closed");
}

/* ---- the canvas -------------------------------------------------------- */
typedef struct { uint8_t r, g, b, a; } rgba;

static void fill(int x, int y, int w, int h, rgba c)
{
    for (int j = y < 0 ? 0 : y; j < y + h && j < H; j++)
        for (int i = x < 0 ? 0 : x; i < x + w && i < W; i++)
            memcpy(&s_canvas[(j * W + i) * 4], &c, 4);
}

/* Text at x, y (top left), each font pixel s x s; returns the end x. */
static int text(int x, int y, int s, rgba c, const char *t)
{
    for (; *t; t++, x += 8 * s) {
        const uint8_t *g = font8x8[(unsigned char)*t & 0x7F];
        for (int row = 0; row < 8; row++)
            for (int col = 0; col < 8; col++)
                if (g[row] & (1u << col))
                    fill(x + col * s, y + row * s, s, s, c);
    }
    return x;
}

static int text_w(int s, const char *t)
{
    return (int)strlen(t) * 8 * s;
}

/* The value index a switch has now: its current value's, else the first. */
static int current(const struct overlay_item *it)
{
    char buf[48];
    const char *v = gta_setting(it->name, buf, sizeof buf);

    for (int i = 0; v && it->values[i]; i++)
        if (!strcmp(it->values[i], v))
            return i;
    return 0;
}

static int count(const char *const *v)
{
    int n = 0;
    while (v[n])
        n++;
    return n;
}

/* With s_mu held. */
static void draw(void)
{
    static const rgba panel = {12, 14, 20, 225}, edge = {90, 110, 150, 255},
                      title = {255, 255, 255, 255}, label = {210, 214, 222, 255},
                      value = {255, 214, 120, 255}, dim = {140, 146, 160, 255},
                      bar = {38, 70, 130, 235};
    const int px = 120, py = 70, pw = W - 2 * px, ph = H - 2 * py, line = 30;
    int n;
    const struct overlay_item *items = overlay_items(&n);
    char buf[64];

    memset(s_canvas, 0, sizeof s_canvas);
    fill(px, py, pw, ph, panel);
    fill(px, py, pw, 2, edge);
    fill(px, py + ph - 2, pw, 2, edge);
    fill(px, py, 2, ph, edge);
    fill(px + pw - 2, py, 2, ph, edge);
    text(px + 24, py + 20, 3, title, "Settings");

    for (int i = 0; i < n; i++) {
        const struct overlay_item *it = &items[i];
        const int y = py + 76 + i * line;
        const int k = current(it);

        if (i == s_sel)
            fill(px + 12, y - 7, pw - 24, line - 2, bar);
        text(px + 24, y, 2, label, it->label);
        snprintf(buf, sizeof buf, "< %s >", it->shown[k]);
        text(px + pw - 24 - text_w(2, buf), y, 2, value, buf);
    }
    if (s_sel < n && items[s_sel].note) {
        snprintf(buf, sizeof buf, "%s: applies at the next start", items[s_sel].label);
        text(px + 24, py + ph - 64, 2, dim, buf);
    }
    text(px + 24, py + ph - 34, 2, dim, "D-pad: choose, change    Circle: close");
    s_settings_seen = gta_settings_gen();
}

int overlay_picture(uint8_t *dst, unsigned *gen)
{
    int copied = 0;

    pthread_mutex_lock(&s_mu);
    if (s_settings_seen != gta_settings_gen())
        s_gen++;
    if (s_drawn != s_gen) {
        draw();
        s_drawn = s_gen;
    }
    if (*gen != s_drawn) {
        memcpy(dst, s_canvas, sizeof s_canvas);
        *gen = s_drawn;
        copied = 1;
    }
    pthread_mutex_unlock(&s_mu);
    return copied;
}

void overlay_actions(unsigned a)
{
    int n;
    const struct overlay_item *items = overlay_items(&n);

    if (!a || !xbox_OverlayOpen())
        return;
    if (a & OV_BACK) {
        overlay_toggle();
        return;
    }
    pthread_mutex_lock(&s_mu);
    if (a & OV_UP)
        s_sel = (s_sel + n - 1) % n;
    if (a & OV_DOWN)
        s_sel = (s_sel + 1) % n;
    if (a & (OV_LEFT | OV_RIGHT | OV_ACCEPT)) {
        const struct overlay_item *it = &items[s_sel];
        const int m = count(it->values);
        const int k = (current(it) + ((a & OV_LEFT) ? m - 1 : 1)) % m;
        pthread_mutex_unlock(&s_mu);
        gta_setting_set(it->name, it->values[k]);
        pthread_mutex_lock(&s_mu);
    }
    s_gen++;
    pthread_mutex_unlock(&s_mu);
}
