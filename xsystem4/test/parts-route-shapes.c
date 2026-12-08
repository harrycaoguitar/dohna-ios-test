#define SDL_MAIN_HANDLED
#include <assert.h>
#include <math.h>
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
#ifndef ROUTE_CONSTRUCTION_SOURCE
#define ROUTE_CONSTRUCTION_SOURCE "../src/parts/construction.c"
#endif
#include ROUTE_CONSTRUCTION_SOURCE
#ifndef ROUTE_HLL_SOURCE
#define ROUTE_HLL_SOURCE "../src/hll/PartsEngine.c"
#endif
#include ROUTE_HLL_SOURCE
#ifndef ROUTE_SAVE_SOURCE
#define ROUTE_SAVE_SOURCE "../src/parts/save.c"
#endif
#include ROUTE_SAVE_SOURCE

enum {ADD,BUILD};
static int ints_slot,floats_slot,strings_slot,positions_slot;

static void add(int no,const int values[40],const int *coords,unsigned count)
{
	struct page *ints=heap_get_page(ints_slot);
	for(int i=0;i<40;i++)ints->values[i].i=values[i];
	free_page(heap_get_page(positions_slot));
	heap_set_page(positions_slot,alloc_page(ARRAY_PAGE,AIN_ARRAY_INT,count));
	struct page *positions=heap_get_page(positions_slot);positions->array.rank=1;
	for(unsigned i=0;i<count;i++)positions->values[i].i=coords[i];
	stack_push(no);stack_push(ints_slot);stack_push(floats_slot);
	stack_push(strings_slot);stack_push(positions_slot);stack_push(1);
	hll_call(0,ADD,0,-1);
	assert(stack_ptr==0 && heap[positions_slot].ref==1);
	// HLL ArrayPos is borrowed. Deferred operations must own their own coordinates.
	for(unsigned i=0;i<count;i++)positions->values[i].i=999;
}

static bool build(int no)
{
	stack_push(no);stack_push(1);hll_call(0,BUILD,0,-1);
	int result=stack_pop().i;assert(stack_ptr==0);return result;
}

static void canvas(int no,SDL_Color color)
{
	int values[40]={0};values[10]=32;values[11]=24;add(no,values,NULL,0);
	memset(values,0,sizeof(values));values[0]=6;values[30]=1;
	values[12]=color.r;values[13]=color.g;values[14]=color.b;values[15]=color.a;
	add(no,values,NULL,0);
}

static void polygon(int no,const int *coords,unsigned count,SDL_Color color,int round,int angle)
{
	int values[40]={0};values[0]=97;values[12]=color.r;values[13]=color.g;
	values[14]=color.b;values[15]=color.a;values[36]=round;values[37]=angle;
	add(no,values,coords,count);
}

static void circle(int no,int x,int y,int radius,SDL_Color color)
{
	int values[40]={0};values[0]=106;values[6]=x;values[7]=y;
	values[32]=values[33]=radius;values[12]=color.r;values[13]=color.g;
	values[14]=color.b;values[15]=color.a;add(no,values,NULL,0);
}

static Texture *texture(int no){return &parts_try_get(no)->sprites[0].common.texture;}
static SDL_Color over(SDL_Color src,SDL_Color dst)
{
	float a=src.a/255.f;
	return (SDL_Color){lroundf(src.r*a+dst.r*(1-a)),lroundf(src.g*a+dst.g*(1-a)),
		lroundf(src.b*a+dst.b*(1-a)),lroundf(src.a+dst.a*(1-a))};
}
static void color_near(SDL_Color got,SDL_Color wanted)
{
	const uint8_t *a=(const uint8_t *)&got,*b=(const uint8_t *)&wanted;
	for(int i=0;i<4;i++)assert(abs(a[i]-b[i])<=1);
}

