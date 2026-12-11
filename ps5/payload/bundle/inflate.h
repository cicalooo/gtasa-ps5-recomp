/*
 * GTA San Andreas (Xbox recomp) for the PlayStation 5 - a raw deflate
 * (RFC 1951) decoder for the bundle payload, streaming to a writer.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef GTASA_PS5_INFLATE_H
#define GTASA_PS5_INFLATE_H

#include <stddef.h>
#include <stdint.h>

/* Takes each piece of output in order; nonzero stops the decode. */
typedef int (*inflate_write_fn)(void *ctx, const uint8_t *data, size_t n);

/* Decodes the raw deflate stream in src[0, src_len) to write; 0 when it ends
 * cleanly within src, -1 on a damaged stream, a failed write or no memory.
 * *out_len (if given) gets the bytes written. */
int inflate_raw(const uint8_t *src, size_t src_len, inflate_write_fn write, void *ctx,
                uint64_t *out_len);

/* CRC-32 (the zip/zlib one), continued from crc (0 to start). */
uint32_t inflate_crc32(uint32_t crc, const uint8_t *data, size_t n);

#endif
