#define SDL_MAIN_HANDLED
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include "vm.h"
#include "vm/heap.h"
#include "vm/page.h"
#include "system4/string.h"

#ifndef ADVLOG_SOURCE
#define ADVLOG_SOURCE "../src/hll/AnteaterADVEngine.c"
#endif
#include ADVLOG_SOURCE

/* A baseline fixture links an empty library so the API availability check runs. */
#ifdef ADVLOG_BASELINE
HLL_LIBRARY(AnteaterADVLogList, HLL_EXPORT(_ModuleFini, ADVLogList_Clear));
#endif

enum {
	CLEAR, ADD_TEXT, NEW_LINE, NEW_PAGE, ADD_VOICE, SET_ENABLE, IS_ENABLE,
	NUM_LOGS, NUM_TEXT, GET_TEXT, NUM_VOICE, GET_VOICE, GET_FILTER, SAVE, LOAD,
	NUM_FUNCTIONS
};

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

static void add_pair(int function, const char *first, const char *second)
{
	stack_push(heap_alloc_string(make_string(first, strlen(first))));
	stack_push(heap_alloc_string(make_string(second, strlen(second))));
	invoke(function);
}

static int get_count(int function, int page)
{
	stack_push(page);
	return call(function);
}

static void expect_string(int function, int page, int index, const char *expected)
{
	stack_push(page);
	stack_push(index);
	int slot = call(function);
	struct string *actual = heap_get_string(slot);
	assert(actual->size == strlen(expected));
	assert(!memcmp(actual->text, expected, actual->size));
	heap_unref(slot);
}

static bool snapshot(int function, int slot)
{
	int refs = heap[slot].ref;
	stack_push(slot);
	bool ok = call(function);
	assert(heap[slot].ref == refs && stack_ptr == 0);
	return ok;
}

static void expect_image(struct page *actual, struct page *expected)
{
	assert(actual->nr_vars == expected->nr_vars);
	for (int i = 0; i < expected->nr_vars; i++)
		assert(actual->values[i].i == expected->values[i].i);
}

static bool has_string(struct page *image, const char *text)
{
	int length = strlen(text);
	for (int i = 0; i + length < image->nr_vars; i++) {
		if (image->values[i].i != length)
			continue;
		int j = 0;
		for (; j < length && image->values[i + 1 + j].i == (uint8_t)text[j]; j++) {}
		if (j == length)
			return true;
	}
	return false;
}

static void verify_restored(void)
{
	assert(call(NUM_LOGS) == 3);
	assert(get_count(NUM_TEXT, 0) == 2);
	expect_string(GET_TEXT, 0, 0, "First\xd6\xd0");
	expect_string(GET_TEXT, 0, 1, "second");
	assert(get_count(NUM_VOICE, 0) == 2);
	expect_string(GET_VOICE, 0, 0, "voice_01");
	expect_string(GET_FILTER, 0, 0, "filter_x");
	expect_string(GET_VOICE, 0, 1, "voice_02");
	expect_string(GET_FILTER, 0, 1, "");
	expect_string(GET_TEXT, 1, 0, "page2");
	expect_string(GET_VOICE, 1, 0, "voice_03");
	expect_string(GET_FILTER, 1, 0, "radio");
	expect_string(GET_TEXT, 2, 0, "");
	assert(get_count(NUM_VOICE, 2) == 0);
	assert(!call(IS_ENABLE));
}

