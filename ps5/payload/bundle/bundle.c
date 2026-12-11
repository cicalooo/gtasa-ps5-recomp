/*
 * GTA San Andreas (Xbox recomp) for the PlayStation 5 - the whole port in one
 * payload (gtasa-ps5.elf).
 *
 * Sent to the console's payload loader (etaHEN, elfldr or any other, port
 * 9021), it:
 *
 *  1. writes the title folder it carries (made by ps5/tools/make_bundle.py) to
 *     /data/homebrew/PPSA99540, or over the title wherever it already is; only
 *     when this version is not there yet, and never touching the game, saves,
 *     settings or mods;
 *  2. installs the game when it is not installed yet, at the drive's full
 *     speed: from the player's disc files or disc image in /data/gtasa/, the
 *     title's dump/, or a gtasa/ folder on a USB or extended drive (files on
 *     /data are moved; on a USB drive they are copied and left there);
 *  3. waits for a homebrew launcher to put the title on the home screen (any
 *     that scans /data/homebrew; ShadowMountPlus is asked to scan at once
 *     through its API, when it answers);
 *  4. starts the title.
 *
 * Progress shows as notifications; the log is .installer/bundle.log in the
 * title folder. Nothing is done while the title runs.
 *
 * On the host (the test, ps5/tests/bundle_test.sh): GTASA_BUNDLE_ROOTS (':'
 * separated) stands for the homebrew folders, GTASA_BUNDLE_SOURCES for the
 * game's folders outside the title, GTASA_BUNDLE_APPDB for /user/app (a title
 * is on the home screen when APPDB/PPSA99540/sce_sys/param.json is there),
 * GTASA_BUNDLE_SCAN_PORT for ShadowMountPlus's (0: not asked),
 * GTASA_BUNDLE_WAIT_S for the wait for the home screen.
 *
 * Own code. ShadowMountPlus's scan request (POST /api/v1/scan) is from its
 * API documentation.
 *
 * SPDX-License-Identifier: MIT
 */
#include "inflate.h"
#include "install.h"
#include "launch.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#if defined(__PROSPERO__)
#include <sys/param.h>
#include <sys/mount.h>
#endif

#ifdef BUNDLE_TITLE_ID                 /* (another, for a test on a console) */
#define TITLE_ID   BUNDLE_TITLE_ID
#else
#define TITLE_ID   "PPSA99540"
#endif
#define GAME_NAME  "Grand Theft Auto - San Andreas"
#define PATH_MAX_  1024
#define MAGIC      "GTSABND1"
#define SMP_PORT   10101

enum { KIND_FILE = 1, KIND_SLICE = 2, KIND_FOLDER = 3 };

extern const uint8_t bundle_data[];
extern const uint8_t bundle_data_end[];

static char g_title[PATH_MAX_];
static char g_version[64];
static char g_id[65];
static FILE *g_log;

/* ── Log and notifications ───────────────────────────────────────────── */

static void log_line(const char *format, ...) __attribute__((format(printf, 1, 2)));
static void log_line(const char *format, ...)
{
    char line[1024];
    time_t now = time(NULL);
    struct tm tm;
    va_list arguments;

    va_start(arguments, format);
    vsnprintf(line, sizeof line, format, arguments);
    va_end(arguments);
    localtime_r(&now, &tm);
    printf("[gtasa-ps5] %s\n", line);
    fflush(stdout);
    if (g_log) {
        fprintf(g_log, "%04d-%02d-%02d %02d:%02d:%02d %s\n", tm.tm_year + 1900, tm.tm_mon + 1,
                tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec, line);
        fflush(g_log);
    }
}

#if defined(__PROSPERO__)
int sceKernelSendNotificationRequest(int device, void *request, size_t size, int blocking);
#endif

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
    log_line("[notify] %s", request.message);
#if defined(__PROSPERO__)
    sceKernelSendNotificationRequest(0, &request, sizeof request, 0);
#endif
}

static int env_int(const char *name, int fallback)
{
    const char *v = getenv(name);
    return v && *v ? atoi(v) : fallback;
}

/* ── Files ───────────────────────────────────────────────────────────── */

static int write_all(int fd, const void *data, size_t n)
{
    const uint8_t *p = data;
    while (n) {
        ssize_t w = write(fd, p, n);
        if (w < 0 && errno == EINTR)
            continue;
        if (w <= 0)
            return -1;
        p += w;
        n -= (size_t)w;
    }
    return 0;
}

