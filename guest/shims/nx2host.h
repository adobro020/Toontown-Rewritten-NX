// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - libnx2host: how a guest program asks the host for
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
	NX2HOST_GL = 3,     // EGL/GL for the GLX shim (Phase 8, below)
	NX2HOST_AUDIO = 4,  // audio out (Phase 8, below)
	NX2HOST_INPUT = 5,  // pad, touch, mouse, keyboard (Phase 8, below)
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

// ---------------------------------------------------------------------------
// gl (version 1, Phase 8; ADR 0015): the one window and its GL contexts, for
// the GLX shim (guest/shims/gl). The GL functions themselves are not bridge
// calls: the shim asks gx for each host function by name
// (GX_SYS_HOST_SYMBOL "glDrawArrays" ...) and calls it directly through
// gx_hostcall, on the calling thread, with no copy and no lock. These calls
// are for what happens a few times per frame at most.
//
// Surfaces: 1 is the window (the whole screen); others are off-screen
// buffers made with NX2HOST_GL_SURFACE. Contexts and surfaces are numbers > 0.
#define NX2HOST_GL_INFO 1          // out: struct nx2host_gl_info
#define NX2HOST_GL_CONTEXT 2       // in: struct nx2host_gl_context; answers the id
#define NX2HOST_GL_CONTEXT_FREE 3  // in: uint32_t id
#define NX2HOST_GL_SURFACE 4       // in: struct nx2host_gl_surface; answers the id
#define NX2HOST_GL_SURFACE_FREE 5  // in: uint32_t id
#define NX2HOST_GL_MAKE_CURRENT 6  // in: struct nx2host_gl_current (this thread)
#define NX2HOST_GL_SWAP 7          // in: uint32_t surface; out: struct nx2host_gl_swap
#define NX2HOST_GL_INTERVAL 8      // in: int32_t swap interval for the window
#define NX2HOST_GL_WINDOW 1
#define NX2HOST_GL_CONFIGS 2       // config 0: RGBA8 + D24S8; 1: RGBA8 only

struct nx2host_gl_info {
	uint32_t size;
	uint32_t width, height;    // the screen, which the one window fills
	uint32_t refresh_hz;
	uint32_t serial;           // changes when the mode does (dock, undock)
	uint32_t docked;
	uint32_t version;          // the context the host gives: major * 10 + minor
	uint32_t pad;
	char renderer[128];        // for the log (GL_RENDERER of the first context)
};

struct nx2host_gl_context {
	uint32_t size;
	uint32_t config;           // 0 or 1 (NX2HOST_GL_CONFIGS)
	uint32_t share;            // a context to share objects with, or 0
	uint32_t major, minor;     // what the program asked for (logged; the host
	uint32_t flags;            // always makes a compatibility context: ADR 0015)
};

struct nx2host_gl_surface {
	uint32_t size;
	uint32_t config;
	uint32_t width, height;
};

struct nx2host_gl_current {
	uint32_t size;
	uint32_t context;          // 0: release this thread's context
	uint32_t draw, read;       // surfaces (0 with a context: none, as EGL allows)
};

struct nx2host_gl_swap {
	uint32_t size;
	uint32_t pad;
	uint64_t frame;            // frames swapped on the window so far
	uint64_t ns;               // host time of this swap
};

// ---------------------------------------------------------------------------
// audio (version 1, Phase 8; ADR 0016): streams of 16-bit stereo frames at
// the host's rate, mixed by the host and played (the console's audio out, or
// the bench's file sink). The guest's libasound.so.2 (guest/shims/alsa) is the
// only caller; OpenAL Soft above it does the mixing and the resampling.
#define NX2HOST_AUDIO_OPEN 1       // in: struct nx2host_audio_open; answers the id
#define NX2HOST_AUDIO_WRITE 2      // in: struct nx2host_audio_write; answers frames taken
#define NX2HOST_AUDIO_QUEUED 3     // in: uint32_t id; answers frames not played yet
#define NX2HOST_AUDIO_DROP 4       // in: uint32_t id; forgets what is queued
#define NX2HOST_AUDIO_CLOSE 5      // in: uint32_t id
#define NX2HOST_AUDIO_STATS 6      // out: struct nx2host_audio_stats
#define NX2HOST_AUDIO_RATE 48000   // the host's rate (the console's audio out)

struct nx2host_audio_open {
	uint32_t size;
	uint32_t rate;             // must be NX2HOST_AUDIO_RATE
	uint32_t channels;         // must be 2
	uint32_t buffer;           // frames the stream may queue
};

struct nx2host_audio_write {
	uint32_t size;
	uint32_t id;
	uint64_t frames;           // guest address of count frames (int16 L, R)
	uint32_t count;
	uint32_t pad;
};

struct nx2host_audio_stats {
	uint32_t size;
	uint32_t streams;          // open now
	uint64_t played;           // frames the device took since start
	uint64_t underruns;        // times a running stream had nothing to give
	uint64_t silent;           // frames of silence given for those
};

// ---------------------------------------------------------------------------
// input (version 1, Phase 8; ADR 0017): what the host's input service made of
// the pad, touch screen, Joy-Con 2 mouse, USB keyboard and mouse (with the
// controller profile applied) and of mode changes, as a queue of events the
// X11 shim (guest/shims/x11) turns into X events.
#define NX2HOST_INPUT_POLL 1       // out: struct nx2host_input_event[]; answers the count
#define NX2HOST_INPUT_SET 2        // in: struct nx2host_input_set
#define NX2HOST_INPUT_CURSOR 3     // in: struct nx2host_cursor_image, then its pixels (Phase 9)
#define NX2HOST_INPUT_MAX 64       // events per poll, at most
#define NX2HOST_CURSOR_MAX 64      // a cursor image's sides, at most (XQueryBestCursor's answer)

