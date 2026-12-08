// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - descriptors the host gives the guest (work item 7).
//
// The guest's stdout and stderr are not here: gsys.c sends fds 1 and 2 to
// host_console_write(), which puts them in the host log through the redaction
// filter. This file backs the others with kernel pipes whose other ends the
// host holds:
//   fd 0  (stdin)       host -> guest
//   fd 3  (GX_FD_HOST_IN)   host -> guest   the GUI protocol's requests (Phase 5)
//   fd 4  (GX_FD_HOST_OUT)  guest -> host   the GUI protocol's answers
// The host writes to the first two with hostpipes_send() and receives lines
// of the third through the callback, on a host thread of its own (an LKL
// host task, not a guest thread: execve leaves it alone). The guest learns of
// fds 3 and 4 from NX2_HOST_IN=3 and NX2_HOST_OUT=4 in its environment.
//
// Called after the kernel has started and the root is mounted, before the
// first guest program. The descriptors are not close-on-exec: they survive
// execve, as stdio does on Linux.
#include <string.h>
#include <lkl.h>
#include "gx.h"
#include "hostpipes.h"

static int host_end[3] = { -1, -1, -1 };   // write ends for fds 0 and 3; read end of fd 4
static void (*on_line)(const char *line);
static volatile int reader_done, reader_busy;
// FIONREAD of asm-generic (LKL's): bytes waiting in a pipe.
#define NX2_FIONREAD 0x541B

static int pipe_onto(int guest_fd, int guest_reads, int *host_fd)
{
	int fds[2];
	long params[6] = { (long)fds, 0 };
	long ret = lkl_syscall(__lkl__NR_pipe2, params);
	int guest_end, other;

	if (ret)
		return (int)ret;
	guest_end = guest_reads ? fds[0] : fds[1];
	other = guest_reads ? fds[1] : fds[0];
	{
		long dup[6] = { guest_end, guest_fd, 0 };   // dup3 without O_CLOEXEC

		ret = lkl_syscall(__lkl__NR_dup3, dup);
	}
	lkl_sys_close(guest_end);
	if (ret < 0) {
		lkl_sys_close(other);
		return (int)ret;
	}
	// The guest and the host share one descriptor table (LKL's host tasks
	// are CLONE_FILES). The host's end is not close-on-exec, so an execve of
	// the guest (gexec.c closes what is marked so) leaves it, and a test
	// list asks hostpipes_owns() before it closes what a program left open.
	*host_fd = other;
	return 0;
}

// The launcher protocol's lines are up to 16 KB (docs/protocol.md); a longer
// one is passed on in pieces.
#define LINE_MAX_BYTES 16384

static void reader(void *arg)
{
	static char line[LINE_MAX_BYTES];
	char buf[1024];
	size_t len = 0;
	long n;

	(void)arg;
	while ((n = lkl_sys_read(host_end[2], buf, sizeof(buf))) > 0) {
		__atomic_store_n(&reader_busy, 1, __ATOMIC_RELEASE);
		for (long i = 0; i < n; i++) {
			if (buf[i] == '\n' || len == sizeof(line) - 1) {
				line[len] = 0;
				if (on_line)
					on_line(line);
				len = 0;
				if (buf[i] == '\n')
					continue;
			}
			line[len++] = buf[i];
		}
		__atomic_store_n(&reader_busy, 0, __ATOMIC_RELEASE);
	}
	if (len) {
		line[len] = 0;
		if (on_line)
			on_line(line);
	}
	__atomic_store_n(&reader_done, 1, __ATOMIC_RELEASE);
}

int hostpipes_start(void (*line)(const char *))
{
	int ret;

	on_line = line;
	if ((ret = pipe_onto(0, 1, &host_end[0])) || (ret = pipe_onto(GX_FD_HOST_IN, 1, &host_end[1])) ||
	    (ret = pipe_onto(GX_FD_HOST_OUT, 0, &host_end[2])))
		return ret;
	return host_thread_start(reader, NULL);
}

// At the last exit: the guest's end of fd 4 is closed, so the reader sees
// the end of the pipe once it has passed on every line, and is waited for
// (1 s at most). Without it the process could end with a line still in the
// reader's hands.
void hostpipes_finish(void)
{
	uint64_t until;

	if (host_end[2] < 0)
		return;
	lkl_sys_close(GX_FD_HOST_OUT);
	until = host_now_ns() + 1000000000ULL;
	while (!__atomic_load_n(&reader_done, __ATOMIC_ACQUIRE) && host_now_ns() < until)
		host_yield();
}

// A program ended: what it wrote to fd 4 before it ended is passed on before
// its result is judged (the stub engine's last line, Phase 5). Idle three
// times in a row, 2 ms apart, covers the moment between the reader's read()
// returning and it marking itself busy.
void hostpipes_drain(uint64_t ns)
{
	uint64_t until = host_now_ns() + ns, next = 0;
	int idle = 0;

	if (host_end[2] < 0)
		return;
	while (idle < 3 && host_now_ns() < until) {
		int waiting = 0;
		long params[6] = { host_end[2], NX2_FIONREAD, (long)&waiting };

		if (lkl_syscall(__lkl__NR_ioctl, params) < 0)
			return;
		if (waiting || __atomic_load_n(&reader_busy, __ATOMIC_ACQUIRE)) {
			idle = 0;
		} else if (host_now_ns() >= next) {
			idle++;
			next = host_now_ns() + 2000000ULL;
		}
		host_yield();
	}
}

int hostpipes_owns(int fd)
{
	return fd >= 0 && (fd == host_end[0] || fd == host_end[1] || fd == host_end[2]);
}

int hostpipes_send(int guest_fd, const char *text, size_t len)
{
	int fd = guest_fd == 0 ? host_end[0] : guest_fd == GX_FD_HOST_IN ? host_end[1] : -1;
	size_t done = 0;

	if (fd < 0)
		return -1;
	while (done < len) {
		long n = lkl_sys_write(fd, text + done, len - done);

		if (n <= 0)
			return -1;
		done += n;
	}
	return 0;
}

void hostpipes_close(int guest_fd)
{
	int *fd = guest_fd == 0 ? &host_end[0] : guest_fd == GX_FD_HOST_IN ? &host_end[1] : NULL;

	if (fd && *fd >= 0) {
		lkl_sys_close(*fd);
		*fd = -1;
	}
}
