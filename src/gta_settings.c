/* The player's settings (Phase 6): see gta_settings.h.
 *
 * The file is a small TOML table of the switches, written whole on each
 * change:
 *     # San Andreas settings: written by the in-game settings overlay
 *     GTASA_FPS = "60"
 *     GTASA_DRAW_DISTANCE = "1.25"
 * A switch the file names wins over the console's defaults (it is in the
 * environment before them) but not over env.txt or the shell.
 */
#define _POSIX_C_SOURCE 200809L   /* setenv */
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "gta_settings.h"

#define MAX_SETTINGS 32

/* applies: 0 for a file entry the environment overrides (still saved) */
static struct { char name[48], value[48]; int applies; } s_set[MAX_SETTINGS];
static int s_n;
static pthread_mutex_t s_mu = PTHREAD_MUTEX_INITIALIZER;
static unsigned s_gen;
static char s_path[512];

static void settings_path(void)
{
    const char *e = getenv("GTASA_SETTINGS_FILE");
    const char *config = getenv("XDG_CONFIG_HOME");
    const char *home = getenv("HOME");

    if (s_path[0])
        return;
    if (e && *e)
        snprintf(s_path, sizeof s_path, "%s", e);
    else if (config && *config)
        snprintf(s_path, sizeof s_path, "%s/gtasa-recomp/settings.toml", config);
    else if (home && *home)
        snprintf(s_path, sizeof s_path, "%s/.config/gtasa-recomp/settings.toml", home);
}

/* `NAME = "value"` or `NAME = value`; comments and anything else skipped. */
static int parse_line(char *line, char **name, char **value)
{
    char *eq, *end;

    line[strcspn(line, "\r\n")] = 0;
    while (*line == ' ' || *line == '\t')
        line++;
    if (*line == '#' || !(eq = strchr(line, '=')))
        return 0;
    end = eq;
    while (end > line && (end[-1] == ' ' || end[-1] == '\t'))
        end--;
    *end = 0;
    *name = line;
    line = eq + 1;
    while (*line == ' ' || *line == '\t')
        line++;
    if (*line == '"') {
        line++;
        if ((end = strchr(line, '"')) == NULL)
            return 0;
        *end = 0;
    } else {
        line[strcspn(line, " \t#")] = 0;
    }
    *value = line;
    return **name != 0;
}

static int find(const char *name)
{
    for (int i = 0; i < s_n; i++)
        if (!strcmp(s_set[i].name, name))
            return i;
    return -1;
}

static void put(const char *name, const char *value, int applies)
{
    int i = find(name);

    if (i < 0) {
        if (s_n == MAX_SETTINGS)
            return;
        i = s_n++;
        snprintf(s_set[i].name, sizeof s_set[i].name, "%s", name);
    }
    snprintf(s_set[i].value, sizeof s_set[i].value, "%s", value);
    s_set[i].applies = applies;
}

void gta_settings_load(void)
{
    char line[256], *name, *value;
    FILE *f;

    static int loaded;

    if (loaded)
        return;
    loaded = 1;
    settings_path();
    if (!s_path[0] || !(f = fopen(s_path, "r")))
        return;
    while (fgets(line, sizeof line, f)) {
        if (!parse_line(line, &name, &value))
            continue;
        const int env = getenv(name) != NULL;
        put(name, value, !env);
        if (env)
            fprintf(stderr, "[SETTINGS] %s: the environment's %s, not the file's %s\n", name,
                    getenv(name), value);
        else
            setenv(name, value, 0);
    }
    fclose(f);
    fprintf(stderr, "[SETTINGS] %s: %d setting%s\n", s_path, s_n, s_n == 1 ? "" : "s");
}

static void mkdirs(const char *path)
{
    char dir[512];

    snprintf(dir, sizeof dir, "%s", path);
    for (char *p = dir + 1; *p; p++) {
        if (*p != '/')
            continue;
        *p = 0;
        if (mkdir(dir, 0777) != 0 && errno != EEXIST)
            return;
        *p = '/';
    }
}

/* With s_mu held. */
static void save(void)
{
    char tmp[540];
    FILE *f;

    settings_path();
    if (!s_path[0])
        return;
    mkdirs(s_path);
    snprintf(tmp, sizeof tmp, "%s.new", s_path);
    if (!(f = fopen(tmp, "w"))) {
        fprintf(stderr, "[SETTINGS] cannot write %s\n", tmp);
        return;
    }
    fprintf(f, "# San Andreas settings: written by the in-game settings overlay\n");
    for (int i = 0; i < s_n; i++)
        fprintf(f, "%s = \"%s\"\n", s_set[i].name, s_set[i].value);
    if (fclose(f) != 0 || rename(tmp, s_path) != 0)
        fprintf(stderr, "[SETTINGS] cannot write %s\n", s_path);
}

const char *gta_setting(const char *name, char *buf, size_t n)
{
    const char *e;
    int i;

    pthread_mutex_lock(&s_mu);
    i = find(name);
    if (i >= 0 && s_set[i].applies) {
        snprintf(buf, n, "%s", s_set[i].value);
        pthread_mutex_unlock(&s_mu);
        return buf;
    }
    pthread_mutex_unlock(&s_mu);
    e = getenv(name);
    if (!e)
        return NULL;
    snprintf(buf, n, "%s", e);
    return buf;
}

int gta_setting_int(const char *name, int fallback)
{
    char buf[48];
    const char *v = gta_setting(name, buf, sizeof buf);
    char *end;
    long x;

    if (!v || !*v)
        return fallback;
    x = strtol(v, &end, 10);
    return end == v ? fallback : (int)x;
}

void gta_setting_set(const char *name, const char *value)
{
    pthread_mutex_lock(&s_mu);
    put(name, value, 1);
    save();
    __atomic_add_fetch(&s_gen, 1u, __ATOMIC_RELEASE);
    pthread_mutex_unlock(&s_mu);
    fprintf(stderr, "[SETTINGS] %s = %s\n", name, value);
}

unsigned gta_settings_gen(void)
{
    return __atomic_load_n(&s_gen, __ATOMIC_ACQUIRE);
}
