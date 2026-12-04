#ifndef SYSTEM4_PARTS_HIT_TEST_H
#define SYSTEM4_PARTS_HIT_TEST_H

#include <math.h>
#include <stdbool.h>
#include <cglm/types.h>

// Sprites use an orthographic projection and render their local Z=0 plane.
// Invert its projected XY basis, not the full 3D transform at screen Z=0.
static inline bool parts_hit_local(mat4 m, float x, float y, float *lx, float *ly)
{
	float det = m[0][0] * m[1][1] - m[0][1] * m[1][0];
	if (!isfinite(det) || fabsf(det) < 0.000001f)
		return false;
	x -= m[3][0];
	y -= m[3][1];
	*lx = (x * m[1][1] - y * m[1][0]) / det;
	*ly = (y * m[0][0] - x * m[0][1]) / det;
	return true;
}

#endif
