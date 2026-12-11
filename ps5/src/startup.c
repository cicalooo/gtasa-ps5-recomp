/*
 * GTA San Andreas (Xbox recomp) for the PlayStation 5 - what runs before main.
 * Adapted from griches/PS5_Burnout3's ps5/src/startup.c (MIT).
 *
 * A constructor: standard error into klog and the shell's splash dismissed
 * (platform_init), IEEE floating point, the folders a title keeps its files
 * in, and the environment the console does not give a title. Then main gets
 * the game's folder as its argument.
 *
 * A title sees its own folder (/app0, which is /data/homebrew/PPSA99540):
 *
 *   /app0/dump/                             where your own disc goes: its files
 *                                           (default.xbe, data/, ...) or its
 *                                           image (.iso, .xiso); the first boot
 *                                           installs it (install.c)
 *   /app0/Grand Theft Auto - San Andreas/   the installed game's files
 *   /app0/userdata/                         saves and caches (XDG_DATA_HOME, HOME)
 *   /app0/userdata/settings.toml            the settings overlay's choices
 *   /app0/assets/                           the port's own files (textures/ps-buttons)
 *   /app0/mods/<name>/                      files over the game's, and textures/ packs
 *   /app0/cache/                            the shader cache (XDG_CACHE_HOME)
 *   /app0/env.txt                           optional: NAME=value lines for the
 *                                           environment (GTASA_* and RECOMP_*
 *                                           switches, README.md)
 *
 * SPDX-License-Identifier: MIT
 */
#include <SDL_stdinc.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <ps5platform/fp.h>
#include <ps5platform/memory.h>

#include <pthread.h>

#include "install.h"
#include "install_screen.h"
#include "platform.h"

#define TITLE_DIR "/app0"
#define GAME_NAME "Grand Theft Auto - San Andreas"
#define GAME_DIR  TITLE_DIR "/" GAME_NAME

/* Both copies of the environment: the console's libc keeps what setenv sets
 * apart from the `environ` SDL copies. */
static void set(const char *name, const char *value, int overwrite)
{
    setenv(name, value, overwrite);
    SDL_setenv(name, value, overwrite);
}

/* A notification on the console's screen (and in klog). */
int sceKernelSendNotificationRequest(int device, void *request, size_t size, int blocking);

static void notify(const char *format, ...)
{
    static struct {
        char unused[45];
        char message[3075];
    } request;
    va_list arguments;

    memset(&request, 0, sizeof request);
    va_start(arguments, format);
    vsnprintf(request.message, sizeof request.message, format, arguments);
    va_end(arguments);
    say("%s", request.message);
    sceKernelSendNotificationRequest(0, &request, sizeof request, 0);
}

/* The game leaves through exit() from several places: the shell is asked to
 * close the title, as when main returns, or it shows the title as crashed. */
void catchReturnFromMain(int status);

static void leave(void)
{
    static int left;

    if (!left++)
        catchReturnFromMain(0);
}

/* main with the console's arguments: the game's folder, then whatever
 * /app0/args.txt has, one argument a line. */
int __real_main(int argc, char **argv, char **envp);

int __wrap_main(int argc, char **argv, char **envp)
{
    static char game_dir[] = GAME_DIR;
    static char extra[16][256];
    char *args[64];
    int count = 0, lines = 0;
    FILE *file;

    char image[1024];

    switch (install_prepare(GAME_DIR, TITLE_DIR "/dump", notify, image, sizeof image)) {
    case INSTALL_READY:
        break;
    case INSTALL_IMAGE:
        /* the unpack on screen; through the installer payload, which starts
         * the title again once the game is in place (install_screen.c) */
        switch (install_screen_run(TITLE_DIR, image, GAME_NAME, PS5_TITLE_ID, notify)) {
        case INSTALL_SCREEN_RELAUNCH:
            return 0;
        case INSTALL_SCREEN_RESTART:
            notify("San Andreas: installed. Start the title again to play.");
            sleep(4);
            return 0;
        default:            /* shown why */
            sleep(2);
            return 0;
        }
    case INSTALL_FILES:     /* dump/ on another drive than the title (a link) */
        if (install_copy_folder(image, GAME_DIR, notify, 1) == 0)
            break;
        sleep(6);
        return 0;
    case INSTALL_NOTHING:
        notify("San Andreas: no game data.\nPut your own USA Xbox disc's files "
               "(default.xbe, data/, models/, ...) or its image (.iso) in\n"
               "/data/gtasa/ and send gtasa-ps5.elf to your payload loader again.");
        sleep(4);       /* the notification stays up while the title closes */
        return 0;
    default:            /* told why */
        sleep(6);
        return 0;
    }
    args[count++] = argc > 0 ? argv[0] : "eboot.bin";
    args[count++] = game_dir;
    for (int i = 1; i < argc && count < 40; i++)
        args[count++] = argv[i];
    if ((file = fopen(TITLE_DIR "/args.txt", "r")) != NULL) {
        while (lines < 16 && count < 63 && fgets(extra[lines], sizeof extra[lines], file)) {
            extra[lines][strcspn(extra[lines], "\r\n")] = 0;
            if (extra[lines][0] && extra[lines][0] != '#') {
                say("args.txt: %s", extra[lines]);
                args[count++] = extra[lines++];
            }
        }
        fclose(file);
    }
    args[count] = NULL;
    return __real_main(count, args, envp);
}

