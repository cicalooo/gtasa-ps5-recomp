/*
 * Host test of src/gta_mods.c: builds a mods folder (two mods sharing a
 * file, one switched off, a texture pack with pack.toml) and checks which
 * file each Xbox path reads and the packs' order. Usage: mods_test DIR
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "gta_mods.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } else { printf("ok    "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static char root[1024];

static void put(const char *rel, const char *text)
{
    char path[1400], *p;
    FILE *f;
    snprintf(path, sizeof path, "%s/%s", root, rel);
    for (p = path + strlen(root) + 1; (p = strchr(p, '/')); p++) {
        *p = 0;
        mkdir(path, 0777);
        *p = '/';
    }
    f = fopen(path, "w");
    if (f) {
        fputs(text, f);
        fclose(f);
    }
}

/* What an open of xbox_path reads: the mod's file's content, or "game". */
static const char *reads(const char *xbox_path)
{
    static char text[256];
    char host[1400] = "game";
    FILE *f;
    if (!xbox_FileOverlay(xbox_path, host, sizeof host))
        return "game";
    f = fopen(host, "r");
    if (!f)
        return "unreadable";
    text[fread(text, 1, sizeof text - 1, f)] = 0;
    fclose(f);
    return text;
}

int main(int argc, char **argv)
{
    struct nv2a_texpack_src packs[8];
    unsigned n;

    if (argc < 2)
        return 2;
    snprintf(root, sizeof root, "%s/mods", argv[1]);
    mkdir(argv[1], 0777);
    mkdir(root, 0777);
    put("20-text/Text/American.gxt", "20 text");
    put("20-text/models/hud.txd", "20 hud");
    put("10-hud/MODELS/HUD.TXD", "10 hud");
    put("10-hud/textures/0123456789abcdef.png", "png");
    put("10-hud/textures/pack.toml", "# test\nalpha = \"original\"\n");
    put("30-plain/textures/fedcba9876543210.png", "png");
    put("_off/data/timecyc.dat", "off");
    put(".hidden/data/timecyc.dat", "hidden");
    put("loose-file.txt", "not a mod");
    setenv("GTASA_MODS_DIR", root, 1);
    gta_mods_init();

    CHECK(!strcmp(reads("d:\\TEXT\\AMERICAN.GXT"), "20 text"), "a mod's file, any case");
    CHECK(!strcmp(reads("D:\\text\\american.gxt"), "20 text"), "the drive letter in either case");
    CHECK(!strcmp(reads("d:\\MODELS\\HUD.TXD"), "10 hud"), "two mods: the first in name order");
    CHECK(!strcmp(reads("d:\\MODELS\\\\HUD.TXD"), "10 hud"), "a doubled separator");
    CHECK(!strcmp(reads("\\Device\\CdRom0\\models\\hud.txd"), "10 hud"), "the device path");
    CHECK(!strcmp(reads("d:\\DATA\\TIMECYC.DAT"), "game"), "folders starting _ or . are off");
    CHECK(!strcmp(reads("d:\\MODELS\\FONTS.TXD"), "game"), "a file no mod has");
    CHECK(!strcmp(reads("u:\\models\\hud.txd"), "game"), "another drive (saves) never");
    CHECK(!strcmp(reads("d:\\textures\\pack.toml"), "game"), "a mod's textures/ is not game files");
    n = gta_mods_texpacks(packs, 8);
    CHECK(n == 2, "two texture packs (%u)", n);
    CHECK(n == 2 && !strcmp(packs[0].name, "10-hud") && packs[0].alpha == NV2A_TEXPACK_ALPHA_ORIGINAL,
          "10-hud first, alpha original from pack.toml");
    CHECK(n == 2 && !strcmp(packs[1].name, "30-plain") && packs[1].alpha == NV2A_TEXPACK_ALPHA_AUTO,
          "30-plain second, alpha auto");
    CHECK(n == 2 && strstr(packs[0].dir, "/10-hud/textures"), "its folder: %s", n ? packs[0].dir : "");
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
