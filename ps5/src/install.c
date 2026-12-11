/*
 * GTA San Andreas (Xbox recomp) for the PlayStation 5 - the first boot's
 * install (install.h).
 *
 * The title runs the game's own files, which the user brings from their own
 * disc. They arrive in /data/homebrew/PPSA99540/dump/ either as the disc's
 * files (an extracted folder) or as a disc image, and the first boot puts
 * them where the title reads them:
 *
 *   dump/default.xbe, dump/<folder>/default.xbe   moved into place (rename)
 *   dump/<name>.iso, dump/<name>.xiso             unpacked: the Xbox file
 *                                                 system (XDVDFS), alone or
 *                                                 inside a full disc dump
 *
 * Only the release the port was lifted from runs: default.xbe must carry
 * title 54540082 and its sections must hash to the ones lifted
 * (analysis/54540082.toml). The header stays out of the hash, as dumps of the
 * same disc differ there (region and media flags edited) and the code does
 * not. Every boot checks the installed default.xbe the same way.
 *
 * XDVDFS, as far as an unpacker needs it: 2048-byte sectors; at sector 32 the
 * volume descriptor ("MICROSOFT*XBOX*MEDIA", root directory sector and size).
 * A directory is a table of entries forming a binary tree: u16 left and u16
 * right subtree offsets (in 4-byte units from the table's start, 0 for none),
 * u32 first sector, u32 size, u8 attributes (0x10 a directory), u8 name
 * length, the name; entries are 4-byte aligned, never cross a sector, and
 * 0xFF fills the rest of a sector. In a full disc dump the file system starts
 * at the game partition (0x18300000 XGD1, 0x0FD90000 XGD2, 0x02080000 XGD3).
 *
 * Own code (no install screen is taken from the reference title, whose is
 * GPL-3.0). Progress goes to an install_progress (the title's install screen,
 * the payload's status file), or with none to console notifications.
 *
 * SPDX-License-Identifier: MIT
 */
#include "install.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#define TITLE_ID 0x54540082u
/* SHA-256 of default.xbe's 14 sections' raw data, in header order. */
static const char RELEASE_SECTIONS_SHA256[] =
    "e8b4f02d1a6caeb22b9f1dc4a1a453d851ba5f0bce3249d7b4defbed77f24646";

#define XBE_MAX       (64u << 20)
#define SECTOR        2048u
#define COPY_CHUNK    (1u << 20)
#define PATH_LEN      1024
#define TREE_DEPTH    1024     /* a degenerate tree is a list: allow long ones */
#define DIR_DEPTH     32

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* ── SHA-256 (FIPS 180-4) ─────────────────────────────────────────────── */

typedef struct {
    uint32_t h[8];
    uint64_t length;
    uint8_t block[64];
    size_t used;
} sha256_ctx;

