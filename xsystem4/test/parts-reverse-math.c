#define SDL_MAIN_HANDLED
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "system4/ain.h"
#include "system4/string.h"
#include "vm.h"
#include "vm/heap.h"
#include "vm/page.h"
#include "xsystem4.h"
#include "gfx/private.h"
#include "parts/parts_internal.h"
#ifndef REVERSE_PARTS_SOURCE
#define REVERSE_PARTS_SOURCE "../src/parts/parts.c"
#define REVERSE_HLL_SOURCE "../src/hll/PartsEngine.c"
#define REVERSE_SAVE_SOURCE "../src/parts/save.c"
#define REVERSE_MATH_SOURCE "../src/hll/Math.c"
#endif
#include REVERSE_PARTS_SOURCE
#include REVERSE_HLL_SOURCE
#include REVERSE_SAVE_SOURCE
#include REVERSE_MATH_SOURCE

enum { REVERSE, IS_REVERSE, GAUGE, IS_GAUGE, REVERSE_LR, IS_REVERSE_LR, NUMERATOR, DENOMINATOR, RATE, CG_DEFORM };

static bool component_reversed(struct parts *p)
{
#ifdef REVERSE_BASELINE
	return false;
#else
	return p->local.reverse_tb;
#endif
}

static void invoke(int fn, int no, bool enable, int state)
{
	stack_push(no);
	stack_push(enable);
	if (fn == GAUGE)
		stack_push(state);
	hll_call(0, fn, 0, -1);
	assert(stack_ptr == 0);
}

static bool query(int fn, int no, int state)
{
	stack_push(no);
	if (fn == IS_GAUGE)
		stack_push(state);
	hll_call(0, fn, 0, -1);
	bool value = stack_pop().i;
	assert(stack_ptr == 0);
	return value;
}

static float random_float(void)
{
	hll_call(1, 0, 0, -1);
	float result = stack_pop().f;
	assert(stack_ptr == 0);
	return result;
}

static float gauge_value(int fn, int no, int state)
{
	stack_push(no); stack_push(state);
	hll_call(0, fn, 0, -1);
	float value = stack_pop().f;
	assert(stack_ptr == 0);
	return value;
}

static void gauge_rate(int no, float numerator, float denominator, int state)
{
	stack_push(no); stack_push(numerator); stack_push(denominator); stack_push(state);
	hll_call(0, RATE, 0, -1);
	assert(stack_pop().i && stack_ptr == 0);
}

static void check_random(void)
{
	bool varied = false;
	float previous = random_float();
	for (int i = 0; i < 4096; i++) {
		float value = random_float();
		assert(isfinite(value) && value >= 0 && value <= 1);
		varied |= value != previous;
		previous = value;
	}
	assert(varied);
	// Control the generator's next raw word, then exercise the real HLL ABI.
	mt_initialized = true;
	mt.i = 0;
	mt.st[0] = 0;
	assert(random_float() == 0);
	// Invert the tempering transform for an exact UINT32_MAX output.
	uint32_t value = UINT32_MAX, next = value;
	for (int i = 0; i < 32; i++) next = value ^ (next >> 18);
	value = next;
	for (int i = 0; i < 32; i++) next = value ^ ((next << 15) & 0xefc60000);
	value = next;
	for (int i = 0; i < 32; i++) next = value ^ ((next << 7) & 0x9d2c5680);
	value = next;
	for (int i = 0; i < 32; i++) next = value ^ (next >> 11);
	mt.i = 0;
	mt.st[0] = next;
	assert(random_float() == 1);
	puts("PASS: registered Math.MTRandFInclude1 varies over [0,1] and includes exact zero/one endpoints");
}

static SDL_Color *render(struct parts *p)
{
	Texture texture = {0};
	gfx_init_texture_rgba(&texture, config.view_width, config.view_height, (SDL_Color){0,0,0,0});
	GLuint fbo = gfx_set_framebuffer(GL_DRAW_FRAMEBUFFER, &texture, 0, 0, texture.w, texture.h);
	p->sp.render(&p->sp);
	gfx_reset_framebuffer(GL_DRAW_FRAMEBUFFER, fbo);
	SDL_Color *pixels = gfx_get_pixels(&texture);
	gfx_delete_texture(&texture);
	assert(glGetError() == GL_NO_ERROR);
	return pixels;
}

