#define SDL_MAIN_HANDLED
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "system4/ain.h"
#include "system4/string.h"
#include "system4/ex.h"
#include "system4/afa.h"
#include "vm.h"
#include "vm/heap.h"
#include "vm/page.h"
#include "xsystem4.h"
#include "gfx/private.h"
#include "parts/parts_internal.h"

#ifndef SHAPES_CONSTRUCTION_SOURCE
#define SHAPES_CONSTRUCTION_SOURCE "../src/parts/construction.c"
#endif
#include SHAPES_CONSTRUCTION_SOURCE
#ifndef SHAPES_HLL_SOURCE
#define SHAPES_HLL_SOURCE "../src/hll/PartsEngine.c"
#endif
#include SHAPES_HLL_SOURCE
#ifndef SHAPES_ACTIVITY_SOURCE
#define SHAPES_ACTIVITY_SOURCE "../src/parts/activity.c"
#endif
#include SHAPES_ACTIVITY_SOURCE
#ifndef SHAPES_SAVE_SOURCE
#define SHAPES_SAVE_SOURCE "../src/parts/save.c"
#endif
#include SHAPES_SAVE_SOURCE

enum {ADD, BUILD};
static int ints_slot, floats_slot, strings_slot, positions_slot;

static void add_hll(int part, const int values[40], bool legacy)
{
	struct page *ints=heap_get_page(ints_slot);
	memset(ints->values,0,40*sizeof(*ints->values));
	for (int i=0;i<40;i++) ints->values[i].i=values[i];
	ints->nr_vars=legacy?30:40;
	stack_push(part);stack_push(ints_slot);stack_push(floats_slot);
	stack_push(strings_slot);stack_push(positions_slot);stack_push(1);
	hll_call(0,ADD,0,-1);
	assert(stack_ptr==0 && heap[ints_slot].ref==1 && heap[floats_slot].ref==1);
	ints->nr_vars=40;
}

static void build_hll(int part)
{
	stack_push(part);stack_push(1);hll_call(0,BUILD,0,-1);
	assert(stack_pop().i && stack_ptr==0);
}

static void start_hll(int part, int w, int h, SDL_Color color)
{
	int values[40]={0};values[0]=0;values[10]=w;values[11]=h;add_hll(part,values,false);
	memset(values,0,sizeof(values));values[0]=6;values[12]=color.r;values[13]=color.g;
	values[14]=color.b;values[15]=color.a;values[30]=1;add_hll(part,values,false);
}

static void circle_hll(int part, int command, int x, int y, int radius, int alpha, int width)
{
	int values[40]={0};values[0]=command;values[6]=x;values[7]=y;
	values[15]=alpha;values[32]=radius;values[33]=radius;values[34]=width;
	add_hll(part,values,false);
}

static void gradation_hll(int part, int x, int y, int w, int h, SDL_Color top, SDL_Color bottom,
		bool full, bool legacy)
{
	int values[40]={0};values[0]=9;values[6]=x;values[7]=y;values[10]=w;values[11]=h;
	values[12]=top.r;values[13]=top.g;values[14]=top.b;
	values[16]=bottom.r;values[17]=bottom.g;values[18]=bottom.b;
	values[legacy?29:30]=full;add_hll(part,values,legacy);
}

static Texture *texture(int part)
{
	return &parts_try_get(part)->sprites[0].common.texture;
}

static void expect_rgb(SDL_Color value, SDL_Color expected)
{
	assert(value.r==expected.r && value.g==expected.g && value.b==expected.b);
}

