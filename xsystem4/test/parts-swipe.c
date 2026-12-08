#define main drag_regression_main
#include "parts-drag.c"
#undef main

static int swipe_events(bool dispatch, int begin_x, int begin_y, int x, int y)
{
	int seen = 0;
	while (PE_GetMessageType() != -1) {
		int type = PE_GetMessageType();
		assert(type != 4 && type != 7 && type != 8 && type != 10 && type != 13);
		if (PE_GetMessagePartsNumber() == part && type >= 27 && type <= 29) {
			assert(PE_GetMessageVariableCount() == (type == 28 ? 5 : 0));
			if (type == 28) {
				assert(PE_GetMessageVariableInt(0) == begin_x);
				assert(PE_GetMessageVariableInt(1) == begin_y);
				assert(PE_GetMessageVariableInt(2) == x);
				assert(PE_GetMessageVariableInt(3) == y);
				assert(PE_GetMessageVariableType(4) == 3 && !PE_GetMessageVariableBool(4));
			}
			seen++;
			if (dispatch) {
				stack_push(type); vm_call(8724, manager);
				assert(stack_pop().i && stack_ptr == 0);
				continue;
			}
		}
		PE_PopMessage();
	}
	return seen;
}

static Point check_fling(int step)
{
	PE_CancelInput(); frame(20, 60, false); PE_ReleaseMessage();
	PE_SetSwipeType(part, 1);
	frame(20, 60, true); PE_ReleaseMessage();
	frame(30, 20, true); assert(swipe_events(true, 20, 60, 30, 20) == 2);
	frame(30, 20, false); assert(!swipe_events(false, 0, 0, 0, 0));
	int moves = 0, ends = 0, frames = 0; Point last = {30,20};
	while (!ends && frames++ < 200) {
		PE_UpdateInputState(step);
		while (PE_GetMessageType() != -1) {
			int type = PE_GetMessageType();
			assert(type != 4 && type != 7 && type != 8 && type != 10);
			if (PE_GetMessagePartsNumber() == part && type >= 27 && type <= 29) {
				assert(type != 27);
				if (type == 28) {
					assert(PE_GetMessageVariableCount() == 5);
					assert(PE_GetMessageVariableInt(0) == 20 && PE_GetMessageVariableInt(1) == 60);
					assert(PE_GetMessageVariableType(4) == 3 && PE_GetMessageVariableBool(4));
					int x = PE_GetMessageVariableInt(2), y = PE_GetMessageVariableInt(3);
					assert(x >= last.x && y <= last.y); last = (Point){x,y}; moves++;
				} else {assert(!PE_GetMessageVariableCount()); ends++;}
				stack_push(type); vm_call(8724, manager);
				assert(stack_pop().i && !stack_ptr);
				continue;
			}
			PE_PopMessage();
		}
	}
	assert(moves > 2 && ends == 1 && frames < 200 && last.x > 30 && last.y < 20);
	int x, y; mouse_get_pos(&x, &y); assert(x == 30 && y == 20);
	PE_UpdateInputState(step); assert(!swipe_events(false,0,0,0,0));
	printf("PASS: original AIN receives %d inertial moves and one end at %dms steps; final%d,%d, physical pointer unchanged\n",moves,step,last.x,last.y);
	return last;
}

static void check_fling_interruptions(void)
{
	for (int action = 0; action < 5; action++) {
		frame(20,60,true); PE_ReleaseMessage();
		frame(30,20,true); assert(swipe_events(false,20,60,30,20)==2);
		frame(30,20,false); assert(!swipe_events(false,0,0,0,0));
		if (action == 0) PE_StopSwipe();
		if (action == 1) PE_CancelInput();
		if (action == 2) PE_EndInput();
		if (action == 3) frame(30,20,true);
		if (action == 4) PE_UpdateInputState(1000);
		assert(swipe_events(false,0,0,0,0)==1);
		frame(30,20,false); assert(!swipe_events(false,0,0,0,0));
		PE_BeginInput();
	}
	puts("PASS: explicit stop, canceled input, EndInput, tap-to-stop and long frame terminate inertia once without a click");
}