static void check_geometry_and_snapshots(void)
{
	int no=71001;
	SDL_Color base={40,80,120,64},red={220,60,30,128},green={20,220,90,200};
	canvas(no,base);
	polygon(no,(int[]){4,5,21,5,21,12,4,12},8,red,0,0);
	circle(no,25,16,5,green);assert(build(no));
	SDL_Color *pixels=gfx_get_pixels(texture(no));
	int changed=0;
	for(int y=0;y<24;y++)for(int x=0;x<32;x++) {
		SDL_Color wanted=base;
		if(x>=4 && x<21 && y>=5 && y<12)wanted=over(red,wanted);
		if((x+0.5-25)*(x+0.5-25)+(y+0.5-16)*(y+0.5-16)<=25)wanted=over(green,wanted);
		color_near(pixels[y*32+x],wanted);
		if(memcmp(&pixels[y*32+x],&base,4))changed++;
	}
	printf("GL actual HLL raw97+106 changed=%d polygonRGBA=%u,%u,%u,%u; ArrayPos copied\n",
		changed,pixels[6*32+6].r,pixels[6*32+6].g,pixels[6*32+6].b,pixels[6*32+6].a);
	assert(changed>100);
	struct page *saved=NULL;assert(PE_Save(&saved));assert(saved->values[4].i==CURRENT_SAVE_VERSION);
	assert(PE_Load(&saved));SDL_Color *loaded=gfx_get_pixels(texture(no));
	assert(!memcmp(pixels,loaded,32*24*4));free(loaded);
	struct page *back=NULL;assert(PE_SaveBackScene(&back));assert(PE_LoadBackScene(&back));
	struct parts *background=parts_back_scene_get(no);assert(background);
	loaded=gfx_get_pixels(&background->sprites[0].common.texture);
	assert(!memcmp(pixels,loaded,32*24*4));free(loaded);
	PE_ClearBackScene();free_page(back);free_page(saved);free(pixels);PE_ReleaseParts(no);
	puts("PASS: all 768 pixels match source-over reference; Save/Load and independent BackScene replay exact");
}

static void check_rounded_route_and_clipping(void)
{
	int no=71002;
	canvas(no,(SDL_Color){0,0,0,0});
	SDL_Color white={255,255,255,255};
	polygon(no,(int[]){3,7,25,7,25,13,3,13},8,white,0,0);
	circle(no,3,10,3,white);circle(no,25,10,3,white);assert(build(no));
	SDL_Color *pixels=gfx_get_pixels(texture(no));
	int covered=0;
	for(int x=0;x<28;x++){assert(pixels[10*32+x].a==255);covered++;}
	assert(pixels[0].a==0 && pixels[23*32+31].a==0);
	free(pixels);PE_ReleaseParts(no);
	canvas(no,(SDL_Color){0,0,0,0});
	polygon(no,(int[]){-4,-4,12,-4,12,4,4,4,4,12,-4,12},12,white,0,0);
	circle(no,31,23,3,white);assert(build(no));pixels=gfx_get_pixels(texture(no));
	assert(pixels[0].a==255 && pixels[2*32+8].a==255 && pixels[8*32+2].a==255);
	assert(pixels[8*32+8].a==0 && pixels[23*32+31].a==255);
	free(pixels);PE_ReleaseParts(no);
	printf("PASS: AIN rounded-route triple command connected %d center pixels; concave polygon/clipped circle retained\n",covered);
}

