/*
 * GTA San Andreas (Xbox recomp) for the PlayStation 5 - the installer payload.
 *
 * The title sends this ELF to the console's payload loader on 127.0.0.1:9021
 * (etaHEN, elfldr or any other) when the game is to be unpacked from a disc
 * image. It runs as a process of its own, so the unpack writes at the drive's
 * full speed (an app's own writes slow to a few MB/s after the first
 * gigabyte), it carries on if the title is closed, and once the game is in
 * place it starts the title again: the first start after a long unpack in the
 * title came up with a pad it never heard from.
 *
 * The title leaves a job in its folder, which it sees as /app0 and this finds
 * where it really is (/data/homebrew/PPSA99540, a drive under /mnt):
 *
 *   .installer/job.txt      token=<number>  image=<path in the title folder>
 *                           game=<the game folder's name>  relaunch=<title id or empty>
 *
 * This takes the job by renaming job.txt to job.taken (the title takes back a
 * job nobody took by deleting job.txt, so only one of them has it), one
 * installer at a time (a lock on .installer/running), unpacks the image with
 * the title's own code (ps5/src/install.c) and writes .installer/status.txt
 * twice a second (written beside and renamed over, so the title never reads
 * half of it):
 *
 *   token=  state=starting|unpacking|done|failed|stopped  bytes=<done>/<total>
 *   files=<done>/<total>  file=<the file being written>  message=<why it failed>
 *   updated=<seconds since the epoch>
 *
 * A file called .installer/cancel stops it, as does job.taken going away; what
 * it wrote is removed. Once the game is in place it waits for the title to
 * write .installer/relaunch and close (the title does both once it has shown
 * the install finished), then starts it. A title closed earlier is not
 * started. The log is .installer/installer.log.
 *
 * Own code. The launch calls and their parameter block are the console's
 * (libSceSystemService, libSceUserService), as payloads that start titles
 * use them.
 *
 * SPDX-License-Identifier: MIT
 */
#include "install.h"

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#if defined(__PROSPERO__)
#include <sys/param.h>
#include <sys/mount.h>
#endif

#define TITLE_ID   "PPSA99540"
#define JOB_DIR    ".installer"
#define PATH_MAX_  1024

static char g_title[PATH_MAX_];        /* the title's folder, as this process sees it */
static char g_message[512];            /* the last thing install.c told */
static FILE *g_log;

/* ── Log ─────────────────────────────────────────────────────────────── */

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
    printf("[gtasa-installer] %s\n", line);
    fflush(stdout);
    if (g_log) {
        fprintf(g_log, "%04d-%02d-%02d %02d:%02d:%02d %s\n", tm.tm_year + 1900, tm.tm_mon + 1,
                tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec, line);
        fflush(g_log);
    }
}

/* install.c's messages: logged, and the last one goes to the status file. */
static void notify(const char *format, ...)
{
    va_list arguments;

    va_start(arguments, format);
    vsnprintf(g_message, sizeof g_message, format, arguments);
    va_end(arguments);
    log_line("%s", g_message);
}

/* ── Paths ───────────────────────────────────────────────────────────── */

static void job_path(char *out, size_t n, const char *name)
{
    snprintf(out, n, "%s/" JOB_DIR "/%s", g_title, name);
}

static int has_job(const char *title)
{
    char path[PATH_MAX_ + 64];
    snprintf(path, sizeof path, "%s/" JOB_DIR "/job.txt", title);
    return access(path, F_OK) == 0;
}

/* The title's folder: where a job waits. The title's /app0 is a mount of it,
 * so the mounts name it wherever it is; the usual places are tried too.
 * GTASA_INSTALLER_ROOTS (':' separated) replaces them, for the host test. */
