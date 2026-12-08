// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - libnx2host.so, the guest half of the hostcall
// bridge (nx2host.h). The host half is host/bridge/registry.c.
//
// The host function is reached the way Chromium NX's guest libraries reach
// EGL (gx/guest/hostlib.c): its address and gx_hostcall's come from gx's own
// syscalls, and a stub puts the host function in x16 and branches to
// gx_hostcall, which runs it on the thread's host stack with the guest's
// arguments as they are.
#define _GNU_SOURCE
#include <errno.h>
#include <string.h>
#include <unistd.h>
#include "nx2host.h"

#define GX_SYS_HOST_SYMBOL 0x47580001
#define GX_SYS_HOSTCALL 0x47580002

__attribute__((visibility("hidden"))) void *nx2host_entry;   // gx_hostcall
__attribute__((visibility("hidden"))) void *nx2host_fn;      // nx2_bridge_call

// long nx2host_raw(ns, fn, in, in_len, out, out_len): x0-x5 untouched.
long nx2host_raw(uint32_t, uint32_t, const void *, size_t, void *, size_t)
	__attribute__((visibility("hidden")));
__asm__(".text\n"
	".balign 4\n"
	".hidden nx2host_raw\n"
	".type nx2host_raw, %function\n"
	"nx2host_raw:\n"
	"	adrp x16, nx2host_fn\n"
	"	ldr x16, [x16, :lo12:nx2host_fn]\n"
	"	adrp x17, nx2host_entry\n"
	"	ldr x17, [x17, :lo12:nx2host_entry]\n"
	"	br x17\n"
	".size nx2host_raw, .-nx2host_raw\n");

__attribute__((constructor(101))) static void bind(void)
{
	long entry = syscall(GX_SYS_HOSTCALL, 0);
	long fn = syscall(GX_SYS_HOST_SYMBOL, "nx2_bridge_call");

	// Under plain Linux both fail (-1, ENOSYS): no host.
	if (entry > 0 && fn > 0) {
		nx2host_entry = (void *)entry;
		nx2host_fn = (void *)fn;
	}
}

long nx2host_call(uint32_t ns, uint32_t fn, const void *in, size_t in_len, void *out, size_t out_len)
{
	if (!nx2host_fn)
		return -ENOSYS;
	return nx2host_raw(ns, fn, in, in_len, out, out_len);
}

int nx2host_ping(enum nx2host_ns ns, uint32_t value, struct nx2host_ping *out)
{
	struct nx2host_ping in = { sizeof(in), value, 0, 0 };

	memset(out, 0, sizeof(*out));
	out->size = sizeof(*out);
	return (int)nx2host_call(ns, NX2HOST_FN_PING, &in, sizeof(in), out, sizeof(*out));
}

int nx2host_version(void)
{
	struct nx2host_ping p;

	return nx2host_ping(NX2HOST_SYS, 0, &p) < 0 ? -1 : (int)p.abi;
}

int nx2host_log(int level, const char *text)
{
	char line[1024];
	size_t len = strnlen(text, sizeof(line) - 2);

	line[0] = (char)('0' + (level & 3));
	memcpy(line + 1, text, len);
	line[len + 1] = 0;
	return (int)nx2host_call(NX2HOST_SYS, NX2HOST_SYS_LOG, line, len + 2, NULL, 0);
}

int nx2host_secret(const char *value)
{
	size_t len = strnlen(value, 1023);

	if (!len || len >= 1023)
		return -22;
	return (int)nx2host_call(NX2HOST_SYS, NX2HOST_SYS_SECRET, value, len + 1, NULL, 0);
}

int nx2host_info(struct nx2host_info *out)
{
	memset(out, 0, sizeof(*out));
	out->size = sizeof(*out);
	return (int)nx2host_call(NX2HOST_SYS, NX2HOST_SYS_INFO, NULL, 0, out, sizeof(*out));
}
