// SPDX-License-Identifier: GPL-2.0-only
//
// TTR NX2 (unofficial) - unit test of gx/nat.c as the project patches it
// (runtime/patches, 0019): with frames queued for the kernel and a kernel
// that takes none (its receive ring full), nat_poll() must wait before it
// says "RX" again, not answer at once. It answered at once, and on the
// console LKL's virtio-net thread then ran without end at 0x2C: the
// kernel's thread that refills the ring never ran, and every download
// stopped (docs/hardware/phase-09-20261202-handheld.md, run 4). Built by
// tests/unit/test_nat_c.py with the host compiler.
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <lkl_host.h>
#include "nat.h"

static int failures, checks;
#define CHECK(cond, ...)                                                    \
	do {                                                                \
		checks++;                                                   \
		if (!(cond)) {                                              \
			failures++;                                         \
			printf("FAIL %s:%d: ", __FILE__, __LINE__);         \
			printf(__VA_ARGS__);                                \
			printf("\n");                                       \
		}                                                           \
	} while (0)

// ---- the host side nat.c calls ----
static char last_log[512];

void host_log(const char *fmt, ...);
void host_log(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(last_log, sizeof(last_log), fmt, ap);
	va_end(ap);
}

void host_net_out(int proto, uint32_t remote, uint16_t port);
void host_net_out(int proto, uint32_t remote, uint16_t port)
{
	(void)proto;
	(void)remote;
	(void)port;
}

void nat_report(void);

static double now_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1e3 + ts.tv_nsec / 1e6;
}

// An ARP request from the guest for the gateway: the device answers with
// one frame queued for the kernel, with no socket on the host.
static void ask_arp(struct lkl_netdev *nd, const uint8_t mac[6])
{
	uint8_t f[42] = { 0 };
	struct iovec iov = { f, sizeof(f) };

	memset(f, 0xff, 6);
	memcpy(f + 6, mac, 6);
	f[12] = 0x08, f[13] = 0x06;
	f[14] = 0, f[15] = 1;               // Ethernet
	f[16] = 0x08, f[17] = 0x00;         // IPv4
	f[18] = 6, f[19] = 4;
	f[20] = 0, f[21] = 1;               // a request
	memcpy(f + 22, mac, 6);
	f[28] = 10, f[29] = 0, f[30] = 2, f[31] = 15;   // NAT_GUEST
	f[38] = 10, f[39] = 0, f[40] = 2, f[41] = 2;    // NAT_GATEWAY
	nd->ops->tx(nd, &iov, 1);
}

int main(void)
{
	uint8_t mac[6], buf[2048];
	struct iovec iov = { buf, sizeof(buf) };
	struct lkl_netdev *nd = nat_create(0x08080808u, 0, mac);
	double t;
	int r, said = 0;

	CHECK(nd != NULL, "nat_create");
	if (!nd)
		return 1;
	ask_arp(nd, mac);

	// The first time, at once.
	t = now_ms();
	r = nd->ops->poll(nd);
	CHECK(r == LKL_DEV_NET_POLL_RX, "the first poll: %d", r);
	CHECK(now_ms() - t < 500, "the first poll took %.1f ms", now_ms() - t);

	// The kernel takes nothing, 50 times: each poll waits (at least 1 ms)
	// before it says "RX" again. Before the fix, 50 polls took microseconds.
	t = now_ms();
	for (int i = 0; i < 50; i++)
		said += nd->ops->poll(nd) == LKL_DEV_NET_POLL_RX;
	t = now_ms() - t;
	CHECK(said == 50, "the polls said RX %d times of 50", said);
	CHECK(t >= 45, "50 polls with a full ring took %.2f ms: the device's thread does not wait", t);
	printf("nat: 50 polls with a full ring took %.1f ms\n", t);

	nat_report();
	CHECK(strstr(last_log, " 50 waits for a full ring") != NULL, "the report: %s", last_log);

	// The kernel takes the frame: the ARP reply, 42 bytes.
	r = nd->ops->rx(nd, &iov, 1);
	CHECK(r == 42, "rx gave %d bytes", r);
	CHECK(buf[12] == 0x08 && buf[13] == 0x06 && buf[21] == 2, "not an ARP reply");

	// A new frame after progress: said at once, not after a wait.
	ask_arp(nd, mac);
	t = now_ms();
	r = nd->ops->poll(nd);
	CHECK(r == LKL_DEV_NET_POLL_RX, "the poll after progress: %d", r);
	nat_report();
	CHECK(strstr(last_log, " 50 waits for a full ring") != NULL, "no wait after progress: %s", last_log);

	nd->ops->free(nd);
	printf("test_nat: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
