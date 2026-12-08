#define SDL_MAIN_HANDLED
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "system4/file.h"

enum { NORMAL, OPEN_FAIL, WRITE_FAIL, CLOSE_FAIL, REPLACE_FAIL };
static int failure, closes;
static FILE *test_open(const char *path, const char *mode)
{
	if (failure == OPEN_FAIL && strchr(mode, 'w')) { errno = EACCES; return NULL; }
	return file_open_utf8(path, mode);
}
static size_t test_write(const void *data, size_t size, size_t count, FILE *file)
{
	if (failure == WRITE_FAIL) { fputc('{', file); errno = ENOSPC; return 0; }
	return fwrite(data, size, count, file);
}
static int test_close(FILE *file)
{
	closes++;
	int result = fclose(file);
	if (failure == CLOSE_FAIL) { errno = ENOSPC; return EOF; }
	return result;
}
static bool test_replace(const char *from, const char *to)
{
	if (failure == REPLACE_FAIL) { errno = EACCES; return false; }
	return replace_file_utf8(from, to);
}
#define file_open_utf8 test_open
#define fwrite test_write
#define fclose test_close
#define replace_file_utf8 test_replace
#ifndef JSON_ATOMIC_SOURCE
#define JSON_ATOMIC_SOURCE "../src/savedata.c"
#endif
#include JSON_ATOMIC_SOURCE
#undef file_open_utf8
#undef fwrite
#undef fclose
#undef replace_file_utf8

int main(int argc, char **argv)
{
	assert(argc == 2); config.save_dir = argv[1];
	const char *filename = "test-json-atomic.json", *old = "{\"old\":true}";
	char *path = savedir_path(filename);
	char temp[4096]; snprintf(temp, sizeof(temp), "%s.%ld.tmp", path, (long)getpid());
	cJSON *object = cJSON_CreateObject(); cJSON_AddTrueToObject(object, "new");
	for (failure = OPEN_FAIL; failure <= REPLACE_FAIL; failure++) {
		FILE *file = file_open_utf8(path, "wb"); assert(file);
		assert(fputs(old, file) >= 0 && !fclose(file)); closes = 0;
		assert(!save_json(filename, object));
		file = file_open_utf8(path, "rb"); assert(file);
		char bytes[64] = {0}; assert(fread(bytes, 1, sizeof(bytes)-1, file) == strlen(old));
		assert(!fclose(file) && !strcmp(bytes, old));
		assert(closes == (failure == OPEN_FAIL ? 0 : 1));
		assert(!file_exists(temp));
		printf("PASS: failure%d preserves original JSON and closes temporary stream\n", failure);
	}
	failure = NORMAL; assert(save_json(filename, object));
	assert(backup_save_file(filename));
	char backup[4096]; snprintf(backup, sizeof(backup), "%s.bak", path);
	size_t original_size, backup_size;
	uint8_t *original = file_read(path, &original_size), *copy = file_read(backup, &backup_size);
	assert(original && copy && original_size == backup_size && !memcmp(original, copy, backup_size)); free(copy);
	failure = WRITE_FAIL; assert(!backup_save_file(filename));
	copy = file_read(backup, &backup_size);
	assert(copy && original_size == backup_size && !memcmp(original, copy, backup_size));
	free(original); free(copy); failure = NORMAL;
	assert(backup_save_file("test-no-save-yet.asd"));
	assert(!remove_utf8(backup));
	puts("PASS: backup is byte-exact; failed backup preserves prior backup and absent first-run files are harmless");
	cJSON *loaded = load_json(filename); assert(loaded && cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(loaded, "new")));
	assert(!file_exists(temp)); cJSON_Delete(loaded); cJSON_Delete(object);
	assert(!remove_utf8(path)); free(path);
	puts("PASS: successful JSON save atomically replaces the old contents"); return 0;
}
