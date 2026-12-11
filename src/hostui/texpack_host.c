/*
 * texpack_host.c - the texture packs' host half for the toolkit's Vulkan host
 *
 * The toolkit indexes packs (folders of PNG files named by a texture's hash,
 * nv2a_texpack.h) and its Vulkan backend swaps a replacement in, but the
 * Vulkan host stubs the part that reads a PNG and makes the levels
 * (nv2a_vk_host.c; patch 0023 makes the stubs weak). These are that part:
 *
 *   nv2a_texpack_png_read   PNG -> BGRA8: every colour type, bit depths 1 to
 *                           16, tRNS, Adam7; zlib inflates
 *   nv2a_texpack_png_write  BGRA8 -> RGBA PNG (RECOMP_DEBUG=texrep_dump)
 *   nv2a_texpack_build      the alpha merge (pack.toml's alpha modes), the
 *                           levels (a 2x2 box, every channel on its own;
 *                           coverage-kept alpha for alpha-tested draws by the
 *                           toolkit's nv2a_texmip_cutout), always BGRA8
 *
 * BGRA8 only: no BC compression, so a large pack costs 4 bytes a texel on
 * the graphics card (the backend's cap still bounds it). Used by the
 * PlayStation button prompts (assets/textures/ps-buttons) and mods.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <zlib.h>

#include "nv2a_texpack.h"
#include "nv2a_texmip.h"

/* ── PNG reading ──────────────────────────────────────────────────────── */

#define PNG_MAX_FILE (256u << 20)

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static uint8_t *file_read(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    uint8_t *b = NULL;
    long len;
    if (!f)
        return NULL;
    if (fseek(f, 0, SEEK_END) == 0 && (len = ftell(f)) > 0 && (unsigned long)len <= PNG_MAX_FILE
            && fseek(f, 0, SEEK_SET) == 0 && (b = malloc((size_t)len))
            && fread(b, 1, (size_t)len, f) != (size_t)len) {
        free(b);
        b = NULL;
    }
    if (b)
        *n = (size_t)len;
    fclose(f);
    return b;
}

