/* Run from xsystem4/ with the engine's native objects and shader directory. */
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

/* Exercise the production HLL adapter and serialized operation format. */
#include "../src/parts/parts.c"
#include "../src/parts/activity.c"
#include "../src/hll/PartsEngine.c"
#include "../src/parts/save.c"

static void check_outlined_text_order(void)
{
	int no = PE_GetFreeNumber();
	struct parts *p = parts_get(no);
	struct parts_text *text = parts_get_text(p, PARTS_STATE_DEFAULT);
	text->ts = (struct text_style){ .face = 0, .size = 40, .weight = 400,
		.color = {255, 192, 32, 255}, .edge_color = {0, 0, 0, 255},
		.scale_x = 1, .space_scale_x = 1, .font_spacing = -7 };
	text_style_set_edge_width(&text->ts, 5);
	struct string *label = make_string("POINTS", 6);
	PE_SetText(no, label, 1);
	free_string(label);
	PE_SetPos(no, 20, 20);
	PE_Update(0, false);
	Texture reference = {0}, rendered = {0};
	gfx_init_texture_rgba(&reference, config.view_width, config.view_height, (SDL_Color){0,0,0,0});
	gfx_init_texture_rgba(&rendered, config.view_width, config.view_height, (SDL_Color){0,0,0,0});
	gfx_render_textf(&reference, 20, 20, "POINTS", &text->ts, false);
	GLuint fbo = gfx_set_framebuffer(GL_DRAW_FRAMEBUFFER, &rendered, 0, 0, rendered.w, rendered.h);
	parts_sp_render(&p->sp);
	gfx_reset_framebuffer(GL_DRAW_FRAMEBUFFER, fbo);
	SDL_Color *expected = gfx_get_pixels(&reference), *actual = gfx_get_pixels(&rendered);
	int core = 0, lost = 0;
	for (int i = 0; i < rendered.w * rendered.h; i++) {
		if (expected[i].r < 240 || expected[i].g < 170 || expected[i].a < 240)
			continue;
		core++;
		if (actual[i].r < 220 || actual[i].g < 150)
			lost++;
	}
	fprintf(stdout, "Outlined POINTS negative spacing: %d solid core pixels, %d obscured by adjacent glyphs\n", core, lost);
	free(expected); free(actual);
	gfx_delete_texture(&reference); gfx_delete_texture(&rendered);
	PE_ReleaseParts(no);
	assert(core > 100 && lost == 0);
	puts("PASS: outlined Parts text retains every solid core pixel from whole-string reference at authored negative spacing");
}

static void check_numeral_raster_bounds(void)
{
	int no = PE_GetFreeNumber();
	struct parts *p = parts_get(no);
	struct parts_numeral *num = parts_get_numeral(p, PARTS_STATE_DEFAULT);
	num->render_font = true;
	num->space = -5;
	num->ts = (struct text_style){ .face = 0, .size = 17, .weight = 400,
		.color = {255,255,255,255}, .edge_color = {0,0,0,255}, .scale_x = 1, .space_scale_x = 1 };
	text_style_set_edge_width(&num->ts, 3);
	const int cases[] = {0, 280, 640, -640, 2147483647};
	for (size_t c = 0; c < sizeof(cases) / sizeof(*cases); c++) {
		assert(parts_numeral_set_number(p, num, cases[c]));
		Texture *actual_texture = &num->common.texture;
		Texture reference = {0};
		gfx_init_texture_rgba(&reference, 128, actual_texture->h, (SDL_Color){0,0,0,0});
		char number[16];
		snprintf(number, sizeof(number), "%d", cases[c]);
		gfx_render_textf(&reference, 3, 3, number, &num->ts, false);
		SDL_Color *expected = gfx_get_pixels(&reference), *actual = gfx_get_pixels(actual_texture);
		int core = 0, lost = 0;
		for (int y = 0; y < reference.h; y++)
			for (int x = 0; x < reference.w; x++) {
				SDL_Color pixel = expected[y * reference.w + x];
				if (pixel.r < 240 || pixel.a < 240)
					continue;
				core++;
				if (x >= actual_texture->w || actual[y * actual_texture->w + x].r < 220)
					lost++;
			}
		fprintf(stdout, "Numeral %s spacing -5: width=%d core=%d clipped=%d\n", number, actual_texture->w, core, lost);
		free(expected); free(actual); gfx_delete_texture(&reference);
		assert(core > 5 && lost == 0);
	}
	PE_ReleaseParts(no);
	puts("PASS: negative-spacing numerals retain the final digit's ink, including zero, negative and int32 limits");
}

