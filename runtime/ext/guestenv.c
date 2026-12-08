// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the guest's environment (guestenv.h).
#include <stddef.h>
#include <string.h>
#include "guestenv.h"

char *guestenv_default[GUESTENV_COUNT + 1] = {
	"PATH=/opt/python/bin:/usr/bin:/bin",
	"LD_LIBRARY_PATH=/lib:/usr/lib",
	"HOME=/mnt/data/home",
	"TMPDIR=/mnt/cache/tmp",
	"XDG_CONFIG_HOME=/mnt/data/config",
	"XDG_DATA_HOME=/mnt/data/share",
	"XDG_STATE_HOME=/mnt/data/state",
	"XDG_CACHE_HOME=/mnt/cache/xdg",
	"LANG=C.UTF-8",
	"PYTHONDONTWRITEBYTECODE=1",
	"NX2_DATA=/mnt/data",
	"NX2_CACHE=/mnt/cache",
	"NX2_GAME=/mnt/game",
	NULL,
};

void guestenv_make_dirs(long (*mkdir_fn)(const char *path, int mode))
{
	for (int i = 0; guestenv_default[i]; i++) {
		const char *value = strchr(guestenv_default[i], '=') + 1;
		char path[128];

		if (strncmp(value, "/mnt/", 5) || strchr(value, ':'))
			continue;
		// Each folder from the top, as mkdir -p.
		for (size_t n = 5; value[n - 1]; n++)
			if (value[n] == '/' || !value[n]) {
				if (n >= sizeof(path))
					break;
				memcpy(path, value, n);
				path[n] = 0;
				mkdir_fn(path, 0755);
			}
	}
}
