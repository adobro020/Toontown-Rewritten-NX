// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - PNG output of the canvas for the Mac mock build's
// screenshots and golden images (stb_image_write, public domain / MIT,
// host/gui/third_party/stb/). Not in the console build.
#include <stdlib.h>
#include "tk.h"

int stbi_write_png(char const *filename, int w, int h, int comp, const void *data, int stride_in_bytes);
extern int stbi_write_force_png_filter;

int tk_write_png(const tk_canvas *c, const char *path)
{
    size_t n = (size_t)c->w * (size_t)c->h;
    unsigned char *rgb = malloc(n * 3);
    int ok;

    if (!rgb)
        return -1;
    for (size_t i = 0; i < n; i++) {
        uint32_t p = c->px[i];
        rgb[i * 3] = (unsigned char)(p & 0xFF);
        rgb[i * 3 + 1] = (unsigned char)(p >> 8 & 0xFF);
        rgb[i * 3 + 2] = (unsigned char)(p >> 16 & 0xFF);
    }
    // Filter "none" on every row: the tests read these files back with
    // nothing but zlib (tests/gui/pngread.py).
    stbi_write_force_png_filter = 0;
    ok = stbi_write_png(path, c->w, c->h, 3, rgb, c->w * 3);
    free(rgb);
    return ok ? 0 : -1;
}
