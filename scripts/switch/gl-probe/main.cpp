#include <SDL.h>
#ifdef PROBE_GLES1
#include <GLES/gl.h>
#else
#include <GL/gl.h>
#endif
extern "C" {
#include <switch/kernel/svc.h>
}
#include <cstdarg>
#include <cstdio>
#include <cstring>

static void report(const char *format, ...)
{
	char text[512];
	va_list ap;
	va_start(ap, format);
	vsnprintf(text, sizeof(text), format, ap);
	va_end(ap);
	svcOutputDebugString(text, strlen(text));
	if (auto f = fopen("sdmc:/dxx-gl-probe.log", "a")) {
		fprintf(f, "%s\n", text);
		fclose(f);
	}
}

int main(int, char **)
{
	report("DXX GL probe start");
	if (SDL_Init(SDL_INIT_VIDEO) < 0) {
		report("SDL_Init: %s", SDL_GetError());
		return 1;
	}
#ifdef PROBE_GLES1
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 1);
#else
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, 0);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
#endif
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
	SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 16);
	auto window = SDL_CreateWindow("DXX GL probe", 0, 0, 1280, 720, SDL_WINDOW_OPENGL);
	auto context = window ? SDL_GL_CreateContext(window) : nullptr;
	if (!context) {
		report("Window/context: %s", SDL_GetError());
		return 1;
	}
#ifndef PROBE_GLES1
#define LOAD(name) auto name = reinterpret_cast<decltype(&::name)>(SDL_GL_GetProcAddress(#name)); \
	if (!name) { report("Missing: %s", #name); return 1; }
	LOAD(glGetString) LOAD(glViewport) LOAD(glClearColor) LOAD(glClear)
	LOAD(glMatrixMode) LOAD(glLoadIdentity) LOAD(glEnable)
	LOAD(glOrtho)
	LOAD(glTexParameteri) LOAD(glTexImage2D) LOAD(glEnableClientState)
	LOAD(glVertexPointer) LOAD(glTexCoordPointer) LOAD(glDrawArrays)
	LOAD(glReadPixels) LOAD(glGetError) LOAD(glGenTextures) LOAD(glBindTexture)
#undef LOAD
#endif
	int w, h;
	SDL_GL_GetDrawableSize(window, &w, &h);
	report("GL %s | %s | %dx%d", glGetString(GL_VERSION), glGetString(GL_RENDERER), w, h);
	glViewport(0, 0, w, h);
	glMatrixMode(GL_PROJECTION);
	glLoadIdentity();
#ifdef PROBE_GLES1
	glOrthof(0, 1, 0, 1, -1, 1);
#else
	glOrtho(0, 1, 0, 1, -1, 1);
#endif
	glMatrixMode(GL_MODELVIEW);
	glLoadIdentity();
	glClearColor(0, 0, 0, 1);
	glClear(GL_COLOR_BUFFER_BIT);
	GLuint texture;
	glGenTextures(1, &texture);
	glBindTexture(GL_TEXTURE_2D, texture);
	glEnable(GL_TEXTURE_2D);
	const GLubyte texels[][4] = {{255,0,0,255}, {0,255,0,255}, {0,0,255,255}, {255,255,0,255}};
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, texels);
	const GLfloat xy[] = {.125f,.125f, .875f,.125f, .875f,.875f, .125f,.875f};
	const GLfloat uv[] = {0,0, 1,0, 1,1, 0,1};
	glEnableClientState(GL_VERTEX_ARRAY);
	glEnableClientState(GL_TEXTURE_COORD_ARRAY);
	glVertexPointer(2, GL_FLOAT, 0, xy);
	glTexCoordPointer(2, GL_FLOAT, 0, uv);
	glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
	bool pass = w > 0 && h > 0;
	for (int i = 0; i < 5; ++i) {
		const GLubyte black[] = {0,0,0,255};
		GLubyte actual[4] = {};
		int x = i == 4 ? w / 16 : (1 + 2 * (i & 1)) * w / 4;
		int y = i == 4 ? h / 16 : (1 + 2 * (i >> 1)) * h / 4;
		glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, actual);
		report("Pixel %d,%d = %u,%u,%u,%u", x, y, actual[0], actual[1], actual[2], actual[3]);
		pass &= !memcmp(actual, i == 4 ? black : texels[i], 4);
	}
	auto error = glGetError();
	SDL_GL_SwapWindow(window);
	report("Readback %s; glGetError=0x%x", pass && !error ? "PASS" : "FAIL", error);
	SDL_Delay(2000);
	SDL_GL_DeleteContext(context);
	SDL_DestroyWindow(window);
	SDL_Quit();
	return pass && !error ? 0 : 1;
}
