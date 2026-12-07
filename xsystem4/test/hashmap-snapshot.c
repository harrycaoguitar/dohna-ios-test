#include <assert.h>
#include <limits.h>
#include <stdio.h>
#define SDL_MAIN_HANDLED
#ifndef HASHMAP_FFI_SOURCE
#define HASHMAP_FFI_SOURCE "../src/ffi.c"
#endif
#include HASHMAP_FFI_SOURCE

enum { CREATE, ADD, AT, RELEASE, SAVE, LOAD, FREE };

static void reset_native_pool(void)
{
	for (int i = 0; i < hm_pool_cap; i++)
		hm_clear(&hm_pool[i]);
	free(hm_pool);
	hm_pool = NULL;
	hm_pool_cap = 0;
}

static int call(int fn)
{
	hll_call(0, fn, 0, -1);
	return stack_pop().i;
}

static int create(void)
{
	return call(CREATE);
}

static void put(int id, const char *key, int value)
{
	stack_push(id);
	stack_push(heap_alloc_string(make_string(key, strlen(key))));
	stack_push(value);
	assert(call(ADD));
}

static int output_slot;

static void expect(int id, const char *key, bool found, int value)
{
	heap_get_page(output_slot)->values[0].i = 123456;
	stack_push(id);
	stack_push(heap_alloc_string(make_string(key, strlen(key))));
	stack_push(output_slot);
	stack_push(0);
	assert(!!call(AT) == found);
	assert(heap_get_page(output_slot)->values[0].i == (found ? value : 123456));
}

static bool snapshot(int fn, int slot)
{
	int refs = heap[slot].ref;
	struct hm_table *pool = hm_pool;
	int capacity = hm_pool_cap;
	stack_push(slot);
	bool ok = call(fn);
	assert(heap[slot].ref == refs && stack_ptr == 0);
	if (!ok)
		assert(hm_pool == pool && hm_pool_cap == capacity);
	return ok;
}

