#define SDL_MAIN_HANDLED
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "system4/ain.h"
#include "vm.h"
#include "vm/heap.h"
#include "vm/page.h"
#include "xsystem4.h"
#include "gfx/private.h"
#include "parts/parts_internal.h"
#ifndef PANEL_PARTS_SOURCE
#define PANEL_PARTS_SOURCE "../src/parts/parts.c"
#endif
#include PANEL_PARTS_SOURCE

static void size(int no, int w, int h)
{
	stack_push(no); stack_push(w); stack_push(h);
	hll_call(0, 0, 0, -1);
	assert(stack_ptr == 0);
}

static void color(int no, SDL_Color c)
{
	stack_push(no); stack_push((int)c.r); stack_push((int)c.g); stack_push((int)c.b); stack_push((int)c.a);
	hll_call(0, 1, 0, -1);
	assert(stack_ptr == 0);
}

static bool pixels_match(int no, int w, int h, SDL_Color c)
{
	struct parts *p = parts_try_get(no);
	Texture *t = &p->sprites[0].common.texture;
	assert(t->w == w && t->h == h);
	SDL_Color *pixels = gfx_get_pixels(t);
	bool ok = true;
	for (int i = 0; i < w * h; i++) {
		if (memcmp(&pixels[i], &c, sizeof(c))) {
			fprintf(stdout, "Panel %d %dx%d pixel%d actual=(%u,%u,%u,%u) expected=(%u,%u,%u,%u)\n",
				no,w,h,i,pixels[i].r,pixels[i].g,pixels[i].b,pixels[i].a,c.r,c.g,c.b,c.a);
			ok = false;
			break;
		}
	}
	free(pixels);
	assert(glGetError() == GL_NO_ERROR);
	return ok;
}

static void gradation(int no, int edge, int length)
{
	stack_push(no); stack_push(length); hll_call(0,2+edge,0,-1); assert(!stack_ptr);
}

static void check_gradation_pixels(int no, int w, int h, SDL_Color base, const int sizes[4])
{
	Texture *texture = &parts_try_get(no)->sprites[0].common.texture;
	assert(texture->w == w && texture->h == h);
	SDL_Color *pixels = gfx_get_pixels(texture);
	for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
		float expected = base.a;
		float distance[] = {y+0.5f,h-y-0.5f,x+0.5f,w-x-0.5f};
		for (int edge = 0; edge < 4; edge++)
			if (sizes[edge] > 0) expected *= fminf(1,distance[edge]/sizes[edge]);
		SDL_Color p = pixels[y*w+x];
		if (p.r!=base.r || p.g!=base.g || p.b!=base.b || abs(p.a-lroundf(expected))>2) {
			printf("Panel gradient pixel%d,%d RGBA%u,%u,%u,%u expected alpha%.2f\n",x,y,p.r,p.g,p.b,p.a,expected);
			assert(false);
		}
	}
	free(pixels);
}

static void check_panel_gradation(void)
{
	const int no=9200; SDL_Color base={255,0,186,201}; int lengths[]={3,4,2,5};
	size(no,17,13); color(no,base);
	for (int edge=0;edge<4;edge++) gradation(no,edge,lengths[edge]);
	check_gradation_pixels(no,17,13,base,lengths);
	gradation(no,0,3); check_gradation_pixels(no,17,13,base,lengths);
	lengths[0]=0; gradation(no,0,0); check_gradation_pixels(no,17,13,base,lengths);
	lengths[0]=4; gradation(no,0,4);
	base=(SDL_Color){17,83,149,93}; color(no,base);
	check_gradation_pixels(no,17,13,base,lengths);
	size(no,7,5); check_gradation_pixels(no,7,5,base,lengths);
	size(no,33,27); check_gradation_pixels(no,33,27,base,lengths);
	struct page *saved=NULL,*back=NULL; assert(PE_Save(&saved) && PE_SaveBackScene(&back));
	gradation(no,1,0); assert(PE_Load(&saved));
	check_gradation_pixels(no,33,27,base,lengths);
	color(no,(SDL_Color){1,2,3,255}); assert(PE_LoadBackScene(&back));
	parts_context_enter(back_scene); check_gradation_pixels(no,33,27,base,lengths); parts_context_leave(back_scene);
	PE_ClearBackScene(); free_page(saved); free_page(back);
	color(no,base); size(no,13,9); check_gradation_pixels(no,13,9,base,lengths);
	PE_ReleaseParts(no);
	puts("PASS: registered panel edge fades match CPU alpha reference, preserve RGB and survive repeat/remove, overlapping edges, resize, recolor, Save/BackScene");
}

