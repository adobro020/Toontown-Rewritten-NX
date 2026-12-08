// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - runtime/ext/netaddr.c (ADR 0028): the install's
// network card address is kept, made when absent or invalid, locally
// administered and unicast, and different between installs.
#define _DARWIN_C_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "netaddr.h"

static int failures;
#define CHECK(c)                                                              \
	do {                                                                  \
		if (!(c)) {                                                   \
			printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);   \
			failures++;                                           \
		}                                                             \
	} while (0)

static unsigned counter;

static void fake_random(void *buf, size_t len)
{
	unsigned char *b = buf;

	for (size_t i = 0; i < len; i++)
		b[i] = (unsigned char)(0x11 * (i + 1) + counter);
	counter += 0x40;
}

static void all_ones(void *buf, size_t len)
{
	memset(buf, 0xff, len);
}

// The first draw lands in 52:54:00 (after the bits are set), the next not.
static unsigned draws;

static void qemu_first(void *buf, size_t len)
{
	static const unsigned char qemu[6] = { 0x52, 0x54, 0x00, 1, 2, 3 };

	if (draws++ == 0)
		memcpy(buf, qemu, len);
	else
		memset(buf, 0x22, len);
}

static void write_file(const char *path, const char *text)
{
	FILE *f = fopen(path, "w");

	fputs(text, f);
	fclose(f);
}

int main(void)
{
	uint8_t a[6], b[6], c[6];
	char dir[] = "/tmp/netaddr-XXXXXX", path[64], text[18];

	// Parsing: the format, the bits.
	CHECK(!netaddr_parse("02:11:22:33:44:55", a) && a[0] == 0x02 && a[5] == 0x55);
	CHECK(!netaddr_parse("0a:bb:cc:dd:ee:ff\n", a) && a[0] == 0x0a);
	CHECK(!netaddr_parse("FE:00:00:00:00:01\r\n", a));
	CHECK(netaddr_parse("52:54:00:12:34:56", a));   // QEMU's default, gx's old constant
	CHECK(netaddr_parse("52:54:00:aa:bb:cc", a));   // QEMU's prefix
	CHECK(!netaddr_parse("52:54:01:aa:bb:cc", a));
	CHECK(netaddr_parse("03:11:22:33:44:55", a));   // multicast
	CHECK(netaddr_parse("00:00:00:00:00:00", a));
	CHECK(netaddr_parse("02:11:22:33:44", a));
	CHECK(netaddr_parse("02-11-22-33-44-55", a));
	CHECK(netaddr_parse("02:11:22:33:44:55x", a));
	CHECK(netaddr_parse("", a));
	CHECK(netaddr_parse(NULL, a));

	// Making: locally administered and unicast whatever the random bytes.
	netaddr_make(a, all_ones);
	CHECK((a[0] & 3) == 2);
	netaddr_format(a, text);
	CHECK(!strcmp(text, "fe:ff:ff:ff:ff:ff"));
	netaddr_make(a, qemu_first);
	CHECK(draws == 2 && a[0] == 0x22);

	// Keeping: made once, then the same; a fresh install, another.
	if (!mkdtemp(dir)) {
		perror("mkdtemp");
		return 1;
	}
	snprintf(path, sizeof(path), "%s/net-address", dir);
	CHECK(netaddr_get(path, a, fake_random) == NETADDR_MADE);
	CHECK((a[0] & 3) == 2);
	CHECK(netaddr_get(path, b, fake_random) == NETADDR_LOADED);
	CHECK(!memcmp(a, b, 6));
	unlink(path);
	CHECK(netaddr_get(path, c, fake_random) == NETADDR_MADE);
	CHECK(memcmp(a, c, 6));

	// An invalid file (QEMU's default written by hand): replaced.
	write_file(path, "52:54:00:12:34:56\n");
	CHECK(netaddr_get(path, a, fake_random) == NETADDR_MADE);
	CHECK((a[0] & 3) == 2);
	CHECK(netaddr_get(path, b, fake_random) == NETADDR_LOADED && !memcmp(a, b, 6));

	// No folder, or one that cannot be written: an address for this run.
	CHECK(netaddr_get(NULL, a, fake_random) == NETADDR_THIS_RUN && (a[0] & 3) == 2);
	snprintf(path, sizeof(path), "%s/missing/net-address", dir);
	CHECK(netaddr_get(path, a, fake_random) == NETADDR_THIS_RUN && (a[0] & 3) == 2);

	snprintf(path, sizeof(path), "%s/net-address", dir);
	unlink(path);
	rmdir(dir);
	printf("netaddr: %d failures\n", failures);
	return failures != 0;
}
