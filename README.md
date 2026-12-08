# Toontown-Rewritten-NX (unofficial)

An **unofficial** homebrew application, in development, that aims to play
Toontown Rewritten on a Nintendo Switch 1 running Atmosphère (a build not
yet tested on a console) and on a Switch 2 running kaiHEN. It runs the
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

In development. The Switch 1 build has never run on a console. On the
Switch 2 the whole path works on the owner's console (handheld, 2026-12-07):
log in, download the game, reach the toon selection screen and a playground,
and exit cleanly. The frame rate is not there yet (about 20 fps in a
playground at 720p, the target is 30), and the soak, sleep and Wi-Fi-loss
tests are still to run. See [`docs/STATUS.md`](docs/STATUS.md) for the gates
and phases and [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) for the design.

## Two builds

| Console | File | Built by | Tested |
|---|---|---|---|
| Switch 1, Atmosphère | `build/nx/Toontown-Rewritten-NX.nro` | `make nro1` | **never on a console**: only an instruction check for its Cortex-A57 and the bench run under qemu as one (`make test-nx1like`) |
| Switch 2, kaiHEN | `build/nx2/Toontown-Rewritten-NX2.nro` | `make nro` | on the owner's console (`docs/hardware/`) |

Both use the same `rootfs.ext4`. Each has its own name and folder on the SD
card: `Toontown-Rewritten-NX` on the Switch 1, `Toontown-Rewritten-NX2` on the
Switch 2. See
[ADR 0032](docs/adr/0032-a-switch-1-build.md).

## Installing

There are no releases yet; build the files (below), then put on the SD card:

```
Switch 1:  sdmc:/switch/Toontown-Rewritten-NX/Toontown-Rewritten-NX.nro     (from build/nx/)
           sdmc:/switch/Toontown-Rewritten-NX/rootfs.ext4
Switch 2:  sdmc:/switch/Toontown-Rewritten-NX2/Toontown-Rewritten-NX2.nro   (from build/nx2/)
           sdmc:/switch/Toontown-Rewritten-NX2/rootfs.ext4
```

Below, `<app>` is `Toontown-Rewritten-NX` on a Switch 1 and
`Toontown-Rewritten-NX2` on a Switch 2.

Start it from the Homebrew Menu. On a Switch 1, start the Homebrew Menu in a
game's place (hold R while starting a game), not from the album: the app needs
the memory a game gets. The first start downloads the game (about 700 MB)
into `sdmc:/switch/<app>/game/`. Controls:
[`docs/controls.md`](docs/controls.md).

**Upgrading a Switch 2 install:** the folder used to be
`sdmc:/switch/ttr-nx2/` (before 2026-12-07), then
`sdmc:/switch/Toontown-Rewritten-NX/`. Rename it to `Toontown-Rewritten-NX2`
on the SD card, and delete the old `.nro` in it, before starting the new
build, to keep the saved account, the network address and the settings.

## Risks you accept by using homebrew

- Atmosphère's and kaiHEN's authors warn that homebrew has full system access
  and can brick a console. This project only reads and writes under `sdmc:/switch/<app>/`.
- A console used for homebrew may lose access to Nintendo's online services.
- Do not update your console's firmware without checking which versions
  Atmosphère (Switch 1) or kaiHEN (Switch 2) supports.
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
`sdmc:/switch/<app>/data/net-address`: a locally assigned address, taken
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

Every console and guest build runs in a container under `docker/`. The
main targets:

| Command | What it does |
|---|---|
| `make nro1` | the Switch 1 NRO and `rootfs.ext4`, in `build/nx/`, checked for instructions an A57 lacks |
| `make nro` | the Switch 2 NRO and `rootfs.ext4`, in `build/nx2/` |
| `make test` | the Mac's unit tests and the launcher contract suite |
| `make gui-mac` | the login screen rendered on the Mac (`build/gui-mac/png`) |
| `make test-nx1like` | the runtime, Python and Box64 suites as on a Switch 1: a Cortex-A57 under qemu, its memory and three cores |
| `make bench`, `make test-nx2like` | the same suites on the arm64 bench, plain and with the Switch 2's limits |

`make help` lists the rest.

## Licence

GPL-2.0-only (see `LICENSE`), because it incorporates GPL-2.0 code from
Chromium NX's gx and from LKL. Third-party components and their licences are
listed in [`THIRD_PARTY.md`](THIRD_PARTY.md).

The phase prompts used to develop this project are in [`prompts/`](prompts/).
