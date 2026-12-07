#include <assert.h>
#include <stdio.h>
#define SDL_MAIN_HANDLED
#ifndef MAINEX_SOURCE
#define MAINEX_SOURCE "../src/hll/MainEXFile.c"
#endif
#include MAINEX_SOURCE
#ifdef MAINEX_BASELINE
#define snapshot_capture_base() ((void)0)
#endif

static struct ex_value values[5];

static void fixture(void)
{
	ex=xcalloc(1,sizeof(*ex));
	ex->nr_blocks=1;
	ex->blocks=xcalloc(1,sizeof(*ex->blocks));
	ex->blocks[0].name=make_string("same-resource",13);
	ex->blocks[0].val=(struct ex_value){.type=EX_INT};
	nr_handles = 5;
	handles = xcalloc(nr_handles, sizeof(*handles));
	values[1] = (struct ex_value){ .type=EX_INT, .i=123 };
	values[2] = (struct ex_value){ .type=EX_FLOAT, .f=1.25f };
	values[3] = (struct ex_value){ .type=EX_STRING, .s=make_string("original",8) };
	values[4] = (struct ex_value){ .type=EX_INT, .i=-456 };
	for (int i=1;i<5;i++) handles[i]=&values[i];
	snapshot_capture_base();
}

static void clear_fixture(void)
{
	free_string(values[3].s);
	for (int i=1;i<5;i++) handles[i]=NULL;
	MainEXFile_ModuleFini();
}

int main(void)
{
	setvbuf(stdout,NULL,_IONBF,0);
	bool (*save)(struct page**) = NULL, (*load)(struct page**) = NULL;
	for (struct static_hll_function *f=lib_MainEXFile.functions;f->name;f++) {
		if (!strcmp(f->name,"Save")) save=f->fun;
		if (!strcmp(f->name,"Load")) load=f->fun;
	}
	assert(save && load);
	fixture();
	struct page *empty=NULL, *edited=NULL;
	assert(save(&empty));
	values[1].i=-2147483647;
	values[2].f=-2.75f;
	free_string(values[3].s);
	values[3].s=make_string("edited\x82\xa0",8);
	assert(save(&edited) && edited->nr_vars > empty->nr_vars);
	clear_fixture(); fixture();
	assert(load(&edited));
	assert(values[1].i==-2147483647 && values[2].f==-2.75f && !strcmp(values[3].s->text,"edited\x82\xa0"));
	struct page *invalid=copy_page(edited);
	invalid->array.rank=2;
	assert(!load(&invalid) && !save(&invalid));
	invalid->array.rank=1;
	invalid->array.elem_slots=2;
	assert(!load(&invalid) && !save(&invalid));
	free_page(invalid);
	invalid=copy_page(edited);
	for(int i=11;i<invalid->nr_vars;i++) {
		if(invalid->values[i].i==EX_STRING && invalid->values[i-1].i==3) {
			invalid->values[i+1].i=INT32_MAX;
			break;
		}
	}
	assert(!load(&invalid) && values[1].i==-2147483647);
	for(int i=11;i<invalid->nr_vars;i++) {
		if(invalid->values[i].i==EX_STRING && invalid->values[i-1].i==3) {
			invalid->values[i+1].i=256;
			break;
		}
	}
	assert(!load(&invalid) && values[1].i==-2147483647);
	free_page(invalid);
	for (int n=0;n<edited->nr_vars;n++) {
		struct page *bad=alloc_page(ARRAY_PAGE,AIN_ARRAY_INT,n);
		bad->array.rank=1;
		memcpy(bad->values,edited->values,n*sizeof(*bad->values));
		assert(!load(&bad) && values[1].i==-2147483647 && values[2].f==-2.75f);
		free_page(bad);
	}
	int saved=edited->values[5].i;
	edited->values[5].i^=1;
	assert(!load(&edited) && values[1].i==-2147483647);
	edited->values[5].i=saved;
	for (int n=0;n<100;n++) {
		assert(load(&empty));
		assert(values[1].i==123 && values[2].f==1.25f && !strcmp(values[3].s->text,"original"));
		assert(load(&edited));
	}
	clear_fixture();fixture();
	free_string(ex->blocks[0].name);
	ex->blocks[0].name=make_string("other-resource",14);
#ifndef MAINEX_BASELINE
	for(unsigned i=1;i<nr_handles;i++)if(snapshot_base[i].type==EX_STRING)free_string(snapshot_base[i].s);
	free(snapshot_base);
#endif
	snapshot_capture_base();
	assert(!load(&edited) && values[1].i==123);
	free_page(empty);free_page(edited);clear_fixture();
	puts("PASS: registered MainEX snapshots restore scalar deltas in a fresh resource map, reset omitted values, reject all truncations and wrong resources atomically, and replace 100 times");
	return 0;
}
