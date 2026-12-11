/*
 * GTA San Andreas (Xbox recomp) for the PlayStation 5 - starting the title
 * from a payload (the installer payload and the bundle payload).
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef GTASA_PS5_LAUNCH_H
#define GTASA_PS5_LAUNCH_H

typedef void (*launch_log_fn)(const char *format, ...) __attribute__((format(printf, 1, 2)));

/* 1 when the console's running app is the title. (Host: 0.) */
int launch_title_running(const char *title_id);

/* Starts the title for the user at the screen; 0 once it runs. Logs each try.
 * (Host: writes the title id to title_dir/.installer/launched, for the tests.) */
int launch_title(const char *title_id, const char *title_dir, launch_log_fn log);

#endif
