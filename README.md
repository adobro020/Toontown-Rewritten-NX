# Toontown-Rewritten-NX (unofficial)

An **unofficial** homebrew application, in development, that aims to play
Toontown Rewritten on a Nintendo Switch 2 running kaiHEN, with a second,
untested build for a Switch 1 running Atmosphère. It runs the
unmodified Simple TTR Launcher on ARM64 Linux Python inside the homebrew
process, and starts the original Linux x86-64 game engine through Box64. It
does not boot Linux and does not touch the console's kernel.

**This project is not affiliated with, endorsed by or supported by Nintendo,
Disney or the Toontown Rewritten team.** All names are used only to describe
what the software works with.

**This repository contains no game files and never will.** The launcher
downloads the game on your own console from Toontown Rewritten's servers,
just as it does on a PC. CI refuses any commit that adds game files.

## Status

Early research. Nothing here plays the game yet, and the project may stop at
a feasibility gate. See [`docs/STATUS.md`](docs/STATUS.md) for the gates and
phase progress and [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) for the
design.

## Two builds

| Console | File | Built by | Tested |
|---|---|---|---|
| Switch 2, kaiHEN | `build/nx/Toontown-Rewritten-NX.nro` | `make nro` | on the owner's console (`docs/hardware/`) |
| Switch 1, Atmosphère | `build/nx1/Toontown-Rewritten-NX.nro` | `make nro1` | **never on a console**: only an instruction check for the Cortex-A57 and the bench under qemu as one (`make test-nx1like`) |

Both use the same `rootfs.ext4` and the same folder on the SD card. On a
Switch 1, start it from the Homebrew Menu in an application's place (hold R
while starting a game), not from the album: it needs the memory an
application gets. See [ADR 0032](docs/adr/0032-a-switch-1-build.md).

**The folder was renamed** from `sdmc:/switch/ttr-nx2/` to
`sdmc:/switch/Toontown-Rewritten-NX/` (2026-12-07). An earlier install keeps
its saved accounts, network address and settings if the old folder is
renamed to the new name on the SD card before the new build is started;
otherwise the new build starts with none.

## Risks you accept by using homebrew

- kaiHEN's and Atmosphère's authors warn that homebrew has full system access
  and can brick a console. This project only reads and writes under `sdmc:/switch/Toontown-Rewritten-NX/`.
- A console used for homebrew may lose access to Nintendo's online services.
- Do not update your console's firmware without checking which versions
  kaiHEN (Switch 2) or Atmosphère (Switch 1) supports.
- Toontown Rewritten may not support or permit playing this way.

## Saved accounts and the news

- **Remember Me** (on by default) keeps the account's password on the SD
  card so the login screen can fill it in next time. It is kept in a
  scrambled file, not under a password of yours: **anyone with the card can
  read it**. Turn Remember Me off to type the password each time; the
  account is then removed from the card.
- The login screen shows Toontown Rewritten's latest news post. To get it
  the app asks Toontown Rewritten's public news page once per start, a
  request the PC launcher this project runs does not make.

## The console's network address

The game reads the network card's address, as it does on a PC. Its card
here is a software one (a TAP device, as a Linux container's is a veth), with
no hardware address of its own. Each install makes its own random address for
it the first time it starts and keeps it in
`sdmc:/switch/Toontown-Rewritten-NX/data/net-address`: a locally assigned address, taken
from nothing on your console. It is never written to a log or shown.
Deleting the file (or `data/`) gives the install a new one.
([ADR 0028](docs/adr/0028-each-install-its-own-network-card-address.md),
[ADR 0029](docs/adr/0029-the-guest-card-a-tap-device.md))

The game also reads the system's firmware identity, as on any computer. Here
it names what runs the game, as a virtual machine names its hypervisor:
maker "Toontown-Rewritten-NX (unofficial)", model "gx", the same on every console and
holding nothing about yours. So the game, and TTR's servers through it, can
tell it is running under this project.
([ADR 0030](docs/adr/0030-a-firmware-identity-naming-gx.md))

## Building

On an Apple-silicon Mac, follow [`docs/dev-setup-macos.md`](docs/dev-setup-macos.md), then:

```bash
git clone --recurse-submodules https://github.com/adobro020/Toontown-Rewritten-NX.git
cd Toontown-Rewritten-NX
make doctor
make hello
```

Every console and guest build runs in a container under `docker/`.

## Licence

GPL-2.0-only (see `LICENSE`), because it incorporates GPL-2.0 code from
Chromium NX's gx and from LKL. Third-party components and their licences are
listed in [`THIRD_PARTY.md`](THIRD_PARTY.md).

The phase prompts used to develop this project are in [`prompts/`](prompts/).
