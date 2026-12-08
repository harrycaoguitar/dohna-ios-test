#define SDL_MAIN_HANDLED
#define VM_PRIVATE
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include "system4/ain.h"
#include "system4/instructions.h"
#include "vm.h"
#include "vm/heap.h"
#include "vm/page.h"
#include "xsystem4.h"
#include "gfx/private.h"
#include "parts/parts_internal.h"
#ifndef WHEEL_INPUT_SOURCE
#define WHEEL_INPUT_SOURCE "../src/input.c"
#define WHEEL_PARTS_SOURCE "../src/parts/input.c"
#define WHEEL_SAVE_SOURCE "../src/parts/save.c"
#define WHEEL_HLL_SOURCE "../src/hll/PartsEngine.c"
#endif
#include WHEEL_INPUT_SOURCE
#include WHEEL_PARTS_SOURCE
#include WHEEL_SAVE_SOURCE
#include WHEEL_HLL_SOURCE

static int wheel_messages(int part,int forward,int back)
{
	int count=0;
	while(PE_GetMessageType()!=-1) {
		int type=PE_GetMessageType();
		assert(type!=4 && type!=15 && type!=16 && type!=18); // no synthetic click/key event
		if(type==3 && PE_GetMessagePartsNumber()==part) {
			assert(PE_GetMessageVariableCount()==2);
			assert(PE_GetMessageVariableType(0)==1 && PE_GetMessageVariableType(1)==1);
			assert(PE_GetMessageVariableInt(0)==forward && PE_GetMessageVariableInt(1)==back);
			count++;
		}
		PE_PopMessage();
	}
	return count;
}

static void physical_wheel(int direction)
{
#if SDL_MAJOR_VERSION == 2 && SDL_MINOR_VERSION == 32 && SDL_PATCHLEVEL == 74
	// UCRT's SDL2 package is SDL2-compat. Inject at the same SDL3 queue used
	// by platform mouse events: its SDL2 PushEvent adapter leaves the new
	// SDL3 integer_y field uninitialized (observed y32768 for input -1).
	// Layout follows the installed SDL3/SDL_events.h MouseWheelEvent.
	extern bool SDL3_PushEvent(void *event);
	union {
		uint8_t padding[128];
		struct {
			uint32_t type,reserved;uint64_t timestamp;
			uint32_t window,which;float x,y;uint32_t direction;
			float mouse_x,mouse_y;int32_t integer_x,integer_y;
		} wheel;
	} event={0};
	event.wheel.type=SDL_MOUSEWHEEL;
	event.wheel.y=direction;event.wheel.integer_y=direction;
	assert(SDL3_PushEvent(&event));
#else
	SDL_Event event={.type=SDL_MOUSEWHEEL};event.wheel.y=direction;
	assert(SDL_PushEvent(&event)==1);
#endif
	SDL_Event peek={0};assert(SDL_PeepEvents(&peek,1,SDL_PEEKEVENT,SDL_MOUSEWHEEL,SDL_MOUSEWHEEL)==1);
	assert(peek.wheel.y==direction);handle_events();
}

static void flag(int no,bool enable)
{
	stack_push(no);stack_push(enable);hll_call(27,203,0,-1);assert(stack_ptr==0);
}

static bool get_flag(int no)
{
#ifdef WHEEL_BASELINE
	return false;
#else
	return PE_IsWheelable(no);
#endif
}

static bool saved_flag(struct parts *parts)
{
#ifdef WHEEL_BASELINE
	return false;
#else
	return parts->wheelable;
#endif
}

static void emit(uint8_t *code,size_t *ip,enum opcode op,int nr,...)
{
	code[(*ip)++]=op;code[(*ip)++]=op>>8;
	va_list args;va_start(args,nr);
	for(int i=0;i<nr;i++){uint32_t value=va_arg(args,int);for(int j=0;j<4;j++)code[(*ip)++]=value>>(j*8);}
	va_end(args);
}

