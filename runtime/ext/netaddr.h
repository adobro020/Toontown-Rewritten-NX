// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the guest network card's address, one per install
// (ADR 0028). gx's NAT used to give every guest QEMU's default address,
// 52:54:00:12:34:56, which programs read as the machine's card: every
// console running this project looked like the same device. Now each
// install makes its own the first time, from the host's random source, and
// keeps it in data/net-address. It is locally administered and unicast (the
// first byte's low bits 10), as a virtual machine's: true of gx's card; and
// never in QEMU's 52:54:00. Nothing is derived from the console's own
// identifiers. The address identifies the install, so it is never logged.
#ifndef NX2_NETADDR_H
#define NX2_NETADDR_H

#include <stddef.h>
#include <stdint.h>

enum netaddr_from {
	NETADDR_LOADED,     // read from the file
	NETADDR_MADE,       // the file was absent or not a valid address: a new one, written
	NETADDR_THIS_RUN,   // a new one that could not be written: this run only
};

// 0 and the address in mac[6] when text is "xx:xx:xx:xx:xx:xx" (a newline
// may follow) and the address is locally administered, unicast and not in
// 52:54:00; -1 otherwise.
int netaddr_parse(const char *text, uint8_t mac[6]);

// "xx:xx:xx:xx:xx:xx" into out (18 bytes with the NUL).
void netaddr_format(const uint8_t mac[6], char out[18]);

// A new locally administered unicast address from random().
void netaddr_make(uint8_t mac[6], void (*random)(void *buf, size_t len));

// The install's address: path's if valid, else a new one written to path.
// path may be NULL (no data folder): a new one for this run.
enum netaddr_from netaddr_get(const char *path, uint8_t mac[6], void (*random)(void *buf, size_t len));

#endif
