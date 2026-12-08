// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - execve as in-process image replacement (ADR 0009).
//
// The launcher starts the game with the play cookie in the environment; the
// adapter turns that into execve(box64, ...). There is one Horizon process
// and no fork (C7), so the old program is taken down and the new one loaded
// in its place, while LKL, its mounts, the network and the host keep running.
//
// Order (each step is a breadcrumb, because a fault on the console is silent,
// C1):
//   1. copy path, argv and envp out of guest memory and check the image: up
//      to here a failure returns an error to the old program, untouched;
//   2. stop every other guest thread (gsys.c, gx_stop_threads());
//   3. close the close-on-exec descriptors;
//   4. give the guest's memory back (gmem_reset()) and the bridge's
//      resources (host_on_exec());
//   5. load the new image and its interpreter, build its stack, wipe the host
//      copies of the strings (the environment holds the cookie, rule 4), and
//      resume on this thread, which becomes the main thread.
// After step 2 there is no old program to return to: a failure ends the
// process with the stage named in the log.
#include <string.h>
#include <stdlib.h>
#include <lkl.h>
#include "gx.h"
#include "gxext.h"
#include "hostpipes.h"

#define EXEC_MAX_STRINGS 254   // gx_load() puts at most 256 words on the stack
#define EXEC_MAX_BYTES (2UL << 20)   // Linux's default ARG_MAX region (stack / 4)

#define LKL_FD_CLOEXEC 1

// What was copied out of the guest.
struct exec_args {
	char *path;
	char **argv, **envp;
	int argc, envc;
	size_t bytes;
};

// Writes zeroes the compiler may not drop: the environment holds the play
// cookie and must not outlive its use in host memory.
static void wipe(void *p, size_t n)
{
	volatile unsigned char *v = p;

	while (n--)
		*v++ = 0;
}

static void free_args(struct exec_args *a)
{
	for (int i = 0; i < a->argc; i++) {
		wipe(a->argv[i], strlen(a->argv[i]));
		free(a->argv[i]);
	}
	for (int i = 0; i < a->envc; i++) {
		wipe(a->envp[i], strlen(a->envp[i]));
		free(a->envp[i]);
	}
	free(a->argv);
	free(a->envp);
	if (a->path) {
		wipe(a->path, strlen(a->path));
		free(a->path);
	}
	memset(a, 0, sizeof(*a));
}

// A NUL-terminated string of the guest, checked page by page: a bad pointer
// would otherwise be a fault in the host, which the console does not survive.
static char *copy_string(uint64_t src, size_t *budget, long *err)
{
	size_t len = 0;
	char *out;

	for (;;) {
		uint64_t page_end = GX_PAGE_DOWN(src + len) + GX_PAGE;

		if (!gmem_accessible(src + len, page_end - (src + len), 0)) {
			*err = -GX_EFAULT;
			return NULL;
		}
		while (src + len < page_end && *(const char *)(src + len))
			len++;
		if (src + len < page_end)
			break;
		if (len >= *budget) {
			*err = -7;   // E2BIG
			return NULL;
		}
	}
	if (len + 1 > *budget) {
		*err = -7;
		return NULL;
	}
	*budget -= len + 1;
	out = malloc(len + 1);
	if (!out) {
		*err = -GX_ENOMEM;
		return NULL;
	}
	memcpy(out, (const char *)src, len + 1);
	return out;
}

// A NULL-terminated array of guest strings (argv or envp; NULL is empty).
static long copy_vector(uint64_t vec, char ***out, int *count, size_t *budget)
{
	long err = 0;
	int n = 0;

	*out = calloc(EXEC_MAX_STRINGS + 1, sizeof(char *));
	*count = 0;
	if (!*out)
		return -GX_ENOMEM;
	if (!vec)
		return 0;
	for (;; n++) {
		uint64_t slot = vec + (uint64_t)n * 8, s;

		if (!gmem_accessible(slot, 8, 0))
			return -GX_EFAULT;
		s = *(const uint64_t *)slot;
		if (!s)
			break;
		if (n >= EXEC_MAX_STRINGS)
			return -7;   // E2BIG
		(*out)[n] = copy_string(s, budget, &err);
		if (!(*out)[n])
			return err;
		*count = n + 1;
	}
	return 0;
}