static void actual_ain_callback(void)
{
	struct ain *game=ain;
	int callback=game->nr_functions++;
	game->functions=xrealloc(game->functions,game->nr_functions*sizeof(*game->functions));
	struct ain_variable *arguments=xcalloc(3,sizeof(*arguments));
	for(int i=0;i<3;i++)arguments[i]=(struct ain_variable){.name=strdup(i==0?"pn":i==1?"forward":"back"),.name2=strdup(""),.type={.data=AIN_INT,.struc=-1}};
	size_t base=game->code_size,ip=base;
	game->code=xrealloc(game->code,base+512);
	game->functions[callback]=(struct ain_function){.name=strdup("WheelRegressionCallback"),.address=base,.return_type={.data=AIN_VOID},.nr_args=3,.nr_vars=3,.vars=arguments,.struct_type=327};
	// Receiver[0] counts invocations; receiver[1] models the ScrollBase's
	// 300-pixel snap movement from (forward-back), using the real AIN VM.
	emit(game->code,&ip,PUSHSTRUCTPAGE,0);emit(game->code,&ip,PUSH,1,0);
	emit(game->code,&ip,PUSHSTRUCTPAGE,0);emit(game->code,&ip,PUSH,1,0);emit(game->code,&ip,X_REF,1,1);
	emit(game->code,&ip,PUSH,1,1);emit(game->code,&ip,ADD,0);emit(game->code,&ip,X_ASSIGN,1,1);emit(game->code,&ip,POP,0);
	emit(game->code,&ip,PUSHSTRUCTPAGE,0);emit(game->code,&ip,PUSH,1,1);
	emit(game->code,&ip,PUSHSTRUCTPAGE,0);emit(game->code,&ip,PUSH,1,1);emit(game->code,&ip,X_REF,1,1);
	for(int i=1;i<=2;i++){emit(game->code,&ip,PUSHLOCALPAGE,0);emit(game->code,&ip,PUSH,1,i);emit(game->code,&ip,X_REF,1,1);}
	emit(game->code,&ip,SUB,0);emit(game->code,&ip,PUSH,1,300);emit(game->code,&ip,MUL,0);emit(game->code,&ip,ADD,0);
	emit(game->code,&ip,X_ASSIGN,1,1);emit(game->code,&ip,POP,0);
	emit(game->code,&ip,RETURN,0);game->code_size=ip;
	initialize_instructions(14);
	int manager=heap_alloc_page(alloc_page(STRUCT_PAGE,328,game->structures[328].nr_members));
	int set=heap_alloc_page(alloc_page(STRUCT_PAGE,327,game->structures[327].nr_members));
	int receiver=heap_alloc_page(alloc_page(STRUCT_PAGE,327,game->structures[327].nr_members));
	heap_get_page(manager)->values[0].i=set;
	struct page *p=heap_get_page(set);p->values[1].i=0;
	p->values[10].i=heap_alloc_page(delegate_new_from_method(receiver,callback));p->values[11].i=0;
	PE_ReleaseMessage();physical_wheel(-1);PE_UpdateInputState(16);
	assert(PE_GetMessageType()==3 && PE_GetMessagePartsNumber()==0);
	puts("AIN callback fixture: calling original message manager");
	stack_push(3);vm_call(8724,manager);assert(stack_pop().i && stack_ptr==0);
	assert(heap_get_page(receiver)->values[0].i==1 && heap_get_page(receiver)->values[1].i==-300);
	PE_PopMessage();PE_UpdateInputState(16);assert(PE_GetMessageType()==-1);
	printf("PASS: SDL wheel -> original AIN CPartsMessageManager.CallDelegate -> original optional wheel delegate -> VM callback effect offset%d, calls%d\n",heap_get_page(receiver)->values[1].i,heap_get_page(receiver)->values[0].i);
}

static void check_mask_hole_input(void)
{
	int no = PE_GetFreeNumber();
	assert(PE_AddCreateToPartsConstructionProcess(no, 148, 92, 1));
	assert(PE_AddFillWithAlphaToPartsConstructionProcess(no, 10, 10, 128, 72, 0, 0, 0, 0, 1));
	assert(PE_BuildPartsConstructionProcess(no, 1));
	PE_SetPartsOriginPosMode(no, 1); PE_SetPos(no, 0, 0); PE_UpdateComponent(0);
	struct parts *mask = parts_try_get(no);
	bool center = parts_hittest(mask, 0, (Point){32,17});
	printf("Worker rectangle-alpha mask input: transparent center hit=%d; opaque border hit=%d\n",
		center, parts_hittest(mask, 0, (Point){5,5}));
	assert(!center && parts_hittest(mask, 0, (Point){5,5}));
	PE_SetClickable(no, true);
	assert(parts_hittest(mask, 0, (Point){32,17}));
	PE_SetClickable(no, false);
	struct page *saved = NULL; assert(PE_Save(&saved) && PE_Load(&saved)); PE_UpdateComponent(0);
	assert(!parts_hittest(parts_try_get(no), 0, (Point){32,17}));
	assert(parts_hittest(parts_try_get(no), 0, (Point){5,5}));
	free_page(saved); PE_ReleaseParts(no);
	puts("PASS: transparent rect89 window passes input to controls, border blocks, explicitly clickable masks retain input; snapshots preserved");
}

