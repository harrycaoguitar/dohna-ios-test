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
#include "parts/parts_internal.h"
#ifndef FOOTER_ACTIVITY_SOURCE
#define FOOTER_ACTIVITY_SOURCE "../src/parts/activity.c"
#endif
#include FOOTER_ACTIVITY_SOURCE
#include "../src/parts/save.c"

static const char footer_path[]="Scene/00_Component/Common/Footer/Footer";
static const char sample[]="\xb2\xbf\xbc\xfe\xce\xc4\xb1\xbe";
static struct activity *read_raw_resource(const char *path)
{
	struct archive_data *data=activity_load_asset(path);assert(data);
	struct activity *a=activity_read_bytes(data->data,data->size);
	archive_free_data(data);assert(a);return a;
}
static struct activity *read_raw_footer(void){return read_raw_resource(footer_path);}
static void destroy_raw(struct activity *a)
{
	for(int i=0;i<a->nr_parts;i++)if(parts_try_get(a->parts[i].number))parts_release(a->parts[i].number);
	activity_free(a);
}
static void expect_text(int no,const char *wanted)
{
	struct string *text=PE_GetText(no,1);assert(!strcmp(text->text,wanted));free_string(text);
}
static SDL_Color *render_specific_part(struct parts *part,int *ink)
{
	Texture target={0};gfx_init_texture_rgba(&target,1280,720,(SDL_Color){0});
	GLuint fbo=gfx_set_framebuffer(GL_DRAW_FRAMEBUFFER,&target,0,0,target.w,target.h);
	assert(part);
	part->sp.render(&part->sp);
	gfx_reset_framebuffer(GL_DRAW_FRAMEBUFFER,fbo);
	SDL_Color *data=gfx_get_pixels(&target);gfx_delete_texture(&target);
	*ink=0;for(int i=0;i<1280*720;i++)if(data[i].a)(*ink)++;
	assert(glGetError()==GL_NO_ERROR);return data;
}
static SDL_Color *render_part(int no,int *ink)
{
	return render_specific_part(parts_try_get(no),ink);
}
static void set_text_hll(int no,const char *text)
{
	stack_push(no);stack_push(heap_alloc_string(cstr_to_string(text)));stack_push(1);
	hll_call(0,0,0,-1);assert(stack_pop().i && stack_ptr==0);
}
static void check_identity_guards(void)
{
	struct activity *raw=read_raw_footer();int first=activity_part_number(raw,"Text1");
	expect_text(first,sample);
	pactex_hide_preview_parts(raw,"Scene/90_System/Tutorial/SceneTutorial");
	expect_text(first,sample);
	pactex_hide_preview_parts(raw,"Other/Footer");expect_text(first,sample);
	struct string *custom=cstr_to_string("Keep authored footer");PE_SetText(first,custom,1);free_string(custom);
	pactex_hide_preview_parts(raw,footer_path);expect_text(first,"Keep authored footer");
	custom=cstr_to_string(sample);PE_SetText(first,custom,1);free_string(custom);
	pactex_hide_preview_parts(raw,"Scene\\00_Component\\Common\\Footer\\Footer.pactex");
	expect_text(first,"");destroy_raw(raw);
	const char *button_path="Scene/00_Component/Common/Footer/FooterButton";
	raw=read_raw_resource(button_path);first=activity_part_number(raw,"Text");
	struct string *button_sample=PE_GetText(first,1);assert(button_sample->size>0);
	pactex_hide_preview_parts(raw,button_path);expect_text(first,button_sample->text);
	free_string(button_sample);destroy_raw(raw);
	puts("PASS: exact full resource identity and sample string required; other templates/custom Footer text preserved");
}