int main(void)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	SDL_SetMainReady();
	config.game_name = "Panel size regression";
	config.game_dir = ".";
	config.view_width = 96; config.view_height = 64;
	struct ain_hll_argument args[5] = {0};
	for (int i = 0; i < 5; i++) args[i].type.data = AIN_INT;
	struct ain_hll_function functions[] = {
		{ .name = "SetPanelSize", .nr_arguments = 3, .arguments = args },
		{ .name = "SetPanelColor", .nr_arguments = 5, .arguments = args },
		{ .name = "SetPanelAlphaGradationTop", .nr_arguments = 2, .arguments = args },
		{ .name = "SetPanelAlphaGradationBottom", .nr_arguments = 2, .arguments = args },
		{ .name = "SetPanelAlphaGradationLeft", .nr_arguments = 2, .arguments = args },
		{ .name = "SetPanelAlphaGradationRight", .nr_arguments = 2, .arguments = args },
	};
	struct ain_library library = { .name = "PartsEngine", .nr_functions = 6, .functions = functions };
	struct ain program = { .version = 14, .minor_version = 1, .nr_libraries = 1, .libraries = &library };
	ain = &program;
	ain_index_functions(ain);
	gfx_init(); SDL_HideWindow(sdl.window);
	while (glGetError() != GL_NO_ERROR) {}
	heap_init(); stack = calloc(128, sizeof(*stack)); assert(stack);
	PE_enable_multi_controller(); init_libraries();
	assert(library_function_exists(0,0) && library_function_exists(0,1));
	for(int i=2;i<6;i++) assert(library_function_exists(0,i));
	const int no = 9100;
	// Exactly the loaded StripDialogBase Panel representation: create + white fill.
	PE_SetPos(no, 0, 0);
	PE_AddCreateToPartsConstructionProcess(no, 32, 8, 1);
	PE_AddFillWithAlphaToPartsConstructionProcess(no, 0, 0, 32, 8, 255,255,255,255,1);
	assert(PE_BuildPartsConstructionProcess(no,1));
	assert(pixels_match(no,32,8,(SDL_Color){255,255,255,255}));
	size(no,32,20);
	assert(pixels_match(no,32,20,(SDL_Color){255,255,255,255}));
	puts("PASS: registered SetPanelSize preserves a loaded StripDialogBase white background");
	SDL_Color tinted = {17,83,149,93};
	color(no,tinted);
	assert(pixels_match(no,32,20,tinted));
	size(no,7,3);
	assert(pixels_match(no,7,3,tinted));
	size(no,45,22);
	assert(pixels_match(no,45,22,tinted));
	size(no,0,22);
	assert(pixels_match(no,45,22,tinted));
	for (int i = 0; i < 25; i++) {
		size(no,8+i,4+i);
		assert(pixels_match(no,8+i,4+i,tinted));
	}
	puts("PASS: growing, shrinking, repeated and invalid sizes preserve nonzero RGBA including alpha93");
	struct page *saved=NULL;
	assert(PE_Save(&saved));
	color(no,(SDL_Color){255,0,0,255});
	assert(PE_Load(&saved));
	size(no,13,9);
	assert(pixels_match(no,13,9,tinted));
	free_page(saved);
	struct page *back=NULL;
	assert(PE_SaveBackScene(&back) && PE_LoadBackScene(&back));
	struct parts *back_panel=parts_back_scene_get(no);
	assert(back_panel);
	SDL_Color *back_pixels=gfx_get_pixels(&back_panel->sprites[0].common.texture);
	for (int i=0;i<13*9;i++) assert(!memcmp(&back_pixels[i],&tinted,sizeof(tinted)));
	free(back_pixels); free_page(back); PE_ClearBackScene();
	puts("PASS: native Save/Load and independent BackScene retain the panel RGBA for subsequent resize");
	size(9101,6,5);
	assert(pixels_match(9101,6,5,(SDL_Color){0,0,0,255}));
	color(9102,(SDL_Color){7,11,19,0});
	size(9102,4,2);
	assert(pixels_match(9102,4,2,(SDL_Color){7,11,19,0}));
	puts("PASS: first initialization retains default opaque black and color-before-size retains transparent RGB");
	PE_ReleaseAllParts(); check_panel_gradation(); free(stack);
	assert(glGetError() == GL_NO_ERROR);
	return 0;
}