static void check_text_style_getters(void)
{
	void (*font_get)(int,int*,int*,int*,int*,int*,float*,int*,int*,int*,float*,int) = NULL;
	int (*space_get)(int,int) = NULL;
	for (struct static_hll_function *f = lib_PartsEngine.functions; f->name; f++) {
		if (!strcmp(f->name, "GetPartsTextFontProperty")) font_get = f->fun;
		if (!strcmp(f->name, "Parts_GetTextCharSpace")) space_get = f->fun;
	}
	assert(font_get && space_get);
	int no = PE_GetFreeNumber();
	struct parts *p = parts_get(no);
	struct parts_text *text = parts_get_text(p, PARTS_STATE_DEFAULT);
	text->ts = (struct text_style){ .face=258, .size=22, .bold_width=0.3f,
		.color={12,34,56,255}, .edge_color={78,90,123,255}, .font_spacing=-3 };
	text_style_set_edge_width(&text->ts, 2.5f);
	int face=-1,size=-1,r=-1,g=-1,b=-1,er=-1,eg=-1,eb=-1;
	float bold=-1,edge=-1;
	font_get(no,&face,&size,&r,&g,&b,&bold,&er,&eg,&eb,&edge,1);
	assert(face==258 && size==22 && r==12 && g==34 && b==56 && bold==0.3f);
	assert(er==78 && eg==90 && eb==123 && edge==2.5f && space_get(no,1)==-3);
	font_get(no,&face,&size,&r,&g,&b,&bold,&er,&eg,&eb,&edge,0);
	font_get(-123,&face,&size,&r,&g,&b,&bold,&er,&eg,&eb,&edge,1);
	assert(face==258 && size==22 && space_get(-123,1)==0 && !parts_try_get(-123));
	assert(space_get(no,0)==0 && space_get(no,2)==0);
	assert(parts_try_get(no)->sprites[1].type==PARTS_SPRITE_NONE);
	PE_ReleaseParts(no);
	puts("PASS: registered font/spacing getters preserve authored values without creating parts or changing invalid states");
}

static void check_delegate_removal_lists(void)
{
	int layer = PE_AddController(-1);
	int legacy = PE_GetFreeNumber();
	PE_SetDelegateIndex(legacy, 71);
	int event = PE_GetFreeNumber();
	PE_SetDelegateIndex(event, 72);
	PE_SetEventID(event, 172, 9001);
	int none = PE_GetFreeNumber();
	PE_SetPos(none, 0, 0);
	struct page *removed = NULL;
	PE_RemoveController(&removed, layer);
	assert(removed && removed->nr_vars == 3);
	bool controller_ok = removed->values[0].i == 71 && removed->values[1].i == 172
		&& removed->values[2].i == -1;
	fprintf(stdout, "Controller removal delegates: %d %d %d (expected 71 172 -1)\n",
		removed->values[0].i, removed->values[1].i, removed->values[2].i);
	assert(!parts_try_get(legacy) && !parts_try_get(event) && !parts_try_get(none));
	free_page(removed);

	/* Build only the activity bookkeeping; release uses real live parts. */
	struct activity *a = calloc(1, sizeof(*a));
	assert(a);
	a->nr_parts = 4;
	a->parts = calloc(a->nr_parts, sizeof(*a->parts));
	assert(a->parts);
	for (int i = 0; i < a->nr_parts; i++) {
		a->parts[i].number = PE_GetFreeNumber();
		PE_SetPos(a->parts[i].number, 0, 0);
	}
	PE_SetDelegateIndex(a->parts[0].number, 81);
	PE_SetEventID(a->parts[1].number, 182, 9002);
	PE_SetDelegateIndex(a->parts[2].number, 83);
	PE_SetEventID(a->parts[2].number, 183, 9003);
	PE_ReleaseParts(a->parts[3].number);
	if (!activities)
		activities = ht_create(32);
	ht_put(activities, "delegate-removal-regression", NULL)->value = a;
	struct string *name = make_string("delegate-removal-regression", 27);
	removed = NULL;
	assert(PE_ReleaseActivity(name, &removed));
	assert(!PE_activity_is_loaded(name));
	assert(removed && removed->nr_vars == 4);
	bool activity_ok = removed->values[0].i == 81 && removed->values[1].i == 182
		&& removed->values[2].i == 183 && removed->values[3].i == -1;
	fprintf(stdout, "Activity removal delegates: %d %d %d %d (expected 81 182 183 -1)\n",
		removed->values[0].i, removed->values[1].i,
		removed->values[2].i, removed->values[3].i);
	free_page(removed);
	free_string(name);
	assert(controller_ok && activity_ok);
	puts("PASS: controller/activity removal returns effective event delegates, legacy fallback and missing-part sentinel");
}