static void check_circle(int command, int x, int y, int radius, int alpha, int width)
{
	int no=PE_GetFreeNumber();SDL_Color base={41,83,127,19};
	start_hll(no,16,14,base);circle_hll(no,command,x,y,radius,alpha,width);build_hll(no);
	SDL_Color *pixels=gfx_get_pixels(texture(no));int changed=0;
	for (int i=0;i<16*14;i++) {
		expect_rgb(pixels[i],base);
		assert(pixels[i].a==base.a || pixels[i].a==alpha);
		if (pixels[i].a==alpha) changed++;
	}
	printf("raw%d circle r%d width%d: alpha pixels=%d\n",command,radius,width,changed);
	assert(changed>0 && changed<16*14);
	assert(pixels[13*16+15].a==base.a);
	if (x>=radius && y>=radius) assert(pixels[0].a==base.a);
	if (command==52) {
		assert(pixels[y*16+x].a==base.a);
		assert(pixels[y*16+x+radius-1].a==alpha);
	} else {
		assert(pixels[y*16+x].a==alpha);
	}
	free(pixels);PE_ReleaseParts(no);
}

static void check_gradation(bool full, bool legacy)
{
	int no=PE_GetFreeNumber();SDL_Color top={250,190,30,0},bottom={20,40,240,0};
	start_hll(no,8,8,(SDL_Color){10,20,30,0});
	circle_hll(no,102,4,4,3,173,0);build_hll(no);
	SDL_Color *before=gfx_get_pixels(texture(no));
	gradation_hll(no,2,1,4,5,top,bottom,full,legacy);build_hll(no);
	SDL_Color *after=gfx_get_pixels(texture(no));int changed=0;
	for (int y=0;y<8;y++) for (int x=0;x<8;x++) {
		int i=y*8+x;assert(before[i].a==after[i].a);
		bool inside=full || (x>=2 && x<6 && y>=1 && y<6);
		if (!inside) {assert(!memcmp(&before[i],&after[i],sizeof(SDL_Color)));continue;}
		float rate=(y-(full?0:1)+0.5f)/(full?8:5);
		int expected[]={lroundf(top.r+(bottom.r-top.r)*rate),lroundf(top.g+(bottom.g-top.g)*rate),lroundf(top.b+(bottom.b-top.b)*rate)};
		assert(abs(after[i].r-expected[0])<=1 && abs(after[i].g-expected[1])<=1 && abs(after[i].b-expected[2])<=1);
		changed++;
	}
	printf("RGB gradient full=%d legacy=%d: checked=%d, alpha retained\n",full,legacy,changed);
	free(before);free(after);PE_ReleaseParts(no);
}

static void node_branch(struct ex_tree *node, const char *name, int count)
{
	*node=(struct ex_tree){.name=cstr_to_string(name),.nr_children=count};
	node->children=calloc(count,sizeof(*node->children));assert(node->children);
}

static void node_int(struct ex_tree *node, const char *name, int value)
{
	*node=(struct ex_tree){.name=cstr_to_string(name),.is_leaf=true,.leaf.value={.type=EX_INT,.i=value}};
}

static void node_list(struct ex_tree *node, const char *name, const int *values, int count)
{
	*node=(struct ex_tree){.name=cstr_to_string(name),.is_leaf=true,.leaf.value.type=EX_LIST};
	struct ex_list *list=calloc(1,sizeof(*list));assert(list);node->leaf.value.list=list;
	list->nr_items=count;list->items=calloc(count,sizeof(*list->items));assert(list->items);
	for (int i=0;i<count;i++) list->items[i].value=(struct ex_value){.type=EX_INT,.i=values[i]};
}

static void node_free(struct ex_tree *node)
{
	if (!node->is_leaf) {
		for (unsigned i=0;i<node->nr_children;i++) node_free(&node->children[i]);
		free(node->children);
	} else if (node->leaf.value.type==EX_LIST) {
		free(node->leaf.value.list->items);free(node->leaf.value.list);
	}
	free_string(node->name);
}

static void step(struct ex_tree *node, int command, int x, int y, int w, int h,
		SDL_Color first, SDL_Color second, int radius, int width, bool full)
{
	node_branch(node,"step",7);
	/* Deliberately reorder fields: production Pactex decoding is name based. */
	node_list(&node->children[0],"\xc9\xab\xa3\xb2",(int[]){second.r,second.g,second.b,second.a},4);
	node_int(&node->children[1],"\xa5\xb3\xa5\xde\xa5\xf3\xa5\xc9",command);
	node_list(&node->children[2],"\xb0\xeb\xbe\xb6",(int[]){radius,radius},2);
	node_int(&node->children[3],"\xc8\xab\xcc\xe5",full);
	node_list(&node->children[4],"\xcf\xc8\xbe\xd8\xd0\xce",(int[]){x,y,0,0,w,h},6);
	node_int(&node->children[5],"\xcf\xdf\xa4\xce\xb7\xf9",width);
	node_list(&node->children[6],"\xc9\xab\xa3\xb1",(int[]){first.r,first.g,first.b,first.a},4);
}

