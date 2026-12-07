#define SDL_MAIN_HANDLED
#define VM_PRIVATE
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include "system4/ain.h"
#include "system4/instructions.h"
#include "vm.h"
#include "vm/heap.h"
#include "vm/page.h"
#include "xsystem4.h"
#include "gfx/private.h"
#include "parts/parts_internal.h"
#ifndef DRAG_INPUT_SOURCE
#define DRAG_INPUT_SOURCE "../src/input.c"
#endif
#include DRAG_INPUT_SOURCE
#ifndef DRAG_PARTS_SOURCE
#define DRAG_PARTS_SOURCE "../src/parts/input.c"
#endif
#include DRAG_PARTS_SOURCE
#include "../src/parts/save.c"
#include "../src/hll/PartsEngine.c"

static void emit(uint8_t *code, size_t *ip, enum opcode opcode, int count, ...)
{
	code[(*ip)++] = opcode; code[(*ip)++] = opcode >> 8;
	va_list args; va_start(args, count);
	for (int i = 0; i < count; i++) {
		uint32_t n = va_arg(args, int);
		for (int byte = 0; byte < 4; byte++) code[(*ip)++] = n >> (byte * 8);
	}
	va_end(args);
}

static int callback(struct ain *game, const char *name, int argc, int field)
{
	int index = game->nr_functions++;
	game->functions = xrealloc(game->functions, game->nr_functions * sizeof(*game->functions));
	struct ain_variable *args = xcalloc(argc, sizeof(*args));
	for (int i = 0; i < argc; i++)
		args[i] = (struct ain_variable){.name=strdup("arg"), .name2=strdup(""), .type={.data=AIN_INT,.struc=-1}};
	size_t start = game->code_size, ip = start;
	game->code = xrealloc(game->code, start + 512);
	game->functions[index] = (struct ain_function){.name=strdup(name), .address=start,
		.nr_args=argc, .nr_vars=argc, .vars=args, .struct_type=327, .return_type={.data=AIN_VOID}};
	emit(game->code,&ip,PUSHSTRUCTPAGE,0); emit(game->code,&ip,PUSH,1,field);
	emit(game->code,&ip,PUSHSTRUCTPAGE,0); emit(game->code,&ip,PUSH,1,field); emit(game->code,&ip,X_REF,1,1);
	emit(game->code,&ip,PUSH,1,1); emit(game->code,&ip,ADD,0); emit(game->code,&ip,X_ASSIGN,1,1); emit(game->code,&ip,POP,0);
	if (argc == 5) for (int i = 3; i <= 4; i++) {
		emit(game->code,&ip,PUSHSTRUCTPAGE,0); emit(game->code,&ip,PUSH,1,i);
		emit(game->code,&ip,PUSHLOCALPAGE,0); emit(game->code,&ip,PUSH,1,i); emit(game->code,&ip,X_REF,1,1);
		emit(game->code,&ip,X_ASSIGN,1,1); emit(game->code,&ip,POP,0);
	}
	if (argc == 2) {
		emit(game->code,&ip,PUSHSTRUCTPAGE,0); emit(game->code,&ip,PUSH,1,5);
		emit(game->code,&ip,PUSHLOCALPAGE,0); emit(game->code,&ip,PUSH,1,1); emit(game->code,&ip,X_REF,1,1);
		emit(game->code,&ip,X_ASSIGN,1,1); emit(game->code,&ip,POP,0);
	}
	emit(game->code,&ip,RETURN,0); game->code_size = ip;
	return index;
}

static void frame(int x, int y, bool down)
{
	key_state[VK_LBUTTON] = down;
	touch_position_valid = true; touch_position = (SDL_Point){x,y};
	PE_UpdateInputState(16);
}

