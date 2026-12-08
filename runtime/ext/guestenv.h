// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the guest's environment, the same on the bench and
// the console (Phase 4, work item 2; ADR 0011).
//
// Where things go:
//   TMPDIR          /mnt/cache/tmp   the SD card's cache/: the launcher stages
//                                    big downloads through tempfile, and tmpfs
//                                    lives in the kernel library's 256 MB
//   HOME, XDG_*     /mnt/data/...    the SD card's data/ (settings, keyring);
//                                    XDG_CACHE_HOME on cache/
//   LANG            C.UTF-8          glibc's built-in UTF-8 locale
//   PYTHONDONTWRITEBYTECODE=1        the root is read-only and compiled at
//                                    build time; nothing writes .pyc to the card
#pragma once

// The variables, ending in NULL; GUESTENV_COUNT of them.
#define GUESTENV_COUNT 13
extern char *guestenv_default[GUESTENV_COUNT + 1];

// After the host has mounted /mnt/data and /mnt/cache: makes the folders
// the variables name (mkdir_fn is lkl_sys_mkdir). Ones that exist stay.
void guestenv_make_dirs(long (*mkdir_fn)(const char *path, int mode));