static int paeth(int a, int b, int c)
{
    int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
    return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

/* One pass's rows in place: rows of 1 + stride bytes, filter byte first. */
static int unfilter(uint8_t *d, uint32_t rows, size_t stride, unsigned bpp)
{
    uint32_t y;
    for (y = 0; y < rows; y++) {
        uint8_t *row = d + (size_t)y * (stride + 1), *cur = row + 1;
        const uint8_t *up = y ? row - stride : NULL;   /* the previous row's bytes */
        size_t i;
        switch (row[0]) {
        case 0: break;
        case 1: for (i = bpp; i < stride; i++) cur[i] += cur[i - bpp]; break;
        case 2: if (up) for (i = 0; i < stride; i++) cur[i] += up[i]; break;
        case 3:
            for (i = 0; i < stride; i++)
                cur[i] += (uint8_t)(((i >= bpp ? cur[i - bpp] : 0) + (up ? up[i] : 0)) >> 1);
            break;
        case 4:
            for (i = 0; i < stride; i++)
                cur[i] += (uint8_t)paeth(i >= bpp ? cur[i - bpp] : 0, up ? up[i] : 0,
                                         i >= bpp && up ? up[i - bpp] : 0);
            break;
        default:
            return 0;
        }
    }
    return 1;
}

struct png_info {
    uint32_t w, h;
    unsigned depth, ctype, channels, bits;   /* bits a pixel */
    uint8_t  pal[256][4];
    unsigned pal_n;
    int      trns;                           /* a tRNS chunk (any type) */
    uint16_t key[3];                         /* gray / RGB transparent colour */
};

/* Sample k (a channel of a pixel) of a row of the image's depth. */
static unsigned sample(const uint8_t *row, size_t k, unsigned depth)
{
    switch (depth) {
    case 16: return (unsigned)row[2 * k] << 8 | row[2 * k + 1];
    case 8:  return row[k];
    default: {
        size_t bit = k * depth;
        return (row[bit >> 3] >> (8 - depth - (bit & 7))) & ((1u << depth) - 1);
    }
    }
}

static void put_pixel(const struct png_info *p, const uint8_t *row, uint32_t x, uint8_t *o)
{
    unsigned d = p->depth, c = p->channels, v[4] = { 0, 0, 0, 0 }, i;
    unsigned max = (1u << d) - 1;
    uint8_t r, g, b, a = 255;
    for (i = 0; i < c; i++)
        v[i] = sample(row, (size_t)x * c + i, d);
#define TO8(s) (uint8_t)(d == 16 ? (s) >> 8 : d == 8 ? (s) : (s) * 255u / max)
    switch (p->ctype) {
    case 3:
        if (v[0] >= p->pal_n) { r = g = b = 0; a = 255; break; }
        r = p->pal[v[0]][0]; g = p->pal[v[0]][1]; b = p->pal[v[0]][2]; a = p->pal[v[0]][3];
        break;
    case 0:
        r = g = b = TO8(v[0]);
        if (p->trns && v[0] == p->key[0])
            a = 0;
        break;
    case 2:
        r = TO8(v[0]); g = TO8(v[1]); b = TO8(v[2]);
        if (p->trns && v[0] == p->key[0] && v[1] == p->key[1] && v[2] == p->key[2])
            a = 0;
        break;
    case 4:
        r = g = b = TO8(v[0]); a = TO8(v[1]);
        break;
    default:
        r = TO8(v[0]); g = TO8(v[1]); b = TO8(v[2]); a = TO8(v[3]);
        break;
    }
#undef TO8
    o[0] = b; o[1] = g; o[2] = r; o[3] = a;
}

/* Adam7: the passes' first pixel and step, x then y. */
static const uint8_t adam7[7][4] = {
    { 0, 8, 0, 8 }, { 4, 8, 0, 8 }, { 0, 4, 4, 8 }, { 2, 4, 0, 4 },
    { 0, 2, 2, 4 }, { 1, 2, 0, 2 }, { 0, 1, 1, 2 },
};

static uint32_t pass_dim(uint32_t d, unsigned first, unsigned step)
{
    return d > first ? (d - first + step - 1) / step : 0;
}

static size_t row_bytes(const struct png_info *p, uint32_t w)
{
    return ((size_t)w * p->bits + 7) / 8;
}

uint8_t *nv2a_texpack_png_read(const char *path, uint32_t *w, uint32_t *h, int *has_alpha)
{
    static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' };
    struct png_info p;
    size_t n = 0, off = 8, zn = 0, zcap = 0, raw_n = 0;
    uint8_t *f = file_read(path, &n), *z = NULL, *raw = NULL, *out = NULL;
    unsigned interlace = 0, passes, pass, i;
    int ihdr = 0, ok = 0;

    memset(&p, 0, sizeof p);
    if (!f || n < 8 || memcmp(f, sig, 8))
        goto done;
    while (off + 12 <= n) {
        uint32_t len = be32(f + off);
        const uint8_t *type = f + off + 4, *d = f + off + 8;
        if (len > n - off - 12)
            goto done;
        if (!memcmp(type, "IHDR", 4) && len >= 13) {
            p.w = be32(d); p.h = be32(d + 4); p.depth = d[8]; p.ctype = d[9];
            interlace = d[12];
            if (d[10] || d[11] || interlace > 1)
                goto done;
            ihdr = 1;
        } else if (!memcmp(type, "PLTE", 4)) {
            p.pal_n = len / 3 > 256 ? 256 : len / 3;
            for (i = 0; i < p.pal_n; i++) {
                p.pal[i][0] = d[3 * i]; p.pal[i][1] = d[3 * i + 1]; p.pal[i][2] = d[3 * i + 2];
                p.pal[i][3] = 255;
            }
        } else if (!memcmp(type, "tRNS", 4)) {
            p.trns = 1;
            if (p.ctype == 3)
                for (i = 0; i < len && i < 256; i++)
                    p.pal[i][3] = d[i];
            else if (p.ctype == 0 && len >= 2)
                p.key[0] = (uint16_t)(d[0] << 8 | d[1]);
            else if (p.ctype == 2 && len >= 6)
                for (i = 0; i < 3; i++)
                    p.key[i] = (uint16_t)(d[2 * i] << 8 | d[2 * i + 1]);
        } else if (!memcmp(type, "IDAT", 4)) {
            if (zn + len > zcap) {
                size_t cap = (zn + len) * 2;
                uint8_t *nz = realloc(z, cap);
                if (!nz)
                    goto done;
                z = nz;
                zcap = cap;
            }
            memcpy(z + zn, d, len);
            zn += len;
        } else if (!memcmp(type, "IEND", 4)) {
            break;
        }
        off += 12 + (size_t)len;
    }
    if (!ihdr || !z || !p.w || !p.h || p.w > NV2A_TEXPACK_MAX_SIDE || p.h > NV2A_TEXPACK_MAX_SIDE)
        goto done;
    switch (p.ctype) {
    case 0: p.channels = 1; ok = p.depth == 1 || p.depth == 2 || p.depth == 4 || p.depth == 8 || p.depth == 16; break;
    case 3: p.channels = 1; ok = (p.depth == 1 || p.depth == 2 || p.depth == 4 || p.depth == 8) && p.pal_n; break;
    case 2: p.channels = 3; ok = p.depth == 8 || p.depth == 16; break;
    case 4: p.channels = 2; ok = p.depth == 8 || p.depth == 16; break;
    case 6: p.channels = 4; ok = p.depth == 8 || p.depth == 16; break;
    default: ok = 0;
    }
    if (!ok)
        goto done;
    ok = 0;
    p.bits = p.channels * p.depth;
    passes = interlace ? 7 : 1;
    for (pass = 0; pass < passes; pass++) {
        uint32_t pw = interlace ? pass_dim(p.w, adam7[pass][0], adam7[pass][1]) : p.w;
        uint32_t ph = interlace ? pass_dim(p.h, adam7[pass][2], adam7[pass][3]) : p.h;
        if (pw && ph)
            raw_n += (size_t)ph * (row_bytes(&p, pw) + 1);
    }
    raw = malloc(raw_n ? raw_n : 1);
    out = malloc((size_t)p.w * p.h * 4);
    if (!raw || !out)
        goto done;
    {
        uLongf got = (uLongf)raw_n;
        if (uncompress(raw, &got, z, (uLong)zn) != Z_OK || got != raw_n)
            goto done;
    }
    {
        size_t at = 0;
        unsigned bpp = p.bits >= 8 ? p.bits / 8 : 1;
        for (pass = 0; pass < passes; pass++) {
            uint32_t x0 = interlace ? adam7[pass][0] : 0, xs = interlace ? adam7[pass][1] : 1;
            uint32_t y0 = interlace ? adam7[pass][2] : 0, ys = interlace ? adam7[pass][3] : 1;
            uint32_t pw = interlace ? pass_dim(p.w, x0, xs) : p.w;
            uint32_t ph = interlace ? pass_dim(p.h, y0, ys) : p.h;
            size_t stride = row_bytes(&p, pw);
            uint32_t x, y;
            if (!pw || !ph)
                continue;
            if (!unfilter(raw + at, ph, stride, bpp))
                goto done;
            for (y = 0; y < ph; y++) {
                const uint8_t *row = raw + at + (size_t)y * (stride + 1) + 1;
                for (x = 0; x < pw; x++)
                    put_pixel(&p, row, x, out + (((size_t)(y0 + y * ys) * p.w) + x0 + x * xs) * 4);
            }
            at += (size_t)ph * (stride + 1);
        }
    }
    *w = p.w;
    *h = p.h;
    *has_alpha = p.ctype == 4 || p.ctype == 6 || p.trns;
    ok = 1;
done:
    free(f);
    free(z);
    free(raw);
    if (!ok) {
        free(out);
        out = NULL;
    }
    return out;
}

/* ── PNG writing ──────────────────────────────────────────────────────── */

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}

