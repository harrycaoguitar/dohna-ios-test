#define SDL_MAIN_HANDLED
#include <assert.h>
#include <stdio.h>
#include "system4/ain.h"
#include "system4/string.h"
#include "system4/utfsjis.h"
#include "vm.h"
#include "vm/heap.h"
#include "xsystem4.h"
#include "gfx/private.h"
#include "parts/parts_internal.h"
#include "../src/hll/PartsEngine.c"
#include "../src/parts/activity.c"
#include "../src/parts/save.c"

static SDL_Color *render_specific(struct parts *part)
{
	Texture target = {0}; gfx_init_texture_rgba(&target, 1280, 720, (SDL_Color){0});
	GLuint fbo = gfx_set_framebuffer(GL_DRAW_FRAMEBUFFER, &target, 0, 0, 1280, 720);
	parts_render_family(part); gfx_reset_framebuffer(GL_DRAW_FRAMEBUFFER, fbo);
	SDL_Color *pixels = gfx_get_pixels(&target); gfx_delete_texture(&target); return pixels;
}

static SDL_Color *render(int no) { return render_specific(parts_try_get(no)); }

static void first_flat_name(const char *name, void *user)
{
	struct string **selected = user;
	if (!*selected) *selected = cstr_to_string(name);
}

static void release(struct activity *a)
{
	for (int i = a->nr_parts - 1; i >= 0; i--) if (parts_try_get(a->parts[i].number)) parts_release(a->parts[i].number);
	activity_free(a);
}

