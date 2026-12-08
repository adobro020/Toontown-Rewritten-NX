// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - frame captures of the GL shim (Phase 8): the tests'
// golden-image comparisons on the bench, and the frame capture file the
// console's checklist pulls from the SD card.
//
//   NX2_GL_CAPTURE=<path prefix>        e.g. /mnt/data/nx2-test/frames/triangle
//   NX2_GL_CAPTURE_FRAMES=<n>[,<n>...]  the window's frame numbers (from 1)
//
// writes <prefix>-<n>.png just before frame n is swapped: the back buffer as
// the program left it. The read changes no state the program can see (every
// binding and pixel-store setting it touches is put back).
#define _GNU_SOURCE
#define GL_GLEXT_PROTOTYPES
#include <GL/gl.h>
#include <GL/glext.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "glshim.h"

// The folders of path, made if missing (the card's data/nx2-test/frames/).
static void make_parents(const char *path)
{
	char dir[512];

	snprintf(dir, sizeof(dir), "%s", path);
	for (char *p = dir + 1; *p; p++)
		if (*p == '/') {
			*p = 0;
			mkdir(dir, 0777);
			*p = '/';
		}
}

static int parsed;
static const char *prefix;
static unsigned long frames[32];
static int nframes;

static void parse(void)
{
	const char *list = getenv("NX2_GL_CAPTURE_FRAMES");

	parsed = 1;
	prefix = getenv("NX2_GL_CAPTURE");
	if (!prefix || !*prefix)
		return;
	while (list && *list && nframes < 32) {
		char *end;
		unsigned long n = strtoul(list, &end, 10);

		if (end == list)
			break;
		frames[nframes++] = n;
		list = *end == ',' ? end + 1 : end;
	}
}

void nx2gl_capture(uint64_t frame, int width, int height)
{
	GLint read_fb = 0, read_buf = 0, pack_buf = 0, align = 4, row = 0, skip_rows = 0, skip_px = 0, swap = 0,
	      lsb = 0, img_h = 0, skip_img = 0;
	uint8_t *pixels, *flipped;
	char path[512];
	int wanted = 0;

	if (!parsed)
		parse();
	if (!prefix)
		return;
	for (int i = 0; i < nframes; i++)
		wanted |= frames[i] == frame;
	if (!wanted || width <= 0 || height <= 0)
		return;
	pixels = malloc((size_t)width * height * 4);
	flipped = malloc((size_t)width * height * 4);
	if (!pixels || !flipped) {
		free(pixels);
		free(flipped);
		return;
	}
	glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read_fb);
	glGetIntegerv(GL_READ_BUFFER, &read_buf);
	glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &pack_buf);
	glGetIntegerv(GL_PACK_ALIGNMENT, &align);
	glGetIntegerv(GL_PACK_ROW_LENGTH, &row);
	glGetIntegerv(GL_PACK_SKIP_ROWS, &skip_rows);
	glGetIntegerv(GL_PACK_SKIP_PIXELS, &skip_px);
	glGetIntegerv(GL_PACK_SWAP_BYTES, &swap);
	glGetIntegerv(GL_PACK_LSB_FIRST, &lsb);
	glGetIntegerv(GL_PACK_IMAGE_HEIGHT, &img_h);
	glGetIntegerv(GL_PACK_SKIP_IMAGES, &skip_img);
	glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
	glReadBuffer(GL_BACK);
	glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
	glPixelStorei(GL_PACK_ALIGNMENT, 1);
	glPixelStorei(GL_PACK_ROW_LENGTH, 0);
	glPixelStorei(GL_PACK_SKIP_ROWS, 0);
	glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
	glPixelStorei(GL_PACK_SWAP_BYTES, 0);
	glPixelStorei(GL_PACK_LSB_FIRST, 0);
	glPixelStorei(GL_PACK_IMAGE_HEIGHT, 0);
	glPixelStorei(GL_PACK_SKIP_IMAGES, 0);
	glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
	glPixelStorei(GL_PACK_ALIGNMENT, align);
	glPixelStorei(GL_PACK_ROW_LENGTH, row);
	glPixelStorei(GL_PACK_SKIP_ROWS, skip_rows);
	glPixelStorei(GL_PACK_SKIP_PIXELS, skip_px);
	glPixelStorei(GL_PACK_SWAP_BYTES, swap);
	glPixelStorei(GL_PACK_LSB_FIRST, lsb);
	glPixelStorei(GL_PACK_IMAGE_HEIGHT, img_h);
	glPixelStorei(GL_PACK_SKIP_IMAGES, skip_img);
	glBindBuffer(GL_PIXEL_PACK_BUFFER, (GLuint)pack_buf);
	glReadBuffer((GLenum)read_buf);
	glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)read_fb);
	// GL's rows go bottom to top; a PNG's top to bottom. Alpha made opaque:
	// what the screen shows.
	for (int y = 0; y < height; y++) {
		uint8_t *dst = flipped + (size_t)y * width * 4;

		memcpy(dst, pixels + (size_t)(height - 1 - y) * width * 4, (size_t)width * 4);
		for (int x = 0; x < width; x++)
			dst[x * 4 + 3] = 255;
	}
	snprintf(path, sizeof(path), "%s-%llu.png", prefix, (unsigned long long)frame);
	make_parents(path);
	if (nx2gl_write_png(path, flipped, width, height))
		nx2gl_log("gl: capture of frame %llu to %s failed", (unsigned long long)frame, path);
	else
		nx2gl_log("gl: frame %llu captured (%dx%d) to %s", (unsigned long long)frame, width, height, path);
	free(pixels);
	free(flipped);
}