struct ehdr {
	unsigned char ident[16];
	uint16_t type, machine;
	uint32_t version;
	uint64_t entry, phoff, shoff;
	uint32_t flags;
	uint16_t ehsize, phentsize, phnum, shentsize, shnum, shstrndx;
};

struct phdr {
	uint32_t type, flags;
	uint64_t offset, vaddr, paddr, filesz, memsz, align;
};

// Whether path is a program gx can load (what gelf_load() takes: a
// position-independent aarch64 ELF) whose interpreter exists. Linux's
// answers: ENOENT, EACCES, ENOEXEC.
static long check_image(const char *path)
{
	struct lkl_stat st;
	struct ehdr eh;
	struct phdr ph[64];
	long ret = 0;
	int fd;

	if (lkl_sys_stat(path, &st))
		return -GX_ENOENT;
	if ((st.st_mode & LKL_S_IFMT) != LKL_S_IFREG || !(st.st_mode & 0111))
		return -13;   // EACCES
	fd = lkl_sys_open(path, LKL_O_RDONLY, 0);
	if (fd < 0)
		return fd;
	if (lkl_sys_pread64(fd, (char *)&eh, sizeof(eh), 0) != (long)sizeof(eh) ||
	    memcmp(eh.ident, "\x7f" "ELF", 4) || eh.ident[4] != 2 || eh.machine != 183 ||
	    eh.type != 3 /* ET_DYN */ || eh.phnum > 64 ||
	    lkl_sys_pread64(fd, (char *)ph, eh.phnum * sizeof(ph[0]), eh.phoff) !=
		    (long)(eh.phnum * sizeof(ph[0]))) {
		lkl_sys_close(fd);
		return -8;   // ENOEXEC
	}
	for (int i = 0; i < eh.phnum && !ret; i++) {
		char interp[256];

		if (ph[i].type != 3 /* PT_INTERP */)
			continue;
		if (ph[i].filesz >= sizeof(interp) ||
		    lkl_sys_pread64(fd, interp, ph[i].filesz, ph[i].offset) != (long)ph[i].filesz) {
			ret = -8;
			break;
		}
		interp[ph[i].filesz] = 0;
		if (lkl_sys_stat(interp, &st))
			ret = -GX_ENOENT;   // Linux says ENOENT for a missing interpreter too
	}
	lkl_sys_close(fd);
	return ret;
}

// Step 3: the descriptors marked close-on-exec, listed from the kernel.
static int close_on_exec(void)
{
	char buf[2048];
	int dir = lkl_sys_open("/proc/self/fd", LKL_O_RDONLY | LKL_O_DIRECTORY, 0);
	int fds[1024], n = 0, closed = 0;
	long got;

	if (dir < 0)
		return dir;
	while ((got = lkl_sys_getdents64(dir, (struct lkl_linux_dirent64 *)buf, sizeof(buf))) > 0) {
		for (long at = 0; at < got;) {
			struct lkl_linux_dirent64 *e = (struct lkl_linux_dirent64 *)(buf + at);
			int fd = atoi(e->d_name);

			at += e->d_reclen;
			if (e->d_name[0] < '0' || e->d_name[0] > '9' || fd == dir || n >= 1024)
				continue;
			fds[n++] = fd;
		}
	}
	lkl_sys_close(dir);
	for (int i = 0; i < n; i++) {
		long flags = lkl_sys_fcntl(fds[i], LKL_F_GETFD, 0);

		if (flags >= 0 && (flags & LKL_FD_CLOEXEC) && !lkl_sys_close(fds[i]))
			closed++;
	}
	return closed;
}