int main(void)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	struct ain_type integer = { .data = AIN_INT };
	struct ain_type integer_array = { .data = AIN_ARRAY, .array_type = &integer };
	struct ain_hll_argument text_args[] = {
		{ .name = "Text", .type = { .data = AIN_STRING } },
		{ .name = "WindowName", .type = { .data = AIN_STRING } }
	};
	struct ain_hll_argument voice_args[] = {
		{ .name = "VoiceName", .type = { .data = AIN_STRING } },
		{ .name = "VoiceFilterName", .type = { .data = AIN_STRING } }
	};
	struct ain_hll_argument enabled_arg = { .name = "bEnable", .type = { .data = AIN_BOOL } };
	struct ain_hll_argument log_args[] = {
		{ .name = "nADVLog", .type = { .data = AIN_INT } },
		{ .name = "Index", .type = { .data = AIN_INT } }
	};
	struct ain_hll_argument array_arg = {
		.name = "pIVMArray", .type = { .data = AIN_WRAP, .array_type = &integer_array }
	};
	struct ain_hll_function functions[] = {
		{ .name = "Clear" },
		{ .name = "AddText", .nr_arguments = 2, .arguments = text_args },
		{ .name = "AddNewLine" },
		{ .name = "AddNewPage" },
		{ .name = "AddVoice", .nr_arguments = 2, .arguments = voice_args },
		{ .name = "SetEnable", .nr_arguments = 1, .arguments = &enabled_arg },
		{ .name = "IsEnable", .return_type = { .data = AIN_BOOL } },
		{ .name = "GetNumofADVLog", .return_type = { .data = AIN_INT } },
		{ .name = "GetNumofADVLogText", .nr_arguments = 1, .arguments = log_args, .return_type = { .data = AIN_INT } },
		{ .name = "GetADVLogText", .nr_arguments = 2, .arguments = log_args, .return_type = { .data = AIN_STRING } },
		{ .name = "GetNumofADVLogVoice", .nr_arguments = 1, .arguments = log_args, .return_type = { .data = AIN_INT } },
		{ .name = "GetADVLogVoice", .nr_arguments = 2, .arguments = log_args, .return_type = { .data = AIN_STRING } },
		{ .name = "GetADVLogVoiceFilter", .nr_arguments = 2, .arguments = log_args, .return_type = { .data = AIN_STRING } },
		{ .name = "Save", .nr_arguments = 1, .arguments = &array_arg, .return_type = { .data = AIN_BOOL } },
		{ .name = "Load", .nr_arguments = 1, .arguments = &array_arg, .return_type = { .data = AIN_BOOL } }
	};
	struct ain_library library = { .name = "AnteaterADVLogList", .nr_functions = NUM_FUNCTIONS, .functions = functions };
	struct ain program = { .version = 14, .minor_version = 1, .nr_libraries = 1, .libraries = &library };
	ain = &program;
	stack = calloc(256, sizeof(*stack));
	assert(stack);
	heap_init();
	init_libraries();
	for (int i = 0; i < NUM_FUNCTIONS; i++) {
		if (!library_function_exists(0, i))
			fprintf(stderr, "MISSING: AnteaterADVLogList.%s\n", functions[i].name);
		assert(library_function_exists(0, i));
	}
	puts("PASS: all 15 AIN AnteaterADVLogList APIs resolve through the real HLL bridge");
	int image = heap_alloc_page(NULL), check = heap_alloc_page(NULL);
	assert(!snapshot(LOAD, image));
	assert(snapshot(SAVE, image));
	invoke(CLEAR);
	assert(snapshot(LOAD, image));
	assert(call(NUM_LOGS) == 1 && get_count(NUM_TEXT, 0) == 1);
	expect_string(GET_TEXT, 0, 0, "");
	assert(get_count(NUM_VOICE, 0) == 0);
	invoke(CLEAR);
	invoke(NEW_PAGE);
	assert(call(NUM_LOGS) == 2);
	invoke(CLEAR);
	add_pair(ADD_TEXT, "First", "dialog-a");
	add_pair(ADD_TEXT, "\xd6\xd0", "speaker-b");
	invoke(NEW_LINE);
	add_pair(ADD_TEXT, "second", "dialog-c");
	add_pair(ADD_VOICE, "voice_01", "filter_x");
	add_pair(ADD_VOICE, "voice_02", "");
	invoke(NEW_PAGE);
	add_pair(ADD_TEXT, "page2", "dialog-d");
	add_pair(ADD_VOICE, "voice_03", "radio");
	invoke(NEW_PAGE);
	stack_push(false); invoke(SET_ENABLE);
	add_pair(ADD_TEXT, "ignored", "ignored-window");
	add_pair(ADD_VOICE, "ignored", "ignored-filter");
	invoke(NEW_LINE); invoke(NEW_PAGE);
	assert(snapshot(SAVE, image));
	struct page *saved = heap_get_page(image);
	assert(has_string(saved, "dialog-a") && has_string(saved, "speaker-b") && has_string(saved, "dialog-c"));
	assert(has_string(saved, "dialog-d") && has_string(saved, "filter_x") && has_string(saved, "radio"));
	assert(!has_string(saved, "ignored-window"));
	invoke(CLEAR);
	assert(snapshot(LOAD, image));
	verify_restored();
	assert(snapshot(SAVE, check));
	expect_image(heap_get_page(check), saved);
	puts("PASS: Save/Clear/Load retains exact page order, raw text bytes, windows, voices, filters and enable state");

	for (int cut = 0; cut < saved->nr_vars; cut++) {
		struct page *bad = alloc_page(ARRAY_PAGE, AIN_ARRAY_INT, cut);
		bad->array.rank = 1;
		memcpy(bad->values, saved->values, cut * sizeof(*bad->values));
		int slot = heap_alloc_page(bad);
		assert(!snapshot(LOAD, slot));
		verify_restored();
		heap_unref(slot);
	}
	const int invalid_fields[] = {0, 3, 4, 5, 6, 7, 8, 9};
	for (size_t i = 0; i < sizeof(invalid_fields) / sizeof(*invalid_fields); i++) {
		struct page *bad = copy_page(saved);
		bad->values[invalid_fields[i]].i = INT_MAX;
		int slot = heap_alloc_page(bad);
		assert(!snapshot(LOAD, slot));
		verify_restored();
		heap_unref(slot);
	}
	struct page *trailing = alloc_page(ARRAY_PAGE, AIN_ARRAY_INT, saved->nr_vars + 1);
	trailing->array.rank = 1;
	memcpy(trailing->values, saved->values, saved->nr_vars * sizeof(*saved->values));
	int trailing_slot = heap_alloc_page(trailing);
	assert(!snapshot(LOAD, trailing_slot));
	heap_unref(trailing_slot);
	struct page *wrong = alloc_page(ARRAY_PAGE, AIN_ARRAY_FLOAT, 0);
	wrong->array.rank = 1;
	int wrong_slot = heap_alloc_page(wrong);
	assert(!snapshot(LOAD, wrong_slot) && !snapshot(SAVE, wrong_slot));
	assert(heap_get_page(wrong_slot) == wrong);
	heap_unref(wrong_slot);
	struct page *rank = copy_page(saved);
	rank->array.rank = 2;
	int rank_slot = heap_alloc_page(rank);
	assert(!snapshot(LOAD, rank_slot) && !snapshot(SAVE, rank_slot));
	rank->array.rank = 1;
	heap_unref(rank_slot);