static void compare_textures(Texture *a, Texture *b)
{
	assert(a->w==b->w && a->h==b->h);
	void *first=gfx_get_pixels(a), *second=gfx_get_pixels(b);
	assert(!memcmp(first,second,a->w*a->h*sizeof(SDL_Color)));free(first);free(second);
}

static void check_pactex_and_replay(void)
{
	SDL_Color base={31,73,119,19},top={255,255,64,0},bottom={255,64,64,0};
	int hll=PE_GetFreeNumber(),pact=PE_GetFreeNumber();
	start_hll(hll,16,14,base);circle_hll(hll,102,5,6,3,128,0);
	circle_hll(hll,52,11,6,2,255,2);gradation_hll(hll,0,0,0,0,top,bottom,true,false);build_hll(hll);
	struct ex_tree tree;node_branch(&tree,"construction",3);
	node_int(&tree.children[0],"type",0);
	node_list(&tree.children[1],"surface",(int[]){0,0,0,0},4);
	node_branch(&tree.children[2],"steps",5);
	step(&tree.children[2].children[0],0,0,0,16,14,(SDL_Color){0},(SDL_Color){0},0,0,false);
	step(&tree.children[2].children[1],6,0,0,0,0,base,(SDL_Color){0},0,0,true);
	step(&tree.children[2].children[2],102,5,6,0,0,(SDL_Color){0,0,0,128},(SDL_Color){0},3,0,false);
	step(&tree.children[2].children[3],52,11,6,0,0,(SDL_Color){0,0,0,255},(SDL_Color){0},2,2,false);
	step(&tree.children[2].children[4],9,0,0,0,0,top,bottom,0,0,true);
	pactex_apply_construction(pact,&tree,1);node_free(&tree);
	compare_textures(texture(hll),texture(pact));
	Texture reference={0};SDL_Color *pixels=gfx_get_pixels(texture(hll));
	gfx_init_texture_with_pixels(&reference,16,14,pixels);free(pixels);
	struct page *saved=NULL;assert(PE_Save(&saved));assert(saved->values[4].i==CURRENT_SAVE_VERSION);
	assert(PE_Load(&saved));compare_textures(texture(hll),&reference);compare_textures(texture(pact),&reference);
	struct page *back=NULL;assert(PE_SaveBackScene(&back));assert(PE_LoadBackScene(&back));
	assert(parts_back_scene_get(hll));compare_textures(&parts_back_scene_get(hll)->sprites[0].common.texture,&reference);
	PE_ClearBackScene();free_page(back);free_page(saved);gfx_delete_texture(&reference);
	PE_ReleaseParts(hll);PE_ReleaseParts(pact);
	puts("PASS: actual HLL40 and reordered Pactex fields produce identical pixels; full Save/Load and BackScene replay retain both new operations");
}