static void check_batched_swipe(Uint32 which)
{
	PE_CancelInput(); frame(20, 60, false); PE_ReleaseMessage();
	clear_touch_buttons(); SDL_FlushEvents(SDL_FIRSTEVENT, SDL_LASTEVENT);
	SDL_Event e = {.type = SDL_MOUSEBUTTONDOWN};
	e.button.which = which; e.button.button = SDL_BUTTON_LEFT;
	e.button.state = SDL_PRESSED; e.button.x = 20; e.button.y = 60;
	assert(SDL_PushEvent(&e) == 1);
	for (int y = 50; y >= 20; y -= 10) {
		e = (SDL_Event){.type = SDL_MOUSEMOTION};
		e.motion.which = which; e.motion.x = 30; e.motion.y = y;
		assert(SDL_PushEvent(&e) == 1);
	}
	e = (SDL_Event){.type = SDL_MOUSEBUTTONUP};
	e.button.which = which; e.button.button = SDL_BUTTON_LEFT;
	e.button.state = SDL_RELEASED; e.button.x = 30; e.button.y = 20;
	assert(SDL_PushEvent(&e) == 1);
	handle_events(); PE_UpdateInputState(16); PE_ReleaseMessage();
	SDL_Delay(50); handle_events(); PE_UpdateInputState(16); PE_ReleaseMessage();
	assert(key_is_down(VK_LBUTTON));
	SDL_Delay(50); handle_events(); PE_UpdateInputState(16);
	assert(key_is_down(VK_LBUTTON));
	assert(swipe_events(true, 20, 60, 30, 20) == 2);
	SDL_Delay(50); handle_events(); PE_UpdateInputState(16);
	assert(!key_is_down(VK_LBUTTON));
	assert(!swipe_events(false, 0, 0, 0, 0));
	PE_StopSwipe(); assert(swipe_events(true, 0, 0, 0, 0) == 1);
	assert(STAILQ_EMPTY(&touch_buttons));
	printf("PASS: same-poll pointer %u swipe reaches original AIN begin/move/end without a click\n", which);
}

