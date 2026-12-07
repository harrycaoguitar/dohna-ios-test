#define SDL_MAIN_HANDLED
#include <assert.h>
#include <stdio.h>
#include "system4/ain.h"
#include "system4/cg.h"
#include "system4/string.h"
#include "vm.h"
#include "vm/heap.h"
#include "xsystem4.h"
#include "gfx/private.h"
#include "parts/parts_internal.h"
#include "../src/parts/activity.c"
#include "../src/parts/save.c"

static struct ex_tree *find_part(struct ex_tree *node, const char *name)
{
	if (node->is_leaf) return NULL;
	if (node->nr_children >= 40 && node->name && !strcmp(node->name->text, name)) return node;
	for (unsigned i = 0; i < node->nr_children; i++) {
		struct ex_tree *found = find_part(&node->children[i], name); if (found) return found;
	}
	return NULL;
}

static struct ex_tree *style_of(struct ex_tree *node)
{
	for (unsigned i = 40; i < node->nr_children; i++) {
		struct ex_tree *c = &node->children[i];
		if (!c->is_leaf && (c->nr_children == 16 || c->nr_children == 22) && pactex_leaf_list(c, 1)) return c;
	}
	return NULL;
}

int main(void)
{
	setvbuf(stdout, NULL, _IONBF, 0); SDL_SetMainReady();
	config.game_name = "Original widget style parsing regression";
	config.game_dir = "../GameData_iPad"; config.ain_filename = "dohnadohna.ain";
	config.view_width = 1280; config.view_height = 720; config.text_x_scale = 1;
	config.proportional_text = true; config.font_paths[0] = config.font_paths[1] = "C:/Windows/Fonts/msyh.ttc";
	use_gbk = true; asset_manager_init(); struct ain program = {.version = 14}; ain = &program; heap_init();
	gfx_init(); gfx_font_init(); SDL_HideWindow(sdl.window); PE_Init();
	struct archive_data *data = activity_load_asset("Scene/10_Adv/System/SceneAdvButtonMenu"); assert(data);
	struct activity *a = activity_read_bytes(data->data, data->size); archive_free_data(data); assert(a && a->ex);
	bool ok = true;
	for (int n = 1; n <= 8; n++) {
		char name[32]; snprintf(name, sizeof(name), "Button%d", n);
		int no = activity_part_number(a, name); struct parts *p = parts_try_get(no); assert(p && p->type == PARTS_TYPE_BUTTON);
		struct ex_tree *style = style_of(find_part(a->ex->blocks[0].val.tree, name)); assert(style);
		struct string *cg = pactex_leaf_str(style, 2); assert(cg && cg->size);
		struct parts_button *b = p->widget.button;
		printf("Original %s: CG bytes authored=%u parsed=%u; font %.0f/17, spacing %.0f/-2, line %d/6; rendered %dx%d\n",
			name, cg->size, b->style.cg_name->size, b->style.font.size, b->style.font.font_spacing, b->style.line_space, p->sprites[0].common.w, p->sprites[0].common.h);
		ok &= !strcmp(cg->text, b->style.cg_name->text) && b->style.font.size == 17 && b->style.font.font_spacing == -2 && b->style.line_space == 6;
		struct string *normal = parts_widget_resource_name(cg, "", parts_widget_look_suffix_gbk(PARTS_STATE_DEFAULT));
		struct cg *image = asset_cg_load_by_name(normal->text, NULL); free_string(normal); assert(image);
		ok &= p->sprites[0].common.w == image->metrics.w && p->sprites[0].common.h == image->metrics.h;
		Texture expected = {0}; gfx_init_texture_with_cg(&expected, image); cg_free(image);
		SDL_Color *pixels = gfx_get_pixels(&p->sprites[0].common.texture), *reference = gfx_get_pixels(&expected);
		if (p->sprites[0].common.w == expected.w && p->sprites[0].common.h == expected.h)
			ok &= !memcmp(pixels, reference, expected.w * expected.h * 4);
		free(pixels); free(reference); gfx_delete_texture(&expected);
	}
	int check_no = activity_part_number(a, "Check1"); struct parts *check = parts_try_get(check_no); assert(check && check->type == PARTS_TYPE_CHECKBOX);
	struct parts_checkbox *cb = check->widget.checkbox;
	assert(cb->style.font.size == 12 && !cb->button_mode);
	PE_CheckBoxChecked(check_no, true);
	for (int state = 0; state < PARTS_NR_STATES; state++) {
		struct string *name = parts_widget_resource_name(cb->style.cg_name, "\xa3\xaf\xbc\xec\xb2\xe9", parts_widget_look_suffix_gbk(state));
		struct cg *image = asset_cg_load_by_name(name->text, NULL); free_string(name); assert(image);
		Texture expected = {0}; gfx_init_texture_with_cg(&expected, image); cg_free(image);
		struct parts_common *c = &check->sprites[state].common;
		SDL_Color *pixels = gfx_get_pixels(&c->texture), *reference = gfx_get_pixels(&expected);
		int different = 0;
		if (c->w == expected.w && c->h == expected.h)
			for (int i = 0; i < c->w * c->h; i++) different += memcmp(&pixels[i], &reference[i], 4) != 0;
		else different = -1;
		printf("Original checked checkbox state%d: raster differences%d\n", state, different);
		ok &= !different; free(pixels); free(reference); gfx_delete_texture(&expected);
	}
	struct ex_tree *node = find_part(a->ex->blocks[0].val.tree, "Check1"), *style = style_of(node); assert(style);
	// Non-default values expose misplaced color, checked, mode and spacing fields.
	style->children[12].leaf.value.list->items[0].value.i = 91;
	style->children[14].leaf.value.i = -4; style->children[16].leaf.value.i = 1;
	style->children[21].leaf.value.i = 1;
	int count = pactex_count_parts(node), cursor = 0;
	struct activity custom = {.nr_parts = count, .parts = xcalloc(count, sizeof(*custom.parts))};
	int test_no = pactex_load_part(&custom, node, 0, &cursor); cb = parts_try_get(test_no)->widget.checkbox;
	printf("Checkbox non-default authored fields: red=%d/91 spacing=%.0f/-4 checked=%d/1 mode=%d/1\n", cb->style.r, cb->style.font.font_spacing, cb->checked, cb->button_mode);
	ok &= cb->style.r == 91 && cb->style.font.font_spacing == -4 && cb->checked && cb->button_mode;
	for (int i = count - 1; i >= 0; i--) PE_ReleaseParts(custom.parts[i].number);
	free(custom.parts);
	for (int i = a->nr_parts - 1; i >= 0; i--) if (parts_try_get(a->parts[i].number)) PE_ReleaseParts(a->parts[i].number);
	activity_free(a);
	data = activity_load_asset("Scene/90_System/SaveLoad/SaveThumbnailView"); assert(data);
	a = activity_read_bytes(data->data, data->size); archive_free_data(data); assert(a && a->ex);
	int save_buttons = 0;
	for (int i = 0; i < a->nr_parts; i++) {
		struct parts *p = parts_try_get(a->parts[i].number);
		if (p->type != PARTS_TYPE_BUTTON) continue;
		struct ex_tree *st = style_of(find_part(a->ex->blocks[0].val.tree, a->parts[i].name)); assert(st);
		struct string *cg = pactex_leaf_str(st, pactex_field(st, "\xa3\xc3\xa3\xc7\xc3\xfb")); assert(cg && cg->size);
		struct parts_button *b = p->widget.button;
		printf("SaveThumbnailView %s: original/parsed CG bytes %u/%u, raster %dx%d\n", a->parts[i].name, cg->size, b->style.cg_name->size, p->sprites[0].common.w, p->sprites[0].common.h);
		ok &= !strcmp(cg->text, b->style.cg_name->text);
		struct string *normal = parts_widget_resource_name(cg, "", parts_widget_look_suffix_gbk(PARTS_STATE_DEFAULT));
		struct cg *image = asset_cg_load_by_name(normal->text, NULL); free_string(normal); assert(image);
		ok &= p->sprites[0].common.w == image->metrics.w && p->sprites[0].common.h == image->metrics.h;
		cg_free(image); save_buttons++;
	}
	assert(save_buttons >= 2);
	for (int i = a->nr_parts - 1; i >= 0; i--) if (parts_try_get(a->parts[i].number)) PE_ReleaseParts(a->parts[i].number);
	activity_free(a); PE_Reset(); assert(glGetError() == GL_NO_ERROR); assert(ok);
	puts("PASS: actual menu buttons use original CG pixels and dimensions; all style and checkbox state fields preserved"); return 0;
}