int main(void)
{
	SDL_SetMainReady(); setvbuf(stdout, NULL, _IONBF, 0);
	config.game_name = "Original message window preview regression";
	config.game_dir = "../GameData_iPad"; config.ain_filename = "dohnadohna.ain";
	config.view_width = 1280; config.view_height = 720; config.text_x_scale = 1;
	config.proportional_text = true; config.font_paths[0] = config.font_paths[1] = "C:/Windows/Fonts/msyh.ttc";
	use_gbk = true; asset_manager_init(); struct ain program = {.version = 14}; ain = &program;
	heap_init(); gfx_init(); gfx_font_init(); SDL_HideWindow(sdl.window); PE_Init();
	char *path = utf2sjis("Scene/90_System/Config/设定／０３／信息窗口页面", 0);
	struct archive_data *data = activity_load_asset(path); free(path); assert(data);
	struct activity *a = activity_read_bytes(data->data, data->size); archive_free_data(data); assert(a);
	char *name = utf2sjis("信息窗口样本", 0); int no = activity_part_number(a, name); free(name); assert(no);
	PE_Update(0, true); struct parts *window = parts_try_get(no);
	struct pe_msgwin *mw = pe_get_msgwin(no, false);
	printf("Actual original preview: sprite%d size%dx%d metadata=%d textpart=%d\n", window->sprites[0].type,
		window->sprites[0].common.w, window->sprites[0].common.h, mw != NULL, mw ? mw->text_no : -1);
	bool loaded = window->sprites[0].common.w > 0 && mw && mw->text->size > 0 && mw->font_size == 25 && mw->char_space == -1 && mw->line_space == 10;
	if (!loaded) return 1;
	assert(mw->area_x == 130 && mw->area_y == 62 && mw->area_w == 940 && mw->area_h == 181);
	assert(mw->speed == 23 && !mw->wrapping);
	assert(PartsEngine_GetMessageWindowTextOriginPosMode(no) == PARTS_ALIGN_TOP_LEFT);
	struct string *flat = PartsEngine_GetMessageWindowFlatName(no);
	assert(!flat->size); free_string(flat);
	struct parts *key_wait = parts_try_get(mw->key_wait_no);
	assert(key_wait && key_wait->parent == window && !key_wait->local.show && !key_wait->clickable);
	assert(key_wait->sprites[0].type == PARTS_SPRITE_CG && key_wait->sprites[0].common.w > 0);
	assert(PartsEngine_GetKeyWaitPosX(no) == 755 && PartsEngine_GetKeyWaitPosY(no) == 148);
	struct string *key_name = NULL; int start, count, time;
	PartsEngine_GetKeyWaitCGName(no, &key_name, &start, &count, &time);
	assert(key_name->size > 0 && !start && !count && !time); free_string(key_name);
	struct parts *text = parts_try_get(mw->text_no); assert(text && text->parent == window);
	assert(fabsf(text->global.scale.x - .66f) < .001f);
	SDL_Color *before = render(no); int ink = 0;
	for (int i = 0; i < 1280 * 720; i++) ink += before[i].a > 0;
	printf("Original preview GL visible ink=%d; text inherited scale=%.2f\n", ink, text->global.scale.x); assert(ink > 1000);
	PartsEngine_SetKeyWaitShow(no, true); PE_Update(0, true);
	SDL_Color *marked = render(no); int marker_pixels = 0;
	for (int i = 0; i < 1280 * 720; i++) marker_pixels += memcmp(&before[i], &marked[i], 4) != 0;
	assert(marker_pixels > 5 && PartsEngine_IsKeyWaitShow(no)); free(marked);
	struct page *marker_save = NULL; assert(PE_Save(&marker_save) && PE_Load(&marker_save)); PE_Update(0, true);
	mw = pe_get_msgwin(no, false); assert(mw && PartsEngine_IsKeyWaitShow(no));
	assert(parts_try_get(mw->key_wait_no)->parent == parts_try_get(no));
	free_page(marker_save);
	PE_SetWantSaveBackScene(no, true);
	struct page *marker_back = NULL; assert(PE_SaveBackScene(&marker_back) && PE_LoadBackScene(&marker_back));
	struct parts *back_marker_window = parts_back_scene_get(no);
	assert(back_marker_window && back_marker_window->msgwin && back_marker_window->msgwin->key_wait_show);
	assert(parts_back_scene_get(back_marker_window->msgwin->key_wait_no));
	PE_ClearBackScene(); free_page(marker_back);
	PartsEngine_SetKeyWaitShow(no, false); PE_Update(0, true);
	PartsEngine_SetMessageWindowTextOriginPosMode(no, PARTS_ALIGN_BOTTOM_LEFT); PE_Update(0, true);
	assert(PE_GetPartsOriginPosMode(mw->text_no) == PARTS_ALIGN_BOTTOM_LEFT);
	marked = render(no); int shifted = 0;
	for (int i = 0; i < 1280 * 720; i++) shifted += memcmp(&before[i], &marked[i], 4) != 0;
	assert(shifted > 100); free(marked);
	PartsEngine_SetMessageWindowTextOriginPosMode(no, PARTS_ALIGN_TOP_LEFT); PE_Update(0, true);
	marked = render(no); assert(!memcmp(before, marked, 1280 * 720 * 4)); free(marked);
	puts("PASS: original key-wait CG visibly toggles, survives snapshot, and text-origin changes actual rendering");
	struct iarray_writer legacy_mw; iarray_init_writer(&legacy_mw, "MW24");
	save_message_window(&legacy_mw, mw);
	struct page *legacy_mw_page = iarray_to_page(&legacy_mw);
	struct iarray_reader legacy_reader; assert(iarray_init_reader(&legacy_reader, legacy_mw_page, "MW24"));
	struct pe_msgwin *legacy_state = load_message_window(&legacy_reader, 79699);
	assert(legacy_state && !legacy_reader.error && iarray_end(&legacy_reader));
	assert(legacy_state->text_origin_mode == PARTS_ALIGN_TOP_LEFT && legacy_state->key_wait_no == -1);
	parts_get(79699)->msgwin = legacy_state; PE_ReleaseParts(79699);
	free_page(legacy_mw_page); iarray_free_writer(&legacy_mw);
	struct string *flat_asset = NULL; asset_foreach_name(ASSET_FLAT, first_flat_name, &flat_asset);
	if (flat_asset) {
	int flat_no = 79698;
	PartsEngine_SetMessageWindowFlatName(flat_no, flat_asset);
	struct string *actual_flat = PartsEngine_GetMessageWindowFlatName(flat_no);
	assert(!strcmp(actual_flat->text, flat_asset->text)); free_string(actual_flat);
	assert(parts_try_get(flat_no)->sprites[0].type == PARTS_SPRITE_FLAT);
	PartsEngine_SetMessageWindowFlatShowWaitFrameNumber(flat_no, 3);
	assert(PartsEngine_GetMessageWindowFlatShowWaitFrameNumber(flat_no) == 3);
	assert(PartsEngine_BackMessageWindowFlatBeginFrame(flat_no));
	assert(PartsEngine_StepMessageWindowFlatFinalFrame(flat_no));
	PartsEngine_SetKeyWaitFlatName(flat_no, flat_asset);
	actual_flat = PartsEngine_GetKeyWaitFlatName(flat_no);
	assert(!strcmp(actual_flat->text, flat_asset->text)); free_string(actual_flat);
	assert(parts_try_get(pe_get_msgwin(flat_no, false)->key_wait_no)->sprites[0].type == PARTS_SPRITE_FLAT);
	PE_ReleaseParts(flat_no); free_string(flat_asset);
	puts("PASS: actual FLAT window and marker use real animation backends");
	} else {
		puts("NOT RUN: game resource set has no FLAT archive; positive FLAT animation path lacks a fixture");
	}
	puts("PASS: legacy message snapshots retain safe defaults");
	PartsEngine_UpdateComponent_v43(0, 0, true, 1, .2f);
	SDL_Color *faded = render(no); int changed = 0, white = 0;
	for (int i = 0; i < 1280 * 720; i++) {
		changed += memcmp(&before[i], &faded[i], 4) != 0;
		white += before[i].r > 245 && before[i].g > 245 && before[i].b > 245 && !memcmp(&before[i], &faded[i], 4);
	}
	printf("Actual v43 alpha setting: changed pixels%d, unchanged white text pixels%d\n", changed, white);
	assert(changed > 1000 && white > 100);
	struct page *appearance = NULL; assert(PE_Save(&appearance) && PE_Load(&appearance)); PE_Update(0, true);
	SDL_Color *appearance_pixels = render(no);
	assert(!memcmp(faded, appearance_pixels, 1280 * 720 * 4)); free(appearance_pixels); free_page(appearance);
	assert(pe_get_msgwin(no, false)->alpha_rate == .2f); free(faded);
	PartsEngine_UpdateComponent_v43(0, 0, true, .2f, 1); faded = render(no); changed = 0;
	for (int i = 0; i < 1280 * 720; i++) changed += memcmp(&before[i], &faded[i], 4) != 0;
	assert(changed > 1000); free(faded);
	PartsEngine_UpdateComponent_v43(0, 0, true, 1, 1);
	struct page *saved = NULL; assert(PE_Save(&saved) && PE_Load(&saved)); PE_Update(0, true);
	SDL_Color *after = render(no); assert(!memcmp(before, after, 1280 * 720 * 4)); free(after); free_page(saved);
	mw = pe_get_msgwin(no, false); assert(mw && mw->char_space == -1 && mw->font_size == 25);
	PE_SetAlpha(no, 0); PE_Update(0, true); after = render(no); int hidden = 0;
	for (int i = 0; i < 1280 * 720; i++) hidden += after[i].a != 0;
	assert(!hidden); free(after); PE_SetAlpha(no, 255); PE_Update(0, true);
	PE_SetWantSaveBackScene(no, true);
	struct page *back = NULL; assert(PE_SaveBackScene(&back) && PE_LoadBackScene(&back));
	struct parts *back_window = parts_back_scene_get(no); assert(back_window && back_window->msgwin);
	assert(parts_back_scene_get(back_window->msgwin->text_no));
	after = render_specific(back_window); assert(!memcmp(before, after, 1280 * 720 * 4)); free(after);
	PE_ClearBackScene(); free_page(back);
	int text_no = mw->text_no, key_no = mw->key_wait_no;
	release(a); assert(!parts_try_get(no) && !parts_try_get(text_no) && !parts_try_get(key_no));
	assert(!pe_get_msgwin(no, false)); free(before);
	for (int i = 0; i < 40; i++) {
		int id = 79600 + i;
		PartsEngine_SetMessageWindowTextArea(id, 4, 6, 100, 50);
		struct string *sample = cstr_to_string("Preview lifetime");
		PartsEngine_SetMessageWindowText(id, sample, 0, &EMPTY_STRING, 0, 0); free_string(sample);
		mw = pe_get_msgwin(id, false); assert(mw && mw->text_no > 0);
		int child = mw->text_no; PE_ReleaseParts(id); assert(!PE_IsExist(child) && !pe_get_msgwin(id, false));
	}
	int legacy_no = 79650; PE_SetPanelSize(legacy_no, 4, 4);
	struct iarray_writer writer; iarray_init_writer(&writer, "MW0"); save_parts(&writer, parts_try_get(legacy_no));
	struct page *legacy = iarray_to_page(&writer); legacy->nr_vars -= 1 + (CURRENT_SAVE_VERSION >= 24) + 2 * (CURRENT_SAVE_VERSION >= 26); PE_ReleaseParts(legacy_no);
	struct iarray_reader reader; assert(iarray_init_reader(&reader, legacy, "MW0"));
	struct parts *restored = load_parts(&reader, 21); assert(!reader.error && iarray_end(&reader) && !restored->msgwin);
	PE_ReleaseParts(legacy_no); free_page(legacy); iarray_free_writer(&writer);
	PE_Reset(); assert(glGetError() == GL_NO_ERROR);
	puts("PASS: original preview CG/text/scale/alpha, native snapshot and repeated release/recreate lifecycle"); return 0;
}