struct animation_fixture {
	int fail_at;
	GLuint partial_texture;
};

static struct cg *animation_fixture_load(int no, void *data)
{
	struct animation_fixture *fixture = data;
	if (no == fixture->fail_at) {
		GLint texture;
		glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
		fixture->partial_texture = texture;
		return NULL;
	}
	struct cg *cg = calloc(1, sizeof(*cg));
	assert(cg);
	cg->metrics = (struct cg_metrics){ .w = 4, .h = 3, .bpp = 32,
		.has_pixel = true, .has_alpha = true, .pixel_pitch = 16, .alpha_pitch = 16 };
	cg->pixels = calloc(4 * 3, 4);
	assert(cg->pixels);
	return cg;
}

static void check_animation_replacement(void)
{
	int number = PE_GetFreeNumber();
	struct parts *part = parts_get(number);
	struct parts_animation *anim = parts_get_animation(part, PARTS_STATE_DEFAULT);
	struct animation_fixture fixture = { .fail_at = -1 };
	assert(_parts_animation_set_cg(part, anim, 10, 3, 50, animation_fixture_load, &fixture));
	for (int replacement = 0; replacement < 100; replacement++) {
		GLuint old[3];
		for (int i = 0; i < 3; i++) {
			old[i] = anim->frames[i].handle;
			assert(glIsTexture(old[i]));
		}
		assert(_parts_animation_set_cg(part, anim, 20, 3, 60, animation_fixture_load, &fixture));
		for (int i = 0; i < 3; i++) {
			assert(!glIsTexture(old[i]));
			assert(glIsTexture(anim->frames[i].handle));
		}
		assert(anim->common.texture.handle == anim->frames[0].handle);
	}
	Texture *retained_frames = anim->frames;
	GLuint retained[3];
	for (int i = 0; i < 3; i++)
		retained[i] = anim->frames[i].handle;
	anim->elapsed = 17;
	anim->current_frame = 1;
	anim->common.texture = anim->frames[1];
	fixture.fail_at = 101;
	assert(!_parts_animation_set_cg(part, anim, 100, 3, 70, animation_fixture_load, &fixture));
	assert(fixture.partial_texture && !glIsTexture(fixture.partial_texture));
	assert(anim->frames == retained_frames && anim->nr_frames == 3);
	assert(anim->start_no == 20 && anim->frame_time == 60);
	assert(anim->elapsed == 17 && anim->current_frame == 1);
	assert(anim->common.texture.handle == retained[1] && anim->common.w == 4 && anim->common.h == 3);
	for (int i = 0; i < 3; i++)
		assert(glIsTexture(retained[i]));
	PE_ReleaseParts(number);
	for (int i = 0; i < 3; i++)
		assert(!glIsTexture(retained[i]));
	puts("PASS: 100 animation replacements delete prior GL textures; failed partial loads preserve playback and release new textures");
}

