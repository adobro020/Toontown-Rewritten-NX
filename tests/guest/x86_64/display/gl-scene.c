// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - x86-64 display test (Phase 8): a textured, lit,
// depth-tested scene with vertex buffers. A cube (vertex buffer object:
// positions, normals, texture coordinates) with a procedural checker texture
// and mipmaps, lit by one light with fog, over a ground made by a display
// list (glNewList/glCallList: the engine imports both), with a clip plane and
// polygon offset for an outline. The bench compares the captured frame.
#include <math.h>
#include "x64gl.h"

static PFNGLGENBUFFERSPROC p_glGenBuffers;
static PFNGLBINDBUFFERPROC p_glBindBuffer;
static PFNGLBUFFERDATAPROC p_glBufferData;
static PFNGLGENERATEMIPMAPPROC p_glGenerateMipmap;
static GLuint vbo, tex, ground;

// 6 faces x 4 vertices: position, normal, texture coordinate.
static GLfloat cube[24 * 8];

static void make_cube(void)
{
	static const int faces[6][3] = { { 0, 0, 1 }, { 0, 0, -1 }, { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 } };
	int k = 0;

	for (int f = 0; f < 6; f++) {
		float n[3] = { (float)faces[f][0], (float)faces[f][1], (float)faces[f][2] };
		// Two axes across the face.
		float u[3] = { n[1] != 0 ? 1.0f : n[2] != 0 ? n[2] : 0.0f, 0, n[0] != 0 ? -n[0] : 0.0f };
		float v[3] = { n[1] * u[2] - n[2] * u[1], n[2] * u[0] - n[0] * u[2], n[0] * u[1] - n[1] * u[0] };
		static const float corners[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };

		for (int c = 0; c < 4; c++) {
			for (int i = 0; i < 3; i++)
				cube[k++] = 0.5f * (n[i] + corners[c][0] * u[i] + corners[c][1] * v[i]);
			for (int i = 0; i < 3; i++)
				cube[k++] = n[i];
			cube[k++] = (corners[c][0] + 1) * 0.5f;
			cube[k++] = (corners[c][1] + 1) * 0.5f;
		}
	}
}

static void setup(void)
{
	static GLubyte checker[64 * 64 * 4];

	p_glGenBuffers = (PFNGLGENBUFFERSPROC)x64gl_proc("glGenBuffers");
	p_glBindBuffer = (PFNGLBINDBUFFERPROC)x64gl_proc("glBindBuffer");
	p_glBufferData = (PFNGLBUFFERDATAPROC)x64gl_proc("glBufferData");
	p_glGenerateMipmap = (PFNGLGENERATEMIPMAPPROC)x64gl_proc("glGenerateMipmap");
	make_cube();
	p_glGenBuffers(1, &vbo);
	p_glBindBuffer(GL_ARRAY_BUFFER, vbo);
	p_glBufferData(GL_ARRAY_BUFFER, sizeof(cube), cube, GL_STATIC_DRAW);
	p_glBindBuffer(GL_ARRAY_BUFFER, 0);
	for (int y = 0; y < 64; y++)
		for (int x = 0; x < 64; x++) {
			int on = ((x / 8) + (y / 8)) & 1;
			GLubyte *p = checker + (y * 64 + x) * 4;

			p[0] = on ? 240 : 40;
			p[1] = on ? 180 : 60;
			p[2] = on ? 40 : 160;
			p[3] = 255;
		}
	glGenTextures(1, &tex);
	glBindTexture(GL_TEXTURE_2D, tex);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 64, 64, 0, GL_RGBA, GL_UNSIGNED_BYTE, checker);
	p_glGenerateMipmap(GL_TEXTURE_2D);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
	ground = glGenLists(1);
	glNewList(ground, GL_COMPILE);
	{
		// Counter-clockwise seen from above (culling is on).
		static const GLfloat quad[] = { -3, -0.5f, -3, -3, -0.5f, 3, 3, -0.5f, 3, 3, -0.5f, -3 };

		glDisable(GL_TEXTURE_2D);
		glColor4f(0.3f, 0.6f, 0.3f, 1.0f);
		glNormal3f(0, 1, 0);
		glEnableClientState(GL_VERTEX_ARRAY);
		glVertexPointer(3, GL_FLOAT, 0, quad);
		glDrawArrays(GL_QUADS, 0, 4);
		glDisableClientState(GL_VERTEX_ARRAY);
	}
	glEndList();
	x64gl_check_error("setup");
}