static SDL_Color pixel(SDL_Color *pixels, int x, int y)
{
	return pixels[y * config.view_width + x];
}

static void panel(int no)
{
	PE_ClearPartsConstructionProcess(no, 1);
	PE_AddCreateToPartsConstructionProcess(no, 2, 4, 1);
	for (int y = 0; y < 4; y++)
		PE_AddFillWithAlphaToPartsConstructionProcess(no, 0, y, 2, 1, 20 + y * 60, 0, 0, 255, 1);
	assert(PE_BuildPartsConstructionProcess(no, 1));
	PE_SetPartsOriginPosMode(no, PARTS_ALIGN_TOP_LEFT);
}

static void expect_same(struct parts *p, SDL_Color *expected)
{
	SDL_Color *actual = render(p);
	assert(!memcmp(actual, expected, config.view_width * config.view_height * sizeof(*actual)));
	free(actual);
}

static void check_component(void)
{
	const int parent = 8100, child = 8101;
	PE_SetPos(parent, 30, 40);
	PE_SetPartsMagY(parent, 2);
	PE_SetPos(child, 4, 3);
	PE_SetParentPartsNumber(child, parent);
	panel(child);
	PE_UpdateComponent(0);
	SDL_Color *pixels = render(parts_try_get(child));
	assert(pixel(pixels, 34, 46).r == 20 && pixel(pixels, 34, 53).r == 200);
	free(pixels);
	invoke(REVERSE, parent, true, 0);
	assert(query(IS_REVERSE, parent, 0) && PE_GetPartsMagY(parent) == 2);
	PE_UpdateComponent(0);
	mat4 m;
	parts_world_transform(parts_try_get(child), m);
	assert(m[3][0] == 34 && m[3][1] == 34 && m[1][1] == -2);
	pixels = render(parts_try_get(child));
	assert(pixel(pixels, 34, 26).r == 200 && pixel(pixels, 34, 33).r == 20);
	assert(PE_IsCursorIn(child, 34, 27, 1) && !PE_IsCursorIn(child, 34, 50, 1));
	free(pixels);
	invoke(REVERSE, child, true, 0);
	PE_UpdateComponent(0);
	parts_world_transform(parts_try_get(child), m);
	assert(m[3][1] == 34 && m[1][1] == 2);
	pixels = render(parts_try_get(child));
	assert(pixel(pixels, 34, 34).r == 20 && pixel(pixels, 34, 41).r == 200);
	assert(PE_IsCursorIn(child, 34, 40, 1) && !PE_IsCursorIn(child, 34, 27, 1));
	free(pixels);
	PE_SetPartsMagY(child, -1);
	PE_UpdateComponent(0);
	assert(PE_GetPartsMagY(child) == -1 && query(IS_REVERSE, child, 0));
	parts_world_transform(parts_try_get(child), m);
	assert(m[1][1] == -2);
	PE_SetPartsMagY(child, 1);
	invoke(REVERSE, child, false, 0);
	PE_UpdateComponent(0);
	pixels = render(parts_try_get(child));
	struct page *saved = NULL, *back = NULL;
	assert(PE_Save(&saved) && PE_SaveBackScene(&back));
	invoke(REVERSE, parent, false, 0);
	PE_SetPos(parent, 3, 4);
	assert(PE_LoadBackScene(&back));
	struct parts *back_child = parts_back_scene_get(child);
	assert(back_child && back_child->parent == parts_back_scene_get(parent));
	assert(component_reversed(parts_back_scene_get(parent)) && !component_reversed(parts_try_get(parent)));
	expect_same(back_child, pixels);
	PE_ClearBackScene();
	assert(PE_Load(&saved));
	PE_UpdateComponent(0);
	assert(query(IS_REVERSE, parent, 0) && !query(IS_REVERSE, child, 0));
	assert(PE_GetPartsMagY(parent) == 2 && PE_IsCursorIn(child, 34, 27, 1));
	expect_same(parts_try_get(child), pixels);
	free(pixels); free_page(saved); free_page(back);
	// v14 records have the same prefix and no new reverse field at their tail.
	struct iarray_writer w;
	iarray_init_writer(&w, "R14");
	save_parts(&w, parts_try_get(child));
	struct page *v14 = iarray_to_page(&w);
	v14->nr_vars -= (CURRENT_SAVE_VERSION >= 19 ? 3 : CURRENT_SAVE_VERSION >= 18 ? 2 : 1) + (CURRENT_SAVE_VERSION >= 22) + (CURRENT_SAVE_VERSION >= 24) + 2 * (CURRENT_SAVE_VERSION >= 26);
	PE_ReleaseParts(child);
	struct iarray_reader r;
	assert(iarray_init_reader(&r, v14, "R14"));
	struct parts *legacy = load_parts(&r, 14);
	assert(!r.error && iarray_end(&r) && !component_reversed(legacy));
	free_page(v14); iarray_free_writer(&w);
	invoke(REVERSE, -123, true, 0);
	assert(!query(IS_REVERSE, -123, 0) && !parts_try_get(-123));
	PE_ReleaseParts(child); PE_ReleaseParts(parent);
	puts("PASS: component ReverseTB preserves scale, parent/child pixels, mirrored hit coordinates, v15 Save/Load, BackScene and v14 defaults");
}

