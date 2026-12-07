#define SDL_MAIN_HANDLED
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include "system4/ain.h"
#include "system4/string.h"
#include "vm.h"
#include "vm/heap.h"
#include "xsystem4.h"
#include "audio.h"
#include "parts.h"
#include "parts/parts_internal.h"
#include "gfx/private.h"
#include "sact.h"

enum { CREATE, RELEASE, PLAY, SET_TIME, IS_END, END_TIME, CURRENT_TIME, NUM_FUNCTIONS };
enum { PART = 75001, SOUND = 88001, GROUP = 8 };

static int call(int function)
{
	hll_call(0, function, 0, -1);
	assert(stack_ptr == 1);
	return stack_pop().i;
}

static int query(int function, int no, int state)
{
	stack_push(no); stack_push(state);
	return call(function);
}

static bool create(int no, const char *filename, int sound, int state)
{
	stack_push(no);
	stack_push(heap_alloc_string(make_string(filename, strlen(filename))));
	stack_push(sound); stack_push(GROUP);
	stack_push(16); stack_push(128); stack_push(128); stack_push(state);
	return call(CREATE);
}

static bool play(int msec)
{
	stack_push(PART); stack_push(msec); stack_push(1);
	return call(PLAY);
}

static void seek(int msec)
{
	stack_push(PART); stack_push(msec); stack_push(1);
	hll_call(0, SET_TIME, 0, -1);
	assert(stack_ptr == 0);
}

static uint64_t frame_hash(int *colored)
{
	struct parts *part = parts_try_get(PART);
	assert(part && part->sprites[0].type == PARTS_SPRITE_MOVIE);
	Texture *texture = &part->sprites[0].common.texture;
	assert(texture->w == 1280 && texture->h == 720);
	SDL_Color *data = gfx_get_pixels(texture);
	uint64_t hash = UINT64_C(14695981039346656037);
	*colored = 0;
	for (int i = 0; i < texture->w * texture->h; i++) {
		assert(data[i].a == 255);
		if (data[i].r > 20 || data[i].g > 20 || data[i].b > 20) (*colored)++;
		const uint8_t *bytes = (const uint8_t *)&data[i];
		for (int b = 0; b < 4; b++) hash = (hash ^ bytes[b]) * UINT64_C(1099511628211);
	}
	free(data);
	assert(glGetError() == GL_NO_ERROR);
	return hash;
}

