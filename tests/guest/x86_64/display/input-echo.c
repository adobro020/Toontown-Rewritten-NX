// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - x86-64 input test (Phase 8): prints every key,
// button, pointer and window event it gets, as the engine's Panda3D window
// reads them (XLookupKeysym for the key, Xutf8LookupString with an input
// context for the text), and draws them: a bar per event and a cross at the
// pointer.
//
//   input-echo <expected file>   (the bench) the events of the script
//                                (input-echo.script) must arrive in this
//                                order; the program ends at Escape
//   input-echo --seconds <n>     (the console) prints what comes for n
//                                seconds, or until Escape (+ on the pad)
#include <X11/XKBlib.h>
#include "x64gl.h"

#define MAX_LINES 256
static char got[MAX_LINES][96];
static int ngot;
static int px, py, bars;

static void record(const char *line)
{
	printf("event %s\n", line);
	fflush(stdout);
	if (ngot < MAX_LINES)
		snprintf(got[ngot++], sizeof(got[0]), "%s", line);
	bars++;
}

static int handle(struct x64gl *g, XIC ic, XEvent *ev)
{
	char line[96], text[16];
	KeySym sym = 0;
	Status st = 0;
	int n;

	switch (ev->type) {
	case KeyPress:
	case KeyRelease:
		sym = XLookupKeysym(&ev->xkey, 0);
		n = ev->type == KeyPress ? Xutf8LookupString(ic, &ev->xkey, text, sizeof(text) - 1, NULL, &st) : 0;
		if (n == 1 && (unsigned char)text[0] < 0x20)
			n = 0;   // a control character (Escape's, Return's): not printed
		text[n > 0 ? n : 0] = 0;
		snprintf(line, sizeof(line), "%s %s%s%s", ev->type == KeyPress ? "KeyPress" : "KeyRelease",
			 XKeysymToString(sym) ? XKeysymToString(sym) : "?", n > 0 ? " " : "", n > 0 ? text : "");
		record(line);
		// Escape ends the program (+ on the pad, in the default profile).
		return ev->type == KeyRelease && sym == XK_Escape;
	case ButtonPress:
	case ButtonRelease:
		px = ev->xbutton.x;
		py = ev->xbutton.y;
		snprintf(line, sizeof(line), "%s %u %d %d", ev->type == ButtonPress ? "ButtonPress" : "ButtonRelease",
			 ev->xbutton.button, ev->xbutton.x, ev->xbutton.y);
		record(line);
		break;
	case MotionNotify:
		px = ev->xmotion.x;
		py = ev->xmotion.y;
		snprintf(line, sizeof(line), "MotionNotify %d %d", ev->xmotion.x, ev->xmotion.y);
		record(line);
		break;
	case ConfigureNotify:
		if (ev->xconfigure.width != g->width || ev->xconfigure.height != g->height) {
			g->width = ev->xconfigure.width;
			g->height = ev->xconfigure.height;
			snprintf(line, sizeof(line), "ConfigureNotify %d %d", g->width, g->height);
			record(line);
		}
		break;
	case FocusIn:
	case FocusOut:
		printf("event %s (not compared)\n", ev->type == FocusIn ? "FocusIn" : "FocusOut");
		break;
	default:
		break;
	}
	return 0;
}

static void draw(struct x64gl *g)
{
	float x = 2.0f * px / g->width - 1, y = 1 - 2.0f * py / g->height;

	glViewport(0, 0, g->width, g->height);
	glClearColor(0.15f, 0.15f, 0.2f, 1);
	glClear(GL_COLOR_BUFFER_BIT);
	glMatrixMode(GL_PROJECTION);
	glLoadIdentity();
	glMatrixMode(GL_MODELVIEW);
	glLoadIdentity();
	glEnableClientState(GL_VERTEX_ARRAY);
	for (int i = 0; i < bars && i < 64; i++) {
		float x0 = -0.95f + i * 0.03f;
		const GLfloat v[] = { x0, -0.95f, x0 + 0.02f, -0.95f, x0 + 0.02f, -0.8f, x0, -0.8f };

		glColor4f(0.3f + (i % 3) * 0.3f, 0.8f, 0.3f, 1);
		glVertexPointer(2, GL_FLOAT, 0, v);
		glDrawArrays(GL_QUADS, 0, 4);
	}
	{
		const GLfloat cross[] = { x - 0.04f, y, x + 0.04f, y, x, y - 0.06f, x, y + 0.06f };

		glColor4f(1, 1, 0, 1);
		glLineWidth(3);
		glVertexPointer(2, GL_FLOAT, 0, cross);
		glDrawArrays(GL_LINES, 0, 4);
	}
	glDisableClientState(GL_VERTEX_ARRAY);
}

int main(int argc, char **argv)
{
	struct x64gl g;
	const char *expect = NULL;
	double seconds = 120, start;
	XIM im;
	XIC ic = NULL;
	int done = 0;

	if (argc >= 3 && !strcmp(argv[1], "--seconds"))
		seconds = atof(argv[2]);
	else if (argc >= 2)
		expect = argv[1];
	if (x64gl_open(&g, "input-echo", KeyPressMask | KeyReleaseMask | ButtonPressMask | ButtonReleaseMask |
						    PointerMotionMask))
		return x64_done();
	px = g.width / 2;
	py = g.height / 2;
	// An input context as Panda3D makes one, for Xutf8LookupString.
	XSetLocaleModifiers("");
	im = XOpenIM(g.dpy, NULL, NULL, NULL);
	CHECK(im != NULL, "XOpenIM");
	if (im) {
		XIMStyles *styles = NULL;

		CHECK(XGetIMValues(im, XNQueryInputStyle, &styles, NULL) == NULL && styles &&
			      styles->count_styles > 0,
		      "XGetIMValues(XNQueryInputStyle)");
		XFree(styles);
		ic = XCreateIC(im, XNInputStyle, XIMPreeditNothing | XIMStatusNothing, XNClientWindow, g.win, NULL);
		CHECK(ic != NULL, "XCreateIC");
	}
	printf("input-echo: ready (%s)\n", expect ? "scripted" : "interactive: + or Escape ends");
	fflush(stdout);
	start = x64gl_now();
	while (!done && x64gl_now() - start < seconds) {
		while (XPending(g.dpy) && !done) {
			XEvent ev;

			XNextEvent(g.dpy, &ev);
			done = handle(&g, ic, &ev);
		}
		draw(&g);
		glXSwapBuffers(g.dpy, g.win);
	}
	printf("input-echo: %d events%s\n", ngot, done ? ", ended by Escape" : ", ended by time");
	if (expect) {
		FILE *f = fopen(expect, "r");
		char want[96];
		int i = 0;

		CHECK(f != NULL, "cannot read %s", expect);
		while (f && fgets(want, sizeof(want), f)) {
			want[strcspn(want, "\n")] = 0;
			if (!want[0] || want[0] == '#')
				continue;
			CHECK(i < ngot && !strcmp(got[i], want), "event %d: got \"%s\", wanted \"%s\"", i + 1,
			      i < ngot ? got[i] : "(nothing)", want);
			i++;
		}
		CHECK(i == ngot, "%d events, %d expected", ngot, i);
		if (f)
			fclose(f);
	} else {
		CHECK(ngot > 0, "no event in %.0f s", seconds);
	}
	if (ic)
		XDestroyIC(ic);
	if (im)
		XCloseIM(im);
	x64gl_close(&g);
	return x64_done();
}