static void frustum(float fovy, float aspect, float zn, float zf)
{
	float t = zn * tanf(fovy * 3.14159265f / 360.0f), r = t * aspect;
	GLfloat m[16] = { zn / r, 0, 0, 0, 0, zn / t, 0, 0, 0, 0, -(zf + zn) / (zf - zn), -1,
			  0, 0, -2 * zf * zn / (zf - zn), 0 };

	glLoadMatrixf(m);
}

static void draw(struct x64gl *g, int frame)
{
	static const GLfloat light_pos[] = { 2.0f, 3.0f, 2.0f, 1.0f }, white[] = { 1, 1, 1, 1 },
			     ambient[] = { 0.2f, 0.2f, 0.25f, 1 }, fog[] = { 0.5f, 0.6f, 0.7f, 1 },
			     plane[] = { 0, -1, 0, 1.2 };
	GLdouble clip[4] = { plane[0], plane[1], plane[2], plane[3] };

	(void)frame;
	glViewport(0, 0, g->width, g->height);
	glClearColor(fog[0], fog[1], fog[2], 1);
	glClearDepth(1.0);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LEQUAL);
	glEnable(GL_CULL_FACE);
	glCullFace(GL_BACK);
	glMatrixMode(GL_PROJECTION);
	frustum(50, (float)g->width / (float)g->height, 0.5f, 20);
	glMatrixMode(GL_MODELVIEW);
	glLoadIdentity();
	glTranslatef(0, -0.3f, -4);
	glRotatef(25, 1, 0, 0);
	glLightfv(GL_LIGHT0, GL_POSITION, light_pos);
	glLightfv(GL_LIGHT0, GL_DIFFUSE, white);
	glLightModelfv(GL_LIGHT_MODEL_AMBIENT, ambient);
	glEnable(GL_LIGHTING);
	glEnable(GL_LIGHT0);
	glEnable(GL_COLOR_MATERIAL);
	glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
	glFogi(GL_FOG_MODE, GL_LINEAR);
	glFogf(GL_FOG_START, 3.0f);
	glFogf(GL_FOG_END, 9.0f);
	glFogfv(GL_FOG_COLOR, fog);
	glEnable(GL_FOG);
	glCallList(ground);
	glPushMatrix();
	glRotatef(35, 0, 1, 0);
	glClipPlane(GL_CLIP_PLANE0, clip);
	glEnable(GL_CLIP_PLANE0);
	glEnable(GL_TEXTURE_2D);
	glBindTexture(GL_TEXTURE_2D, tex);
	glColor4f(1, 1, 1, 1);
	p_glBindBuffer(GL_ARRAY_BUFFER, vbo);
	glEnableClientState(GL_VERTEX_ARRAY);
	glEnableClientState(GL_NORMAL_ARRAY);
	glEnableClientState(GL_TEXTURE_COORD_ARRAY);
	glVertexPointer(3, GL_FLOAT, 8 * sizeof(GLfloat), (void *)0);
	glNormalPointer(GL_FLOAT, 8 * sizeof(GLfloat), (void *)(3 * sizeof(GLfloat)));
	glTexCoordPointer(2, GL_FLOAT, 8 * sizeof(GLfloat), (void *)(6 * sizeof(GLfloat)));
	glDrawArrays(GL_QUADS, 0, 24);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_LIGHTING);
	// The outline: lines over the faces, pulled forward.
	glEnable(GL_POLYGON_OFFSET_FILL);
	glPolygonOffset(1, 1);
	glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
	glLineWidth(2);
	glColor4f(0.1f, 0.1f, 0.1f, 1);
	glDrawArrays(GL_QUADS, 0, 24);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glDisable(GL_POLYGON_OFFSET_FILL);
	glDisableClientState(GL_TEXTURE_COORD_ARRAY);
	glDisableClientState(GL_NORMAL_ARRAY);
	glDisableClientState(GL_VERTEX_ARRAY);
	p_glBindBuffer(GL_ARRAY_BUFFER, 0);
	glDisable(GL_CLIP_PLANE0);
	glPopMatrix();
	glDisable(GL_FOG);
	x64gl_check_error("scene");
}

int main(void)
{
	struct x64gl g;

	if (x64gl_open(&g, "gl-scene", 0))
		return x64_done();
	setup();
	x64gl_run(&g, 5, draw);
	glDeleteLists(ground, 1);
	glDeleteTextures(1, &tex);
	x64gl_close(&g);
	return x64_done();
}