#ifndef ADVLOG_BASELINE
	assert(!AnteaterADVLogList_Save(NULL) && !AnteaterADVLogList_Load(NULL));
#endif
	verify_restored();
	puts("PASS: null, all truncated prefixes, wrong types/ranks, malformed fields and trailing data leave live logs intact");

	for (int i = 0; i < 100; i++) {
		assert(snapshot(LOAD, image));
		assert(snapshot(SAVE, check));
		expect_image(heap_get_page(check), saved);
	}
	stack_push(true); invoke(SET_ENABLE);
	invoke(CLEAR);
	for (int i = 0; i < 1010; i++) {
		if (i) invoke(NEW_PAGE);
		char text[16]; snprintf(text, sizeof(text), "%d", i);
		add_pair(ADD_TEXT, text, "window");
	}
	assert(call(NUM_LOGS) == 1000);
	expect_string(GET_TEXT, 0, 0, "10");
	expect_string(GET_TEXT, 999, 0, "1009");
	assert(snapshot(SAVE, check));
	invoke(CLEAR);
	assert(snapshot(LOAD, check));
	assert(call(NUM_LOGS) == 1000);
	expect_string(GET_TEXT, 0, 0, "10");
	expect_string(GET_TEXT, 999, 0, "1009");
	invoke(CLEAR);
	struct page *legacy = NULL;
	struct string *legacy_text = make_string("legacy", 6), *legacy_output = NULL;
	ADVLogList_AddText(&legacy_text);
	ADVLogList_AddVoice(77);
	assert(ADVLogList_Save(&legacy));
	ADVLogList_Clear();
	assert(ADVLogList_Load(&legacy));
	/* Keep the documented old-library leading blank page convention. */
	assert(ADVLogList_GetNumofADVLog() == 2);
	ADVLogList_GetADVLogText(1, 0, &legacy_output);
	assert(!strcmp(legacy_output->text, "legacy"));
	assert(ADVLogList_GetADVLogVoice(1, 0) == 77);
	free_string(legacy_output);
	free_page(legacy);
	legacy = NULL;
	ADVLogList_Clear();
	voice_by_name = true;
	AnteaterADVEngine_ADVLogList_AddVoice_by_name(legacy_text);
	assert(ADVLogList_Save(&legacy));
	ADVLogList_Clear();
	assert(ADVLogList_Load(&legacy));
	legacy_output = NULL;
	AnteaterADVEngine_ADVLogList_GetADVLogVoice_by_name(1, 0, &legacy_output);
	assert(!strcmp(legacy_output->text, "legacy"));
	free_string(legacy_output);
	ADVLogList_AddVoice(88);
	assert(ADVLogList_GetADVLogVoice(1, 0) == 0 && ADVLogList_GetADVLogVoice(1, 1) == 88);
	ADVLogList_Clear();
	free_page(legacy);
	free_string(legacy_text);
	voice_by_name = false;
	puts("PASS: old numeric and named voice snapshots retain their existing format and page convention");
	heap_unref(image); heap_unref(check);
	for (size_t i = 1; i < heap_size; i++)
		assert(heap[i].ref == 0);
	puts("PASS: repeated snapshots and wrapped 1000-page history preserve ownership and chronological order");
	return 0;
}
