#define SDL_MAIN_HANDLED
#include <assert.h>
#include <stdio.h>
#include "system4/ain.h"
#include "system4/file.h"
#include "system4/instructions.h"
#include "vm.h"
#include "vm/heap.h"
#include "vm/page.h"
#include "xsystem4.h"
#include "gfx/private.h"
#include "gfx/gfx.h"
#include "input.h"
static Uint32 clock_value = 60000;
static Uint32 test_ticks(void) { return clock_value; }
#define SDL_GetTicks test_ticks
#include "../src/input.c"
#undef SDL_GetTicks
#include "../src/hll/SystemService.c"
#include "../src/hll/IbisInputEngine.c"

static bool policy(int type, int value)
{
	stack_push(type); stack_push(value); hll_call(32, 28, 0, -1);
	bool ok = stack_pop().i; assert(stack_ptr == 0); return ok;
}

static void physical_motion(void)
{
	SDL_Event e = {.type = SDL_MOUSEMOTION}; e.motion.which = 1;
	e.motion.x = 20; e.motion.y = 20; e.motion.xrel = 1;
	assert(SDL_PushEvent(&e) == 1); handle_events();
}

static void step(void)
{
	hll_call(17, 4, 0, -1); assert(stack_ptr == 0);
}

static int hidden_by_game(void)
{
	hll_call(17, 3, 0, -1); int value = stack_pop().i; assert(stack_ptr == 0); return value;
}

static void manual_hide(bool hide)
{
	stack_push(hide); hll_call(17, 2, 0, -1); assert(stack_pop().i && stack_ptr == 0);
}

int main(int argc, char **argv)
{
	assert(argc == 2);
	setvbuf(stdout, NULL, _IONBF, 0); SDL_SetMainReady();
	config.game_name = "Cursor policy HLL and SDL regression"; config.game_dir = ".";
	char *base = SDL_GetPrefPath("xsystem4-tests", "cursor-policy"); assert(base);
	char leaf[80]; snprintf(leaf, sizeof(leaf), "run-%llu", (unsigned long long)SDL_GetPerformanceCounter());
	config.save_dir = path_join(base, leaf); SDL_free(base); assert(!mkdir_p(config.save_dir));
	config.view_width = config.view_height = 80;
	int error; ain = ain_open(argv[1], &error); assert(ain);
	for (int i = 0; i < ain->nr_libraries; i++) {
		struct ain_library *lib = &ain->libraries[i];
		if (strcmp(lib->name, "SystemService") && strcmp(lib->name, "IbisInputEngine")) {
			free(lib->name); lib->name = strdup("Math"); lib->nr_functions = 0;
		}
	}
	initialize_instructions(ain->version);
	heap_init(); stack = xcalloc(128, sizeof(*stack)); gfx_init(); SDL_HideWindow(sdl.window);
	SDL_FlushEvents(SDL_FIRSTEVENT, SDL_LASTEVENT); init_libraries();
	struct page *output = alloc_page(ARRAY_PAGE, AIN_ARRAY_INT, 1); output->array.rank = 1;
	int slot = heap_alloc_page(output); bool supported = true;
	for (int type = 0; type < 3; type++) {
		bool set = policy(type, 1); stack_push(type); stack_push(slot); stack_push(0); hll_call(32, 29, 0, -1);
		bool got = stack_pop().i; printf("Actual HLL cursor policy%d: set=%d get=%d value=%d\n", type, set, got, output->values[0].i);
		supported &= set && got && output->values[0].i == 1;
	}
	if (!supported) return 1;
	for (int i = 0; i < 3; i++) { mouse_cursor_config[i] = 0; mouse_set_cursor_config(i, false); }
	load_window_settings();
	assert(mouse_cursor_config[0] == 1 && mouse_cursor_config[1] == 1 && mouse_cursor_config[2] == 1);
	puts("PASS: explicit HLL changes persist all three policies in native settings and restore after clearing runtime state");
	assert(!policy(-1, 1) && !policy(3, 1));
	policy(0, 0); policy(1, 0); policy(2, 0); manual_hide(false); physical_motion();
	step(); assert(SDL_ShowCursor(SDL_QUERY) == SDL_ENABLE);
	policy(2, 1); step(); assert(SDL_ShowCursor(SDL_QUERY) == SDL_DISABLE && !hidden_by_game());
	physical_motion(); assert(SDL_ShowCursor(SDL_QUERY) == SDL_ENABLE);
	policy(2, 0); policy(1, 1);
	SDL_Event key = {.type = SDL_KEYDOWN}; key.key.keysym.scancode = SDL_SCANCODE_A; key.key.state = SDL_PRESSED;
	assert(SDL_PushEvent(&key) == 1); handle_events(); assert(SDL_ShowCursor(SDL_QUERY) == SDL_DISABLE);
	physical_motion(); assert(SDL_ShowCursor(SDL_QUERY) == SDL_ENABLE);
	SDL_Event joy = {.type = SDL_CONTROLLERAXISMOTION}; joy.caxis.axis = SDL_CONTROLLER_AXIS_LEFTX; joy.caxis.value = 1;
	assert(SDL_PushEvent(&joy) == 1); handle_events(); assert(SDL_ShowCursor(SDL_QUERY) == SDL_ENABLE);
	joy.caxis.value = 20000; assert(SDL_PushEvent(&joy) == 1); handle_events(); assert(SDL_ShowCursor(SDL_QUERY) == SDL_DISABLE);
	policy(1, 0); assert(SDL_ShowCursor(SDL_QUERY) == SDL_ENABLE);
	policy(0, 1); physical_motion(); clock_value += 2500; handle_events(); assert(SDL_ShowCursor(SDL_QUERY) == SDL_ENABLE);
	clock_value += 2500; handle_events(); assert(SDL_ShowCursor(SDL_QUERY) == SDL_DISABLE);
	policy(0, 0); assert(SDL_ShowCursor(SDL_QUERY) == SDL_ENABLE);
	manual_hide(true); physical_motion(); assert(SDL_ShowCursor(SDL_QUERY) == SDL_DISABLE && hidden_by_game());
	manual_hide(false); assert(SDL_ShowCursor(SDL_QUERY) == SDL_ENABLE && !hidden_by_game());
	heap_unref(slot); assert(glGetError() == GL_NO_ERROR);
	stack_push(1); vm_call(4045, -1); assert(stack_ptr == 0);
	vm_call(4044, -1); assert(stack_pop().i == 1 && stack_ptr == 0);
	physical_motion(); hll_call(17, 4, 0, -1); assert(SDL_ShowCursor(SDL_QUERY) == SDL_DISABLE);
	stack_push(0); vm_call(4045, -1); vm_call(4044, -1);
	assert(stack_pop().i == 0 && stack_ptr == 0 && SDL_ShowCursor(SDL_QUERY) == SDL_ENABLE);
	exit_libraries();
	puts("PASS: original AIN Set/GetHideStepMessageMouseCursor -> SystemService HLL -> Ibis step -> SDL visibility");
	char *settings = path_join(config.save_dir, "WindowSetting.json"); assert(!remove_utf8(settings)); free(settings);
	assert(!rmdir_utf8(config.save_dir)); free(config.save_dir); config.save_dir = NULL;
	puts("PASS: actual HLL policies drive SDL visibility for message steps, keys/joypad and idle; motion restores visibility without overriding manual hide");
	return 0;
}
