#define SDL_MAIN_HANDLED
#include <assert.h>
#include <limits.h>
#include <unistd.h>
#include "savedata.h"
#include "system4/file.h"
#include "system4/little_endian.h"
#include "system4/zlib.h"

static bool fail_commit;
static int commits;
static bool test_commit(const char *path, const void *data, size_t size)
{
	commits++;
	return !fail_commit && save_file_atomic(path, data, size);
}
#define save_file_atomic test_commit
#ifndef PASSREGISTER_SOURCE
#define PASSREGISTER_SOURCE "../src/hll/PassRegister.c"
#endif
#include PASSREGISTER_SOURCE
#undef save_file_atomic

#ifdef _WIN32
#define setenv(key, value, replace) _putenv_s(key, value)
#endif

static bool open_register(const char *name)
{
	struct string *s = cstr_to_string(name);
	bool ok = PassRegister_SetFileName(0, s);
	free_string(s);
	return ok;
}

static bool has(const char *name)
{
	struct string *s = cstr_to_string(name);
	bool ok = PassRegister_ExistText(0, s);
	free_string(s);
	return ok;
}

static void identical(const char *path, const char *expected)
{
	size_t size; char *data = file_read(path, &size);
	assert(data && size == strlen(expected) && !memcmp(data, expected, size));
	free(data);
}

static void psr(const char *path, const uint8_t *raw, size_t size)
{
	size_t bound = zlib_compress_bound(size);
	uint8_t *file = calloc(1, 16 + bound); assert(file);
	memcpy(file, "PSR", 3);
	size_t compressed = zlib_compress(file + 16, bound, raw, size, ZLIB_BEST_COMPRESSION);
	assert(compressed);
	LittleEndian_putDW(file, 8, size); LittleEndian_putDW(file, 12, compressed);
	assert(file_write(path, file, 16 + compressed)); free(file);
}

int main(void)
{
	char dir[1024], seed[1100], target[1100], backup[1150];
	snprintf(dir, sizeof(dir), "%s/xsys4-passregister-%ld", getenv("TEMP"), (long)getpid());
	assert(!mkdir_p(dir)); config.save_dir = dir;
	snprintf(seed, sizeof(seed), "%s/seed.asd", dir);
	snprintf(target, sizeof(target), "%s/AFCGMode.asd", dir);
	snprintf(backup, sizeof(backup), "%s.before-cg-unlock.bak", target);
	const char *old = "{\"integers\":[42],\"strings\":[\"played\"]}";
	const uint8_t raw[] = {0,0,0,0, 3,0,0,0, 'c','g','/','a',0, 'c','g','/','b',0, 'c','g','/','b',0};
	psr(seed, raw, sizeof(raw));
	assert(!setenv("XSYSTEM4_CG_UNLOCK_FILE", "", 1));
	assert(open_register("AFCGMode.asd") && !has("cg/a") && !file_exists(target));
	assert(file_write(target, (uint8_t *)old, strlen(old)));
	assert(!setenv("XSYSTEM4_CG_UNLOCK_FILE", seed, 1));
	assert(open_register("AFCGMode.asd") && has("cg/a") && has("cg/b") && has("played"));
	assert(PassRegister_ExistNumber(0, 42) && registers[0].nr_strings == 3);
	identical(backup, old);
	assert(commits == 1);
	assert(open_register("AFCGMode.asd") && commits == 1 && registers[0].nr_strings == 3);
	assert(!setenv("XSYSTEM4_CG_UNLOCK_FILE", "", 1));
	assert(open_register("AFCGMode.asd") && has("cg/b") && has("played"));
	puts("PASS: legacy JSON merged, own keys and integers retained, exact backup, reload and idempotency");
	assert(!setenv("XSYSTEM4_CG_UNLOCK_FILE", seed, 1));
	assert(open_register("Other.asd") && !has("cg/a") && commits == 1);
	assert(file_write(target, (uint8_t *)old, strlen(old)));
	fail_commit = true;
	assert(!open_register("AFCGMode.asd") && has("played") && !has("cg/a"));
	identical(target, old); identical(backup, old); fail_commit = false;
	puts("PASS: other registries unaffected; failed commit keeps original memory, disk and backup");
	const uint8_t invalid[][9] = {
		{255,255,255,255,0,0,0,0},
		{0,0,0,0,1,0,0,0,'x'},
		{0,0,0,0,255,255,255,255},
		{0,0,0,0,0,0,0,0,1}
	};
	for (size_t i=0; i<sizeof(invalid)/sizeof(invalid[0]); i++) {
		psr(seed, invalid[i], sizeof(invalid[i]));
		assert(!open_register("AFCGMode.asd") && has("played") && !has("cg/a"));
		identical(target, old);
	}
	assert(file_write(seed, (uint8_t *)"PSR", 3));
	assert(!open_register("AFCGMode.asd")); identical(target, old);
	puts("PASS: invalid counts, missing terminators, trailing bytes and truncated header do not modify saves");
	psr(seed, raw, sizeof(raw));
	assert(file_write(target, (uint8_t *)"PSR", 3));
	assert(open_register("AFCGMode.asd") && has("cg/a") && has("cg/b"));
	identical(backup, old);
	PassRegister_fini(); assert(open_register("AFCGMode.asd") && has("cg/a"));
	PassRegister_fini();
	assert(!remove_utf8(target) && !remove_utf8(seed) && !remove_utf8(backup) && !rmdir_utf8(dir));
	assert(!setenv("XSYSTEM4_CG_UNLOCK_FILE", "", 1));
	puts("PASS: corrupt PSR can recover from validated seed; original backup is retained");
	return 0;
}
