#define SDL_MAIN_HANDLED
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "system4/ain.h"
#include "system4/string.h"
#include "system4/utfsjis.h"
#include "vm.h"
#include "vm/heap.h"
#include "vm/page.h"
#include "xsystem4.h"
#include "gfx/private.h"
#include "parts/parts_internal.h"
#ifndef HISTORY_CONSTRUCTION_SOURCE
#define HISTORY_CONSTRUCTION_SOURCE "../src/parts/construction.c"
#endif
#include HISTORY_CONSTRUCTION_SOURCE
#ifndef HISTORY_HLL_SOURCE
#define HISTORY_HLL_SOURCE "../src/hll/PartsEngine.c"
#endif
#include HISTORY_HLL_SOURCE
#ifndef HISTORY_SAVE_SOURCE
#define HISTORY_SAVE_SOURCE "../src/parts/save.c"
#endif
#include HISTORY_SAVE_SOURCE

enum{ADD,BUILD,LINE_SPACE,ADD_CHILD};
static int ints_slot,floats_slot,strings_slot,positions_slot;
static char sample[]="\xd6\xd0\nE";
static void add(int no,const int values[40])
{
	for(int i=0;i<40;i++)heap_get_page(ints_slot)->values[i].i=values[i];
	stack_push(no);stack_push(ints_slot);stack_push(floats_slot);
	stack_push(strings_slot);stack_push(positions_slot);stack_push(1);
	hll_call(0,ADD,0,-1);assert(stack_ptr==0);
}
static void build(int no)
{
	stack_push(no);stack_push(1);hll_call(0,BUILD,0,-1);assert(stack_pop().i && stack_ptr==0);
}
static Texture *texture(int no){return &parts_try_get(no)->sprites[0].common.texture;}
static void canvas(int no,SDL_Color color)
{
	int values[40]={0};values[10]=96;values[11]=96;add(no,values);
	memset(values,0,sizeof(values));values[0]=6;values[30]=1;
	values[12]=color.r;values[13]=color.g;values[14]=color.b;values[15]=color.a;add(no,values);
}
static void text_command(int no,int command,float edge)
{
	int values[40]={0};values[0]=command;values[6]=7;values[7]=5;
	values[20]=-2;values[21]=7;values[23]=24;
	values[24]=230;values[25]=160;values[26]=90;
	heap_get_page(floats_slot)->values[1].f=edge;add(no,values);
}
static int line_space(int no,int state)
{
	stack_push(no);stack_push(state);hll_call(0,LINE_SPACE,0,-1);
	int result=stack_pop().i;assert(stack_ptr==0);return result;
}
static void child_hll(int parent,int child)
{
	stack_push(parent);stack_push(child);hll_call(0,ADD_CHILD,0,-1);assert(stack_ptr==0);
}
static void check_text_pixels(void)
{
	int colored=75001,mask=75002;
	SDL_Color base={40,80,120,64};
	canvas(colored,base);text_command(colored,23,0);build(colored);
	canvas(mask,(SDL_Color){0});text_command(mask,24,0);build(mask);
	SDL_Color *pixels=gfx_get_pixels(texture(colored)),*coverage=gfx_get_pixels(texture(mask));
	int ink=0,soft=0;
	for(int i=0;i<96*96;i++){
		int a=coverage[i].a;float rate=a/255.f;
		int expected[4]={lroundf(230*rate+base.r*(1-rate)),lroundf(160*rate+base.g*(1-rate)),
			lroundf(90*rate+base.b*(1-rate)),max(a,base.a)};
		const uint8_t *got=(const uint8_t *)&pixels[i];
		for(int c=0;c<4;c++)assert(abs(got[c]-expected[c])<=1);
		if(a)ink++;
		if(a>0 && a<255)soft++;
	}
	printf("GL real HLL raw23 multiline: glyph pixels=%d soft=%d, all9216 RGBA pixels match RGB blend/alpha MAX\n",ink,soft);
	assert(ink>100 && soft>30);free(coverage);
	struct page *saved=NULL;assert(PE_Save(&saved));assert(saved->values[4].i==CURRENT_SAVE_VERSION);
	assert(PE_Load(&saved));SDL_Color *loaded=gfx_get_pixels(texture(colored));
	assert(!memcmp(pixels,loaded,96*96*4));free(loaded);
	struct page *back=NULL;assert(PE_SaveBackScene(&back) && PE_LoadBackScene(&back));
	struct parts *background=parts_back_scene_get(colored);assert(background);
	loaded=gfx_get_pixels(&background->sprites[0].common.texture);assert(!memcmp(pixels,loaded,96*96*4));
	free(pixels);free(loaded);free_page(saved);free_page(back);PE_ClearBackScene();
	PE_ReleaseParts(colored);PE_ReleaseParts(mask);
	canvas(colored,(SDL_Color){0});text_command(colored,23,2);build(colored);
	pixels=gfx_get_pixels(texture(colored));int outlined=0;
	for(int i=0;i<96*96;i++)if(pixels[i].a)outlined++;
	assert(outlined>ink);free(pixels);PE_ReleaseParts(colored);
	puts("PASS: outlined AlphaBlendText remains visible on transparent canvas; Save/Load and BackScene replay exact");
}
static void check_part_interfaces(void)
{
	int parent=75003,child=75004;
	PE_SetPos(parent,20,10);PE_SetPos(child,5,4);
	struct string *text=cstr_to_string("History child");PE_SetText(child,text,1);free_string(text);
	PE_SetTextLineSpace(child,13,1);assert(line_space(child,1)==13);
	PE_SetTextLineSpace(child,-2,1);assert(line_space(child,1)==-2);
	assert(line_space(child,0)==0 && line_space(child,99)==0 && line_space(79999,1)==0 && !parts_try_get(79999));
	PE_SetEventID(child,173,2222);child_hll(parent,child);PE_UpdateComponent(0);
	struct parts *c=parts_try_get(child),*p=parts_try_get(parent);
	assert(c->parent==p && PE_GetParentPartsNumber(child)==parent);
	assert(c->global.pos.x==25 && c->global.pos.y==14 && c->local.pos.x==5 && c->local.pos.y==4);
	assert(PE_IsCursorIn(child,26,15,1));
	assert(PE_GetDelegateIndex(child)==173 && c->unique_id==2222);
	PE_SetShow(parent,false);PE_UpdateComponent(0);assert(!parts_is_visible(c));
	PE_SetShow(parent,true);PE_SetAlpha(parent,128);PE_UpdateComponent(0);
	assert(parts_is_visible(c) && c->global.alpha==128 && c->local.alpha==255);
	struct page *saved=NULL;assert(PE_Save(&saved) && PE_Load(&saved));
	PE_UpdateComponent(0);c=parts_try_get(child);p=parts_try_get(parent);
	assert(c->parent==p && line_space(child,1)==-2 && PE_GetDelegateIndex(child)==173 && c->unique_id==2222);
	struct page *back=NULL;assert(PE_SaveBackScene(&back) && PE_LoadBackScene(&back));
	assert(parts_back_scene_get(child)->parent==parts_back_scene_get(parent));
	assert(parts_back_scene_get(child)->sprites[0].text.line_space==-2);
	PE_ClearBackScene();free_page(back);free_page(saved);PE_ReleaseParts(child);PE_ReleaseParts(parent);
	puts("PASS: true HLL LineSpace and AddChild preserve local/global coordinates, parent visibility/alpha/input geometry, callback identity and snapshot hierarchy");
}
static void check_old_version(void)
{
	int no=75005;canvas(no,(SDL_Color){1,2,3,4});build(no);
	struct page *saved=NULL;assert(PE_Save(&saved));saved->values[4].i=19;
	saved->nr_vars -= (CURRENT_SAVE_VERSION >= 22) + (CURRENT_SAVE_VERSION >= 24) + 3 * (CURRENT_SAVE_VERSION >= 26); // no message-window metadata in v19
	struct iarray_reader reader;assert(iarray_init_reader(&reader,saved,"XPE"));
	assert(iarray_read(&reader)==19 && parts_engine_load(&reader,19,false) && reader.pos==reader.size && !reader.error);
	free_page(saved);PE_ReleaseParts(no);
	struct parts_cp_op op={.type=PARTS_CP_ALPHA_BLEND_TEXT,.text={.text=cstr_to_string("AB"),
		.style={.face=0,.size=24,.scale_x=1,.space_scale_x=1}}};
	struct iarray_writer writer;iarray_init_writer(&writer,"HT");save_parts_cp_op(&writer,&op);
	struct page *image=iarray_to_page(&writer);assert(iarray_init_reader(&reader,image,"HT"));
	assert(!load_parts_cp_op(&reader,19) && reader.error);
	free_string(op.text.text);free_page(image);iarray_free_writer(&writer);
	puts("PASS: exact v19 layout accepted, appended raw23 operation requires v20");
}
int main(void)
{
	setvbuf(stdout,NULL,_IONBF,0);SDL_SetMainReady();
	config.game_name="History display HLL regression";config.game_dir=".";
	config.view_width=128;config.view_height=128;config.text_x_scale=1;
	config.font_paths[0]=config.font_paths[1]="C:/Windows/Fonts/msyh.ttc";
	config.proportional_text=true;use_gbk=true;
	struct ain_type integer={.data=AIN_INT},floating={.data=AIN_FLOAT},string={.data=AIN_STRING};
	struct ain_type ia={.data=AIN_ARRAY,.array_type=&integer},fa={.data=AIN_ARRAY,.array_type=&floating},sa={.data=AIN_ARRAY,.array_type=&string};
	struct ain_hll_argument add_args[]={{.type={.data=AIN_INT}},{.type={.data=AIN_WRAP,.array_type=&ia}},
		{.type={.data=AIN_WRAP,.array_type=&fa}},{.type={.data=AIN_WRAP,.array_type=&sa}},
		{.type={.data=AIN_WRAP,.array_type=&ia}},{.type={.data=AIN_INT}}};
	struct ain_hll_argument pair[]={{.type={.data=AIN_INT}},{.type={.data=AIN_INT}}};
	struct ain_hll_function functions[]={{.name="AddPartsConstructionProcess",.nr_arguments=6,.arguments=add_args},
		{.name="Parts_BuildPartsConstructionProcess",.nr_arguments=2,.arguments=pair,.return_type={.data=AIN_BOOL}},
		{.name="Parts_GetTextLineSpace",.nr_arguments=2,.arguments=pair,.return_type={.data=AIN_INT}},
		{.name="AddChild",.nr_arguments=2,.arguments=pair}};
	struct ain_library library={.name="PartsEngine",.nr_functions=4,.functions=functions};
	struct ain program={.version=14,.minor_version=1,.nr_libraries=1,.libraries=&library};
	ain=&program;ain_index_functions(ain);heap_init();stack=xcalloc(256,sizeof(*stack));
	gfx_init();gfx_font_init();SDL_HideWindow(sdl.window);while(glGetError()!=GL_NO_ERROR){}
	init_libraries();
	ints_slot=heap_alloc_page(alloc_page(ARRAY_PAGE,AIN_ARRAY_INT,40));
	floats_slot=heap_alloc_page(alloc_page(ARRAY_PAGE,AIN_ARRAY_FLOAT,2));
	struct page *strings=alloc_page(ARRAY_PAGE,AIN_ARRAY_STRING,2);
	strings->values[0].i=heap_alloc_string(cstr_to_string(sample));strings->values[1].i=heap_alloc_string(cstr_to_string(""));
	strings_slot=heap_alloc_page(strings);positions_slot=heap_alloc_page(NULL);
	check_text_pixels();check_part_interfaces();check_old_version();
	heap_unref(ints_slot);heap_unref(floats_slot);heap_unref(strings_slot);heap_unref(positions_slot);
	for(size_t i=1;i<heap_size;i++)assert(heap[i].ref==0);
	exit_libraries();assert(glGetError()==GL_NO_ERROR);
	puts("PASS: history display raw23/getter/parent APIs through real HLL, GL and persistent snapshots");
	return 0;
}
