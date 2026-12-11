/*
 * GTA San Andreas (Xbox recomp) for the PlayStation 5 - the install screen
 * (install_screen.h): the first start's unpack of the user's disc image, with
 * its progress on screen.
 *
 * With a payload loader on 127.0.0.1:9021 (etaHEN, elfldr or any other) the
 * unpack is the installer payload's (payloads/gtasa-installer.elf in the title
 * folder, ps5/payload/installer): it writes at the drive's full speed, and
 * once the game is in place this asks it to start the title again and closes.
 * The job and status files are described there. Without a loader the title
 * unpacks the image itself, more slowly, and asks to be started again.
 *
 * The picture is 960x540, drawn here with the 8x8 font the settings overlay
 * uses (src/hostui/font8x8.h, SDL's test font, zlib), and shown through
 * screen_vk.c. Without a screen the same runs with notifications only.
 *
 * SPDX-License-Identifier: MIT
 */
#include "install_screen.h"
#include "install.h"
#include "screen_vk.h"
#include "../../src/hostui/font8x8.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define W 960
#define H 540
#define PAYLOAD_PORT 9021
#define JOB_DIR ".installer"

/* ── The picture ─────────────────────────────────────────────────────── */

static uint32_t s_pixels[W * H];

static uint32_t rgb(int r, int g, int b)
{
    return 0xFF000000u | (uint32_t)b << 16 | (uint32_t)g << 8 | (uint32_t)r;
}

#define C_BACK   rgb(14, 16, 20)
#define C_TEXT   rgb(236, 236, 236)
#define C_DIM    rgb(150, 154, 160)
#define C_ACCENT rgb(232, 146, 48)
#define C_GOOD   rgb(96, 196, 112)
#define C_BAD    rgb(226, 88, 80)
#define C_TRACK  rgb(44, 48, 56)

static void fill(int x, int y, int w, int h, uint32_t c)
{
    for (int j = y < 0 ? 0 : y; j < y + h && j < H; j++)
        for (int i = x < 0 ? 0 : x; i < x + w && i < W; i++)
            s_pixels[j * W + i] = c;
}

/* Text at x, y (top left), each font pixel s x s; returns the end x. */
static int text(int x, int y, int s, uint32_t c, const char *t)
{
    for (; *t; t++, x += 8 * s) {
        const uint8_t *g = font8x8[(unsigned char)*t & 0x7F];
        for (int row = 0; row < 8; row++)
            for (int col = 0; col < 8; col++)
                if (g[row] >> col & 1)
                    fill(x + col * s, y + row * s, s, s, c);
    }
    return x;
}

/* Text cut to fit max characters, keeping its end ("...end"). */
static void text_tail(int x, int y, int s, uint32_t c, const char *t, size_t max)
{
    size_t n = strlen(t);
    char cut[256];

    if (n <= max || max < 4) {
        text(x, y, s, c, t);
        return;
    }
    snprintf(cut, sizeof cut, "...%s", t + n - (max - 3));
    text(x, y, s, c, cut);
}

/* Text wrapped at spaces to lines of max characters; returns the next y. */
static int text_wrap(int x, int y, int s, uint32_t c, const char *t, size_t max)
{
    char line[256];

    while (*t) {
        size_t n = strlen(t), take = n;
        if (n > max) {
            take = max;
            while (take > 0 && t[take] != ' ')
                take--;
            if (take == 0)
                take = max;
        }
        if (take >= sizeof line)
            take = sizeof line - 1;
        memcpy(line, t, take);
        line[take] = 0;
        text(x, y, s, c, line);
        y += 12 * s;
        t += take;
        while (*t == ' ')
            t++;
    }
    return y;
}

static void human_bytes(char *out, size_t n, uint64_t b)
{
    if (b >= (1ull << 30))
        snprintf(out, n, "%.2f GB", (double)b / (1ull << 30));
    else
        snprintf(out, n, "%.0f MB", (double)b / (1ull << 20));
}

/* ── What is shown ───────────────────────────────────────────────────── */

