/*
 * Host test of src/hostui/texpack_host.c: the PNG reader against the files
 * tests/texpack_pngs.py writes (every colour type and depth, tRNS, the five
 * filters, Adam7), the writer read back, and the replacement's levels and
 * alpha. Usage: texpack_test DIR (texpack_test.sh runs both).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nv2a_texpack.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

/* The toolkit's, which this test does not link. */
uint32_t nv2a_texpack_level_dim(uint32_t d, uint32_t level)
{
    d = level >= 31 ? 0 : d >> level;
    return d ? d : 1;
}
size_t nv2a_texpack_level_bytes(uint32_t fmt, uint32_t w, uint32_t h)
{
    (void)fmt;
    return (size_t)w * h * 4;
}
static int cutout_calls;
int nv2a_texmip_cutout(uint32_t *texels, uint32_t w, uint32_t h, uint32_t levels, uint32_t cut)
{
    (void)texels; (void)w; (void)h; (void)levels; (void)cut;
    cutout_calls++;
    return 1;
}

static unsigned char *slurp(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    unsigned char *b;
    long len;
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    len = ftell(f);
    fseek(f, 0, SEEK_SET);
    b = malloc(len > 0 ? (size_t)len : 1);
    *n = fread(b, 1, (size_t)len, f);
    fclose(f);
    return b;
}

static void read_cases(const char *dir)
{
    char path[1200], name[64];
    int alpha;
    FILE *f;
    snprintf(path, sizeof path, "%s/cases.txt", dir);
    f = fopen(path, "r");
    CHECK(f != NULL, "no %s", path);
    if (!f)
        return;
    while (fscanf(f, "%63s %d", name, &alpha) == 2) {
        uint32_t w = 0, h = 0;
        int has = -1;
        size_t n = 0;
        unsigned char *want, *got;
        snprintf(path, sizeof path, "%s/%s.png", dir, name);
        got = nv2a_texpack_png_read(path, &w, &h, &has);
        snprintf(path, sizeof path, "%s/%s.bgra", dir, name);
        want = slurp(path, &n);
        CHECK(got != NULL, "%s: not read", name);
        if (got && want) {
            CHECK(n == (size_t)w * h * 4, "%s: %ux%u, want %zu bytes", name, w, h, n);
            CHECK(n == (size_t)w * h * 4 && !memcmp(got, want, n), "%s: pixels differ", name);
            CHECK(has == alpha, "%s: has_alpha %d, want %d", name, has, alpha);
        }
        printf("%-12s %ux%u alpha %d%s\n", name, w, h, has, got && want && !memcmp(got, want, n) ? "" : "  WRONG");
        free(got);
        free(want);
    }
    fclose(f);
}

static void write_back(const char *dir)
{
    enum { W = 37, H = 21 };
    unsigned char px[W * H * 4], *got;
    char path[1200];
    uint32_t w, h, i;
    int has;
    for (i = 0; i < sizeof px; i++)
        px[i] = (unsigned char)(i * 131u + (i >> 7));
    snprintf(path, sizeof path, "%s/written.png", dir);
    CHECK(nv2a_texpack_png_write(path, px, W, H) == 1, "write failed");
    got = nv2a_texpack_png_read(path, &w, &h, &has);
    CHECK(got && w == W && h == H && has && !memcmp(got, px, sizeof px), "write then read differs");
    free(got);
    snprintf(path, sizeof path, "%s/nothing-here.png", dir);
    CHECK(nv2a_texpack_png_read(path, &w, &h, &has) == NULL, "a missing file read");
    snprintf(path, sizeof path, "%s/cases.txt", dir);
    CHECK(nv2a_texpack_png_read(path, &w, &h, &has) == NULL, "a text file read as a PNG");
}

