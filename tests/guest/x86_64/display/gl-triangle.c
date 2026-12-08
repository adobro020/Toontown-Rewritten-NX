// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - x86-64 display test (Phase 8): a coloured triangle
// with fixed-function calls the engine imports (client arrays, matrices,
// glDrawArrays), in a context asked for as GL 2.1. Checks that the context is
// a compatibility one (Budgets item 4) and that the extension string lost the
// debug-output extensions (ADR 0015). The bench compares the captured frame
// with its golden image.
#include "x64gl.h"

static void draw(struct x64gl *g, int frame)
{
	static const GLfloat verts[] = { -0.8f, -0.7f, 0.8f, -0.7f, 0.0f, 0.8f };
	static const GLubyte colours[] = { 255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255 };

	(void)frame;
	glViewport(0, 0, g->width, g->height);
	glClearColor(0.05f, 0.05f, 0.25f, 1.0f);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	glMatrixMode(GL_PROJECTION);
	glLoadIdentity();
	glMatrixMode(GL_MODELVIEW);
	glLoadIdentity();
	glShadeModel(GL_SMOOTH);
	glEnableClientState(GL_VERTEX_ARRAY);
	glEnableClientState(GL_COLOR_ARRAY);
	glVertexPointer(2, GL_FLOAT, 0, verts);
	glColorPointer(4, GL_UNSIGNED_BYTE, 0, colours);
	glDrawArrays(GL_TRIANGLES, 0, 3);
	glDisableClientState(GL_COLOR_ARRAY);
	glDisableClientState(GL_VERTEX_ARRAY);
	x64gl_check_error("triangle");
}

int main(void)
{
	struct x64gl g;
	GLint profile = 0;
	const char *ext;

	if (x64gl_open(&g, "gl-triangle", 0))
		return x64_done();
	glGetIntegerv(GL_CONTEXT_PROFILE_MASK, &profile);
	glGetError();
	CHECK(!(profile & GL_CONTEXT_CORE_PROFILE_BIT), "the context is core (profile mask %#x)", profile);
	ext = (const char *)glGetString(GL_EXTENSIONS);
	CHECK(ext && strstr(ext, "GL_ARB_vertex_buffer_object"), "no extension string, or no VBOs in it");
	CHECK(!ext || !strstr(ext, "GL_KHR_debug"), "GL_KHR_debug is offered (its callback cannot work)");
	x64gl_run(&g, 5, draw);
	x64gl_close(&g);
	return x64_done();
}
