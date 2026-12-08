// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - line queues between threads (see gq.h).
#include <stdlib.h>
#include <string.h>
#include "gq.h"

#ifdef __SWITCH__
static void s_init(gq_sync *s) { mutexInit(&s->m); condvarInit(&s->c); }
static void s_lock(gq_sync *s) { mutexLock(&s->m); }
static void s_unlock(gq_sync *s) { mutexUnlock(&s->m); }
static void s_wait(gq_sync *s) { condvarWait(&s->c, &s->m); }
static void s_wake(gq_sync *s) { condvarWakeAll(&s->c); }
static void s_destroy(gq_sync *s) { (void)s; }
#else
static void s_init(gq_sync *s) { pthread_mutex_init(&s->m, NULL); pthread_cond_init(&s->c, NULL); }
static void s_lock(gq_sync *s) { pthread_mutex_lock(&s->m); }
static void s_unlock(gq_sync *s) { pthread_mutex_unlock(&s->m); }
static void s_wait(gq_sync *s) { pthread_cond_wait(&s->c, &s->m); }
static void s_wake(gq_sync *s) { pthread_cond_broadcast(&s->c); }
static void s_destroy(gq_sync *s) { pthread_cond_destroy(&s->c); pthread_mutex_destroy(&s->m); }
#endif

void gq_wipe(void *p, size_t len)
{
    volatile unsigned char *v = p;

    while (len--)
        *v++ = 0;
}

void gq_init(gq *q)
{
    memset(q, 0, sizeof(*q));
    s_init(&q->sync);
}

void gq_free(gq_item *item)
{
    if (!item)
        return;
    gq_wipe(item->text, item->len);
    free(item);
}

void gq_destroy(gq *q)
{
    gq_item *it = q->head;

    while (it) {
        gq_item *next = it->next;
        gq_free(it);
        it = next;
    }
    q->head = q->tail = NULL;
    q->count = 0;
    s_destroy(&q->sync);
}

static int is_progress(const char *text, size_t len)
{
    static const char key[] = "\"type\":\"progress\"";

    for (size_t i = 0; i + sizeof(key) - 1 <= len && i < 64; i++)
        if (!memcmp(text + i, key, sizeof(key) - 1))
            return 1;
    return 0;
}

int gq_push(gq *q, const char *text, size_t len, int flags)
{
    gq_item *it;

    s_lock(&q->sync);
    if (q->closed) {
        s_unlock(&q->sync);
        return -1;
    }
    if (q->count > GQ_SOFT_LIMIT && is_progress(text, len)) {
        q->dropped++;
        s_unlock(&q->sync);
        return 0;
    }
    s_unlock(&q->sync);
    it = malloc(sizeof(*it) + len + 1);
    if (!it)
        return -1;
    it->next = NULL;
    it->len = len;
    it->flags = flags;
    memcpy(it->text, text, len);
    it->text[len] = 0;
    s_lock(&q->sync);
    if (q->closed) {
        s_unlock(&q->sync);
        gq_free(it);
        return -1;
    }
    if (q->tail)
        q->tail->next = it;
    else
        q->head = it;
    q->tail = it;
    q->count++;
    s_wake(&q->sync);
    s_unlock(&q->sync);
    return 0;
}

static gq_item *take_locked(gq *q)
{
    gq_item *it = q->head;

    if (it) {
        q->head = it->next;
        if (!q->head)
            q->tail = NULL;
        q->count--;
        it->next = NULL;
    }
    return it;
}

gq_item *gq_pop(gq *q)
{
    gq_item *it;

    s_lock(&q->sync);
    it = take_locked(q);
    s_unlock(&q->sync);
    return it;
}

gq_item *gq_wait(gq *q)
{
    gq_item *it;

    s_lock(&q->sync);
    while (!q->head && !q->closed)
        s_wait(&q->sync);
    it = take_locked(q);
    s_unlock(&q->sync);
    return it;
}

void gq_close(gq *q)
{
    s_lock(&q->sync);
    q->closed = 1;
    s_wake(&q->sync);
    s_unlock(&q->sync);
}

size_t gq_count(gq *q)
{
    size_t n;

    s_lock(&q->sync);
    n = q->count;
    s_unlock(&q->sync);
    return n;
}
