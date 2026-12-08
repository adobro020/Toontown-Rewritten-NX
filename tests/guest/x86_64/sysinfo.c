// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - x86-64 test: what an x86-64 program learns about
// its system through Box64 and gx, and the calls of Phase 7's start-up
// audit (docs/box64-notes.md §4): the processor count and /proc/cpuinfo,
// /proc/self/exe, sched_getaffinity, prctl, personality, membarrier,
// timerfd, eventfd, epoll, POSIX timers without signals, rlimits, and
// /proc/self/maps. Each check is what the audit decided the answer is.
// Phase 9: service names resolve (the engine asks getaddrinfo for its NTP
// pool by the service "ntp"; without /etc/services that fails).
#define _GNU_SOURCE
#include <errno.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <linux/membarrier.h>
#include <sched.h>
#include <signal.h>
#include <stdint.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/personality.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/timerfd.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>
#include "x64test.h"

static int count_lines(const char *path, const char *prefix, char *first, size_t firstlen)
{
	FILE *f = fopen(path, "r");
	char line[512];
	int n = 0;
	if (!f)
		return -1;
	while (fgets(line, sizeof(line), f))
		if (!prefix || !strncmp(line, prefix, strlen(prefix))) {
			if (!n && first) {
				snprintf(first, firstlen, "%s", line);
				first[strcspn(first, "\n")] = 0;
			}
			n++;
		}
	fclose(f);
	return n;
}

int main(int argc, char **argv)
{
	char buf[512], first[512] = "";

	long ncpu = sysconf(_SC_NPROCESSORS_ONLN);
	cpu_set_t set;
	CPU_ZERO(&set);
	int aff = sched_getaffinity(0, sizeof(set), &set) == 0 ? CPU_COUNT(&set) : -1;
	int procs = count_lines("/proc/cpuinfo", "processor", NULL, 0);
	int models = count_lines("/proc/cpuinfo", "model name", first, sizeof(first));
	printf("sysinfo: %ld processor(s) online, affinity %d, /proc/cpuinfo: %d processor line(s), model \"%s\"\n",
	       ncpu, aff, procs, models > 0 ? first : "-");
	CHECK(ncpu >= 1 && aff >= 1, "processor count");
	CHECK(procs >= 1, "/proc/cpuinfo lists a processor");

	/* cpuid: Box64's own answer */
	unsigned a, b, c, d;
	char vendor[13];
	__asm__("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(0));
	memcpy(vendor, &b, 4); memcpy(vendor + 4, &d, 4); memcpy(vendor + 8, &c, 4); vendor[12] = 0;
	printf("sysinfo: cpuid vendor \"%s\", max leaf %u\n", vendor, a);
	CHECK(a >= 1 && vendor[0], "cpuid");

	ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
	buf[n > 0 ? n : 0] = 0;
	const char *base = strrchr(argv[0], '/');
	printf("sysinfo: /proc/self/exe -> %s\n", buf);
	CHECK(n > 0 && strstr(buf, base ? base + 1 : argv[0]), "/proc/self/exe names this program, not box64");

	CHECK(prctl(PR_SET_NAME, "x64-sysinfo") == 0, "prctl(PR_SET_NAME)");
	char name[17] = "";
	CHECK(prctl(PR_GET_NAME, name) == 0 && !strcmp(name, "x64-sysinfo"), "prctl(PR_GET_NAME): %s", name);

	errno = 0;
	int pers = personality(0xffffffff);
	printf("sysinfo: personality = %#x, errno %d\n", pers, errno);
	long mb = syscall(SYS_membarrier, MEMBARRIER_CMD_QUERY, 0, 0);
	printf("sysinfo: membarrier(QUERY) = %ld, errno %d\n", mb, mb < 0 ? errno : 0);

	struct utsname u;
	uname(&u);
	printf("sysinfo: uname %s %s %s\n", u.sysname, u.release, u.machine);

	/* timerfd: 30 ms, one expiry */
	int tfd = timerfd_create(CLOCK_MONOTONIC, 0);
	struct itimerspec its = { .it_value = { 0, 30 * 1000 * 1000 } };
	CHECK(tfd >= 0 && timerfd_settime(tfd, 0, &its, NULL) == 0, "timerfd: %s", strerror(errno));
	uint64_t exp = 0;
	CHECK(read(tfd, &exp, 8) == 8 && exp == 1, "timerfd expired %llu time(s)", (unsigned long long)exp);
	close(tfd);

	/* eventfd and epoll */
	int efd = eventfd(0, EFD_NONBLOCK), ep = epoll_create1(0);
	struct epoll_event ev = { .events = EPOLLIN, .data.u32 = 77 }, got;
	CHECK(efd >= 0 && ep >= 0 && epoll_ctl(ep, EPOLL_CTL_ADD, efd, &ev) == 0, "eventfd + epoll");
	CHECK(epoll_wait(ep, &got, 1, 0) == 0, "epoll: nothing yet");
	uint64_t one = 5;
	CHECK(write(efd, &one, 8) == 8, "eventfd write");
	CHECK(epoll_wait(ep, &got, 1, 1000) == 1 && got.data.u32 == 77, "epoll woken by eventfd");
	CHECK(read(efd, &one, 8) == 8 && one == 5, "eventfd read %llu", (unsigned long long)one);
	close(efd);
	close(ep);

	/* A POSIX timer that notifies nobody (no signal can be delivered): armed, read back. */
	timer_t tid;
	struct sigevent sev = { .sigev_notify = SIGEV_NONE };
	struct itimerspec left, arm = { .it_value = { 5, 0 } };
	CHECK(timer_create(CLOCK_MONOTONIC, &sev, &tid) == 0 && timer_settime(tid, 0, &arm, NULL) == 0,
	      "timer_create(SIGEV_NONE): %s", strerror(errno));
	CHECK(timer_gettime(tid, &left) == 0 && left.it_value.tv_sec >= 4, "timer_gettime: %ld s left",
	      (long)left.it_value.tv_sec);
	timer_delete(tid);

	struct rlimit rl;
	CHECK(getrlimit(RLIMIT_STACK, &rl) == 0, "getrlimit(RLIMIT_STACK)");
	struct rusage ru;
	CHECK(getrusage(RUSAGE_SELF, &ru) == 0, "getrusage");

	int maps = count_lines("/proc/self/maps", NULL, first, sizeof(first));
	printf("sysinfo: /proc/self/maps has %d line(s); first: %s\n", maps, maps > 0 ? first : "-");
	CHECK(maps > 3, "/proc/self/maps lists the address space");
	if (argc > 1 && !strcmp(argv[1], "--maps")) {   /* the whole map, for docs/box64-notes.md */
		FILE *f = fopen("/proc/self/maps", "r");
		while (f && fgets(buf, sizeof(buf), f))
			printf("maps: %s", buf);
		if (f)
			fclose(f);
	}
	{
		// Phase 9: the engine's NTP lookup names the service (netbase's
		// /etc/services in the image).
		// The result is glibc's static buffer: read each before the next call.
		struct servent *e = getservbyname("ntp", "udp");
		int ntp = e ? ntohs((uint16_t)e->s_port) : -1, https;

		e = getservbyname("https", "tcp");
		https = e ? ntohs((uint16_t)e->s_port) : -1;
		CHECK(ntp == 123, "getservbyname(ntp, udp): %d (-1: not found; no /etc/services?)", ntp);
		CHECK(https == 443, "getservbyname(https, tcp): %d", https);
		printf("sysinfo: services ntp/udp %d, https/tcp %d\n", ntp, https);
	}
	return x64_done();
}
