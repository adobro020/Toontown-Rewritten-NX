// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - x86-64 display test (Phase 8): render to texture.
// A framebuffer object with a 256x256 colour texture and a depth
// renderbuffer; two overlapping triangles drawn into it with the depth test;
// the texture's mipmaps made; then the texture drawn on two quads of the
// window, one magnified with nearest filtering, one minified with mipmaps.
// Also reads the texture back (glGetTexImage, an engine import) and checks a
// pixel. The bench compares the captured frame.
#include "x64gl.h"

#define P(type, name) static type p_##name
P(PFNGLGENFRAMEBUFFERSPROC, glGenFramebuffers);
P(PFNGLBINDFRAMEBUFFERPROC, glBindFramebuffer);
P(PFNGLFRAMEBUFFERTEXTURE2DPROC, glFramebufferTexture2D);
P(PFNGLGENRENDERBUFFERSPROC, glGenRenderbuffers);
P(PFNGLBINDRENDERBUFFERPROC, glBindRenderbuffer);
P(PFNGLRENDERBUFFERSTORAGEPROC, glRenderbufferStorage);
P(PFNGLFRAMEBUFFERRENDERBUFFERPROC, glFramebufferRenderbuffer);
P(PFNGLCHECKFRAMEBUFFERSTATUSPROC, glCheckFramebufferStatus);
P(PFNGLGENERATEMIPMAPPROC, glGenerateMipmap);
P(PFNGLDELETEFRAMEBUFFERSPROC, glDeleteFramebuffers);
P(PFNGLDELETERENDERBUFFERSPROC, glDeleteRenderbuffers);
#define L(name) p_##name = (typeof(p_##name))x64gl_proc(#name)

static GLuint fbo, tex, depth;

static void setup(void)
{
	L(glGenFramebuffers); L(glBindFramebuffer); L(glFramebufferTexture2D); L(glGenRenderbuffers);
	L(glBindRenderbuffer); L(glRenderbufferStorage); L(glFramebufferRenderbuffer);
	L(glCheckFramebufferStatus); L(glGenerateMipmap); L(glDeleteFramebuffers); L(glDeleteRenderbuffers);
	glGenTextures(1, &tex);
	glBindTexture(GL_TEXTURE_2D, tex);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 256, 256, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	p_glGenRenderbuffers(1, &depth);
	p_glBindRenderbuffer(GL_RENDERBUFFER, depth);
	p_glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, 256, 256);
	p_glGenFramebuffers(1, &fbo);
	p_glBindFramebuffer(GL_FRAMEBUFFER, fbo);
	p_glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
	p_glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);
	CHECK(p_glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, "framebuffer incomplete");
	p_glBindFramebuffer(GL_FRAMEBUFFER, 0);
	x64gl_check_error("setup");
}

static void into_texture(void)
{
	static const GLfloat a[] = { -0.9f, -0.9f, 0.5f, 0.9f, -0.9f, 0.5f, 0.0f, 0.9f, 0.5f };
	static const GLfloat b[] = { -0.9f, 0.9f, 0.0f, 0.9f, 0.9f, 0.0f, 0.0f, -0.9f, 0.9f };

	p_glBindFramebuffer(GL_FRAMEBUFFER, fbo);
	glViewport(0, 0, 256, 256);
	glClearColor(1, 1, 1, 1);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LESS);
	glMatrixMode(GL_PROJECTION);
	glLoadIdentity();
	glMatrixMode(GL_MODELVIEW);
	glLoadIdentity();
	glEnableClientState(GL_VERTEX_ARRAY);
	glColor4f(0.9f, 0.1f, 0.1f, 1);
	glVertexPointer(3, GL_FLOAT, 0, a);
	glDrawArrays(GL_TRIANGLES, 0, 3);
	glColor4f(0.1f, 0.2f, 0.9f, 1);
	glVertexPointer(3, GL_FLOAT, 0, b);
	glDrawArrays(GL_TRIANGLES, 0, 3);
	glDisableClientState(GL_VERTEX_ARRAY);
	glDisable(GL_DEPTH_TEST);
	p_glBindFramebuffer(GL_FRAMEBUFFER, 0);
	glBindTexture(GL_TEXTURE_2D, tex);
	p_glGenerateMipmap(GL_TEXTURE_2D);
}

static void quad(float x0, float y0, float x1, float y1, GLint filter)
{
	const GLfloat v[] = { x0, y0, x1, y0, x1, y1, x0, y1 };
	static const GLfloat t[] = { 0, 0, 1, 0, 1, 1, 0, 1 };

	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter == GL_NEAREST ? GL_NEAREST : GL_LINEAR);
	glEnableClientState(GL_VERTEX_ARRAY);
	glEnableClientState(GL_TEXTURE_COORD_ARRAY);
	glVertexPointer(2, GL_FLOAT, 0, v);
	glTexCoordPointer(2, GL_FLOAT, 0, t);
	glDrawArrays(GL_QUADS, 0, 4);
	glDisableClientState(GL_TEXTURE_COORD_ARRAY);
	glDisableClientState(GL_VERTEX_ARRAY);
}

static void draw(struct x64gl *g, int frame)
{
	into_texture();
	if (frame == 1) {
		static GLubyte px[256 * 256 * 4];

		glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
		// The middle: the red triangle is in front there (depth 0.5
		// against the blue one's 0.9 at the bottom, 0.45 in the middle).
		CHECK(px[(32 * 256 + 128) * 4] > 200 && px[(32 * 256 + 128) * 4 + 2] < 60,
		      "texture at (128, 32): %d %d %d", px[(32 * 256 + 128) * 4], px[(32 * 256 + 128) * 4 + 1],
		      px[(32 * 256 + 128) * 4 + 2]);
	}
	glViewport(0, 0, g->width, g->height);
	glClearColor(0.2f, 0.2f, 0.2f, 1);
	glClear(GL_COLOR_BUFFER_BIT);
	glEnable(GL_TEXTURE_2D);
	glColor4f(1, 1, 1, 1);
	quad(-0.95f, -0.9f, 0.3f, 0.9f, GL_NEAREST);
	quad(0.4f, -0.3f, 0.7f, 0.3f, GL_LINEAR_MIPMAP_LINEAR);
	glDisable(GL_TEXTURE_2D);
	x64gl_check_error("draw");
}

int main(void)
{
	struct x64gl g;

	if (x64gl_open(&g, "gl-rtt", 0))
		return x64_done();
	setup();
	x64gl_run(&g, 5, draw);
	p_glDeleteFramebuffers(1, &fbo);
	p_glDeleteRenderbuffers(1, &depth);
	glDeleteTextures(1, &tex);
	x64gl_close(&g);
	return x64_done();
}
