#include <assert.h>
#include <limits.h>
#include <stdio.h>
#define SDL_MAIN_HANDLED
#define VM_PRIVATE
#ifndef SYSTEM_SERVICE_SOURCE
#define SYSTEM_SERVICE_SOURCE "../src/hll/SystemService.c"
#endif
#include SYSTEM_SERVICE_SOURCE
#include "vm/heap.h"
#include "vm/page.h"

enum { SAVE, LOAD, SET, GET, EXISTS, NUMOF, WINDOW, CURSOR };

static void clear_state(void)
{
	for (int i = 0; i < nr_game_variables; i++) {
		free_string(game_variables[i].key);
		free_string(game_variables[i].value);
	}
	free(game_variables);
	game_variables = NULL;
	nr_game_variables = 0;
	window_settings = (struct window_settings){0};
	memset(mouse_cursor_config, 0, sizeof(mouse_cursor_config));
}

static int call(int fn)
{
	hll_call(0, fn, 0, -1);
	return stack_pop().i;
}

static void put_bytes(const char *key, const char *value, size_t len)
{
	stack_push(heap_alloc_string(make_string(key, strlen(key))));
	stack_push(heap_alloc_string(make_string(value, len)));
	hll_call(0, SET, 0, -1);
	assert(stack_ptr == 0);
}

static void put(const char *key, const char *value)
{
	put_bytes(key, value, strlen(value));
}

static void expect_bytes(const char *key, const char *value, size_t len)
{
	stack_push(heap_alloc_string(make_string(key, strlen(key))));
	int slot = call(GET);
	struct string *s = heap_get_string(slot);
	assert(s->size == len && !memcmp(s->text, value, len));
	heap_unref(slot);
}

static bool snapshot(int fn, int slot)
{
	int ref = heap[slot].ref;
	struct game_variable *before = game_variables;
	int count = nr_game_variables;
	struct window_settings settings = window_settings;
	int cursor[NR_MOUSE_CURSOR_CONFIG];
	memcpy(cursor, mouse_cursor_config, sizeof(cursor));
	stack_push(slot);
	bool ok = call(fn);
	assert(stack_ptr == 0 && heap[slot].ref == ref);
	if (!ok) {
		assert(game_variables == before && nr_game_variables == count);
		assert(!memcmp(&window_settings, &settings, sizeof(settings)));
		assert(!memcmp(mouse_cursor_config, cursor, sizeof(cursor)));
	}
	return ok;
}

static int read_setting(int fn, int type, int output)
{
	stack_push(type);
	stack_push(output);
	stack_push(0);
	assert(call(fn));
	return heap_get_page(output)->values[0].i;
}

