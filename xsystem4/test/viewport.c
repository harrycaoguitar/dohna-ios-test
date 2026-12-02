#include <assert.h>
#include "gfx/viewport.h"

static void fit(int dw, int dh, int ww, int wh, SDL_Rect expected)
{
	SDL_Rect vp = gfx_fit_viewport(1280, 720, dw, dh);
	assert(vp.x == expected.x && vp.y == expected.y && vp.w == expected.w && vp.h == expected.h);

	int x, y;
	assert(gfx_window_to_logical(vp, dw, dh, ww, wh, 1280, 720, ww / 2, wh / 2, &x, &y));
	assert(x >= 639 && x <= 641 && y >= 359 && y <= 361);

	// Round trip at a real button position at both non-Retina and Retina scales.
	int wx = gfx_logical_to_window(1160, 1280, vp.x, vp.w, dw, ww);
	int wy = gfx_logical_to_window(464, 720, vp.y, vp.h, dh, wh);
	assert(gfx_window_to_logical(vp, dw, dh, ww, wh, 1280, 720, wx, wy, &x, &y));
	assert(x >= 1159 && x <= 1161 && y >= 463 && y <= 465);

	if (vp.y) {
		assert(!gfx_window_to_logical(vp, dw, dh, ww, wh, 1280, 720, ww / 2, 0, &x, &y));
		assert(!gfx_window_to_logical(vp, dw, dh, ww, wh, 1280, 720, ww / 2, wh - 1, &x, &y));
	}
	if (vp.x) {
		assert(!gfx_window_to_logical(vp, dw, dh, ww, wh, 1280, 720, 0, wh / 2, &x, &y));
		assert(!gfx_window_to_logical(vp, dw, dh, ww, wh, 1280, 720, ww - 1, wh / 2, &x, &y));
	}
}

int main(void)
{
	fit(1920, 1080, 1920, 1080, (SDL_Rect){0, 0, 1920, 1080});
	fit(2732, 2048, 1366, 1024, (SDL_Rect){0, 256, 2732, 1536});
	fit(2360, 1640, 1180, 820, (SDL_Rect){0, 156, 2360, 1327});
	fit(2266, 1488, 1133, 744, (SDL_Rect){0, 107, 2266, 1274});
	fit(2560, 1080, 2560, 1080, (SDL_Rect){320, 0, 1920, 1080});

	int x, y;
	SDL_Rect vp = gfx_fit_viewport(1280, 720, 0, 0);
	assert(!gfx_window_to_logical(vp, 0, 0, 1024, 768, 1280, 720, 50, 50, &x, &y));
	assert(x == -1 && y == -1);
	return 0;
}
