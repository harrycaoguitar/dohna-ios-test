#define SDL_MAIN_HANDLED
#include <assert.h>
#include <stdio.h>
#include "system4/ain.h"
#include "system4/file.h"
#include "system4/string.h"
#include "vm.h"
#include "vm/heap.h"
#include "vm/page.h"
#include "savedata.h"
#ifndef MIXER_PREFERENCES_SOURCE
#define MIXER_PREFERENCES_SOURCE "../src/audio_mixer.c"
#endif
#include MIXER_PREFERENCES_SOURCE
#ifdef MIXER_BASELINE_WITHOUT_PREFERENCES
static const char mixer_preferences_file[] = "xsystem4-mixer.json";
static bool mixer_load_preferences(void) { return false; }
#endif

int main(void)
{
	setvbuf(stdout, NULL, _IONBF, 0); SDL_SetMainReady();
	SDL_setenv("SDL_AUDIODRIVER", "dummy", 1); assert(!SDL_Init(SDL_INIT_AUDIO));
	char *base = SDL_GetPrefPath("xsystem4-tests", "mixer-preferences"); assert(base);
	char leaf[80]; snprintf(leaf, sizeof(leaf), "run-%llu-%u", (unsigned long long)SDL_GetPerformanceCounter(), SDL_GetTicks());
	config.save_dir = path_join(base, leaf); SDL_free(base); assert(!mkdir_p(config.save_dir));
	config.mixer_nr_channels = 2;
	char *names[] = {"Master", "BGM"}; int defaults[] = {80, 80};
	config.mixer_channels = names; config.mixer_volumes = defaults;
	struct ain_variable member = {.name="value", .type={.data=AIN_INT}};
	struct ain_struct structure = {.name="CASConfigData", .nr_members=1, .members=&member};
	struct ain program = {.version=14,.nr_structures=1,.structures=&structure};
	ain = &program; heap_init(); mixer_init();
	int slot = alloc_struct(0);
	struct page *roots = alloc_page(ARRAY_PAGE, AIN_ARRAY_INT, 1);
	roots->array.struct_type = 0; roots->array.rank = 1; roots->array.elem_slots = 1;
	roots->values[0].i = slot;
	assert(mixer_set_volume(1,24) && mixer_set_mute(1,1));
	assert(struct_save_file("settings.asd", roots, true, false));
	char *pref = path_join(config.save_dir, mixer_preferences_file);
	bool written = file_exists(pref);
	printf("Actual configuration save produced native mixer preference file: %d\n", written);
	assert(written);
	assert(mixer_set_volume(1,80) && mixer_set_mute(1,0));
	assert(mixer_load_preferences());
	int volume, mute;
	assert(mixer_get_volume(1,&volume) && mixer_get_mute(1,&mute));
	printf("Actual CASConfigData SerializeStruct -> native preference save -> reload: BGM %d mute%d\n",volume,mute);
	assert(volume == 24 && mute == 1);
	// An unrelated graph must not capture transient playback adjustments.
	structure.name = "GameState"; mixer_set_volume(1,45);
	assert(struct_save_file("game.asd",roots,true,false));
	assert(mixer_load_preferences()); mixer_get_volume(1,&volume); assert(volume==24);
	// Validation is transactional, including out-of-range values and group names.
	size_t len; char *good = file_read(pref,&len); assert(good);
	cJSON *doc=cJSON_ParseWithOpts(good,NULL,true); assert(doc);
	cJSON *second=cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(doc,"mixers"),1);
	cJSON_SetNumberValue(cJSON_GetObjectItemCaseSensitive(second,"volume"),101);
	char *bad=cJSON_PrintUnformatted(doc); assert(file_write(pref,(uint8_t*)bad,strlen(bad)));
	mixer_set_volume(0,63); mixer_set_volume(1,45);
	assert(!mixer_load_preferences());
	mixer_get_volume(0,&volume); assert(volume==63); mixer_get_volume(1,&volume); assert(volume==45);
	free(bad); cJSON_Delete(doc);
	assert(file_write(pref,(uint8_t*)good,len)); free(good);
	SDL_CloseAudioDevice(audio_device); audio_device=0;
	char *file=path_join(config.save_dir,"settings.asd");remove_utf8(file);free(file);
	file=path_join(config.save_dir,"game.asd");remove_utf8(file);free(file);
	remove_utf8(pref);free(pref);assert(!rmdir_utf8(config.save_dir));
	free(config.save_dir);config.save_dir=NULL;roots->values[0].i=-1;free_page(roots);heap_unref(slot);
	puts("PASS: native audio preferences persist only explicit configuration saves, preserve default volumes and reject invalid documents atomically");
	return 0;
}
