#define SDL_MAIN_HANDLED
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "system4/ain.h"
#include "system4/string.h"
#include "vm.h"
#include "vm/heap.h"
#include "xsystem4.h"
#include "gfx/private.h"
#include "parts/parts_internal.h"
#ifndef CONFIG_CONSTRUCTION_SOURCE
#define CONFIG_CONSTRUCTION_SOURCE "../src/parts/construction.c"
#endif
#include CONFIG_CONSTRUCTION_SOURCE
#include "../src/hll/PartsEngine.c"
#ifndef CONFIG_ACTIVITY_SOURCE
#define CONFIG_ACTIVITY_SOURCE "../src/parts/activity.c"
#endif
#include CONFIG_ACTIVITY_SOURCE
#ifdef CONFIG_BASELINE_WITHOUT_LAYOUT
static void pactex_layout_config_sound(struct activity *a, const char *path)
{
	(void)a; (void)path;
}
#endif
#ifndef CONFIG_SAVE_SOURCE
#define CONFIG_SAVE_SOURCE "../src/parts/save.c"
#endif
#include CONFIG_SAVE_SOURCE

static Texture *texture(int no)
{
	return &parts_try_get(no)->sprites[0].common.texture;
}

static bool whole_surface(void)
{
	bool ok = true;
	for (int command = 3; command <= 5; command++) {
		int no = 78000 + command;
		struct parts_cp_command c = {.type = PARTS_CP_CMD_CREATE, .dw = 13, .dh = 9};
		PE_add_construct_process(no, 1, &c);
		c = (struct parts_cp_command){.type = PARTS_CP_CMD_FILL_WITH_ALPHA,
			.full_size = true, .r = 80, .g = 120, .b = 160, .a = 255};
		PE_add_construct_process(no, 1, &c);
		c = (struct parts_cp_command){.type = command, .full_size = true,
			.dx = 99, .dy = 99, .r = 20, .g = 40, .b = 60, .a = 51};
		PE_add_construct_process(no, 1, &c);
		assert(PE_BuildPartsConstructionProcess(no, 1));
		SDL_Color *pixels = gfx_get_pixels(texture(no));
		SDL_Color want = command == 3 ? (SDL_Color){20,40,60,255}
			: command == 4 ? (SDL_Color){68,104,140,255} : (SDL_Color){80,120,160,51};
		int failures = 0;
		for (int i = 0; i < 13*9; i++) {
			uint8_t *actual = (uint8_t *)&pixels[i], *expected = (uint8_t *)&want;
			for (int j = 0; j < 4; j++) failures += abs(actual[j]-expected[j]) > 1;
		}
		printf("Full-surface raw%d after deferred creation: wrong channels %d/468\n", command, failures);
		ok &= failures == 0; free(pixels);
		PE_ReleaseParts(no);
	}
	return ok;
}

static bool original_config(void)
{
	const char name[] = "Scene/90_System/Config/\xc9\xe8\xb6\xa8\xa3\xaf\xa3\xb0\xa3\xb4\xa3\xaf\xc9\xf9\xd2\xf4\xd2\xb3";
	struct archive_data *data = activity_load_asset(name); assert(data);
	struct activity *a = activity_read_bytes(data->data, data->size);
	archive_free_data(data); assert(a);
	int background = activity_part_number(a, "SYS_\xb1\xb3\xbe\xb0\xd3\xef\xd2\xf4\xbb\xac\xbf\xe9");
	int male_label = activity_part_number(a, "\xc4\xd0\xd0\xd4\xa5\xe9\xa5\xd9\xa5\xeb");
	assert(background > 0 && male_label > 0);
	struct parts *bg = parts_try_get(background), *label = parts_try_get(male_label);
	assert(bg->local.pos.y == 358 && label->local.pos.x == 657);
	pactex_layout_config_sound(a, "another-resource");
	assert(bg->local.pos.y == 358);
	PE_SetPos(background, 601, 359);
	pactex_layout_config_sound(a, name);
	assert(bg->local.pos.y == 359); // Custom layouts must not be rewritten.
	PE_SetPos(background, 601, 358);
	pactex_layout_config_sound(a, name);
	bool layout = bg->local.pos.y == 376;
	struct parts_common *label_image = &label->sprites[0].common;
	int label_right = label->local.pos.x + label_image->origin_offset.x + label_image->w;
	printf("Sound Config exact-default layout: background slider y=%d expected376; male label right=%d expected658\n",
		bg->local.pos.y, label_right);
	layout &= label_right == 658;
	// Each full background row ends before the next smaller subgroup row.
	const char *rows[] = {"SYS_\xc5\xae\xd0\xd4\xb0\xb4\xc5\xa5", "SYS_\xc4\xd0\xd0\xd4\xb0\xb4\xc5\xa5", "SYS_\xc4\xd0\xd0\xd4\xc6\xe4\xcb\xfb\xb0\xb4\xc5\xa5"};
	int previous_bottom = bg->local.pos.y + 32;
	for (int i = 0; i < 3; i++) {
		struct parts *button = parts_try_get(activity_part_number(a, rows[i])); assert(button);
		printf("Subgroup row%d top=%d h=%d previous_bottom=%d\n", i, button->local.pos.y, button->sprites[0].common.h, previous_bottom);
		layout &= button->local.pos.y >= previous_bottom;
		previous_bottom = button->local.pos.y + button->sprites[0].common.h;
	}
	layout &= previous_bottom <= 570;
	int no = activity_part_number(a, "Common"); assert(no > 0);
	struct parts_construction_process *cp = &parts_try_get(no)->sprites[0].cproc;
	struct parts_cp_op *first = TAILQ_FIRST(&cp->ops); assert(first && first->type == PARTS_CP_CG);
	int blur_count = 0;
	struct parts_cp_op *op;
	TAILQ_FOREACH(op, &cp->ops, entry) {
		if (op->type == PARTS_CP_BLUR_FILTER) {
			assert(op->blur.radius == 10 && op->blur.full_size);
			assert(op->blur.horizontal == (blur_count == 0));
			blur_count++;
		}
	}
	struct cg *cg = asset_cg_load_by_name(first->cg.name->text, NULL); assert(cg);
	Texture original = {0}; gfx_init_texture_with_cg(&original, cg); cg_free(cg);
	SDL_Color *source = gfx_get_pixels(&original), *actual = gfx_get_pixels(texture(no));
	long long input = 0, output = 0; int count = texture(no)->w * texture(no)->h;
	assert(original.w == texture(no)->w && original.h == texture(no)->h);
	for (int i = 0; i < count; i++) {
		input += source[i].r + source[i].g + source[i].b;
		output += actual[i].r + actual[i].g + actual[i].b;
	}
	printf("Untouched sound Config Common background: RGB sum %lld/%lld = %.3f; authored black alpha180\n",
		output, input, (double)output / input);
	bool ok = layout && blur_count == 2 && input > 0 && output < input * 0.32 && output > input * 0.24;
	struct page *save = NULL; assert(PE_Save(&save) && PE_Load(&save));
	SDL_Color *loaded = gfx_get_pixels(texture(no));
	assert(!memcmp(actual, loaded, count*4));
	free(loaded); free(source); free(actual); free_page(save); gfx_delete_texture(&original);
	for (int i = 0; i < a->nr_parts; i++) if (parts_try_get(a->parts[i].number)) parts_release(a->parts[i].number);
	activity_free(a);
	return ok;
}

