/*
 * GTA San Andreas (Xbox recomp) for the PlayStation 5 - a raw deflate
 * (RFC 1951) decoder for the bundle payload.
 *
 * Own code, written from the RFC. Huffman codes are decoded a bit at a time
 * against canonical code counts: slow next to zlib (some tens of MB/s), and
 * the bundle decodes about 100 MB once per new version. The output goes
 * through a buffer that keeps the last 32 KiB, the farthest a match reaches.
 *
 * SPDX-License-Identifier: MIT
 */
#include "inflate.h"

#include <stdlib.h>
#include <string.h>

#define MAX_BITS   15
#define MAX_LITLEN 288
#define MAX_DIST   30
#define WINDOW     32768u
#define OUT_CAP    (1u << 20)      /* the buffer: written out when full, but the window */

typedef struct {
    short count[MAX_BITS + 1];     /* codes of each length */
    short symbol[MAX_LITLEN];      /* symbols by code */
} huffman;

typedef struct {
    const uint8_t *in;
    size_t in_len, in_pos;
    uint32_t bits;                 /* unread bits, lowest first */
    int bit_count;
    int over;                      /* read past the end */
    uint8_t *out;
    size_t out_pos;                /* bytes in out */
    size_t out_written;            /* of them, already given to write */
    uint64_t total;                /* all output so far */
    inflate_write_fn write;
    void *ctx;
} state;

static int need(state *s, int n, uint32_t *value)
{
    while (s->bit_count < n) {
        if (s->in_pos >= s->in_len) {
            s->over = 1;
            return -1;
        }
        s->bits |= (uint32_t)s->in[s->in_pos++] << s->bit_count;
        s->bit_count += 8;
    }
    *value = s->bits & ((1u << n) - 1u);
    s->bits >>= n;
    s->bit_count -= n;
    return 0;
}

static int flush(state *s)
{
    if (s->out_pos > s->out_written) {
        if (s->write(s->ctx, s->out + s->out_written, s->out_pos - s->out_written) != 0)
            return -1;
        s->out_written = s->out_pos;
    }
    return 0;
}

/* Room for one more byte: a full buffer is written out and its last 32 KiB
 * moved to the front. */
static int room(state *s)
{
    if (s->out_pos < OUT_CAP)
        return 0;
    if (flush(s) != 0)
        return -1;
    memmove(s->out, s->out + s->out_pos - WINDOW, WINDOW);
    s->out_pos = s->out_written = WINDOW;
    return 0;
}

static int put(state *s, uint8_t byte)
{
    if (room(s) != 0)
        return -1;
    s->out[s->out_pos++] = byte;
    s->total++;
    return 0;
}

/* Canonical codes from code lengths. -1 when over-subscribed; an incomplete
 * code is allowed (a lone distance code), and its gaps fail in decode. */
static int build(huffman *h, const uint8_t *lengths, int n)
{
    short offsets[MAX_BITS + 1];
    int left = 1;

    memset(h->count, 0, sizeof h->count);
    for (int i = 0; i < n; i++)
        h->count[lengths[i]]++;
    if (h->count[0] == n)
        return 0;
    for (int len = 1; len <= MAX_BITS; len++) {
        left = (left << 1) - h->count[len];
        if (left < 0)
            return -1;
    }
    offsets[1] = 0;
    for (int len = 1; len < MAX_BITS; len++)
        offsets[len + 1] = (short)(offsets[len] + h->count[len]);
    for (int i = 0; i < n; i++)
        if (lengths[i])
            h->symbol[offsets[lengths[i]]++] = (short)i;
    return 0;
}