static void check_legacy_codec(void)
{
	assert(PARTS_CP_MUL_AMAP_GRADATION==13 && PARTS_CP_RGB_GRADATION==14 && PARTS_CP_CIRCLE_AMAP==15);
	int no=PE_GetFreeNumber();start_hll(no,4,3,(SDL_Color){70,80,90,120});build_hll(no);
	SDL_Color *reference=gfx_get_pixels(texture(no));struct page *saved=NULL;assert(PE_Save(&saved));
	// The v13 fixture predates reverse_tb, reverse_lr and wheelable.
	saved->nr_vars -= 3 + (CURRENT_SAVE_VERSION >= 22) + (CURRENT_SAVE_VERSION >= 24) + 3 * (CURRENT_SAVE_VERSION >= 26);
	saved->values[4].i=13;
	struct iarray_reader legacy_reader;assert(iarray_init_reader(&legacy_reader,saved,"XPE"));
	assert(iarray_read(&legacy_reader)==13 && parts_engine_load(&legacy_reader,13,false));
	assert(!legacy_reader.error && legacy_reader.pos==legacy_reader.size);
	SDL_Color *restored=gfx_get_pixels(texture(no));
	assert(!memcmp(reference,restored,4*3*sizeof(SDL_Color)));free(reference);free(restored);free_page(saved);
	struct iarray_writer writer;iarray_init_writer(&writer,"OLD");
	struct parts_cp_op old={.type=PARTS_CP_CREATE,.create={4,3}};save_parts_cp_op(&writer,&old);
	struct page *image=iarray_to_page(&writer);struct iarray_reader reader;
	assert(iarray_init_reader(&reader,image,"OLD"));struct parts_cp_op *copy=load_parts_cp_op(&reader,11);
	assert(copy->type==PARTS_CP_CREATE && copy->create.w==4 && copy->create.h==3 && reader.pos==reader.size && !reader.error);
	parts_cp_op_free(copy);free_page(image);iarray_free_writer(&writer);PE_ReleaseParts(no);
	puts("PASS: old opcode numbers/records are unchanged and v13 component snapshots remain readable");
}

static struct ex_tree *find_named_part(struct ex_tree *tree, const char *name)
{
	if (tree->is_leaf) return NULL;
	if (tree->name && !strcmp(tree->name->text, name)) return tree;
	for (unsigned i = 0; i < tree->nr_children; i++) {
		struct ex_tree *found = find_named_part(&tree->children[i], name);
		if (found) return found;
	}
	return NULL;
}

static void check_worker_mask(void)
{
	int error;
	struct afa_archive *archive = afa_open("../GameData_iPad/dohnadohnaPact.afa", ARCHIVE_MMAP, &error);
	assert(archive);
	struct archive_data *data = archive_get_by_name(&archive->ar,
		"Scene\\32_Worker\\Operation\\SceneWorkerOperation.pactex");
	assert(data);
	struct ex *resource = ex_read(data->data, data->size); archive_free_data(data); assert(resource);
	struct ex_tree *part = find_named_part(resource->blocks[0].val.tree,
		"\x98\x8b\xba\x42\xb2\xbf\xbc\xfe_000");
	assert(part && part->nr_children == 46);
	struct ex_tree *normal = &part->children[45].children[2];
	int no = PE_GetFreeNumber();
	pactex_apply_construction(no, normal, 1);
	Texture *mask = texture(no); assert(mask->w == 1480 && mask->h == 920);
	SDL_Color *pixels = gfx_get_pixels(mask); int holes = 0;
	for (int y = 0; y < 920; y++) for (int x = 0; x < 1480; x++) {
		int wanted = x >= 100 && x < 1380 && y >= 100 && y < 820 ? 0 : 255;
		if (!pixels[y * 1480 + x].a) holes++;
		assert(pixels[y * 1480 + x].r == 0 && pixels[y * 1480 + x].g == 0 && pixels[y * 1480 + x].b == 0);
		if (pixels[y * 1480 + x].a != wanted) {
			printf("Worker mask original create0 + rect89: at%d,%d alpha%d expected%d\n",
				x, y, pixels[y * 1480 + x].a, wanted);
			assert(pixels[y * 1480 + x].a == wanted);
		}
	}
	assert(holes == 1280 * 720);
	struct page *saved = NULL; assert(PE_Save(&saved) && PE_Load(&saved));
	SDL_Color *loaded = gfx_get_pixels(texture(no));
	assert(!memcmp(pixels, loaded, 1480 * 920 * 4));
	free(loaded); free(pixels); free_page(saved); PE_ReleaseParts(no);
	ex_free(resource); archive_free(&archive->ar);
	puts("PASS: actual worker resource rect89 opens all921600 game pixels, keeps offscreen border opaque and survives Save/Load");

	int values[40] = {0};
	no = PE_GetFreeNumber(); start_hll(no, 16, 14, (SDL_Color){11,22,33,255});
	values[0] = 89; values[6] = 2; values[7] = 3; values[10] = 5; values[11] = 7;
	values[12] = 81; values[13] = 101; values[14] = 121; values[15] = 64;
	add_hll(no, values, false); build_hll(no); pixels = gfx_get_pixels(texture(no));
	for (int y = 0; y < 14; y++) for (int x = 0; x < 16; x++) {
		SDL_Color wanted = x >= 2 && x < 7 && y >= 3 && y < 10
			? (SDL_Color){81,101,121,64} : (SDL_Color){11,22,33,255};
		assert(!memcmp(&pixels[y * 16 + x], &wanted, 4));
	}
	free(pixels); PE_ReleaseParts(no);
	puts("PASS: HLL40 rect89 replaces RGB and alpha in its rectangle instead of blending or touching surrounding pixels");
}

