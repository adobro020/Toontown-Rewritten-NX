# 0029 — The guest's card a TAP device, a software card with no permanent address

Date: 2026-12-07. Status: **accepted** (the owner's decision of 2026-12-07,
recorded in ADR 0028: if option 1 does not end code 122, option 2, in a form
that is true of gx). Gate G8's ground: what the engine is told about the
machine.
Inputs: ADR 0028 and its test; `docs/hardware/phase-11-20261203-handheld.md`
("What gx answers differently from Linux", "The bench with its own card
address"); LKL at the pin (`runtime/lkl/pin.env`): `arch/lkl/kernel/syscalls.c`
(host tasks share host0's descriptor table, `CLONE_FILES`),
`tools/lkl/lib/net.c` (`lkl_ifname_to_ifindex` leaves its socket open),
`drivers/net/tun.c`.

## Context

With its own address (ADR 0028) the bench is still refused with code 122.
What the engine reads of the card still differs from the accepted Linux
container in kind: under gx, LKL's `virtio_net`, a device with a parent on
a virtio bus (`/sys/class/net/eth0/device`) and a permanent hardware
address; in the container, a `veth`, no parent device, a permanent address
of all zero.

## Options

1. **A TAP device as `eth0`** (the kernel's own `tun` driver, `CONFIG_TUN`):
   a software card. The driver gives it no permanent address and no parent
   device, and reports itself as `tun` (bus `tap`). Two host threads move
   whole Ethernet frames between it and gx's NAT through the NAT's existing
   `lkl_netdev` operations.
2. **A `veth` pair** with frames taken from the peer by a packet socket:
   the container's exact driver, but the peer is a second card the engine
   would list (it lists the interfaces), unless it is moved to another
   network namespace; more kernel options, more parts.
3. **The `virtio` card patched** to hide its parent and its permanent
   address: a card that says it is something else. Refused by the owner's
   condition.

## Decision

**Option 1.** It is true of gx (the card *is* a software device, made by
the kernel's own driver, saying what it is), it has the container's
profile in what the engine asks (no parent, no permanent address), and it
adds only `eth0`.

How (`runtime/ext/tapnet.c`, both hosts' `net_add`/`net_up`):

- LKL gains `CONFIG_TUN` (`runtime/lkl/build.sh` OPTIONS; the recorded
  configs gain that one line).
- Before the chroot, the host makes the TUN node in LKL's own root (never
  the guest's), opens it, removes the node, attaches `eth0` with
  `IFF_TAP | IFF_NO_PI`, and sets the install's address (ADR 0028) as the
  card's current one. Its permanent one stays all zero.
- Every host thread's task shares host0's descriptor table, and so does the
  guest: a descriptor kept there would be one more open file in the
  engine's process. So each pump thread takes a private copy of the table
  (`unshare(CLONE_FILES)`), keeps only the device in it, and the host then
  closes it in the shared table. `lkl_ifname_to_ifindex` is not used (it
  leaves a socket open in the shared table).
- The guest's frames: a 200 ms `poll` on the device, then `read`, then the
  NAT's `tx`. The NAT's frames: its own `poll` (the host sockets), then
  `rx`, then `write` to the device. The 200 ms is only how soon a stop is
  seen; frames wake the poll at once.
- The console logs `tap` stage markers around the start (C1).

## Consequences

- The engine sees a software card with no hardware address of its own, as
  in a Linux container. No card claims to be another.
- Bench test `netcard` (bench and console lists): lo and eth0 only, no
  parent device, permanent address all zero, driver `tun`, the address
  locally administered and not QEMU's, no TUN descriptor or node in the
  guest.
- Two host threads instead of LKL's virtio network thread.
- If code 122 remains, the card is ruled out as the cause. What is left of
  the differences found (DMI, the CPU count, memory, `/proc`) gets its own
  ADR and the owner's decision.

Tested (2026-12-07, the owner's logged-in `make bench-play`): **refused**,
code 122, 29 s after the login. The card is ruled out as the cause; the TAP
card stays. Next: the accepted Linux run made more like gx, one difference
at a time (`make human-run … DMI=off` first), before anything else gx
answers is changed.