static int manager, receiver, provider, part, expected_end_mode;
static int drain(bool dispatch)
{
	int count = 0;
	while (PE_GetMessageType() != -1) {
		int type = PE_GetMessageType();
		if (dispatch && PE_GetMessagePartsNumber()==part) assert(type!=4);
		if (expected_end_mode == 2) assert(type != 4 && type != 13);
		if (PE_GetMessagePartsNumber() == part && (type == 7 || type == 8 || type == 10)) {
			int expected = type == 7 ? 1 : type == 8 ? 5 : 2;
			printf("Native v14 drag event%d: variables%d expected%d\n",type,PE_GetMessageVariableCount(),expected);
			assert(PE_GetMessageVariableCount() == expected);
			assert(PE_GetMessageVariableInt(type == 8 ? 4 : 0) == VK_LBUTTON);
			if (type == 8) {
				assert(PE_GetMessageVariableInt(0) == 20 && PE_GetMessageVariableInt(1) == 20);
				int x = expected_end_mode == 2 ? 30 : 80;
				int y = 30;
				assert(PE_GetMessageVariableInt(2) == x && PE_GetMessageVariableInt(3) == y);
				if (dispatch) {
					stack_push(part);
					for (int i=0;i<4;i++) stack_push(PE_GetMessageVariableInt(i));
					vm_call(26939,provider); assert(stack_ptr==0);
					struct page *delta=heap_get_page(heap_get_page(provider)->values[7].i);
					assert(delta->values[0].f==x-30 && delta->values[1].f==y-30);
				}
			}
			if (type == 10) {
				printf("Drag end: mode%d expected%d\n",PE_GetMessageVariableInt(1),expected_end_mode);
				assert(PE_GetMessageVariableInt(1) == expected_end_mode);
			}
			if (dispatch) {
				stack_push(type); vm_call(8724, manager); assert(stack_pop().i && stack_ptr == 0);
			}
			count++;
			if (dispatch) continue; // CallEvent consumes the native message before invoking its delegate.
		}
		PE_PopMessage();
	}
	return count;
}

static void check_interruptions(void)
{
	for (int scenario = 0; scenario < 3; scenario++) {
		PE_SetPos(part,10,10); PE_UpdateComponent(0);
		frame(20,20,false); PE_ReleaseMessage();
		frame(20,20,true); PE_ReleaseMessage();
		frame(80,30,true); assert(drain(true)==2);
		touch_button=VK_LBUTTON;
		SDL_FlushEvents(SDL_FIRSTEVENT,SDL_LASTEVENT);
		SDL_Event event={0};
		if (!scenario) event.type=SDL_APP_WILLENTERBACKGROUND;
		else {event.type=SDL_WINDOWEVENT;event.window.event=scenario==1?SDL_WINDOWEVENT_FOCUS_LOST:SDL_WINDOWEVENT_SIZE_CHANGED;}
		assert(SDL_PushEvent(&event)==1); handle_events(); PE_UpdateInputState(16);
		expected_end_mode=2;
		assert(drain(true)==1);
		PE_UpdateInputState(16);
		assert(drain(true)==1);
		assert(heap_get_page(receiver)->values[3].i==30 && heap_get_page(receiver)->values[4].i==30);
		assert(!key_is_down(VK_LBUTTON) && !drag_parts && !is_dragging && !click_down_parts);
		assert(parts_try_get(part)->local.pos.x==10 && parts_try_get(part)->local.pos.y==10);
		int mx, my; mouse_get_pos(&mx,&my); assert(mx==30 && my==30);
		// A stale platform release cannot complete a second drag or click.
		SDL_Event release={.type=SDL_MOUSEBUTTONUP};release.button.which=SDL_TOUCH_MOUSEID;
		release.button.button=SDL_BUTTON_LEFT;release.button.state=SDL_RELEASED;
		release.button.x=80;release.button.y=30;assert(SDL_PushEvent(&release)==1);
		handle_events();SDL_Delay(50);handle_events();PE_UpdateInputState(16);
		assert(!drain(false));
		mouse_get_pos(&mx,&my); assert(mx==30 && my==30);
		printf("PASS: interruption%d cancels once with original AIN endMode2 and no stale-release completion\n",scenario);
		expected_end_mode=0;
	}
}

