#define SDL_MAIN_HANDLED
#include <assert.h>
#include <stdio.h>
#include "system4/ain.h"
#include "vm.h"
#include "xsystem4.h"
#include "gfx/private.h"
#include "input.h"

static uint32_t test_clock = 10000;
static int finger_count;
static Uint32 test_ticks(void) { return test_clock; }
static int test_fingers(SDL_TouchID id) { (void)id; return finger_count; }
#define SDL_GetTicks test_ticks
#define SDL_GetNumTouchFingers test_fingers
#ifndef TOUCH_INPUT_SOURCE
#define TOUCH_INPUT_SOURCE "../src/input.c"
#endif
#include TOUCH_INPUT_SOURCE
#undef SDL_GetTicks
#undef SDL_GetNumTouchFingers

static void pump(void)
{
	handle_events(); test_clock += 50;
}

static void finger(uint32_t type, int count, float x, float y)
{
	finger_count = count;
	SDL_Event e = {.type = type}; e.tfinger.touchId = 55; e.tfinger.fingerId = 1;
	e.tfinger.x = x; e.tfinger.y = y; e.tfinger.timestamp = test_clock;
	assert(SDL_PushEvent(&e) == 1); pump();
}

static void gesture(float y)
{
	SDL_Event e = {.type = SDL_MULTIGESTURE}; e.mgesture.numFingers = 2;
	e.mgesture.y = y; e.mgesture.timestamp = test_clock;
	e.mgesture.x = .5f;
	assert(SDL_PushEvent(&e) == 1); pump();
}

static void button(uint32_t type, int x, int y)
{
	SDL_Event e = {.type = type}; e.button.which = SDL_TOUCH_MOUSEID;
	e.button.button = SDL_BUTTON_LEFT; e.button.x = x; e.button.y = y;
	e.button.state = type == SDL_MOUSEBUTTONDOWN ? SDL_PRESSED : SDL_RELEASED;
	assert(SDL_PushEvent(&e) == 1); pump();
}

static void batched_swipe(Uint32 which)
{
	SDL_Event e = {.type = SDL_MOUSEBUTTONDOWN};
	e.button.which = which; e.button.button = SDL_BUTTON_LEFT;
	e.button.state = SDL_PRESSED; e.button.x = 200; e.button.y = 400;
	assert(SDL_PushEvent(&e) == 1);
	e = (SDL_Event){.type = SDL_MOUSEMOTION};
	e.motion.which = which; e.motion.x = 220; e.motion.y = 300;
	assert(SDL_PushEvent(&e) == 1);
	e = (SDL_Event){.type = SDL_MOUSEBUTTONUP};
	e.button.which = which; e.button.button = SDL_BUTTON_LEFT;
	e.button.state = SDL_RELEASED; e.button.x = 220; e.button.y = 300;
	assert(SDL_PushEvent(&e) == 1); pump();
	pump(); assert(key_is_down(VK_LBUTTON));
	assert(touch_position.x == 200 && touch_position.y == 400);
	pump();
	printf("Batched pointer %u: held=%d position=%d,%d\n", which,
		key_is_down(VK_LBUTTON), touch_position.x, touch_position.y);
	assert(key_is_down(VK_LBUTTON));
	assert(touch_position.x == 220 && touch_position.y == 300);
	// vmKey and vmCursor can both pump input before PartsEngine polls it.
	test_clock -= 50; handle_events();
	assert(key_is_down(VK_LBUTTON)); test_clock += 50;
	pump(); assert(!key_is_down(VK_LBUTTON));
	assert(STAILQ_EMPTY(&touch_buttons));
}

