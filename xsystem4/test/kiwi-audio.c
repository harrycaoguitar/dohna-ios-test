#include <assert.h>
#include <stdio.h>
#include <math.h>
#define SDL_MAIN_HANDLED
#define VM_PRIVATE
#ifndef KIWI_SOURCE
#define KIWI_SOURCE "../src/hll/KiwiSoundEngine.c"
#endif
#include KIWI_SOURCE
#include "vm/heap.h"
#include "vm/page.h"
#include "system4/file.h"
#include "system4/utfsjis.h"
#include "xsystem4.h"
#include <SDL.h>

enum { PREPARE, PLAY, STOP, LOOPS, GROUP, LENGTH, UNPREPARE, COUNT, NAME,
	VOLUME, DEFAULT_VOLUME, MUTE, SET_VOLUME, SET_MUTE };

static int call(int function)
{
	hll_call(0, function, 0, -1);
	return stack_pop().i;
}

static int result_slot;

static int read_setting(int function, int group)
{
	stack_push(group);
	stack_push(result_slot);
	stack_push(0);
	assert(call(function));
	return heap_get_page(result_slot)->values[0].i;
}

int main(int argc, char **argv)
{
	assert(argc == 3);
	setvbuf(stdout, NULL, _IONBF, 0);
	bool configured = !strcmp(argv[2], "configured");
	bool legacy = !strcmp(argv[2], "legacy");
	SDL_setenv("SDL_AUDIODRIVER", "dummy", 1);
	assert(!SDL_Init(SDL_INIT_AUDIO));
	use_gbk = true;
	config.game_dir = argv[1];
	config.ain_filename = "dohnadohna.ain";
	config.ex_path = path_join(argv[1], "dohnadohnaEx.ex");
	if (configured) {
		config.mixer_nr_channels = 2;
		config.mixer_channels = xcalloc(2, sizeof(char *));
		config.mixer_channels[0] = strdup("user-zero");
		config.mixer_channels[1] = strdup("user-one");
		config.mixer_volumes = xcalloc(2, sizeof(int));
		config.mixer_volumes[0] = 23;
		config.mixer_volumes[1] = 45;
	}
	asset_manager_init();
	struct ain_type integer = { .data = AIN_INT };
	struct ain_type boolean = { .data = AIN_BOOL };
	struct ain_type text = { .data = AIN_STRING };
	struct ain_hll_argument id = { .type = { .data = AIN_INT } };
	struct ain_hll_argument prepare[] = {
		{ .type = { .data = AIN_INT } }, { .type = { .data = AIN_STRING } },
		{ .type = { .data = AIN_STRING } }, { .type = { .data = AIN_BOOL } },
	};
	struct ain_hll_argument name[] = {
		{ .type = { .data = AIN_INT } },
		{ .type = { .data = AIN_WRAP, .array_type = &text } },
	};
	struct ain_hll_argument get_volume[] = {
		{ .type = { .data = AIN_INT } },
		{ .type = { .data = AIN_WRAP, .array_type = &integer } },
	};
	struct ain_hll_argument get_mute[] = {
		{ .type = { .data = AIN_INT } },
		{ .type = { .data = AIN_WRAP, .array_type = &boolean } },
	};
	struct ain_hll_argument set_volume[] = {
		{ .type = { .data = AIN_INT } }, { .type = { .data = AIN_INT } },
	};
	struct ain_hll_function functions[] = {
		{ .name = "Prepare", .nr_arguments = 4, .arguments = prepare, .return_type = { .data = AIN_BOOL } },
		{ .name = "Play", .nr_arguments = 1, .arguments = &id, .return_type = { .data = AIN_BOOL } },
		{ .name = "Stop", .nr_arguments = 1, .arguments = &id, .return_type = { .data = AIN_BOOL } },
		{ .name = "GetLoopCount", .nr_arguments = 1, .arguments = &id, .return_type = { .data = AIN_INT } },
		{ .name = "GetGroupNum", .nr_arguments = 1, .arguments = &id, .return_type = { .data = AIN_INT } },
		{ .name = "GetLength", .nr_arguments = 1, .arguments = &id, .return_type = { .data = AIN_INT } },
		{ .name = "Unprepare", .nr_arguments = 1, .arguments = &id, .return_type = { .data = AIN_BOOL } },
		{ .name = "GetMixerNumof", .return_type = { .data = AIN_INT } },
		{ .name = "GetMixerName", .nr_arguments = 2, .arguments = name, .return_type = { .data = AIN_BOOL } },
		{ .name = "GetMixerVolume", .nr_arguments = 2, .arguments = get_volume, .return_type = { .data = AIN_BOOL } },
		{ .name = "GetMixerDefaultVolume", .nr_arguments = 2, .arguments = get_volume, .return_type = { .data = AIN_BOOL } },
		{ .name = "GetMixerMute", .nr_arguments = 2, .arguments = get_mute, .return_type = { .data = AIN_BOOL } },
		{ .name = "SetMixerVolume", .nr_arguments = 2, .arguments = set_volume, .return_type = { .data = AIN_BOOL } },
		{ .name = "SetMixerMute", .nr_arguments = 2, .arguments = set_volume, .return_type = { .data = AIN_BOOL } },
	};
	struct ain_library library = { .name = "KiwiSoundEngine", .nr_functions = 14, .functions = functions };
	if (legacy) {
		functions[PREPARE].nr_arguments = 3;
		prepare[2].type.data = AIN_BOOL;
	}
	struct ain program = { .version = 14, .minor_version = 1, .nr_libraries = 1, .libraries = &library };
	ain = &program;
	stack = calloc(256, sizeof(*stack));
	assert(stack);
	heap_init();
	init_libraries();
	audio_init();
	struct page *result = alloc_page(ARRAY_PAGE, AIN_ARRAY_INT, 1);
	result->array.rank = 1;
	result_slot = heap_alloc_page(result);
	for (int streaming = 0; streaming <= 1; streaming++) {
		stack_push(12);
		stack_push(heap_alloc_string(make_string("1", 1)));
		if (!legacy)
			stack_push(heap_alloc_string(make_string("", 0)));
		stack_push(streaming);
		assert(call(PREPARE));
		stack_push(12);
		int loops = call(LOOPS);
		printf("registered Prepare: streaming=%d loops=%d\n", streaming, loops);
		assert(loops == (streaming ? 0 : 1));
		stack_push(12); assert(call(GROUP) == (legacy ? 0 : 8));
		stack_push(12); assert(call(LENGTH) == 5077);
		stack_push(12); assert(call(PLAY));
		SDL_Delay(80);
		assert(audio_get_pos(12) > 0);
		stack_push(12); assert(call(STOP));
	}
	if (legacy) {
		stack_push(12); assert(call(UNPREPARE));
		heap_unref(result_slot);
		assert(call(COUNT) == 0);
		SDL_Quit();
		free(stack);
		puts("PASS: the legacy three-argument Prepare ABI and existing fallback mixer configuration remain compatible");
		return 0;
	}
	stack_push(12);
	stack_push(heap_alloc_string(make_string("1", 1)));
	stack_push(heap_alloc_string(make_string("unsupported-filter", 18)));
	stack_push(0);
	assert(!call(PREPARE));
	stack_push(12); assert(call(LOOPS) == 0);
	puts("PASS: four-argument Prepare preserves streaming, plays real Ogg via dummy audio, and rejects unsupported filters without replacing the channel");
	const char *voices[] = { "12", "10", "1" };
	for (int i = 0; i < 3; i++) {
		stack_push(12);
		stack_push(heap_alloc_string(make_string(voices[i], strlen(voices[i]))));
		stack_push(heap_alloc_string(make_string("", 0)));
		stack_push(0);
		assert(call(PREPARE));
		stack_push(12); assert(call(GROUP) == i + 6);
		stack_push(12); assert(call(LOOPS) == 1);
		stack_push(12); assert(call(LENGTH) > 0);
	}
	puts("PASS: real voices 12, 10 and 1 route to their timemap groups 6, 7 and 8");

	assert(call(COUNT) == 9);
	for (int i = 0; i < 9; i++) {
		int expected = configured && i < 2 ? (i == 0 ? 23 : 45) : (i == 3 ? 100 : 80);
		assert(read_setting(VOLUME, i) == expected);
		assert(read_setting(DEFAULT_VOLUME, i) == expected);
		int slot = heap_alloc_string(make_string("old", 3));
		stack_push(i); stack_push(slot); assert(call(NAME));
		const char *actual = heap_get_string(slot)->text;
		if (configured && i < 2)
			assert(!strcmp(actual, i == 0 ? "user-zero" : "user-one"));
		else {
			char numeric[16]; snprintf(numeric, sizeof(numeric), "%d", i);
			assert(!strcmp(actual, numeric));
		}
		heap_unref(slot);
	}
	for (int i = 6; i <= 8; i++) {
		stack_push(i); stack_push(37); assert(call(SET_VOLUME));
		assert(read_setting(VOLUME, i) == 37);
		assert(read_setting(DEFAULT_VOLUME, i) == 80);
		stack_push(i); stack_push(1); assert(call(SET_MUTE));
		assert(read_setting(MUTE, i) == 1);
		assert(audio_get_group_volume(i) == 0);
		stack_push(i); stack_push(0); assert(call(SET_MUTE));
		assert(read_setting(MUTE, i) == 0);
		assert(fabsf(audio_get_group_volume(i) - 0.37f) < 0.001f);
	}
	puts("PASS: EX groups 0..8 have consistent names, volume/mute controls and preserved existing user settings");
	stack_push(12); assert(call(UNPREPARE));
	heap_unref(result_slot);
	for (size_t i = 1; i < heap_size; i++)
		assert(heap[i].ref == 0);
	assert(stack_ptr == 0);
	SDL_Quit();
	free(stack);
	return 0;
}