static void check_component_lr(void)
{
	const int parent=8200, child=8201;
	PE_SetPos(parent,30,20); PE_SetPartsMagX(parent,2);
	PE_SetPos(child,3,4); PE_SetParentPartsNumber(child,parent);
	PE_AddCreateToPartsConstructionProcess(child,4,2,1);
	for(int x=0;x<4;x++) PE_AddFillWithAlphaToPartsConstructionProcess(child,x,0,1,2,40+x*40,0,0,255,1);
	assert(PE_BuildPartsConstructionProcess(child,1));
	PE_UpdateComponent(0);
	invoke(REVERSE_LR,parent,true,0); PE_UpdateComponent(0);
	assert(query(IS_REVERSE_LR,parent,0) && PE_GetPartsMagX(parent)==2);
	mat4 m; parts_world_transform(parts_try_get(child),m);
	assert(m[3][0]==24 && m[3][1]==24 && m[0][0]==-2);
	SDL_Color *image=render(parts_try_get(child));
	assert(pixel(image,16,24).r==160 && pixel(image,23,24).r==40);
	assert(PE_IsCursorIn(child,21,24,1) && !PE_IsCursorIn(child,37,24,1));
	free(image);
	invoke(REVERSE_LR,child,true,0); PE_UpdateComponent(0);
	parts_world_transform(parts_try_get(child),m); assert(m[0][0]==2);
	image=render(parts_try_get(child));
	assert(pixel(image,24,24).r==40 && pixel(image,31,24).r==160);
	assert(PE_IsCursorIn(child,25,24,1) && !PE_IsCursorIn(child,21,24,1));
	free(image);
	PE_SetPartsMagX(child,-1); PE_UpdateComponent(0);
	assert(PE_GetPartsMagX(child)==-1 && query(IS_REVERSE_LR,child,0));
	parts_world_transform(parts_try_get(child),m); assert(m[0][0]==-2);
	PE_SetPartsMagX(child,1); invoke(REVERSE_LR,child,false,0); PE_UpdateComponent(0);
	image=render(parts_try_get(child));
	struct page *saved=NULL,*back=NULL;
	assert(PE_Save(&saved) && PE_SaveBackScene(&back));
	invoke(REVERSE_LR,parent,false,0); PE_SetPos(parent,3,4);
	assert(PE_LoadBackScene(&back)); expect_same(parts_back_scene_get(child),image);
	assert(!query(IS_REVERSE_LR,parent,0)); PE_ClearBackScene();
	assert(PE_Load(&saved)); PE_UpdateComponent(0);
	assert(query(IS_REVERSE_LR,parent,0) && !query(IS_REVERSE_LR,child,0));
	expect_same(parts_try_get(child),image);
	free(image); free_page(saved); free_page(back);
	for(int version=15;version<=17;version++) {
		invoke(REVERSE,child,true,0);
		struct iarray_writer w; iarray_init_writer(&w,"LR0");
		save_parts(&w,parts_try_get(child));
		struct page *legacy=iarray_to_page(&w);legacy->nr_vars -= (CURRENT_SAVE_VERSION >= 19 ? 2 : 1) + (CURRENT_SAVE_VERSION >= 22) + (CURRENT_SAVE_VERSION >= 24) + 2 * (CURRENT_SAVE_VERSION >= 26);
		PE_ReleaseParts(child);
		struct iarray_reader r;assert(iarray_init_reader(&r,legacy,"LR0"));
		load_parts(&r,version);assert(!r.error && iarray_end(&r));
		assert(!query(IS_REVERSE_LR,child,0));
		assert(query(IS_REVERSE,child,0));
		free_page(legacy);iarray_free_writer(&w);
	}
	invoke(REVERSE_LR,-123,true,0);assert(!query(IS_REVERSE_LR,-123,0) && !parts_try_get(-123));
	PE_ReleaseParts(child);PE_ReleaseParts(parent);
	puts("PASS: registered ReverseLR preserves independent scale, parent/child pixels and hit coordinates, native Save/BackScene and v15-v17 defaults");
}