static void check_rect_shape(int command, Rectangle rect, int start, int sweep, int rotation)
{
	SDL_Color base = {31,73,119,64}, color = {100,160,210,200};
	int no = PE_GetFreeNumber(), pact = PE_GetFreeNumber();
	start_hll(no, 32, 24, base);
	int values[40] = {0}; values[0] = command;
	values[6] = rect.x; values[7] = rect.y; values[10] = rect.w; values[11] = rect.h;
	values[12] = color.r; values[13] = color.g; values[14] = color.b; values[15] = color.a;
	values[37] = rotation; values[38] = start; values[39] = sweep;
	add_hll(no, values, false); build_hll(no);
	SDL_Color *pixels = gfx_get_pixels(texture(no)); int covered = 0;
	for (int y = 0; y < 24; y++) for (int x = 0; x < 32; x++) {
		double dx = (x + 0.5 - rect.x) / rect.w * 2 - 1;
		double dy = (y + 0.5 - rect.y) / rect.h * 2 - 1;
		bool hit = dx * dx + dy * dy <= 1;
		if (command == 121) {
			double angle = atan2(dy, dx) * 180 / acos(-1.0) - start - rotation;
			if (sweep < 0) angle -= sweep;
			angle = fmod(fmod(angle, 360) + 360, 360);
			hit &= sweep && (llabs((int64_t)sweep) >= 360 || angle <= llabs((int64_t)sweep));
		}
		SDL_Color wanted = base;
		if (hit) {
			covered++;
			if (command == 103) wanted.a = color.a;
			else if (command == 121) wanted = color;
			else {
				float alpha = color.a / 255.f;
				wanted = (SDL_Color){lroundf(color.r*alpha+base.r*(1-alpha)),
					lroundf(color.g*alpha+base.g*(1-alpha)),lroundf(color.b*alpha+base.b*(1-alpha)),
					lroundf(color.a+base.a*(1-alpha))};
			}
		}
		for (int k = 0; k < 4; k++) {
			int got = ((uint8_t *)&pixels[y*32+x])[k], expected = ((uint8_t *)&wanted)[k];
			if (abs(got-expected)>1) {
				printf("Rect shape%d start%d sweep%d rotate%d mismatch%d,%d channel%d got%d expected%d\n",
					command,start,sweep,rotation,x,y,k,got,expected);
				assert(abs(got-expected)<=1);
			}
		}
	}
	struct ex_tree tree; node_branch(&tree, "construction", 3);
	node_int(&tree.children[0], "type", 0);
	node_list(&tree.children[1], "surface", (int[]){0,0,0,0}, 4);
	node_branch(&tree.children[2], "steps", 3);
	step(&tree.children[2].children[0], 0,0,0,32,24,(SDL_Color){0},(SDL_Color){0},0,0,false);
	step(&tree.children[2].children[1], 6,0,0,0,0,base,(SDL_Color){0},0,0,true);
	struct ex_tree *shape = &tree.children[2].children[2];
	step(shape, command,rect.x,rect.y,rect.w,rect.h,color,(SDL_Color){0},0,0,false);
	shape->children = realloc(shape->children, 9 * sizeof(*shape->children)); assert(shape->children);
	shape->nr_children = 9;
	node_list(&shape->children[7], "\x83\xd2\xbb\xa1\xbd\xc7\xb6\xc8", (int[]){start,sweep}, 2);
	node_int(&shape->children[8], "\xd0\xfd\xd7\xaa\xbd\xc7\xb6\xc8", rotation);
	pactex_apply_construction(pact, &tree, 1); node_free(&tree);
	compare_textures(texture(no), texture(pact));
	struct page *saved = NULL; assert(PE_Save(&saved) && PE_Load(&saved));
	SDL_Color *restored = gfx_get_pixels(texture(no));
	assert(!memcmp(pixels, restored, 32 * 24 * 4)); free(restored);
	struct page *back = NULL; assert(PE_SaveBackScene(&back) && PE_LoadBackScene(&back));
	restored = gfx_get_pixels(&parts_back_scene_get(no)->sprites[0].common.texture);
	assert(!memcmp(pixels, restored, 32 * 24 * 4)); free(restored);
	PE_ClearBackScene(); free_page(back); free_page(saved); free(pixels);
	PE_ReleaseParts(no); PE_ReleaseParts(pact);
	printf("PASS: raw%d rect%d,%d,%d,%d arc%d/%d rotation%d: all768pixels match, covered%d; Pactex/Save/BackScene exact\n",
		command,rect.x,rect.y,rect.w,rect.h,start,sweep,rotation,covered);
}

