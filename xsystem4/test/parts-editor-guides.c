#define SDL_MAIN_HANDLED
#include <assert.h>
#include <stdio.h>
#include "system4/ain.h"
#include "system4/string.h"
#include "vm.h"
#include "vm/heap.h"
#include "xsystem4.h"
#include "gfx/private.h"
#include "parts/parts_internal.h"
#ifndef EDITOR_ACTIVITY_SOURCE
#define EDITOR_ACTIVITY_SOURCE "../src/parts/activity.c"
#endif
#include EDITOR_ACTIVITY_SOURCE
#include "../src/parts/save.c"

static struct ex_tree *find_guide(struct ex_tree *tree)
{
	if (tree->is_leaf) return NULL;
	if (tree->nr_children >= 40 && tree->name && !strcmp(tree->name->text, "Guide")) return tree;
	for (unsigned i = 0; i < tree->nr_children; i++) {
		struct ex_tree *found = find_guide(&tree->children[i]);
		if (found) return found;
	}
	return NULL;
}

static struct activity *load_raw(const char *path)
{
	struct archive_data *data = activity_load_asset(path); assert(data);
	struct activity *a = activity_read_bytes(data->data, data->size);
	archive_free_data(data); assert(a && a->ex); return a;
}

static void release(struct activity *a)
{
	for (int i = a->nr_parts - 1; i >= 0; i--)
		if (parts_try_get(a->parts[i].number)) parts_release(a->parts[i].number);
	activity_free(a);
}

static int render_ink(struct parts *p)
{
	Texture target = {0}; gfx_init_texture_rgba(&target, 1280, 720, (SDL_Color){0});
	GLuint fbo = gfx_set_framebuffer(GL_DRAW_FRAMEBUFFER, &target, 0, 0, 1280, 720);
	parts_render_family(p); gfx_reset_framebuffer(GL_DRAW_FRAMEBUFFER, fbo);
	SDL_Color *pixels = gfx_get_pixels(&target); int ink = 0;
	for (int i = 0; i < 1280 * 720; i++) ink += pixels[i].a != 0;
	free(pixels); gfx_delete_texture(&target); return ink;
}

static void check_status_footer(const char *path)
{
	struct activity *a = load_raw(path);
	int no = 0, header = 0;
	for (int i = 0; i < a->nr_parts; i++) {
		struct parts *p = parts_try_get(a->parts[i].number);
		if (p->user_component_name && !strcmp(p->user_component_name->text, "Fotter")) {
			assert(!no && !p->nr_uc_data && p->raw_component_type == 17);
			no = p->no;
		}
		if (p->user_component_name && !strcmp(p->user_component_name->text, "Header")) {
			assert(!header && !p->nr_uc_data); header = p->no;
		}
	}
	assert(no > 0 && parts_try_get(no)->local.show);
	pactex_hide_preview_parts(a, "Other/StatusHomeView");
	assert(parts_try_get(no)->local.show);
	struct string *name = cstr_to_string("CustomFooter");
	PE_SetUserComponentName(no, name); free_string(name);
	pactex_hide_preview_parts(a, path); assert(parts_try_get(no)->local.show);
	name = cstr_to_string("Fotter"); PE_SetUserComponentName(no, name); free_string(name);
	// Build a real footer button under the duplicate's host. This mirrors
	// the game constructor without modifying its scene or resource bytes.
	struct activity *button = load_raw("Scene/00_Component/Common/Footer/FooterButton");
	int root = button->parts[0].number;
	PE_SetParentPartsNumber(root, no); PE_SetPos(root, 975, 651);
	PE_UpdateComponent(0); PE_Update(0, false);
	int visible = render_ink(parts_try_get(no)); assert(visible > 100);
	pactex_hide_preview_parts(a, path);
	PE_Update(0, false);
	int hidden = render_ink(parts_try_get(no));
	printf("StatusHomeView unused footer: show=%d, descendant pixels %d -> %d\n",
		parts_try_get(no)->local.show, visible, hidden);
	assert(!parts_try_get(no)->local.show && hidden == 0);
	if (header && !strcmp(path, "Scene/32_Worker/Operation/ItemOperation"))
		assert(!parts_try_get(header)->local.show);
	struct parts *image = parts_try_get(activity_part_number(button, "Image"));
	assert(image && !image->global.show);
	struct page *saved = NULL; assert(PE_Save(&saved) && PE_Load(&saved));
	PE_Update(0, false); assert(!parts_try_get(no)->local.show && render_ink(parts_try_get(no)) == 0);
	free_page(saved);
	PE_SetShow(no, true); PE_Update(0, false);
	assert(render_ink(parts_try_get(no)) == visible);
	release(button); release(a);
	puts("PASS: exact unused status footer hidden with descendants; unrelated/custom/runtime footer remains available; Save/Load preserved");
}

