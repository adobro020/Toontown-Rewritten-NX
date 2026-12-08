// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the guest network card's address, one per install
// (netaddr.h, ADR 0028).
#include <stdio.h>
#include <string.h>
#include "netaddr.h"

static int hex(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

static int valid(const uint8_t mac[6])
{
	// Locally administered (bit 1 set) and unicast (bit 0 clear), and not in
	// 52:54:00, the prefix QEMU and gx's old constant use: an install's
	// address must not look like that shared one.
	return (mac[0] & 3) == 2 && !(mac[0] == 0x52 && mac[1] == 0x54 && mac[2] == 0x00);
}

int netaddr_parse(const char *text, uint8_t mac[6])
{
	uint8_t m[6];

	if (!text)
		return -1;
	for (int i = 0; i < 6; i++) {
		int hi = hex(text[i * 3]), lo = hi < 0 ? -1 : hex(text[i * 3 + 1]);

		if (hi < 0 || lo < 0)
			return -1;
		if (i < 5 && text[i * 3 + 2] != ':')
			return -1;
		m[i] = (uint8_t)(hi << 4 | lo);
	}
	if (text[17] && text[17] != '\n' && !(text[17] == '\r' && text[18] == '\n'))
		return -1;
	if (!valid(m))
		return -1;
	memcpy(mac, m, 6);
	return 0;
}

void netaddr_format(const uint8_t mac[6], char out[18])
{
	snprintf(out, 18, "%02x:%02x:%02x:%02x:%02x:%02x", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

void netaddr_make(uint8_t mac[6], void (*random)(void *buf, size_t len))
{
	do {
		random(mac, 6);
		mac[0] = (uint8_t)((mac[0] & ~3u) | 2u);
	} while (!valid(mac));
}

enum netaddr_from netaddr_get(const char *path, uint8_t mac[6], void (*random)(void *buf, size_t len))
{
	char text[32] = "", line[18];
	FILE *f;

	if (path && (f = fopen(path, "r"))) {
		size_t n = fread(text, 1, sizeof(text) - 1, f);

		fclose(f);
		text[n] = 0;
		if (!netaddr_parse(text, mac))
			return NETADDR_LOADED;
	}
	netaddr_make(mac, random);
	if (!path || !(f = fopen(path, "w")))
		return NETADDR_THIS_RUN;
	netaddr_format(mac, line);
	// Flushed and closed before the network starts: a fault later must not
	// leave the next start a different address (C1).
	if (fprintf(f, "%s\n", line) != 18 || fflush(f)) {
		fclose(f);
		return NETADDR_THIS_RUN;
	}
	return fclose(f) ? NETADDR_THIS_RUN : NETADDR_MADE;
}