static void check_circle_rect_codec(void)
{
	struct parts_cp_op shape = {.type = PARTS_CP_CIRCLE_IN_RECT,
		.circle_rect = {.rect={0,0,12,12}, .color={100,100,100,200}, .command=107, .sweep_angle=360}};
	struct iarray_writer writer; iarray_init_writer(&writer, "CR");
	unsigned first = iarray_writer_pos(&writer); save_parts_cp_op(&writer, &shape);
	struct page *saved = iarray_to_page(&writer); struct iarray_reader reader;
	assert(iarray_init_reader(&reader, saved, "CR"));
	struct parts_cp_op *copy = load_parts_cp_op(&reader, CURRENT_SAVE_VERSION);
	assert(copy && !reader.error && reader.pos == reader.size && copy->circle_rect.color.a == 200);
	parts_cp_op_free(copy);
	assert(iarray_init_reader(&reader, saved, "CR")); assert(!load_parts_cp_op(&reader,22) && reader.error);
	saved->values[first+9].i = 104;
	assert(iarray_init_reader(&reader, saved, "CR")); assert(!load_parts_cp_op(&reader,23) && reader.error);
	saved->values[first+9].i = 107; saved->values[first+3].i = -1;
	assert(iarray_init_reader(&reader, saved, "CR")); assert(!load_parts_cp_op(&reader,23) && reader.error);
	saved->values[first+3].i = 12; saved->nr_vars--;
	assert(iarray_init_reader(&reader, saved, "CR")); assert(!load_parts_cp_op(&reader,23) && reader.error);
	free_page(saved); iarray_free_writer(&writer);
	int no = PE_GetFreeNumber(); start_hll(no,4,3,(SDL_Color){20,30,40,50}); build_hll(no);
	saved=NULL; assert(PE_Save(&saved));
	// This fixture contains one plain sprite; remove the v24 swipe field
	// to retain an actual v22 record, rather than relabel current data.
	if (CURRENT_SAVE_VERSION >= 24) saved->nr_vars--;
	saved->values[4].i=22; assert(PE_Load(&saved));
	assert(PE_GetComponentType(no,1)==26); free_page(saved); PE_ReleaseParts(no);
	puts("PASS: native v23 circle records validate opcode/dimensions/truncation; v22 plain snapshots remain readable");
}

