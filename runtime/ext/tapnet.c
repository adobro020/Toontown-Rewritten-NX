// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the guest's eth0 as a TAP device (tapnet.h,
// ADR 0029).
#include <string.h>
#include <lkl.h>
#include <lkl_host.h>
#include "tapnet.h"

// The tun driver's interface (include/uapi/linux/if_tun.h), which LKL does
// not export. Stable kernel ABI.
#define TUN_MISC_MAJOR 10
#define TUN_MINOR 200
#define TUNSETIFF 0x400454ca   // _IOW('T', 202, int)
#define IFF_TAP 0x0002
#define IFF_NO_PI 0x1000
#define ARPHRD_ETHER 1

// A frame and a little: the NAT's frames are at most 1514 bytes (nat.c
// FRAME_MAX), the device's MTU is 1500.
#define FRAME_BUF 2048

// In LKL's own root (before the chroot), never in the guest's.
static const char node[] = "/gx-tap";

static struct lkl_netdev *nat;
static int tap = -1;
static volatile int stopping;
static lkl_thread_t to_nat, to_guest;
static struct lkl_sem *ready;

// Every host thread's task shares host0's descriptor table
// (arch/lkl/kernel/syscalls.c, CLONE_FILES), and so does the guest: a
// descriptor the pump kept there would be one more open file in the
// engine's process (and the bench's stdio placeholders want 0-2). So each
// thread takes a private copy of the table, keeps only the device in it,
// and tapnet_start then closes the device in the shared one.
static int own_table(void)
{
	long unshare[6] = { LKL_CLONE_FILES };
	long below[6] = { 0, tap - 1, 0 }, above[6] = { tap + 1, ~0u, 0 };
	long ret = lkl_syscall(__lkl__NR_unshare, unshare);

	if (!ret && tap > 0)
		ret = lkl_syscall(__lkl__NR_close_range, below);
	if (!ret)
		ret = lkl_syscall(__lkl__NR_close_range, above);
	lkl_host_ops.sem_up(ready);
	return (int)ret;
}

// The guest's frames to the NAT. A short poll so tapnet_stop is seen
// (a read blocked in the kernel would not return when asked to).
static void guest_frames(void *arg)
{
	static uint8_t frame[FRAME_BUF];

	(void)arg;
	if (own_table())
		return;
	while (!stopping) {
		struct lkl_pollfd p = { .fd = tap, .events = LKL_POLLIN };
		long n = lkl_sys_poll(&p, 1, 200);
		struct iovec iov;

		if (n == -LKL_EINTR || n == 0)
			continue;
		if (n < 0)
			break;
		n = lkl_sys_read(tap, (char *)frame, sizeof(frame));
		if (n == -LKL_EAGAIN || n == -LKL_EINTR)
			continue;
		if (n <= 0)
			break;
		iov.iov_base = frame;
		iov.iov_len = (size_t)n;
		nat->ops->tx(nat, &iov, 1);
	}
}

// The NAT's frames to the guest, when its poll says there are some; its
// poll_hup (tapnet_stop) ends it.
static void nat_frames(void *arg)
{
	static uint8_t frame[FRAME_BUF];

	(void)arg;
	if (own_table())
		return;
	for (;;) {
		int what = nat->ops->poll(nat);

		if (what & LKL_DEV_NET_POLL_HUP)
			break;
		if (!(what & LKL_DEV_NET_POLL_RX))
			continue;
		for (;;) {
			struct iovec iov = { .iov_base = frame, .iov_len = sizeof(frame) };
			int len = nat->ops->rx(nat, &iov, 1);

			if (len <= 0)
				break;
			// A frame the device will not take (full queue) is lost, as on
			// a wire; TCP sends it again.
			lkl_sys_write(tap, (const char *)frame, (size_t)len);
		}
	}
}

int tapnet_start(struct lkl_netdev *nat_dev, const uint8_t mac[6])
{
	struct lkl_ifreq ifr;
	long ret;
	int sock, ifindex;

	nat = nat_dev;
	ret = lkl_sys_mknod(node, LKL_S_IFCHR | 0600, TUN_MISC_MAJOR << 8 | TUN_MINOR);
	if (ret < 0)
		return (int)ret;
	tap = (int)lkl_sys_open(node, LKL_O_RDWR | LKL_O_NONBLOCK, 0);
	lkl_sys_unlink(node);
	if (tap < 0)
		return tap;

	// A TAP device (Ethernet frames), no packet-information header: the
	// frames are what the NAT reads and writes.
	memset(&ifr, 0, sizeof(ifr));
	strcpy(ifr.lkl_ifr_name, "eth0");
	ifr.lkl_ifr_flags = IFF_TAP | IFF_NO_PI;
	ret = lkl_sys_ioctl(tap, TUNSETIFF, (long)&ifr);
	if (ret < 0)
		goto fail;

	// The install's address as the card's current one. Its permanent one
	// stays all zero: the tun driver gives a TAP device none, as veth has
	// none.
	sock = (int)lkl_sys_socket(LKL_AF_INET, LKL_SOCK_DGRAM, 0);
	if (sock < 0) {
		ret = sock;
		goto fail;
	}
	memset(&ifr, 0, sizeof(ifr));
	strcpy(ifr.lkl_ifr_name, "eth0");
	ifr.lkl_ifr_hwaddr.sa_family = ARPHRD_ETHER;
	memcpy(ifr.lkl_ifr_hwaddr.sa_data, mac, 6);
	ret = lkl_sys_ioctl(sock, LKL_SIOCSIFHWADDR, (long)&ifr);
	// The index on the same socket: lkl_ifname_to_ifindex leaves its own
	// socket open (tools/lkl/lib/net.c), a descriptor the guest would get.
	if (ret >= 0)
		ret = lkl_sys_ioctl(sock, LKL_SIOCGIFINDEX, (long)&ifr);
	lkl_sys_close(sock);
	if (ret < 0)
		goto fail;
	ifindex = ifr.lkl_ifr_ifindex;

	stopping = 0;
	ready = lkl_host_ops.sem_alloc(0);
	if (!ready) {
		ret = -LKL_ENOMEM;
		goto fail;
	}
	to_nat = lkl_host_ops.thread_create(guest_frames, NULL);
	to_guest = lkl_host_ops.thread_create(nat_frames, NULL);
	if (to_nat)
		lkl_host_ops.sem_down(ready);
	if (to_guest)
		lkl_host_ops.sem_down(ready);
	// Both threads hold their own copy: the shared table (the guest's) no
	// longer has the device.
	lkl_sys_close(tap);
	if (!to_nat || !to_guest) {
		tapnet_stop();
		return -LKL_ENOMEM;
	}
	return ifindex;

fail:
	lkl_sys_close(tap);
	tap = -1;
	return (int)ret;
}

void tapnet_stop(void)
{
	stopping = 1;
	if (nat && nat->ops->poll_hup)
		nat->ops->poll_hup(nat);
	if (to_nat)
		lkl_host_ops.thread_join(to_nat);
	if (to_guest)
		lkl_host_ops.thread_join(to_guest);
	to_nat = to_guest = 0;
}
