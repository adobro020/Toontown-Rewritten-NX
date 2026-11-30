// SPDX-License-Identifier: GPL-2.0-only
//
// TTR NX2 (unofficial) - libnx2host: how a guest program asks the host for
// what only the host has (Phase 3 skeleton; ui, jit, gl, audio and input are
// filled in by later phases).
//
// Stable, versioned C interface. Every call goes through one host function,
// nx2_bridge_call(ns, fn, in, in_len, out, out_len), reached with gx's
// hostcall (GX_SYS_HOST_SYMBOL / gx_hostcall). Requests and answers are plain
// structs whose first member is their size, so a namespace can grow without
// breaking an older caller. Errors are negative Linux errno values.
//
// Under plain Linux (no gx) every call returns -ENOSYS and nx2host_version()
// returns -1: a program can tell.
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Bumped when a call changes meaning; adding a call or a namespace does not.
#define NX2HOST_ABI 1

enum nx2host_ns {
	NX2HOST_SYS = 0,    // the runtime itself: ping, log, info
	NX2HOST_UI = 1,     // the native login UI (Phase 6)
	NX2HOST_JIT = 2,    // staged JIT regions for Box64's dynarec (Phase 10)
	NX2HOST_GL = 3,     // EGL/GL for the GLX shim (Phase 8)
	NX2HOST_AUDIO = 4,  // audio out (Phase 8)
	NX2HOST_INPUT = 5,  // pad, touch, keyboard (Phase 8)
	NX2HOST_NAMESPACES
};

// Function 0 of every namespace: ping. Answers the namespace's version (0 if
// the namespace is reserved but not implemented yet) and echoes the value.
#define NX2HOST_FN_PING 0
struct nx2host_ping {
	uint32_t size;
	uint32_t value;     // in: anything; out: the same
	uint32_t abi;       // out: NX2HOST_ABI of the host
	uint32_t version;   // out: the namespace's version
};

// sys.log: one line to the host log, through its redaction filter.
#define NX2HOST_SYS_LOG 1
enum { NX2HOST_LOG_INFO = 0, NX2HOST_LOG_WARN = 1, NX2HOST_LOG_ERROR = 2 };

// sys.info: what the runtime knows of the guest and the console's budgets.
#define NX2HOST_SYS_INFO 2
struct nx2host_info {
	uint32_t size;
	uint32_t threads;          // guest threads alive
	uint64_t committed;        // bytes of guest memory committed
	uint64_t blocks;           // kernel memory blocks (C6), now and at most
	uint64_t blocks_peak;
	uint32_t code;             // code mappings (C2), now and at most
	uint32_t code_peak;
	uint32_t nx2like;          // 1: the bench enforces the console's limits
	uint32_t host;             // 1: PC bench, 2: Switch 2
};

// sys.secret (sys version 2): a value the host log must never show (a
// password, token or the play cookie). Answers 0, -ENOSPC when the host's
// table is full, -EINVAL for an empty or too long value (over 1022 bytes).
#define NX2HOST_SYS_SECRET 3

// The host's ABI (NX2HOST_ABI), or -1 if there is no host (not under gx).
int nx2host_version(void);
int nx2host_ping(enum nx2host_ns ns, uint32_t value, struct nx2host_ping *out);
int nx2host_log(int level, const char *text);
int nx2host_info(struct nx2host_info *out);
int nx2host_secret(const char *value);
// The raw call, for namespaces this header does not wrap yet.
long nx2host_call(uint32_t ns, uint32_t fn, const void *in, size_t in_len, void *out, size_t out_len);

#ifdef __cplusplus
}
#endif
