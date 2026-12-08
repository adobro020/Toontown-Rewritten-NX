# 0028 — Each install its own network card address, not one shared by all

Date: 2026-12-07. Status: **accepted** (the owner's decision, 2026-12-07:
option 1; if it does not end code 122, option 2 next, in a form that is
true of gx). It touches gate G8's ground: what the engine is told about the
machine.
Inputs: `docs/hardware/phase-11-20261203-handheld.md` ("What gx answers
differently from Linux"); `third_party/chromium-nx/gx/nat.c` lines 63–64,
177, 930 (Chromium NX at the pinned commit, `docs/upstream-notes.md`);
`runtime/host/nx.c` and `runtime/host/bench.c`, `net_add`.

## Context

Code 122 ("The accounts database rejected your playcookie") ends every
login under gx, on the console and on the bench, and never on Linux, with
stock Box64 or ours, gx's environment or not, the engine's time sync
working or not. What is left is what gx and LKL answer the engine.

An offline comparison found the engine asking, a few seconds after start,
the same questions on both sides: the network interfaces, whether `eth0`
has a `device` (a physical card), one `SIOCETHTOOL` query to the card, the
firmware's identity (DMI) and the machine id. The answers differ:

- **Under gx**, `eth0` is LKL's `virtio_net` card, with a `device` link and
  the permanent address **`52:54:00:12:34:56`**. That address is a constant
  in gx's NAT (`guest_mac`, `nat.c:64`): QEMU's well-known default, the same
  on every console and every bench run of this project.
- **In the accepted Linux container**, `eth0` is a `veth`, no `device` link,
  a permanent address of all zeros.
- DMI is absent under gx and present in the container; the machine id is
  absent on both (so it is not the cause).

Whether the server refuses because of the shared address is **not shown**.
It is the strongest lead: an identity that every user of this project
presents identically, and that looks like a known emulator's. It is also
wrong regardless of code 122: every console running this project looks to
any service like the same device.

The project's rules bound the answer: the game client is not modified
(rule 2), its checks are not worked around, and nothing may impersonate
another device. Whatever gx answers must be **true of gx**.

## Options

1. **A random address per install, kept on the card.** Generated once from
   the host's random source the first time gx starts, stored in
   `sdmc:/switch/Toontown-Rewritten-NX/data/` (rule 6; on the bench, its `data/` folder),
   used at every start. The **locally administered bit set, multicast bit
   clear** (first byte `x2`, `x6`, `xA` or `xE`), which by IEEE's own rule
   marks the address as assigned locally, not burnt into a vendor's card,
   and never in `52:54:00` (QEMU's prefix, itself locally administered, so
   the bits alone do not keep it out). What every virtual machine manager
   does for each VM.
2. **A virtual card with no permanent address**, as a container's `veth`:
   no `device` link, `ETHTOOL_GPERMADDR` all zero. Needs a different LKL
   network device or kernel patches to hide what `virtio_net` reports; the
   card *is* a virtio device under gx, so this makes it look like something
   else.
3. **A new random address at every start.** True, but an identity that
   changes every session; more unusual than either a PC or a VM, and the
   server could read it as evasion.
4. **Leave it.** Every user keeps presenting QEMU's default address.

Not considered: deriving the address from the console (its Wi-Fi card,
serial number or account), which would put a real identifier of the owner's
hardware into a game's hands; copying any real device's address; changing
DMI or anything else in the same step (one change per test, so the result
says which answer mattered).

## Decision

**Option 1.** It removes the shared identity, it is true of gx (a virtual
card with a locally assigned address, as a VM's), it is stable like an
ordinary computer's, and it changes one thing.

How, if accepted:

- A runtime patch to gx's NAT (`runtime/patches/`, rule: upstream changes as
  a patch series with a reason): `nat_create` takes the guest's address
  instead of filling in the constant, and the NAT addresses its frames to
  it (line 177). The gateway's own address is untouched (it never reaches
  the engine as a card).
- `net_add` on the console and the bench reads `data/net-address` (one
  line, `xx:xx:xx:xx:xx:xx`); when absent or malformed it writes a new one
  from the host's random source with the bits above, then flushes it before
  the network starts (a breadcrumb either side, C1).
- The address is never logged (the log says "the network card's address:
  from the card" or "new, written"), never shown, and never leaves the
  console except as the engine itself reads it. It identifies the install,
  so deleting `data/` gives a new one; the README says so.
- A bench test: two runs with the same `data/` give the same address; a
  fresh `data/` gives a different, locally administered, unicast one; the
  guest's `SIOCETHTOOL` `GPERMADDR` returns it.
- **The test of code 122**: one logged-in bench run (`make bench-play`). If
  accepted, the cause is found and the console run follows. If refused, the
  address is ruled out as the only cause and the change stays (it is right
  on its own). The owner's fallback is then **option 2**, done only in a
  form that is true of gx: a network device that really has no permanent
  address (a software device, as a container's `veth`), not the `virtio`
  card patched to report otherwise; if no such form exists, back to the
  owner. DMI, if still needed, gets its own ADR.

Built (2026-12-07): runtime patch 0023 (`nat_create` takes the address;
all zero keeps the old default for other callers), `runtime/ext/netaddr.c`
(`data/net-address`, made from `host_random`, validated on reading), both
hosts' `net_add` (the console: `sdmc:/switch/Toontown-Rewritten-NX/data/net-address`
between `net-address` stage markers; the bench: the folder mounted on
`/mnt/data`, else an address for the run). Tests: `test_netaddr_c.py`
(format, bits, QEMU's prefix refused, kept, replaced when invalid, a new one
per install, a run-only one when the file cannot be written),
`test_nat_c.py` (the default still given back for all zero), and a guest
check on the bench (`ETHTOOL_GPERMADDR` and `SIOCGIFHWADDR` equal the
file; kept across runs; a fresh `data/` gives another; never in a log; name
lookups through the NAT work).

Tested (2026-12-07, the owner's logged-in `make bench-play`, nx2-like, the
recompiler): **refused**, code 122, 79 s after the login (the game server
connected at 91.4 s, refused at 92.1 s). The shared address was not the only
cause. It stays (it is right on its own; the TAP card of ADR 0029 carries
the same address as its current one). The owner's fallback, option 2, is
ADR 0029.

## Consequences

- Each console presents its own address to the engine, as any computer
  does. TTR's servers can tell installs apart, as they can tell any two PCs
  apart. That is what an ordinary client looks like.
- A user who deletes `data/` (or reinstalls) gets a new address, as with a
  reinstalled VM.
- One more file in `data/`; `make deploy` and the release zip never ship it
  (it is made on the console).
- Gate G8 stays open: this is about what the engine is told, which the owner
  decides; it does not answer whether public release is acceptable to TTR.
