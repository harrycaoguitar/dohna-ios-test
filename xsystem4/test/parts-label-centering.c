#define SDL_MAIN_HANDLED
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "system4/ain.h"
#include "system4/string.h"
#include "system4/utfsjis.h"
#include "vm.h"
#include "vm/heap.h"
#include "xsystem4.h"
#include "gfx/private.h"
#include "parts/parts_internal.h"
#include "../src/parts/activity.c"
#include "../src/parts/save.c"

static Rectangle raster_bounds(int no)
{
	Texture target = {0}; gfx_init_texture_rgba(&target, 1280, 720, (SDL_Color){0});
	GLuint fbo = gfx_set_framebuffer(GL_DRAW_FRAMEBUFFER, &target, 0, 0, 1280, 720);
	struct parts *p = parts_try_get(no); enum parts_state state = p->state; p->state = PARTS_STATE_DEFAULT;
	SDL_Color add = p->global.add_color; p->global.add_color = (SDL_Color){255, 255, 255, 255};
	p->sp.render(&p->sp); p->global.add_color = add; p->state = state; gfx_reset_framebuffer(GL_DRAW_FRAMEBUFFER, fbo);
	SDL_Color *pixels = gfx_get_pixels(&target); int l = 1280, r = -1, t = 720, b = -1;
	for (int y = 0; y < 720; y++) for (int x = 0; x < 1280; x++) {
		SDL_Color c = pixels[y * 1280 + x];
		if (c.r <= 32 && c.g <= 32 && c.b <= 32) continue;
		l = min(l, x); r = max(r, x); t = min(t, y); b = max(b, y);
	}
	free(pixels); gfx_delete_texture(&target);
	return r < l ? (Rectangle){0} : (Rectangle){l, t, r - l + 1, b - t + 1};
}

static bool original_option(struct activity *a, const char *label_name, const char *box_name)
{
	int label_no = activity_part_number(a, label_name), box_no = activity_part_number(a, box_name);
	assert(label_no && box_no); struct parts *label = parts_try_get(label_no), *box = parts_try_get(box_no);
	Rectangle ink = raster_bounds(label_no); struct parts_common *c = &box->sprites[0].common;
	float dx = ink.x + ink.w / 2.0f - (box->global.pos.x + c->origin_offset.x + c->w / 2.0f);
	float dy = ink.y + ink.h / 2.0f - (box->global.pos.y + c->origin_offset.y + c->h / 2.0f);
	printf("Actual original %s: visible ink%d,%d %dx%d center error %.2f,%.2f\n", label_name, ink.x, ink.y, ink.w, ink.h, dx, dy);
	assert(label->sprites[0].type == PARTS_SPRITE_TEXT && c->w > 0);
	return ink.w > 0 && fabsf(dx) <= 1 && fabsf(dy) <= 1;
}

static bool check_widget_labels(void)
{
	bool ok = true;
	const char *samples[] = {"确定", "结束游戏", "返回标题画面", "初始化", "OK", "Wg", "ABC\n中文", "全屏时的\n画面比例"};
	for (unsigned n = 0; n < sizeof(samples) / sizeof(*samples); n++) {
		struct parts_button_style s; parts_button_style_init(&s, 180, 52);
		s.font.size = 24; s.font.color = (SDL_Color){255, 255, 255, 255};
		free_string(s.text); char *encoded = utf2sjis(samples[n], 0); s.text = cstr_to_string(encoded); free(encoded);
		for (int pressed = 0; pressed <= 1; pressed++) {
			Texture t = {0}; gfx_init_texture_rgba(&t, 180, 80, (SDL_Color){0});
			parts_button_style_draw_label(&t, &s, pressed);
			SDL_Color *pixels = gfx_get_pixels(&t); int l = 180, r = -1, top = 80, bottom = -1;
			for (int y = 0; y < 80; y++) for (int x = 0; x < 180; x++) if (pixels[y * 180 + x].r > 32) {
				l = min(l, x); r = max(r, x); top = min(top, y); bottom = max(bottom, y);
			}
			float dx = (l + r + 1) / 2.0f - 90 - pressed, dy = (top + bottom + 1) / 2.0f - 40 - pressed;
			printf("Button text%d pressed%d visible center error %.2f,%.2f\n", n, pressed, dx, dy);
			ok &= r >= l && fabsf(dx) <= 1 && fabsf(dy) <= 1;
			free(pixels); gfx_delete_texture(&t);
		}
		parts_button_style_free(&s);
	}
	return ok;
}

