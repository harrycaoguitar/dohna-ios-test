#include <assert.h>
#include <cglm/cglm.h>
#include "../src/parts/hit-test.h"
#include "../src/parts/transform.h"

static void expect_point(mat4 transform, float sx, float sy, float x, float y)
{
	float lx, ly;
	assert(parts_hit_local(transform, sx, sy, &lx, &ly));
	assert(fabsf(lx - x) < 0.001f);
	assert(fabsf(ly - y) < 0.001f);
}

int main(void)
{
	mat4 m = GLM_MAT4_IDENTITY_INIT;
	// A 70% parameter panel must scale its child position as well as size.
	parts_transform_append(m, 52, 318, 0, 0, 0, 0.7f, 0.7f);
	parts_transform_append(m, 134, 139, 0, 0, 0, 1, 1);
	assert(fabsf(m[3][0] - 145.8f) < 0.001f);
	assert(fabsf(m[3][1] - 415.3f) < 0.001f);
	expect_point(m, 152.8f, 429.3f, 10, 20);
	// Nested rotation carries the child's origin around the parent.
	glm_mat4_identity(m);
	parts_transform_append(m, 100, 200, 0, 0, 90, 2, 1);
	parts_transform_append(m, 10, 20, 0, 0, 0, 1, 1);
	assert(fabsf(m[3][0] - 80) < 0.001f);
	assert(fabsf(m[3][1] - 220) < 0.001f);
	expect_point(m, 76, 226, 3, 4);
	glm_mat4_identity(m);
	glm_translate(m, (vec3){ 210, 100, 0 });
	glm_rotate_z(m, glm_rad(90), m);
	glm_scale(m, (vec3){ 0.5f, 2, 1 });
	glm_translate(m, (vec3){ -20, -10, 0 });
	expect_point(m, 190, 105, 30, 20);
	expect_point(m, 222, 85, -10, 4);

	// An X rotation foreshortens Y; a mirrored Y scale remains invertible.
	glm_mat4_identity(m);
	glm_rotate_x(m, glm_rad(60), m);
	glm_scale(m, (vec3){ 1, -2, 1 });
	expect_point(m, 4, -6, 4, 6);

	glm_scale(m, (vec3){ 0, 1, 1 });
	float lx, ly;
	assert(!parts_hit_local(m, 0, 0, &lx, &ly));
	return 0;
}