static SDL_Color *render_pair(struct parts *live, struct parts *sample)
{
	Texture target = {0}; gfx_init_texture_rgba(&target, 1280, 720, (SDL_Color){0});
	GLuint fbo = gfx_set_framebuffer(GL_DRAW_FRAMEBUFFER, &target, 0, 0, 1280, 720);
	parts_render_family(live);
	if (sample) parts_render_family(sample);
	gfx_reset_framebuffer(GL_DRAW_FRAMEBUFFER, fbo);
	SDL_Color *pixels = gfx_get_pixels(&target); gfx_delete_texture(&target);
	return pixels;
}

static void check_status_parameters(void)
{
	const char *path = "Scene/31_Member/Status/SceneStatus";
	struct activity *scene = load_raw(path);
	int live_host = activity_part_number(scene, "Params");
	int sample_host = activity_part_number(scene, "Params_temp:0");
	assert(live_host > 0 && sample_host > 0 && parts_try_get(sample_host)->local.show);
	pactex_hide_preview_parts(scene, "Other/SceneStatus");
	assert(parts_try_get(sample_host)->local.show);
	struct string *name = cstr_to_string("CustomParameters");
	PE_SetUserComponentName(sample_host, name); free_string(name);
	pactex_hide_preview_parts(scene, path);
	assert(parts_try_get(sample_host)->local.show);
	name = cstr_to_string("PlayerParamDetailView"); PE_SetUserComponentName(sample_host, name); free_string(name);
	struct activity *live = load_raw("Scene/31_Member/Status/PlayerParamDetailView");
	struct activity *sample = load_raw("Scene/31_Member/Status/PlayerParamDetailView");
	int live_root = live->parts[0].number, sample_root = sample->parts[0].number;
	int live_number = activity_part_number(live, "NumFeeling");
	int old_number = activity_part_number(sample, "NumFeeling");
	PE_SetParentPartsNumber(live_root, live_host); PE_SetParentPartsNumber(sample_root, sample_host);
	assert(PE_SetNumeralNumber(live_number, 1000, 1));
	assert(PE_SetNumeralNumber(old_number, 900, 1));
	PE_UpdateComponent(0); PE_Update(0, false);
	SDL_Color *reference = render_pair(parts_try_get(live_host), NULL);
	SDL_Color *before = render_pair(parts_try_get(live_host), parts_try_get(sample_host));
	int differences = 0;
	for (int i = 0; i < 1280 * 720; i++) differences += memcmp(reference + i, before + i, 4) != 0;
	assert(differences > 10); free(before);
	pactex_hide_preview_parts(scene, "Scene\\31_Member\\Status\\SceneStatus.pactex");
	PE_Update(0, false);
	SDL_Color *after = render_pair(parts_try_get(live_host), parts_try_get(sample_host));
	printf("Status Params live1000 + stale900: differing pixels before=%d; sample show=%d\n",
		differences, parts_try_get(sample_host)->local.show);
	assert(!parts_try_get(sample_host)->local.show);
	assert(!memcmp(reference, after, 1280 * 720 * 4)); free(after);
	assert(PE_GetNumeralNumber(live_number, 1) == 1000 && PE_GetNumeralNumber(old_number, 1) == 900);
	struct page *saved = NULL; assert(PE_Save(&saved) && PE_Load(&saved)); PE_Update(0, false);
	after = render_pair(parts_try_get(live_host), parts_try_get(sample_host));
	assert(!memcmp(reference, after, 1280 * 720 * 4)); free(after); free_page(saved);
	PE_SetShow(sample_host, true); PE_Update(0, false);
	after = render_pair(parts_try_get(live_host), parts_try_get(sample_host));
	assert(memcmp(reference, after, 1280 * 720 * 4)); free(after); free(reference);
	release(sample); release(live); release(scene);
	puts("PASS: real1000 raster no longer contains stale900; live values/custom components/runtime show and snapshots preserved");
}