static bool check_all_config_pages(void)
{
	const char *paths[] = {"设定／０１／信息速度ページ", "设定／０２／信息页面", "设定／０３／信息窗口页面",
		"设定／０４／声音页", "设定／０５／输入页面", "设定／０６／窗口页面", "设定／０７／网页"};
	int checked = 0; bool ok = true;
	for (int k = 0; k < 7; k++) {
		char full[512]; snprintf(full, sizeof(full), "Scene/90_System/Config/%s", paths[k]);
		char *encoded = utf2sjis(full, 0); struct string *path = cstr_to_string(encoded), *tag = cstr_to_string("all-pages"); free(encoded);
		assert(PE_activity_read_file(tag, path)); free_string(path); struct activity *a = activity_get(tag->text);
		PE_UpdateComponent(0);
		for (int i = 0; i < a->nr_parts; i++) {
			struct parts *label = parts_try_get(a->parts[i].number);
			if (!label || label->sprites[0].type != PARTS_SPRITE_TEXT) continue;
			struct parts *box = NULL; int area = INT_MAX;
			for (int j = 0; j < a->nr_parts; j++) {
				struct parts *candidate = parts_try_get(a->parts[j].number); const char *name = a->parts[j].name;
				if (!candidate || candidate == label || (candidate != label->parent && candidate->parent != label->parent)) continue;
				size_t len = strlen(name); bool selected = candidate->sprites[0].type == PARTS_SPRITE_CG
					&& len >= 4 && !strcmp(name + len - 4, "\xb0\xb4\xc5\xa5");
				if (candidate->type != PARTS_TYPE_BUTTON && !selected && strncmp(name, "Round", 5)) continue;
				struct parts_common *c = &candidate->sprites[0].common;
				bool is_parent = candidate == label->parent;
				int x = (is_parent ? 0 : candidate->local.pos.x) + c->origin_offset.x;
				int y = (is_parent ? 0 : candidate->local.pos.y) + c->origin_offset.y;
				if (c->w < 40 || c->h < 20 || c->h > 100 || label->local.pos.x < x || label->local.pos.x >= x + c->w
						|| label->local.pos.y < y || label->local.pos.y >= y + c->h || c->w * c->h >= area) continue;
				box = candidate; area = c->w * c->h;
			}
			if (!box) continue;
			PE_SetShow(label->no, true); PE_SetAlpha(label->no, 255);
			PE_UpdateComponent(0);
			struct string *value = parts_text_get(&label->sprites[0].text);
			if (value->size) {
				Rectangle ink = raster_bounds(label->no); struct parts_common *c = &box->sprites[0].common;
				float dx = ink.x + ink.w / 2.0f - (box->global.pos.x + c->origin_offset.x + c->w / 2.0f);
				float dy = ink.y + ink.h / 2.0f - (box->global.pos.y + c->origin_offset.y + c->h / 2.0f);
				printf("Config page%d label%d raster center error %.2f,%.2f\n", k + 1, i, dx, dy);
				ok &= ink.w > 0 && fabsf(dx) <= 1 && fabsf(dy) <= 1; checked++;
			}
			free_string(value);
		}
		struct page *erased = NULL; assert(PE_ReleaseActivity(tag, &erased)); free_page(erased); free_string(tag);
	}
	printf("Actual original settings pages: centered label/button pairs checked=%d\n", checked); assert(checked >= 75);
	return ok;
}

