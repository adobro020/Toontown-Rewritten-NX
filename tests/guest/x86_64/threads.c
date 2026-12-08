// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - x86-64 test: threads. Eight threads share a
// counter behind a mutex (contention), each keeps a total in thread-local
// storage (__thread, the engine's own TLS is local-exec), a condition
// variable hands a value from one thread to another, and a barrier lines
// them up. Under Box64 each x86 thread is a host thread with its own
// emulator; under gx each is a guest thread with its own TPIDR_EL0.
#include <pthread.h>
#include <stdint.h>
#include <string.h>
#include "x64test.h"

#define THREADS 8
#define ROUNDS 20000

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cond = PTHREAD_COND_INITIALIZER;
static pthread_barrier_t barrier;
static long counter;
static int handed, handed_value;
static __thread long mine;
static __thread char tls_name[16];

static void *worker(void *arg)
{
	long id = (long)(intptr_t)arg;

	snprintf(tls_name, sizeof(tls_name), "worker-%ld", id);
	pthread_barrier_wait(&barrier);
	for (int i = 0; i < ROUNDS; i++) {
		pthread_mutex_lock(&lock);
		counter++;
		pthread_mutex_unlock(&lock);
		mine += id;
	}
	if (id == 3) {
		pthread_mutex_lock(&lock);
		handed_value = 4242;
		handed = 1;
		pthread_cond_broadcast(&cond);
		pthread_mutex_unlock(&lock);
	}
	/* Each thread's TLS is its own: the name it wrote is still its own. */
	char want[16];
	snprintf(want, sizeof(want), "worker-%ld", id);
	if (strcmp(tls_name, want))
		return (void *)-1;
	return (void *)(intptr_t)mine;
}

int main(void)
{
	pthread_t t[THREADS];

	mine = 7;
	pthread_barrier_init(&barrier, NULL, THREADS);
	for (long i = 0; i < THREADS; i++)
		CHECK(pthread_create(&t[i], NULL, worker, (void *)(intptr_t)i) == 0, "pthread_create %ld", i);
	pthread_mutex_lock(&lock);
	while (!handed)
		pthread_cond_wait(&cond, &lock);
	pthread_mutex_unlock(&lock);
	CHECK(handed_value == 4242, "condition variable handed %d", handed_value);
	for (long i = 0; i < THREADS; i++) {
		void *r;
		pthread_join(t[i], &r);
		CHECK((intptr_t)r == i * ROUNDS, "thread %ld: TLS total %ld, wanted %ld", i, (long)(intptr_t)r,
		      i * ROUNDS);
	}
	CHECK(counter == (long)THREADS * ROUNDS, "counter %ld, wanted %ld", counter, (long)THREADS * ROUNDS);
	CHECK(mine == 7, "main thread's TLS changed to %ld", mine);
	printf("threads: %d threads x %d locked increments = %ld\n", THREADS, ROUNDS, counter);
	return x64_done();
}