static void check_authored_panel_gradation(void)
{
	const char *paths[]={"Scene/00_Component/Component/InsertPositionView","Scene/20_Title/Title/SceneLogo","Scene/20_Title/Turn/SceneTurnEnd"};
	const char *names[]={"SwapCursor","LightA","Light"};
	for(int i=0;i<3;i++) {
		struct activity *a=load_raw(paths[i]);
		int no=activity_part_number(a,names[i]); assert(no);
		struct parts *p=parts_try_get(no); Texture *t=&p->sprites[0].common.texture;
		SDL_Color *pixels=gfx_get_pixels(t);
		int pixel_count=t->w*t->h;
		int cx=t->w/2,cy=t->h/2;
		SDL_Color center=pixels[cy*t->w+cx],edge=pixels[i?cy*t->w:cx];
		printf("Original panel%s/%s centeralpha%u edgealpha%u\n",paths[i],names[i],center.a,edge.a);
		assert(center.a==255 && edge.a<20 && center.r==edge.r && center.g==edge.g && center.b==edge.b);
		struct page *saved=NULL; assert(PE_Save(&saved) && PE_Load(&saved));
		SDL_Color *restored=gfx_get_pixels(&parts_try_get(no)->sprites[0].common.texture);
		assert(!memcmp(pixels,restored,pixel_count*sizeof(*pixels)));
		free(pixels); free(restored); free_page(saved); release(a);
	}
	puts("PASS: unmodified original insertion cursors and Logo/Turn lights load authored edge fades and replay identically");
}

static void check_gallery_preview(void)
{
	const char *path = "Scene/80_Collection/CGMode/SceneCgModeDetail";
	struct activity *a = load_raw(path);
	char *name = utf2sjis("ＣＧ部件_000", 0);
	int no = activity_part_number(a, name); free(name);
	struct parts *sample = parts_try_get(no);
	int parent = activity_part_number(a, "CgParent");
	assert(sample && parent && sample->local.show && sample->sprites[0].type == PARTS_SPRITE_CG);
	// The original script creates its image strip under CgParent. This
	// unrelated authoring image is a higher sibling, never updated by it.
	int live = 79500;
	name = utf2sjis("事件／珀尔诺／公司", 0);
	struct string *image = cstr_to_string(name); free(name);
	assert(PE_SetPartsCG(live, image, 0, 1)); free_string(image);
	PE_SetParentPartsNumber(live, parent); PE_SetPos(live, 0, 0);
	PE_Update(0, false);
	SDL_Color *expected = render_pair(parts_try_get(live), NULL);
	SDL_Color *covered = render_pair(parts_try_get(live), sample);
	assert(memcmp(expected, covered, 1280 * 720 * 4)); free(covered);
	pactex_hide_preview_parts(a, "Other/SceneCgModeDetail");
	assert(sample->local.show);
	pactex_hide_preview_parts(a, path); PE_Update(0, false);
	covered = render_pair(parts_try_get(live), sample);
	bool correct = !sample->local.show && !memcmp(expected, covered, 1280 * 720 * 4);
	printf("CG detail: fixed preview hidden=%d; selected image unobscured=%d\n", !sample->local.show, correct);
	free(covered); assert(correct);
	name = utf2sjis("事件／珀尔诺／公司Ｉ", 0);
	image = cstr_to_string(name); free(name);
	assert(PE_SetPartsCG(live, image, 0, 1)); free_string(image); PE_Update(0, false);
	SDL_Color *next = render_pair(parts_try_get(live), sample);
	assert(memcmp(expected, next, 1280 * 720 * 4)); free(expected);
	expected = render_pair(parts_try_get(live), NULL);
	assert(!memcmp(expected, next, 1280 * 720 * 4)); free(next);
	struct page *saved = NULL; assert(PE_Save(&saved) && PE_Load(&saved));
	PE_Update(0, false); sample = parts_try_get(no);
	assert(sample && !sample->local.show);
	next = render_pair(parts_try_get(live), sample);
	assert(!memcmp(expected, next, 1280 * 720 * 4)); free(expected); free(next); free_page(saved);
	// A script can still deliberately use this addressable part later.
	PE_SetShow(no, true); PE_Update(0, false); assert(render_ink(sample) > 100);
	PE_ReleaseParts(live); release(a);
	puts("PASS: original CG detail preview cannot cover selected/next image; snapshot and explicit runtime show preserved");
}