static bool blur_pattern(void)
{
	bool ok = true;
	for (int vertical = 0; vertical <= 1; vertical++) {
		int no = 78100 + vertical;
		struct parts_construction_process *cp = get_cproc(no, 0);
		SDL_Color pattern[9*7];
		for (int y = 0; y < 7; y++) for (int x = 0; x < 9; x++) {
			int value = (vertical ? y == 3 : x == 4) ? 255 : 0;
			pattern[y*9+x] = (SDL_Color){value, value, value, 73};
		}
		gfx_init_texture_with_pixels(&cp->common.texture, 9, 7, pattern);
		parts_set_dims(parts_try_get(no), &cp->common, 9, 7);
		struct parts_cp_command command = {.type = vertical ? PARTS_CP_CMD_VBLUR_FILTER : PARTS_CP_CMD_HBLUR_FILTER,
			.dx = 2, .dy = 1, .dw = 5, .dh = 5, .blur = 1};
		PE_add_construct_process(no, 1, &command);
		assert(PE_BuildPartsConstructionProcess(no, 1));
		SDL_Color *pixels = gfx_get_pixels(texture(no));
		int wrong = 0;
		for (int y = 0; y < 7; y++) for (int x = 0; x < 9; x++) {
			int expected = pattern[y*9+x].r;
			if (x >= 2 && x < 7 && y >= 1 && y < 6)
				expected = (vertical ? y >= 2 && y <= 4 : x >= 3 && x <= 5) ? 85 : 0;
			SDL_Color c = pixels[y*9+x];
			wrong += abs(c.r-expected) > 1 || abs(c.g-expected) > 1 || abs(c.b-expected) > 1 || c.a != 73;
		}
		free(pixels); PE_ReleaseParts(no);
		printf("GL raw%d: three-tap RGB average, untouched exterior and exact alpha; wrong pixels %d\n", vertical ? 28 : 27, wrong);
		ok &= wrong == 0;
	}
	return ok;
}

int main(void)
{
	setvbuf(stdout,NULL,_IONBF,0); SDL_SetMainReady();
	config.game_name = "Config full-surface construction regression";
	config.game_dir = "../GameData_iPad"; config.ain_filename = "dohnadohna.ain";
	config.view_width = 1280; config.view_height = 720; config.text_x_scale = 1;
	config.proportional_text = true; use_gbk = true;
	config.font_paths[0] = config.font_paths[1] = "C:/Windows/Fonts/msyh.ttc";
	asset_manager_init();
	struct ain_library lib = {.name = "Math"};
	struct ain program = {.version=14,.minor_version=1,.nr_libraries=1,.libraries=&lib};
	ain=&program; ain_index_functions(ain); heap_init(); stack=xcalloc(128,sizeof(*stack));
	gfx_init(); gfx_font_init(); SDL_HideWindow(sdl.window); PE_Init();
	bool blur = blur_pattern();
	bool fills = whole_surface(), original = original_config();
	PE_Reset(); assert(glGetError() == GL_NO_ERROR);
	assert(blur && fills && original);
	puts("PASS: raw full-surface fills and original Config background tint survive deferred creation and Save/Load");
	return 0;
}
