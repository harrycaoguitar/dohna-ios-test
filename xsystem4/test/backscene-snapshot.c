#define SDL_MAIN_HANDLED
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "system4/ain.h"
#include "system4/string.h"
#include "vm.h"
#include "vm/heap.h"
#include "vm/page.h"
#include "xsystem4.h"
#include "gfx/private.h"
#include "parts.h"
#include "parts/parts_internal.h"

#include "../src/parts/save.c"

enum {SAVE, LOAD, CLEAR, WANT, IS_WANT, FONT, MUL, ALPHA, SHOW, CONTROLLER, NUM_FUNCTIONS};

static int call(int function)
{
	hll_call(0, function, 0, -1);
	return stack_pop().i;
}

static void invoke(int function)
{
	hll_call(0, function, 0, -1);
	assert(stack_ptr == 0);
}

static bool snapshot(int function, int slot)
{
	int refs = heap[slot].ref;
	stack_push(slot);
	bool result = call(function);
	assert(heap[slot].ref == refs && stack_ptr == 0);
	return result;
}

static void set_flag(int function, int no, int value)
{
	stack_push(no); stack_push(value); invoke(function);
}

static void panel(int no, int x, int y, int w, int h, SDL_Color color)
{
	PE_SetPos(no, x, y);
	PE_ClearPartsConstructionProcess(no, 1);
	PE_AddCreateToPartsConstructionProcess(no, w, h, 1);
	PE_AddFillWithAlphaToPartsConstructionProcess(no, 0, 0, w, h,
		color.r, color.g, color.b, color.a, 1);
	assert(PE_BuildPartsConstructionProcess(no, 1));
}

static SDL_Color *pixels(struct parts *parts)
{
	Texture target = {0};
	gfx_init_texture_rgba(&target, config.view_width, config.view_height, (SDL_Color){0,0,0,0});
	GLuint fbo = gfx_set_framebuffer(GL_DRAW_FRAMEBUFFER, &target, 0, 0, target.w, target.h);
	parts->sp.render(&parts->sp);
	gfx_reset_framebuffer(GL_DRAW_FRAMEBUFFER, fbo);
	SDL_Color *result = gfx_get_pixels(&target);
	gfx_delete_texture(&target);
	assert(glGetError() == GL_NO_ERROR);
	return result;
}

static void expect_pixels(struct parts *parts, SDL_Color *expected)
{
	SDL_Color *actual = pixels(parts);
	int mismatches = 0, visible = 0;
	for (int i = 0; i < config.view_width * config.view_height; i++) {
		if (expected[i].a) visible++;
		if (memcmp(&actual[i], &expected[i], sizeof(*actual))) mismatches++;
	}
	printf("GL snapshot original no %d: visible=%d differing=%d\n", parts->no, visible, mismatches);
	assert(visible > 0 && mismatches == 0);
	free(actual);
}