static void check_activity_snapshot(void)
{
	struct string *key = cstr_to_string("replay-return-test");
	struct string *path = cstr_to_string("Scene/00_Component/Common/Header/Header");
	assert(PE_activity_read_file(key, path));
	struct activity *original = activity_get(key->text); assert(original && original->nr_parts);
	char *first_name = strdup(original->parts[0].name);
	struct string *component = cstr_to_string("ReplaySnapshotComponent");
	struct string *property = cstr_to_string("payload");
	struct string *value = cstr_to_string("restored-value");
	PE_SetUserComponentName(original->parts[0].number, component);
	PE_SetUserComponentData(original->parts[0].number, property, value);
	struct page *saved = NULL; assert(PE_Save(&saved));
	int count = original->nr_parts, first = original->parts[0].number;
	struct page *erased = NULL; assert(PE_ReleaseActivity(key, &erased));
	assert(!activity_get(key->text));
	assert(PE_Load(&saved));
	struct activity *restored = activity_get(key->text);
	assert(restored && restored->nr_parts == count && restored->parts[0].number == first);
	assert(!strcmp(restored->parts[0].name, first_name));
	assert(parts_try_get(first));
	struct string *actual = PE_GetUserComponentName(first);
	assert(!strcmp(actual->text, component->text)); free_string(actual);
	actual = PE_GetUserComponentData(first, property);
	assert(!strcmp(actual->text, value->text)); free_string(actual);
	// The restored registry owns its strings after the original template is freed.
	assert(PE_ReleaseActivity(key, &erased)); assert(!activity_get(key->text));
	assert(PE_Load(&saved)); assert(PE_ReleaseActivity(key, &erased));
	free_page(erased); free_page(saved); free_string(key); free_string(path);
	free(first_name);
	free_string(component); free_string(property); free_string(value);
	puts("PASS: full snapshot restores released activity registry, exact metadata, part IDs and repeated release/reload");
}