long gx_execve(struct gx_frame *f, struct gx_thread *self)
{
	struct exec_args a = { 0 };
	size_t budget = EXEC_MAX_BYTES;
	struct gx_frame *frame;
	uint64_t before, left;
	long err = 0;
	int closed;

	// Step 1: nothing is changed yet.
	if (!f->x[0])
		return -GX_EFAULT;
	a.path = copy_string(f->x[0], &budget, &err);
	if (!a.path)
		goto fail;
	if ((err = copy_vector(f->x[1], &a.argv, &a.argc, &budget)) ||
	    (err = copy_vector(f->x[2], &a.envp, &a.envc, &budget)))
		goto fail;
	if (a.argc + a.envc + 2 > 256) {
		err = -7;   // E2BIG
		goto fail;
	}
	if ((err = check_image(a.path)))
		goto fail;
	a.bytes = EXEC_MAX_BYTES - budget;
	// The values never: the environment holds the play cookie (rule 4).
	host_log("gx: execve %s: argc %d, envc %d, %lu bytes of strings\n", a.path, a.argc, a.envc,
		 (unsigned long)a.bytes);

	// Step 2: the point of no return.
	host_stage("execve stop-threads", 1, 0);
	if (gx_stop_threads(self, GX_EXEC_STOP_NS)) {
		host_log("gx: execve: the old program could not be stopped; ending the process\n");
		host_stage("execve stop-threads", 0, -1);
		host_exit(127);
	}
	host_stage("execve stop-threads", 0, 0);

	// Step 3.
	closed = close_on_exec();

	// Step 4. The old frame f is on the old stack, which goes now.
	host_stage("execve release", 1, 0);
	before = gmem_committed();
	host_on_exec();
	left = gmem_reset();
	gx_threads_reset(self);
	gx_signals_exec(self);
	host_log("gx: execve: %d descriptors closed on exec, %lu KB of guest memory given back, "
		 "%lu KB still committed\n", closed, (unsigned long)((before - left * GX_PAGE) >> 10),
		 (unsigned long)(left * GX_PAGE >> 10));
	host_stage("execve release", 0, (long)left);

	// Step 5.
	host_stage("execve load", 1, 0);
	frame = gx_load(a.path, a.argc, a.argv, a.envp);
	free_args(&a);
	if (!frame) {
		host_log("gx: execve: the new program could not be loaded; ending the process\n");
		host_stage("execve load", 0, -1);
		host_exit(127);
	}
	host_stage("execve load", 0, 0);
	self->nr = -1;
	gx_resume(frame);

fail:
	free_args(&a);
	return err;
}

/*
 * The next program of a test list (runlist.c), from host_exit(): the old one
 * exited, or one of its threads called exit_group. As execve from step 2 on,
 * except that every descriptor the program left open is closed, not only the
 * close-on-exec ones, so that each program starts as the first did. Returns
 * only if the program could not be loaded (the old one is gone by then).
 */
void gx_next_program(int argc, char **argv, char **envp)
{
	struct gx_thread *self = gx_current ? gx_current : gx_main_thread;
	struct gx_frame *frame;
	char buf[2048];
	int dir, fds[1024], n = 0;
	long got;

	// Breadcrumbs (C1): each step can hang or fault on its own.
	host_stage("next stop-threads", 1, 0);
	if (gx_stop_threads(self, GX_EXEC_STOP_NS)) {
		host_log("gx: the last program could not be stopped; ending the process\n");
		host_exit(127);
	}
	host_stage("next stop-threads", 0, 0);
	host_stage("next close-fds", 1, 0);
	dir = lkl_sys_open("/proc/self/fd", LKL_O_RDONLY | LKL_O_DIRECTORY, 0);
	while (dir >= 0 && (got = lkl_sys_getdents64(dir, (struct lkl_linux_dirent64 *)buf, sizeof(buf))) > 0) {
		for (long at = 0; at < got;) {
			struct lkl_linux_dirent64 *e = (struct lkl_linux_dirent64 *)(buf + at);
			int fd = atoi(e->d_name);

			at += e->d_reclen;
			if (e->d_name[0] >= '0' && e->d_name[0] <= '9' && fd != dir && fd > GX_FD_HOST_LAST &&
			    !hostpipes_owns(fd) && n < 1024)
				fds[n++] = fd;
		}
	}
	if (dir >= 0)
		lkl_sys_close(dir);
	for (int i = 0; i < n; i++)
		lkl_sys_close(fds[i]);
	host_stage("next close-fds", 0, n);
	host_on_exec();
	host_stage("next reset", 1, 0);
	gmem_reset();
	gx_threads_reset(self);
	host_stage("next reset", 0, 0);
	frame = gx_load(argv[0], argc, argv, envp);
	if (!frame) {
		host_log("gx: %s could not be loaded\n", argv[0]);
		return;
	}
	self->nr = -1;
	gx_resume(frame);
}
