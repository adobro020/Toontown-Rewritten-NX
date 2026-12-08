// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - x86-64 test: sockets. First inside the kernel
// library: a TCP server thread on 127.0.0.1 and a client exchanging 1 MB,
// and a UDP datagram, with poll. Then through gx's NAT to the outside: the
// echo server the bench (or the Mac, for the console) runs, at the address
// in argv[1] ("host:port") or in the file named by argv[1] when it starts
// with '/'. With no server given, that part is a SKIP, said so.
#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <stdint.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include "x64test.h"

#define BULK (1 << 20)

static int listener;
static uint8_t sent[BULK];

static void *server(void *arg)
{
	(void)arg;
	int c = accept(listener, NULL, NULL);
	uint8_t buf[16384];
	ssize_t n;
	long total = 0;
	while ((n = recv(c, buf, sizeof(buf), 0)) > 0) {   /* echo it all back */
		for (ssize_t off = 0; off < n;) {
			ssize_t w = send(c, buf + off, n - off, 0);
			if (w <= 0)
				goto out;
			off += w;
		}
		total += n;
	}
out:
	close(c);
	return (void *)total;
}

/* Sends BULK bytes on s and reads them back, the reader in step. */
static int exchange(int s)
{
	static uint8_t got[BULK];
	size_t out = 0, in = 0;
	while (in < BULK) {
		struct pollfd p = { s, POLLIN | (out < BULK ? POLLOUT : 0), 0 };
		if (poll(&p, 1, 10000) <= 0)
			return -1;
		if ((p.revents & POLLOUT) && out < BULK) {
			ssize_t w = send(s, sent + out, BULK - out > 8192 ? 8192 : BULK - out, 0);
			if (w < 0)
				return -2;
			out += w;
		}
		if (p.revents & POLLIN) {
			ssize_t r = recv(s, got + in, BULK - in, 0);
			if (r <= 0)
				return -3;
			in += r;
		}
	}
	return memcmp(sent, got, BULK) ? -4 : 0;
}

static int outside(const char *where)
{
	char spec[256] = "", host[256];
	int port;
	if (where[0] == '/') {
		FILE *f = fopen(where, "r");
		if (!f) {
			printf("SKIP sockets: no echo server (%s not found)\n", where);
			return 0;
		}
		if (!fgets(spec, sizeof(spec), f))
			spec[0] = 0;
		fclose(f);
	} else {
		snprintf(spec, sizeof(spec), "%s", where);
	}
	if (sscanf(spec, "%255[^:]:%d", host, &port) != 2) {
		printf("FAIL sockets: echo server address \"%s\" is not host:port\n", spec);
		return 1;
	}
	struct addrinfo hints = { .ai_family = AF_INET, .ai_socktype = SOCK_STREAM }, *ai;
	char portstr[16];
	snprintf(portstr, sizeof(portstr), "%d", port);
	int e = getaddrinfo(host, portstr, &hints, &ai);
	CHECK(e == 0, "getaddrinfo(%s): %s", host, gai_strerror(e));
	if (e)
		return 1;
	int s = socket(AF_INET, SOCK_STREAM, 0);
	int one = 1;
	setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
	CHECK(connect(s, ai->ai_addr, ai->ai_addrlen) == 0, "connect to %s:%d: %s", host, port, strerror(errno));
	freeaddrinfo(ai);
	int r = exchange(s);
	CHECK(r == 0, "1 MB through the echo server at %s:%d: %d", host, port, r);
	close(s);
	if (!r)
		printf("sockets: 1 MB echoed by %s:%d through the NAT\n", host, port);
	return 0;
}

int main(int argc, char **argv)
{
	for (int i = 0; i < BULK; i++)
		sent[i] = (uint8_t)(i * 7 + (i >> 9));

	/* TCP on loopback */
	struct sockaddr_in a = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
	socklen_t alen = sizeof(a);
	listener = socket(AF_INET, SOCK_STREAM, 0);
	CHECK(listener >= 0 && bind(listener, (struct sockaddr *)&a, sizeof(a)) == 0 && listen(listener, 1) == 0,
	      "listen on 127.0.0.1: %s", strerror(errno));
	getsockname(listener, (struct sockaddr *)&a, &alen);
	pthread_t t;
	pthread_create(&t, NULL, server, NULL);
	int s = socket(AF_INET, SOCK_STREAM, 0);
	CHECK(connect(s, (struct sockaddr *)&a, sizeof(a)) == 0, "connect to 127.0.0.1:%d", ntohs(a.sin_port));
	CHECK(exchange(s) == 0, "1 MB through a loopback TCP connection");
	shutdown(s, SHUT_WR);
	void *total;
	pthread_join(t, &total);
	CHECK((long)total == BULK, "server echoed %ld bytes", (long)total);
	close(s);
	close(listener);

	/* UDP on loopback */
	int u1 = socket(AF_INET, SOCK_DGRAM, 0), u2 = socket(AF_INET, SOCK_DGRAM, 0);
	struct sockaddr_in ua = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
	alen = sizeof(ua);
	bind(u1, (struct sockaddr *)&ua, sizeof(ua));
	getsockname(u1, (struct sockaddr *)&ua, &alen);
	CHECK(sendto(u2, "datagram", 8, 0, (struct sockaddr *)&ua, sizeof(ua)) == 8, "sendto");
	char d[16] = "";
	CHECK(recvfrom(u1, d, sizeof(d), 0, NULL, NULL) == 8 && !memcmp(d, "datagram", 8), "recvfrom");
	close(u1);
	close(u2);

	struct addrinfo hints = { .ai_family = AF_INET }, *ai;
	CHECK(getaddrinfo("localhost", NULL, &hints, &ai) == 0, "getaddrinfo(localhost)");
	if (ai)
		freeaddrinfo(ai);
	printf("sockets: loopback TCP (1 MB each way) and UDP\n");

	if (argc > 1)
		outside(argv[1]);
	else
		printf("SKIP sockets: no echo server given\n");
	return x64_done();
}
