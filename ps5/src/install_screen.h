/*
 * GTA San Andreas (Xbox recomp) for the PlayStation 5 - the install screen
 * (install_screen.c): a disc image unpacked with its progress on screen,
 * through the installer payload when a payload loader runs, else in the title.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef GTASA_PS5_INSTALL_SCREEN_H
#define GTASA_PS5_INSTALL_SCREEN_H

#include "install.h"

enum {
    INSTALL_SCREEN_RELAUNCH = 0,   /* installed: close now, the payload starts the title again */
    INSTALL_SCREEN_RESTART  = 1,   /* installed: close, the user starts the title again */
    INSTALL_SCREEN_FAILED   = -1,  /* not installed (shown why) */
};

/* Unpacks image (inside title_dir) into title_dir/game_name. relaunch_id: the
 * title id the payload starts again once the game is in place (NULL: none). */
int install_screen_run(const char *title_dir, const char *image, const char *game_name,
                       const char *relaunch_id, install_notify_fn notify);

#endif