static void check_gauge(void)
{
	int no = PE_GetFreeNumber();
	PE_SetPos(no, 5, 5);
	invoke(GAUGE, no, true, 1); // assignment before loading a CG still persists
	assert(query(IS_GAUGE, no, 1));
	struct parts *p = parts_try_get(no);
	struct parts_gauge *g = parts_get_hgauge(p, 0);
	SDL_Color pixels[8 * 2];
	for (int i = 0; i < 16; i++) pixels[i] = (SDL_Color){60,90,120,255};
	struct cg cg = { .metrics = { .w = 8, .h = 2 }, .pixels = (uint8_t *)pixels };
	_parts_set_gauge_cg(p, g, &cg);
	gauge_rate(no,25.0f,100.0f,1);
	assert(gauge_value(NUMERATOR,no,1)==25 && gauge_value(DENOMINATOR,no,1)==100);
	SDL_Color *actual = gfx_get_pixels(&g->common.texture);
	for (int i = 0; i < 8; i++) assert(actual[i].a == (i >= 6 ? 255 : 0));
	free(actual);
	invoke(GAUGE, no, false, 1);
	assert(!query(IS_GAUGE, no, 1));
	actual = gfx_get_pixels(&g->common.texture);
	for (int i = 0; i < 8; i++) assert(actual[i].a == (i < 2 ? 255 : 0));
	free(actual);
	invoke(GAUGE, no, true, 1);
	assert(g->rate == 0.25f);
	assert(gauge_value(NUMERATOR,no,1)==25 && gauge_value(DENOMINATOR,no,1)==100);
	struct iarray_writer w;
	iarray_init_writer(&w, "GAU");
	save_parts_gauge(&w, g);
	struct page *image = iarray_to_page(&w);
	struct iarray_reader r;
	assert(iarray_init_reader(&r, image, "GAU"));
	g->reverse = false;
	load_parts_gauge(&r, p, g, false, CURRENT_SAVE_VERSION);
	assert(!r.error && iarray_end(&r) && query(IS_GAUGE, no, 1));
	actual = gfx_get_pixels(&g->common.texture);
	for (int i = 0; i < 8; i++) assert(actual[i].a == (i >= 6 ? 255 : 0));
	free(actual);
	assert(gauge_value(NUMERATOR,no,1)==25 && gauge_value(DENOMINATOR,no,1)==100);
	// The AIN property setters pass the other getter to SetRate.
	gauge_rate(no,gauge_value(NUMERATOR,no,1),200,1);
	gauge_rate(no,100,gauge_value(DENOMINATOR,no,1),1);
	assert(g->rate==0.5f && gauge_value(NUMERATOR,no,1)==100 && gauge_value(DENOMINATOR,no,1)==200);
	parts_hgauge_set_rate(p,g,0.375f);
	assert(gauge_value(NUMERATOR,no,1)==75 && gauge_value(DENOMINATOR,no,1)==200);
	gauge_rate(no,300,200,1);
	assert(g->rate==1 && gauge_value(NUMERATOR,no,1)==300);
	invoke(GAUGE,no,false,1);
	assert(gauge_value(NUMERATOR,no,1)==300 && gauge_value(DENOMINATOR,no,1)==200);
	struct page *saved=NULL;
	assert(PE_Save(&saved));
	gauge_rate(no,1,1,1);
	assert(PE_Load(&saved));p=parts_try_get(no);g=parts_get_hgauge(p,0);
	assert(gauge_value(NUMERATOR,no,1)==300 && gauge_value(DENOMINATOR,no,1)==200);
	free_page(saved);
	struct page *back=NULL;
	assert(PE_SaveBackScene(&back) && PE_LoadBackScene(&back));
	parts_context_enter(back_scene);
	assert(gauge_value(NUMERATOR,no,1)==300 && gauge_value(DENOMINATOR,no,1)==200);
	parts_context_leave(back_scene);
	PE_ClearBackScene();free_page(back);
	// Old gauge records only carry a fraction: use its lossless ratio/1 form.
	image->nr_vars=7;
	for(int version=15;version<=17;version++) {
		assert(iarray_init_reader(&r,image,"GAU"));
		load_parts_gauge(&r,p,g,false,version);
		assert(!r.error && iarray_end(&r));
		assert(gauge_value(NUMERATOR,no,1)==0.25f && gauge_value(DENOMINATOR,no,1)==1);
	}
	invoke(GAUGE,no,true,1);
	invoke(GAUGE, no, false, 0); invoke(GAUGE, no, false, PARTS_NR_STATES + 1); invoke(GAUGE, -123, true, 1);
	assert(query(IS_GAUGE, no, 1) && !query(IS_GAUGE, no, 0) && !query(IS_GAUGE, no, PARTS_NR_STATES + 1));
	assert(p->sprites[1].type == PARTS_SPRITE_NONE && !parts_try_get(-123));
	assert(gauge_value(NUMERATOR,-123,1)==0 && gauge_value(DENOMINATOR,no,0)==0);
	free_page(image); iarray_free_writer(&w);
	PE_ReleaseParts(no);
	puts("PASS: registered HGauge getters preserve exact numerator/denominator through property setters, normalized motion, reverse, v18 Save/Load and legacy ratio records");
}