/* A watchdog: the title's memory into klog when it moves by 64 MiB, and an end
 * to the title before the console itself runs short (GTASA_PS5_MEMORY_FLOOR_MB
 * of direct memory left, default 1024; 96 MiB of flexible memory). */
static void *memory_guard(void *unused)
{
    const char *floor_text = getenv("GTASA_PS5_MEMORY_FLOOR_MB");
    const uint64_t floor = (floor_text ? strtoull(floor_text, NULL, 10) : 1024u) << 20;
    uint64_t last = 0;

    (void)unused;
    for (;;) {
        struct ps5_memory_stats memory;
        if (ps5_memory_query(&memory)) {
            const uint64_t used = memory.total_bytes - memory.free_bytes;
            if (last == 0 || used > last + (64u << 20) || used + (64u << 20) < last) {
                say("[memory] direct free %llu MiB of %llu, flexible %llu MiB",
                    (unsigned long long)(memory.free_bytes >> 20),
                    (unsigned long long)(memory.total_bytes >> 20),
                    (unsigned long long)(memory.flexible_bytes >> 20));
                last = used;
            }
            if (memory.flexible_bytes != 0 && memory.flexible_bytes < (96u << 20)) {
                say("[memory] guard: only %llu MiB of flexible memory left, ending the title",
                    (unsigned long long)(memory.flexible_bytes >> 20));
                _exit(71);
            }
            if (memory.free_bytes < floor) {
                say("[memory] guard: only %llu MiB of direct memory left, ending the title",
                    (unsigned long long)(memory.free_bytes >> 20));
                _exit(70);
            }
        }
        sleep(2);
    }
    return NULL;
}

void gta_settings_load(void) __attribute__((weak));

/* The console's defaults, each left alone when env.txt sets it: the GPU
 * backend in a full-screen window, paced vblanks, sound, the pads, and the
 * PS5 choices (60 fps, 16:9). */
static const char *const s_defaults[][2] = {
    { "RECOMP_PB_EXEC",      "1" },
    { "RECOMP_PB_BACKEND",   "vulkan" },
    { "RECOMP_FB_WINDOW",    "1" },
    { "RECOMP_FULLSCREEN",   "1" },
    { "RECOMP_VBLANK",       "paced" },
    { "RECOMP_AC97_READY",   "1" },
    { "RECOMP_USB",          "1" },
    { "RECOMP_RENDER_SCALE", "3" },
    { "GTASA_FPS",           "60" },
    { "GTASA_ASPECT",        "16:9" },
};

__attribute__((constructor)) static void ps5_startup(void)
{
    platform_init(PS5_TITLE_NAME);
    /* IEEE floating point, as on a PC and the Xbox: a process here starts with
     * denormals flushed (MXCSR 0x9fe0), and threads inherit their creator's */
    ps5_fp_ieee();
    atexit(leave);
    mkdir(TITLE_DIR "/userdata", 0777);
    mkdir(TITLE_DIR "/cache", 0777);
    set("HOME", TITLE_DIR "/userdata", 1);
    set("XDG_DATA_HOME", TITLE_DIR "/userdata", 1);
    set("XDG_CONFIG_HOME", TITLE_DIR "/userdata", 1);
    set("XDG_CACHE_HOME", TITLE_DIR "/cache", 1);

    FILE *file = fopen(TITLE_DIR "/env.txt", "r");
    if (file) {
        char line[512];
        while (fgets(line, sizeof line, file)) {
            line[strcspn(line, "\r\n")] = 0;
            char *equals = strchr(line, '=');
            if (line[0] == '#' || !equals || equals == line)
                continue;
            *equals = 0;
            set(line, equals + 1, 1);
            say("env.txt: %s=%s", line, equals + 1);
        }
        fclose(file);
    }
    /* The player's settings (the overlay's file, src/gta_settings.c): under
     * env.txt, over the defaults. */
    set("GTASA_SETTINGS_FILE", TITLE_DIR "/userdata/settings.toml", 0);
    set("GTASA_ASSETS_DIR", TITLE_DIR "/assets", 0);
    set("GTASA_MODS_DIR", TITLE_DIR "/mods", 0);
    mkdir(TITLE_DIR "/mods", 0777);
    if (gta_settings_load)
        gta_settings_load();
    for (size_t i = 0; i < sizeof s_defaults / sizeof s_defaults[0]; i++)
        set(s_defaults[i][0], s_defaults[i][1], 0);

    pthread_t guard;
    if (pthread_create(&guard, NULL, memory_guard, NULL) == 0)
        pthread_detach(guard);
}
