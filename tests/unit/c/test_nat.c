// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - unit test of gx/nat.c as the project patches it
// (runtime/patches, 0019 and 0020): with frames queued for the kernel and a kernel
// that takes none (its receive ring full), nat_poll() must wait before it
// says "RX" again, not answer at once. It answered at once, and on the
// console LKL's virtio-net thread then ran without end at 0x2C: the
// kernel's thread that refills the ring never ran, and every download
// stopped (docs/hardware/phase-09-20261202-handheld.md, run 4). Built by
// tests/unit/test_nat_c.py with the host compiler.
//
// 0020: the connection lines. A TLS client hello's server name and DNS
// messages read as text, and one real connection through the device to a
// listener on this machine (the guest's 10.0.2.2) that answers with a TLS
// alert and closes: its two lines say where, which name, who closed, the
// record types each way and the alert's code (TTR's engine panicked on
// the console with nothing else to go by).
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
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
static char all_log[16384];

void host_log(const char *fmt, ...);
void host_log(const char *fmt, ...)
{
	va_list ap;
	size_t used = strlen(all_log);

	va_start(ap, fmt);
	vsnprintf(last_log, sizeof(last_log), fmt, ap);
	va_end(ap);
	if (used + strlen(last_log) + 1 < sizeof(all_log))
		strcat(all_log, last_log);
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

// ---- 0020: the parsers ----

// A TLS 1.2 record with a client hello asking for "api.example.test".
static size_t client_hello(uint8_t *p)
{
	static const char name[] = "api.example.test";
	size_t n = strlen(name), at = 0, hs, ext;

	p[at++] = 22, p[at++] = 3, p[at++] = 1, at += 2;          // record, length later
	p[at++] = 1, at += 3;                                     // client hello, length later
	hs = at;
	p[at++] = 3, p[at++] = 3;
	memset(p + at, 0x5a, 32), at += 32;                       // random
	p[at++] = 0;                                              // no session id
	p[at++] = 0, p[at++] = 2, p[at++] = 0x13, p[at++] = 0x01; // one suite
	p[at++] = 1, p[at++] = 0;                                 // no compression
	at += 2;                                                  // extensions, later
	ext = at;
	p[at++] = 0x00, p[at++] = 0x17, p[at++] = 0, p[at++] = 0; // extended master secret
	p[at++] = 0, p[at++] = 0;                                 // server name
	p[at++] = 0, p[at++] = (uint8_t)(n + 5);
	p[at++] = 0, p[at++] = (uint8_t)(n + 3);
	p[at++] = 0, p[at++] = 0, p[at++] = (uint8_t)n;
	memcpy(p + at, name, n), at += n;
	p[ext - 2] = (uint8_t)((at - ext) >> 8), p[ext - 1] = (uint8_t)(at - ext);
	p[hs - 3] = 0, p[hs - 2] = (uint8_t)((at - hs) >> 8), p[hs - 1] = (uint8_t)(at - hs);
	p[3] = (uint8_t)((at - 5) >> 8), p[4] = (uint8_t)(at - 5);
	return at;
}

static void test_parsers(void)
{
	uint8_t hello[256], m[512];
	char out[300];
	size_t n = client_hello(hello), at;
	static const uint8_t question[] = {
		0x12, 0x34, 0x01, 0x00, 0, 1, 0, 0, 0, 0, 0, 0,
		3, 'a', 'p', 'i', 7, 'e', 'x', 'a', 'm', 'p', 'l', 'e', 4, 't', 'e', 's', 't', 0,
		0, 1, 0, 1,
	};

	CHECK(nat_tls_name(hello, n, out, sizeof(out)) == 1 && !strcmp(out, "api.example.test"),
	      "the server name: \"%s\"", out);
	CHECK(nat_tls_name(hello, 40, out, sizeof(out)) == 0 && !out[0], "a cut hello: \"%s\"", out);
	hello[0] = 23;
	CHECK(nat_tls_name(hello, n, out, sizeof(out)) == 0, "not a handshake");

	CHECK(nat_dns_text(question, sizeof(question), out, sizeof(out)) == 1 &&
	      !strcmp(out, "asks for api.example.test (A)"), "the question: \"%s\"", out);

	// The answer: the question, a CNAME (compressed) and two addresses.
	memcpy(m, question, sizeof(question));
	m[2] = 0x81, m[3] = 0x80, m[7] = 3;
	at = sizeof(question);
	{
		static const uint8_t rest[] = {
			0xc0, 12, 0, 5, 0, 1, 0, 0, 0, 60, 0, 6, 3, 'c', 'd', 'n', 0xc0, 16,
			0xc0, 46, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4, 104, 18, 1, 2,
			0xc0, 46, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4, 172, 67, 3, 4,
		};
		memcpy(m + at, rest, sizeof(rest));
		at += sizeof(rest);
	}
	CHECK(nat_dns_text(m, at, out, sizeof(out)) == 1 &&
	      !strcmp(out, "api.example.test (A): 104.18.1.2 172.67.3.4 (and 1 other record(s))"),
	      "the answer: \"%s\"", out);
	m[3] = 0x83, m[7] = 0;
	CHECK(nat_dns_text(m, sizeof(question), out, sizeof(out)) == 1 &&
	      !strcmp(out, "api.example.test (A): no address (code 3, no such name)"),
	      "no such name: \"%s\"", out);
	m[12] = 60;   // a label longer than the message
	CHECK(nat_dns_text(m, sizeof(question), out, sizeof(out)) == 0 && !out[0], "malformed: \"%s\"", out);
}

// ---- 0020: one connection through the device ----

static const uint8_t *the_mac;

static void guest_tcp(struct lkl_netdev *nd, uint16_t port, uint32_t seq, uint32_t ack,
		      uint8_t flags, const uint8_t *data, size_t len)
{
	uint8_t f[1514] = { 0 };
	uint8_t *ip = f + 14, *tcp = ip + 20;
	struct iovec iov = { f, 54 + len };

	memset(f, 0x52, 6);
	memcpy(f + 6, the_mac, 6);
	f[12] = 0x08, f[13] = 0x00;
	ip[0] = 0x45;
	ip[2] = (uint8_t)((40 + len) >> 8), ip[3] = (uint8_t)(40 + len);
	ip[8] = 64, ip[9] = 6;
	ip[12] = 10, ip[13] = 0, ip[14] = 2, ip[15] = 15;
	ip[16] = 10, ip[17] = 0, ip[18] = 2, ip[19] = 2;      // the gateway: this machine
	tcp[0] = 0xa0, tcp[1] = 0x01;                          // from port 40961
	tcp[2] = (uint8_t)(port >> 8), tcp[3] = (uint8_t)port;
	for (int i = 0; i < 4; i++) {
		tcp[4 + i] = (uint8_t)(seq >> (24 - 8 * i));
		tcp[8 + i] = (uint8_t)(ack >> (24 - 8 * i));
	}
	tcp[12] = 5 << 4;
	tcp[13] = flags;
	tcp[14] = 0xff, tcp[15] = 0xff;
	if (len)
		memcpy(tcp + 20, data, len);
	nd->ops->tx(nd, &iov, 1);
}

// The device's next TCP segment for the guest; its flags and data length.
static const uint8_t *next_tcp(struct lkl_netdev *nd, uint8_t *buf, size_t *data_len)
{
	struct iovec iov = { buf, 2048 };

	for (;;) {
		int r = nd->ops->rx(nd, &iov, 1);

		if (r < 0) {
			nd->ops->poll(nd);
			continue;
		}
		if (r >= 54 && buf[12] == 0x08 && buf[23] == 6) {
			const uint8_t *tcp = buf + 34;

			*data_len = (size_t)r - 34 - (tcp[12] >> 4) * 4;
			return tcp;
		}
	}
}

static uint32_t get32be(const uint8_t *p)
{
	return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static void test_connection_lines(struct lkl_netdev *nd)
{
	struct sockaddr_in sa = { 0 };
	socklen_t sl = sizeof(sa);
	uint8_t buf[2048], hello[256];
	static const uint8_t alert[7] = { 21, 3, 3, 0, 2, 2, 40 };   // fatal, handshake failure
	const uint8_t *tcp;
	size_t len, n = client_hello(hello);
	uint32_t iss, gseq = 1000;
	int lfd = socket(AF_INET, SOCK_STREAM, 0), cfd;
	char want[128];
	ssize_t got = 0;

	sa.sin_family = AF_INET;
	sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	CHECK(lfd >= 0 && !bind(lfd, (struct sockaddr *)&sa, sizeof(sa)) && !listen(lfd, 1) &&
	      !getsockname(lfd, (struct sockaddr *)&sa, &sl), "a listener");
	all_log[0] = 0;

	guest_tcp(nd, ntohs(sa.sin_port), gseq, 0, 0x02, NULL, 0);          // SYN
	do
		tcp = next_tcp(nd, buf, &len);
	while (tcp[13] != 0x12);                                            // SYN-ACK
	iss = get32be(tcp + 4);
	gseq++;
	guest_tcp(nd, ntohs(sa.sin_port), gseq, iss + 1, 0x10, NULL, 0);     // ACK
	guest_tcp(nd, ntohs(sa.sin_port), gseq, iss + 1, 0x18, hello, n);    // the hello
	gseq += (uint32_t)n;

	cfd = accept(lfd, NULL, NULL);
	CHECK(cfd >= 0, "accept");
	while (got < (ssize_t)n) {
		ssize_t r = recv(cfd, buf + got, sizeof(buf) - (size_t)got, 0);

		if (r <= 0)
			break;
		got += r;
	}
	CHECK(got == (ssize_t)n && !memcmp(buf, hello, n), "the listener got %zd of %zu bytes", got, n);
	send(cfd, alert, sizeof(alert), 0);
	close(cfd);
	close(lfd);

	do
		tcp = next_tcp(nd, buf, &len);
	while (!len);
	CHECK(len == sizeof(alert) && !memcmp(tcp + 20, alert, len), "the alert, %zu bytes", len);
	do
		tcp = next_tcp(nd, buf, &len);
	while (!(tcp[13] & 0x01));                                          // the server's FIN
	guest_tcp(nd, ntohs(sa.sin_port), gseq, 0, 0x04, NULL, 0);           // RST
	printf("%s", all_log);

	snprintf(want, sizeof(want), "gx: nat: tcp 1: to 10.0.2.2:%u\n", ntohs(sa.sin_port));
	CHECK(strstr(all_log, want) != NULL, "the open line, not \"%s\"", want);
	snprintf(want, sizeof(want), "sent %zu B (TLS: 1 handshake), got 7 B (TLS: 1 alert, "
		 "alert in clear 2/40), its first byte after ", n);
	CHECK(strstr(all_log, "gx: nat: tcp 1 (api.example.test): reset by the guest after ") != NULL,
	      "the end line's start");
	CHECK(strstr(all_log, " ms (the server closed first); connected in ") != NULL,
	      "the end line: who closed first");
	CHECK(strstr(all_log, want) != NULL, "the end line's bytes, not \"%s\"", want);
}

int main(void)
{
	// All zero: no address of the caller's, so the default comes back
	// (runtime patch 0023; the host passes the install's own, ADR 0028).
	uint8_t mac[6] = { 0 }, buf[2048];
	static const uint8_t qemu_default[6] = { 0x52, 0x54, 0x00, 0x12, 0x34, 0x56 };
	struct iovec iov = { buf, sizeof(buf) };
	struct lkl_netdev *nd = nat_create(0x08080808u, 0, mac);
	double t;
	int r, said = 0;

	CHECK(nd != NULL, "nat_create");
	CHECK(!memcmp(mac, qemu_default, 6), "the default address given back");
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
	while (nd->ops->rx(nd, &iov, 1) >= 0)
		;

	test_parsers();
	the_mac = mac;
	alarm(30);   // a lost frame would hang the connection's test
	test_connection_lines(nd);

	nd->ops->free(nd);
	printf("test_nat: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
