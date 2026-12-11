/* The player's settings (Phase 6): the same NAME=value switches the
 * environment gives (GTASA_FPS, GTASA_ATMOS, ...), kept in a settings file
 * the overlay writes. Precedence, highest first: env.txt or the shell, the
 * settings file, the console's defaults. */
#ifndef GTA_SETTINGS_H
#define GTA_SETTINGS_H

#include <stddef.h>

/* Once, at start, before any thread: reads the file and puts each of its
 * switches into the environment where the environment has none, so code
 * that reads its switch once at start sees it. The file is
 * GTASA_SETTINGS_FILE, else $XDG_CONFIG_HOME (or ~/.config)/gtasa-recomp/
 * settings.toml. */
void gta_settings_load(void);

/* A switch's value now: the overlay's, else the environment's; copied into
 * buf. NULL when neither has it. Any thread. */
const char *gta_setting(const char *name, char *buf, size_t n);
int gta_setting_int(const char *name, int fallback);

/* Sets a switch (the overlay), and writes the file. Any thread. */
void gta_setting_set(const char *name, const char *value);

/* Bumped at each gta_setting_set: a reader that caches a switch reads it
 * again when this moves. Any thread. */
unsigned gta_settings_gen(void);

#endif