/* One symbol: codes are read most significant bit first. */
static int decode(state *s, const huffman *h)
{
    int code = 0, first = 0, index = 0;

    for (int len = 1; len <= MAX_BITS; len++) {
        uint32_t bit;
        if (need(s, 1, &bit) != 0)
            return -1;
        code |= (int)bit;
        int count = h->count[len];
        if (code - count < first)
            return h->symbol[index + (code - first)];
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    return -1;
}

static const short length_base[29] = {
    3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
    35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
static const short length_extra[29] = {
    0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
    3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
static const unsigned short dist_base[30] = {
    1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
    257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
static const short dist_extra[30] = {
    0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
    7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

static int codes(state *s, const huffman *lit, const huffman *dist)
{
    for (;;) {
        int symbol = decode(s, lit);
        uint32_t extra;

        if (symbol < 0)
            return -1;
        if (symbol < 256) {
            if (put(s, (uint8_t)symbol) != 0)
                return -1;
            continue;
        }
        if (symbol == 256)
            return 0;
        symbol -= 257;
        if (symbol >= 29 || need(s, length_extra[symbol], &extra) != 0)
            return -1;
        uint32_t length = (uint32_t)length_base[symbol] + extra;
        symbol = decode(s, dist);
        if (symbol < 0 || symbol >= 30 || need(s, dist_extra[symbol], &extra) != 0)
            return -1;
        uint32_t distance = dist_base[symbol] + extra;
        if (distance > s->total)
            return -1;
        while (length--) {
            if (room(s) != 0)
                return -1;
            s->out[s->out_pos] = s->out[s->out_pos - distance];
            s->out_pos++;
            s->total++;
        }
    }
}

static int stored(state *s)
{
    s->bits = 0;                   /* to the byte boundary */
    s->bit_count = 0;
    if (s->in_len - s->in_pos < 4)
        return -1;
    uint32_t len = (uint32_t)s->in[s->in_pos] | (uint32_t)s->in[s->in_pos + 1] << 8;
    uint32_t nlen = (uint32_t)s->in[s->in_pos + 2] | (uint32_t)s->in[s->in_pos + 3] << 8;
    s->in_pos += 4;
    if (len != (~nlen & 0xFFFFu) || s->in_len - s->in_pos < len)
        return -1;
    while (len--)
        if (put(s, s->in[s->in_pos++]) != 0)
            return -1;
    return 0;
}

static int fixed(state *s)
{
    static huffman lit, dist;
    static int built;

    if (!built) {
        uint8_t lengths[MAX_LITLEN];
        int i = 0;
        for (; i < 144; i++) lengths[i] = 8;
        for (; i < 256; i++) lengths[i] = 9;
        for (; i < 280; i++) lengths[i] = 7;
        for (; i < 288; i++) lengths[i] = 8;
        build(&lit, lengths, 288);
        for (i = 0; i < MAX_DIST; i++) lengths[i] = 5;
        build(&dist, lengths, MAX_DIST);
        built = 1;
    }
    return codes(s, &lit, &dist);
}

static int dynamic(state *s)
{
    static const uint8_t order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
    uint8_t lengths[MAX_LITLEN + MAX_DIST];
    huffman lencode, lit, dist;
    uint32_t nlen, ndist, ncode, v;
    uint32_t index = 0;

    if (need(s, 5, &nlen) || need(s, 5, &ndist) || need(s, 4, &ncode))
        return -1;
    nlen += 257;
    ndist += 1;
    ncode += 4;
    if (nlen > 286 || ndist > 30)
        return -1;
    memset(lengths, 0, sizeof lengths);
    for (uint32_t i = 0; i < ncode; i++) {
        if (need(s, 3, &v) != 0)
            return -1;
        lengths[order[i]] = (uint8_t)v;
    }
    if (build(&lencode, lengths, 19) != 0)
        return -1;
    memset(lengths, 0, sizeof lengths);
    while (index < nlen + ndist) {
        int symbol = decode(s, &lencode);
        uint8_t len = 0;
        uint32_t repeat;

        if (symbol < 0)
            return -1;
        if (symbol < 16) {
            lengths[index++] = (uint8_t)symbol;
            continue;
        }
        if (symbol == 16) {
            if (index == 0 || need(s, 2, &repeat) != 0)
                return -1;
            len = lengths[index - 1];
            repeat += 3;
        } else if (symbol == 17) {
            if (need(s, 3, &repeat) != 0)
                return -1;
            repeat += 3;
        } else {
            if (need(s, 7, &repeat) != 0)
                return -1;
            repeat += 11;
        }
        if (index + repeat > nlen + ndist)
            return -1;
        while (repeat--)
            lengths[index++] = len;
    }
    if (lengths[256] == 0)         /* no end of block */
        return -1;
    if (build(&lit, lengths, (int)nlen) != 0 || build(&dist, lengths + nlen, (int)ndist) != 0)
        return -1;
    return codes(s, &lit, &dist);
}

int inflate_raw(const uint8_t *src, size_t src_len, inflate_write_fn write, void *ctx,
                uint64_t *out_len)
{
    state s;
    uint32_t last, type;
    int result = 0;

    memset(&s, 0, sizeof s);
    s.in = src;
    s.in_len = src_len;
    s.write = write;
    s.ctx = ctx;
    if (!(s.out = malloc(OUT_CAP)))
        return -1;
    do {
        if (need(&s, 1, &last) != 0 || need(&s, 2, &type) != 0) {
            result = -1;
            break;
        }
        switch (type) {
        case 0: result = stored(&s); break;
        case 1: result = fixed(&s); break;
        case 2: result = dynamic(&s); break;
        default: result = -1; break;
        }
    } while (result == 0 && !last);
    if (result == 0)
        result = flush(&s);
    if (out_len)
        *out_len = s.total;
    free(s.out);
    return result;
}

uint32_t inflate_crc32(uint32_t crc, const uint8_t *data, size_t n)
{
    static uint32_t table[256];
    static int made;

    if (!made) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++)
                c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        made = 1;
    }
    crc = ~crc;
    while (n--)
        crc = table[(crc ^ *data++) & 0xFFu] ^ (crc >> 8);
    return ~crc;
}