int main(int argc, char **argv)
{
	assert(argc == 2); SDL_SetMainReady(); setvbuf(stdout,NULL,_IONBF,0);
	config.game_name="Actual AIN drag event regression"; config.game_dir=".";
	config.view_width=128; config.view_height=96;
	int error; ain=ain_open(argv[1],&error); assert(ain);
	for (int i=0;i<ain->nr_libraries;i++) if (strcmp(ain->libraries[i].name,"PartsEngine") &&
			strcmp(ain->libraries[i].name,"Array")) {
		ain->libraries[i].name="Math"; ain->libraries[i].nr_functions=0;
	}
	gfx_init(); SDL_HideWindow(sdl.window); heap_init(); stack=xcalloc(4096,sizeof(*stack));
	PE_enable_multi_controller(); init_libraries(); SDL_FlushEvents(SDL_FIRSTEVENT,SDL_LASTEVENT);
	part=PE_GetFreeNumber();
	assert(PE_AddCreateToPartsConstructionProcess(part,40,40,1));
	assert(PE_AddFillWithAlphaToPartsConstructionProcess(part,0,0,40,40,255,255,255,255,1));
	assert(PE_BuildPartsConstructionProcess(part,1));
	PE_SetPartsOriginPosMode(part,1); PE_SetPos(part,10,10); PE_SetClickable(part,true); PE_SetDrag(part,true);
	PE_SetEventID(part,0,0); PE_UpdateComponent(0);
	int begin=callback(ain,"DragBeginRegression",1,0), moving=callback(ain,"DraggingRegression",5,1);
	int end=callback(ain,"DragEndRegression",2,2);
	initialize_instructions(14);
	manager=heap_alloc_page(alloc_page(STRUCT_PAGE,328,ain->structures[328].nr_members));
	int set=heap_alloc_page(alloc_page(STRUCT_PAGE,327,ain->structures[327].nr_members));
	receiver=heap_alloc_page(alloc_page(STRUCT_PAGE,327,ain->structures[327].nr_members));
	provider=heap_alloc_page(alloc_page(STRUCT_PAGE,603,ain->structures[603].nr_members));
	heap_get_page(provider)->values[7].i=heap_alloc_page(alloc_page(STRUCT_PAGE,515,ain->structures[515].nr_members));
	heap_get_page(provider)->values[9].i=heap_alloc_page(alloc_page(STRUCT_PAGE,515,ain->structures[515].nr_members));
	struct page *offset=heap_get_page(heap_get_page(provider)->values[9].i);
	offset->values[0].f=offset->values[1].f=-10;
	struct page *sync=alloc_page(ARRAY_PAGE,AIN_ARRAY_STRUCT,0);
	sync->array.rank=1;sync->array.struct_type=602;sync->array.elem_slots=1;
	heap_get_page(provider)->values[3].i=heap_alloc_page(sync);
	heap_get_page(manager)->values[0].i=set;
	struct page *sets=alloc_page(ARRAY_PAGE,AIN_ARRAY_STRUCT,1);
	sets->array.rank=1; sets->array.struct_type=327; sets->array.elem_slots=1;
	sets->values[0].i=set;
	heap_get_page(manager)->values[1].i=heap_alloc_page(sets);
	struct page *functions=heap_get_page(set); functions->values[1].i=part;
	functions->values[30].i=heap_alloc_page(delegate_new_from_method(receiver,begin));
	functions->values[32].i=heap_alloc_page(delegate_new_from_method(receiver,moving));
	functions->values[34].i=heap_alloc_page(delegate_new_from_method(receiver,end));
	PE_BeginInput(); PE_ReleaseMessage();
	frame(2,2,false); PE_ReleaseMessage();
	frame(20,20,true); assert(drain(false)==0 && !is_dragging);
	frame(20,20,false);
	int clicks=0;
	while(PE_GetMessageType()!=-1) {
		assert(PE_GetMessageType()!=7 && PE_GetMessageType()!=8 && PE_GetMessageType()!=10);
		if(PE_GetMessagePartsNumber()==part && PE_GetMessageType()==4)clicks++;
		PE_PopMessage();
	}
	assert(clicks==1);
	frame(20,20,false); drain(false);
	frame(20,20,true); drain(false);
	frame(80,30,true); assert(drain(true)==2);
	frame(80,30,false); assert(drain(true)==1);
	struct page *result=heap_get_page(receiver);
	printf("Original AIN manager callbacks: begin%d move%d end%d current%d,%d mode%d\n",
		result->values[0].i,result->values[1].i,result->values[2].i,result->values[3].i,result->values[4].i,result->values[5].i);
	assert(result->values[0].i==1 && result->values[1].i==1 && result->values[2].i==1);
	assert(result->values[3].i==80 && result->values[4].i==30 && result->values[5].i==0);
	assert(!drag_parts && !is_dragging);
	check_interruptions();
	struct page *saved=NULL; assert(PE_Save(&saved) && PE_Load(&saved)); free_page(saved);
	assert(parts_try_get(part)->draggable);
	PE_SetPos(part,10,10); PE_UpdateComponent(0);
	ain->version=13;
	frame(20,20,false); PE_ReleaseMessage(); frame(20,20,true); PE_ReleaseMessage(); frame(80,30,true);
	int old_begin=0, old_move=0, old_end=0;
	while (PE_GetMessageType()) {
		if (PE_GetMessageType()==PARTS_MSG_DRAG_BEGIN) {assert(!PE_GetMessageVariableCount());old_begin++;}
		if (PE_GetMessageType()==PARTS_MSG_DRAGGING) {assert(PE_GetMessageVariableCount()==4);old_move++;}
		PE_PopMessage();
	}
	frame(80,30,false);
	while (PE_GetMessageType()) {
		if (PE_GetMessageType()==PARTS_MSG_DRAG_END) {assert(!PE_GetMessageVariableCount());old_end++;}
		PE_PopMessage();
	}
	assert(old_begin==1 && old_move==1 && old_end==1);
	assert(glGetError()==GL_NO_ERROR);
	puts("PASS: v14 native drag reaches original AIN begin/move/end delegates once; coordinates/key/endMode and legacy v13 payloads preserved");
	return 0;
}
