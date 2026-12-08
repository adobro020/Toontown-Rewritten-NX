// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - x86-64 pointer test (Phase 9, issue #35): the
// engine's own cursor, as Panda3D sets it (x11GraphicsWindow::read_cursor):
// libXcursor.so.1 opened at run time, an Xcursor file read through
// XcursorXcFileLoadImages() from a stream, XcursorImagesLoadCursor(),
// XcursorImagesDestroy(), XDefineCursor(). Before Phase 9 the shim had
// none of the three and Panda3D gave up on its cursor ("cursor changing
// will not work").
//
// The file holds two sizes (16 and 32, red and green); 32 is asked for, so
// the green one must come back, with its hot spot. The window then shows
// frames; the bench's script (cursor.script) moves the pointer as a mouse
// does, and the host draws the cursor over the frames (gx's log says what
// pixel it drew at the hot spot: tests/bench/display.sh checks it is the
// image's green). Then a cursor of clear pixels hides the pointer.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdint.h>
#include <time.h>
#include "x64gl.h"

// libXcursor's types (Xcursor.h; the x86-64 image has the library, not its
// headers, and Panda3D declares them the same way).
typedef struct {
	unsigned version, size, width, height, xhot, yhot, delay;
	unsigned *pixels;
} XcursorImage;
typedef struct {
	int nimage;
	XcursorImage **images;
	char *name;
} XcursorImages;
typedef struct XcursorFile XcursorFile;
struct XcursorFile {
	void *closure;
	int (*read)(XcursorFile *file, unsigned char *buf, int len);
	int (*write)(XcursorFile *file, unsigned char *buf, int len);
	int (*seek)(XcursorFile *file, long offset, int whence);
};

#define GREEN 0xff00c000u
#define RED 0xffff0000u
static unsigned char file[64 + 2 * 36 + (16 * 16 + 32 * 32) * 4];
static size_t file_len, at;

static void put32(uint32_t v)
{
	for (int i = 0; i < 4; i++)
		file[file_len++] = (unsigned char)(v >> (8 * i));
}

// An Xcursor file: header, two table entries, two image chunks.
static void make_file(void)
{
	uint32_t pos16 = 16 + 2 * 12, pos32 = pos16 + 36 + 16 * 16 * 4;

	put32(0x72756358u);   // "Xcur"
	put32(16);
	put32(0x10000);
	put32(2);
	put32(0xfffd0002u), put32(16), put32(pos16);
	put32(0xfffd0002u), put32(32), put32(pos32);
	put32(36), put32(0xfffd0002u), put32(16), put32(1), put32(16), put32(16), put32(1), put32(1), put32(0);
	for (int i = 0; i < 16 * 16; i++)
		put32(RED);
	put32(36), put32(0xfffd0002u), put32(32), put32(1), put32(32), put32(32), put32(3), put32(4), put32(0);
	for (int i = 0; i < 32 * 32; i++)
		put32(GREEN);
}

static int f_read(XcursorFile *f, unsigned char *buf, int len)
{
	int n = 0;

	(void)f;
	while (n < len && at < file_len)
		buf[n++] = file[at++];
	return n;
}

static int f_write(XcursorFile *f, unsigned char *buf, int len)
{
	(void)f;
	(void)buf;
	(void)len;
	return 0;
}

static int f_seek(XcursorFile *f, long offset, int whence)
{
	(void)f;
	if (whence != SEEK_SET || offset < 0 || (size_t)offset > file_len)
		return -1;
	at = (size_t)offset;
	return (int)offset;
}

