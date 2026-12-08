// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - line queues between threads (gq.c).
//
// The login UI runs on the main thread at the display's refresh rate; the
// launcher runs on the runtime's threads. Protocol lines cross between them
// only through these queues, so the UI never waits for the guest
// (docs/ui.md, "Never blocked by the guest"):
//
//   inbound   the host pipe's reader thread pushes each guest line; the UI
//             pops what is there once per frame, never waiting;
//   outbound  the UI pushes its answers and commands; a sender thread pops
//             and writes them to the guest (a write into LKL's pipe can wait
//             for the kernel's lock, which the UI must never do).
//
// A line marked secret (the answer to a `secret` prompt) is wiped from the
// queue's memory as soon as it has been popped and handed on (rule 4).
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __SWITCH__
#include <switch.h>
typedef struct { Mutex m; CondVar c; } gq_sync;
#else
#include <pthread.h>
typedef struct { pthread_mutex_t m; pthread_cond_t c; } gq_sync;
#endif

#define GQ_SECRET 1

typedef struct gq_item {
    struct gq_item *next;
    size_t len;
    int flags;
    char text[];   // NUL-terminated
} gq_item;

typedef struct {
    gq_sync sync;
    gq_item *head, *tail;
    size_t count;
    size_t dropped;   // progress lines dropped while the queue was long
    int closed;
} gq;

void gq_init(gq *q);
// Frees every line left (wiping it). The queue must be idle.
void gq_destroy(gq *q);
// Copies text (len bytes) in. Returns 0, or -1 when memory is short or the
// queue is closed. A progress line is dropped (and counted) when more than
// GQ_SOFT_LIMIT lines wait: the next one carries newer numbers.
#define GQ_SOFT_LIMIT 512
int gq_push(gq *q, const char *text, size_t len, int flags);
// The oldest line, or NULL at once if there is none. The caller frees it
// with gq_free().
gq_item *gq_pop(gq *q);
// The oldest line, waiting for one; NULL once the queue is closed and empty.
gq_item *gq_wait(gq *q);
// No more pushes; wakes every waiter.
void gq_close(gq *q);
size_t gq_count(gq *q);
// Wipes the line's text and frees it.
void gq_free(gq_item *item);

// Overwrites len bytes with zeros in a way the compiler keeps.
void gq_wipe(void *p, size_t len);
