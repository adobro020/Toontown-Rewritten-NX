// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the network the launcher needs, layer by layer
// through LKL and gx's NAT: a DNS lookup (getaddrinfo), then a TCP connect to
// port 443. Nothing is sent: a polite client (rule 5). The host name is not
// TTR's (no traffic to TTR's servers from tests).
//   netconnect [host]   (default example.com)
#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static double ms_since(const struct timespec *t0)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (t.tv_sec - t0->tv_sec) * 1e3 + (t.tv_nsec - t0->tv_nsec) / 1e6;
}

int main(int argc, char **argv)
{
	const char *host = argc > 1 ? argv[1] : "example.com";
	struct addrinfo hints = { 0 }, *res = NULL, *a;
	struct timespec t0;
	char addr[64];
	int ret, fd = -1, connected = 0;

	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;
	clock_gettime(CLOCK_MONOTONIC, &t0);
	ret = getaddrinfo(host, "443", &hints, &res);
	if (ret) {
		printf("dns: %s: %s\nFAIL\n", host, gai_strerror(ret));
		return 1;
	}
	for (a = res, ret = 0; a; a = a->ai_next)
		ret++;
	inet_ntop(AF_INET, &((struct sockaddr_in *)res->ai_addr)->sin_addr, addr, sizeof(addr));
	printf("dns: %s is %s (%d addresses) in %.1f ms\n", host, addr, ret, ms_since(&t0));
	for (a = res; a && !connected; a = a->ai_next) {
		fd = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
		clock_gettime(CLOCK_MONOTONIC, &t0);
		if (fd >= 0 && !connect(fd, a->ai_addr, a->ai_addrlen)) {
			inet_ntop(AF_INET, &((struct sockaddr_in *)a->ai_addr)->sin_addr, addr, sizeof(addr));
			printf("tcp: connected to %s:443 in %.1f ms\n", addr, ms_since(&t0));
			connected = 1;
		} else {
			printf("tcp: connect: %s\n", strerror(errno));
		}
		if (fd >= 0)
			close(fd);
	}
	freeaddrinfo(res);
	printf("%s\n", connected ? "PASS" : "FAIL");
	return connected ? 0 : 1;
}
