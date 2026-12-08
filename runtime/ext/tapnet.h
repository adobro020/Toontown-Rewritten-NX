// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the guest's eth0 as a TAP device (ADR 0029).
//
// gx gave the guest LKL's virtio card: a device with a parent on a virtio
// bus (/sys/class/net/eth0/device) and a permanent hardware address. Linux
// in a container, where the game is accepted, has a veth: a software card,
// no parent device, a random current address and no permanent one. A TAP
// device is the same kind of card, made by the kernel's own tun driver, and
// what it reports is true of it: nothing here makes any card claim to be
// something else.
//
// Two host threads move whole Ethernet frames between the TAP device and
// gx's NAT, through the NAT's lkl_netdev operations (the ones LKL's virtio
// backend called): the guest's frames to the NAT's tx, the NAT's frames to
// the device when its poll says there are some.
#ifndef NX2_TAPNET_H
#define NX2_TAPNET_H

#include <stdint.h>

struct lkl_netdev;

// After lkl_start_kernel and before the chroot (the TUN node is made in
// LKL's own root, opened, and removed, so the guest never sees it). Makes
// eth0, gives it mac (the install's, netaddr.h), starts the threads.
// Returns eth0's ifindex, or a negative LKL error.
int tapnet_start(struct lkl_netdev *nat, const uint8_t mac[6]);

// Stops both threads (before the kernel halts).
void tapnet_stop(void);

#endif
