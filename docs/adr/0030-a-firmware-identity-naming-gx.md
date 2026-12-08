# 0030 — A firmware identity (DMI) that names gx, as a VM's names its hypervisor

Date: 2026-12-07. Status: **accepted** (the owner's decisions of 2026-12-07:
change what gx tells the engine rather than first hiding DMI on the Linux
reference run; the values name this project). Gate G8's ground: what the
engine, and through it TTR's servers, are told about the machine.
Inputs: `docs/hardware/phase-11-20261203-handheld.md` ("The bench with the
TAP card"); the Linux trace (the engine reads `product_uuid` and
`bios_vendor`); LKL at the pin: `drivers/firmware/dmi_scan.c`
(`dmi_scan_machine`, the non-EFI scan of 64 KB from `0xF0000`,
`dmi_save_uuid`), `drivers/firmware/dmi-id.c` (`arch_initcall`).

## Context

Code 122 remains with the network card made as the container's (ADR 0028,
ADR 0029). Of what the engine reads about the machine, the firmware
identity is what still differs: on Linux `/sys/class/dmi/id` exists (in
the accepted container, `bios_vendor` readable, `product_uuid` not), under
gx it does not exist at all, because LKL has no firmware and so no SMBIOS
table. Whether that is why the cookie is refused is **not shown**; the
owner chose to change gx's answer and test it, rather than first make the
Linux run refuse by hiding DMI there.

The rules: true of gx, no impersonation of other devices, no identifier of
the owner's console.

## Options

1. **A table naming this project**: maker `Toontown-Rewritten-NX (unofficial)`, model
   `gx`, firmware the same. True (gx runs the guest, as QEMU's firmware says
   `QEMU`), and it tells TTR's servers this project is in use.
2. **Generic runtime names**: maker `LKL`, model `gx`. True, says nothing
   about the project.
3. **Any real maker or model** (a PC's, the console's): impersonation, or
   an identifier of the owner's hardware. Not considered.
4. **Leave it absent** and test DMI on the Linux side first.

## Decision

**Option 1** (the owner's choice between 1 and 2, after option 4 was
offered first).

How:

- LKL gains `CONFIG_DMI` (an arch symbol of ours that selects the kernel's
  non-EFI scan) and `CONFIG_DMIID` (the kernel's own `/sys/class/dmi/id`).
  `runtime/lkl/dmi/`: `asm/dmi.h` maps the scan's 64 KB from `0xF0000` to a
  window in LKL's memory; `arch/lkl/kernel/dmi.c` builds, at
  `core_initcall` (before `dmi-id`), an SMBIOS 3.0 entry point and table:
  type 0 (firmware: vendor `Toontown-Rewritten-NX (unofficial)`, version `gx`), type 1
  (system: manufacturer `Toontown-Rewritten-NX (unofficial)`, product `gx`, UUID all
  zero), type 127.
- No identifier: no serial number, no UUID (the kernel reads all zero as
  none, so `product_uuid` does not exist), no board, no chassis, no memory
  devices. The other text fields exist and are empty, as the kernel shows
  any a table leaves out. The same on every console: it names the runtime,
  not the machine.
- The kernel's raw-table files (`/sys/firmware/dmi/tables`) carry the same
  table.

## Consequences

- The engine finds a firmware identity, as on a PC or a VM, naming what
  really runs it. TTR's servers may learn from it that this project is in
  use (the owner's choice; G8 stays open).
- Bench test `dmiid` (bench and console lists).
- If code 122 remains, DMI is ruled out. What still differs (the CPU
  count, the memory size, `/proc`, `/`'s filesystem) is next, each with the
  owner's decision.

Tested (2026-12-07, the owner's logged-in `make bench-play`, nx2-like, the
recompiler): **accepted**. The toon selection screen (`AvatarChooser.enter`)
7 s after the game server connected, no code 122, a clean exit. The missing
firmware identity was the cause of code 122 on the bench. The console run
of the same build is next.