int main(int argc, char **argv)
{
	assert(!drag_regression_main(argc, argv));
	ain->version = 14;
	PE_ReleaseAllParts(); PE_ReleaseMessage();
	part = PE_GetFreeNumber();
	PE_SetPanelSize(part, 100, 80); PE_SetPos(part, 0, 0);
	PE_SetClickable(part, true); PE_SetEventID(part, 0, 0);
	PE_SetSwipeType(part, 1); PE_UpdateComponent(0);
	assert(PE_GetSwipeType(part) == 1);
	int lib = ain_get_library(ain, "PartsEngine");
	int setter = ain_get_library_function(ain, lib, "Parts_SetSwipeType");
	int getter = ain_get_library_function(ain, lib, "Parts_GetSwipeType");
	int stop = ain_get_library_function(ain, lib, "Parts_StopSwipe");
	assert(setter >= 0 && getter >= 0 && stop >= 0);
	assert(library_function_exists(lib, setter) && library_function_exists(lib, getter) && library_function_exists(lib, stop));
	stack_push(part); stack_push(2); hll_call(lib, setter, 0, -1); assert(!stack_ptr);
	stack_push(part); hll_call(lib, getter, 0, -1); assert(stack_pop().i == 2 && !stack_ptr);
	PE_SetSwipeType(part, 1);
	struct page *sets = heap_get_page(heap_get_page(manager)->values[1].i);
	struct page *functions = heap_get_page(sets->values[0].i);
	functions->values[1].i = part;
	int begin = callback(ain, "SwipeBeginRegression", 1, 0);
	int moving = callback(ain, "SwipingRegression", 6, 1);
	int end = callback(ain, "SwipeEndRegression", 1, 2);
	functions->values[74].i = heap_alloc_page(delegate_new_from_method(receiver, begin));
	functions->values[76].i = heap_alloc_page(delegate_new_from_method(receiver, moving));
	functions->values[78].i = heap_alloc_page(delegate_new_from_method(receiver, end));
	struct page *result = heap_get_page(receiver);
	for (int i = 0; i < 3; i++) result->values[i].i = 0;
	PE_BeginInput(); frame(20, 60, false); PE_ReleaseMessage();
	frame(20, 60, true); PE_ReleaseMessage();
	frame(30, 20, true); assert(swipe_events(true, 20, 60, 30, 20) == 2);
	for (int i = 0; i < 8; i++) {frame(30,20,true); assert(!swipe_events(false,0,0,0,0));}
	frame(30, 20, false); assert(swipe_events(true, 0, 0, 0, 0) == 1);
	assert(result->values[0].i == 1 && result->values[1].i == 1 && result->values[2].i == 1);
	assert(parts_try_get(part)->local.pos.x == 0 && parts_try_get(part)->local.pos.y == 0);
	puts("PASS: native swipe reaches original AIN begin/move/end dispatch once, with four coordinates and bool payload; no click or native movement");
	for (int type = 2; type <= 3; type++) {
		PE_SetSwipeType(part, type); frame(20, 60, true); PE_ReleaseMessage();
		frame(30, 20, true); assert(swipe_events(false, 20, 60, type == 2 ? 20 : 30, type == 3 ? 60 : 20) == 2);
		PE_StopSwipe(); assert(swipe_events(false, 0, 0, 0, 0) == 1);
		frame(30, 20, false); assert(!swipe_events(false, 0, 0, 0, 0));
	}
	PE_SetSwipeType(part, 4); frame(20, 60, true); PE_ReleaseMessage();
	frame(30, 20, true); assert(!swipe_events(false, 0, 0, 0, 0));
	PE_CancelInput(); frame(30, 20, false); PE_ReleaseMessage();
	PE_SetSwipeType(part, 1);
	frame(20, 60, true); PE_ReleaseMessage(); frame(30, 20, true);
	assert(swipe_events(false, 20, 60, 30, 20) == 2);
	PE_CancelInput(); assert(swipe_events(false, 0, 0, 0, 0) == 1);
	frame(30, 20, false); assert(!swipe_events(false, 0, 0, 0, 0));
	struct page *saved = NULL, *back = NULL;
	assert(PE_Save(&saved) && PE_SaveBackScene(&back));
	PE_SetSwipeType(part, 0); assert(PE_Load(&saved) && PE_GetSwipeType(part) == 1);
	assert(PE_LoadBackScene(&back) && parts_back_scene_get(part)->swipe_type == 1);
	PE_ClearBackScene(); free_page(saved); free_page(back);
	struct iarray_writer w; iarray_init_writer(&w, "SW0"); save_parts(&w, parts_try_get(part));
	struct page *legacy = iarray_to_page(&w); legacy->nr_vars -= 1 + 2 * (CURRENT_SAVE_VERSION >= 26);
	struct iarray_reader r; assert(iarray_init_reader(&r, legacy, "SW0"));
	load_parts(&r, 23); assert(!r.error && iarray_end(&r) && !PE_GetSwipeType(part));
	free_page(legacy); iarray_free_writer(&w);
	puts("PASS: axes, StopSwipe, canceled input, Save/BackScene and legacy v23 defaults");
	PE_SetSwipeType(part,1);
	Point fast = check_fling(8), slow = check_fling(32);
	assert(abs(fast.x-slow.x)<=2 && abs(fast.y-slow.y)<=2);
	check_fling_interruptions();
	check_batched_swipe(SDL_TOUCH_MOUSEID); check_batched_swipe(0);
	return 0;
}
