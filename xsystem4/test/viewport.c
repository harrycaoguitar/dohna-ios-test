#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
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

static void mobile(const char *name, int dw, int dh, int ww, int wh, SDL_Rect safe)
{
	SDL_Rect vp = gfx_fit_viewport_in_rect(1280, 720, safe);
	assert(vp.w > 0 && vp.h > 0);
	assert(vp.x >= safe.x && vp.y >= safe.y);
	assert(vp.x + vp.w <= safe.x + safe.w && vp.y + vp.h <= safe.y + safe.h);
	assert(abs(vp.w * 720 - vp.h * 1280) < 1280);
	assert(vp.w == safe.w || vp.h == safe.h);
	int points[][2] = {{16,16}, {1264,16}, {16,704}, {1264,704},
		{640,360}, {164,576}, {580,680}, {1140,680}, {1160,464}};
	int xtol = 1 + (int)((int64_t)1280 * dw / ((int64_t)vp.w * ww));
	int ytol = 1 + (int)((int64_t)720 * dh / ((int64_t)vp.h * wh));
	for (unsigned i = 0; i < sizeof(points) / sizeof(points[0]); i++) {
		int wx = gfx_logical_to_window(points[i][0], 1280, vp.x, vp.w, dw, ww);
		int wy = gfx_logical_to_window(points[i][1], 720, vp.y, vp.h, dh, wh);
		int x, y;
		assert(gfx_window_to_logical(vp, dw, dh, ww, wh, 1280, 720, wx, wy, &x, &y));
		assert(abs(x - points[i][0]) <= xtol && abs(y - points[i][1]) <= ytol);
	}
	int x, y;
	if (vp.x > 0)
		assert(!gfx_window_to_logical(vp, dw, dh, ww, wh, 1280, 720, 0, wh/2, &x, &y));
	if (vp.y > 0)
		assert(!gfx_window_to_logical(vp, dw, dh, ww, wh, 1280, 720, ww/2, 0, &x, &y));
	if ((int64_t)(ww - 1) * dw >= (int64_t)(vp.x + vp.w) * ww)
		assert(!gfx_window_to_logical(vp, dw, dh, ww, wh, 1280, 720, ww-1, wh/2, &x, &y));
	if ((int64_t)(wh - 1) * dh >= (int64_t)(vp.y + vp.h) * wh)
		assert(!gfx_window_to_logical(vp, dw, dh, ww, wh, 1280, 720, ww/2, wh-1, &x, &y));
	printf("%s: drawable %dx%d, safe %d,%d %dx%d, fitted %d,%d %dx%d; 9 button/corner mappings PASS\n",
		name, dw, dh, safe.x, safe.y, safe.w, safe.h, vp.x, vp.y, vp.w, vp.h);
}

static void ipad_aspect(int dw, int dh, int ww, int wh)
{
	SDL_Rect safe = {0, 0, dw, dh - 40};
	SDL_Rect vp = gfx_mobile_viewport(1280, 720, dw, dh, safe, true);
	SDL_Rect expected = gfx_fit_viewport(1280, 720, dw, dh);
	assert(SDL_RectEquals(&vp, &expected));
	assert(abs(vp.w * 720 - vp.h * 1280) < 1280);
	int targets[][2] = {{0,0}, {1278,0}, {0,718}, {1278,718}, {640,360},
		{1160,579}, {580,680}, {164,576}};
	for (unsigned i = 0; i < sizeof(targets)/sizeof(*targets); i++) {
		int wx = gfx_logical_to_window(targets[i][0], 1280, vp.x, vp.w, dw, ww);
		int wy = gfx_logical_to_window(targets[i][1], 720, vp.y, vp.h, dh, wh);
		int x, y;
		assert(gfx_window_to_logical(vp, dw, dh, ww, wh, 1280, 720, wx, wy, &x, &y));
		assert(abs(x-targets[i][0]) <= 2 && abs(y-targets[i][1]) <= 2);
	}
	int x, y;
	if (vp.y > 0) {
		assert(!gfx_window_to_logical(vp, dw, dh, ww, wh, 1280, 720, ww/2, 0, &x, &y));
		assert(!gfx_window_to_logical(vp, dw, dh, ww, wh, 1280, 720, ww/2, wh-1, &x, &y));
	}
	printf("iPad aspect %dx%d drawable/%dx%d points: no distortion/cropping, 8 touch mappings PASS\n",dw,dh,ww,wh);
}

int main(void)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	fit(1920, 1080, 1920, 1080, (SDL_Rect){0, 0, 1920, 1080});
	fit(2732, 2048, 1366, 1024, (SDL_Rect){0, 256, 2732, 1536});
	fit(2360, 1640, 1180, 820, (SDL_Rect){0, 156, 2360, 1327});
	fit(2266, 1488, 1133, 744, (SDL_Rect){0, 107, 2266, 1274});
	fit(2560, 1080, 2560, 1080, (SDL_Rect){320, 0, 1920, 1080});

	mobile("16:9 phone", 1334, 750, 667, 375, (SDL_Rect){0,0,1334,750});
	mobile("notched phone landscape", 2556, 1179, 852, 393, (SDL_Rect){177,0,2202,1116});
	mobile("phone left notch", 2556, 1179, 852, 393, (SDL_Rect){177,0,2379,1116});
	mobile("phone right notch", 2556, 1179, 852, 393, (SDL_Rect){0,0,2379,1116});
	mobile("phone portrait transition", 1179, 2556, 393, 852, (SDL_Rect){0,177,1179,2277});
	mobile("iPad 4:3", 2732, 2048, 1366, 1024, (SDL_Rect){0,0,2732,2008});
	mobile("iPad 10:7", 2360, 1640, 1180, 820, (SDL_Rect){0,0,2360,1600});
	mobile("iPad mini", 2266, 1488, 1133, 744, (SDL_Rect){0,0,2266,1448});
	mobile("iPad portrait transition", 2048, 2732, 1024, 1366, (SDL_Rect){0,0,2048,2692});
	mobile("narrow tablet window", 1024, 1536, 512, 768, (SDL_Rect){0,0,1024,1496});
	mobile("ultrawide phone", 3200, 1440, 1600, 720, (SDL_Rect){100,0,3000,1380});
	mobile("fractional display scale", 2501, 1163, 834, 388, (SDL_Rect){173,0,2156,1100});
	ipad_aspect(2732, 2048, 1366, 1024);
	ipad_aspect(2360, 1640, 1180, 820);
	ipad_aspect(2266, 1488, 1133, 744);
	ipad_aspect(2048, 1536, 1024, 768);
	ipad_aspect(2048, 2732, 1024, 1366);
	SDL_Rect phone_safe = {177,0,2202,1116};
	SDL_Rect phone = gfx_mobile_viewport(1280,720,2556,1179,phone_safe,false);
	SDL_Rect fitted_phone = gfx_fit_viewport_in_rect(1280,720,phone_safe);
	assert(SDL_RectEquals(&phone, &fitted_phone));
	SDL_Rect zero = gfx_mobile_viewport(1280,720,0,0,phone_safe,true);
	assert(!zero.w && !zero.h);

	int x, y;
	SDL_Rect vp = gfx_fit_viewport(1280, 720, 0, 0);
	assert(!gfx_window_to_logical(vp, 0, 0, 1024, 768, 1280, 720, 50, 50, &x, &y));
	assert(x == -1 && y == -1);
	vp = gfx_fit_viewport_in_rect(1280, 720, (SDL_Rect){59,0,0,0});
	assert(vp.w == 0 && vp.h == 0);
	return 0;
}
