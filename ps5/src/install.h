/*
 * GTA San Andreas (Xbox recomp) for the PlayStation 5 - the first boot's
 * install: the game's files from the user's own disc, checked and put where
 * the title reads them (install.c). The title and the installer payload
 * (ps5/payload/installer) both build this file.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef GTASA_PS5_INSTALL_H
#define GTASA_PS5_INSTALL_H

#include <stddef.h>
#include <stdint.h>

/* A message for the user: a console notification (and klog) in the title, the
 * status file's error line in the payload. */
typedef void (*install_notify_fn)(const char *format, ...);

/* An unpack's progress, for a progress screen. update is called after every
 * file and every megabyte written (current: the file's path on the disc, "/"
 * separated); stop is asked as often, and nonzero stops the unpack (what it
 * wrote is removed). Either may be NULL. */
typedef struct install_progress {
    void (*update)(void *ctx, uint64_t bytes_done, uint64_t bytes_total,
                   uint64_t files_done, uint64_t files_total, const char *current);
    int (*stop)(void *ctx);
    void *ctx;
} install_progress;

enum {
    INSTALL_READY   = 0,    /* game_dir holds the release (a folder moved into place counts) */
    INSTALL_NOTHING = 1,    /* no disc files and no image in dump_dir */
    INSTALL_IMAGE   = 3,    /* an image to unpack: its path is in image */
    INSTALL_FILES   = 4,    /* the disc's files on another drive (no move): the folder is in
                             * image, for install_copy_folder */
    INSTALL_ERROR   = -1,   /* not the release, or could not be moved (told through notify) */
};

/* The quick part of the install. game_dir already there: its default.xbe is
 * checked. Not there: dump_dir is searched for the disc's files (default.xbe
 * and the rest, at its top or one folder down), checked and moved into place,
 * else for an Xbox disc image (*.iso, *.xiso), whose path goes to image. */
int install_prepare(const char *game_dir, const char *dump_dir, install_notify_fn notify,
                    char *image, size_t image_size);

/* Unpacks an Xbox disc image (a plain XDVDFS image or a full disc dump) into
 * game_dir, through game_dir".partial", once its default.xbe is found to be
 * the release. 0 installed, 1 another release (nothing written), -1 not an
 * image, damaged, stopped or failed (told through notify unless stopped). */
int install_image(const char *image, const char *game_dir, install_notify_fn notify,
                  const install_progress *progress);

/* Both of the above: 0 when game_dir holds the release, 2 when it does after
 * unpacking an image, 1 when there is nothing to install, -1 on failure.
 *
 * 2 asks for a fresh start: on the PS5 the game started minutes after the
 * title, past a long unpack, came up with a pad it never heard from
 * (2026-12-10; the next start was fine). The title now has the installer
 * payload start it again (install_screen.c). */
/* The disc's files in folder (checked by install_prepare) copied to game_dir,
 * with a notification at each quarter; folder is removed afterwards when
 * remove_source. 0, or -1 (told through notify; nothing left in game_dir). */
int install_copy_folder(const char *folder, const char *game_dir, install_notify_fn notify,
                        int remove_source);

int install_game(const char *game_dir, const char *dump_dir, install_notify_fn notify);

/* 1 when the file at path is the release's default.xbe (title 54540082, its
 * code sections byte for byte), 0 when it is another, -1 when unreadable. */
int install_check_xbe_file(const char *path);

/* Removes a tree (links removed, never followed). 0 when it is gone. */
int install_remove_tree(const char *path);

#endif
