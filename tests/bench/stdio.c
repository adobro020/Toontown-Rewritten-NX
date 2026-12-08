// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the descriptors the host gives the guest (work item
// 7): a line on stdin and on fd 3 from the host, a line back on fd 4, and a
// secret on stdout that the host's log must not show (the bench script
// checks). Run with gx-bench -p -i '<text>'.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int read_line(int fd, char *buf, size_t room)
{
	size_t n = 0;

	while (n + 1 < room && read(fd, buf + n, 1) == 1 && buf[n] != '\n')
		n++;
	buf[n] = 0;
	return (int)n;
}

int main(void)
{
	char in0[256], in3[256], reply[300];
	const char *hin = getenv("NX2_HOST_IN"), *hout = getenv("NX2_HOST_OUT");
	int failures = 0, out;

	read_line(0, in0, sizeof(in0));
	read_line(hin ? atoi(hin) : 3, in3, sizeof(in3));
	printf("stdin: \"%s\"; fd %s: \"%s\"\n", in0, hin ? hin : "?", in3);
	if (!in0[0] || strcmp(in0, in3))
		failures++;
	out = hout ? atoi(hout) : 4;
	snprintf(reply, sizeof(reply), "reply to \"%s\"\n", in0);
	if (write(out, reply, strlen(reply)) != (ssize_t)strlen(reply))
		failures++;
	printf("a secret on stdout: password=hunter2-not-real\n");
	fprintf(stderr, "and on stderr: token=abc123-not-real\n");
	printf("%s\n", failures ? "FAIL" : "PASS");
	return failures ? 1 : 0;
}
