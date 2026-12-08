// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - ro_jit_limit() and ro_jit_limit_from_env()
// (runtime/ext/rolimit.h, ADR 0027): RO's JIT records for this program,
// from HEN's protocol version. The numbers are kaiHEN's own
// (ro/source/session.h at 3695f36 and 605b6ba; protocol.h per release,
// docs/upstream-notes.md): every release before the shared table, and
// 20261201 which has it but cannot be told apart, keep 512.
#include <stdio.h>
#include "rolimit.h"

static int failures;

static void expect(const char *what, uint32_t got, uint32_t want)
{
	if (got != want) {
		printf("FAIL %s: got %u, wanted %u\n", what, got, want);
		failures++;
	}
}

int main(void)
{
	expect("the per-client share", RO_JIT_PER_CLIENT, 3584);
	// No answer from HEN: an older kaiHEN, or none.
	expect("unknown", ro_jit_limit(0, 0), 512);
	expect("unknown, whatever the field says", ro_jit_limit(0, 14), 512);
	// kaiHEN 20261117.1 .. 20261127.1 (protocol 7), 20261128 .. 20261201 (13).
	expect("protocol 7", ro_jit_limit(1, 7), 512);
	expect("protocol 13", ro_jit_limit(1, 13), 512);
	// kaiHEN 20261201.1 (14) and later.
	expect("protocol 14", ro_jit_limit(1, 14), 3584);
	expect("protocol 15", ro_jit_limit(1, 15), 3584);
	expect("protocol 0", ro_jit_limit(1, 0), 512);
	// The bench's GX_KAIHEN_PROTOCOL.
	expect("env unset", ro_jit_limit_from_env(NULL), 512);
	expect("env empty", ro_jit_limit_from_env(""), 512);
	expect("env 13", ro_jit_limit_from_env("13"), 512);
	expect("env 14", ro_jit_limit_from_env("14"), 3584);
	expect("env 99", ro_jit_limit_from_env("99"), 3584);
	expect("env not a number", ro_jit_limit_from_env("new"), 512);
	expect("env trailing text", ro_jit_limit_from_env("14x"), 512);
	expect("env negative", ro_jit_limit_from_env("-14"), 512);
	expect("env too large", ro_jit_limit_from_env("99999999999999999999"), 512);
	printf("rolimit: %d failures\n", failures);
	return failures != 0;
}
