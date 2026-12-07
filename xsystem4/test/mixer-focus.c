#define SDL_MAIN_HANDLED
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "system4/ain.h"
#include "vm.h"
#include "vm/heap.h"
#include "xsystem4.h"
#include "gfx/private.h"
#include "gfx/gfx.h"
#include "input.h"
#include "../src/audio_mixer.c"

static void set_global_focus(int value)
{
	stack_push(value); hll_call(0, 0, 0, -1); assert(stack_ptr == 0);
}

static void focus(bool active)
{
	SDL_Event e = {.type = SDL_WINDOWEVENT};
	e.window.event = active ? SDL_WINDOWEVENT_FOCUS_GAINED : SDL_WINDOWEVENT_FOCUS_LOST;
	assert(SDL_PushEvent(&e) == 1); handle_events();
}

static float pcm_peak(void)
{
	float source[512], output[128] = {0};
	for (int i = 0; i < 512; i++) source[i] = .25f;
	sts_mixer_sample_t sample = {.length = 512, .frequency = 44100,
		.audio_format = STS_MIXER_SAMPLE_FORMAT_FLOAT, .data = source};
	int voice = sts_mixer_play_sample(&master->mixer, &sample, 1, 1, 0); assert(voice >= 0);
	audio_callback(NULL, (Uint8 *)output, sizeof(output));
	assert(master->mixer.voices[voice].position > 0);
	sts_mixer_stop_voice(&master->mixer, voice);
	float peak = 0; for (int i = 0; i < 128; i++) peak = fmaxf(peak, fabsf(output[i]));
	return peak;
}

int main(void)
{
	setvbuf(stdout, NULL, _IONBF, 0); SDL_SetMainReady();
	SDL_setenv("SDL_AUDIODRIVER", "dummy", 1); assert(!SDL_Init(SDL_INIT_AUDIO));
	config.game_name = "Window focus audio regression"; config.game_dir = ".";
	config.view_width = config.view_height = 80;
	char *names[] = {"Master", "BGM"}; int volumes[] = {100, 24};
	config.mixer_nr_channels = 2; config.mixer_channels = names; config.mixer_volumes = volumes;
	struct ain_hll_argument arg = {.type = {.data = AIN_INT}};
	struct ain_hll_function fn = {.name = "SetGlobalFocus", .nr_arguments = 1, .arguments = &arg, .return_type = {.data = AIN_VOID}};
	struct ain_library lib = {.name = "KiwiSoundEngine", .nr_functions = 1, .functions = &fn};
	struct ain program = {.version = 14, .nr_libraries = 1, .libraries = &lib};
	ain = &program; heap_init(); stack = xcalloc(64, sizeof(*stack));
	gfx_init(); SDL_HideWindow(sdl.window); SDL_FlushEvents(SDL_FIRSTEVENT, SDL_LASTEVENT);
	init_libraries(); mixer_init(); SDL_PauseAudioDevice(audio_device, 1);
	focus(true); set_global_focus(0); float active = pcm_peak();
	focus(false); float inactive = pcm_peak();
	focus(true); float restored = pcm_peak();
	printf("Actual HLL SetGlobalFocus(0), PCM peaks: active=%.3f inactive=%.3f restored=%.3f\n", active, inactive, restored);
	bool ok = active > .1f && inactive == 0 && restored == active;
	focus(false); set_global_focus(1); float background = pcm_peak();
	printf("Actual HLL SetGlobalFocus(1), inactive PCM peak=%.3f\n", background);
	ok &= background == active;
	set_global_focus(0);
	SDL_Event app = {.type = SDL_APP_WILLENTERBACKGROUND}; assert(SDL_PushEvent(&app) == 1); handle_events();
	float suspended = pcm_peak();
	app.type = SDL_APP_DIDENTERFOREGROUND; assert(SDL_PushEvent(&app) == 1); handle_events();
	float resumed = pcm_peak();
	printf("App background/foreground PCM: %.3f/%.3f\n", suspended, resumed);
	ok &= suspended == 0 && resumed == active;
	int volume, mute; assert(mixer_get_volume(1, &volume) && volume == 24);
	assert(mixer_get_mute(0, &mute) && mute == 0);
	assert(mixer_set_mute(0, 1)); focus(false); focus(true); assert(pcm_peak() == 0);
	assert(mixer_get_mute(0, &mute) && mute == 1);
	assert(mixer_set_mute(0, 0) && pcm_peak() == active);
	SDL_CloseAudioDevice(audio_device); audio_device = 0; exit_libraries(); assert(ok);
	puts("PASS: configured focus mute gates actual PCM, playback advances, foreground resumes, user volume and mute remain unchanged");
	return 0;
}