int main(int argc, char **argv)
{
	assert(argc == 2);
	setvbuf(stdout, NULL, _IONBF, 0);
	config.save_dir = argv[1];
	struct ain_type integer = { .data = AIN_INT };
	struct ain_type array = { .data = AIN_ARRAY, .array_type = &integer };
	struct ain_hll_argument image = { .name = "buffer", .type = { .data = AIN_WRAP, .array_type = &array } };
	struct ain_hll_argument strings[] = {
		{ .name = "key", .type = { .data = AIN_STRING } },
		{ .name = "value", .type = { .data = AIN_STRING } },
	};
	struct ain_hll_argument setting[] = {
		{ .name = "type", .type = { .data = AIN_INT } },
		{ .name = "value", .type = { .data = AIN_REF_INT } },
	};
	struct ain_hll_function functions[] = {
		{ .name = "Save", .nr_arguments = 1, .arguments = &image, .return_type = { .data = AIN_BOOL } },
		{ .name = "Load", .nr_arguments = 1, .arguments = &image, .return_type = { .data = AIN_BOOL } },
		{ .name = "GameVariable_Set", .nr_arguments = 2, .arguments = strings },
		{ .name = "GameVariable_Get", .nr_arguments = 1, .arguments = strings, .return_type = { .data = AIN_STRING } },
		{ .name = "GameVariable_IsExist", .nr_arguments = 1, .arguments = strings, .return_type = { .data = AIN_BOOL } },
		{ .name = "GameVariable_NumofKey", .return_type = { .data = AIN_INT } },
		{ .name = "GetWindowSetting", .nr_arguments = 2, .arguments = setting, .return_type = { .data = AIN_BOOL } },
		{ .name = "GetMouseCursorConfig", .nr_arguments = 2, .arguments = setting, .return_type = { .data = AIN_BOOL } },
	};
	struct ain_library library = { .name = "SystemService", .nr_functions = 8, .functions = functions };
	struct ain program = { .version = 14, .minor_version = 1, .nr_libraries = 1, .libraries = &library };
	ain = &program;
	stack = calloc(256, sizeof(*stack));
	assert(stack);
	heap_init();
	init_libraries();
	int buffer = heap_alloc_page(NULL);
	struct page *result = alloc_page(ARRAY_PAGE, AIN_ARRAY_INT, 1);
	result->array.rank = 1;
	int output = heap_alloc_page(result);
	assert(snapshot(SAVE, buffer));
	assert(snapshot(LOAD, buffer));
	window_settings = (struct window_settings){ 1, 1, true, true, false, true, false };
	mouse_cursor_config[0] = 9;
	mouse_cursor_config[1] = 1;
	mouse_cursor_config[2] = 1;
	put("alpha", "saved");
	put("bravo", "other");
	put_bytes("", "\x82\xa0\0\xff", 4);
	put("ResetLoadTargetIndex", "saved-request");
	put("ResetLoadType", "saved-type");
	assert(snapshot(SAVE, buffer));
	struct page *saved = heap_get_page(buffer);
	int words = saved->nr_vars;
	clear_state();
	assert(snapshot(LOAD, buffer));
	assert(heap_get_page(buffer) == saved);
	assert(call(NUMOF) == 3);
	expect_bytes("alpha", "saved", 5);
	expect_bytes("", "\x82\xa0\0\xff", 4);
	assert(window_settings.aspect_ratio == 1 && window_settings.scaling_type == 1);
	assert(window_settings.wait_vsync && window_settings.record_pos_size);
	assert(!window_settings.minimize_by_full_screen_inactive && window_settings.back_to_title_confirm);
	assert(!window_settings.close_game_confirm && mouse_cursor_config[0] == 9);
	int expected_settings[] = { 1, 1, 1, 1, 0, 1, 0 };
	for (int i = 0; i < 7; i++)
		assert(read_setting(WINDOW, i, output) == expected_settings[i]);
	assert(read_setting(CURSOR, 0, output) == 1);
	assert(read_setting(CURSOR, 1, output) == 1 && read_setting(CURSOR, 2, output) == 1);
	// Preserve the previously shipped one-policy SSV1 layout.
	int shift = NR_MOUSE_CURSOR_CONFIG - 1;
	struct page *legacy = alloc_page(ARRAY_PAGE, AIN_ARRAY_INT, words - shift);
	legacy->array.rank = 1;
	memcpy(legacy->values, saved->values, 14 * sizeof(*saved->values));
	legacy->values[12].i = 1;
	memcpy(legacy->values + 14, saved->values + 14 + shift, (words - 14 - shift) * sizeof(*saved->values));
	int legacy_slot = heap_alloc_page(legacy); assert(snapshot(LOAD, legacy_slot));
	assert(mouse_cursor_config[0] == 9 && !mouse_cursor_config[1] && !mouse_cursor_config[2]);
	heap_unref(legacy_slot); assert(snapshot(LOAD, buffer));
	assert(mouse_cursor_config[1] == 1 && mouse_cursor_config[2] == 1);
	puts("PASS: registered HLL restores settings, cursor and native strings into a fresh state");

	put("ResetLoadTargetIndex", "current-request");
	put("ResetLoadType", "current-type");
	put("alpha", "changed");
	assert(snapshot(LOAD, buffer));
	expect_bytes("alpha", "saved", 5);
	expect_bytes("ResetLoadTargetIndex", "current-request", 15);
	expect_bytes("ResetLoadType", "current-type", 12);
	assert(call(NUMOF) == 5);
	puts("PASS: snapshot excludes consumed reset keys and preserves a pending live load request");

	put("sentinel", "keep");
	for (int cut = 0; cut < words; cut++) {
		struct page *bad = alloc_page(ARRAY_PAGE, AIN_ARRAY_INT, cut);
		bad->array.rank = 1;
		memcpy(bad->values, saved->values, cut * sizeof(*bad->values));
		int slot = heap_alloc_page(bad);
		assert(!snapshot(LOAD, slot));
		expect_bytes("sentinel", "keep", 4);
		heap_unref(slot);
	}
	int invalid_fields[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 14, 15, 21, 27, 33, 39, 40 };
	for (size_t i = 0; i < sizeof(invalid_fields) / sizeof(*invalid_fields); i++) {
		struct page *bad = copy_page(saved);
		int field = invalid_fields[i] + (invalid_fields[i] >= 14 ? shift : 0);
		assert(field < words);
		bad->values[field].i = INT_MAX;
		int slot = heap_alloc_page(bad);
		assert(!snapshot(LOAD, slot));
		expect_bytes("sentinel", "keep", 4);
		heap_unref(slot);
	}
	struct page *duplicate = copy_page(saved);
	for (int i = 0; i < 5; i++)
		duplicate->values[28 + shift + i].i = "alpha"[i];
	int duplicate_slot = heap_alloc_page(duplicate);
	assert(!snapshot(LOAD, duplicate_slot));
	heap_unref(duplicate_slot);
	const char *transport = "ResetLoadType";
	struct page *request = alloc_page(ARRAY_PAGE, AIN_ARRAY_INT, 15 + shift + 2 + strlen(transport));
	request->array.rank = 1;
	memcpy(request->values, saved->values, (15 + shift) * sizeof(*saved->values));
	request->values[14 + shift].i = 1;
	request->values[15 + shift].i = strlen(transport);
	for (int i = 0; transport[i]; i++)
		request->values[16 + shift + i].i = transport[i];
	request->values[16 + shift + strlen(transport)].i = 0;
	int request_slot = heap_alloc_page(request);
	assert(!snapshot(LOAD, request_slot));
	expect_bytes("ResetLoadType", "current-type", 12);
	heap_unref(request_slot);
	struct page *trailing = alloc_page(ARRAY_PAGE, AIN_ARRAY_INT, words + 1);
	trailing->array.rank = 1;
	memcpy(trailing->values, saved->values, words * sizeof(*saved->values));
	int trailing_slot = heap_alloc_page(trailing);
	assert(!snapshot(LOAD, trailing_slot));
	heap_unref(trailing_slot);
	struct page *wrong = alloc_page(ARRAY_PAGE, AIN_ARRAY_FLOAT, 0);
	wrong->array.rank = 1;
	int wrong_slot = heap_alloc_page(wrong);
	assert(!snapshot(LOAD, wrong_slot) && !snapshot(SAVE, wrong_slot));
	heap_unref(wrong_slot);
	struct page *wrong_rank = copy_page(saved);
	wrong_rank->array.rank = 2;
	int rank_slot = heap_alloc_page(wrong_rank);
	assert(!snapshot(LOAD, rank_slot) && !snapshot(SAVE, rank_slot));
	wrong_rank->array.rank = 1;
	heap_unref(rank_slot);
	puts("PASS: truncated, malformed, duplicate and trailing data never mutate current native state");
	for (int i = 0; i < 100; i++) {
		assert(snapshot(LOAD, buffer));
		assert(snapshot(SAVE, buffer));
	}
	const char *backup_file = "test-backup-registry.asd";
	char *backup_path = savedir_path(backup_file);
	FILE *file = file_open_utf8(backup_path, "wb"); assert(file);
	const uint8_t payload[] = {0, 255, 13, 10, 42};
	assert(fwrite(payload, 1, sizeof(payload), file) == sizeof(payload) && !fclose(file));
	struct string *backup_name = cstr_to_string(backup_file);
	SystemService_AddBackupSaveFileName(backup_name); SystemService_AddBackupSaveFileName(backup_name);
	free_string(backup_name); assert(nr_backup_save_names == 1);
	SystemService_BackupSaveFile();
	char backup_copy[4096]; snprintf(backup_copy, sizeof(backup_copy), "%s.bak", backup_path);
	size_t bytes; uint8_t *copy = file_read(backup_copy, &bytes);
	assert(copy && bytes == sizeof(payload) && !memcmp(copy, payload, bytes)); free(copy);
	assert(!remove_utf8(backup_path) && !remove_utf8(backup_copy)); free(backup_path);
	SystemService_ModuleFini(); assert(!backup_save_names && !nr_backup_save_names);
	puts("PASS: backup registry deduplicates, owns names, creates exact binary backups and cleans up");
	clear_state();
	heap_unref(buffer);
	heap_unref(output);
	for (size_t i = 1; i < heap_size; i++)
		assert(heap[i].ref == 0);
	puts("PASS: repeated replacement balances VM owners and releases native string state");
	free(stack);
	return 0;
}