typedef enum { ST_WAIT, ST_UNPACK, ST_DONE, ST_FAILED } state;

typedef struct {
    pthread_mutex_t lock;
    state st;
    uint64_t bytes_done, bytes_total, files_done, files_total;
    char file[512];
    char message[512];
    double rate;               /* bytes a second, smoothed */
    double last_t;
    uint64_t last_bytes;
} view;

static view s_view = { .lock = PTHREAD_MUTEX_INITIALIZER };

static double now_s(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

/* New numbers: the rate follows them over about two seconds. */
static void view_update(uint64_t bytes_done, uint64_t bytes_total, uint64_t files_done,
                        uint64_t files_total, const char *file)
{
    double t = now_s();

    pthread_mutex_lock(&s_view.lock);
    if (s_view.last_t > 0 && t - s_view.last_t >= 0.25 && bytes_done >= s_view.last_bytes) {
        double r = (double)(bytes_done - s_view.last_bytes) / (t - s_view.last_t);
        s_view.rate = s_view.rate > 0 ? s_view.rate * 0.8 + r * 0.2 : r;
        s_view.last_t = t;
        s_view.last_bytes = bytes_done;
    } else if (s_view.last_t <= 0) {
        s_view.last_t = t;
        s_view.last_bytes = bytes_done;
    }
    s_view.st = ST_UNPACK;
    s_view.bytes_done = bytes_done;
    s_view.bytes_total = bytes_total;
    s_view.files_done = files_done;
    s_view.files_total = files_total;
    snprintf(s_view.file, sizeof s_view.file, "%s", file ? file : "");
    pthread_mutex_unlock(&s_view.lock);
}

static void view_end(state st, const char *message)
{
    pthread_mutex_lock(&s_view.lock);
    s_view.st = st;
    if (st == ST_DONE)
        s_view.bytes_done = s_view.bytes_total;
    snprintf(s_view.message, sizeof s_view.message, "%s", message ? message : "");
    pthread_mutex_unlock(&s_view.lock);
}

static void draw(const char *image, int payload)
{
    view v;
    char line[256], a[32], b[32];
    const int x = 64, bar_y = 250, bar_w = W - 2 * x, bar_h = 26;

    pthread_mutex_lock(&s_view.lock);
    v = s_view;
    pthread_mutex_unlock(&s_view.lock);

    fill(0, 0, W, H, C_BACK);
    text(x, 56, 4, C_TEXT, "San Andreas");
    text(x, 104, 2, C_DIM, "Grand Theft Auto: San Andreas for PS5");
    const char *name = strrchr(image, '/') ? strrchr(image, '/') + 1 : image;
    snprintf(line, sizeof line, "Installing from dump/%s", name);
    text_tail(x, 176, 2, C_TEXT, line, (size_t)(W - 2 * x) / 16);

    fill(x, bar_y, bar_w, bar_h, C_TRACK);
    double f = v.bytes_total ? (double)v.bytes_done / (double)v.bytes_total : 0;
    if (f > 1)
        f = 1;
    uint32_t bar = v.st == ST_DONE ? C_GOOD : v.st == ST_FAILED ? C_BAD : C_ACCENT;
    fill(x, bar_y, (int)(bar_w * (v.st == ST_DONE ? 1.0 : f)), bar_h, bar);

    int y = bar_y + bar_h + 22;
    switch (v.st) {
    case ST_WAIT:
        text(x, y, 2, C_DIM, payload ? "Starting the installer..." : "Reading the disc image...");
        break;
    case ST_UNPACK:
        human_bytes(a, sizeof a, v.bytes_done);
        human_bytes(b, sizeof b, v.bytes_total);
        if (v.rate > 1 << 20 && v.bytes_total > v.bytes_done) {
            unsigned left = (unsigned)((double)(v.bytes_total - v.bytes_done) / v.rate);
            snprintf(line, sizeof line, "%d%%   %s of %s   %.0f MB/s   %u:%02u left", (int)(f * 100), a, b,
                     v.rate / (1 << 20), left / 60, left % 60);
        } else {
            snprintf(line, sizeof line, "%d%%   %s of %s", (int)(f * 100), a, b);
        }
        text(x, y, 2, C_TEXT, line);
        snprintf(line, sizeof line, "File %llu of %llu",
                 (unsigned long long)(v.files_done < v.files_total ? v.files_done + 1 : v.files_total),
                 (unsigned long long)v.files_total);
        text(x, y + 32, 2, C_DIM, line);
        text_tail(x, y + 56, 2, C_DIM, v.file, (size_t)(W - 2 * x) / 16);
        break;
    case ST_DONE:
        text(x, y, 2, C_GOOD, "Installed.");
        text_wrap(x, y + 32, 2, C_TEXT, v.message, (size_t)(W - 2 * x) / 16);
        break;
    case ST_FAILED:
        text(x, y, 2, C_BAD, "The install did not finish.");
        text_wrap(x, y + 32, 2, C_TEXT, v.message, (size_t)(W - 2 * x) / 16);
        break;
    }
    text_wrap(x, H - 80, 2, C_DIM,
              payload ? "Installing through your payload loader, at the drive's full speed. "
                        "Closing this screen does not stop it."
                      : "No payload loader answered on port 9021: the title installs by itself, "
                        "which is slower. Keep it open.",
              (size_t)(W - 2 * x) / 16);
}

/* ── Files ───────────────────────────────────────────────────────────── */

static char s_dir[1024];       /* the title folder's job folder */

static void job_path(char *out, size_t n, const char *name)
{
    snprintf(out, n, "%s/%s", s_dir, name);
}

typedef struct {
    char token[32], state[16], file[512], message[512];
    uint64_t bytes_done, bytes_total, files_done, files_total;
    long long updated;
} payload_status;

static int read_status(payload_status *p)
{
    char path[1100], line[1100];
    FILE *f;

    memset(p, 0, sizeof *p);
    job_path(path, sizeof path, "status.txt");
    if (!(f = fopen(path, "r")))
        return -1;
    while (fgets(line, sizeof line, f)) {
        char *eq = strchr(line, '=');
        line[strcspn(line, "\r\n")] = 0;
        if (!eq)
            continue;
        *eq++ = 0;
        if (!strcmp(line, "token")) snprintf(p->token, sizeof p->token, "%s", eq);
        else if (!strcmp(line, "state")) snprintf(p->state, sizeof p->state, "%s", eq);
        else if (!strcmp(line, "file")) snprintf(p->file, sizeof p->file, "%s", eq);
        else if (!strcmp(line, "message")) snprintf(p->message, sizeof p->message, "%s", eq);
        else if (!strcmp(line, "bytes")) sscanf(eq, "%llu/%llu", (unsigned long long *)&p->bytes_done,
                                                (unsigned long long *)&p->bytes_total);
        else if (!strcmp(line, "files")) sscanf(eq, "%llu/%llu", (unsigned long long *)&p->files_done,
                                                (unsigned long long *)&p->files_total);
        else if (!strcmp(line, "updated")) p->updated = atoll(eq);
    }
    fclose(f);
    return p->token[0] ? 0 : -1;
}

static void touch(const char *name)
{
    char path[1100];
    int fd;
    job_path(path, sizeof path, name);
    if ((fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666)) >= 0)
        close(fd);
}