int main(int argc,char **argv)
{
	assert(argc==2);setvbuf(stdout,NULL,_IONBF,0);SDL_SetMainReady();
	config.game_name="Wheel regression";config.game_dir=".";config.view_width=128;config.view_height=96;
	config.save_dir="C:/Users/Administrator/AppData/Local/Temp/xsys4-wheel";
	int error;ain=ain_open(argv[1],&error);assert(ain);
	// Retain original code/metadata/library indexes, but initialize only the
	// PartsEngine used here, without loading a complete audio/MainEX session.
	for(int i=0;i<ain->nr_libraries;i++)
		if(strcmp(ain->libraries[i].name,"PartsEngine")) {
			ain->libraries[i].name="Math";ain->libraries[i].nr_functions=0;
		}
	gfx_init();SDL_HideWindow(sdl.window);heap_init();stack=calloc(4096,sizeof(*stack));assert(stack);PE_enable_multi_controller();init_libraries();
	check_mask_hole_input();
	SDL_FlushEvents(SDL_FIRSTEVENT,SDL_LASTEVENT);PE_BeginInput();PE_ReleaseMessage();
	key_state[VK_LBUTTON]=false;touch_position_valid=true;touch_position=(SDL_Point){20,20};
	physical_wheel(-1);int forward,back;mouse_get_wheel(&forward,&back);assert(!forward&&back);
	PE_UpdateInputState(16);int count=wheel_messages(0,0,1);
	printf("Whole wheel messages after one physical event: %d\n",count);assert(count==1);
	for(int i=0;i<10;i++){PE_UpdateInputState(16);assert(wheel_messages(0,0,1)==0);}
	mouse_get_wheel(&forward,&back);assert(!forward&&back);mouse_clear_wheel();mouse_get_wheel(&forward,&back);assert(!forward&&!back);
	physical_wheel(2);mouse_clear_wheel();PE_UpdateInputState(16);assert(wheel_messages(0,2,0)==1);
	physical_wheel(1);physical_wheel(-3);PE_UpdateInputState(16);assert(wheel_messages(0,1,3)==1);
	puts("PASS: each physical wheel batch dispatches once, preserves both directions/counts and remains independent from legacy InputDevice polling/clear");
	assert(library_function_exists(27,203));
	PE_SetPos(9000,10,10);PE_SetPanelSize(9000,30,30);flag(9000,true);PE_UpdateComponent(0);PE_ReleaseMessage();
	assert(get_flag(9000));physical_wheel(-1);PE_UpdateInputState(16);
	int whole=0,target=0;
	while(PE_GetMessageType()!=-1){assert(PE_GetMessageType()!=4);if(PE_GetMessageType()==3){whole+=PE_GetMessagePartsNumber()==0;target+=PE_GetMessagePartsNumber()==9000;}PE_PopMessage();}
	assert(whole==1&&target==1);
	PE_SetShow(9000,false);physical_wheel(-1);PE_UpdateInputState(16);assert(wheel_messages(9000,0,1)==0);PE_SetShow(9000,true);
	PE_SetEnableInputProcess(9000,false);physical_wheel(-1);PE_UpdateInputState(16);assert(wheel_messages(9000,0,1)==0);PE_SetEnableInputProcess(9000,true);
	PE_EndInput();physical_wheel(-1);PE_UpdateInputState(16);assert(wheel_messages(0,0,1)==0);PE_BeginInput();PE_UpdateInputState(16);assert(wheel_messages(0,0,1)==0);
	struct page *saved=NULL,*backscene=NULL;assert(PE_Save(&saved)&&PE_SaveBackScene(&backscene));flag(9000,false);assert(PE_Load(&saved)&&get_flag(9000));
	assert(PE_LoadBackScene(&backscene));assert(saved_flag(parts_back_scene_get(9000)));PE_ClearBackScene();free_page(saved);free_page(backscene);
	struct iarray_writer w;iarray_init_writer(&w,"WH0");save_parts(&w,parts_try_get(9000));struct page *legacy=iarray_to_page(&w);legacy->nr_vars -= 1 + (CURRENT_SAVE_VERSION >= 22) + (CURRENT_SAVE_VERSION >= 24) + 2 * (CURRENT_SAVE_VERSION >= 26);
	PE_ReleaseParts(9000);struct iarray_reader r;assert(iarray_init_reader(&r,legacy,"WH0"));load_parts(&r,18);assert(!r.error&&iarray_end(&r)&&!get_flag(9000));free_page(legacy);iarray_free_writer(&w);
	flag(-123,true);assert(!get_flag(-123)&&!parts_try_get(-123));PE_ReleaseAllParts();PE_ReleaseMessage();
	puts("PASS: wheelable targeting obeys hit/visibility/input flags, survives native Save/BackScene and defaults false for v18; scrolling never emits clicks");
	actual_ain_callback();return 0;
}