static int chunk(FILE *f, const char *type, const uint8_t *d, uint32_t len)
{
    uint8_t hdr[8], crc[4];
    uLong c = crc32(0, (const Bytef *)type, 4);
    put32(hdr, len);
    memcpy(hdr + 4, type, 4);
    if (len)
        c = crc32(c, d, len);
    put32(crc, (uint32_t)c);
    return fwrite(hdr, 1, 8, f) == 8 && (!len || fwrite(d, 1, len, f) == len)
        && fwrite(crc, 1, 4, f) == 4;
}

int nv2a_texpack_png_write(const char *path, const uint8_t *bgra, uint32_t w, uint32_t h)
{
    static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' };
    size_t stride = (size_t)w * 4 + 1, raw_n = stride * h, i;
    uint8_t ihdr[13], *raw, *z;
    uLongf zn;
    FILE *f;
    uint32_t y, x;
    int ok;

    if (!bgra || !w || !h || w > NV2A_TEXPACK_MAX_SIDE || h > NV2A_TEXPACK_MAX_SIDE)
        return 0;
    raw = malloc(raw_n);
    zn = compressBound((uLong)raw_n);
    z = malloc(zn);
    if (!raw || !z) {
        free(raw);
        free(z);
        return 0;
    }
    for (y = 0; y < h; y++) {
        uint8_t *row = raw + (size_t)y * stride;
        const uint8_t *s = bgra + (size_t)y * w * 4;
        row[0] = 0;
        for (x = 0, i = 1; x < w; x++, i += 4) {
            row[i] = s[4 * x + 2]; row[i + 1] = s[4 * x + 1];
            row[i + 2] = s[4 * x]; row[i + 3] = s[4 * x + 3];
        }
    }
    ok = compress2(z, &zn, raw, (uLong)raw_n, 6) == Z_OK;
    free(raw);
    put32(ihdr, w);
    put32(ihdr + 4, h);
    ihdr[8] = 8; ihdr[9] = 6; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
    f = ok ? fopen(path, "wb") : NULL;
    ok = f && fwrite(sig, 1, 8, f) == 8 && chunk(f, "IHDR", ihdr, 13)
        && chunk(f, "IDAT", z, (uint32_t)zn) && chunk(f, "IEND", NULL, 0);
    if (f && fclose(f))
        ok = 0;
    if (f && !ok)
        remove(path);
    free(z);
    return ok;
}