int main(void)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	struct ain_type int_type = { .data = AIN_INT };
	struct ain_type int_array = { .data = AIN_ARRAY, .array_type = &int_type };
	struct ain_hll_argument id_arg = { .name = "id", .type = { .data = AIN_INT } };
	struct ain_hll_argument add_args[] = {
		{ .name = "id", .type = { .data = AIN_INT } },
		{ .name = "key", .type = { .data = AIN_STRING } },
		{ .name = "value", .type = { .data = AIN_INT } },
	};
	struct ain_hll_argument at_args[] = {
		{ .name = "id", .type = { .data = AIN_INT } },
		{ .name = "key", .type = { .data = AIN_STRING } },
		{ .name = "value", .type = { .data = AIN_REF_INT } },
	};
	struct ain_hll_argument image_arg = {
		.name = "SaveDataBuffer", .type = { .data = AIN_WRAP, .array_type = &int_array }
	};
	struct ain_hll_function functions[] = {
		{ .name = "Create", .return_type = { .data = AIN_INT } },
		{ .name = "Add", .nr_arguments = 3, .arguments = add_args, .return_type = { .data = AIN_BOOL } },
		{ .name = "At", .nr_arguments = 3, .arguments = at_args, .return_type = { .data = AIN_BOOL } },
		{ .name = "Release", .nr_arguments = 1, .arguments = &id_arg },
		{ .name = "Save", .nr_arguments = 1, .arguments = &image_arg, .return_type = { .data = AIN_BOOL } },
		{ .name = "Load", .nr_arguments = 1, .arguments = &image_arg, .return_type = { .data = AIN_BOOL } },
		{ .name = "Free", .nr_arguments = 1, .arguments = &id_arg },
	};
	struct ain_library library = { .name = "HashMap", .nr_functions = 7, .functions = functions };
	struct ain program = { .version = 14, .minor_version = 1, .nr_libraries = 1, .libraries = &library };
	ain = &program;
	stack = calloc(256, sizeof(*stack));
	assert(stack);
	heap_init();
	init_libraries();
	struct page *output = alloc_page(ARRAY_PAGE, AIN_ARRAY_INT, 1);
	output->array.rank = 1;
	output_slot = heap_alloc_page(output);
	int image = heap_alloc_page(NULL);
	assert(snapshot(SAVE, image));
	assert(snapshot(LOAD, image));
	assert(create() == 1);
	int released = create(), empty = create();
	put(1, "", INT_MIN);
	put(1, "alpha", INT_MAX);
	put(1, "bravo", 9);
	put(1, "\x82\xa0\xff", -17);
	put(released, "gone", 3);
	stack_push(released); hll_call(0, RELEASE, 0, -1);
	assert(snapshot(SAVE, image));
	struct page *saved = heap_get_page(image);
	int image_words = saved->nr_vars;
	reset_native_pool();
	assert(snapshot(LOAD, image));
	assert(heap_get_page(image) == saved);
	expect(1, "", true, INT_MIN);
	expect(1, "alpha", true, INT_MAX);
	expect(1, "\x82\xa0\xff", true, -17);
	expect(released, "gone", false, 0);
	expect(empty, "unused", false, 0);
	assert(create() == released);
	puts("PASS: fresh native pool restores ids, holes, empty tables, raw keys and int32 values");

	put(1, "sentinel", 77);
	for (int cut = 0; cut < image_words; cut++) {
		struct page *bad = alloc_page(ARRAY_PAGE, AIN_ARRAY_INT, cut);
		bad->array.rank = 1;
		memcpy(bad->values, saved->values, cut * sizeof(*bad->values));
		int slot = heap_alloc_page(bad);
		assert(!snapshot(LOAD, slot));
		expect(1, "sentinel", true, 77);
		heap_unref(slot);
	}
	for (int field = 0; field < image_words; field++) {
		struct page *bad = copy_page(saved);
		bad->values[field].i = INT_MAX;
		int slot = heap_alloc_page(bad);
		/* An entry value may be any int32; structural fields must reject corruption. */
		bool accepted = snapshot(LOAD, slot);
		assert(accepted == (field == 9 || field == 16 || field == 23 || field == 28));
		if (!accepted)
			expect(1, "sentinel", true, 77);
		else
			put(1, "sentinel", 77);
		heap_unref(slot);
	}
	struct page *trailing = alloc_page(ARRAY_PAGE, AIN_ARRAY_INT, image_words + 1);
	trailing->array.rank = 1;
	memcpy(trailing->values, saved->values, image_words * sizeof(*saved->values));
	int trailing_slot = heap_alloc_page(trailing);
	assert(!snapshot(LOAD, trailing_slot));
	expect(1, "sentinel", true, 77);
	heap_unref(trailing_slot);
	struct page *duplicate = copy_page(saved);
	bool replaced = false;
	for (int i = 0; i + 6 < duplicate->nr_vars; i++) {
		if (duplicate->values[i].i == 5 && duplicate->values[i + 1].i == 'b' &&
			duplicate->values[i + 2].i == 'r' && duplicate->values[i + 3].i == 'a' &&
			duplicate->values[i + 4].i == 'v' && duplicate->values[i + 5].i == 'o') {
			for (int j = 0; j < 5; j++)
				duplicate->values[i + 1 + j].i = "alpha"[j];
			replaced = true;
			break;
		}
	}
	assert(replaced);
	int duplicate_slot = heap_alloc_page(duplicate);
	assert(!snapshot(LOAD, duplicate_slot));
	expect(1, "sentinel", true, 77);
	heap_unref(duplicate_slot);
	struct page *wrong_type = alloc_page(ARRAY_PAGE, AIN_ARRAY_FLOAT, 0);
	wrong_type->array.rank = 1;
	int wrong_slot = heap_alloc_page(wrong_type);
	assert(!snapshot(LOAD, wrong_slot) && !snapshot(SAVE, wrong_slot));
	assert(heap_get_page(wrong_slot) == wrong_type);
	heap_unref(wrong_slot);
	struct page *wrong_rank = copy_page(saved);
	wrong_rank->array.rank = 2;
	int rank_slot = heap_alloc_page(wrong_rank);
	assert(!snapshot(LOAD, rank_slot) && !snapshot(SAVE, rank_slot));
	wrong_rank->array.rank = 1;
	heap_unref(rank_slot);
	puts("PASS: every truncated prefix, malformed fields and trailing data preserve the existing pool");

	for (int i = 0; i < 100; i++) {
		assert(snapshot(LOAD, image));
		put(1, "alpha", i);
		assert(snapshot(SAVE, image));
		expect(1, "alpha", true, i);
	}
	stack_push(1); hll_call(0, FREE, 0, -1);
	assert(snapshot(SAVE, image));
	reset_native_pool();
	assert(snapshot(LOAD, image));
	expect(1, "alpha", false, 0);
	assert(hm_get(1) && hm_get(empty));
	puts("PASS: repeated replacement and cleared-but-live map handles remain valid");
	reset_native_pool();
	heap_unref(image);
	heap_unref(output_slot);
	for (size_t i = 1; i < heap_size; i++)
		assert(heap[i].ref == 0);
	puts("PASS: duplicate keys and wrong array types are rejected; VM heap owners balance after cleanup");
	free(libraries);
	free(stack);
	return 0;
}