static void drop(const char *name)
{
    char path[1100];
    job_path(path, sizeof path, name);
    unlink(path);
}

/* The payload to the loader, which runs it as a process of its own. */
static int send_payload(const char *elf_path)
{
    struct sockaddr_in sa;
    char buf[64 * 1024];
    ssize_t n;
    int fd, sock, ok = 1;

    if ((fd = open(elf_path, O_RDONLY)) < 0)
        return -1;
    if ((sock = socket(AF_INET, SOCK_STREAM, 0)) < 0) {
        close(fd);
        return -1;
    }
    const char *port = getenv("GTASA_PAYLOAD_PORT");      /* the host test's loader */
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port ? (uint16_t)atoi(port) : PAYLOAD_PORT);
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(sock, (struct sockaddr *)&sa, sizeof sa) != 0) {
        fprintf(stderr, "[install screen] no payload loader on port %d (%s)\n", PAYLOAD_PORT, strerror(errno));
        close(sock);
        close(fd);
        return -1;
    }
    while (ok && (n = read(fd, buf, sizeof buf)) > 0)
        for (ssize_t at = 0; ok && at < n; ) {
            ssize_t put = send(sock, buf + at, (size_t)(n - at), 0);
            if (put <= 0)
                ok = 0;
            else
                at += put;
        }
    close(sock);
    close(fd);
    return ok ? 0 : -1;
}

