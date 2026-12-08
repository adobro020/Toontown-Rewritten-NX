// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the hostcall bridge's registry (bridge.h).
#include <string.h>
#include "bridge.h"
#include "gx.h"
#include "../../guest/shims/nx2host.h"

#define MAX_FN 64
#define LINE_MAX_LEN 1024
#define E_NOSYS 38
#define E_FAULT 14
#define E_INVAL 22
#define E_NOSPC 28

static struct {
	bridge_handler fn[MAX_FN];
	uint32_t version;
	void (*on_exec)(void);
	uint64_t calls;
} ns_table[NX2HOST_NAMESPACES];

static bridge_log_fn log_out;
static bridge_info_fn info_of;
static bridge_secret_fn secret_add;

static long ping(const void *in, size_t in_len, void *out, size_t out_len);

// Whether [p, p+len) is guest memory the guest may read (or write). All of the
// guest's memory is in gx's arena; gmem_accessible() says yes to anything
// outside it ("the host's own"), which a guest must not hand the host.
int bridge_guest_memory(const void *p, size_t len, int write)
{
	uint64_t base, a = (uint64_t)p;

	return p && a + len > a && gmem_describe(a, &base) && gmem_describe(a + len - 1, &base) &&
	       gmem_accessible(a, len, write);
}

static long sys_log(const void *in, size_t in_len, void *out, size_t out_len)
{
	const char *text = in;
	char line[LINE_MAX_LEN];
	size_t n;

	(void)out;
	(void)out_len;
	// "<level digit><text>\0", as nx2host_log() makes it.
	if (in_len < 2 || in_len > LINE_MAX_LEN || text[in_len - 1])
		return -E_INVAL;
	n = in_len - 2;
	memcpy(line, text + 1, n);
	line[n] = 0;
	if (log_out)
		log_out(text[0] - '0', line);
	return 0;
}

static long sys_info(const void *in, size_t in_len, void *out, size_t out_len)
{
	struct nx2host_info info = { sizeof(info), 0, 0, 0, 0, 0, 0, 0, 0 };
	struct bridge_sys_info b = { 0 };

	(void)in;
	(void)in_len;
	if (info_of)
		info_of(&b);
	info.threads = b.threads;
	info.committed = b.committed;
	info.blocks = b.blocks;
	info.blocks_peak = b.blocks_peak;
	info.code = b.code;
	info.code_peak = b.code_peak;
	info.nx2like = b.nx2like;
	info.host = b.host;
	// An older caller with a smaller struct gets what fits.
	if (out_len > sizeof(info))
		out_len = sizeof(info);
	memcpy(out, &info, out_len);
	if (out_len >= sizeof(uint32_t))
		((struct nx2host_info *)out)->size = (uint32_t)out_len;
	return 0;
}

// sys.secret: "<value>\0". The value joins the host log's filter (rule 4):
// the guest registers a password, token or cookie the moment it holds one.
// Never logged, not even its length.
static long sys_secret(const void *in, size_t in_len, void *out, size_t out_len)
{
	const char *text = in;

	(void)out;
	(void)out_len;
	if (in_len < 2 || in_len > LINE_MAX_LEN || text[in_len - 1] || strlen(text) != in_len - 1)
		return -E_INVAL;
	if (!secret_add)
		return -E_NOSYS;
	return secret_add(text) ? -E_NOSPC : 0;
}

void bridge_set_secret(bridge_secret_fn fn)
{
	secret_add = fn;
}

void bridge_init(bridge_log_fn log, bridge_info_fn info)
{
	memset(ns_table, 0, sizeof(ns_table));
	log_out = log;
	info_of = info;
	for (uint32_t ns = 0; ns < NX2HOST_NAMESPACES; ns++)
		ns_table[ns].fn[NX2HOST_FN_PING] = ping;
	bridge_register(NX2HOST_SYS, NX2HOST_SYS_LOG, 1, sys_log);
	bridge_register(NX2HOST_SYS, NX2HOST_SYS_INFO, 1, sys_info);
	bridge_register(NX2HOST_SYS, NX2HOST_SYS_SECRET, 2, sys_secret);
}

int bridge_register(uint32_t ns, uint32_t fn, uint32_t version, bridge_handler handler)
{
	if (ns >= NX2HOST_NAMESPACES || fn >= MAX_FN || fn == NX2HOST_FN_PING)
		return -1;
	ns_table[ns].fn[fn] = handler;
	if (version > ns_table[ns].version)
		ns_table[ns].version = version;
	return 0;
}

int bridge_on_exec_register(uint32_t ns, void (*fn)(void))
{
	if (ns >= NX2HOST_NAMESPACES)
		return -1;
	ns_table[ns].on_exec = fn;
	return 0;
}

void bridge_on_exec(void)
{
	for (uint32_t ns = 0; ns < NX2HOST_NAMESPACES; ns++)
		if (ns_table[ns].on_exec)
			ns_table[ns].on_exec();
}

// Which namespace a ping is for travels in the call, not the struct: the
// dispatcher stores it here for ping() (one guest thread per host stack, so
// a thread-local would do; a call is short and never nested).
static __thread uint32_t current_ns;

static long ping(const void *in, size_t in_len, void *out, size_t out_len)
{
	const struct nx2host_ping *req = in;
	struct nx2host_ping ans;

	if (in_len < sizeof(ans) || out_len < sizeof(ans))
		return -E_INVAL;
	ans.size = sizeof(ans);
	ans.value = req->value;
	ans.abi = NX2HOST_ABI;
	ans.version = ns_table[current_ns].version;
	memcpy(out, &ans, sizeof(ans));
	return 0;
}

long nx2_bridge_call(uint32_t ns, uint32_t fn, const void *in, size_t in_len, void *out, size_t out_len)
{
	bridge_handler h;

	if (ns >= NX2HOST_NAMESPACES || fn >= MAX_FN || !(h = ns_table[ns].fn[fn]))
		return -E_NOSYS;
	if (in_len > (64UL << 20) || out_len > (64UL << 20))
		return -E_INVAL;
	if ((in_len && !bridge_guest_memory(in, in_len, 0)) || (out_len && !bridge_guest_memory(out, out_len, 1)))
		return -E_FAULT;
	__atomic_add_fetch(&ns_table[ns].calls, 1, __ATOMIC_RELAXED);
	current_ns = ns;
	return h(in, in_len, out, out_len);
}

static bridge_resolver_fn resolver;

void bridge_set_resolver(bridge_resolver_fn fn)
{
	resolver = fn;
}

void *bridge_symbol(const char *name)
{
	if (!strcmp(name, "nx2_bridge_call"))
		return (void *)nx2_bridge_call;
	// GL functions, called directly by the GL shim (ADR 0015): only names
	// that start with "gl" and are not GLX's, whose work is the shim's.
	if (resolver && name[0] == 'g' && name[1] == 'l' && name[2] != 'X')
		return resolver(name);
	return NULL;
}

uint64_t bridge_calls(uint32_t ns)
{
	return ns < NX2HOST_NAMESPACES ? ns_table[ns].calls : 0;
}
