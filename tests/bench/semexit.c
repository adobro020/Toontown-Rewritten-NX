// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - a POSIX semaphore left behind (Phase 4): sem_open
// makes a file of /dev/shm, maps it shared and the name is unlinked at once,
// as Python's multiprocessing locks do (tqdm makes one, so the launcher's
// patcher does too). The program exits with the semaphore still mapped; in a
// list (runlist.c) the next program must start: gmem_reset() writes such a
// file back before it gives its memory back (patch 0011; the other way round
// it read memory already unmapped and hung the bench, a silent end on the
// console, C1).
#include <fcntl.h>
#include <semaphore.h>
#include <stdio.h>

int main(void)
{
	sem_t *s = sem_open("/nx2-semexit", O_CREAT | O_EXCL, 0600, 1);

	if (s == SEM_FAILED) {
		perror("FAIL: sem_open");
		return 1;
	}
	sem_unlink("/nx2-semexit");
	if (sem_wait(s) || sem_post(s)) {
		perror("FAIL: sem_wait/sem_post");
		return 1;
	}
	printf("a semaphore made, used, left mapped at exit\n");
	printf("PASS\n");
	return 0;
}