/* ── the replacement ──────────────────────────────────────────────────── */

uint32_t nv2a_texpack_add_levels(uint32_t pw, uint32_t ph, uint32_t w, uint32_t h)
{
    double fx = w ? (double)pw / w : 1.0, fy = h ? (double)ph / h : 1.0;
    double f = fx > fy ? fx : fy;
    long l;
    if (f <= 1.0)
        return 0;
    l = lround(log2(f));
    return l > 0 ? (uint32_t)l : 0;
}

uint32_t nv2a_texpack_levels(uint32_t pw, uint32_t ph, uint32_t levels, uint32_t add)
{
    uint32_t m = pw > ph ? pw : ph, chain = 1, want = (levels ? levels : 1) + add;
    while (m > 1) {
        m >>= 1;
        chain++;
    }
    return want < chain ? want : chain;
}

void nv2a_texpack_alpha_scale(const uint8_t *alpha, uint32_t ow, uint32_t oh, uint8_t *dst,
                              uint32_t pw, uint32_t ph)
{
    uint32_t x, y;
    for (y = 0; y < ph; y++) {
        float sy = ((float)y + 0.5f) * (float)oh / (float)ph - 0.5f;
        int y0 = (int)floorf(sy), y1 = y0 + 1;
        float fy = sy - (float)y0;
        if (y0 < 0) y0 = 0;
        if (y1 > (int)oh - 1) y1 = (int)oh - 1;
        if (y0 > (int)oh - 1) y0 = (int)oh - 1;
        for (x = 0; x < pw; x++) {
            float sx = ((float)x + 0.5f) * (float)ow / (float)pw - 0.5f;
            int x0 = (int)floorf(sx), x1 = x0 + 1;
            float fx = sx - (float)x0, a, b;
            if (x0 < 0) x0 = 0;
            if (x1 > (int)ow - 1) x1 = (int)ow - 1;
            if (x0 > (int)ow - 1) x0 = (int)ow - 1;
            a = alpha[(size_t)y0 * ow + x0] + (alpha[(size_t)y0 * ow + x1] - alpha[(size_t)y0 * ow + x0]) * fx;
            b = alpha[(size_t)y1 * ow + x0] + (alpha[(size_t)y1 * ow + x1] - alpha[(size_t)y1 * ow + x0]) * fx;
            dst[(size_t)y * pw + x] = (uint8_t)lrintf(a + (b - a) * fy);
        }
    }
}

