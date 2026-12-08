// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - x86-64 display test (Phase 8): GLSL. The engine's
// shading-language version is not known yet (docs/recon/engine-91bff107.md
// §5: its GL strings could not be logged); Panda3D writes #version 120
// shaders for a compatibility context and #version 150/330 ones for newer
// paths, so both are here: the left half in GLSL 1.20 with the fixed-function
// built-ins (gl_Vertex, gl_ModelViewProjectionMatrix, gl_Color), the right
// half in GLSL 3.30 with a vertex array object, attributes and uniforms.
// Shader and program calls through glXGetProcAddress, as the engine's 40.
#include "x64gl.h"

#define P(type, name) static type p_##name
P(PFNGLCREATESHADERPROC, glCreateShader);
P(PFNGLSHADERSOURCEPROC, glShaderSource);
P(PFNGLCOMPILESHADERPROC, glCompileShader);
P(PFNGLGETSHADERIVPROC, glGetShaderiv);
P(PFNGLGETSHADERINFOLOGPROC, glGetShaderInfoLog);
P(PFNGLCREATEPROGRAMPROC, glCreateProgram);
P(PFNGLATTACHSHADERPROC, glAttachShader);
P(PFNGLBINDATTRIBLOCATIONPROC, glBindAttribLocation);
P(PFNGLLINKPROGRAMPROC, glLinkProgram);
P(PFNGLGETPROGRAMIVPROC, glGetProgramiv);
P(PFNGLGETPROGRAMINFOLOGPROC, glGetProgramInfoLog);
P(PFNGLUSEPROGRAMPROC, glUseProgram);
P(PFNGLGETUNIFORMLOCATIONPROC, glGetUniformLocation);
P(PFNGLUNIFORM4FPROC, glUniform4f);
P(PFNGLUNIFORM1IPROC, glUniform1i);
P(PFNGLGENVERTEXARRAYSPROC, glGenVertexArrays);
P(PFNGLBINDVERTEXARRAYPROC, glBindVertexArray);
P(PFNGLGENBUFFERSPROC, glGenBuffers);
P(PFNGLBINDBUFFERPROC, glBindBuffer);
P(PFNGLBUFFERDATAPROC, glBufferData);
P(PFNGLVERTEXATTRIBPOINTERPROC, glVertexAttribPointer);
P(PFNGLENABLEVERTEXATTRIBARRAYPROC, glEnableVertexAttribArray);
P(PFNGLDELETEPROGRAMPROC, glDeleteProgram);
#define L(name) p_##name = (typeof(p_##name))x64gl_proc(#name)

static const char *const vs120 =
	"#version 120\n"
	"varying vec4 c;\n"
	"varying vec2 uv;\n"
	"void main() { c = gl_Color; uv = gl_Vertex.xy; gl_Position = gl_ModelViewProjectionMatrix * gl_Vertex; }\n";
static const char *const fs120 =
	"#version 120\n"
	"varying vec4 c;\n"
	"varying vec2 uv;\n"
	"void main() { float r = length(uv - vec2(-0.5, 0.0)); gl_FragColor = c * (r < 0.3 ? 1.0 : 0.5); }\n";
static const char *const vs330 =
	"#version 330 core\n"
	"layout(location = 0) in vec2 pos;\n"
	"layout(location = 1) in vec3 col;\n"
	"out vec3 v_col;\n"
	"void main() { v_col = col; gl_Position = vec4(pos, 0.0, 1.0); }\n";
static const char *const fs330 =
	"#version 330 core\n"
	"in vec3 v_col;\n"
	"uniform vec4 tint;\n"
	"out vec4 frag;\n"
	"void main() { frag = vec4(v_col * tint.rgb, 1.0); }\n";

static GLuint prog120, prog330, vao, vbo;
static GLint tint_at;

static GLuint compile(GLenum type, const char *src)
{
	GLuint s = p_glCreateShader(type);
	GLint ok = 0;
	char log[512] = "";

	p_glShaderSource(s, 1, &src, NULL);
	p_glCompileShader(s);
	p_glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
	if (!ok)
		p_glGetShaderInfoLog(s, sizeof(log), NULL, log);
	CHECK(ok, "compile: %s", log);
	return s;
}