static void check_tutorial_footer_configuration(void)
{
	const char *path="Scene/90_System/Tutorial/SceneTutorial";
	struct activity *a=read_raw_resource(path);int host=0;
	for(int i=0;i<a->nr_parts;i++) {
		struct parts *p=parts_try_get(a->parts[i].number);
		if(p->user_component_name && !strcmp(p->user_component_name->text,"Fotter")) {assert(!host && !p->nr_uc_data);host=p->no;}
	}
	assert(host);int prev=activity_part_number(a,"ButtonPrev"),next=activity_part_number(a,"ButtonNext"),close=activity_part_number(a,"ButtonClose");
	assert(prev && next && close);
	struct string *key=cstr_to_string("Button");
	pactex_hide_preview_parts(a,"Other/SceneTutorial");assert(!parts_try_get(host)->nr_uc_data);
	pactex_hide_preview_parts(a,path);struct string *value=PE_GetUserComponentData(host,key);
	assert(!strcmp(value->text,",,,") && parts_try_get(host)->local.show);free_string(value);
	for(int i=0;i<3;i++) {
		struct string *textkey=cstr_to_string("Text");value=PE_GetUserComponentData((int[]){prev,next,close}[i],textkey);
		assert(value->size>0 && parts_try_get((int[]){prev,next,close}[i])->local.show);free_string(value);free_string(textkey);
	}
	struct string *custom=cstr_to_string("Custom action");PE_SetUserComponentData(host,key,custom);free_string(custom);
	pactex_hide_preview_parts(a,path);value=PE_GetUserComponentData(host,key);assert(!strcmp(value->text,"Custom action"));free_string(value);free_string(key);
	destroy_raw(a);
	puts("PASS: original single-page tutorial gets four empty Footer script slots; bar and separate navigation retained, custom/wrong-path values preserved");
}
int main(void)
{
	setvbuf(stdout,NULL,_IONBF,0);SDL_SetMainReady();
	config.game_name="Footer resource defaults regression";
	config.game_dir="../GameData_iPad";config.ain_filename="dohnadohna.ain";
	config.view_width=1280;config.view_height=720;config.text_x_scale=1;
	config.font_paths[0]=config.font_paths[1]="C:/Windows/Fonts/msyh.ttc";
	config.proportional_text=true;use_gbk=true;asset_manager_init();
	struct ain_hll_argument args[]={{.type={.data=AIN_INT}},{.type={.data=AIN_STRING}},{.type={.data=AIN_INT}}};
	struct ain_hll_function function={.name="Parts_SetText",.nr_arguments=3,.arguments=args,.return_type={.data=AIN_BOOL}};
	struct ain_library library={.name="PartsEngine",.nr_functions=1,.functions=&function};
	struct ain program={.version=14,.minor_version=1,.nr_libraries=1,.libraries=&library};
	ain=&program;ain_index_functions(ain);heap_init();stack=xcalloc(128,sizeof(*stack));
	gfx_init();gfx_font_init();SDL_HideWindow(sdl.window);while(glGetError()!=GL_NO_ERROR){}
	init_libraries();
	struct activity *raw=read_raw_footer();int original[2]={activity_part_number(raw,"Text1"),activity_part_number(raw,"Text2")};
	struct text_style styles[2];int widths[2],heights[2],alpha[2];
	for(int i=0;i<2;i++){
		expect_text(original[i],sample);struct parts *part=parts_try_get(original[i]);
		styles[i]=part->sprites[0].text.ts;styles[i].font_size=NULL;
		widths[i]=part->sprites[0].common.w;heights[i]=part->sprites[0].common.h;alpha[i]=part->local.alpha;
	}
	destroy_raw(raw);
	struct string *tag=cstr_to_string("footer-regression"),*path=cstr_to_string(footer_path);
	assert(PE_activity_read_file(tag,path));free_string(path);
	struct activity *live=activity_get(tag->text);assert(live);
	int ids[2]={activity_part_number(live,"Text1"),activity_part_number(live,"Text2")};
	for(int i=0;i<2;i++){
		expect_text(ids[i],"");struct parts *part=parts_try_get(ids[i]);
		struct text_style actual=part->sprites[0].text.ts;actual.font_size=NULL;
		assert(!memcmp(&actual,&styles[i],sizeof(actual)));
		assert(part->sprites[0].common.w==widths[i] && part->sprites[0].common.h==heights[i]);
		assert(part->local.show && part->local.alpha==alpha[i]);
	}
	PE_Update(0,true);
	int ink;SDL_Color *pixels=render_part(ids[0],&ink);assert(ink==0);free(pixels);
	set_text_hll(ids[0],"Footer runtime text");expect_text(ids[0],"Footer runtime text");
	PE_Update(0,true);
	pixels=render_part(ids[0],&ink);printf("GL real Footer initial empty -> actual HLL SetText ink=%d\n",ink);assert(ink>100);
	struct page *saved=NULL;assert(PE_Save(&saved) && PE_Load(&saved));
	PE_Update(0,true);
	SDL_Color *loaded=render_part(ids[0],&ink);
	int differences=0;for(int i=0;i<1280*720;i++)if(memcmp(&pixels[i],&loaded[i],4))differences++;
	printf("GL Save/Load Footer text ink=%d differing=%d\n",ink,differences);
	assert(!memcmp(pixels,loaded,1280*720*4));free(loaded);
	struct page *back=NULL;assert(PE_SaveBackScene(&back) && PE_LoadBackScene(&back));
	assert(parts_back_scene_get(ids[0]));
	loaded=render_specific_part(parts_back_scene_get(ids[0]),&ink);
	assert(!memcmp(pixels,loaded,1280*720*4));free(loaded);
	struct string *restored=parts_text_get(&parts_back_scene_get(ids[0])->sprites[0].text);
	assert(!strcmp(restored->text,"Footer runtime text"));free_string(restored);
	PE_ClearBackScene();free_page(back);free_page(saved);free(pixels);
	struct page *erased=NULL;assert(PE_ReleaseActivity(tag,&erased));free_page(erased);free_string(tag);
	check_identity_guards();
	check_tutorial_footer_configuration();
	tag=cstr_to_string("tutorial-regression");path=cstr_to_string("Scene/90_System/Tutorial/SceneTutorial");
	assert(PE_activity_read_file(tag,path));free_string(path);live=activity_get(tag->text);int footers=0;
	for(int i=0;i<live->nr_parts;i++){
		struct string *name=PE_GetUserComponentName(live->parts[i].number);
		if(!strcmp(name->text,"Fotter"))footers++;
		free_string(name);
	}
	assert(footers==1);erased=NULL;assert(PE_ReleaseActivity(tag,&erased));free_page(erased);free_string(tag);
	exit_libraries();assert(glGetError()==GL_NO_ERROR);
	puts("PASS: untouched real Footer/SceneTutorial assets; empty initial samples, preserved style/dimensions/show, live text GL and persistence/BackScene");
	return 0;
}
