/*
 * GTA San Andreas (Xbox recomp) for the PlayStation 5 - a CPU-drawn picture
 * shown full screen through Vulkan (screen_vk.c), for the install screen.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef GTASA_PS5_SCREEN_VK_H
#define GTASA_PS5_SCREEN_VK_H

#include <stdint.h>

/* A full-screen window for pictures of width x height (RGBA, 8 bits each,
 * R in the lowest byte). 0 when it is up. */
int screen_open(int width, int height);

/* Shows a picture: copied at once, presented at the next vblank. */
int screen_show(const uint32_t *rgba);

/* Everything screen_open made, gone (the game makes its own later). */
void screen_close(void);

#endif