static void check_pixel(Texture *t, int x, int y, int alpha)
{
	SDL_Color p = gfx_get_pixel(t, x, y);
	if (p.r != 60 || p.g != 90 || p.b != 120 || abs(p.a - alpha) > 1) {
		fprintf(stderr, "Pixel %d,%d: %d,%d,%d,%d expected RGB60,90,120 A%d\n",
				x, y, p.r, p.g, p.b, p.a, alpha);
		abort();
	}
}

static int gradient_alpha(int alpha, int first, int last, int pixel, int extent)
{
	return lroundf(alpha * (first + (last - first) * (pixel + 0.5f) / extent) / 255.f);
}

static void check_gl(const char *stage)
{
	GLenum error = glGetError();
	if (error != GL_NO_ERROR) {
		fprintf(stderr, "GL error 0x%X after %s\n", error, stage);
		abort();
	}
}

int main(void)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	struct ain program = { .version = 14, .minor_version = 1 };
	ain = &program;
	heap_init();
	config.game_name = "Alpha gradient regression";
	config.game_dir = ".";
	config.view_width = 320;
	config.view_height = 100;
	config.text_x_scale = 1;
	config.font_paths[0] = "C:/Windows/Fonts/arial.ttf";
	config.font_paths[1] = "C:/Windows/Fonts/arial.ttf";
	gfx_init();
	gfx_font_init();
	SDL_HideWindow(sdl.window);
	while (glGetError() != GL_NO_ERROR) {}

	Texture t = {0};
	SDL_Color pixels[8 * 6];
	for (int i = 0; i < 8 * 6; i++)
		pixels[i] = (SDL_Color){60,90,120,128};
	pixels[2 * 8 + 3].a = 0;
	gfx_init_texture_with_pixels(&t, 8, 6, pixels);
	check_gl("texture init");
	gfx_fill_amap(&t, 0, 0, 8, 6, 96);
	check_gl("fill shader with optimized-out UV attribute");
	check_pixel(&t, 2, 2, 96);
	gfx_update_texture_with_pixels(&t, pixels);
	gfx_mul_amap_gradation(&t, 0, 0, 8, 6, 255, 0, true);
	check_gl("horizontal gradient");
	for (int y = 0; y < 6; y++)
		for (int x = 0; x < 8; x++)
			check_pixel(&t, x, y, x == 3 && y == 2 ? 0 : gradient_alpha(128,255,0,x,8));
	pixels[2 * 8 + 3].a = 128;
	gfx_update_texture_with_pixels(&t, pixels);
	gfx_mul_amap_gradation(&t, 2, 1, 4, 3, 64,192,false);
	check_gl("vertical subregion gradient");
	for (int y = 0; y < 6; y++)
		for (int x = 0; x < 8; x++)
			check_pixel(&t, x, y, x >= 2 && x < 6 && y >= 1 && y < 4
					? gradient_alpha(128,64,192,y-1,3) : 128);
	gfx_fill_amap_gradation_ud(&t, 0, 0, 8, 6, 0,255);
	check_gl("legacy gradient");
	check_pixel(&t, 4, 2, gradient_alpha(255,0,255,2,6));
	gfx_delete_texture(&t);
	check_gl("direct gradient draws");
	puts("PASS: GL alpha multiplication in both axes preserves RGB, transparent texels and subregion bounds; legacy fill unchanged");

	PE_enable_multi_controller();
	PE_Init();
	check_gl("PartsEngine initialization");
	check_outlined_text_order();
	check_numeral_raster_bounds();
	check_text_style_getters();
	check_animation_replacement();
	check_gl("animation replacement lifecycle");
	check_delegate_removal_lists();
	int layer = PE_AddController(-1);
	int root = PE_GetFreeNumber();
	PE_SetPos(root, 0, 0);
	int child = PE_GetFreeNumber();
	PE_SetPos(child, 1, 2);
	PE_SetParentPartsNumber(child, root);
	assert(PE_GetParentPartsNumber(child) == root);
	assert(PE_GetParentPartsNumber(root) == layer);
	assert(PE_GetParentPartsNumber(layer) == 0);
	PE_SetPos(layer, 0, 0); /* Some activity roots materialize the virtual layer ID. */
	assert(PE_GetParentPartsNumber(layer) == 0);
	PE_SetPos(layer, 0, 0);
	assert(PE_GetParentPartsNumber(layer) == 0);
	PE_ReleaseParts(child);
	PE_ReleaseParts(root);
	puts("PASS: v14 child to activity root to virtual controller ancestry terminates at zero");
	int part = PE_GetFreeNumber();
	PE_AddCreateToPartsConstructionProcess(part, 8, 6, 1);
	assert(PE_BuildPartsConstructionProcess(part, 1));
	struct parts_construction_process *cp = &parts_try_get(part)->sprites[0].cproc;
	gfx_update_texture_with_pixels(&cp->common.texture, pixels);
	PE_ClearPartsConstructionProcess(part, 1);
	struct page *ints = alloc_page(ARRAY_PAGE, AIN_ARRAY_INT, 31);
	struct page *floats = alloc_page(ARRAY_PAGE, AIN_ARRAY_FLOAT, 2);
	struct page *strings = alloc_page(ARRAY_PAGE, AIN_ARRAY_STRING, 2);
	strings->values[0].i = heap_alloc_string(make_string("", 0));
	strings->values[1].i = heap_alloc_string(make_string("", 0));
	ints->values[0].i = 26;
	ints->values[6].i = 1; ints->values[7].i = 1;
	ints->values[10].i = 4; ints->values[11].i = 3;
	ints->values[15].i = 255; ints->values[19].i = 64;
	ints->values[30].i = 1; /* Full size overrides the region at build time. */
	PartsEngine_AddPartsConstructionProcess(part, &ints, &floats, &strings, NULL, 1);
	check_gl("HLL command enqueue");
	struct parts_cp_op *op = TAILQ_FIRST(&cp->ops);
	while (op && TAILQ_NEXT(op, entry))
		op = TAILQ_NEXT(op, entry);
	assert(op && op->type == PARTS_CP_MUL_AMAP_GRADATION);
	assert(op->gradation.first_a == 255 && op->gradation.last_a == 64);
	assert(op->gradation.horizontal && op->gradation.full_size);
	assert(PE_BuildPartsConstructionProcess(part, 1));
	check_pixel(&cp->common.texture, 7,5, gradient_alpha(128,255,64,7,8));
	check_gl("construction draw");

	struct iarray_writer writer;
	iarray_init_writer(&writer, "GRAD");
	save_parts_cp_op(&writer, op);
	struct page *image = iarray_to_page(&writer);
	struct iarray_reader reader;
	assert(iarray_init_reader(&reader, image, "GRAD"));
	struct parts_cp_op *restored = load_parts_cp_op(&reader, CURRENT_SAVE_VERSION);
	assert(restored->type == PARTS_CP_MUL_AMAP_GRADATION && !reader.error && iarray_end(&reader));
	assert(restored->gradation.x == 1 && restored->gradation.y == 1);
	assert(restored->gradation.w == 4 && restored->gradation.h == 3);
	assert(restored->gradation.first_a == 255 && restored->gradation.last_a == 64);
	assert(restored->gradation.horizontal && restored->gradation.full_size);
	gfx_update_texture_with_pixels(&cp->common.texture, pixels);
	PE_ClearPartsConstructionProcess(part, 1);
	parts_add_cp_op(cp, restored);
	assert(PE_BuildPartsConstructionProcess(part, 1));
	check_pixel(&cp->common.texture, 7,5, gradient_alpha(128,255,64,7,8));
	PE_ClearPartsConstructionProcess(part, 1);

	/* Command25 is the authored top/bottom axis, despite its Horizon name. */
	ints->values[0].i = 25;
	ints->values[15].i = 64; ints->values[19].i = 192;
	ints->values[30].i = 0;
	gfx_update_texture_with_pixels(&cp->common.texture, pixels);
	PartsEngine_AddPartsConstructionProcess(part, &ints, &floats, &strings, NULL, 1);
	assert(PE_BuildPartsConstructionProcess(part, 1));
	check_pixel(&cp->common.texture, 7,5,128);
	check_pixel(&cp->common.texture, 2,2, gradient_alpha(128,64,192,1,3));
	PE_ClearPartsConstructionProcess(part, 1);

	/* Older PartsFunc/30-slot inputs have no A2 field and retain their layout. */
	ints->nr_vars = 30;
	ints->values[0].i = 26; ints->values[15].i = 255;
	ints->values[19].i = 37; ints->values[29].i = 1;
	PartsEngine_AddPartsConstructionProcess(part, &ints, &floats, &strings, NULL, 1);
	op = TAILQ_FIRST(&cp->ops);
	assert(op->gradation.last_a == 0 && op->gradation.full_size);
	PE_ClearPartsConstructionProcess(part, 1);
	ints->nr_vars = 31;

	/* Appending a new op must leave old operation records unchanged. */
	struct parts_cp_op old = { .type = PARTS_CP_CREATE, .create = {8,6} };
	struct iarray_writer legacy;
	iarray_init_writer(&legacy, "GRAD");
	save_parts_cp_op(&legacy, &old);
	struct page *old_image = iarray_to_page(&legacy);
	assert(iarray_init_reader(&reader, old_image, "GRAD"));
	struct parts_cp_op *old_copy = load_parts_cp_op(&reader, CURRENT_SAVE_VERSION);
	assert(old_copy->type == PARTS_CP_CREATE && old_copy->create.w == 8 && old_copy->create.h == 6);
	assert(iarray_end(&reader) && !reader.error);
	parts_cp_op_free(old_copy);
	delete_page_vars(old_image); free_page(old_image); iarray_free_writer(&legacy);
	delete_page_vars(image); free_page(image); iarray_free_writer(&writer);
	PE_ReleaseParts(part);
	delete_page_vars(strings); free_page(strings); free_page(floats); free_page(ints);
	check_gl("save/load and release");
	puts("PASS: extended HLL A2 capture, raw25/26 axes, full-size rendering, serialized replay and legacy operation/input compatibility");
	int restored_no = PE_GetFreeNumber();
	PE_SetPos(restored_no, 4, 5);
	PE_SetDelegateIndex(restored_no, 73);
	PE_SetEventID(restored_no, 173, 9004);
	PE_SetEnableInputProcess(restored_no, false);
	struct page *saved_parts = NULL;
	assert(PE_Save(&saved_parts));
	assert(PE_Load(&saved_parts));
	struct parts *reloaded = parts_try_get(restored_no);
	assert(reloaded);
	fprintf(stdout, "Reloaded event delegate=%d unique=%d input=%d\n", PE_GetDelegateIndex(restored_no), reloaded->unique_id, PE_IsEnableInputProcess(restored_no));
	parts_msg_push(reloaded, PARTS_MSG_MOUSE_CLICK, "");
	assert(PE_GetMessageDelegateIndex()==173 && PE_GetMessageUniqueID()==9004);
	assert(!PE_IsEnableInputProcess(restored_no));
	PE_PopMessage();
	struct iarray_writer old_parts;
	iarray_init_writer(&old_parts, "OLD");
	save_parts(&old_parts, reloaded);
	struct page *v11 = iarray_to_page(&old_parts);
	v11->nr_vars -= 7 + (CURRENT_SAVE_VERSION >= 22) + (CURRENT_SAVE_VERSION >= 24) + 2 * (CURRENT_SAVE_VERSION >= 26);
	PE_ReleaseParts(restored_no);
	assert(iarray_init_reader(&reader, v11, "OLD"));
	load_parts(&reader, 11);
	assert(!reader.error && reader.pos == reader.size);
	assert(PE_GetDelegateIndex(restored_no)==73 && parts_try_get(restored_no)->unique_id==0);
	assert(PE_IsEnableInputProcess(restored_no));
	PE_ReleaseParts(restored_no);
	free_page(v11); iarray_free_writer(&old_parts);
	free_page(saved_parts);
	puts("PASS: full Parts Save/Load preserves v14 callback identity/input state and reads legacy v11 records");
	return 0;
}