int main(void)
{
	setvbuf(stdout, NULL, _IONBF, 0); SDL_SetMainReady();
	config.game_name = "Editor guides must not cover runtime UI";
	config.game_dir = "../GameData_iPad"; config.ain_filename = "dohnadohna.ain";
	config.view_width = 1280; config.view_height = 720; config.text_x_scale = 1;
	config.proportional_text = true;
	config.font_paths[0] = config.font_paths[1] = "C:/Windows/Fonts/msyh.ttc";
	use_gbk = true; asset_manager_init();
	struct ain program = {.version = 14}; ain = &program; heap_init();
	gfx_init(); gfx_font_init(); SDL_HideWindow(sdl.window); PE_Init();
	check_activity_snapshot();
	check_gallery_preview();
	check_authored_panel_gradation();
	check_status_footer("Scene/31_Member/Status/StatusHomeView");
	check_status_footer("Scene/32_Worker/Operation/ItemOperation");
	check_status_parameters();
	const char *paths[] = {
		"Scene/00_Component/Common/Header/Header",
		"Scene/31_Member/Status/StatusBadgeView",
		"Scene/31_Member/Status/StatusSkillView",
		"Scene/50_Map/Select/SceneDungeonSelect",
	};
	bool ok = true;
	for (unsigned i = 0; i < sizeof(paths) / sizeof(*paths); i++) {
		struct activity *a = load_raw(paths[i]);
		struct ex_tree *guide = find_guide(a->ex->blocks[0].val.tree); assert(guide);
		assert(pactex_leaf_int(guide, 5, -1) == 1 && pactex_leaf_int(guide, 6, -1) == 0);
		assert(!strcmp(pactex_leaf_str(guide, 40)->text, "Guide"));
		int no = activity_part_number(a, "Guide"); struct parts *p = parts_try_get(no); assert(p);
		printf("Original %s: editor guide runtime show=%d, retained parts=%d\n", paths[i], p->local.show, a->nr_parts);
		ok &= !p->local.show;
		int probe = 79400;
		PE_AddCreateToPartsConstructionProcess(probe, 16, 16, 1);
		PE_AddFillWithAlphaToPartsConstructionProcess(probe, 0, 0, 16, 16, 255, 255, 255, 255, 1);
		PE_BuildPartsConstructionProcess(probe, 1); PE_SetParentPartsNumber(probe, no); PE_SetPos(probe, 50, 50);
		PE_Update(0, true); int hidden = render_ink(p);
		PE_SetShow(no, true); PE_Update(0, true); int shown = render_ink(p);
		PE_SetShow(no, false); PE_Update(0, true);
		printf("Guide descendants GL: initial ink=%d; explicit runtime show ink=%d\n", hidden, shown);
		ok &= hidden == 0 && shown > 0;
		struct page *saved = NULL; assert(PE_Save(&saved) && PE_Load(&saved)); PE_Update(0, true);
		assert(!parts_try_get(no)->local.show && render_ink(parts_try_get(no)) == 0);
		free_page(saved); PE_ReleaseParts(probe); release(a);
	}
	struct activity *a = load_raw(paths[2]);
	struct ex_tree *node = find_guide(a->ex->blocks[0].val.tree); assert(node);
	struct string *comment = pactex_leaf_str(node, 40); assert(comment);
	struct ex_tree *comment_node = &node->children[40];
	comment_node->leaf.value.s = cstr_to_string("Guideline");
	int count = pactex_count_parts(node), cursor = 0;
	struct activity custom = {.nr_parts = count, .parts = xcalloc(count, sizeof(*custom.parts))};
	int custom_no = pactex_load_part(&custom, node, 0, &cursor);
	assert(cursor == count && parts_try_get(custom_no)->local.show);
	for (int i = count - 1; i >= 0; i--) PE_ReleaseParts(custom.parts[i].number);
	free(custom.parts); free_string(comment_node->leaf.value.s); comment_node->leaf.value.s = comment;
	node->children[6].leaf.value.i = 1;
	custom = (struct activity){.nr_parts = count, .parts = xcalloc(count, sizeof(*custom.parts))}; cursor = 0;
	custom_no = pactex_load_part(&custom, node, 0, &cursor);
	assert(parts_try_get(custom_no)->local.show);
	for (int i = count - 1; i >= 0; i--) PE_ReleaseParts(custom.parts[i].number);
	free(custom.parts);
	node->children[6].leaf.value.i = 0; use_gbk = false;
	custom = (struct activity){.nr_parts = count, .parts = xcalloc(count, sizeof(*custom.parts))}; cursor = 0;
	custom_no = pactex_load_part(&custom, node, 0, &cursor);
	assert(parts_try_get(custom_no)->local.show);
	for (int i = count - 1; i >= 0; i--) PE_ReleaseParts(custom.parts[i].number);
	free(custom.parts); use_gbk = true; release(a); PE_Reset(); assert(glGetError() == GL_NO_ERROR); assert(ok);
	puts("PASS: all four authored editor guides stay hidden with descendants, runtime controls/custom markers and Save/Load preserved");
	return 0;
}
