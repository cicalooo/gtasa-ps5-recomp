/*
 * gta_mods.c - the mods/ folder: files and texture packs over the game's
 *
 * mods/<name>/ holds files laid out as the game folder is (text/american.gxt,
 * models/hud.txd, data/timecyc.dat, ...): the game reads each of them in
 * place of its own, and the dump is never changed (the toolkit's
 * xbox_FileOverlay, patch 0024: reads only; a write, create or delete keeps
 * the game's path). Names match without case, as on the Xbox. Whole files
 * only: a model inside an .img archive is replaced by a whole .img.
 *
 * mods/<name>/textures/ is a texture pack: PNG files named by the key of the
 * texture they replace (nv2a_texpack.h; RECOMP_DEBUG=texrep_dump=<dir> writes
 * the game's own textures under those names), any size. An optional
 * textures/pack.toml says whose alpha to use: alpha = "auto" (the default:
 * the PNG's when it has an alpha channel), "original" or "png".
 *
 * Order: the folders in name order, and the first that has a file wins (name
 * them 10-..., 20-... to set it); their texture packs go before the port's
 * own (the PlayStation buttons). A folder whose name starts with '.' or '_'
 * is off. Read once at start: a change applies at the next start.
 *
 * Where: GTASA_MODS_DIR (the PS5 build: the title folder's mods/), else
 * $XDG_DATA_HOME (or ~/.local/share)/gtasa-recomp/mods.
 */
#define _POSIX_C_SOURCE 200809L
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "gta_mods.h"

#define MODS_MAX      64
#define FILES_MAX     100000
#define DEPTH_MAX     12

struct entry {
    char    *key;     /* the path in the game folder: lower case, '/' */
    char    *path;    /* the mod's file */
    unsigned mod;     /* its folder's place in the order */
    int      told;    /* logged once */
};

struct mod {
    char    *name;
    char    *dir;
    unsigned files;
    int      textures;
    int      alpha;   /* NV2A_TEXPACK_ALPHA_* of textures/ */
};

static struct entry *s_ent;
static size_t        s_n, s_cap;
static struct mod    s_mod[MODS_MAX];
static unsigned      s_mods;
static char          s_root[1024];

static char *dup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *d = malloc(n);
    if (d)
        memcpy(d, s, n);
    return d;
}

static void add(const char *rel, const char *path, unsigned mod)
{
    struct entry *e;
    char *k;
    if (s_n >= FILES_MAX)
        return;
    if (s_n == s_cap) {
        size_t cap = s_cap ? s_cap * 2 : 256;
        struct entry *n = realloc(s_ent, cap * sizeof *n);
        if (!n)
            return;
        s_ent = n;
        s_cap = cap;
    }
    e = &s_ent[s_n];
    e->key = dup(rel);
    e->path = dup(path);
    if (!e->key || !e->path) {
        free(e->key);
        free(e->path);
        return;
    }
    for (k = e->key; *k; k++)
        *k = (char)tolower((unsigned char)*k);
    e->mod = mod;
    e->told = 0;
    s_n++;
    s_mod[mod].files++;
}

/* Every file under dir, its path below the mod as rel. */
static void walk(const char *dir, const char *rel, unsigned mod, int depth)
{
    DIR *d = opendir(dir);
    struct dirent *de;
    if (!d)
        return;
    while ((de = readdir(d))) {
        char path[2048], sub[1024];
        struct stat st;
        if (de->d_name[0] == '.')
            continue;
        if (!*rel && !strcasecmp(de->d_name, "textures"))
            continue;   /* the mod's texture pack, not game files */
        if ((size_t)snprintf(path, sizeof path, "%s/%s", dir, de->d_name) >= sizeof path
                || (size_t)snprintf(sub, sizeof sub, "%s%s%s", rel, *rel ? "/" : "", de->d_name)
                       >= sizeof sub
                || stat(path, &st))
            continue;
        if (S_ISDIR(st.st_mode)) {
            if (depth < DEPTH_MAX)
                walk(path, sub, mod, depth + 1);
        } else if (S_ISREG(st.st_mode)) {
            add(sub, path, mod);
        }
    }
    closedir(d);
}

static int by_key(const void *a, const void *b)
{
    const struct entry *x = a, *y = b;
    int c = strcmp(x->key, y->key);
    return c ? c : (x->mod > y->mod) - (x->mod < y->mod);
}

