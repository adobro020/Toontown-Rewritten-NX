// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - x86-64 "mini game loop" (Phase 8): per frame, the
// window's events are read, a field of 64 spinning lit cubes is drawn with
// client arrays and matrices (the engine's fixed-function path), and the
// frame is swapped. Reports, for Phase 10's baseline and the PR's review
// note:
//   - frames per second (and the slowest frame);
//   - GL calls per frame, and what one host call costs here (timed with a
//     burst of glGetError, the cheapest GL call): the bridge's overhead per
//     frame;
//   - input latency: from the event leaving the X queue to the end of the
//     swap that shows its effect;
//   - the work per frame before the swap (the interpreter's cost, which a
//     v-synced frame rate hides).
// usage: mini-loop [seconds]   (8 by default; the console's run: 60). A
// change of the screen's size (dock, undock) resizes the viewport.
#include <math.h>
#include "x64gl.h"

#define CUBES 64
static long calls;   // GL calls this frame, counted by hand
#define GL(x) (calls++, x)

static void cube(void)
{
	static const GLfloat v[] = { -1, -1, 1, 1, -1, 1, 1, 1, 1, -1, 1, 1, -1, -1, -1, -1, 1, -1, 1, 1, -1, 1, -1, -1,
				     -1, 1, -1, -1, 1, 1, 1, 1, 1, 1, 1, -1, -1, -1, -1, 1, -1, -1, 1, -1, 1, -1, -1, 1,
				     1, -1, -1, 1, 1, -1, 1, 1, 1, 1, -1, 1, -1, -1, -1, -1, -1, 1, -1, 1, 1, -1, 1, -1 };
	static const GLfloat n[] = { 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, -1, 0, 0, -1, 0, 0, -1, 0, 0, -1,
				     0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, -1, 0, 0, -1, 0, 0, -1, 0, 0, -1, 0,
				     1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, -1, 0, 0, -1, 0, 0, -1, 0, 0, -1, 0, 0 };

	GL(glVertexPointer(3, GL_FLOAT, 0, v));
	GL(glNormalPointer(GL_FLOAT, 0, n));
	GL(glDrawArrays(GL_QUADS, 0, 24));
}

int main(int argc, char **argv)
{
	struct x64gl g;
	double seconds = argc > 1 ? atof(argv[1]) : 8, start, last, slowest = 0, per_call = 0;
	double pending_input = 0, latency_sum = 0, work_sum = 0, work_worst = 0, frame_start;
	long frames = 0, call_sum = 0, inputs = 0;
	static const GLfloat light[] = { 1, 2, 3, 0 };

	if (x64gl_open(&g, "mini-loop", KeyPressMask | ButtonPressMask | PointerMotionMask))
		return x64_done();
	// What one host call costs: 2000 glGetError.
	{
		double t0 = x64gl_now();

		for (int i = 0; i < 2000; i++)
			glGetError();
		per_call = (x64gl_now() - t0) / 2000;
	}
	start = last = x64gl_now();
	while (last - start < seconds) {
		double now;

		calls = 0;
		frame_start = x64gl_now();
		while (XPending(g.dpy)) {
			XEvent ev;

			XNextEvent(g.dpy, &ev);
			if (ev.type == ConfigureNotify && (ev.xconfigure.width != g.width || ev.xconfigure.height != g.height)) {
				g.width = ev.xconfigure.width;
				g.height = ev.xconfigure.height;
				printf("mini-loop: the screen is now %dx%d\n", g.width, g.height);
			} else if ((ev.type == KeyPress || ev.type == ButtonPress || ev.type == MotionNotify) && !pending_input) {
				pending_input = x64gl_now();
			}
		}
		GL(glViewport(0, 0, g.width, g.height));
		GL(glClearColor(0.1f, 0.12f, 0.18f, 1));
		GL(glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT));
		GL(glEnable(GL_DEPTH_TEST));
		GL(glEnable(GL_LIGHTING));
		GL(glEnable(GL_LIGHT0));
		GL(glEnable(GL_COLOR_MATERIAL));
		GL(glEnable(GL_NORMALIZE));   // the cubes are scaled: so would their normals be
		GL(glMatrixMode(GL_PROJECTION));
		GL(glLoadIdentity());
		{
			// A perspective of 90 degrees, near 0.5, far 50 (the first
			// version had its far plane at 10, before the cubes at 12: the
			// console drew a minute of empty frames).
			float a = (float)g.width / (float)g.height;
			GLfloat m[16] = { 1 / a, 0, 0, 0, 0, 1, 0, 0, 0, 0, -50.5f / 49.5f, -1, 0, 0, -50.0f / 49.5f, 0 };

			GL(glLoadMatrixf(m));
		}
		GL(glMatrixMode(GL_MODELVIEW));
		GL(glLoadIdentity());
		GL(glLightfv(GL_LIGHT0, GL_POSITION, light));
		GL(glEnableClientState(GL_VERTEX_ARRAY));
		GL(glEnableClientState(GL_NORMAL_ARRAY));
		for (int i = 0; i < CUBES; i++) {
			GL(glPushMatrix());
			GL(glTranslatef(((float)(i % 8) - 3.5f) * 1.2f, ((float)(i / 8) - 3.5f) * 0.9f, -6));
			GL(glRotatef((float)frames * 2 + (float)i * 10, 0.3f, 1, 0.2f));
			GL(glScalef(0.3f, 0.3f, 0.3f));
			GL(glColor4f(0.3f + 0.1f * (float)(i % 7), 0.5f, 0.9f - 0.1f * (float)(i % 5), 1));
			cube();
			GL(glPopMatrix());
		}
		GL(glDisableClientState(GL_NORMAL_ARRAY));
		GL(glDisableClientState(GL_VERTEX_ARRAY));
		// The frame's work before the swap: with v-sync the frame rate
		// stops at the display's, this does not.
		now = x64gl_now() - frame_start;
		work_sum += now;
		if (now > work_worst)
			work_worst = now;
		glXSwapBuffers(g.dpy, g.win);
		now = x64gl_now();
		if (pending_input) {
			latency_sum += now - pending_input;
			inputs++;
			pending_input = 0;
		}
		if (frames && now - last > slowest)
			slowest = now - last;
		last = now;
		frames++;
		call_sum += calls;
		if (frames % 60 == 0) {
			printf("mini-loop: %ld frames, %.1f fps\n", frames, frames / (now - start));
			fflush(stdout);
		}
	}
	x64gl_check_error("loop");
	{
		double fps = frames / (last - start), calls_per_frame = (double)call_sum / (double)frames;

		printf("mini-loop: %ld frames in %.1f s: %.1f fps (slowest frame %.1f ms)\n", frames, last - start, fps,
		       slowest * 1000);
		printf("mini-loop: %.0f GL calls per frame; one host call %.2f us; host calls %.2f ms per frame (%.0f%% "
		       "of the frame)\n",
		       calls_per_frame, per_call * 1e6, calls_per_frame * per_call * 1000,
		       100.0 * calls_per_frame * per_call * fps);
		printf("mini-loop: work per frame before the swap %.2f ms on average, %.2f ms at worst\n",
		       work_sum / (double)frames * 1000, work_worst * 1000);
		if (inputs)
			printf("mini-loop: input latency (event read to frame shown) %.1f ms over %ld events\n",
			       latency_sum / (double)inputs * 1000, inputs);
		else
			printf("mini-loop: no input during the run\n");
		CHECK(frames > 0, "no frame");
	}
	x64gl_close(&g);
	return x64_done();
}
