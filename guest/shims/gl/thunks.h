// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - how the guest's libGL.so.1 calls the host's GL
// functions directly (ADR 0015). After Chromium NX gx/guest/hostlib.c at
// 8652bc7 (GPL-2.0; THIRD_PARTY.md): each function is a stub of five
// instructions that loads the host function's address from its slot into x16
// and branches to gx_hostcall, which runs it on this thread's host stack with
// the arguments as the caller left them (x0-x7, v0-v7, eight words of stack).
// No lock, no copy, no bridge call: the per-draw path is one load and two
// branches more than a native call (plus gx_hostcall's thread lookup).
//
// The slots are filled when the library is loaded, by name, from gx
// (GX_SYS_HOST_SYMBOL -> the host's eglGetProcAddress). A program can never
// write code (C2), so the spare stubs glXGetProcAddress hands out for other
// names are made ahead of time too, and only their slots are filled later.
#pragma once

#define GX_SYS_HOST_SYMBOL 0x47580001
#define GX_SYS_HOSTCALL 0x47580002

// A stub whose slot is filled from the host: <name>, or a hidden
// nx2_host_<name> for the functions the shim wraps in C (glgetstring.c).
#define NX2_STUB(sym, slot)                                                     \
	__asm__(".text\n"                                                       \
		".balign 4\n"                                                   \
		".type " sym ", %function\n"                                    \
		sym ":\n"                                                       \
		"	adrp x16, " slot "\n"                                   \
		"	ldr x16, [x16, :lo12:" slot "]\n"                       \
		"	adrp x17, nx2gl_hostcall\n"                             \
		"	ldr x17, [x17, :lo12:nx2gl_hostcall]\n"                 \
		"	br x17\n"                                               \
		".size " sym ", .-" sym "\n");