static int by_name(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

/* textures/pack.toml: alpha = "auto" | "original" | "png". */
static int pack_alpha(const char *dir)
{
    char path[1500], line[256];
    int alpha = NV2A_TEXPACK_ALPHA_AUTO;
    FILE *f;
    snprintf(path, sizeof path, "%s/pack.toml", dir);
    f = fopen(path, "r");
    if (!f)
        return alpha;
    while (fgets(line, sizeof line, f)) {
        char *p = line, *q;
        while (*p == ' ' || *p == '\t')
            p++;
        if (strncmp(p, "alpha", 5))
            continue;
        if (!(q = strchr(p, '"')))
            continue;
        q++;
        if (!strncmp(q, "original\"", 9))
            alpha = NV2A_TEXPACK_ALPHA_ORIGINAL;
        else if (!strncmp(q, "png\"", 4))
            alpha = NV2A_TEXPACK_ALPHA_PNG;
        else if (!strncmp(q, "auto\"", 5))
            alpha = NV2A_TEXPACK_ALPHA_AUTO;
        else
            fprintf(stderr, "[MODS] %s: alpha must be \"auto\", \"original\" or \"png\"\n", path);
    }
    fclose(f);
    return alpha;
}

void gta_mods_init(void)
{
    static int done;
    char *names[MODS_MAX];
    unsigned n = 0, i;
    const char *e = getenv("GTASA_MODS_DIR");
    size_t j, k;
    DIR *d;
    struct dirent *de;

    if (done)
        return;
    done = 1;
    if (e && *e) {
        snprintf(s_root, sizeof s_root, "%s", e);
    } else if ((e = getenv("XDG_DATA_HOME")) && *e) {
        snprintf(s_root, sizeof s_root, "%s/gtasa-recomp/mods", e);
    } else if ((e = getenv("HOME")) && *e) {
        snprintf(s_root, sizeof s_root, "%s/.local/share/gtasa-recomp/mods", e);
    } else {
        return;
    }
    d = opendir(s_root);
    if (!d)
        return;
    while ((de = readdir(d)) && n < MODS_MAX) {
        char path[1300];
        struct stat st;
        if (de->d_name[0] == '.' || de->d_name[0] == '_')
            continue;
        snprintf(path, sizeof path, "%s/%s", s_root, de->d_name);
        if (stat(path, &st) || !S_ISDIR(st.st_mode))
            continue;
        if ((names[n] = dup(de->d_name)))
            n++;
    }
    closedir(d);
    qsort(names, n, sizeof *names, by_name);
    for (i = 0; i < n; i++) {
        char dir[1300], tex[1400];
        struct stat st;
        struct mod *m = &s_mod[s_mods];
        snprintf(dir, sizeof dir, "%s/%s", s_root, names[i]);
        m->name = names[i];
        m->dir = dup(dir);
        if (!m->dir)
            continue;
        snprintf(tex, sizeof tex, "%s/textures", dir);
        if (!stat(tex, &st) && S_ISDIR(st.st_mode)) {
            m->textures = 1;
            m->alpha = pack_alpha(tex);
        }
        walk(dir, "", s_mods, 0);
        s_mods++;
    }
    /* one entry a path: the first mod in the order that has it */
    if (s_n)
        qsort(s_ent, s_n, sizeof *s_ent, by_key);
    for (j = 0, k = 0; j < s_n; j++) {
        if (k && !strcmp(s_ent[k - 1].key, s_ent[j].key)) {
            s_mod[s_ent[j].mod].files--;
            free(s_ent[j].key);
            free(s_ent[j].path);
            continue;
        }
        s_ent[k++] = s_ent[j];
    }
    s_n = k;
    if (!s_mods) {
        fprintf(stderr, "[MODS] none in %s\n", s_root);
        return;
    }
    fprintf(stderr, "[MODS] %u in %s (the first in name order wins):\n", s_mods, s_root);
    for (i = 0; i < s_mods; i++)
        fprintf(stderr, "[MODS]   %s: %u file%s%s\n", s_mod[i].name, s_mod[i].files,
                s_mod[i].files == 1 ? "" : "s", s_mod[i].textures ? ", a texture pack" : "");
}

/* The path below the game folder of an Xbox path on the game's drive
 * ("d:\..." or "\Device\CdRom0\..."), as a key: lower case, '/'. */
static int game_key(const char *x, char *key, size_t n)
{
    size_t o = 0;
    if ((x[0] == 'd' || x[0] == 'D') && x[1] == ':')
        x += 2;
    else if (!strncasecmp(x, "\\Device\\CdRom0", 14))
        x += 14;
    else
        return 0;
    for (; *x; x++) {
        char c = *x == '\\' ? '/' : (char)tolower((unsigned char)*x);
        if (c == '/' && (o == 0 || key[o - 1] == '/'))
            continue;
        if (o + 1 >= n)
            return 0;
        key[o++] = c;
    }
    key[o] = 0;
    return o > 0;
}

int xbox_FileOverlay(const char *xbox_path, char *host_path, size_t n)
{
    char key[1024];
    size_t lo = 0, hi = s_n;
    if (!s_n || !xbox_path || !game_key(xbox_path, key, sizeof key))
        return 0;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        int c = strcmp(key, s_ent[mid].key);
        if (!c) {
            struct entry *e = &s_ent[mid];
            if (strlen(e->path) >= n)
                return 0;
            strcpy(host_path, e->path);
            if (!__atomic_exchange_n(&e->told, 1, __ATOMIC_RELAXED))
                fprintf(stderr, "[MODS] %s from %s\n", xbox_path, s_mod[e->mod].name);
            return 1;
        }
        if (c < 0)
            hi = mid;
        else
            lo = mid + 1;
    }
    return 0;
}

unsigned gta_mods_texpacks(struct nv2a_texpack_src *out, unsigned max)
{
    static char dirs[MODS_MAX][1400];
    unsigned i, n = 0;
    for (i = 0; i < s_mods && n < max; i++) {
        if (!s_mod[i].textures)
            continue;
        snprintf(dirs[i], sizeof dirs[i], "%s/textures", s_mod[i].dir);
        memset(&out[n], 0, sizeof out[n]);
        out[n].dir = dirs[i];
        out[n].name = s_mod[i].name;
        out[n].alpha = s_mod[i].alpha;
        out[n].compress = NV2A_TEXPACK_COMPRESS_OFF;
        n++;
    }
    return n;
}