static void check_flat_frame_tree(void)
{
	struct string *nested=make_string("nested",6), *cg=make_string("color",5);
	struct flat_key_data_graphic outer_keys[3]={0}, inner_keys[3]={0};
	for (int i=0;i<3;i++) {
		outer_keys[i]=(struct flat_key_data_graphic){.pos_x=i*4,.alpha=255,.scale_x=1,.scale_y=1,.mul_r=255,.mul_g=255,.mul_b=255};
		inner_keys[i]=(struct flat_key_data_graphic){.pos_y=i*3,.alpha=255,.scale_x=1,.scale_y=1,.mul_r=255,.mul_g=255,.mul_b=255};
	}
	struct flat_timeline outer={.type=FLAT_TIMELINE_GRAPHIC,.library_name=nested,.frame_count=3,.graphic={.count=3,.keys=outer_keys}};
	struct flat_timeline inner={.type=FLAT_TIMELINE_GRAPHIC,.library_name=cg,.frame_count=3,.graphic={.count=3,.keys=inner_keys}};
	struct flat_library libraries[2]={
		{.type=FLAT_LIB_TIMELINE,.name=nested,.timeline={.timelines=&inner,.nr_timelines=1}},
		{.type=FLAT_LIB_CG,.name=cg}
	};
	struct flat definition={.nr_libraries=2,.libraries=libraries,.nr_timelines=1,.timelines=&outer};
	int outer_key=-1, inner_key=-1;
	struct flat_layer_state *inner_children[1]={NULL};
	struct flat_layer_state child={.current_frame=1,.jump_target=-1,.nr_timelines=1,.last_script_keys=&inner_key,.children=inner_children};
	struct flat_layer_state *outer_children[1]={&child};
	struct flat_layer_state original={.current_frame=2,.stopped=true,.jump_target=-1,.nr_timelines=1,.last_script_keys=&outer_key,.children=outer_children};
	struct parts *parts=parts_get(6000);
	struct parts_flat *flat=parts_get_flat(parts,0);
	Texture textures[2]={0};
	gfx_init_texture_rgba(&textures[1],2,2,(SDL_Color){40,200,220,255});
	flat->flat=&definition;flat->textures=textures;flat->nr_libraries=2;flat->root_state=&original;
	SDL_Color *reference=pixels(parts);
	struct iarray_writer writer;
	iarray_init_writer(&writer,"FRT");save_back_flat_state(&writer,&original);
	struct page *image=iarray_to_page(&writer);
	int restored_key=-2;
	struct flat_layer_state *restored_children[1]={NULL};
	struct flat_layer_state restored={.nr_timelines=1,.last_script_keys=&restored_key,.children=restored_children};
	flat->root_state=&restored;
	struct iarray_reader reader;
	assert(iarray_init_reader(&reader,image,"FRT"));
	assert(load_back_flat_state(&reader,flat,&restored,&outer,1,0));
	assert(!reader.error && reader.pos==reader.size && restored.current_frame==2);
	assert(restored.children[0] && restored.children[0]->current_frame==1);
	expect_pixels(parts,reference);
	free(restored.children[0]->children);free(restored.children[0]->last_script_keys);free(restored.children[0]);
	flat->flat=NULL;flat->textures=NULL;flat->root_state=NULL;flat->nr_libraries=0;
	gfx_delete_texture(&textures[1]);
	PE_ReleaseParts(parts->no);
	free(reference);free_page(image);iarray_free_writer(&writer);free_string(nested);free_string(cg);
	puts("PASS: Flat snapshot frame-tree codec restores both parent and nested animation frames with exact GL pixels");
}

