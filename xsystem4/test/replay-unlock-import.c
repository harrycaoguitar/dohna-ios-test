#define SDL_MAIN_HANDLED
#define VM_PRIVATE
#include "../src/savedata.c"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "savedata.h"
#include "system4/ain.h"
#include "system4/file.h"
#include "system4/savefile.h"
#include "system4/ain.h"
#include "system4/utfsjis.h"
#include "xsystem4.h"
#include "vm.h"
#include "vm/heap.h"
#include "vm/page.h"
#include "asset_manager.h"

#ifdef _WIN32
#define setenv(key, value, replace) _putenv_s(key, value)
#endif

int main(int argc, char **argv)
{
	assert(argc == 3);
	int error;
	config.game_name = "Replay unlock import regression";
	char save_dir[4096];
	assert(snprintf(save_dir, sizeof(save_dir), "%s/replay-unlock-import", argv[1]) < (int)sizeof(save_dir));
	config.save_dir = save_dir;
	assert(!mkdir_p(config.save_dir));
	assert(setenv("XSYSTEM4_REPLAY_UNLOCK_FILE", argv[2], 1) == 0);
	assert(ain = ain_open("../GameData_iPad/dohnadohna.ain", &error));
	heap_init();
	assert(ain_get_struct(ain, "Collection") >= 0);
	char *save_path = savedir_path("Collection.asd");
	char *backup_path = xmalloc(strlen(save_path) + sizeof(".before-replay-unlock.bak"));
	sprintf(backup_path, "%s.before-replay-unlock.bak", save_path);
	char *marker_path = xmalloc(strlen(save_path) + sizeof(".replay-unlock-v1"));
	sprintf(marker_path, "%s.replay-unlock-v1", save_path);
	remove(save_path); remove(backup_path); remove(marker_path);
	FILE *old_file = file_open_utf8(save_path, "wb"); assert(old_file);
	static const char old[] = "old-player-collection";
	assert(fwrite(old, 1, sizeof(old) - 1, old_file) == sizeof(old) - 1 && !fclose(old_file));
	assert(import_replay_collection_seed());
	assert(file_exists(backup_path) && file_exists(marker_path));
	size_t current_size, seed_size, backup_size;
	uint8_t *current = file_read(save_path, &current_size);
	uint8_t *seed = file_read(argv[2], &seed_size);
	uint8_t *backup = file_read(backup_path, &backup_size);
	assert(current && seed && current_size == seed_size && !memcmp(current, seed, seed_size));
	assert(backup && backup_size == sizeof(old) - 1 && !memcmp(backup, old, backup_size));
	free(current); free(backup);
	static const char modified[] = "later-player-data";
	assert(file_write(save_path, (uint8_t *)modified, sizeof(modified) - 1));
	assert(import_replay_collection_seed());
	current = file_read(save_path, &current_size);
	assert(current && current_size == seed_size && !memcmp(current, seed, current_size));
	free(current);
	// The marker already exists, but a game-written locked catalogue is repaired.
	assert(import_replay_collection_seed());
	current = file_read(save_path, &current_size);
	assert(current && current_size == seed_size && !memcmp(current, seed, current_size));
	backup = file_read(backup_path, &backup_size);
	assert(backup && backup_size == sizeof(old) - 1 && !memcmp(backup, old, backup_size));
	free(current); free(backup);
	char missing_dir[4096];
	assert(snprintf(missing_dir, sizeof(missing_dir), "%s/missing-seed", save_dir) < (int)sizeof(missing_dir));
	config.save_dir = missing_dir;
	assert(!mkdir_p(config.save_dir));
	char *missing_path = savedir_path("Collection.asd");
	assert(file_write(missing_path, (uint8_t *)modified, sizeof(modified) - 1));
	assert(!setenv("XSYSTEM4_REPLAY_UNLOCK_FILE", "missing-seed.asd", 1));
	assert(!import_replay_collection_seed());
	current = file_read(missing_path, &current_size);
	assert(current && current_size == sizeof(modified) - 1 && !memcmp(current, modified, current_size));
	free(current);
	free(missing_path); free(seed);
	free(save_path); free(backup_path); free(marker_path);
	puts("PASS: valid GD v9 seed restores after marker-present save rewrites, keeps first backup, is idempotent and rejects missing seeds without touching data");
	return 0;
}