/* ── In the title, without a loader ──────────────────────────────────── */

typedef struct {
    const char *image, *game_dir;
    install_notify_fn notify;
    int result;
    volatile int finished;
} inapp;

static char s_last_message[512];

static void remember(const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(s_last_message, sizeof s_last_message, format, arguments);
    va_end(arguments);
    fprintf(stderr, "[install screen] %s\n", s_last_message);
}

static void inapp_update(void *ctx, uint64_t bytes_done, uint64_t bytes_total,
                         uint64_t files_done, uint64_t files_total, const char *current)
{
    (void)ctx;
    view_update(bytes_done, bytes_total, files_done, files_total, current);
}

static void *inapp_run(void *arg)
{
    inapp *job = arg;
    install_progress p = { inapp_update, NULL, NULL };
    job->result = install_image(job->image, job->game_dir, remember, &p);
    job->finished = 1;
    return NULL;
}

/* ── The screen ──────────────────────────────────────────────────────── */

static int s_screen;

/* The host test's look at the picture: the last one of each state, as PPM. */
static void dump_picture(void)
{
#if !defined(__PROSPERO__)
    static const char *const names[] = { "wait", "unpack", "done", "failed" };
    const char *prefix = getenv("GTASA_INSTALL_SCREEN_DUMP");
    char path[1100];
    FILE *f;
    if (!prefix)
        return;
    snprintf(path, sizeof path, "%s-%s.ppm", prefix, names[s_view.st]);
    if (!(f = fopen(path, "wb")))
        return;
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    for (int i = 0; i < W * H; i++) {
        uint8_t px[3] = { (uint8_t)s_pixels[i], (uint8_t)(s_pixels[i] >> 8), (uint8_t)(s_pixels[i] >> 16) };
        fwrite(px, 1, 3, f);
    }
    fclose(f);
#endif
}

static void show(const char *image, int payload)
{
    draw(image, payload);
    dump_picture();
    if (s_screen)
        screen_show(s_pixels);
}

/* Shows the picture for seconds (about 30 frames a second). */
static void hold(const char *image, int payload, double seconds)
{
    double end = now_s() + seconds;
    while (now_s() < end) {
        show(image, payload);
        usleep(33000);
    }
}

