#define SDL_MAIN_HANDLED
#define VM_PRIVATE
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <SDL.h>
#include "system4/ain.h"
#include "system4/string.h"
#include "system4/utfsjis.h"
#include "vm.h"
#include "vm/heap.h"
#include "vm/page.h"
#include "audio.h"
#include "xsystem4.h"
#ifndef PREFIX_ASSET_SOURCE
#define PREFIX_ASSET_SOURCE "../src/asset_manager.c"
#endif
#ifndef PREFIX_HLL_SOURCE
#define PREFIX_HLL_SOURCE "../src/hll/AFAFactory.c"
#endif
#include PREFIX_ASSET_SOURCE
#include PREFIX_HLL_SOURCE

static int result_slot;

static struct page *search(int type, const char *prefix)
{
	int string_slot=heap_alloc_string(make_string(prefix,strlen(prefix)));
	stack_push(type); stack_push(string_slot); stack_push(result_slot);
	hll_call(0,0,0,-1); assert(!stack_ptr);
	return heap_get_page(result_slot);
}

static int descriptors_visited;
static void fake_each(struct archive *archive, void (*visit)(struct archive_data *, void *), void *user)
{
	const char *names[]={"Area/Forest_A.ogg","AREA/FOREST_A.ogg","Area/Forest_B.ogg","Other.ogg"};
	for (int i=0;i<4;i++) {
		struct archive_data d={.name=(char*)names[i],.no=i,.archive=archive};
		visit(&d,user); assert(!d.data); descriptors_visited++;
	}
}

int main(int argc,char **argv)
{
	assert(argc==2);setvbuf(stdout,NULL,_IONBF,0);SDL_SetMainReady();
	SDL_setenv("SDL_AUDIODRIVER","dummy",1);
	assert(!SDL_Init(SDL_INIT_AUDIO));use_gbk=true;
	config.game_dir=argv[1]; config.ain_filename="dohnadohna.ain";
	asset_manager_init();
	struct ain_type string={.data=AIN_STRING},array={.data=AIN_ARRAY,.array_type=&string};
	struct ain_hll_argument args[]={
		{.type={.data=AIN_INT}},{.type={.data=AIN_STRING}},{.type={.data=AIN_WRAP,.array_type=&array}}};
	struct ain_hll_function fn={.name="GetPrefixSearchTitleList",.nr_arguments=3,.arguments=args,.return_type={.data=AIN_VOID}};
	struct ain_library lib={.name="AFAFactory",.nr_functions=1,.functions=&fn};
	struct ain game={.version=14,.minor_version=1,.nr_libraries=1,.libraries=&lib};
	ain=&game;heap_init();stack=xcalloc(128,sizeof(*stack));init_libraries();
	assert(library_function_exists(0,0));result_slot=heap_alloc_page(NULL);
	const char *query="\xc3\xd4\xb9\xac\xa3\xaf\xcd\xa8\xd3\xc3";
	struct page *result=search(5,query);
	printf("Original dungeon ambience prefix matches: %d\n",result?result->nr_vars:0);
	assert(result && result->nr_vars==6 && result->a_type==AIN_ARRAY_STRING && result->array.rank==1);
	audio_init();
	for(int i=0;i<result->nr_vars;i++) {
		struct string *name=heap_get_string(result->values[i].i);
		assert(!strncmp(name->text,query,strlen(query)) && !strrchr(name->text,'.'));
		assert(asset_exists_by_name(ASSET_SOUND,name->text,NULL));
		assert(audio_prepare(9500+i,name,false));
		int length=audio_get_length(9500+i);assert(length>0);
		printf("Ambience resource%d decodes: %dms\n",i,length);assert(audio_unprepare(9500+i));
	}
	puts("PASS: real AFA type5 sound search returns all six decodable, extension-free ambience titles through the real HLL reference-array ABI");
	for(int i=0;i<20;i++)assert(search(5,query)->nr_vars==6);
	assert(!search(5,"NO_SUCH_RESOURCE_"));assert(!search(-1,query));assert(!search(3,query));
	struct asset_manager *original=assets[ASSET_SOUND];
	struct archive_ops operations={.for_each=fake_each};
	struct afa_archive fake={.ar={.ops=&operations}};
	struct asset_manager_afa manager={.manager={.foreach_name=afa_foreach_name},.archives={&fake,&fake}};
	assets[ASSET_SOUND]=&manager.manager;
	result=search(5,"area/forest_");assert(result && result->nr_vars==2 && descriptors_visited==8);
	assert(!strcmp(heap_get_string(result->values[0].i)->text,"Area/Forest_A"));
	assert(!strcmp(heap_get_string(result->values[1].i)->text,"Area/Forest_B"));
	assert(search(5,"")->nr_vars==3);
	assets[ASSET_SOUND]=original;heap_unref(result_slot);
	for(size_t i=1;i<heap_size;i++) assert(heap[i].ref==0);
	puts("PASS: search replaces old output without leaked heap strings; missing/unsupported/empty queries and case/slash matching; duplicate overridden names removed without loading payloads");
	SDL_Quit();return 0;
}