static int cg_deform(int no, int state)
{
	stack_push(no); stack_push(state); hll_call(0, CG_DEFORM, 0, -1);
	int value = stack_pop().i; assert(!stack_ptr); return value;
}

static void check_cg_deform(void)
{
	const int no = 8250;
	SDL_Color source[] = {{20,0,0,255},{70,0,0,255},{130,0,0,255},{200,0,0,255}};
	for (int deform = 0; deform <= 2; deform++) {
		assert(PE_SetPartsCG(no, NULL, deform, 1));
		PE_SetPos(no, 12, 12); PE_SetPartsOriginPosMode(no, PARTS_ALIGN_TOP_LEFT);
		struct parts *p = parts_try_get(no); struct parts_common *c = &p->sprites[0].common;
		c->w = c->h = 2; gfx_init_texture_with_pixels(&c->texture, 2, 2, source);
		PE_UpdateComponent(0);
		assert(cg_deform(no, 1) == deform);
		SDL_Color *image = render(p);
		int top_left = deform == 1 ? 1 : deform == 2 ? 2 : 0;
		assert(pixel(image,12,12).r == source[top_left].r); free(image);
		struct page *saved = NULL, *back = NULL;
		assert(PE_Save(&saved) && PE_SaveBackScene(&back));
		assert(PE_SetPartsCG(no,NULL,0,1));
		assert(PE_Load(&saved) && cg_deform(no,1) == deform);
		assert(PE_LoadBackScene(&back));
		parts_context_enter(back_scene); assert(cg_deform(no,1) == deform); parts_context_leave(back_scene);
		PE_ClearBackScene(); free_page(saved); free_page(back); PE_ReleaseParts(no);
	}
	assert(cg_deform(-123,1) == 0 && !parts_try_get(-123));
	assert(PE_SetPartsCG(no,NULL,2,1));
	assert(cg_deform(no,0) == 0 && cg_deform(no,PARTS_NR_STATES+1) == 0 && cg_deform(no,1) == 2);
	PE_ReleaseParts(no);
	puts("PASS: CG deform HLL matches normal/horizontal/vertical rendered pixels and persisted Save/BackScene state; missing/invalid reads do not create parts");
}