static int find_title(void)
{
    static const char *const roots[] = {
        "/data/homebrew", "/mnt/usb0/homebrew", "/mnt/usb1/homebrew", "/mnt/usb2/homebrew",
        "/mnt/usb3/homebrew", "/mnt/ext0/homebrew", "/mnt/ext1/homebrew",
    };
    const char *list = getenv("GTASA_INSTALLER_ROOTS");
    char candidate[PATH_MAX_];

    if (list) {
        char copy[4096];
        snprintf(copy, sizeof copy, "%s", list);
        for (char *save = NULL, *t = strtok_r(copy, ":", &save); t; t = strtok_r(NULL, ":", &save)) {
            snprintf(candidate, sizeof candidate, "%s/" TITLE_ID, t);
            if (has_job(candidate)) {
                snprintf(g_title, sizeof g_title, "%s", candidate);
                return 0;
            }
        }
        return -1;
    }
#if defined(__PROSPERO__)
    {
        int n = getfsstat(NULL, 0, MNT_NOWAIT);
        struct statfs *mounts = n > 0 ? calloc((size_t)n, sizeof *mounts) : NULL;
        if (mounts && (n = getfsstat(mounts, (long)((size_t)n * sizeof *mounts), MNT_NOWAIT)) > 0) {
            for (int i = 0; i < n; i++) {
                const char *from = mounts[i].f_mntfromname;
                size_t len = strlen(from), id = strlen(TITLE_ID);
                if (len > id && from[len - id - 1] == '/' && strcmp(from + len - id, TITLE_ID) == 0
                        && has_job(from)) {
                    snprintf(g_title, sizeof g_title, "%s", from);
                    free(mounts);
                    return 0;
                }
            }
        }
        free(mounts);
    }
#endif
    for (size_t i = 0; i < sizeof roots / sizeof roots[0]; i++) {
        snprintf(candidate, sizeof candidate, "%s/" TITLE_ID, roots[i]);
        if (has_job(candidate)) {
            snprintf(g_title, sizeof g_title, "%s", candidate);
            return 0;
        }
    }
    return -1;
}

/* ── The job ─────────────────────────────────────────────────────────── */

typedef struct {
    char token[32];
    char image[PATH_MAX_];     /* in the title's folder */
    char game[256];
    char relaunch[16];
} job;

static int read_job(const char *path, job *j)
{
    FILE *f = fopen(path, "r");
    char line[PATH_MAX_ + 32];

    memset(j, 0, sizeof *j);
    if (!f)
        return -1;
    while (fgets(line, sizeof line, f)) {
        char *eq = strchr(line, '=');
        line[strcspn(line, "\r\n")] = 0;
        if (!eq)
            continue;
        *eq++ = 0;
        if (!strcmp(line, "token"))
            snprintf(j->token, sizeof j->token, "%s", eq);
        else if (!strcmp(line, "image"))
            snprintf(j->image, sizeof j->image, "%s", eq);
        else if (!strcmp(line, "game"))
            snprintf(j->game, sizeof j->game, "%s", eq);
        else if (!strcmp(line, "relaunch"))
            snprintf(j->relaunch, sizeof j->relaunch, "%s", eq);
    }
    fclose(f);
    /* paths stay inside the title's folder */
    if (!j->token[0] || !j->image[0] || !j->game[0] || j->image[0] == '/' || j->game[0] == '/'
            || strstr(j->image, "..") || strstr(j->game, "..") || strchr(j->game, '/'))
        return -1;
    return 0;
}

/* ── Status ──────────────────────────────────────────────────────────── */

typedef struct {
    const job *j;
    const char *state;
    uint64_t bytes_done, bytes_total, files_done, files_total;
    char file[PATH_MAX_];
    double last_write, last_check;
} status;