int main(void)
{
	setvbuf(stdout,NULL,_IONBF,0);SDL_SetMainReady();
	config.game_name="Construction shapes regression";config.game_dir=".";
	config.view_width=128;config.view_height=72;config.text_x_scale=1;
	config.font_paths[0]="C:/Windows/Fonts/arial.ttf";config.font_paths[1]="C:/Windows/Fonts/arial.ttf";
	struct ain_type integer={.data=AIN_INT},floating={.data=AIN_FLOAT},string={.data=AIN_STRING},position={.data=AIN_STRUCT};
	struct ain_type ia={.data=AIN_ARRAY,.array_type=&integer},fa={.data=AIN_ARRAY,.array_type=&floating};
	struct ain_type sa={.data=AIN_ARRAY,.array_type=&string},pa={.data=AIN_ARRAY,.array_type=&position};
	struct ain_hll_argument add_args[]={
		{.type={.data=AIN_INT}},{.type={.data=AIN_WRAP,.array_type=&ia}},
		{.type={.data=AIN_WRAP,.array_type=&fa}},{.type={.data=AIN_WRAP,.array_type=&sa}},
		{.type={.data=AIN_WRAP,.array_type=&pa}},{.type={.data=AIN_INT}}};
	struct ain_hll_argument build_args[]={{.type={.data=AIN_INT}},{.type={.data=AIN_INT}}};
	struct ain_hll_function functions[]={
		{.name="AddPartsConstructionProcess",.nr_arguments=6,.arguments=add_args},
		{.name="Parts_BuildPartsConstructionProcess",.nr_arguments=2,.arguments=build_args,.return_type={.data=AIN_BOOL}}};
	struct ain_library library={.name="PartsEngine",.nr_functions=2,.functions=functions};
	struct ain program={.version=14,.minor_version=1,.nr_libraries=1,.libraries=&library};
	ain=&program;ain_index_functions(ain);heap_init();stack=calloc(256,sizeof(*stack));assert(stack);
	gfx_init();gfx_font_init();SDL_HideWindow(sdl.window);while (glGetError()!=GL_NO_ERROR) {}
	init_libraries();assert(library_function_exists(0,ADD) && library_function_exists(0,BUILD));
	struct page *ints=alloc_page(ARRAY_PAGE,AIN_ARRAY_INT,40);ints->array.rank=1;ints_slot=heap_alloc_page(ints);
	struct page *floats=alloc_page(ARRAY_PAGE,AIN_ARRAY_FLOAT,2);floats->array.rank=1;floats_slot=heap_alloc_page(floats);
	struct page *strings=alloc_page(ARRAY_PAGE,AIN_ARRAY_STRING,2);strings->array.rank=1;
	for (int i=0;i<2;i++) strings->values[i].i=heap_alloc_string(make_string("",0));
	strings_slot=heap_alloc_page(strings);positions_slot=heap_alloc_page(NULL);
	check_circle(102,8,7,4,173,0);check_circle(52,8,7,4,255,2);check_circle(102,8,7,1,211,0);
	check_circle(102,2,2,3,128,0);
	check_gradation(false,false);check_gradation(true,false);check_gradation(true,true);
	check_pactex_and_replay();check_legacy_codec();check_worker_mask();
	check_rect_shape(103,(Rectangle){0,0,12,12},0,360,0);
	check_rect_shape(107,(Rectangle){15,9,12,12},0,360,0);
	check_rect_shape(121,(Rectangle){0,0,30,30},90,180,0);
	check_rect_shape(121,(Rectangle){8,-3,18,18},270,180,0);
	check_rect_shape(121,(Rectangle){2,3,12,12},0,90,90);
	check_rect_shape(121,(Rectangle){2,3,12,12},90,-90,0);
	check_rect_shape(121,(Rectangle){2,3,12,12},0,0,0);
	check_rect_shape(107,(Rectangle){-3,2,13,9},0,360,0);
	check_circle(102,8,7,4,173,0);check_circle(52,8,7,4,255,2);
	check_circle_rect_codec();
	heap_unref(ints_slot);heap_unref(floats_slot);heap_unref(strings_slot);heap_unref(positions_slot);
	for (size_t i=1;i<heap_size;i++) assert(heap[i].ref==0);
	exit_libraries();assert(glGetError()==GL_NO_ERROR);
	puts("PASS: circle RGB/alpha channel isolation, hollow rings, small/clipped circles, RGB subregions/FullSize and VM owners verified");
	return 0;
}
