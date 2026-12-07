#define SDL_MAIN_HANDLED
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "system4/ain.h"
#include "system4/string.h"
#include "vm.h"
#include "vm/heap.h"
#include "xsystem4.h"
#include "gfx/private.h"
#include "parts/parts_internal.h"
#include "../src/parts/activity.c"
#include "../src/parts/save.c"

static SDL_Color *render_part(int no)
{
	Texture target = {0};
	gfx_init_texture_rgba(&target, 320, 120, (SDL_Color){0});
	GLuint fbo = gfx_set_framebuffer(GL_DRAW_FRAMEBUFFER, &target, 0, 0, 320, 120);
	struct parts *p = parts_try_get(no);
	p->sp.render(&p->sp);
	gfx_reset_framebuffer(GL_DRAW_FRAMEBUFFER, fbo);
	SDL_Color *pixels = gfx_get_pixels(&target);
	gfx_delete_texture(&target);
	return pixels;
}

int main(void)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	SDL_SetMainReady();
	config.game_name = "Original outlined LevelUp layout regression";
	config.game_dir = "../GameData_iPad";
	config.ain_filename = "dohnadohna.ain";
	config.view_width = 320; config.view_height = 120;
	config.text_x_scale = 1; config.proportional_text = true;
	config.font_paths[0] = config.font_paths[1] = "C:/Windows/Fonts/msyh.ttc";
	use_gbk = true;
	asset_manager_init();
	struct ain_library lib = {.name = "PartsEngine"};
	struct ain program = {.version = 14, .minor_version = 1, .nr_libraries = 1, .libraries = &lib};
	ain = &program; ain_index_functions(ain); heap_init();
	stack = xcalloc(128, sizeof(*stack));
	gfx_init(); gfx_font_init(); SDL_HideWindow(sdl.window); init_libraries();
	struct archive_data *data = activity_load_asset("Scene/60_Battle/Result/BattleResultPlayerView");
	assert(data);
	struct activity *a = activity_read_bytes(data->data, data->size);
	archive_free_data(data); assert(a);
	int text_no = 0, gradient_no = 0;
	struct parts_cp_text *fill = NULL;
	for (int i = 0; i < a->nr_parts; i++) {
		struct parts *p = parts_try_get(a->parts[i].number);
		if (p->sprites[0].type == PARTS_SPRITE_TEXT) {
			struct string *s = parts_text_get(&p->sprites[0].text);
			if (!strcmp(s->text, "LevelUp!!")) text_no = p->no;
			free_string(s);
		} else if (p->sprites[0].type == PARTS_SPRITE_CONSTRUCTION_PROCESS) {
			struct parts_cp_op *op;
			TAILQ_FOREACH(op, &p->sprites[0].cproc.ops, entry) {
				if (op->type == PARTS_CP_ONLY_ALPHA_TEXT && !strcmp(op->text.text->text, "LevelUp!!")) {
					gradient_no = p->no; fill = &op->text;
				}
			}
		}
	}
	assert(text_no && gradient_no && fill);
	struct parts_text *text = &parts_try_get(text_no)->sprites[0].text;
	assert(text->ts.font_spacing == -7 && text->ts.edge_left == 3 && fill->style.font_spacing == -1);
	PE_SetParentPartsNumber(text_no, 0); PE_SetParentPartsNumber(gradient_no, 0);
	PE_SetPos(text_no, 52, 47); PE_SetPos(gradient_no, 50, 50);
	PE_Update(0, true);
	float width = text->lines[0].width, fill_width = gfx_size_text(&fill->style, fill->text->text);
	printf("Original LevelUp!!: edge advance %d; outline %.3f, gradient %.3f; authored spacing -7/+3 edge versus -1/no edge\n",
		gfx_text_advance_edges, width, fill_width);
	SDL_Color *core = render_part(text_no), *mask = render_part(gradient_no);
	int left[2] = {320,320}, right[2] = {-1,-1}, top[2] = {120,120}, bottom[2] = {-1,-1};
	for (int y = 0; y < 120; y++) for (int x = 0; x < 320; x++) {
		bool v[2] = {core[y*320+x].r > 128, mask[y*320+x].a > 128};
		for (int k=0;k<2;k++) if (v[k]) {left[k]=min(left[k],x);right[k]=max(right[k],x);top[k]=min(top[k],y);bottom[k]=max(bottom[k],y);}
	}
	printf("Core bounds [%d,%d,%d,%d], gradient [%d,%d,%d,%d]; surface [%d,%d,%d,%d]\n",left[0],right[0],top[0],bottom[0],left[1],right[1],top[1],bottom[1],text->common.surface_area.x,text->common.surface_area.y,text->common.surface_area.w,text->common.surface_area.h);
	int ink = 0, differences = 0, best = 100000, best_dy = 0;
	for (int dy = -5; dy <= 5; dy++) {
		int delta = 0;
		for (int y = 5; y < 115; y++) for (int x = 0; x < 320; x++) {
			SDL_Color c = core[(y + dy) * 320 + x];
			// Screen rendering preserves prior RGB when transparent glyph quads overlap.
			bool white = c.r > 128 && c.g > 128 && c.b > 128;
			bool filled = mask[y * 320 + x].a > 128;
			delta += white != filled;
			if (dy == 0) ink += filled;
		}
		if (dy == 0) differences = delta;
		if (delta < best) { best = delta; best_dy = dy; }
	}
	printf("GL original paired layers: fill ink %d, differing core pixels %d; best vertical shift %d -> %d\n", ink, differences, best_dy, best);
	bool ok = fabsf(width - fill_width) < 0.01f && ink > 100 && differences == 0;
	struct page *saved = NULL;
	assert(PE_Save(&saved) && PE_Load(&saved));
	PE_Update(0, true);
	SDL_Color *restored = render_part(text_no);
	assert(!memcmp(core, restored, 320*120*4)); free(restored);
	restored = render_part(gradient_no);
	assert(!memcmp(mask, restored, 320*120*4)); free(restored); free_page(saved);
	free(core); free(mask);
	for (int i = 0; i < a->nr_parts; i++) if (parts_try_get(a->parts[i].number)) parts_release(a->parts[i].number);
	activity_free(a); exit_libraries();
	assert(glGetError() == GL_NO_ERROR);
	assert(ok);
	puts("PASS: untouched original LevelUp outline and gradient share glyph origins and width with system fonts");
	return 0;
}
