#ifndef SYSTEM4_PARTS_TRANSFORM_H
#define SYSTEM4_PARTS_TRANSFORM_H

#include <cglm/cglm.h>

static inline void parts_transform_append(mat4 m, float x, float y,
		float rx, float ry, float rz, float sx, float sy)
{
	glm_translate(m, (vec3){x, y, 0});
	glm_rotate_x(m, glm_rad(-rx), m);
	glm_rotate_y(m, glm_rad(ry), m);
	glm_rotate_z(m, glm_rad(rz), m);
	glm_scale(m, (vec3){sx, sy, 1});
}

#endif
