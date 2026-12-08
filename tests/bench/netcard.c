// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - what a program can read of the guest's network
// card (ADR 0028, ADR 0029): a TAP device, as a container's veth is a
// software card. The questions are the ones the engine asks a few seconds
// after it starts (docs/hardware/phase-11-20261203-handheld.md, "What gx
// answers differently from Linux"). The address itself is never printed: it
// identifies the install.
//   - the interfaces: lo and eth0, nothing else;
//   - eth0 has no parent device (/sys/class/net/eth0/device);
//   - its permanent address (ETHTOOL_GPERMADDR) is all zero;
//   - its driver is the kernel's tun;
//   - its current address is locally administered, unicast, not QEMU's;
//   - the host's TAP descriptor is not among the program's, nor its node
//     in /dev.
#include <dirent.h>
#include <net/if.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <linux/ethtool.h>
#include <linux/sockios.h>

static int failures;

static void check(int ok, const char *what)
{
	printf("%s  %s\n", ok ? "  ok" : "FAIL", what);
	if (!ok)
		failures++;
}

int main(void)
{
	struct if_nameindex *names = if_nameindex(), *n;
	struct { struct ethtool_perm_addr head; unsigned char data[32]; } perm;
	struct ethtool_drvinfo drv;
	struct ifreq ifr;
	struct stat st;
	int count = 0, lo = 0, eth0 = 0, sock, zero = 1;
	unsigned char *mac;
	DIR *dev;
	struct dirent *e;

	// No descriptor of the program is a tun device's (the kernel's fdinfo
	// for one has an "iff:" line, the interface it is attached to).
	{
		int tun_fds = 0;
		DIR *fds = opendir("/proc/self/fdinfo");

		while (fds && (e = readdir(fds))) {
			char path[300], line[128];
			FILE *f;

			if (e->d_name[0] == '.')
				continue;
			snprintf(path, sizeof(path), "/proc/self/fdinfo/%s", e->d_name);
			f = fopen(path, "r");
			while (f && fgets(line, sizeof(line), f))
				tun_fds += !strncmp(line, "iff:", 4);
			if (f)
				fclose(f);
		}
		check(fds != NULL, "the program's descriptors can be listed");
		if (fds)
			closedir(fds);
		check(!tun_fds, "no descriptor of the program is the host's TAP device");
	}

	for (n = names; n && n->if_name; n++) {
		count++;
		lo |= !strcmp(n->if_name, "lo");
		eth0 |= !strcmp(n->if_name, "eth0");
	}
	if (names)
		if_freenameindex(names);
	check(count == 2 && lo && eth0, "the interfaces are lo and eth0");
	check(stat("/sys/class/net/eth0/device", &st) != 0, "eth0 has no parent device");

	sock = socket(AF_INET, SOCK_DGRAM, 0);
	memset(&ifr, 0, sizeof(ifr));
	strcpy(ifr.ifr_name, "eth0");
	memset(&perm, 0, sizeof(perm));
	perm.head.cmd = ETHTOOL_GPERMADDR;
	perm.head.size = sizeof(perm.data);
	ifr.ifr_data = (void *)&perm;
	if (ioctl(sock, SIOCETHTOOL, &ifr) == 0) {
		for (unsigned i = 0; i < perm.head.size && i < sizeof(perm.data); i++)
			zero &= perm.data[i] == 0;
		check(zero, "eth0's permanent address is all zero");
	} else {
		check(0, "eth0's permanent address can be asked for");
	}
	memset(&drv, 0, sizeof(drv));
	drv.cmd = ETHTOOL_GDRVINFO;
	ifr.ifr_data = (void *)&drv;
	check(ioctl(sock, SIOCETHTOOL, &ifr) == 0 && !strcmp(drv.driver, "tun"),
	      "eth0's driver is tun");
	memset(&ifr, 0, sizeof(ifr));
	strcpy(ifr.ifr_name, "eth0");
	if (ioctl(sock, SIOCGIFHWADDR, &ifr) == 0) {
		mac = (unsigned char *)ifr.ifr_hwaddr.sa_data;
		check((mac[0] & 3) == 2, "eth0's address is locally administered and unicast");
		check(!(mac[0] == 0x52 && mac[1] == 0x54 && mac[2] == 0x00),
		      "eth0's address is not in QEMU's 52:54:00");
	} else {
		check(0, "eth0's address can be read");
	}
	close(sock);

	dev = opendir("/dev");
	if (dev) {
		int node = 0;

		while ((e = readdir(dev)))
			node |= strstr(e->d_name, "tun") || strstr(e->d_name, "tap") ||
				!strcmp(e->d_name, "net");
		closedir(dev);
		check(!node, "no TUN node in /dev");
	}

	printf(failures ? "FAIL\n" : "PASS\n");
	return failures != 0;
}