static const uint32_t K256[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

#define ROR32(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void sha256_block(sha256_ctx *c, const uint8_t *p)
{
    uint32_t w[64], a, b, d, e, f, g, h, cc, t1, t2;
    int i;

    for (i = 0; i < 16; i++)
        w[i] = (uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16
             | (uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3];
    for (; i < 64; i++) {
        uint32_t s0 = ROR32(w[i - 15], 7) ^ ROR32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = ROR32(w[i - 2], 17) ^ ROR32(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = c->h[0]; b = c->h[1]; cc = c->h[2]; d = c->h[3];
    e = c->h[4]; f = c->h[5]; g = c->h[6]; h = c->h[7];
    for (i = 0; i < 64; i++) {
        t1 = h + (ROR32(e, 6) ^ ROR32(e, 11) ^ ROR32(e, 25)) + ((e & f) ^ (~e & g)) + K256[i] + w[i];
        t2 = (ROR32(a, 2) ^ ROR32(a, 13) ^ ROR32(a, 22)) + ((a & b) ^ (a & cc) ^ (b & cc));
        h = g; g = f; f = e; e = d + t1;
        d = cc; cc = b; b = a; a = t1 + t2;
    }
    c->h[0] += a; c->h[1] += b; c->h[2] += cc; c->h[3] += d;
    c->h[4] += e; c->h[5] += f; c->h[6] += g; c->h[7] += h;
}

static void sha256_init(sha256_ctx *c)
{
    static const uint32_t h0[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                    0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
    memcpy(c->h, h0, sizeof h0);
    c->length = 0;
    c->used = 0;
}

static void sha256_update(sha256_ctx *c, const uint8_t *p, size_t n)
{
    c->length += n;
    while (n) {
        size_t take = 64 - c->used < n ? 64 - c->used : n;
        memcpy(c->block + c->used, p, take);
        c->used += take;
        p += take;
        n -= take;
        if (c->used == 64) {
            sha256_block(c, c->block);
            c->used = 0;
        }
    }
}

static void sha256_hex(sha256_ctx *c, char out[65])
{
    uint64_t bits = c->length * 8;
    uint8_t pad = 0x80, zero = 0, len[8];
    int i;

    sha256_update(c, &pad, 1);
    while (c->used != 56)
        sha256_update(c, &zero, 1);
    for (i = 0; i < 8; i++)
        len[i] = (uint8_t)(bits >> (56 - 8 * i));
    sha256_update(c, len, 8);
    for (i = 0; i < 8; i++)
        snprintf(out + 8 * i, 9, "%08x", c->h[i]);
}

/* ── default.xbe ─────────────────────────────────────────────────────── */

/* 1 the release, 0 another title or build. */
static int xbe_is_release(const uint8_t *x, size_t n)
{
    uint32_t base, cert, count, headers, i;
    sha256_ctx c;
    char hex[65];

    if (n < 0x178 || memcmp(x, "XBEH", 4) != 0)
        return 0;
    base = rd32(x + 0x104);
    cert = rd32(x + 0x118);
    count = rd32(x + 0x11C);
    headers = rd32(x + 0x120);
    if (cert < base || (uint64_t)cert - base + 12 > n || rd32(x + (cert - base) + 8) != TITLE_ID)
        return 0;
    if (headers < base || count == 0 || count > 64
            || (uint64_t)headers - base + (uint64_t)count * 56 > n)
        return 0;
    sha256_init(&c);
    for (i = 0; i < count; i++) {
        const uint8_t *s = x + (headers - base) + 56u * i;
        uint32_t raw = rd32(s + 12), size = rd32(s + 16);
        if ((uint64_t)raw + size > n)
            return 0;
        sha256_update(&c, x + raw, size);
    }
    sha256_hex(&c, hex);
    return strcmp(hex, RELEASE_SECTIONS_SHA256) == 0;
}

static int read_all(int fd, uint64_t off, void *buf, size_t n)
{
    uint8_t *p = buf;
    while (n) {
        ssize_t got = pread(fd, p, n, (off_t)off);
        if (got < 0 && errno == EINTR)
            continue;
        if (got <= 0)
            return -1;
        p += got;
        off += (uint64_t)got;
        n -= (size_t)got;
    }
    return 0;
}

static int write_all(int fd, const void *buf, size_t n)
{
    const uint8_t *p = buf;
    while (n) {
        ssize_t put = write(fd, p, n);
        if (put < 0 && errno == EINTR)
            continue;
        if (put <= 0)
            return -1;
        p += put;
        n -= (size_t)put;
    }
    return 0;
}

int install_check_xbe_file(const char *path)
{
    struct stat st;
    uint8_t *x;
    int fd, ok;

    if ((fd = open(path, O_RDONLY)) < 0)
        return -1;
    if (fstat(fd, &st) != 0 || st.st_size <= 0 || (uint64_t)st.st_size > XBE_MAX
            || !(x = malloc((size_t)st.st_size))) {
        close(fd);
        return -1;
    }
    ok = read_all(fd, 0, x, (size_t)st.st_size) == 0 ? xbe_is_release(x, (size_t)st.st_size) : -1;
    free(x);
    close(fd);
    return ok;
}

/* ── Files ───────────────────────────────────────────────────────────── */

static int is_dir(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

/* Remove a tree this install made (the unfinished unpack). Links are removed,
 * never followed. */
static int remove_tree(const char *path, int depth)
{
    struct stat st;
    DIR *d;
    struct dirent *e;
    char child[PATH_LEN];
    int failed = 0;

    if (lstat(path, &st) != 0)
        return errno == ENOENT ? 0 : -1;
    if (!S_ISDIR(st.st_mode))
        return unlink(path);
    if (depth > DIR_DEPTH || !(d = opendir(path)))
        return -1;
    while ((e = readdir(d)) != NULL) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
            continue;
        if ((size_t)snprintf(child, sizeof child, "%s/%s", path, e->d_name) >= sizeof child
                || remove_tree(child, depth + 1) != 0)
            failed = 1;
    }
    closedir(d);
    return failed ? -1 : rmdir(path);
}

static int has_suffix(const char *name, const char *suffix)
{
    size_t n = strlen(name), s = strlen(suffix);
    return n > s && strcasecmp(name + n - s, suffix) == 0;
}

/* ── Disc images ─────────────────────────────────────────────────────── */

typedef struct {
    int fd;
    uint64_t base;               /* where the file system starts */
    uint32_t root_sector, root_size;
} xiso;

static int xiso_open(const char *path, xiso *iso)
{
    static const uint64_t bases[] = { 0, 0x18300000ull, 0x0FD90000ull, 0x02080000ull };
    static const char magic[] = "MICROSOFT*XBOX*MEDIA";
    uint8_t vd[SECTOR];
    size_t i;

    if ((iso->fd = open(path, O_RDONLY)) < 0)
        return -1;
    for (i = 0; i < sizeof bases / sizeof bases[0]; i++) {
        if (read_all(iso->fd, bases[i] + 32ull * SECTOR, vd, sizeof vd) != 0)
            continue;
        if (memcmp(vd, magic, 20) != 0 || memcmp(vd + 0x7EC, magic, 20) != 0)
            continue;
        iso->base = bases[i];
        iso->root_sector = rd32(vd + 0x14);
        iso->root_size = rd32(vd + 0x18);
        return 0;
    }
    close(iso->fd);
    iso->fd = -1;
    return -1;
}

/* A directory's table, NULL for an empty directory (or *bad set). */
static uint8_t *xiso_table(xiso *iso, uint32_t sector, uint32_t size, int *bad)
{
    uint8_t *t;

    *bad = 0;
    if (!size)
        return NULL;
    if (size > (64u << 20) || !(t = malloc(size))) {
        *bad = 1;
        return NULL;
    }
    if (read_all(iso->fd, iso->base + (uint64_t)sector * SECTOR, t, size) != 0) {
        free(t);
        *bad = 1;
        return NULL;
    }
    return t;
}

typedef int (*entry_fn)(void *ctx, const char *name, size_t name_len,
                        uint32_t sector, uint32_t size, int dir);

/* In order: left subtree, the entry, right subtree. */
static int xiso_walk(const uint8_t *t, uint32_t size, uint32_t at, int depth,
                     entry_fn fn, void *ctx)
{
    uint64_t o = (uint64_t)at * 4;
    const uint8_t *e;
    uint16_t left, right;

    if (depth > TREE_DEPTH || o + 14 > size)
        return -1;
    e = t + o;
    left = rd16(e);
    right = rd16(e + 2);
    if (left == 0xFFFF && right == 0xFFFF)      /* sector padding: an empty table */
        return 0;
    if (e[13] == 0 || o + 14 + e[13] > size)
        return -1;
    if (left && xiso_walk(t, size, left, depth + 1, fn, ctx) != 0)
        return -1;
    if (fn(ctx, (const char *)e + 14, e[13], rd32(e + 4), rd32(e + 8), (e[12] & 0x10) != 0) != 0)
        return -1;
    if (right && xiso_walk(t, size, right, depth + 1, fn, ctx) != 0)
        return -1;
    return 0;
}

typedef struct {
    xiso *iso;
    install_notify_fn notify;
    const install_progress *progress;
    const char *image;           /* for messages */
    char path[PATH_LEN];         /* the folder being written */
    size_t root_len;             /* path's length at the disc's root */
    int depth;
    int stopped;                 /* progress->stop said so */
    int extract;                 /* 0: count only */
    uint64_t files, bytes, done, files_done;
    int shown;                   /* last quarter told */
    int told;                    /* a failure was told */
    uint8_t *buf;
    /* the root's default.xbe, for the check before anything is written */
    uint32_t xbe_sector, xbe_size;
    int found_xbe;
} unpack;

static int unpack_dir(unpack *u, uint32_t sector, uint32_t size);

/* After a megabyte or a file: the progress, or with none a notification at
 * each quarter. Nonzero when the unpack is to stop. */
static int report(unpack *u, int file_done)
{
    const install_progress *p = u->progress;

    if (!p) {
        int quarter = u->bytes ? (int)(u->done * 4 / u->bytes) : 0;
        if (file_done && quarter > u->shown && quarter < 4) {
            u->shown = quarter;
            u->notify("San Andreas: installing, %d%% done.", quarter * 25);
        }
        return 0;
    }
    if (p->update)
        p->update(p->ctx, u->done, u->bytes, u->files_done, u->files,
                  u->path[u->root_len] == '/' ? u->path + u->root_len + 1 : u->path + u->root_len);
    return p->stop && p->stop(p->ctx);
}

static int unpack_entry(void *ctx, const char *name, size_t len,
                        uint32_t sector, uint32_t size, int dir)
{
    unpack *u = ctx;
    size_t base = strlen(u->path);
    int fd, failed = 0;
    uint64_t at;

    if (memchr(name, '/', len) || memchr(name, '\0', len)
            || (len == 1 && name[0] == '.') || (len == 2 && name[0] == '.' && name[1] == '.'))
        return -1;
    if (base + 1 + len + 1 > sizeof u->path)
        return -1;
    if (u->depth == 0 && !dir && len == 11 && strncasecmp(name, "default.xbe", 11) == 0) {
        u->found_xbe = 1;
        u->xbe_sector = sector;
        u->xbe_size = size;
    }
    u->path[base] = '/';
    memcpy(u->path + base + 1, name, len);
    u->path[base + 1 + len] = 0;
    if (dir) {
        if (u->depth >= DIR_DEPTH)
            failed = 1;
        else if (u->extract && mkdir(u->path, 0777) != 0 && errno != EEXIST)
            failed = 1;
        else {
            u->depth++;
            failed = unpack_dir(u, sector, size) != 0;
            u->depth--;
        }
    } else if (!u->extract) {
        u->files++;
        u->bytes += size;
    } else if ((fd = open(u->path, O_WRONLY | O_CREAT | O_TRUNC, 0666)) < 0) {
        failed = 1;
    } else {
        for (at = 0; at < size && !failed; ) {
            size_t n = size - at < COPY_CHUNK ? (size_t)(size - at) : COPY_CHUNK;
            if (read_all(u->iso->fd, u->iso->base + (uint64_t)sector * SECTOR + at, u->buf, n) != 0
                    || write_all(fd, u->buf, n) != 0)
                failed = 1;
            at += n;
            u->done += n;
            if (!failed && report(u, 0))
                failed = u->stopped = 1;
        }
        if (close(fd) != 0)
            failed = 1;
        if (!failed) {
            u->files_done++;
            if (report(u, 1))
                failed = u->stopped = 1;
        }
    }
    if (failed && u->extract && !u->told && !u->stopped) {
        u->told = 1;
        u->notify("San Andreas: install failed at %s (%s).", u->path,
                  errno ? strerror(errno) : "damaged file system");
    }
    u->path[base] = 0;
    return failed ? -1 : 0;
}

static int unpack_dir(unpack *u, uint32_t sector, uint32_t size)
{
    int bad, failed;
    uint8_t *t = xiso_table(u->iso, sector, size, &bad);

    if (bad)
        return -1;
    if (!t)
        return 0;
    failed = xiso_walk(t, size, 0, 0, unpack_entry, u);
    free(t);
    return failed;
}

int install_image(const char *image, const char *game_dir, install_notify_fn notify,
                  const install_progress *progress)
{
    xiso iso;
    unpack u;
    char partial[PATH_LEN];
    const char *shown = strrchr(image, '/') ? strrchr(image, '/') + 1 : image;
    uint8_t *xbe;
    int ok;

    if (xiso_open(image, &iso) != 0) {
        notify("San Andreas: %s is not an Xbox disc image.", shown);
        return -1;
    }
    memset(&u, 0, sizeof u);
    u.iso = &iso;
    u.notify = notify;
    u.image = shown;
    if (unpack_dir(&u, iso.root_sector, iso.root_size) != 0 || !u.found_xbe) {
        notify("San Andreas: %s: %s.", shown,
               u.found_xbe ? "its file system is damaged" : "no default.xbe on it");
        close(iso.fd);
        return -1;
    }
    if (u.xbe_size == 0 || u.xbe_size > XBE_MAX || !(xbe = malloc(u.xbe_size))) {
        close(iso.fd);
        return -1;
    }
    ok = read_all(iso.fd, iso.base + (uint64_t)u.xbe_sector * SECTOR, xbe, u.xbe_size) == 0
         && xbe_is_release(xbe, u.xbe_size);
    free(xbe);
    if (!ok) {
        notify("San Andreas: %s is not the USA Xbox release (54540082) this port is built from.",
               shown);
        close(iso.fd);
        return 1;
    }

    snprintf(partial, sizeof partial, "%s.partial", game_dir);
    remove_tree(partial, 0);
    if (mkdir(partial, 0777) != 0 || !(u.buf = malloc(COPY_CHUNK))) {
        notify("San Andreas: cannot create %s (%s).", partial, strerror(errno));
        close(iso.fd);
        return -1;
    }
    if (!progress)
        notify("San Andreas: installing from %s: %llu files, %llu MB.",
               shown, (unsigned long long)u.files, (unsigned long long)(u.bytes >> 20));
    snprintf(u.path, sizeof u.path, "%s", partial);
    u.root_len = strlen(u.path);
    u.progress = progress;
    if (report(&u, 0)) {             /* (stopped before the first byte) */
        free(u.buf);
        close(iso.fd);
        remove_tree(partial, 0);
        return -1;
    }
    u.extract = 1;
    u.depth = 0;
    errno = 0;
    ok = unpack_dir(&u, iso.root_sector, iso.root_size) == 0;
    free(u.buf);
    close(iso.fd);
    if (ok && rename(partial, game_dir) != 0) {
        notify("San Andreas: cannot move the game into place (%s).", strerror(errno));
        ok = 0;
    }
    if (!ok) {
        if (!u.told && !u.stopped)
            notify("San Andreas: the install from %s failed.", shown);
        remove_tree(partial, 0);
        return -1;
    }
    if (!progress)
        notify("San Andreas: game installed from %s.", shown);
    return 0;
}

int install_remove_tree(const char *path)
{
    return remove_tree(path, 0);
}

/* ── The install ─────────────────────────────────────────────────────── */

/* The folder holding the disc's files: dump_dir itself or one folder down. */
static int find_folder(const char *dump_dir, char *out, size_t n)
{
    char xbe[PATH_LEN + 16];          /* out (< PATH_LEN) + "/default.xbe" */
    DIR *d;
    struct dirent *e;
    int found = 0;

    snprintf(xbe, sizeof xbe, "%s/default.xbe", dump_dir);
    if (access(xbe, F_OK) == 0) {
        snprintf(out, n, "%s", dump_dir);
        return 1;
    }
    if (!(d = opendir(dump_dir)))
        return 0;
    while (!found && (e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.')
            continue;
        if ((size_t)snprintf(out, n, "%s/%s", dump_dir, e->d_name) >= n || !is_dir(out))
            continue;
        snprintf(xbe, sizeof xbe, "%s/default.xbe", out);
        found = access(xbe, F_OK) == 0;
    }
    closedir(d);
    return found;
}

int install_prepare(const char *game_dir, const char *dump_dir, install_notify_fn notify,
                    char *image, size_t image_size)
{
    char path[PATH_LEN];
    DIR *d;
    struct dirent *e;
    int result = INSTALL_NOTHING;

    snprintf(path, sizeof path, "%s/default.xbe", game_dir);
    if (access(path, F_OK) == 0) {
        if (install_check_xbe_file(path) == 1)
            return INSTALL_READY;
        notify("San Andreas: the installed default.xbe is not the USA Xbox release "
               "(54540082) this port is built from.");
        return INSTALL_ERROR;
    }
    /* An empty folder in the way (made by hand, or left by a failed move). */
    if (is_dir(game_dir))
        rmdir(game_dir);

    if (find_folder(dump_dir, path, sizeof path)) {
        char xbe[PATH_LEN + 16];
        snprintf(xbe, sizeof xbe, "%s/default.xbe", path);
        if (install_check_xbe_file(xbe) != 1) {
            notify("San Andreas: %s/default.xbe is not the USA Xbox release (54540082) "
                   "this port is built from.", path);
            return INSTALL_ERROR;
        }
        if (rename(path, game_dir) != 0) {
            if (errno == EXDEV) {       /* another drive: copied by the caller */
                if ((size_t)snprintf(image, image_size, "%s", path) >= image_size)
                    return INSTALL_ERROR;
                return INSTALL_FILES;
            }
            notify("San Andreas: cannot move %s into place (%s).", path, strerror(errno));
            return INSTALL_ERROR;
        }
        notify("San Andreas: game installed from the files in %s.", path);
        return INSTALL_READY;
    }

    if (!(d = opendir(dump_dir)))
        return INSTALL_NOTHING;
    while (result == INSTALL_NOTHING && (e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.' || !(has_suffix(e->d_name, ".iso") || has_suffix(e->d_name, ".xiso")))
            continue;
        if ((size_t)snprintf(path, sizeof path, "%s/%s", dump_dir, e->d_name) >= sizeof path
                || is_dir(path))
            continue;
        if ((size_t)snprintf(image, image_size, "%s", path) < image_size)
            result = INSTALL_IMAGE;
    }
    closedir(d);
    return result;
}

/* ── The disc's files on another drive ─────────────────────────────────── */

typedef struct {
    install_notify_fn notify;
    uint64_t bytes, done;
    int shown;
    uint8_t *buf;
    char failed[PATH_LEN];       /* the file a copy failed at */
} copier;

static int tree_bytes(const char *path, int depth, uint64_t *bytes)
{
    struct stat st;
    DIR *d;
    struct dirent *e;
    char child[PATH_LEN];
    int failed = 0;

    if (lstat(path, &st) != 0)
        return -1;
    if (S_ISREG(st.st_mode))
        *bytes += (uint64_t)st.st_size;
    if (!S_ISDIR(st.st_mode))
        return 0;
    if (depth > DIR_DEPTH || !(d = opendir(path)))
        return -1;
    while (!failed && (e = readdir(d)) != NULL) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
            continue;
        failed = (size_t)snprintf(child, sizeof child, "%s/%s", path, e->d_name) >= sizeof child
                 || tree_bytes(child, depth + 1, bytes) != 0;
    }
    closedir(d);
    return failed ? -1 : 0;
}

/* Folders and regular files; links and the rest are left out. */
static int copy_tree(copier *c, const char *from, const char *to, int depth)
{
    struct stat st;
    DIR *d;
    struct dirent *e;
    char a[PATH_LEN], b[PATH_LEN];
    int in, out, failed = 0;

    if (lstat(from, &st) != 0)
        return -1;
    if (S_ISDIR(st.st_mode)) {
        if (depth > DIR_DEPTH || (mkdir(to, 0777) != 0 && errno != EEXIST) || !(d = opendir(from)))
            return -1;
        while (!failed && (e = readdir(d)) != NULL) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
                continue;
            failed = (size_t)snprintf(a, sizeof a, "%s/%s", from, e->d_name) >= sizeof a
                     || (size_t)snprintf(b, sizeof b, "%s/%s", to, e->d_name) >= sizeof b
                     || copy_tree(c, a, b, depth + 1) != 0;
        }
        closedir(d);
        return failed ? -1 : 0;
    }
    if (!S_ISREG(st.st_mode))
        return 0;
    snprintf(c->failed, sizeof c->failed, "%s", from);
    if ((in = open(from, O_RDONLY)) < 0)
        return -1;
    if ((out = open(to, O_WRONLY | O_CREAT | O_TRUNC, 0666)) < 0) {
        close(in);
        return -1;
    }
    for (;;) {
        ssize_t n = read(in, c->buf, COPY_CHUNK);
        if (n == 0)
            break;
        if (n < 0 || write_all(out, c->buf, (size_t)n) != 0) {
            failed = 1;
            break;
        }
        c->done += (uint64_t)n;
        int quarter = c->bytes ? (int)(c->done * 4 / c->bytes) : 0;
        if (quarter > c->shown && quarter < 4) {
            c->shown = quarter;
            c->notify("San Andreas: installing, %d%% done.", quarter * 25);
        }
    }
    if (close(out) != 0)
        failed = 1;
    close(in);
    return failed ? -1 : 0;
}

int install_copy_folder(const char *folder, const char *game_dir, install_notify_fn notify,
                        int remove_source)
{
    copier c;
    char partial[PATH_LEN];
    int ok;

    memset(&c, 0, sizeof c);
    c.notify = notify;
    if (tree_bytes(folder, 0, &c.bytes) != 0) {
        notify("San Andreas: cannot read %s (%s).", folder, strerror(errno));
        return -1;
    }
    snprintf(partial, sizeof partial, "%s.partial", game_dir);
    remove_tree(partial, 0);
    if (!(c.buf = malloc(COPY_CHUNK)))
        return -1;
    notify("San Andreas: installing from %s: %llu MB.", folder, (unsigned long long)(c.bytes >> 20));
    errno = 0;
    ok = copy_tree(&c, folder, partial, 0) == 0;
    if (!ok)
        notify("San Andreas: the install failed at %s (%s).", c.failed,
               errno ? strerror(errno) : "short copy");
    free(c.buf);
    if (ok && rename(partial, game_dir) != 0) {
        notify("San Andreas: cannot move the game into place (%s).", strerror(errno));
        ok = 0;
    }
    if (!ok) {
        remove_tree(partial, 0);
        return -1;
    }
    if (remove_source)
        remove_tree(folder, 0);
    notify("San Andreas: game installed from the files in %s.", folder);
    return 0;
}

int install_game(const char *game_dir, const char *dump_dir, install_notify_fn notify)
{
    char image[PATH_LEN];

    switch (install_prepare(game_dir, dump_dir, notify, image, sizeof image)) {
    case INSTALL_READY:
        return 0;
    case INSTALL_NOTHING:
        return 1;
    case INSTALL_IMAGE:
        return install_image(image, game_dir, notify, NULL) == 0 ? 2 : -1;
    case INSTALL_FILES:
        return install_copy_folder(image, game_dir, notify, 1) == 0 ? 0 : -1;
    default:
        return -1;
    }
}