static void build(void)
{
    struct nv2a_texpack_img img;
    unsigned char *px = malloc(128 * 64 * 4), title_alpha[32 * 16];
    uint32_t i;

    CHECK(nv2a_texpack_add_levels(128, 128, 32, 32) == 2, "4x is 2 levels");
    CHECK(nv2a_texpack_add_levels(128, 64, 32, 32) == 2, "4x by 2x takes the larger");
    CHECK(nv2a_texpack_add_levels(48, 48, 32, 32) == 1, "1.5x rounds to 1");
    CHECK(nv2a_texpack_add_levels(16, 16, 32, 32) == 0, "smaller adds none");
    CHECK(nv2a_texpack_levels(128, 128, 1, 2) == 3, "one title level + 2");
    CHECK(nv2a_texpack_levels(128, 128, 6, 2) == 8, "6 + 2 = 8 = the whole chain");
    CHECK(nv2a_texpack_levels(128, 128, 9, 2) == 8, "never past the chain");

    /* PNG alpha kept (mode png), levels 1 + 2, the box means */
    for (i = 0; i < 128 * 64; i++) {
        px[i * 4] = (unsigned char)(i & 1 ? 200 : 100);
        px[i * 4 + 1] = 10; px[i * 4 + 2] = 20; px[i * 4 + 3] = (unsigned char)(i & 1 ? 0 : 255);
    }
    CHECK(nv2a_texpack_build(px, 128, 64, 1, NV2A_TEXPACK_ALPHA_PNG, NULL, 32, 16, 1, 0,
                             NV2A_TEXPACK_FMT_BC3, &img) == 1, "build");
    CHECK(img.w == 128 && img.h == 64 && img.levels == 3 && img.add == 2
          && img.fmt == NV2A_TEXPACK_FMT_BGRA8, "%ux%u %u levels add %u fmt %u", img.w, img.h,
          img.levels, img.add, img.fmt);
    CHECK(img.bytes == (128 * 64 + 64 * 32 + 32 * 16) * 4u, "bytes %zu", img.bytes);
    CHECK(img.data[3] == 255 && img.data[7] == 0, "level 0 alpha kept");
    {
        const unsigned char *l1 = img.data + 128 * 64 * 4;
        CHECK(l1[0] == 150 && l1[3] == 128, "level 1 mean: %u %u", l1[0], l1[3]);
    }
    nv2a_texpack_img_free(&img);
    CHECK(img.data == NULL, "freed");

    /* auto without file alpha: the title's, scaled 32x16 -> 128x64 */
    for (i = 0; i < 32 * 16; i++)
        title_alpha[i] = (unsigned char)((i % 32) < 16 ? 0 : 255);
    for (i = 0; i < 128 * 64; i++)
        px[i * 4 + 3] = 77;
    CHECK(nv2a_texpack_build(px, 128, 64, 0, NV2A_TEXPACK_ALPHA_AUTO, title_alpha, 32, 16, 1, 0,
                             NV2A_TEXPACK_FMT_BGRA8, &img) == 1, "build auto");
    CHECK(img.data[3] == 0 && img.data[127 * 4 + 3] == 255, "title alpha scaled: %u %u",
          img.data[3], img.data[127 * 4 + 3]);
    nv2a_texpack_img_free(&img);
    /* auto without file alpha or title alpha: opaque */
    CHECK(nv2a_texpack_build(px, 128, 64, 0, NV2A_TEXPACK_ALPHA_AUTO, NULL, 32, 16, 1, 0,
                             NV2A_TEXPACK_FMT_BGRA8, &img) == 1 && img.data[3] == 255, "opaque");
    nv2a_texpack_img_free(&img);
    /* an alpha-tested draw: the toolkit's coverage-kept levels */
    cutout_calls = 0;
    CHECK(nv2a_texpack_build(px, 128, 64, 1, NV2A_TEXPACK_ALPHA_PNG, NULL, 32, 16, 1, 1 + 128,
                             NV2A_TEXPACK_FMT_BGRA8, &img) == 1 && cutout_calls == 1, "cutout");
    nv2a_texpack_img_free(&img);
    free(px);
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: %s DIR\n", argv[0]);
        return 2;
    }
    read_cases(argv[1]);
    write_back(argv[1]);
    build();
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
