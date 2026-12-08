// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the hostcall bridge skeleton (work item 6): the ABI,
// a ping per namespace, a log line (with a secret in it that the host's
// redaction filter must remove: the bench script checks the log), sys.info,
// and an unknown function answered with ENOSYS.
#include <errno.h>
#include <stdio.h>
#include "nx2host.h"

int main(void)
{
	static const char *const names[] = { "sys", "ui", "jit", "gl", "audio", "input" };
	struct nx2host_info info;
	int failures = 0, v = nx2host_version();

	printf("bridge: host ABI %d, ours %d\n", v, NX2HOST_ABI);
	if (v != NX2HOST_ABI)
		failures++;
	for (int ns = 0; ns < NX2HOST_NAMESPACES; ns++) {
		struct nx2host_ping p;
		int r = nx2host_ping(ns, 0x1234 + ns, &p);

		printf("ping %s: %d, echo %#x, version %u\n", names[ns], r, p.value, p.version);
		if (r || p.value != 0x1234u + ns)
			failures++;
	}
	if (nx2host_log(NX2HOST_LOG_INFO, "bridge test line, password=hunter2-not-real"))
		failures++;
	if (nx2host_info(&info)) {
		failures++;
	} else {
		printf("info: host %u, nx2-like %u, %u threads, %llu KB committed, %llu blocks (at most %llu), "
		       "%u code mappings (at most %u)\n", info.host, info.nx2like, info.threads,
		       (unsigned long long)(info.committed / 1024), (unsigned long long)info.blocks,
		       (unsigned long long)info.blocks_peak, info.code, info.code_peak);
		if (info.threads != 1 || !info.committed)
			failures++;
	}
	// 63: a function no namespace has (the gl namespace has 1-8 since Phase 8).
	if (nx2host_call(NX2HOST_GL, 63, NULL, 0, NULL, 0) != -ENOSYS) {
		printf("FAIL: an unknown function did not answer ENOSYS\n");
		failures++;
	}
	if (nx2host_call(NX2HOST_SYS, 2, NULL, 0, (void *)8, 64) != -EFAULT) {
		printf("FAIL: a bad pointer did not answer EFAULT\n");
		failures++;
	}
	printf("%s\n", failures ? "FAIL" : "PASS");
	return failures ? 1 : 0;
}