/* One level from the one above: each texel the mean of its 2x2 (or 2x1,
 * 1x2 where a side is 1), every channel on its own, rounded. */
static void box_down(const uint8_t *s, uint32_t sw, uint32_t sh, uint8_t *d, uint32_t dw, uint32_t dh)
{
    uint32_t x, y, c;
    for (y = 0; y < dh; y++) {
        uint32_t ya = sh > 1 ? 2 * y : 0, yb = sh > 1 ? 2 * y + 1 : 0;
        if (yb >= sh) yb = sh - 1;
        for (x = 0; x < dw; x++) {
            uint32_t xa = sw > 1 ? 2 * x : 0, xb = sw > 1 ? 2 * x + 1 : 0;
            if (xb >= sw) xb = sw - 1;
            for (c = 0; c < 4; c++)
                d[((size_t)y * dw + x) * 4 + c] = (uint8_t)((s[((size_t)ya * sw + xa) * 4 + c]
                    + s[((size_t)ya * sw + xb) * 4 + c] + s[((size_t)yb * sw + xa) * 4 + c]
                    + s[((size_t)yb * sw + xb) * 4 + c] + 2) / 4);
        }
    }
}

int nv2a_texpack_build(uint8_t *pixels, uint32_t w, uint32_t h, int has_alpha, int mode,
                       const uint8_t *alpha, uint32_t ow, uint32_t oh, uint32_t olevels,
                       uint32_t cut, uint32_t fmt_hint, struct nv2a_texpack_img *out)
{
    size_t n = (size_t)w * h, bytes = 0, i;
    uint32_t add, levels, l;
    uint8_t *data, *lev;
    (void)fmt_hint;   /* BGRA8 whatever was asked: no compressor here */

    memset(out, 0, sizeof *out);
    if (!pixels || !w || !h || w > NV2A_TEXPACK_MAX_SIDE || h > NV2A_TEXPACK_MAX_SIDE)
        return 0;
    /* The alpha: the title's (scaled to the PNG) for "original", and for
     * "auto" when the file has none; the file's otherwise. */
    if (mode == NV2A_TEXPACK_ALPHA_ORIGINAL || (mode == NV2A_TEXPACK_ALPHA_AUTO && !has_alpha)) {
        if (alpha && ow && oh) {
            uint8_t *a = malloc(n);
            if (!a)
                return 0;
            nv2a_texpack_alpha_scale(alpha, ow, oh, a, w, h);
            for (i = 0; i < n; i++)
                pixels[i * 4 + 3] = a[i];
            free(a);
        } else {
            for (i = 0; i < n; i++)
                pixels[i * 4 + 3] = 255;
        }
    } else if (!has_alpha) {
        for (i = 0; i < n; i++)
            pixels[i * 4 + 3] = 255;
    }
    add = nv2a_texpack_add_levels(w, h, ow, oh);
    levels = nv2a_texpack_levels(w, h, olevels, add);
    bytes = n * 4;
    for (l = 1; l < levels; l++)
        bytes += nv2a_texpack_level_bytes(NV2A_TEXPACK_FMT_BGRA8, nv2a_texpack_level_dim(w, l),
                                          nv2a_texpack_level_dim(h, l));
    data = malloc(bytes);
    if (!data)
        return 0;
    memcpy(data, pixels, n * 4);
    lev = data;
    for (l = 1; l < levels; l++) {
        uint32_t sw = nv2a_texpack_level_dim(w, l - 1), sh = nv2a_texpack_level_dim(h, l - 1);
        uint8_t *next = lev + (size_t)sw * sh * 4;
        box_down(lev, sw, sh, next, nv2a_texpack_level_dim(w, l), nv2a_texpack_level_dim(h, l));
        lev = next;
    }
    if (cut && levels > 1)
        nv2a_texmip_cutout((uint32_t *)(void *)data, w, h, levels, cut);
    out->w = w;
    out->h = h;
    out->levels = levels;
    out->fmt = NV2A_TEXPACK_FMT_BGRA8;
    out->add = add;
    out->data = data;
    out->bytes = bytes;
    return 1;
}

void nv2a_texpack_img_free(struct nv2a_texpack_img *img)
{
    if (!img)
        return;
    free(img->data);
    memset(img, 0, sizeof *img);
}