enum nx2host_input_type {
	NX2_EV_KEY = 1,            // code: X keysym; flags & 1: pressed
	NX2_EV_BUTTON = 2,         // code: X button 1-7; flags & 1: pressed
	NX2_EV_MOTION = 3,         // x, y: the pointer's position on the screen
	NX2_EV_RELATIVE = 4,       // x, y: movement (relative pointer mode)
	NX2_EV_MODE = 5,           // x, y: the screen's new size (dock, undock)
	NX2_EV_FOCUS = 6,          // flags & 1: the game has the console again
};

struct nx2host_input_event {
	uint16_t type;
	uint16_t flags;
	uint32_t code;
	int32_t x, y;
	uint64_t ns;               // host time it happened
};

// The program's cursor (Phase 9, issue #35): the image the host draws at the
// pointer, over each frame, while the program shows a pointer. width x height
// ARGB pixels (premultiplied, as Xcursor's) follow the header, rows from the
// top; width 0: the program's cursor has no image (a font or glyph cursor),
// the host draws its own arrow.
struct nx2host_cursor_image {
	uint32_t size;             // of this header
	uint32_t width, height;    // NX2HOST_CURSOR_MAX at most
	int32_t hot_x, hot_y;      // the pixel that is the pointer's position
};

struct nx2host_input_set {
	uint32_t size;
	uint32_t relative;         // 1: the program wants movement, not position
	uint32_t cursor;           // 1: the program shows a pointer
	uint32_t text;             // 1: open the software keyboard now (chat)
	int32_t x, y;              // the pointer as the program last placed it
};

// ---------------------------------------------------------------------------
// jit (version 1, Phase 10; ADR 0025, docs/jit-design.md): staged JIT regions
// for Box64's recompiler. A region is an execute mapping X (read and execute;
// never writable by the guest) and a separate staging buffer S (read and
// write, not an alias of X), with X = S + (x - s) throughout. Bytes become
// executable when published (copied S -> X by the platform: RO on the
// console). A publish invalidates the instruction cache of the calling
// thread only: every other thread syncs (NX2HOST_JIT_SYNC) before it enters
// code published after its last sync. The host counts publishes in a global
// epoch, readable by the guest at info.epoch, so a thread can tell cheaply
// whether it is behind.
#define NX2HOST_JIT_INFO 1         // out: struct nx2host_jit_info
#define NX2HOST_JIT_REGION 2       // in: struct nx2host_jit_region (size); out: the same, filled
#define NX2HOST_JIT_PUBLISH 3      // in: struct nx2host_jit_publish, then its ranges; out: struct nx2host_jit_epochs
#define NX2HOST_JIT_SYNC 4         // out: struct nx2host_jit_epochs (this thread's, after)
#define NX2HOST_JIT_STATS 5        // out: struct nx2host_jit_stats
#define NX2HOST_JIT_VIOLATION 6    // in: struct nx2host_jit_violation (the guest's own checks)
#define NX2HOST_JIT_MAX_REGIONS 16 // the prompt's budget for the recompiler (C2: RO's 512, or 3584 from kaiHEN 20261201.1, are shared)
#define NX2HOST_JIT_MAX_RANGES 64  // ranges per publish

struct nx2host_jit_info {
	uint32_t size;
	uint32_t max_regions;      // how many regions the host gives at most
	uint64_t epoch;            // address of the global publish epoch (uint64_t, host memory)
	uint32_t check;            // 1: the guest should check every entry (the bench's nx2-like mode)
	uint32_t host;             // 1: PC bench, 2: Switch 2
	uint64_t latency_ns;       // what a 4 KB publish costs on this host (informative)
};

struct nx2host_jit_region {
	uint32_t size;
	uint32_t id;               // out: 1..max_regions
	uint64_t bytes;            // in: wanted (a multiple of 64 KB); out: given
	uint64_t s;                // out: the staging buffer (the guest writes here)
	uint64_t x;                // out: the execute mapping (the guest jumps here)
};

struct nx2host_jit_range {
	uint64_t offset;           // from the region's start
	uint64_t bytes;
};

struct nx2host_jit_publish {
	uint32_t size;             // of this header
	uint32_t id;               // the region
	uint32_t count;            // ranges that follow, 1..NX2HOST_JIT_MAX_RANGES
	uint32_t pad;
};

struct nx2host_jit_epochs {
	uint32_t size;
	uint32_t pad;
	uint64_t epoch;            // the global epoch after the call
	uint64_t seen;             // this thread's: everything up to it is safe to enter
};

struct nx2host_jit_stats {
	uint32_t size;
	uint32_t regions;          // made so far (each one code mapping, C2)
	uint64_t bytes;            // of X in them (as much again of staging)
	uint64_t publishes, published, publish_ns;   // count, bytes, time spent
	uint64_t syncs, synced_ranges, wraps;        // syncs that invalidated, ranges, journal overruns
	uint64_t violations;       // reported by the guest or found by the host
	uint64_t epoch;
};

enum { NX2HOST_JIT_V_ENTRY = 1, NX2HOST_JIT_V_COUNTER = 2, NX2HOST_JIT_V_RANGE = 3 };
struct nx2host_jit_violation {
	uint32_t size;
	uint32_t kind;             // NX2HOST_JIT_V_*
	uint64_t x;                // where (an address in X)
	uint64_t block_epoch;      // the epoch the code was published at
	uint64_t thread_epoch;     // what the entering thread had seen
};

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