static int is_file(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static int make_dirs(const char *path)
{
    char copy[PATH_MAX_ * 2];
    size_t n = (size_t)snprintf(copy, sizeof copy, "%s", path);

    if (n >= sizeof copy)
        return -1;
    for (char *p = copy + 1; *p; p++) {
        if (*p != '/')
            continue;
        *p = 0;
        if (mkdir(copy, 0777) != 0 && errno != EEXIST)
            return -1;
        *p = '/';
    }
    return mkdir(copy, 0777) != 0 && errno != EEXIST ? -1 : 0;
}

/* ── The archive ─────────────────────────────────────────────────────── */

typedef struct {
    int kind;
    char path[PATH_MAX_];
    uint32_t mode, crc;
    uint64_t size;
    const uint8_t *packed;          /* KIND_FILE */
    uint64_t packed_len;
    uint32_t source;                /* KIND_SLICE: the earlier entry, and where in it */
    uint64_t offset;
} entry;

typedef struct {
    const uint8_t *p, *end;
    uint32_t count;
    entry *entries;
} archive;

static uint64_t rd(const uint8_t *p, int n)
{
    uint64_t v = 0;
    for (int i = n - 1; i >= 0; i--)
        v = v << 8 | p[i];
    return v;
}

/* Reads the header and every entry; -1 when anything is out of bounds. */
static int archive_open(archive *a)
{
    const uint8_t *p = bundle_data, *end = bundle_data_end;
    static const char hex[] = "0123456789abcdef";

    memset(a, 0, sizeof *a);
    if (end - p < 14 || memcmp(p, MAGIC, 8) != 0)
        return -1;
    a->count = (uint32_t)rd(p + 8, 4);
    size_t vlen = (size_t)rd(p + 12, 2);
    p += 14;
    if ((size_t)(end - p) < vlen + 32 || vlen >= sizeof g_version || a->count > 100000)
        return -1;
    memcpy(g_version, p, vlen);
    g_version[vlen] = 0;
    p += vlen;
    for (int i = 0; i < 32; i++) {
        g_id[2 * i] = hex[p[i] >> 4];
        g_id[2 * i + 1] = hex[p[i] & 15];
    }
    g_id[64] = 0;
    p += 32;
    if (!(a->entries = calloc(a->count ? a->count : 1, sizeof *a->entries)))
        return -1;
    for (uint32_t i = 0; i < a->count; i++) {
        entry *e = &a->entries[i];
        if (end - p < 3)
            return -1;
        e->kind = p[0];
        size_t plen = (size_t)rd(p + 1, 2);
        p += 3;
        if ((size_t)(end - p) < plen + 16 || plen == 0 || plen >= sizeof e->path)
            return -1;
        memcpy(e->path, p, plen);
        e->path[plen] = 0;
        p += plen;
        e->mode = (uint32_t)rd(p, 4);
        e->size = rd(p + 4, 8);
        e->crc = (uint32_t)rd(p + 12, 4);
        p += 16;
        /* a relative path that stays inside the title folder */
        if (e->path[0] == '/' || strstr(e->path, "..") || strchr(e->path, '\\'))
            return -1;
        if (e->kind == KIND_FILE) {
            if (end - p < 8)
                return -1;
            e->packed_len = rd(p, 8);
            p += 8;
            if ((uint64_t)(end - p) < e->packed_len)
                return -1;
            e->packed = p;
            p += e->packed_len;
        } else if (e->kind == KIND_SLICE) {
            if (end - p < 12)
                return -1;
            e->source = (uint32_t)rd(p, 4);
            e->offset = rd(p + 4, 8);
            p += 12;
            if (e->source >= i || a->entries[e->source].kind == KIND_FOLDER
                    || e->offset > a->entries[e->source].size
                    || e->size > a->entries[e->source].size - e->offset)
                return -1;
        } else if (e->kind != KIND_FOLDER) {
            return -1;
        }
    }
    return p == end ? 0 : -1;
}

/* ── 1. The title folder ─────────────────────────────────────────────── */

static int has_title(const char *dir)
{
    char path[PATH_MAX_ + 64];
    snprintf(path, sizeof path, "%s/sce_sys/param.json", dir);
    return is_file(path);
}

/* Where the title is (its folder holds sce_sys/param.json), or where it goes. */
static void find_title(void)
{
    static const char *const roots[] = {
        "/data/homebrew", "/mnt/usb0/homebrew", "/mnt/usb1/homebrew", "/mnt/usb2/homebrew",
        "/mnt/usb3/homebrew", "/mnt/ext0/homebrew", "/mnt/ext1/homebrew",
    };
    const char *list = getenv("GTASA_BUNDLE_ROOTS");
    char candidate[PATH_MAX_];

    if (list) {
        char copy[4096], first[PATH_MAX_] = "";
        snprintf(copy, sizeof copy, "%s", list);
        for (char *save = NULL, *t = strtok_r(copy, ":", &save); t; t = strtok_r(NULL, ":", &save)) {
            snprintf(candidate, sizeof candidate, "%s/" TITLE_ID, t);
            if (!first[0])
                snprintf(first, sizeof first, "%s", candidate);
            if (has_title(candidate)) {
                snprintf(g_title, sizeof g_title, "%s", candidate);
                return;
            }
        }
        snprintf(g_title, sizeof g_title, "%s", first);
        return;
    }
#if defined(__PROSPERO__)
    {   /* a launcher's mount of the folder names it, wherever it is */
        int n = getfsstat(NULL, 0, MNT_NOWAIT);
        struct statfs *mounts = n > 0 ? calloc((size_t)n, sizeof *mounts) : NULL;
        if (mounts && (n = getfsstat(mounts, (long)((size_t)n * sizeof *mounts), MNT_NOWAIT)) > 0) {
            for (int i = 0; i < n; i++) {
                const char *from = mounts[i].f_mntfromname;
                size_t len = strlen(from), id = strlen(TITLE_ID);
                if (len > id && from[len - id - 1] == '/' && strcmp(from + len - id, TITLE_ID) == 0
                        && has_title(from)) {
                    snprintf(g_title, sizeof g_title, "%s", from);
                    free(mounts);
                    return;
                }
            }
        }
        free(mounts);
    }
#endif
    for (size_t i = 0; i < sizeof roots / sizeof roots[0]; i++) {
        snprintf(candidate, sizeof candidate, "%s/" TITLE_ID, roots[i]);
        if (has_title(candidate)) {
            snprintf(g_title, sizeof g_title, "%s", candidate);
            return;
        }
    }
    snprintf(g_title, sizeof g_title, "%s/" TITLE_ID, roots[0]);
}

/* 1 when this version is in place: its id, and every file at its size. */
static int title_current(const archive *a)
{
    char path[PATH_MAX_ * 2], id[80] = "";
    FILE *f;
    struct stat st;

    snprintf(path, sizeof path, "%s/.installer/bundle-id", g_title);
    if (!(f = fopen(path, "r")))
        return 0;
    if (!fgets(id, sizeof id, f))
        id[0] = 0;
    fclose(f);
    id[strcspn(id, "\r\n")] = 0;
    if (strcmp(id, g_id) != 0)
        return 0;
    for (uint32_t i = 0; i < a->count; i++) {
        const entry *e = &a->entries[i];
        snprintf(path, sizeof path, "%s/%s", g_title, e->path);
        if (stat(path, &st) != 0)
            return 0;
        if (e->kind != KIND_FOLDER && (!S_ISREG(st.st_mode) || (uint64_t)st.st_size != e->size))
            return 0;
    }
    return 1;
}

typedef struct {
    int fd;
    uint32_t crc;
    uint64_t written;
} sink;

static int sink_write(void *ctx, const uint8_t *data, size_t n)
{
    sink *s = ctx;
    s->crc = inflate_crc32(s->crc, data, n);
    s->written += n;
    return write_all(s->fd, data, n);
}

/* One file, written beside and renamed over. */
static int write_entry(const archive *a, const entry *e)
{
    char path[PATH_MAX_ * 2], part[PATH_MAX_ * 2 + 8], *slash;
    sink s = { -1, 0, 0 };
    int ok = 0;

    snprintf(path, sizeof path, "%s/%s", g_title, e->path);
    if (e->kind == KIND_FOLDER)
        return make_dirs(path);
    if ((slash = strrchr(path, '/')) != NULL) {
        *slash = 0;
        if (make_dirs(path) != 0)
            return -1;
        *slash = '/';
    }
    snprintf(part, sizeof part, "%s.part", path);
    if ((s.fd = open(part, O_WRONLY | O_CREAT | O_TRUNC, 0666)) < 0)
        return -1;
    if (e->kind == KIND_FILE) {
        ok = inflate_raw(e->packed, (size_t)e->packed_len, sink_write, &s, NULL) == 0;
    } else {
        char from[PATH_MAX_ * 2];
        uint8_t *buf = malloc(1u << 20);
        int in = -1;
        snprintf(from, sizeof from, "%s/%s", g_title, a->entries[e->source].path);
        ok = buf && (in = open(from, O_RDONLY)) >= 0;
        if (ok) {
            uint64_t at = e->offset, left = e->size;
            while (ok && left) {
                size_t want = left < (1u << 20) ? (size_t)left : (1u << 20);
                ssize_t got = pread(in, buf, want, (off_t)at);
                ok = got > 0 && sink_write(&s, buf, (size_t)got) == 0;
                if (ok) {
                    at += (uint64_t)got;
                    left -= (uint64_t)got;
                }
            }
            close(in);
        }
        free(buf);
    }
    ok = ok && s.written == e->size && s.crc == e->crc;
    ok = fchmod(s.fd, e->mode & 0777) == 0 && ok;
    ok = close(s.fd) == 0 && ok;
    if (ok && rename(part, path) != 0)
        ok = 0;
    if (!ok) {
        log_line("%s: %s", e->path, errno ? strerror(errno) : "damaged in the payload");
        unlink(part);
        return -1;
    }
    return 0;
}

static int write_title(const archive *a)
{
    char path[PATH_MAX_ * 2];
    FILE *f;
    uint64_t bytes = 0;

    for (uint32_t i = 0; i < a->count; i++) {
        errno = 0;
        if (write_entry(a, &a->entries[i]) != 0) {
            notify("San Andreas: could not write %s/%s.", g_title, a->entries[i].path);
            return -1;
        }
        bytes += a->entries[i].size;
    }
    snprintf(path, sizeof path, "%s/.installer/bundle-id", g_title);
    if (!(f = fopen(path, "w")) || fprintf(f, "%s\n", g_id) < 0 || fclose(f) != 0) {
        notify("San Andreas: could not write %s.", path);
        return -1;
    }
    log_line("title %s written: %u entries, %llu bytes", g_version, a->count,
             (unsigned long long)bytes);
    return 0;
}

/* ── 2. The game ─────────────────────────────────────────────────────── */

/* 0 installed (or already), 1 nothing found, -1 failed (told). */
static int install_the_game(void)
{
    static const char *const outside[] = {
        "/data/gtasa",
        "/mnt/usb0/gtasa", "/mnt/usb1/gtasa", "/mnt/usb2/gtasa", "/mnt/usb3/gtasa",
        "/mnt/usb4/gtasa", "/mnt/usb5/gtasa", "/mnt/usb6/gtasa", "/mnt/usb7/gtasa",
        "/mnt/ext0/gtasa", "/mnt/ext1/gtasa",
    };
    char sources[16][PATH_MAX_ + 16];
    char game[PATH_MAX_ + 64], image[PATH_MAX_ * 2];
    const char *list = getenv("GTASA_BUNDLE_SOURCES");
    int count = 0;

    snprintf(game, sizeof game, "%s/" GAME_NAME, g_title);
    if (list) {
        char copy[4096];
        snprintf(copy, sizeof copy, "%s", list);
        for (char *save = NULL, *t = strtok_r(copy, ":", &save); t && count < 15;
                t = strtok_r(NULL, ":", &save))
            snprintf(sources[count++], sizeof sources[0], "%s", t);
    } else {
        snprintf(sources[count++], sizeof sources[0], "%s", outside[0]);
    }
    snprintf(sources[count++], sizeof sources[0], "%s/dump", g_title);
    if (!list)
        for (size_t i = 1; i < sizeof outside / sizeof outside[0] && count < 16; i++)
            snprintf(sources[count++], sizeof sources[0], "%s", outside[i]);

    for (int i = 0; i < count; i++) {
        switch (install_prepare(game, sources[i], notify, image, sizeof image)) {
        case INSTALL_READY:
            log_line("game in place (looked in %s)", sources[i]);
            return 0;
        case INSTALL_NOTHING:
            continue;
        case INSTALL_IMAGE:
            log_line("unpacking %s", image);
            return install_image(image, game, notify, NULL) == 0 ? 0 : -1;
        case INSTALL_FILES:     /* on another drive: copied; moved off /data, kept on a USB drive */
            log_line("copying %s", image);
            return install_copy_folder(image, game, notify, strncmp(image, "/mnt/", 5) != 0) == 0
                   ? 0 : -1;
        default:
            return -1;
        }
    }
    return 1;
}

/* ── 3. The home screen ──────────────────────────────────────────────── */

static int on_home_screen(void)
{
    const char *appdb = getenv("GTASA_BUNDLE_APPDB");
    char path[PATH_MAX_ + 64];
    snprintf(path, sizeof path, "%s/" TITLE_ID "/sce_sys/param.json", appdb ? appdb : "/user/app");
    return is_file(path);
}

/* Asks ShadowMountPlus (when it answers on 127.0.0.1) for a scan of its
 * folders now, not at its next round. 1 when it took the request. */
static int ask_shadowmount(void)
{
    static const char body[] = "{\"reset_attempts\":false}";
    const int port = env_int("GTASA_BUNDLE_SCAN_PORT", SMP_PORT);
    struct sockaddr_in to;
    struct timeval wait = { 3, 0 };
    char request[512], reply[256];
    int fd, n;

    if (port <= 0 || (fd = socket(AF_INET, SOCK_STREAM, 0)) < 0)
        return 0;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &wait, sizeof wait);
    memset(&to, 0, sizeof to);
    to.sin_family = AF_INET;
    to.sin_port = htons((uint16_t)port);
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(fd, (struct sockaddr *)&to, sizeof to) != 0) {
        close(fd);
        return 0;
    }
    n = snprintf(request, sizeof request,
                 "POST /api/v1/scan HTTP/1.1\r\nHost: 127.0.0.1:%d\r\n"
                 "Content-Type: application/json\r\nContent-Length: %zu\r\n"
                 "Connection: close\r\n\r\n%s", port, sizeof body - 1, body);
    if (write_all(fd, request, (size_t)n) != 0 || (n = (int)recv(fd, reply, sizeof reply - 1, 0)) <= 0) {
        close(fd);
        return 0;
    }
    close(fd);
    reply[n] = 0;
    reply[strcspn(reply, "\r\n")] = 0;
    log_line("ShadowMountPlus: %s", reply);
    return strncmp(reply, "HTTP/1.", 7) == 0 && strncmp(reply + 8, " 2", 2) == 0;
}

