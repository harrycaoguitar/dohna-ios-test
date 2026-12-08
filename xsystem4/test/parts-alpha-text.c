#define SDL_MAIN_HANDLED
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "system4/ain.h"
#include "system4/ex.h"
#include "system4/archive.h"
#include "system4/string.h"
#include "vm.h"
#include "vm/heap.h"
#include "vm/page.h"
#include "xsystem4.h"
#include "gfx/private.h"
#include "parts/parts_internal.h"
#ifndef ALPHA_TEXT_CONSTRUCTION_SOURCE
#define ALPHA_TEXT_CONSTRUCTION_SOURCE "../src/parts/construction.c"
#endif
#include ALPHA_TEXT_CONSTRUCTION_SOURCE
#include "../src/hll/PartsEngine.c"
#ifndef ALPHA_TEXT_ACTIVITY_SOURCE
#define ALPHA_TEXT_ACTIVITY_SOURCE "../src/parts/activity.c"
#endif
#include ALPHA_TEXT_ACTIVITY_SOURCE
#ifndef ALPHA_TEXT_SAVE_SOURCE
#define ALPHA_TEXT_SAVE_SOURCE "../src/parts/save.c"
#endif
#include ALPHA_TEXT_SAVE_SOURCE

enum{ADD,BUILD};
static int ints_slot,floats_slot,strings_slot,positions_slot;
static char sample[]="\xd6\xd0\xce\xc4MEN";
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
	int values[40]={0};values[10]=240;values[11]=96;add(no,values);
	memset(values,0,sizeof(values));values[0]=6;values[30]=1;
	values[12]=color.r;values[13]=color.g;values[14]=color.b;values[15]=color.a;add(no,values);
}
static void alpha_text(int no,float bold,float edge)
{
	int values[40]={0};values[0]=24;values[6]=8;values[7]=6;
	values[20]=-2;values[21]=5;values[23]=24;
	heap_get_page(floats_slot)->values[0].f=bold;
	heap_get_page(floats_slot)->values[1].f=edge;
	add(no,values);
}
static void check_rgb_and_mask(void)
{
	SDL_Color base={41,83,127,0};int no=73001;
	canvas(no,base);alpha_text(no,0.3f,2);build(no);
	SDL_Color *pixels=gfx_get_pixels(texture(no));
	int ink=0,soft=0;
	for(int i=0;i<240*96;i++){
		assert(pixels[i].r==base.r && pixels[i].g==base.g && pixels[i].b==base.b);
		if(pixels[i].a)ink++;
		if(pixels[i].a>0 && pixels[i].a<255)soft++;
	}
	printf("GL actual HLL raw24 font24 mixed negative spacing: alpha pixels=%d antialiased=%d RGB untouched\n",ink,soft);
	assert(ink>500 && soft>50 && ink<240*96/2);
	assert(pixels[95*240+239].a==0);
	free(pixels);
	struct page *saved=NULL;assert(PE_Save(&saved));assert(saved->values[4].i==CURRENT_SAVE_VERSION);
	SDL_Color *before=gfx_get_pixels(texture(no));
	assert(PE_Load(&saved));pixels=gfx_get_pixels(texture(no));assert(!memcmp(before,pixels,240*96*4));free(pixels);
	struct page *back=NULL;assert(PE_SaveBackScene(&back) && PE_LoadBackScene(&back));
	struct parts *background=parts_back_scene_get(no);assert(background);
	pixels=gfx_get_pixels(&background->sprites[0].common.texture);assert(!memcmp(before,pixels,240*96*4));
	free(pixels);free(before);free_page(saved);free_page(back);PE_ClearBackScene();PE_ReleaseParts(no);
	puts("PASS: alpha-only font mask preserves RGB and Save/Load/BackScene raster replay exact");
}
static struct ex_tree *find_name(struct ex_tree *tree,const char *name)
{
	if(tree->name && !strcmp(tree->name->text,name))return tree;
	if(!tree->is_leaf)for(unsigned i=0;i<tree->nr_children;i++){
		struct ex_tree *found=find_name(&tree->children[i],name);if(found)return found;
	}
	return NULL;
}
static struct ex_tree *find_construction(struct ex_tree *tree)
{
	if(tree->is_leaf)return NULL;
	if(tree->nr_children==3 && tree->children[1].is_leaf &&
			tree->children[1].leaf.value.type==EX_LIST && !tree->children[2].is_leaf)
		return tree;
	for(unsigned i=0;i<tree->nr_children;i++){
		struct ex_tree *found=find_construction(&tree->children[i]);if(found)return found;
	}
	return NULL;
}
static void check_original_achievement_template(void)
{
	struct archive_data *data=activity_load_asset("Scene/81_Bonus/Achievement/SceneAchievementNotify");
	assert(data);
	struct ex *ex=ex_read(data->data,data->size);archive_free_data(data);assert(ex && ex->nr_blocks);
	struct ex_tree *caption=find_name(ex->blocks[0].val.tree,"CaptionGrd");assert(caption);
	struct ex_tree *state=find_construction(caption);assert(state);
	int no=73002;pactex_apply_construction(no,state,1);
	Texture *t=texture(no);assert(t->w==331 && t->h==58);
	SDL_Color *pixels=gfx_get_pixels(t);
	int ink=0,yellow=0,red=0;
	for(int y=0;y<t->h;y++)for(int x=0;x<t->w;x++){
		SDL_Color p=pixels[y*t->w+x];if(!p.a)continue;
		ink++;assert(p.r>200 && p.b>=60 && p.b<=92);
		if(p.g>150)yellow++;
		if(p.g<150)red++;
	}
	printf("GL original CaptionGrd 331x58 [raw0,5,24,9]: visible=%d yellow=%d red=%d\n",ink,yellow,red);
	assert(ink>1000 && yellow>100 && red>100);
	struct page *saved=NULL;assert(PE_Save(&saved));assert(PE_Load(&saved));
	SDL_Color *loaded=gfx_get_pixels(texture(no));assert(!memcmp(pixels,loaded,331*58*4));free(loaded);
	free(pixels);free_page(saved);PE_ReleaseParts(no);ex_free(ex);
	puts("PASS: unmodified original achievement template generates visible yellow/red gradient glyphs and exact save replay");
}
static void check_old_codec(void)
{
	int no=73003;canvas(no,(SDL_Color){10,20,30,40});build(no);
	struct page *saved=NULL;assert(PE_Save(&saved));
	// The one-part v16 fixture predates reverse_lr (v18) and wheelable (v19).
	saved->nr_vars -= 2 + (CURRENT_SAVE_VERSION >= 22) + (CURRENT_SAVE_VERSION >= 24) + 3 * (CURRENT_SAVE_VERSION >= 26);
	saved->values[4].i=16;
	struct iarray_reader legacy_reader;assert(iarray_init_reader(&legacy_reader,saved,"XPE"));
	assert(iarray_read(&legacy_reader)==16 && parts_engine_load(&legacy_reader,16,false));
	assert(!legacy_reader.error && legacy_reader.pos==legacy_reader.size);
	free_page(saved);PE_ReleaseParts(no);
	struct parts_cp_op op={.type=PARTS_CP_ONLY_ALPHA_TEXT,.text={.text=cstr_to_string("AB"),
		.style={.face=0,.size=24,.scale_x=1,.space_scale_x=1}}};
	struct iarray_writer writer;iarray_init_writer(&writer,"AT");save_parts_cp_op(&writer,&op);
	struct page *image=iarray_to_page(&writer);struct iarray_reader reader;
	assert(iarray_init_reader(&reader,image,"AT"));assert(!load_parts_cp_op(&reader,16) && reader.error);
	assert(iarray_init_reader(&reader,image,"AT"));struct parts_cp_op *copy=load_parts_cp_op(&reader,CURRENT_SAVE_VERSION);
	assert(copy && copy->type==PARTS_CP_ONLY_ALPHA_TEXT && !reader.error);parts_cp_op_free(copy);
	free_string(op.text.text);free_page(image);iarray_free_writer(&writer);
	puts("PASS: v16 snapshots remain readable; appended alpha-text op requires v17");
}
int main(int argc,char **argv)
{
	(void)argv;
	setvbuf(stdout,NULL,_IONBF,0);SDL_SetMainReady();
	config.game_name="OnlyAlphaText original template regression";
	config.game_dir="../GameData_iPad";config.ain_filename="dohnadohna.ain";
	config.view_width=480;config.view_height=120;config.text_x_scale=1;
	config.font_paths[0]=config.font_paths[1]="C:/Windows/Fonts/msyh.ttc";
	config.proportional_text=true;use_gbk=true;asset_manager_init();
	struct ain_type integer={.data=AIN_INT},floating={.data=AIN_FLOAT},string={.data=AIN_STRING};
	struct ain_type ia={.data=AIN_ARRAY,.array_type=&integer},fa={.data=AIN_ARRAY,.array_type=&floating},sa={.data=AIN_ARRAY,.array_type=&string};
	struct ain_hll_argument args[]={{.type={.data=AIN_INT}},{.type={.data=AIN_WRAP,.array_type=&ia}},
		{.type={.data=AIN_WRAP,.array_type=&fa}},{.type={.data=AIN_WRAP,.array_type=&sa}},
		{.type={.data=AIN_WRAP,.array_type=&ia}},{.type={.data=AIN_INT}}};
	struct ain_hll_argument pair[]={{.type={.data=AIN_INT}},{.type={.data=AIN_INT}}};
	struct ain_hll_function functions[]={{.name="AddPartsConstructionProcess",.nr_arguments=6,.arguments=args},
		{.name="Parts_BuildPartsConstructionProcess",.nr_arguments=2,.arguments=pair,.return_type={.data=AIN_BOOL}}};
	struct ain_library library={.name="PartsEngine",.nr_functions=2,.functions=functions};
	struct ain program={.version=14,.minor_version=1,.nr_libraries=1,.libraries=&library};
	ain=&program;ain_index_functions(ain);heap_init();stack=xcalloc(256,sizeof(*stack));
	gfx_init();gfx_font_init();SDL_HideWindow(sdl.window);while(glGetError()!=GL_NO_ERROR){}
	init_libraries();
	ints_slot=heap_alloc_page(alloc_page(ARRAY_PAGE,AIN_ARRAY_INT,40));
	floats_slot=heap_alloc_page(alloc_page(ARRAY_PAGE,AIN_ARRAY_FLOAT,2));
	struct page *strings=alloc_page(ARRAY_PAGE,AIN_ARRAY_STRING,2);
	strings->values[0].i=heap_alloc_string(cstr_to_string(sample));
	strings->values[1].i=heap_alloc_string(cstr_to_string(""));
	strings_slot=heap_alloc_page(strings);positions_slot=heap_alloc_page(NULL);
	if(argc>1)check_original_achievement_template();
	check_rgb_and_mask();
	if(argc==1)check_original_achievement_template();
	check_old_codec();
	heap_unref(ints_slot);heap_unref(floats_slot);heap_unref(strings_slot);heap_unref(positions_slot);
	for(size_t i=1;i<heap_size;i++)assert(heap[i].ref==0);
	exit_libraries();assert(glGetError()==GL_NO_ERROR);
	puts("PASS: raw24 actual HLL/style alpha preserves RGB; original Pactex gradient visible; persistence/BackScene/old-codec compatibility");
	return 0;
}