int main(void)
{
	void *lib = dlopen("libXcursor.so.1", RTLD_NOW);
	XcursorImages *(*load_images)(XcursorFile *, int);
	Cursor (*images_cursor)(Display *, const XcursorImages *);
	void (*images_destroy)(XcursorImages *);
	XcursorImage *(*image_create)(int, int);
	Cursor (*image_cursor)(Display *, const XcursorImage *);
	XcursorFile f = { NULL, f_read, f_write, f_seek };
	XcursorImages *ims;
	struct x64gl g;
	int motions = 0, after = 0, hidden = 0;

	setvbuf(stdout, NULL, _IOLBF, 0);
	CHECK(lib != NULL, "dlopen libXcursor.so.1: %s", dlerror());
	if (!lib)
		return x64_done();
	load_images = (XcursorImages * (*)(XcursorFile *, int)) dlsym(lib, "XcursorXcFileLoadImages");
	images_cursor = (Cursor(*)(Display *, const XcursorImages *))dlsym(lib, "XcursorImagesLoadCursor");
	images_destroy = (void (*)(XcursorImages *))dlsym(lib, "XcursorImagesDestroy");
	image_create = (XcursorImage * (*)(int, int)) dlsym(lib, "XcursorImageCreate");
	image_cursor = (Cursor(*)(Display *, const XcursorImage *))dlsym(lib, "XcursorImageLoadCursor");
	CHECK(load_images && images_cursor && images_destroy && image_create && image_cursor,
	      "libXcursor.so.1 lacks a function Panda3D needs");
	if (!load_images || !images_cursor || !images_destroy || !image_create || !image_cursor)
		return x64_done();
	if (x64gl_open(&g, "cursor", PointerMotionMask | ButtonPressMask) != 0)
		return x64_done();

	make_file();
	ims = load_images(&f, 32);
	CHECK(ims && ims->nimage == 1, "XcursorXcFileLoadImages: %d images", ims ? ims->nimage : -1);
	if (ims && ims->nimage == 1) {
		XcursorImage *im = ims->images[0];

		CHECK(im->width == 32 && im->height == 32 && im->xhot == 3 && im->yhot == 4 && im->pixels[0] == GREEN,
		      "the 32 image: %ux%u hot %u,%u pixel %08x", im->width, im->height, im->xhot, im->yhot,
		      im->pixels[0]);
		printf("cursor: %ux%u, hot spot %u,%u, from the file's sizes 16 and 32\n", im->width, im->height,
		       im->xhot, im->yhot);
		XDefineCursor(g.dpy, g.win, images_cursor(g.dpy, ims));
		images_destroy(ims);
	}
	// The size nearest 8 is 16: the red one.
	at = 0;
	ims = load_images(&f, 8);
	CHECK(ims && ims->nimage == 1 && ims->images[0]->width == 16 && ims->images[0]->pixels[0] == RED,
	      "the size nearest 8 is not the 16 one");
	if (ims)
		images_destroy(ims);
	// Ten seconds, not a number of frames: the bench does not wait for a
	// display's refresh, and on a fast runner 600 frames were over before
	// the input script's first motion (100 ms after the first poll) came.
	struct timespec t0, t;

	clock_gettime(CLOCK_MONOTONIC, &t0);
	for (t = t0; hidden < 5 && t.tv_sec - t0.tv_sec < 10; clock_gettime(CLOCK_MONOTONIC, &t)) {
		glClearColor(0.1f, 0.2f, 0.6f, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT);
		glXSwapBuffers(g.dpy, g.win);
		while (XPending(g.dpy)) {
			XEvent ev;

			XNextEvent(g.dpy, &ev);
			if (ev.type == MotionNotify)
				motions++;
		}
		if (motions && ++after == 20) {
			// Clear pixels: the program hides its pointer.
			XcursorImage *clear = image_create(8, 8);

			CHECK(clear != NULL, "XcursorImageCreate");
			if (clear) {
				memset(clear->pixels, 0, 8 * 8 * 4);
				XDefineCursor(g.dpy, g.win, image_cursor(g.dpy, clear));
				printf("cursor: hidden\n");
			}
		}
		if (after > 20)
			hidden++;
	}
	CHECK(motions > 0, "no pointer motion came");
	printf("cursor: %d motion events\n", motions);
	return x64_done();
}