/* 0 once the title is on the home screen. */
static int put_on_home_screen(void)
{
    const int wait_s = env_int("GTASA_BUNDLE_WAIT_S", 90);

    if (on_home_screen())
        return 0;
    notify("San Andreas: waiting for your homebrew launcher to add it to the home screen.");
    for (int s = 0; s < wait_s; s++) {
        if (s % 15 == 0 && ask_shadowmount())
            log_line("asked ShadowMountPlus to scan");
        if (on_home_screen()) {
            log_line("on the home screen after %d s", s);
            sleep(2);       /* (the launcher finishes its own steps) */
            return 0;
        }
        sleep(1);
    }
    notify("San Andreas is in %s, but no homebrew launcher added it to the home screen. "
           "Add that folder with yours (ShadowMountPlus scans /data/homebrew), "
           "then start it from the home screen.", g_title);
    return -1;
}

/* ── main ────────────────────────────────────────────────────────────── */

int main(void)
{
    char path[PATH_MAX_ + 64];
    archive a;
    int lock, game;

    if (archive_open(&a) != 0) {
        notify("San Andreas: this payload is damaged. Download it again.");
        return 1;
    }
    find_title();
    snprintf(path, sizeof path, "%s/.installer", g_title);
    if (make_dirs(path) != 0) {
        notify("San Andreas: cannot create %s (%s).", path, strerror(errno));
        return 1;
    }
    snprintf(path, sizeof path, "%s/.installer/bundle.lock", g_title);
    if ((lock = open(path, O_RDWR | O_CREAT, 0666)) < 0 || flock(lock, LOCK_EX | LOCK_NB) != 0) {
        notify("San Andreas: the payload is already running.");
        return 1;
    }
    snprintf(path, sizeof path, "%s/.installer/bundle.log", g_title);
    g_log = fopen(path, "w");
    log_line("San Andreas %s (bundle %.12s), title folder %s", g_version, g_id, g_title);

    if (launch_title_running(TITLE_ID)) {
        notify("San Andreas is running. Close it, then send the payload again.");
        return 1;
    }
    if (title_current(&a)) {
        log_line("title %s already in place", g_version);
    } else {
        notify("San Andreas %s: installing the title in %s.", g_version, g_title);
        if (write_title(&a) != 0)
            return 1;
    }
    game = install_the_game();
    if (game < 0)
        return 1;
    if (game > 0) {
        notify("San Andreas: no game found.\nPut your own USA Xbox disc's files "
               "(default.xbe, data/, models/, ...) or its image (.iso) in /data/gtasa/ "
               "(or a gtasa folder on a USB drive), then send this payload again.");
#if defined(BUNDLE_TEST_START_WITHOUT_GAME)  /* (a console test of the home screen and start) */
        if (put_on_home_screen() == 0)
            launch_title(TITLE_ID, g_title, log_line);
#else
        put_on_home_screen();
#endif
        return 0;
    }
    if (put_on_home_screen() != 0)
        return 0;
    if (launch_title(TITLE_ID, g_title, log_line) != 0)
        notify("San Andreas is installed. Start it from the home screen.");
    log_line("done");
    return 0;
}