int main(void)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	SDL_SetMainReady();
	config.game_name = "Reverse and Math regression";
	config.game_dir = ".";
	config.view_width = 96; config.view_height = 64;
	struct ain_hll_argument flag[] = { { .type = { .data = AIN_INT } }, { .type = { .data = AIN_BOOL } }, { .type = { .data = AIN_INT } } };
	struct ain_hll_argument ints[] = { { .type = { .data = AIN_INT } }, { .type = { .data = AIN_INT } } };
	struct ain_hll_argument rate_args[] = { { .type={.data=AIN_INT} }, { .type={.data=AIN_FLOAT} }, { .type={.data=AIN_FLOAT} }, { .type={.data=AIN_INT} } };
	struct ain_hll_function functions[] = {
		{ .name = "SetComponentReverseTB", .nr_arguments = 2, .arguments = flag },
		{ .name = "GetComponentReverseTB", .nr_arguments = 1, .arguments = ints, .return_type = { .data = AIN_BOOL } },
		{ .name = "Parts_SetHGaugeReverse", .nr_arguments = 3, .arguments = flag },
		{ .name = "Parts_IsHGaugeReverse", .nr_arguments = 2, .arguments = ints, .return_type = { .data = AIN_BOOL } },
		{ .name = "SetComponentReverseLR", .nr_arguments = 2, .arguments = flag },
		{ .name = "GetComponentReverseLR", .nr_arguments = 1, .arguments = ints, .return_type = { .data = AIN_BOOL } },
		{ .name = "Parts_GetHGaugeNumerator", .nr_arguments = 2, .arguments = ints, .return_type = { .data = AIN_FLOAT } },
		{ .name = "Parts_GetHGaugeDenominator", .nr_arguments = 2, .arguments = ints, .return_type = { .data = AIN_FLOAT } },
		{ .name = "Parts_SetHGaugeRate", .nr_arguments = 4, .arguments = rate_args, .return_type = { .data = AIN_BOOL } },
		{ .name = "Parts_GetPartsCGDeform", .nr_arguments = 2, .arguments = ints, .return_type = { .data = AIN_INT } },
	};
	struct ain_hll_function random = { .name = "MTRandFInclude1", .return_type = { .data = AIN_FLOAT } };
	struct ain_library libs[] = {
		{ .name = "PartsEngine", .nr_functions = 10, .functions = functions },
		{ .name = "Math", .nr_functions = 1, .functions = &random },
	};
	struct ain program = { .version = 14, .minor_version = 1, .nr_libraries = 2, .libraries = libs };
	ain = &program;
	ain_index_functions(ain);
	gfx_init(); SDL_HideWindow(sdl.window);
	while (glGetError() != GL_NO_ERROR) {}
	heap_init(); stack = calloc(256, sizeof(*stack)); assert(stack);
	PE_enable_multi_controller();
	init_libraries();
	fprintf(stdout, "Registered exports: ReverseTB=%d IsReverseTB=%d GaugeSet=%d GaugeGet=%d MTRandFInclude1=%d\n",
		library_function_exists(0,0),library_function_exists(0,1),library_function_exists(0,2),library_function_exists(0,3),library_function_exists(1,0));
	for (int i = 0; i < 10; i++)
		fprintf(stdout,"EXPORT %s=%d\n",functions[i].name,library_function_exists(0,i));
	for (int i = 0; i < 10; i++)
		assert(library_function_exists(0, i));
	assert(library_function_exists(1, 0));
	check_random(); check_component(); check_component_lr(); check_gauge(); check_cg_deform();
	PE_ReleaseAllParts();
	assert(glGetError() == GL_NO_ERROR);
	puts("PASS: all production HLL adapters complete with a balanced VM stack and no GL errors");
	return 0;
}
