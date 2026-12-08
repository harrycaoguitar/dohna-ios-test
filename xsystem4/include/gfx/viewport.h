#ifndef SYSTEM4_GFX_VIEWPORT_H
#define SYSTEM4_GFX_VIEWPORT_H

#include <stdint.h>
#include <stdbool.h>
#include <SDL_rect.h>

// All viewport rectangles use a top-left origin in drawable pixels.
static inline SDL_Rect gfx_fit_viewport(int logical_w, int logical_h, int dw, int dh)
{
	if (logical_w <= 0 || logical_h <= 0 || dw <= 0 || dh <= 0)
		return (SDL_Rect){0};
	int w = dw, h = dh;
	if ((int64_t)dw * logical_h <= (int64_t)dh * logical_w)
		h = (int)((int64_t)dw * logical_h / logical_w);
	else
		w = (int)((int64_t)dh * logical_w / logical_h);
	return (SDL_Rect){(dw - w) / 2, (dh - h) / 2, w, h};
}

// Safe bounds use the same drawable-pixel coordinates as presentation and input.
static inline SDL_Rect gfx_fit_viewport_in_rect(int logical_w, int logical_h, SDL_Rect bounds)
{
	SDL_Rect vp = gfx_fit_viewport(logical_w, logical_h, bounds.w, bounds.h);
	if (vp.w <= 0 || vp.h <= 0)
		return (SDL_Rect){0};
	vp.x += bounds.x;
	vp.y += bounds.y;
	return vp;
}

struct SDL_Window;
SDL_Rect gfx_ios_safe_area(struct SDL_Window *window, int drawable_w, int drawable_h);
bool gfx_ios_is_ipad(void);

// Preserve the authored aspect ratio on every device. iPad uses the complete
// drawable bounds; phones additionally respect notch/home-indicator insets.
static inline SDL_Rect gfx_mobile_viewport(int logical_w, int logical_h, int dw, int dh,
		SDL_Rect safe, bool ipad)
{
	if (logical_w <= 0 || logical_h <= 0 || dw <= 0 || dh <= 0)
		return (SDL_Rect){0};
	return ipad ? gfx_fit_viewport(logical_w, logical_h, dw, dh)
		: gfx_fit_viewport_in_rect(logical_w, logical_h, safe);
}

// Convert directly from window points to the logical surface; rounding the
// drawable's edges to window points first shifts hitboxes on Retina displays.
static inline bool gfx_window_to_logical(SDL_Rect vp, int dw, int dh, int ww, int wh,
		int lw, int lh, int wx, int wy, int *x, int *y)
{
	if (vp.w <= 0 || vp.h <= 0 || dw <= 0 || dh <= 0 || ww <= 0 || wh <= 0) {
		*x = *y = -1;
		return false;
	}
	int64_t sx = (int64_t)wx * dw - (int64_t)vp.x * ww;
	int64_t sy = (int64_t)wy * dh - (int64_t)vp.y * wh;
	int64_t sw = (int64_t)vp.w * ww;
	int64_t sh = (int64_t)vp.h * wh;
	*x = sx < 0 ? -1 : sx >= sw ? lw : (int)(sx * lw / sw);
	*y = sy < 0 ? -1 : sy >= sh ? lh : (int)(sy * lh / sh);
	return sx >= 0 && sx < sw && sy >= 0 && sy < sh;
}

static inline int gfx_logical_to_window(int logical, int logical_size, int vp_start,
		int vp_size, int drawable_size, int window_size)
{
	// Pick a window point near the centre of the logical pixel. Integer
	// arithmetic also keeps the inverse exact on a 1:1 drawable.
	int64_t numerator = (int64_t)2 * vp_start * logical_size
		+ ((int64_t)2 * logical + 1) * vp_size;
	int point = (int)(numerator * window_size / ((int64_t)2 * logical_size * drawable_size));
	if (logical >= 0 && logical < logical_size) {
		int first = ((int64_t)vp_start * window_size + drawable_size - 1) / drawable_size;
		int last = ((int64_t)(vp_start + vp_size) * window_size + drawable_size - 1) / drawable_size - 1;
		if (point < first) point = first;
		if (point > last) point = last;
	}
	return point;
}

#endif
