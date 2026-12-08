// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - what the SD card's folders look like to the guest
// (data/, game/, cache/ under hostfs; Phase 9, ADR 0018).
//
// The card (FAT32 or exFAT, through Horizon's fs service) keeps no owners
// and no permission bits, and nothing sets them: hostfs_nx.c answers every
// stat with fixed modes and ignores chmod. The modes are this file's, in one
// place, so that the console (gx patch 0016, hostfs_nx.c) and the bench's
// model of the card (nx2-like mode, runtime/host/hostfs_posix.c) agree.
//
// Files are 0755, as Linux's vfat shows them by default (umask 022, no
// showexec): TTREngine reaches the card from the launcher's patcher without
// execute bits, the launcher's os.chmod() before the start cannot set any
// on the card, and Box64 refuses a program whose mode has no execute bit
// ("is not an executable file", src/core.c line 1261 at v0.4.4). With 0644
// the game could never start on the console. Nothing on the card is run as
// an aarch64 program: the adapter execs only programs of the read-only image
// (docs/protocol.md, "The game start").
#pragma once

#define CARDFS_FILE_MODE 0755
#define CARDFS_DIR_MODE 0755