int main(void)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	SDL_SetMainReady();
	config.game_name = "BackScene snapshot regression";
	config.game_dir = ".";
	config.view_width = 128;
	config.view_height = 72;
	config.text_x_scale = 1;
	config.font_paths[0] = "C:/Windows/Fonts/arial.ttf";
	config.font_paths[1] = "C:/Windows/Fonts/arial.ttf";
	struct ain_type integer = { .data = AIN_INT };
	struct ain_type array = { .data = AIN_ARRAY, .array_type = &integer };
	struct ain_hll_argument image_arg = { .name = "SaveDataBuffer", .type = { .data = AIN_WRAP, .array_type = &array } };
	struct ain_hll_argument integers[] = {
		{.type={.data=AIN_INT}}, {.type={.data=AIN_INT}}, {.type={.data=AIN_INT}},
		{.type={.data=AIN_INT}}, {.type={.data=AIN_INT}}
	};
	struct ain_hll_argument flag_args[] = {{.type={.data=AIN_INT}}, {.type={.data=AIN_BOOL}}};
	struct ain_hll_function functions[] = {
		{.name="SaveBackScene",.nr_arguments=1,.arguments=&image_arg,.return_type={.data=AIN_BOOL}},
		{.name="LoadBackScene",.nr_arguments=1,.arguments=&image_arg,.return_type={.data=AIN_BOOL}},
		{.name="ClearBackScene"},
		{.name="SetWantSaveBackScene",.nr_arguments=2,.arguments=flag_args},
		{.name="IsWantSaveBackScene",.nr_arguments=1,.arguments=integers,.return_type={.data=AIN_BOOL}},
		{.name="SetFontColorForBackScene",.nr_arguments=5,.arguments=integers},
		{.name="SetMulColorForBackScene",.nr_arguments=4,.arguments=integers},
		{.name="SetAlphaForBackScene",.nr_arguments=2,.arguments=integers},
		{.name="SetShowForBackScene",.nr_arguments=2,.arguments=flag_args},
		{.name="AddController",.nr_arguments=1,.arguments=integers,.return_type={.data=AIN_INT}}
	};
	struct ain_library library = {.name="PartsEngine",.nr_functions=NUM_FUNCTIONS,.functions=functions};
	struct ain program = {.version=14,.minor_version=1,.nr_libraries=1,.libraries=&library};
	ain = &program;
	ain_index_functions(&program);
	gfx_init();
	gfx_font_init();
	SDL_HideWindow(sdl.window);
	while (glGetError() != GL_NO_ERROR) {}
	stack = calloc(256, sizeof(*stack));
	assert(stack);
	heap_init();
	init_libraries();
	for (int i = 0; i < NUM_FUNCTIONS; i++) {
		if (!library_function_exists(0, i)) fprintf(stderr,"MISSING: PartsEngine.%s\n",functions[i].name);
		assert(library_function_exists(0, i));
	}
	check_flat_frame_tree();
	int first = heap_alloc_page(NULL), second = heap_alloc_page(NULL);
	assert(!snapshot(LOAD, first));
	assert(snapshot(SAVE, first) && snapshot(LOAD, first));
	invoke(CLEAR);
	const int root=5000, box=5001, text=5002, excluded=5003, ancestor=5004, child=5005, clip=5006, clipped=5007;
	PE_SetPos(root, 4, 3);
	panel(box, 2, 2, 12, 10, (SDL_Color){220,30,20,255});
	PE_SetParentPartsNumber(box, root);
	PE_SetPos(text, 19, 1);
	PE_SetParentPartsNumber(text, root);
	struct string *label = make_string("Hi",2);
	PE_SetFont(text,0,18,255,255,255,0,0,0,0,0,1);
	PE_SetText(text,label,1);
	free_string(label);
	panel(excluded, 80, 0, 10, 10, (SDL_Color){255,0,255,255});
	set_flag(WANT, excluded, false);
	panel(ancestor, 5, 31, 12, 10, (SDL_Color){255,255,0,255});
	set_flag(WANT, ancestor, false);
	panel(child, 2, 1, 9, 8, (SDL_Color){10,20,230,255});
	PE_SetParentPartsNumber(child, ancestor);
	panel(clip, 54, 7, 8, 8, (SDL_Color){0,0,0,128});
	set_flag(WANT, clip, false);
	panel(clipped, 54, 7, 12, 12, (SDL_Color){180,60,30,255});
	PE_SetPartsAlphaClipperPartsNumber(clipped, clip);
	PE_SetEventID(box, 173, 9004);
	PE_SetEnableInputProcess(box, false);
	parts_set_global_pos((Point){2,1});
	PE_Update(0,true);
	struct parts *front_box=parts_try_get(box), *front_text=parts_try_get(text), *front_root=parts_try_get(root);
	GLuint front_texture=front_box->sprites[0].common.texture.handle;
	SDL_Color *box_reference=pixels(front_box), *text_reference=pixels(front_text);
	SDL_Color *child_reference=pixels(parts_try_get(child)), *clip_reference=pixels(parts_try_get(clipped));
	assert(snapshot(SAVE, first));
	struct page *image=heap_get_page(first);
	struct page *image_copy=copy_page(image);
	panel(box,2,2,12,10,(SDL_Color){10,210,40,255});
	PE_SetPartsFontColor(text,20,220,30,1);
	panel(clip,54,7,8,8,(SDL_Color){0,0,0,0});
	parts_set_global_pos((Point){47,12});
	PE_Update(0,true);
	SDL_Color *second_reference=pixels(front_box);
	assert(snapshot(SAVE, second));
	struct parts_controller_stack front_controllers=ctrl_stack;
	assert(snapshot(LOAD, first));
	assert(parts_try_get(box)==front_box && parts_try_get(root)==front_root && parts_try_get(text)==front_text);
	assert(!memcmp(&ctrl_stack,&front_controllers,sizeof(ctrl_stack)));
	assert(parts_get_global_pos().x==47 && parts_get_global_pos().y==12);
	assert(PE_GetDelegateIndex(box)==173 && front_box->unique_id==9004 && !PE_IsEnableInputProcess(box));
	assert(parts_back_scene_get(box) && parts_back_scene_get(box)!=front_box);
	assert(!parts_back_scene_get(excluded));
	assert(parts_back_scene_get(child)->parent==parts_back_scene_get(ancestor));
	assert(parts_back_scene_get(clip) && !parts_back_scene_get(clip)->want_save_back_scene);
	expect_pixels(parts_back_scene_get(box),box_reference);
	expect_pixels(parts_back_scene_get(text),text_reference);
	expect_pixels(parts_back_scene_get(child),child_reference);
	expect_pixels(parts_back_scene_get(clipped),clip_reference);
	assert(parts_back_scene_get(box)->sp.z < front_box->sp.z);
	Texture composed={0};
	gfx_init_texture_rgba(&composed,config.view_width,config.view_height,(SDL_Color){0,0,0,0});
	GLuint composed_fbo=gfx_set_framebuffer(GL_DRAW_FRAMEBUFFER,&composed,0,0,composed.w,composed.h);
	scene_render();
	gfx_reset_framebuffer(GL_DRAW_FRAMEBUFFER,composed_fbo);
	SDL_Color *composed_pixels=gfx_get_pixels(&composed);
	int background_pixel=-1, foreground_pixel=-1;
	for (int i=0;i<config.view_width*config.view_height;i++) {
		if (box_reference[i].a==255) background_pixel=i;
		if (second_reference[i].a==255) foreground_pixel=i;
	}
	assert(background_pixel>=0 && foreground_pixel>=0 && background_pixel!=foreground_pixel);
	assert(!memcmp(&composed_pixels[background_pixel],&box_reference[background_pixel],sizeof(SDL_Color)));
	assert(!memcmp(&composed_pixels[foreground_pixel],&second_reference[foreground_pixel],sizeof(SDL_Color)));
	free(composed_pixels);gfx_delete_texture(&composed);
	assert(parts_try_get(box)==front_box && parts_get_global_pos().x==47);
	puts("PASS: independent original-number snapshot preserves pixels, parent transforms, clipping dependencies and foreground identities");
	PE_ReleaseMessage();
	parts_msg_push(parts_back_scene_get(box),PARTS_MSG_MOUSE_CLICK,"");
	assert(PE_GetMessagePartsNumber()==0 && PE_GetMessageDelegateIndex()==-1);
	parts_msg_push(front_box,PARTS_MSG_MOUSE_CLICK,"");
	assert(PE_GetMessageDelegateIndex()==173 && PE_GetMessageUniqueID()==9004);
	PE_PopMessage();
	stack_push(text);stack_push(230);stack_push(15);stack_push(30);stack_push(1);invoke(FONT);
	assert(parts_back_scene_get(text)->sprites[0].text.ts.color.r==230);
	assert(front_text->sprites[0].text.ts.color.r==20);
	stack_push(root);stack_push(70);stack_push(100);stack_push(130);invoke(MUL);
	set_flag(ALPHA,root,127);
	assert(parts_back_scene_get(box)->global.alpha==127 && front_box->global.alpha==255);
	assert(parts_back_scene_get(box)->global.multiply_color.r==70 && front_box->global.multiply_color.r==255);
	set_flag(SHOW,root,false);
	assert(!parts_back_scene_get(box)->global.show && front_box->global.show);
	set_flag(SHOW,root,true);
	PE_SetFontColorForBackScene(-123,1,2,3,1);
	PE_SetShowForBackScene(-123,false);
	assert(!parts_try_get(-123) && !parts_back_scene_get(-123));
	for (int i=0;i<image->nr_vars;i++) assert(image->values[i].i==image_copy->values[i].i);
	puts("PASS: font/multiply/alpha/show edits use the background namespace; background messages never enter the foreground queue");
	struct parts *old_back=parts_back_scene_get(box);
	const int invalid_codec_fields[]={14,16,18,20};
	for (unsigned i=0;i<sizeof(invalid_codec_fields)/sizeof(*invalid_codec_fields);i++) {
		struct page *bad=copy_page(image);
		bad->values[invalid_codec_fields[i]].i=-1;
		bad->values[8].i=back_scene_crc(bad);
		int slot=heap_alloc_page(bad);
		assert(!snapshot(LOAD,slot));
		assert(parts_back_scene_get(box)==old_back && parts_try_get(box)==front_box);
		heap_unref(slot);
	}
	for (int cut=0;cut<image->nr_vars;cut++) {
		struct page *bad=alloc_page(ARRAY_PAGE,AIN_ARRAY_INT,cut);bad->array.rank=1;
		memcpy(bad->values,image->values,cut*sizeof(*bad->values));
		int slot=heap_alloc_page(bad);
		assert(!snapshot(LOAD,slot));
		assert(parts_back_scene_get(box)==old_back && parts_try_get(box)==front_box);
		heap_unref(slot);
	}
	struct page *damaged=copy_page(image);damaged->values[damaged->nr_vars-1].i^=1;
	int damaged_slot=heap_alloc_page(damaged);assert(!snapshot(LOAD,damaged_slot));heap_unref(damaged_slot);
	struct page *wrong=alloc_page(ARRAY_PAGE,AIN_ARRAY_FLOAT,0);wrong->array.rank=1;
	int wrong_slot=heap_alloc_page(wrong);assert(!snapshot(LOAD,wrong_slot) && !snapshot(SAVE,wrong_slot));heap_unref(wrong_slot);
	assert(snapshot(LOAD,second));expect_pixels(parts_back_scene_get(box),second_reference);
	for (int i=0;i<8;i++) {assert(snapshot(LOAD,first));assert(snapshot(LOAD,second));}
	GLuint back_texture=parts_back_scene_get(box)->sprites[0].common.texture.handle;
	front_texture=front_box->sprites[0].common.texture.handle;
	invoke(CLEAR);
	assert(!parts_back_scene_get(box) && !glIsTexture(back_texture) && glIsTexture(front_texture));
	assert(parts_try_get(box)==front_box && !memcmp(&ctrl_stack,&front_controllers,sizeof(ctrl_stack)));
	puts("PASS: invalid snapshots retain both scenes; switching snapshots and Clear release only background textures");
	struct page *full=NULL;
	assert(PE_Save(&full));
	assert(snapshot(LOAD,first));
	assert(PE_Load(&full));
	assert(!parts_back_scene_get(box));
	assert(!PE_IsWantSaveBackScene(excluded) && !PE_IsWantSaveBackScene(ancestor));
	assert(PE_GetDelegateIndex(box)==173 && !PE_IsEnableInputProcess(box));
	free_page(full);
	assert(snapshot(LOAD,first));
	back_texture=parts_back_scene_get(box)->sprites[0].common.texture.handle;
	exit_libraries();
	assert(!parts_back_scene_get(box) && !glIsTexture(back_texture));
	free_page(image_copy);
	heap_unref(first);heap_unref(second);
	for (size_t i=1;i<heap_size;i++) assert(heap[i].ref==0);
	free(box_reference);free(text_reference);free(child_reference);free(clip_reference);free(second_reference);
	assert(glGetError()==GL_NO_ERROR);
	puts("PASS: ordinary Save/Load retains capture flags and callbacks; ModuleFini clears background resources and VM owners balance");
	return 0;
}