static GLuint link(const char *vs, const char *fs, int bind)
{
	GLuint p = p_glCreateProgram();
	GLint ok = 0;
	char log[512] = "";

	p_glAttachShader(p, compile(GL_VERTEX_SHADER, vs));
	p_glAttachShader(p, compile(GL_FRAGMENT_SHADER, fs));
	if (bind) {
		p_glBindAttribLocation(p, 0, "pos");
		p_glBindAttribLocation(p, 1, "col");
	}
	p_glLinkProgram(p);
	p_glGetProgramiv(p, GL_LINK_STATUS, &ok);
	if (!ok)
		p_glGetProgramInfoLog(p, sizeof(log), NULL, log);
	CHECK(ok, "link: %s", log);
	return p;
}

static void setup(void)
{
	static const GLfloat right[] = { 0.1f, -0.8f, 1, 0, 0, 0.9f, -0.8f, 0, 1, 0, 0.9f, 0.8f, 0, 0, 1,
					 0.1f, -0.8f, 1, 0, 0, 0.9f, 0.8f, 0, 0, 1, 0.1f, 0.8f, 1, 1, 0 };

	L(glCreateShader); L(glShaderSource); L(glCompileShader); L(glGetShaderiv); L(glGetShaderInfoLog);
	L(glCreateProgram); L(glAttachShader); L(glBindAttribLocation); L(glLinkProgram); L(glGetProgramiv);
	L(glGetProgramInfoLog); L(glUseProgram); L(glGetUniformLocation); L(glUniform4f); L(glUniform1i);
	L(glGenVertexArrays); L(glBindVertexArray); L(glGenBuffers); L(glBindBuffer); L(glBufferData);
	L(glVertexAttribPointer); L(glEnableVertexAttribArray); L(glDeleteProgram);
	prog120 = link(vs120, fs120, 0);
	prog330 = link(vs330, fs330, 1);
	tint_at = p_glGetUniformLocation(prog330, "tint");
	CHECK(tint_at >= 0, "uniform tint not found");
	p_glGenVertexArrays(1, &vao);
	p_glBindVertexArray(vao);
	p_glGenBuffers(1, &vbo);
	p_glBindBuffer(GL_ARRAY_BUFFER, vbo);
	p_glBufferData(GL_ARRAY_BUFFER, sizeof(right), right, GL_STATIC_DRAW);
	p_glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(GLfloat), (void *)0);
	p_glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(GLfloat), (void *)(2 * sizeof(GLfloat)));
	p_glEnableVertexAttribArray(0);
	p_glEnableVertexAttribArray(1);
	p_glBindVertexArray(0);
	p_glBindBuffer(GL_ARRAY_BUFFER, 0);
	x64gl_check_error("setup");
}

static void draw(struct x64gl *g, int frame)
{
	static const GLfloat left[] = { -0.9f, -0.8f, -0.1f, -0.8f, -0.1f, 0.8f, -0.9f, 0.8f };
	static const GLubyte colours[] = { 255, 128, 0, 255, 255, 128, 0, 255, 0, 200, 255, 255, 0, 200, 255, 255 };

	(void)frame;
	glViewport(0, 0, g->width, g->height);
	glClearColor(0.1f, 0.1f, 0.1f, 1);
	glClear(GL_COLOR_BUFFER_BIT);
	glMatrixMode(GL_PROJECTION);
	glLoadIdentity();
	glMatrixMode(GL_MODELVIEW);
	glLoadIdentity();
	p_glUseProgram(prog120);
	glEnableClientState(GL_VERTEX_ARRAY);
	glEnableClientState(GL_COLOR_ARRAY);
	glVertexPointer(2, GL_FLOAT, 0, left);
	glColorPointer(4, GL_UNSIGNED_BYTE, 0, colours);
	glDrawArrays(GL_QUADS, 0, 4);
	glDisableClientState(GL_COLOR_ARRAY);
	glDisableClientState(GL_VERTEX_ARRAY);
	p_glUseProgram(prog330);
	p_glUniform4f(tint_at, 1.0f, 0.75f, 0.5f, 1.0f);
	p_glBindVertexArray(vao);
	glDrawArrays(GL_TRIANGLES, 0, 6);
	p_glBindVertexArray(0);
	p_glUseProgram(0);
	x64gl_check_error("draw");
}

int main(void)
{
	struct x64gl g;

	if (x64gl_open(&g, "gl-shader", 0))
		return x64_done();
	setup();
	x64gl_run(&g, 5, draw);
	p_glDeleteProgram(prog120);
	p_glDeleteProgram(prog330);
	x64gl_close(&g);
	return x64_done();
}