static bool check_checkbox_labels(void)
{
	const char *samples[] = {" 一定时间内鼠标指针未移动时隐藏", " 剧情回顾", " 确定\n下一行"}; bool ok = true;
	for (int n = 0; n < 3; n++) {
		struct parts *part = parts_get(79500); struct parts_checkbox *cb = parts_get_checkbox(part);
		cb->style.w = cb->style.h = 23; cb->style.font.size = 19;
		cb->style.font.color = (SDL_Color){255, 255, 255, 255};
		free_string(cb->style.text); char *encoded = utf2sjis(samples[n], 0); cb->style.text = cstr_to_string(encoded); free(encoded);
		parts_checkbox_rebuild(part);
		struct parts_common *c = &part->sprites[0].common; SDL_Color *pixels = gfx_get_pixels(&c->texture);
		int top = c->h, bottom = -1;
		for (int y = 0; y < c->h; y++) for (int x = 23; x < c->w; x++) if (pixels[y * c->w + x].r > 32) {
			top = min(top, y); bottom = max(bottom, y);
		}
		float error = (top + bottom + 1) / 2.0f - c->h / 2.0f;
		printf("Checkbox left-aligned text%d vertical raster error%.2f; size%dx%d\n", n, error, c->w, c->h);
		ok &= bottom >= top && fabsf(error) <= 1; free(pixels); PE_ReleaseParts(79500);
	}
	return ok;
}

int main(int argc, char **argv)
{
	assert(argc == 2); SDL_SetMainReady(); setvbuf(stdout, NULL, _IONBF, 0);
	config.game_name = "Option and button ink centering regression";
	config.game_dir = "../GameData_iPad"; config.ain_filename = "dohnadohna.ain";
	config.view_width = 1280; config.view_height = 720; config.text_x_scale = 1;
	config.proportional_text = true; config.font_paths[0] = config.font_paths[1] = argv[1];
	use_gbk = true; asset_manager_init(); struct ain program = {.version = 14}; ain = &program;
	heap_init(); gfx_init(); gfx_font_init(); SDL_HideWindow(sdl.window); PE_Init();
	char *encoded = utf2sjis("Scene/90_System/Config/设定／０５／输入页面", 0);
	struct string *path = cstr_to_string(encoded), *tag = cstr_to_string("centering"); free(encoded);
	assert(PE_activity_read_file(tag, path)); free_string(path); struct activity *a = activity_get(tag->text);
	PE_UpdateComponent(0);
	char *mouse = utf2sjis("鼠标指针の表示ラベル", 0), *wheel = utf2sjis("鼠标ホイールラベル", 0), *confirm = utf2sjis("鼠标ホイールラベル:0", 0);
	bool ok = original_option(a, mouse, "Round256x40");
	ok = original_option(a, wheel, "Round256x40:0") && ok;
	ok = original_option(a, confirm, "Round256x40:0:0") && ok;
	int center_no = activity_part_number(a, mouse); Rectangle before = raster_bounds(center_no);
	struct page *saved = NULL; assert(PE_Save(&saved) && PE_Load(&saved)); PE_UpdateComponent(0);
	Rectangle after = raster_bounds(center_no); assert(!memcmp(&before, &after, sizeof(before))); free_page(saved);
	free(mouse); free(wheel); free(confirm);
	ok = check_widget_labels() && ok;
	struct page *erased = NULL; assert(PE_ReleaseActivity(tag, &erased)); free_page(erased); free_string(tag);
	ok = check_all_config_pages() && ok;
	ok = check_checkbox_labels() && ok;
	PE_Reset(); assert(glGetError() == GL_NO_ERROR); assert(ok);
	puts("PASS: original input option labels and Chinese/Latin/multiline button strokes are centered within one pixel, including pressed offset"); return 0;
}