static void check_codec_validation(void)
{
	struct parts_cp_op op={.type=PARTS_CP_POLYGON_ALPHA_BLEND,
		.polygon={.count=3,.points=(Point[]){{1,1},{6,1},{1,6}},.color={10,20,30,128}}};
	struct iarray_writer writer;iarray_init_writer(&writer,"CP");
	unsigned start=iarray_writer_pos(&writer);save_parts_cp_op(&writer,&op);
	struct page *image=iarray_to_page(&writer);struct iarray_reader reader;
	assert(iarray_init_reader(&reader,image,"CP"));
	struct parts_cp_op *copy=load_parts_cp_op(&reader,16);
	assert(copy && copy->polygon.count==3 && copy->polygon.points!=op.polygon.points && !reader.error);
	parts_cp_op_free(copy);
	assert(iarray_init_reader(&reader,image,"CP"));assert(!load_parts_cp_op(&reader,15) && reader.error);
	int counts[]={-1,0,2,PARTS_MAX_POLYGON_POINTS+1,INT_MAX};
	for(unsigned i=0;i<sizeof(counts)/sizeof(*counts);i++) {
		image->values[start+1].i=counts[i];assert(iarray_init_reader(&reader,image,"CP"));
		assert(!load_parts_cp_op(&reader,16) && reader.error);
	}
	image->values[start+1].i=3;
	image->values[start+2+6].i=256;assert(iarray_init_reader(&reader,image,"CP"));
	assert(!load_parts_cp_op(&reader,16) && reader.error);
	image->values[start+2+6].i=10;
	image->nr_vars--;assert(iarray_init_reader(&reader,image,"CP"));
	assert(!load_parts_cp_op(&reader,16) && reader.error);image->nr_vars++;
	free_page(image);iarray_free_writer(&writer);
	int no=71003;canvas(no,(SDL_Color){0});
	polygon(no,(int[]){1,1,5,1,1,5},6,(SDL_Color){255,255,255,255},1,0);
	assert(!build(no));PE_ReleaseParts(no);
	canvas(no,(SDL_Color){0});polygon(no,(int[]){1,1,5},3,(SDL_Color){255,255,255,255},0,0);
	assert(!build(no));PE_ReleaseParts(no);
	canvas(no,(SDL_Color){30,50,70,90});assert(build(no));
	PE_SetComponentReverseTB(no,true);
	struct page *legacy=NULL;assert(PE_Save(&legacy));
	// The v15 fixture retains reverse_tb, without reverse_lr or wheelable.
	legacy->nr_vars -= 2 + (CURRENT_SAVE_VERSION >= 22) + (CURRENT_SAVE_VERSION >= 24) + 3 * (CURRENT_SAVE_VERSION >= 26);
	legacy->values[4].i=15;
	struct iarray_reader legacy_reader;assert(iarray_init_reader(&legacy_reader,legacy,"XPE"));
	assert(iarray_read(&legacy_reader)==15 && parts_engine_load(&legacy_reader,15,false));
	assert(!legacy_reader.error && legacy_reader.pos==legacy_reader.size && PE_IsComponentReverseTB(no));
	free_page(legacy);PE_ReleaseParts(no);
	puts("PASS: polygon deep codec, old v15 prefix/ReverseTB, wrong-version/count/RGBA/truncation rejection and unsupported flag diagnostics");
}

int main(void)
{
	setvbuf(stdout,NULL,_IONBF,0);SDL_SetMainReady();
	config.game_name="Route polygon/circle regression";config.game_dir=".";
	config.view_width=64;config.view_height=32;config.text_x_scale=1;
	config.font_paths[0]=config.font_paths[1]="C:/Windows/Fonts/arial.ttf";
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
	for(int i=0;i<2;i++)strings->values[i].i=heap_alloc_string(make_string("",0));
	strings_slot=heap_alloc_page(strings);positions_slot=heap_alloc_page(NULL);
	check_geometry_and_snapshots();check_rounded_route_and_clipping();check_codec_validation();
	heap_unref(ints_slot);heap_unref(floats_slot);heap_unref(strings_slot);heap_unref(positions_slot);
	for(size_t i=1;i<heap_size;i++)assert(heap[i].ref==0);
	exit_libraries();assert(glGetError()==GL_NO_ERROR);
	puts("PASS: normal raw97/106 routes/nodes, RGBA composition, copied ArrayPos ownership and snapshot compatibility");
	return 0;
}
