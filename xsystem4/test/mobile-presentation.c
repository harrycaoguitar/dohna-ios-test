#define SDL_MAIN_HANDLED
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <SDL.h>
#include "system4/ain.h"
#include "vm.h"
#include "xsystem4.h"
#include "gfx/gfx.h"
#include "gfx/private.h"
#include "gfx/viewport.h"

static SDL_Color *presented;
static int presented_w, presented_h;
static int inset_left, inset_top, inset_right, inset_bottom;

// Exercise the production iOS presentation path on an actual desktop GL
// drawable. Only UIKit's device-provided safe insets are substituted.
static void capture_swap(SDL_Window *window)
{
	SDL_GL_GetDrawableSize(window, &presented_w, &presented_h);
	free(presented);
	presented = malloc((size_t)presented_w * presented_h * sizeof(*presented));
	assert(presented);
	glReadPixels(0, 0, presented_w, presented_h, GL_RGBA, GL_UNSIGNED_BYTE, presented);
}

#define __IOS__ 1
#define SDL_GL_SwapWindow capture_swap
#ifndef MOBILE_VIDEO_SOURCE
#define MOBILE_VIDEO_SOURCE "../src/video.c"
#endif
#include MOBILE_VIDEO_SOURCE
#undef SDL_GL_SwapWindow
#undef __IOS__

SDL_Rect gfx_ios_safe_area(SDL_Window *window, int dw, int dh)
{
	int ww, wh;
	SDL_GetWindowSize(window, &ww, &wh);
	int left = (inset_left * dw + ww - 1) / ww;
	int right = (inset_right * dw + ww - 1) / ww;
	int top = (inset_top * dh + wh - 1) / wh;
	int bottom = (inset_bottom * dh + wh - 1) / wh;
	return (SDL_Rect){left, top, dw - left - right, dh - top - bottom};
}

static SDL_Color pixel(int x, int y)
{
	assert(x >= 0 && x < presented_w && y >= 0 && y < presented_h);
	return presented[(presented_h - y - 1) * presented_w + x];
}

static void point(int x, int y, SDL_Color expected)
{
	SDL_Rect vp = sdl.viewport;
	int dx = vp.x + (int)((int64_t)x * vp.w / 1280);
	int dy = vp.y + (int)((int64_t)y * vp.h / 720);
	SDL_Color actual = pixel(dx, dy);
	assert(abs(actual.r - expected.r) <= 1 && abs(actual.g - expected.g) <= 1
		&& abs(actual.b - expected.b) <= 1);
}

static void check(const char *name, int w, int h, int left, int top, int right, int bottom)
{
	SDL_SetWindowSize(sdl.window, w, h);
	SDL_PumpEvents();
	inset_left = left; inset_top = top; inset_right = right; inset_bottom = bottom;
	gfx_update_screen_scale();
	gfx_swap();
	SDL_Rect safe = gfx_ios_safe_area(sdl.window, presented_w, presented_h);
	SDL_Rect expected = gfx_fit_viewport(1280, 720, safe.w, safe.h);
	expected.x += safe.x; expected.y += safe.y;
	SDL_Rect vp = sdl.viewport;
	printf("%s: safe %d,%d %dx%d; actual viewport %d,%d %dx%d; expected %d,%d %dx%d\n",
		name, safe.x, safe.y, safe.w, safe.h, vp.x, vp.y, vp.w, vp.h,
		expected.x, expected.y, expected.w, expected.h);
	assert(SDL_RectEquals(&vp, &expected));
	point(16, 16, (SDL_Color){255,0,0,255});
	point(1264, 16, (SDL_Color){0,255,0,255});
	point(16, 704, (SDL_Color){0,0,255,255});
	point(1264, 704, (SDL_Color){255,255,0,255});
	int white_left = presented_w, white_right = -1, white_top = presented_h, white_bottom = -1;
	int outside = 0;
	for (int y = 0; y < presented_h; y++) for (int x = 0; x < presented_w; x++) {
		SDL_Color c = pixel(x, y);
		if (x < vp.x || y < vp.y || x >= vp.x + vp.w || y >= vp.y + vp.h)
			outside += c.r != 0 || c.g != 0 || c.b != 0;
		if (c.r >= 250 && c.g >= 250 && c.b >= 250) {
			if (x < white_left) white_left = x;
			if (x > white_right) white_right = x;
			if (y < white_top) white_top = y;
			if (y > white_bottom) white_bottom = y;
		}
	}
	assert(!outside);
	assert(white_right > white_left && white_bottom > white_top);
	assert(abs((white_right - white_left) - (white_bottom - white_top)) <= 1);
	GLint viewport[4]; glGetIntegerv(GL_VIEWPORT, viewport);
	assert(viewport[0] == 0 && viewport[1] == 0 && viewport[2] == 1280 && viewport[3] == 720);
	assert(glGetError() == GL_NO_ERROR);
	puts("PASS: four corners visible, central square undistorted, margins black, logical canvas restored");
}

int main(void)
{
	SDL_SetMainReady(); setvbuf(stdout, NULL, _IONBF, 0);
	config.game_name = "Mobile presentation regression"; config.game_dir = ".";
	config.view_width = 1280; config.view_height = 720;
	struct ain program = {.version = 14}; ain = &program;
	gfx_init(); SDL_SetWindowFullscreen(sdl.window, 0); SDL_HideWindow(sdl.window);
	Texture *canvas = gfx_main_surface();
	gfx_fill(canvas, 0, 0, 1280, 720, 36, 72, 108);
	gfx_fill(canvas, 0, 0, 32, 32, 255, 0, 0);
	gfx_fill(canvas, 1248, 0, 32, 32, 0, 255, 0);
	gfx_fill(canvas, 0, 688, 32, 32, 0, 0, 255);
	gfx_fill(canvas, 1248, 688, 32, 32, 255, 255, 0);
	gfx_fill(canvas, 590, 310, 100, 100, 255, 255, 255);
	check("phone notch left", 1200, 600, 44, 0, 0, 21);
	check("phone notch right", 1200, 600, 0, 0, 44, 21);
	check("iPad 4:3", 1024, 768, 0, 0, 0, 20);
	check("iPad wider", 1180, 820, 0, 0, 0, 20);
	check("phone portrait transition", 600, 1200, 0, 59, 0, 34);
	check("landscape restored", 1200, 600, 44, 0, 0, 21);
	free(presented); presented = NULL;
	return 0;
}
