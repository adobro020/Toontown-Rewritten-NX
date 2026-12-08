// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the host half of the hostcall bridge: a registry of
// (namespace, function) handlers behind one host function the guest calls,
// nx2_bridge_call() (guest/shims/nx2host.h has the interface and the ABI).
// The same file serves the PC bench and the console.
//
// A handler runs on the calling guest thread's host stack (gx_hostcall) and
// must not call back into the guest. Every guest pointer is checked against
// gx's memory map before a handler sees it: a bad one would be a fault in the
// host, which the console does not survive (C1).
#pragma once

#include <stddef.h>
#include <stdint.h>

typedef long (*bridge_handler)(const void *in, size_t in_len, void *out, size_t out_len);

// What sys.info reports, filled in by the host (it knows the budgets).
struct bridge_sys_info {
	uint32_t threads;
	uint64_t committed;
	uint64_t blocks, blocks_peak;
	uint32_t code, code_peak;
	uint32_t nx2like, host;
};
typedef void (*bridge_info_fn)(struct bridge_sys_info *out);
// Where sys.log lines go (the host log, with its redaction filter).
typedef void (*bridge_log_fn)(int level, const char *text);

// Where sys.secret values go (the host log's log_add_secret(): 0 or -1).
typedef int (*bridge_secret_fn)(const char *value);

void bridge_init(bridge_log_fn log, bridge_info_fn info);
// Set after bridge_init(); without it sys.secret answers -ENOSYS.
void bridge_set_secret(bridge_secret_fn fn);
// Replaces the handler of (ns, fn). version is the namespace's version for
// its ping (the largest given wins). Returns 0 or -1.
int bridge_register(uint32_t ns, uint32_t fn, uint32_t version, bridge_handler handler);
// Called when the guest is replaced (execve): each namespace lets go of what
// the old program held. Registered per namespace.
int bridge_on_exec_register(uint32_t ns, void (*fn)(void));
void bridge_on_exec(void);
// For the host's host_symbol(): the bridge's one host function, by name, and
// (with a resolver set by the GL service) the host's GL functions.
void *bridge_symbol(const char *name);
typedef void *(*bridge_resolver_fn)(const char *name);
void bridge_set_resolver(bridge_resolver_fn fn);
// Whether [p, p+len) is guest memory the guest may read (write: and write).
// For handlers that take a guest address inside their request.
int bridge_guest_memory(const void *p, size_t len, int write);
// The function itself (exported for host_symbol and for tests).
long nx2_bridge_call(uint32_t ns, uint32_t fn, const void *in, size_t in_len, void *out, size_t out_len);
// Calls served so far, per namespace (for the log at exit).
uint64_t bridge_calls(uint32_t ns);
