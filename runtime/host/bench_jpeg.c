// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - JPEG for the bench's live view (bench_view.c):
// stb_image_write (public domain / MIT, host/gui/third_party/stb/LICENSE),
// compiled apart with upstream's code as it is (warnings off for this unit
// only, as host/gui/tk_stb.c does for the GUI's copy).
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#include "../../host/gui/third_party/stb/stb_image_write.h"

struct buf {
	unsigned char *p;
	size_t len, cap;
	int failed;
};

static void put(void *ctx, void *data, int size)
{
	struct buf *b = ctx;

	if (b->failed || size <= 0)
		return;
	if (b->len + (size_t)size > b->cap) {
		size_t cap = (b->len + (size_t)size) * 2;
		unsigned char *p = realloc(b->p, cap);

		if (!p) {
			b->failed = 1;
			return;
		}
		b->p = p;
		b->cap = cap;
	}
	memcpy(b->p + b->len, data, (size_t)size);
	b->len += (size_t)size;
}

int bench_jpeg(const void *rgba, uint32_t w, uint32_t h, unsigned char **out, size_t *len);

int bench_jpeg(const void *rgba, uint32_t w, uint32_t h, unsigned char **out, size_t *len)
{
	struct buf b = { NULL, 0, 0, 0 };

	// GL's rows start at the bottom.
	stbi_flip_vertically_on_write(1);
	if (!stbi_write_jpg_to_func(put, &b, (int)w, (int)h, 4, rgba, 75) || b.failed) {
		free(b.p);
		return -1;
	}
	*out = b.p;
	*len = b.len;
	return 0;
}