int install_screen_run(const char *title_dir, const char *image, const char *game_name,
                       const char *relaunch_id, install_notify_fn notify)
{
    char path[1100], elf[1100], game_dir[1100], token[32];
    payload_status ps;
    int payload = 0, attached = 0, result = INSTALL_SCREEN_FAILED;

    snprintf(s_dir, sizeof s_dir, "%s/" JOB_DIR, title_dir);
    snprintf(game_dir, sizeof game_dir, "%s/%s", title_dir, game_name);
    snprintf(elf, sizeof elf, "%s/payloads/gtasa-installer.elf", title_dir);
    mkdir(s_dir, 0777);
    s_screen = screen_open(W, H) == 0;
    if (!s_screen)
        notify("San Andreas: installing the game from %s. Keep the title open.", image);
    show(image, 1);

    /* A payload from an earlier start still at it: follow it. */
    if (read_status(&ps) == 0 && (!strcmp(ps.state, "starting") || !strcmp(ps.state, "unpacking"))
            && ps.updated + 15 >= (long long)time(NULL)) {
        snprintf(token, sizeof token, "%s", ps.token);
        payload = attached = 1;
        fprintf(stderr, "[install screen] following the installer already at work (job %s)\n", token);
    }
    if (!attached && access(elf, R_OK) == 0) {
        static const char *const stale[] = { "job.txt", "job.taken", "cancel", "relaunch", "status.txt", "status.tmp" };
        for (size_t i = 0; i < sizeof stale / sizeof stale[0]; i++)
            drop(stale[i]);
        snprintf(token, sizeof token, "%lld%d", (long long)time(NULL), (int)getpid());
        const char *rel = image + (strncmp(image, title_dir, strlen(title_dir)) == 0 ? strlen(title_dir) + 1 : 0);
        char tmp[1100];
        job_path(tmp, sizeof tmp, "job.tmp");
        job_path(path, sizeof path, "job.txt");
        FILE *f = fopen(tmp, "w");
        if (f) {
            fprintf(f, "token=%s\nimage=%s\ngame=%s\nrelaunch=%s\n", token, rel, game_name,
                    relaunch_id ? relaunch_id : "");
            if (fclose(f) == 0 && rename(tmp, path) == 0 && send_payload(elf) == 0) {
                /* taken within a few seconds, or taken back */
                for (int wait = 0; wait < 80 && !payload; wait++) {
                    show(image, 1);
                    payload = read_status(&ps) == 0 && !strcmp(ps.token, token);
                    usleep(100000);
                }
                if (!payload && unlink(path) != 0)        /* taken just now */
                    payload = 1;
            }
        }
        if (!payload) {
            drop("job.txt");
            fprintf(stderr, "[install screen] the installer payload did not start: installing in the title\n");
        }
    }

    if (payload) {
        double last_seen = now_s();
        long long last_updated = 0;
        for (;;) {
            if (read_status(&ps) == 0 && !strcmp(ps.token, token)) {
                if (ps.updated != last_updated) {
                    last_updated = ps.updated;
                    last_seen = now_s();
                }
                if (!strcmp(ps.state, "unpacking") || !strcmp(ps.state, "starting")) {
                    if (!strcmp(ps.state, "unpacking"))
                        view_update(ps.bytes_done, ps.bytes_total, ps.files_done, ps.files_total, ps.file);
                } else if (!strcmp(ps.state, "done")) {
                    view_end(ST_DONE, relaunch_id ? "Starting San Andreas..." : "Start San Andreas again.");
                    hold(image, 1, 2.0);
                    if (relaunch_id) {
                        touch("relaunch");
                        result = INSTALL_SCREEN_RELAUNCH;
                    } else {
                        result = INSTALL_SCREEN_RESTART;
                    }
                    break;
                } else {
                    view_end(ST_FAILED, ps.message[0] ? ps.message : "The installer stopped.");
                    hold(image, 1, 10.0);
                    break;
                }
            }
            if (now_s() - last_seen > 20) {
                view_end(ST_FAILED, "The installer stopped answering. Start San Andreas again to retry.");
                hold(image, 1, 10.0);
                break;
            }
            show(image, 1);
            usleep(33000);
        }
    } else {
        inapp job = { image, game_dir, notify, -1, 0 };
        pthread_t thread;
        int threaded = pthread_create(&thread, NULL, inapp_run, &job) == 0;
        if (!threaded) {
            job.result = install_image(image, game_dir, remember, NULL);
            job.finished = 1;
        }
        while (!job.finished) {
            show(image, 0);
            usleep(33000);
        }
        if (threaded)
            pthread_join(thread, NULL);
        if (job.result == 0) {
            view_end(ST_DONE, "Close San Andreas and start it again from the home screen to play.");
            hold(image, 0, 10.0);
            result = INSTALL_SCREEN_RESTART;
        } else {
            view_end(ST_FAILED, s_last_message[0] ? s_last_message : "The install failed.");
            notify("%s", s_last_message[0] ? s_last_message : "San Andreas: the install failed.");
            hold(image, 0, 10.0);
        }
    }
    if (s_screen)
        screen_close();
    s_screen = 0;
    return result;
}
