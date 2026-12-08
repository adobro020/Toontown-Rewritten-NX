/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Toontown-Rewritten-NX (unofficial) - the part of LKL's lkl_host.h that gx/nat.c uses, for
 * its unit test on the host (tests/unit/c/test_nat.c): the network device's
 * structure and operations, as in Linux's tools/lkl/include/lkl_host.h at the
 * kernel the runtime builds (lkl_host.h in build/lkl-bench/include).
 */
#ifndef TOONTOWN_REWRITTEN_NX_STUB_LKL_HOST_H
#define TOONTOWN_REWRITTEN_NX_STUB_LKL_HOST_H

#include <stdint.h>
#include <sys/uio.h>

struct lkl_dev_net_ops;

struct lkl_netdev {
	struct lkl_dev_net_ops *ops;
	int id;
	uint8_t has_vnet_hdr: 1;
	uint8_t mac[6];
};

#define LKL_DEV_NET_POLL_RX 1
#define LKL_DEV_NET_POLL_TX 2
#define LKL_DEV_NET_POLL_HUP 4

struct lkl_dev_net_ops {
	int (*tx)(struct lkl_netdev *nd, struct iovec *iov, int cnt);
	int (*rx)(struct lkl_netdev *nd, struct iovec *iov, int cnt);
	int (*poll)(struct lkl_netdev *nd);
	void (*poll_hup)(struct lkl_netdev *nd);
	void (*free)(struct lkl_netdev *nd);
};

#endif