int main(int argc, char **argv)
{
	assert(argc >= 2);
	setvbuf(stdout, NULL, _IONBF, 0);
	SDL_SetMainReady();
	SDL_setenv("SDL_AUDIODRIVER", "dummy", 1);
	config.game_name = "APEG Parts movie regression";
	config.game_dir = ".";
	config.view_width = 1280; config.view_height = 720;
	config.text_x_scale = 1;
	config.font_paths[0] = config.font_paths[1] = "C:/Windows/Fonts/arial.ttf";
	config.default_volume = 100;
	config.mixer_nr_channels = 9;
	config.mixer_channels = xcalloc(9, sizeof(char *));
	config.mixer_volumes = xcalloc(9, sizeof(int));
	for (int i = 0; i < 9; i++) {
		config.mixer_channels[i] = strdup(i ? "movie-group" : "Master");
		config.mixer_volumes[i] = 100;
	}
	struct ain_hll_argument integers[8] = {0}, create_args[8] = {0};
	for (int i = 0; i < 8; i++) {
		integers[i].type.data = create_args[i].type.data = AIN_INT;
	}
	create_args[1].type.data = AIN_STRING;
	struct ain_hll_function functions[] = {
		{.name="CreatePartsMovie",.nr_arguments=8,.arguments=create_args,.return_type={.data=AIN_BOOL}},
		{.name="ReleasePartsMovie",.nr_arguments=2,.arguments=integers,.return_type={.data=AIN_BOOL}},
		{.name="PlayPartsMovie",.nr_arguments=3,.arguments=integers,.return_type={.data=AIN_BOOL}},
		{.name="SetMovieTime",.nr_arguments=3,.arguments=integers},
		{.name="IsEndPartsMovie",.nr_arguments=2,.arguments=integers,.return_type={.data=AIN_BOOL}},
		{.name="GetPartsMovieEndTime",.nr_arguments=2,.arguments=integers,.return_type={.data=AIN_INT}},
		{.name="GetPartsMovieCurrentTime",.nr_arguments=2,.arguments=integers,.return_type={.data=AIN_INT}}
	};
	struct ain_library library = {.name="PartsEngine",.nr_functions=NUM_FUNCTIONS,.functions=functions};
	struct ain program = {.version=14,.minor_version=1,.nr_libraries=1,.libraries=&library};
	ain = &program;
	ain_index_functions(&program);
	gfx_init();
	SDL_HideWindow(sdl.window);
	while (glGetError() != GL_NO_ERROR) {}
	stack = xcalloc(256, sizeof(*stack));
	heap_init();
	init_libraries();
	audio_init();
	config.game_dir = argv[1];
	bool supported = true;
	for (int i = 0; i < NUM_FUNCTIONS; i++) {
		if (!library_function_exists(0, i)) {
			printf("MISSING PartsEngine.%s\n", functions[i].name);
			supported = false;
		}
	}
	if (!supported) {
		bool result = create(PART, "Movie/Op.apeg", SOUND, 1);
		printf("BASELINE actual HLL CreatePartsMovie=%d; modern movie API unavailable\n", result);
		assert(!result);
		return 2;
	}
	assert(!create(PART, "Movie/missing.apeg", SOUND, 1));
	assert(!create(PART, "dohnadohna.ain", SOUND, 1));
	assert(!parts_try_get(PART));
	assert(!create(PART, "Movie/Op.apeg", SOUND, 0));
	assert(!create(PART, "Movie/Op.apeg", SOUND, 99));
	assert(create(PART, "Movie/Op.apeg", SOUND, 1));
	assert(audio_id_exists(SOUND) && !audio_is_playing(SOUND));
	assert(audio_get_group(SOUND) == GROUP);
	int duration = query(END_TIME, PART, 1);
	printf("APEG 1280x720 end=%dms audio=%dms group=%d\n", duration, audio_get_length(SOUND), audio_get_group(SOUND));
	assert(duration == 102566 && audio_get_length(SOUND) > 100000);
	assert(query(CURRENT_TIME, PART, 1) == 0 && !query(IS_END, PART, 1));
	glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ZERO, GL_ONE);
	seek(3000);
	GLint src_rgb, dst_rgb, src_alpha, dst_alpha;
	glGetIntegerv(GL_BLEND_SRC_RGB, &src_rgb); glGetIntegerv(GL_BLEND_DST_RGB, &dst_rgb);
	glGetIntegerv(GL_BLEND_SRC_ALPHA, &src_alpha); glGetIntegerv(GL_BLEND_DST_ALPHA, &dst_alpha);
	assert(src_rgb == GL_ONE && dst_rgb == GL_ONE && src_alpha == GL_ZERO && dst_alpha == GL_ONE);
	glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
	int colored;
	uint64_t first = frame_hash(&colored);
	printf("GL 3000ms colored=%d hash=%016" PRIx64 "\n", colored, first);
	assert(colored > 10000 && query(CURRENT_TIME, PART, 1) == 3000);
	SDL_Delay(30); PE_Update(30, true);
	assert(frame_hash(&colored) == first && query(CURRENT_TIME, PART, 1) == 3000);
	seek(12000);
	uint64_t second = frame_hash(&colored);
	printf("GL 12000ms colored=%d hash=%016" PRIx64 "\n", colored, second);
	assert(colored > 10000 && second != first);
	seek(3000);
	assert(frame_hash(&colored) == first);
	assert(play(3000));
	assert(audio_is_playing(SOUND));
	SDL_Delay(120); PE_Update(120, true);
	int video_time = query(CURRENT_TIME, PART, 1), audio_time = audio_get_pos(SOUND);
	printf("play-at 3000ms video=%d audio=%d\n", video_time, audio_time);
	assert(video_time >= 3100 && audio_time >= 3000 && abs(video_time-audio_time) < 500);
	assert(frame_hash(&colored) != first);
	seek(-10); assert(query(CURRENT_TIME, PART, 1) == 0);
	seek(duration + 1000);
	assert(query(CURRENT_TIME, PART, 1) == duration && query(IS_END, PART, 1));
	assert(play(duration - 80));
	SDL_Delay(120); PE_Update(120, true);
	assert(query(IS_END, PART, 1) && query(CURRENT_TIME, PART, 1) == duration);
	assert(!query(RELEASE, PART, 0));
	int sprite_no = parts_try_get(PART)->sprites[0].movie.sprite_no;
	GLuint texture = parts_try_get(PART)->sprites[0].common.texture.handle;
	assert(query(RELEASE, PART, 1));
	assert(!audio_id_exists(SOUND) && !sact_try_get_sprite(sprite_no) && !glIsTexture(texture));
	assert(!query(RELEASE, PART, 1) && !play(0));
	// Replacing a movie in the same state and sound ID must release the old decoder.
	assert(create(PART, "Movie/Op.apeg", SOUND, 1));
	assert(play(500));
	assert(create(PART, "Movie/Op.apeg", SOUND, 1));
	assert(audio_id_exists(SOUND) && play(700));
	PE_ReleaseParts(PART);
	assert(!audio_id_exists(SOUND));
	assert(create(PART, "Movie/Op.apeg", 0, 1));
	assert(play(12000));
	assert(frame_hash(&colored) == second);
	PE_Reset();
	assert(!audio_id_exists(SOUND) && glGetError() == GL_NO_ERROR);
	puts("PASS: actual HLL APEG Create/Play; non-black GL frames; embedded Ogg group/clock; seek/clamp/end; replacement/release/reset");
	return 0;
}
