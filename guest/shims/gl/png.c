// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the smallest PNG writer: RGBA8, deflate "stored"
// blocks (no compression), CRC-32 and Adler-32 computed here. For frame
// captures only (capture.c): no zlib in the guest's root.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "glshim.h"

static uint32_t crc_table[256];

static uint32_t crc(uint32_t c, const uint8_t *p, size_t n)
{
	if (!crc_table[1])
		for (uint32_t i = 0; i < 256; i++) {
			uint32_t v = i;

			for (int k = 0; k < 8; k++)
				v = v & 1 ? 0xedb88320u ^ (v >> 1) : v >> 1;
			crc_table[i] = v;
		}
	c = ~c;
	while (n--)
		c = crc_table[(c ^ *p++) & 0xff] ^ (c >> 8);
	return ~c;
}

static void be32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v >> 24);
	p[1] = (uint8_t)(v >> 16);
	p[2] = (uint8_t)(v >> 8);
	p[3] = (uint8_t)v;
}

static int chunk(FILE *f, const char *type, const uint8_t *data, size_t len)
{
	uint8_t head[8], tail[4];
	uint32_t c;

	be32(head, (uint32_t)len);
	memcpy(head + 4, type, 4);
	c = crc(0, head + 4, 4);
	c = crc(c, data, len);
	be32(tail, c);
	return fwrite(head, 8, 1, f) == 1 && (!len || fwrite(data, len, 1, f) == 1) && fwrite(tail, 4, 1, f) == 1
		       ? 0
		       : -1;
}

int nx2gl_write_png(const char *path, const uint8_t *rgba, int width, int height)
{
	static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' };
	size_t row = (size_t)width * 4 + 1, raw = row * height;
	size_t blocks = (raw + 65534) / 65535, len = 2 + raw + blocks * 5 + 4;
	uint8_t ihdr[13], *z = malloc(len), *o;
	uint32_t a = 1, b = 0;
	FILE *f;
	int rc;

	if (!z)
		return -1;
	be32(ihdr, (uint32_t)width);
	be32(ihdr + 4, (uint32_t)height);
	ihdr[8] = 8;    // bits per sample
	ihdr[9] = 6;    // RGBA
	ihdr[10] = ihdr[11] = ihdr[12] = 0;
	o = z;
	*o++ = 0x78;    // zlib: deflate, 32 KB window
	*o++ = 0x01;
	for (size_t done = 0, y = 0, x = 0; done < raw;) {
		size_t n = raw - done > 65535 ? 65535 : raw - done;

		*o++ = done + n == raw ? 1 : 0;   // the last block
		*o++ = (uint8_t)n;
		*o++ = (uint8_t)(n >> 8);
		*o++ = (uint8_t)~n;
		*o++ = (uint8_t)(~n >> 8);
		for (size_t i = 0; i < n; i++) {
			// Each row: filter byte 0, then the pixels.
			uint8_t v = x == 0 ? 0 : rgba[y * (row - 1) + x - 1];

			*o++ = v;
			a = (a + v) % 65521;
			b = (b + a) % 65521;
			if (++x == row) {
				x = 0;
				y++;
			}
		}
		done += n;
	}
	be32(o, (b << 16) | a);
	o += 4;
	f = fopen(path, "wb");
	if (!f) {
		free(z);
		return -1;
	}
	rc = fwrite(sig, 8, 1, f) == 1 && !chunk(f, "IHDR", ihdr, 13) && !chunk(f, "IDAT", z, (size_t)(o - z)) &&
			     !chunk(f, "IEND", NULL, 0)
		     ? 0
		     : -1;
	// On the card before anything else happens: the first console run's
	// capture was cut short, its end still in the kernel's cache when the
	// process was ended.
	if (fflush(f) || fsync(fileno(f)))
		rc = -1;
	if (fclose(f))
		rc = -1;
	free(z);
	return rc;
}