int main(void)
{
	SDL_SetMainReady(); setvbuf(stdout, NULL, _IONBF, 0);
	config.game_name = "Touch event sequencing regression"; config.game_dir = ".";
	config.view_width = 1280; config.view_height = 720;
	struct ain program = {.version = 14}; ain = &program;
	gfx_init(); SDL_HideWindow(sdl.window); SDL_FlushEvents(SDL_FIRSTEVENT, SDL_LASTEVENT);
	SDL_Event tap = {.type = SDL_MOUSEBUTTONDOWN}; tap.button.which = SDL_TOUCH_MOUSEID;
	tap.button.button = SDL_BUTTON_LEFT; tap.button.x = 200; tap.button.y = 200;
	tap.button.state = SDL_PRESSED; assert(SDL_PushEvent(&tap) == 1);
	tap.type = SDL_MOUSEBUTTONUP; tap.button.state = SDL_RELEASED; assert(SDL_PushEvent(&tap) == 1);
	pump(); assert(!STAILQ_EMPTY(&touch_buttons));
	pump(); assert(key_is_down(VK_LBUTTON)); pump(); assert(!key_is_down(VK_LBUTTON));
	puts("PASS: a same-poll tap exposes a press and release on separate frames");
	button(SDL_MOUSEBUTTONDOWN, 100, 200); pump(); assert(key_is_down(VK_LBUTTON));
	SDL_Event motion = {.type = SDL_MOUSEMOTION}; motion.motion.which = SDL_TOUCH_MOUSEID;
	motion.motion.x = 250; motion.motion.y = 300; assert(SDL_PushEvent(&motion) == 1); pump();
	assert(touch_position.x == 250 && touch_position.y == 300);
	button(SDL_MOUSEBUTTONUP, 250, 300); pump(); assert(!key_is_down(VK_LBUTTON));
	puts("PASS: held touch follows drag coordinates and releases cleanly");
	batched_swipe(SDL_TOUCH_MOUSEID); batched_swipe(0);
	puts("PASS: batched touch and v14 mouse swipes expose movement before release");
	// A platform interruption must discard both motion and button backlog.
	tap.type = SDL_MOUSEBUTTONDOWN; tap.button.state = SDL_PRESSED;
	assert(SDL_PushEvent(&tap) == 1);
	motion.motion.x = 260; assert(SDL_PushEvent(&motion) == 1);
	SDL_Event cancel = {.type = SDL_APP_WILLENTERBACKGROUND};
	assert(SDL_PushEvent(&cancel) == 1); pump(); pump();
	assert(!key_is_down(VK_LBUTTON) && STAILQ_EMPTY(&touch_buttons));
	batched_swipe(SDL_TOUCH_MOUSEID);
	puts("PASS: canceled batched input leaves no stale motion and the next swipe works");
	for (int order = 0; order < 2; order++) {
		for (int i = 0; i < 4; i++) {
			SDL_Event e = {.type = i < 2 ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP};
			e.button.which = 0;
			e.button.button = (i < 2 ? i : (i + order) % 2) % 2 ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT;
			e.button.state = i < 2 ? SDL_PRESSED : SDL_RELEASED;
			e.button.x = 200; e.button.y = 200;
			assert(SDL_PushEvent(&e) == 1); pump(); pump();
			if (i == 2) assert(key_is_down(order ? VK_LBUTTON : VK_RBUTTON));
		}
		assert(!key_is_down(VK_LBUTTON) && !key_is_down(VK_RBUTTON) && !touch_button_mask);
	}
	puts("PASS: overlapping mouse buttons release independently in either order");
	finger(SDL_FINGERDOWN, 1, .4f, .4f); finger(SDL_FINGERDOWN, 2, .5f, .4f);
	finger(SDL_FINGERUP, 1, .5f, .4f); finger(SDL_FINGERUP, 0, .4f, .4f);
	pump(); assert(key_is_down(VK_RBUTTON)); pump(); assert(!key_is_down(VK_RBUTTON));
	puts("PASS: two-finger tap emits one right press/release");
	finger(SDL_FINGERDOWN, 1, .4f, .6f); finger(SDL_FINGERDOWN, 2, .5f, .6f);
	gesture(.6f); gesture(.5f); int forward, back; mouse_take_parts_wheel(&forward, &back);
	assert(!forward && back == 1);
	finger(SDL_FINGERUP, 1, .5f, .5f); finger(SDL_FINGERUP, 0, .4f, .5f); pump();
	assert(!key_is_down(VK_RBUTTON) && STAILQ_EMPTY(&touch_buttons));
	puts("PASS: two-finger scrolling emits wheel input without a cancel click");
	finger(SDL_FINGERDOWN, 1, .4f, .4f); test_clock += 1100; pump();
	assert(key_is_down(VK_CONTROL)); finger(SDL_FINGERUP, 0, .4f, .4f);
	assert(!key_is_down(VK_CONTROL));
	puts("PASS: long press holds fast-forward and finger release clears it");
	finger(SDL_FINGERDOWN, 1, .4f, .4f); finger(SDL_FINGERDOWN, 2, .5f, .4f);
	SDL_Event bg = {.type = SDL_APP_WILLENTERBACKGROUND}; assert(SDL_PushEvent(&bg) == 1); pump();
	finger(SDL_FINGERUP, 1, .5f, .4f); finger(SDL_FINGERUP, 0, .4f, .4f); pump();
	bool clean = !key_is_down(VK_RBUTTON) && STAILQ_EMPTY(&touch_buttons);
	printf("Interrupted two-finger tap after background: right-button=%d, pending=%d\n", key_is_down(VK_RBUTTON), !STAILQ_EMPTY(&touch_buttons));
	assert(clean);
	puts("PASS: background interruption cancels a pending gesture without a phantom click");
	for (int event = 0; event < 2; event++) {
		finger(SDL_FINGERDOWN, 1, .4f, .4f); test_clock += 1100; pump();
		assert(key_is_down(VK_CONTROL));
		SDL_Event lost = {.type = SDL_WINDOWEVENT};
		lost.window.event = event ? SDL_WINDOWEVENT_SIZE_CHANGED : SDL_WINDOWEVENT_FOCUS_LOST;
		assert(SDL_PushEvent(&lost) == 1); pump();
		printf("Interrupted long press, window event %u: Ctrl=%d, timer=%u\n", lost.window.event, key_is_down(VK_CONTROL), long_touch_start_timestamp);
		assert(!key_is_down(VK_CONTROL) && !long_touch_start_timestamp);
	}
	puts("PASS: focus loss and viewport changes release long-press fast-forward");
	// A 4:3 tablet leaves top/bottom bars; these are outside every game input.
	SDL_SetWindowSize(sdl.window, 1024, 768);
	pump(); gfx_update_screen_scale();
	assert(sdl.viewport.y > 0);
	button(SDL_MOUSEBUTTONDOWN, 512, 10); pump();
	assert(!key_is_down(VK_LBUTTON));
	button(SDL_MOUSEBUTTONUP, 512, 10); pump();
	finger(SDL_FINGERDOWN, 1, .5f, .01f); test_clock += 1100; pump();
	printf("Letterbox long press: Ctrl=%d, timer=%u\n", key_is_down(VK_CONTROL), long_touch_start_timestamp);
	assert(!key_is_down(VK_CONTROL) && !long_touch_start_timestamp);
	finger(SDL_FINGERUP, 0, .5f, .01f);
	finger(SDL_FINGERDOWN, 1, .5f, .4f);
	finger(SDL_FINGERDOWN, 2, .6f, .01f);
	finger(SDL_FINGERUP, 1, .6f, .01f); finger(SDL_FINGERUP, 0, .5f, .4f); pump();
	assert(!key_is_down(VK_RBUTTON) && STAILQ_EMPTY(&touch_buttons));
	mouse_take_parts_wheel(&forward, &back);
	gesture(.04f); gesture(.01f); mouse_take_parts_wheel(&forward, &back);
	assert(!forward && !back);
	puts("PASS: letterbox/safe margins cannot click, fast-forward, cancel, or scroll the game");
	finger(SDL_FINGERDOWN, 1, .5f, .5f); test_clock += 1100; pump();
	assert(key_is_down(VK_CONTROL));
	finger(SDL_FINGERUP, 0, .5f, .5f);
	puts("PASS: game-area long press still works after resizing");
	assert(glGetError() == GL_NO_ERROR); return 0;
}