static double now_s(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static void write_status(status *s)
{
    char tmp[PATH_MAX_ + 64], fin[PATH_MAX_ + 64];
    FILE *f;

    job_path(tmp, sizeof tmp, "status.tmp");
    job_path(fin, sizeof fin, "status.txt");
    if (!(f = fopen(tmp, "w")))
        return;
    fprintf(f, "token=%s\nstate=%s\nbytes=%llu/%llu\nfiles=%llu/%llu\nfile=%s\nmessage=%s\nupdated=%lld\n",
            s->j->token, s->state, (unsigned long long)s->bytes_done,
            (unsigned long long)s->bytes_total, (unsigned long long)s->files_done,
            (unsigned long long)s->files_total, s->file, g_message, (long long)time(NULL));
    if (fclose(f) == 0)
        rename(tmp, fin);
    s->last_write = now_s();
}

static void on_update(void *ctx, uint64_t bytes_done, uint64_t bytes_total,
                      uint64_t files_done, uint64_t files_total, const char *current)
{
    status *s = ctx;
    int first = strcmp(s->state, "unpacking") != 0;

#if !defined(__PROSPERO__)
    {   /* the host test's slow drive: GTASA_INSTALLER_SLOW_MS a call */
        const char *slow = getenv("GTASA_INSTALLER_SLOW_MS");
        if (slow)
            usleep((useconds_t)atoi(slow) * 1000);
    }
#endif
    s->state = "unpacking";
    s->bytes_done = bytes_done;
    s->bytes_total = bytes_total;
    s->files_done = files_done;
    s->files_total = files_total;
    snprintf(s->file, sizeof s->file, "%s", current);
    if (first || now_s() - s->last_write >= 0.5)
        write_status(s);
}

/* Stop when the title asks (cancel) or has taken the job away. */
static int on_stop(void *ctx)
{
    status *s = ctx;
    char path[PATH_MAX_ + 64];
    job again;

    if (now_s() - s->last_check < 0.5)
        return 0;
    s->last_check = now_s();
    job_path(path, sizeof path, "cancel");
    if (access(path, F_OK) == 0) {
        log_line("the title asked to stop");
        return 1;
    }
    job_path(path, sizeof path, "job.taken");
    if (read_job(path, &again) != 0 || strcmp(again.token, s->j->token) != 0) {
        log_line("the job was taken away");
        return 1;
    }
    return 0;
}

/* ── Starting the title again ────────────────────────────────────────── */

#if defined(__PROSPERO__)
typedef struct {
    uint32_t size;
    int32_t user_id;
    uint32_t app_opt;
    uint64_t crash_report;
    uint64_t check_flag;
} launch_param;

typedef struct {
    int32_t user_id[4];
} login_users;

uint32_t sceLncUtilGetAppIdOfRunningBigApp(void);
int sceLncUtilGetAppTitleId(uint32_t app_id, char *title_id);
int sceLncUtilLaunchApp(const char *title_id, const char *argv[], launch_param *param);
int sceSystemServiceLaunchApp(const char *title_id, const char *argv[], launch_param *param);
int sceUserServiceInitialize(void *param);
int sceUserServiceGetForegroundUser(int32_t *user_id);
int sceUserServiceGetLoginUserIdList(login_users *list);

/* 1 when the console's running app is the title. */
static int title_running(const char *title)
{
    char running[32] = { 0 };
    uint32_t app = sceLncUtilGetAppIdOfRunningBigApp();

    if (app == 0 || app == 0xFFFFFFFFu || sceLncUtilGetAppTitleId(app, running) != 0)
        return 0;
    return strncmp(running, title, 9) == 0;
}

static int launch(const char *title)
{
    int32_t foreground = -1, login = -1;
    login_users users;

    sceUserServiceInitialize(NULL);
    if (sceUserServiceGetForegroundUser(&foreground) != 0)
        foreground = -1;
    memset(&users, 0, sizeof users);
    if (sceUserServiceGetLoginUserIdList(&users) == 0)
        for (int i = 0; i < 4 && login < 0; i++)
            if (users.user_id[i] >= 0)
                login = users.user_id[i];

    /* Which call and user a console accepts varies with what runs it: try
     * each, and ask the console whether the title came up before the next. */
    struct {
        const char *name;
        int (*call)(const char *, const char *[], launch_param *);
        int32_t user;
    } tries[] = {
        { "sceLncUtilLaunchApp, foreground user", sceLncUtilLaunchApp, foreground },
        { "sceLncUtilLaunchApp, login user", sceLncUtilLaunchApp, login },
        { "sceSystemServiceLaunchApp, login user", sceSystemServiceLaunchApp, login },
    };
    for (size_t i = 0; i < sizeof tries / sizeof tries[0]; i++) {
        launch_param p;
        if (tries[i].user < 0)
            continue;
        memset(&p, 0, sizeof p);
        p.size = sizeof p;
        p.user_id = tries[i].user;
        uint32_t r = (uint32_t)tries[i].call(title, NULL, &p);
        log_line("start %s: %s %d -> 0x%08x", title, tries[i].name, tries[i].user, r);
        for (int wait = 0; wait < 40; wait++) {
            if (title_running(title))
                return 0;
            usleep(250000);
        }
    }
    return -1;
}
#else
static int title_running(const char *title)
{
    (void)title;
    return 0;
}

static int launch(const char *title)
{
    char path[PATH_MAX_ + 64];
    FILE *f;
    job_path(path, sizeof path, "launched");     /* the host test's stand-in */
    if ((f = fopen(path, "w")) != NULL) {
        fprintf(f, "%s\n", title);
        fclose(f);
    }
    log_line("start %s (host: written to %s)", title, path);
    return 0;
}
#endif

/* After the install: start the title once it has closed, when it asked. */
static void relaunch(const char *title)
{
    char path[PATH_MAX_ + 64];
    int asked = 0;

    job_path(path, sizeof path, "relaunch");
    for (int wait = 0; wait < 120 && !asked; wait++) {     /* 60 s */
        asked = access(path, F_OK) == 0;
        if (!asked)
            usleep(500000);
    }
    if (!asked) {
        log_line("the title did not ask to be started again (closed before the end?)");
        return;
    }
    unlink(path);
    for (int wait = 0; wait < 120 && title_running(title); wait++)
        usleep(250000);
    if (title_running(title)) {
        log_line("the title is still open after 30 s: not started again");
        return;
    }
    sleep(1);
    if (launch(title) != 0)
        log_line("could not start %s: start it from the home screen", title);
}

/* ── main ────────────────────────────────────────────────────────────── */

int main(void)
{
    char path[PATH_MAX_ + 64], taken[PATH_MAX_ + 64], image[2 * PATH_MAX_], game[PATH_MAX_ + 256];
    install_progress progress;
    status s;
    job j;
    int lock, result;

    if (find_title() != 0) {
        printf("[gtasa-installer] no job found: the title sends this payload itself\n");
        return 1;
    }
    job_path(path, sizeof path, "installer.log");
    g_log = fopen(path, "a");
    log_line("title folder %s", g_title);

    job_path(path, sizeof path, "running");
    if ((lock = open(path, O_RDWR | O_CREAT, 0666)) < 0 || flock(lock, LOCK_EX | LOCK_NB) != 0) {
        log_line("another installer is at work");
        return 1;
    }
    job_path(path, sizeof path, "job.txt");
    job_path(taken, sizeof taken, "job.taken");
    if (rename(path, taken) != 0) {
        log_line("the job went away before it was taken");
        return 1;
    }
    if (read_job(taken, &j) != 0) {
        log_line("the job is not readable");
        unlink(taken);
        return 1;
    }
    snprintf(image, sizeof image, "%s/%s", g_title, j.image);
    snprintf(game, sizeof game, "%s/%s", g_title, j.game);
    log_line("job %s: %s into %s", j.token, image, game);

    memset(&s, 0, sizeof s);
    s.j = &j;
    s.state = "starting";
    write_status(&s);
    progress.update = on_update;
    progress.stop = on_stop;
    progress.ctx = &s;
    double t0 = now_s();
    result = install_image(image, game, notify, &progress);
    job_path(path, sizeof path, "cancel");
    if (result == 0) {
        s.state = "done";
        s.bytes_done = s.bytes_total;
        s.files_done = s.files_total;
        g_message[0] = 0;
        log_line("installed: %llu files, %llu MB in %.0f s",
                 (unsigned long long)s.files_total, (unsigned long long)(s.bytes_total >> 20),
                 now_s() - t0);
    } else if (access(path, F_OK) == 0 || read_job(taken, &(job){ 0 }) != 0) {
        s.state = "stopped";
        log_line("stopped");
    } else {
        s.state = "failed";
        if (!g_message[0])
            snprintf(g_message, sizeof g_message, "The install failed.");
    }
    write_status(&s);
    unlink(path);
    unlink(taken);
    if (result == 0 && j.relaunch[0])
        relaunch(j.relaunch);
    log_line("done");
    if (g_log)
        fclose(g_log);
    close(lock);
    return result == 0 ? 0 : 1;
}
