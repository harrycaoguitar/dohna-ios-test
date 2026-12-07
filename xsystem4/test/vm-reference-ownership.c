#include <assert.h>
#include <stdio.h>
#include "parts.h"
extern bool parts_multi_controller;
#define SDL_MAIN_HANDLED

/* Exercise the interpreter's actual call paths, not a second VM model. */
#include "../src/vm.c"
/* windows.h uses DELETE for an access mask after the interpreter body. */
#ifdef DELETE
#undef DELETE
#endif

static void emit(uint8_t *code, size_t *ip, enum opcode op, int nargs, ...)
{
	code[(*ip)++] = op & 255;
	code[(*ip)++] = op >> 8;
	va_list args;
	va_start(args, nargs);
	for (int i = 0; i < nargs; i++) {
		uint32_t value = va_arg(args, int);
		for (int j = 0; j < 4; j++)
			code[(*ip)++] = value >> (j * 8);
	}
	va_end(args);
}

static void check_delegate_local_and_registration(void)
{
	uint8_t code[128]={0};
	struct ain_type delegate_type={.data=AIN_DELEGATE};
	struct ain_variable vars[]={
		{.name="borrowed",.type={.data=AIN_WRAP,.array_type=&delegate_type}},
		{.name="owned",.type={.data=AIN_WRAP,.array_type=&delegate_type}}};
	struct ain_function functions[]={
		{.name="unused",.return_type={.data=AIN_VOID}},
		{.name="OptionalDelegateMatch",.nr_args=1,.nr_vars=2,.vars=vars,.return_type={.data=AIN_VOID}}};
	struct ain_struct structure={.name="WeakTarget",.constructor=-1,.destructor=-1};
	struct ain fixture={.version=14,.minor_version=1,.code=code,.code_size=sizeof(code),
		.nr_functions=2,.functions=functions,.nr_structures=1,.structures=&structure};
	ain=&fixture; initialize_instructions(14);heap_init();call_stack_ptr=stack_ptr=0;
	int callbacks=heap_alloc_page(alloc_page(DELEGATE_PAGE,0,0));
	size_t ip=0;
	emit(code,&ip,PUSHLOCALPAGE,0);emit(code,&ip,PUSH,1,1);
	emit(code,&ip,PUSHLOCALPAGE,0);emit(code,&ip,PUSH,1,0);emit(code,&ip,X_REF,1,1);
	emit(code,&ip,X_ASSIGN,1,1);emit(code,&ip,SP_INC,0);emit(code,&ip,RETURN,0);
	functions[1].address=0;
#ifndef DELEGATE_REGISTRATION_ONLY
	for(int n=0;n<10000;n++) {
		stack_push(callbacks);vm_call(1,-1);
		assert(!stack_ptr && !call_stack_ptr && heap[callbacks].ref==1);
	}
	puts("PASS: 10000 optional-delegate early returns release the retained local and preserve the borrowed argument");
#endif
	int stable=heap_alloc_page(alloc_page(STRUCT_PAGE,0,0));
	heap_set_page(callbacks,delegate_append(heap_get_page(callbacks),stable,1));
	for(int n=0;n<10000;n++) {
		int transient=heap_alloc_page(alloc_page(STRUCT_PAGE,0,0));
		heap_set_page(callbacks,delegate_append(heap_get_page(callbacks),transient,1));
		assert(heap_get_page(callbacks)->nr_vars==6);
		int obj,fun;assert(delegate_get(heap_get_page(callbacks),0,&obj,&fun) && obj==stable);
		assert(delegate_get(heap_get_page(callbacks),1,&obj,&fun) && obj==transient);
		heap_unref(transient);
	}
	assert(delegate_numof(heap_get_page(callbacks))==1 && heap[stable].ref==1);
	puts("PASS: 10000 expired per-frame registrations remain bounded to one live tail and retain stable callback order");
	// A retained lexical environment whose weak receiver died must also be
	// released when its trailing registration is replaced.
	struct ain_variable local={.name="value",.type={.data=AIN_INT}};
	functions[0].nr_vars=1;functions[0].vars=&local;
	int receiver=heap_alloc_page(alloc_page(STRUCT_PAGE,0,0));
	int env=heap_alloc_page(alloc_page(LOCAL_PAGE,0,1));
	heap_get_page(env)->local.struct_ptr=receiver;
	heap_get_page(env)->local.receiver_seq=heap_get_seq(receiver);
	heap_set_page(callbacks,delegate_append(heap_get_page(callbacks),env,1));
	assert(heap[env].ref==2);heap_unref(env);heap_unref(receiver);
	int next=heap_alloc_page(alloc_page(STRUCT_PAGE,0,0));
	heap_set_page(callbacks,delegate_append(heap_get_page(callbacks),next,1));
	assert(heap[env].ref==0 && heap_get_page(callbacks)->nr_vars==6);
	heap_unref(next);heap_unref(stable);heap_unref(callbacks);
	for(size_t n=1;n<heap_size;n++)assert(heap[n].ref==0);
	puts("PASS: expired captured environments are released; no targets, delegates or temporary references leaked");
}

static void check_optional_member_ownership(void)
{
	struct ain_variable timer_member={.name="m_timer",.type={.data=AIN_STRUCT,.struc=0}};
	struct ain_type task_type={.data=AIN_STRUCT,.struc=1};
	struct ain_type task_reference={.data=AIN_WRAP,.array_type=&task_type};
	struct ain_variable option_members[]={
		{.name="m_task",.type={.data=AIN_OPTION,.array_type=&task_reference}},
		{.name="tag",.type={.data=AIN_VOID}}};
	struct ain_struct types[]={
		{.name="Timer",.constructor=-1,.destructor=-1},
		{.name="Task",.constructor=-1,.destructor=-1,.nr_members=1,.members=&timer_member},
		{.name="Motion",.constructor=-1,.destructor=-1,.nr_members=2,.members=option_members}};
	uint8_t code[6]={X_OP_SET&255,X_OP_SET>>8,2,0,1,0};
	struct ain fixture={.version=14,.minor_version=1,.nr_structures=3,.structures=types,.code=code,.code_size=6};
	ain=&fixture;initialize_instructions(14);heap_init();call_stack_ptr=stack_ptr=0;
	for(int n=0;n<10000;n++) {
		int task=alloc_struct(1),timer=heap_get_page(task)->values[0].i,owner=alloc_struct(2);
		assert(heap_get_page(owner)->values[1].i==1);
		stack_push(owner);stack_push(0);stack_push(task);stack_push(0);instr_ptr=0;
		execute_instruction(X_OP_SET);assert(stack_pop().i==0 && stack_pop().i==task && !stack_ptr);
		heap_unref(task);assert(heap[task].ref==1);
#ifdef OPTION_MEMBER_DESTRUCTION_ONLY
		heap_unref(owner);assert(!heap[task].ref && !heap[timer].ref);
#else
		int clone=vm_copy_page(heap_get_page(owner));
		assert(heap[task].ref==2 && heap[timer].ref==1);
		heap_unref(owner);assert(heap[task].ref==1);
		heap_unref(clone);assert(!heap[task].ref && !heap[timer].ref);
#endif
	}
	puts("PASS: 10000 real Some(task) member assignments, copies and destruction release tasks and their embedded timers exactly once");
	int task=alloc_struct(1),owner=alloc_struct(2);
	heap_get_page(owner)->values[0].i=task; // stale payload bits under None do not own it.
	int clone=vm_copy_page(heap_get_page(owner));assert(heap[task].ref==1);
	heap_unref(owner);heap_unref(clone);assert(heap[task].ref==1);heap_unref(task);
	struct ain_type scalar={.data=AIN_INT};option_members[0].type.array_type=&scalar;
	task=alloc_struct(1);owner=alloc_struct(2);
	heap_get_page(owner)->values[0].i=task;heap_get_page(owner)->values[1].i=0;
	clone=vm_copy_page(heap_get_page(owner));heap_unref(owner);heap_unref(clone);
	assert(heap[task].ref==1);heap_unref(task);
	// An optional interface has an extra scalar offset before its tag.
	task_type.data=AIN_IFACE;option_members[0].type.array_type=&task_reference;
	struct ain_variable interface_members[]={option_members[0],
		{.name="offset",.type={.data=AIN_VOID}},{.name="tag",.type={.data=AIN_VOID}}};
	types[2].nr_members=3;types[2].members=interface_members;
	task=alloc_struct(1);int lookalike=alloc_struct(0);owner=alloc_struct(2);
	heap_get_page(owner)->values[0].i=task;heap_get_page(owner)->values[1].i=lookalike;heap_get_page(owner)->values[2].i=0;
	clone=vm_copy_page(heap_get_page(owner));assert(heap[task].ref==2 && heap[lookalike].ref==1);
	heap_unref(owner);heap_unref(clone);assert(!heap[task].ref && heap[lookalike].ref==1);heap_unref(lookalike);
	for(size_t n=1;n<heap_size;n++)assert(!heap[n].ref);
	puts("PASS: None and scalar option payloads do not own heap lookalikes; optional interfaces retain only the object, not the offset/tag");
}

static void check_resource_construction(void)
{
	uint8_t code[512] = {0};
	struct ain_variable child = { .name = "timer", .type = { .data = AIN_STRUCT, .struc = 0 } };
	struct ain_struct types[] = {
		{ .name = "Resource", .constructor = 2, .destructor = 3 },
		{ .name = "ExplicitOnly", .constructor = -1, .destructor = -1,
			.nr_members = 1, .members = &child },
	};
	struct ain_variable globals[] = {
		{ .name = "first", .type = { .data = AIN_STRUCT, .struc = 0 } },
		{ .name = "second", .type = { .data = AIN_STRUCT, .struc = 0 } },
		{ .name = "acquired", .type = { .data = AIN_INT } },
		{ .name = "released", .type = { .data = AIN_INT } },
		{ .name = "explicit", .type = { .data = AIN_STRUCT, .struc = 1 } },
	};
	struct ain_function functions[] = {
		{ .name = "global-init", .address = 0, .return_type = { .data = AIN_VOID } },
		{ .name = "main", .address = 160, .return_type = { .data = AIN_INT } },
		{ .name = "resource-ctor", .address = 240, .return_type = { .data = AIN_VOID } },
		{ .name = "resource-dtor", .address = 280, .return_type = { .data = AIN_VOID } },
		{ .name = "explicit-ctor", .address = 320, .return_type = { .data = AIN_VOID } },
	};
	size_t ip = 0;
	for (int i = 0; i < 3; i++) {
		emit(code, &ip, PUSHGLOBALPAGE, 0);
		emit(code, &ip, PUSH, 1, i == 2 ? 4 : i);
		emit(code, &ip, X_DUP, 1, 2);
		emit(code, &ip, X_REF, 1, 1);
		emit(code, &ip, DELETE, 0);
		emit(code, &ip, NEW, 2, i == 2 ? 1 : 0, i == 2 ? 4 : -1);
		emit(code, &ip, X_ASSIGN, 1, 1);
		emit(code, &ip, POP, 0);
	}
	emit(code, &ip, RETURN, 0);
	assert(ip < 160);
	ip = 160;
	emit(code, &ip, PUSHGLOBALPAGE, 0); emit(code, &ip, PUSH, 1, 3);
	emit(code, &ip, X_REF, 1, 1); emit(code, &ip, RETURN, 0);
	ip = 240;
	emit(code, &ip, PUSHGLOBALPAGE, 0); emit(code, &ip, PUSH, 1, 2);
	emit(code, &ip, INC, 0); emit(code, &ip, RETURN, 0);
	ip = 280;
	emit(code, &ip, PUSHGLOBALPAGE, 0); emit(code, &ip, PUSH, 1, 3);
	emit(code, &ip, INC, 0); emit(code, &ip, RETURN, 0);
	ip = 320;
	emit(code, &ip, PUSHSTRUCTPAGE, 0); emit(code, &ip, PUSH, 1, 0);
	emit(code, &ip, X_DUP, 1, 2); emit(code, &ip, X_REF, 1, 1);
	emit(code, &ip, DELETE, 0); emit(code, &ip, NEW, 2, 0, -1);
	emit(code, &ip, X_ASSIGN, 1, 1); emit(code, &ip, POP, 0);
	emit(code, &ip, RETURN, 0);
	struct ain fixture = { .version = 14, .minor_version = 1,
		.code = code, .code_size = sizeof(code), .nr_functions = 5, .functions = functions,
		.nr_structures = 2, .structures = types, .nr_globals = 5, .globals = globals,
		.alloc = 0, .main = 1 };
	int released = vm_execute_ain(&fixture);
	int acquired = heap_get_page(0)->values[2].i;
	fprintf(stdout, "Generated global and explicit constructors: acquired=%d premature releases=%d\n", acquired, released);
	assert(acquired == 3 && released == 0);
	puts("PASS: generated global/explicit constructors never destroy unconstructed resource placeholders");
}

int main(int argc, char **argv)
{
	(void)argc;
	(void)argv;
	setvbuf(stdout, NULL, _IONBF, 0);
	struct ain_type object_type = { .data = AIN_STRUCT, .struc = 0 };
	struct ain_type scalar_type = { .data = AIN_INT, .struc = -1 };
	struct ain_variable args[] = {
		{ .name = "object", .type = { .data = AIN_WRAP, .array_type = &object_type } },
		{ .name = "interface", .type = { .data = AIN_IFACE, .struc = 0 } },
		{ .name = "offset", .type = { .data = AIN_VOID } },
		{ .name = "scalar", .type = { .data = AIN_WRAP, .array_type = &scalar_type } },
		{ .name = "index", .type = { .data = AIN_VOID } },
	};
	struct ain_type interface_type = { .data = AIN_IFACE_WRAP, .struc = 0 };
	struct ain_type wrapped_interface = { .data = AIN_WRAP, .array_type = &interface_type };
	struct ain_variable predicate_args[] = {
		{ .name = "value", .type = { .data = AIN_WRAP, .array_type = &interface_type } },
		{ .name = "offset", .type = { .data = AIN_VOID } },
	};
	struct ain_variable array_temps[] = {
		{ .name = "result", .type = { .data = AIN_REF_ARRAY } },
		{ .name = "alias", .type = { .data = AIN_REF_ARRAY } },
	};
	struct ain_variable interface_temps[] = {
		{ .name = "result", .type = { .data = AIN_IFACE } },
		{ .name = "offset", .type = { .data = AIN_VOID } },
	};
	struct ain_function functions[] = {
		{ .name = "unused", .return_type = { .data = AIN_VOID } },
		{ .name = "callback", .address = 16, .return_type = { .data = AIN_VOID },
			.nr_args = 5, .nr_vars = 5, .vars = args },
		{ .name = "predicate", .address = 32, .return_type = { .data = AIN_BOOL },
			.nr_args = 2, .nr_vars = 2, .vars = predicate_args },
		{ .name = "array-return", .address = 64, .return_type = { .data = AIN_VOID },
			.nr_vars = 2, .vars = array_temps },
		{ .name = "interface-return", .address = 320, .return_type = { .data = AIN_IFACE },
			.nr_vars = 2, .vars = interface_temps },
	};
	struct ain_function_type delegate = {
		.name = "callback", .return_type = { .data = AIN_VOID },
		.nr_arguments = 3, .nr_variables = 5, .variables = args,
	};
	struct ain_variable member = {
		.name = "target", .type = { .data = AIN_WRAP, .array_type = &object_type },
	};
	struct ain_struct structures[] = {
		{ .name = "Object", .constructor = -1, .destructor = -1 },
		{ .name = "Holder", .constructor = -1, .destructor = -1,
			.nr_members = 1, .members = &member },
	};
	struct ain_variable global = {
		.name = "interfaces", .type = { .data = AIN_ARRAY, .array_type = &wrapped_interface },
	};
	struct ain_hll_argument fill_args[] = {
		{ .name = "self", .type = { .data = AIN_REF_ARRAY } },
		{ .name = "value", .type = { .data = AIN_HLL_PARAM } },
	};
	struct ain_hll_function builtins[] = {
		{ .name = "PushBack", .nr_arguments = 2 },
		{ .name = "Realloc", .nr_arguments = 2 },
		{ .name = "Any", .nr_arguments = 2 },
		{ .name = "Where", .nr_arguments = 2, .return_type = { .data = AIN_ARRAY } },
		{ .name = "EraseAll", .nr_arguments = 2 },
		{ .name = "ShallowCopy", .nr_arguments = 1 },
		{ .name = "Concat", .nr_arguments = 2 },
		{ .name = "First", .nr_arguments = 2, .return_type = { .data = AIN_REF_HLL_PARAM } },
		{ .name = "Erase", .nr_arguments = 3, .return_type = { .data = AIN_BOOL } },
		{ .name = "Fill", .nr_arguments = 2, .return_type = { .data = AIN_INT }, .arguments = fill_args },
	};
	struct ain_library library = { .name = "Array", .nr_functions = 10, .functions = builtins };
	uint8_t code[512] = {0};
	code[0] = DG_CALL & 255;
	code[1] = DG_CALL >> 8;
	code[6] = 24;
	code[16] = RETURN & 255;
	code[17] = RETURN >> 8;
	code[32] = PUSH;
	code[34] = 1;
	code[38] = RETURN & 255;
	code[39] = RETURN >> 8;
	struct ain program = {
		.version = 14, .minor_version = 1, .code = code, .code_size = sizeof(code),
		.nr_functions = 5, .functions = functions,
		.nr_delegates = 1, .delegates = &delegate,
		.nr_structures = 2, .structures = structures,
		.nr_globals = 1, .globals = &global,
		.nr_libraries = 1, .libraries = &library,
	};
	ain = &program;
	initialize_instructions(14);
	stack = calloc(INITIAL_STACK_SIZE, sizeof(*stack));
	assert(stack);
	stack_size = INITIAL_STACK_SIZE;
	heap_init();
	heap[0].ref = 1;
	heap[0].seq = heap_next_seq++;
	heap[0].page = alloc_page(GLOBAL_PAGE, 0, 1);
	int object = heap_alloc_page(alloc_page(STRUCT_PAGE, 0, 0));
	int interface = heap_alloc_page(alloc_page(STRUCT_PAGE, 0, 0));
	int scalar = heap_alloc_page(alloc_page(ARRAY_PAGE, AIN_ARRAY_INT, 1));
	heap[scalar].page->array.rank = 1;
	heap[scalar].page->values[0].i = 42;
	init_libraries();
	union vm_value fill_dims = { .i = 4 };
	int fill_array = heap_alloc_page(alloc_array(1, &fill_dims, AIN_ARRAY_INT, -1, false));
	for (int pass = 0; pass < 2; pass++) {
		stack_push(fill_array); stack_push(pass ? 0 : 7);
		hll_call(0, 9, 1, -1);
		assert(stack_pop().i == 4 && stack_ptr == 0);
		for (int i = 0; i < 4; i++)
			assert(heap[fill_array].page->values[i].i == (pass ? 0 : 7));
	}
	heap_unref(fill_array);
	fill_array = heap_alloc_page(alloc_array(1, &fill_dims, AIN_ARRAY_FLOAT, -1, false));
	stack_push(fill_array); stack_push_value((union vm_value){ .f = 0.75f });
	hll_call(0, 9, 1, -1);
	assert(stack_pop().i == 4 && stack_ptr == 0);
	for (int i = 0; i < 4; i++)
		assert(heap[fill_array].page->values[i].f == 0.75f);
	heap_unref(fill_array);
	fill_array = heap_alloc_page(NULL);
	stack_push(fill_array); stack_push(9);
	hll_call(0, 9, 1, -1);
	assert(stack_pop().i == 0 && stack_ptr == 0 && !heap[fill_array].page);
	heap_unref(fill_array);
	puts("PASS: two-argument scalar Array.Fill resets every integer/float element and reports count; null arrays remain empty");
	int offset = heap_alloc_page(alloc_page(DELEGATE_PAGE, 0, 0));
	int callbacks = heap_alloc_page(delegate_append(NULL, -1, 1));

	for (int n = 0; n < 1000; n++) {
		stack_push(object);
		stack_push(interface);
		stack_push(offset); /* Valid heap ID, but only interface metadata. */
		stack_push(scalar);
		stack_push(0);
		stack_push(callbacks);
		stack_push(0);
		instr_ptr = 0;
		delegate_call(0, 24);
		assert(call_stack_ptr == 1);
		struct page *locals = local_page();
		assert(locals->values[0].i == object && locals->values[1].i == interface);
		assert(locals->values[2].i == offset && locals->values[3].i == scalar);
		assert(locals->values[4].i == 0);
		function_return();
		instr_ptr = 0;
		delegate_call(0, 24);
		assert(call_stack_ptr == 0 && stack_ptr == 0);
		assert(heap[object].ref == 1 && heap[interface].ref == 1);
		assert(heap[scalar].ref == 1 && heap[offset].ref == 1);
	}
	puts("PASS: 1000 delegate reference calls preserve object, interface and scalar ownership");

	int holder = heap_alloc_page(alloc_page(STRUCT_PAGE, 1, 1));
	heap[holder].page->values[0].i = object;
	heap_ref(object);
	int clone = vm_copy_page(heap[holder].page);
	assert(heap[object].ref == 3);
	heap_unref(clone);
	assert(heap[object].ref == 2);
	heap_unref(holder);
	assert(heap[object].ref == 1);
	puts("PASS: copied wrapped class members release exactly their owned references");

	struct ain_type member_interface = { .data = AIN_IFACE, .struc = 0 };
	struct ain_variable interface_members[] = {
		{ .name = "activity", .type = { .data = AIN_WRAP, .array_type = &member_interface } },
		{ .name = "offset", .type = { .data = AIN_VOID } },
	};
	structures[1].nr_members = 2;
	structures[1].members = interface_members;
	for (int i = 0; i < 2; i++) {
		member_interface.data = i ? AIN_IFACE_WRAP : AIN_IFACE;
		holder = heap_alloc_page(alloc_page(STRUCT_PAGE, 1, 2));
		heap[holder].page->values[0].i = object;
		heap[holder].page->values[1].i = offset;
		heap_ref(object);
		heap_unref(holder);
		fprintf(stdout, "Wrapped interface member %d after owner destruction: target refs=%d metadata refs=%d\n",
			member_interface.data, heap[object].ref, heap[offset].ref);
		assert(heap[object].ref == 1 && heap[offset].ref == 1);
	}
	structures[1].nr_members = 1;
	structures[1].members = &member;
	puts("PASS: wrapped interface members release their target exactly once and retain scalar offset lookalikes");

	/* Use the production opcode; hand-made typed arrays missed this bug. */
	stack_push(0);
	stack_push(0);
	stack_push(0);
	execute_instruction(X_A_INIT);
	int array = stack_pop().i;
	assert(heap[array].page->a_type == AIN_ARRAY_STRUCT);
	assert(heap[array].page->array.elem_slots == 2 && heap[array].page->array.struct_refs);
	for (int n = 0; n < 2; n++) {
		stack_push(array);
		stack_push(object);
		stack_push(offset);
		hll_call(0, 0, 0x10003, -1);
	}
	assert(heap[object].ref == 3 && heap[offset].ref == 1);
	for (int n = 0; n < 1000; n++) {
		stack_push(array);
		stack_push(-1);
		stack_push(2);
		hll_call(0, 2, 0x10003, -1);
		assert(stack_pop().i == 1 && heap[object].ref == 3);
	}
	stack_push(array);
	hll_call(0, 5, 0x10003, -1);
	int shallow = stack_pop().i;
	assert(heap[object].ref == 5 && heap[offset].ref == 1);
	heap_unref(shallow);
	assert(heap[object].ref == 3 && heap[offset].ref == 1);
	int appended = heap_alloc_page(alloc_page(ARRAY_PAGE, AIN_ARRAY_STRUCT, 0));
	heap[appended].page->array = heap[array].page->array;
	stack_push(appended);
	stack_push(array);
	hll_call(0, 6, 0x10003, -1);
	assert(heap[object].ref == 5 && heap[offset].ref == 1);
	heap_unref(appended);
	assert(heap[object].ref == 3 && heap[offset].ref == 1);
	size_t ip = 64;
	emit(code, &ip, PUSH, 1, array);
	emit(code, &ip, PUSH, 1, -1);
	emit(code, &ip, PUSH, 1, 2);
	emit(code, &ip, CALLHLL, 3, 0, 3, 0x10003);
	emit(code, &ip, PUSHLOCALPAGE, 0);
	emit(code, &ip, PUSH, 1, 0);
	emit(code, &ip, X_DUP, 1, 2);
	emit(code, &ip, X_REF, 1, 1);
	emit(code, &ip, DELETE, 0);
	emit(code, &ip, X_MOV, 2, 3, 2);
	emit(code, &ip, X_ASSIGN, 1, 1);
	emit(code, &ip, POP, 0);
	emit(code, &ip, PUSHLOCALPAGE, 0);
	emit(code, &ip, PUSH, 1, 1);
	emit(code, &ip, PUSHLOCALPAGE, 0);
	emit(code, &ip, PUSH, 1, 0);
	emit(code, &ip, X_REF, 1, 1);
	emit(code, &ip, X_ASSIGN, 1, 1);
	emit(code, &ip, SP_INC, 0);
	for (int i = 0; i < 2; i++) {
		emit(code, &ip, PUSHLOCALPAGE, 0);
		emit(code, &ip, PUSH, 1, i);
		emit(code, &ip, X_DUP, 1, 2);
		emit(code, &ip, X_REF, 1, 1);
		emit(code, &ip, DELETE, 0);
		emit(code, &ip, PUSH, 1, -1);
		emit(code, &ip, X_ASSIGN, 1, 1);
		emit(code, &ip, POP, 0);
	}
	emit(code, &ip, RETURN, 0);
	assert(ip < 320);
	vm_call(3, -1);
	assert(stack_ptr == 0 && heap[object].ref == 3);
	puts("PASS: real HLL array return transfers through duplicated temporary and two aliases");

	ip = 320;
	emit(code, &ip, PUSHLOCALPAGE, 0);
	emit(code, &ip, PUSH, 1, 0);
	emit(code, &ip, PUSH, 1, object);
	size_t metadata_argument = ip + 2;
	emit(code, &ip, PUSH, 1, offset);
	emit(code, &ip, X_ASSIGN, 1, 2);
	emit(code, &ip, X_MOV, 2, 2, 1);
	emit(code, &ip, X_DUP, 1, 1);
	emit(code, &ip, SP_INC, 0);
	emit(code, &ip, X_MOV, 2, 2, 1);
	emit(code, &ip, RETURN, 0);
	heap_ref(object); /* First's owning result, now stored in the local. */
	vm_call(4, -1);
	assert(stack_pop().i == offset && stack_pop().i == object);
	assert(heap[object].ref == 4 && heap[offset].ref == 1);
	heap_unref(object);
	assert(heap[object].ref == 3);
	puts("PASS: interface temporary cleanup preserves exactly one owned return and its scalar offset");
	struct ain_type reference_type = { .data = AIN_WRAP, .array_type = &object_type };
	struct ain_variable option_vars[] = {
		{ .name = "stage", .type = { .data = AIN_OPTION, .array_type = &reference_type } },
		{ .name = "tag", .type = { .data = AIN_VOID } },
	};
	functions[4].vars = option_vars;
	functions[4].return_type = option_vars[0].type;
	for (int i = 0; i < 4; i++)
		code[metadata_argument + i] = 0;
	heap_ref(object);
	vm_call(4, -1);
	assert(stack_pop().i == 0 && stack_pop().i == object);
	assert(heap[object].ref == 4);
	heap_unref(object);
	assert(heap[object].ref == 3);
	struct page *option = alloc_page(LOCAL_PAGE, 4, 2);
	option->values[0].i = object;
	option->values[1].i = 0;
	heap_ref(object);
	delete_page_vars(option);
	free_page(option);
	assert(heap[object].ref == 3);
	option = alloc_page(LOCAL_PAGE, 4, 2);
	option->values[0].i = object;
	option->values[1].i = 1;
	delete_page_vars(option);
	free_page(option);
	assert(heap[object].ref == 3);
	functions[4].nr_args = 2;
	option = alloc_page(LOCAL_PAGE, 4, 2);
	option->values[0].i = object;
	option->values[1].i = 0;
	delete_page_vars(option);
	free_page(option);
	assert(heap[object].ref == 3);
	functions[4].nr_args = 0;
	option_vars[0].type.array_type = &scalar_type;
	option = alloc_page(LOCAL_PAGE, 4, 2);
	option->values[0].i = object;
	option->values[1].i = 0;
	delete_page_vars(option);
	free_page(option);
	assert(heap[object].ref == 3);
	puts("PASS: owned local Some releases payload; None, borrowed parameters and scalar lookalikes do not");
	stack_push(array);
	stack_push(-1);
	stack_push(2);
	hll_call(0, 3, 0x10003, -1);
	int selected = stack_pop().i;
	assert(heap[object].ref == 5 && heap[selected].page->array.struct_refs);
	heap_unref(selected);
	assert(heap[object].ref == 3);
	stack_push(array);
	stack_push(1);
	hll_call(0, 1, 0x10003, -1);
	assert(heap[array].page->nr_vars == 2 && heap[object].ref == 2);
	stack_push(array);
	stack_push(-1);
	stack_push(2);
	hll_call(0, 4, 0x10003, -1);
	assert(stack_pop().i == 1);
	assert(heap[array].page->nr_vars == 0 && heap[object].ref == 1 && heap[offset].ref == 1);
	puts("PASS: production interface array creation, 1000 predicates, filtering, shrink and erase ownership");

	struct ain_type class_reference = { .data = AIN_REF_STRUCT, .struc = 0 };
	struct ain_variable class_array_member = {
		.name = "components", .type = { .data = AIN_ARRAY, .array_type = &class_reference }
	};
	structures[1].members = &class_array_member;
	holder = alloc_struct(1);
	struct page *member_array = heap_get_page(heap[holder].page->values[0].i);
	fprintf(stdout, "Class-reference member array type=%d refs=%d\n", member_array->a_type, member_array->array.struct_refs);
	assert(member_array->a_type == AIN_ARRAY_STRUCT && member_array->array.struct_refs);
	heap_unref(holder);
	structures[1].members = &member;
	heap_unref(array);
	global.type.array_type = &class_reference;
	stack_push(0); stack_push(0); stack_push(0);
	execute_instruction(X_A_INIT);
	int classes = stack_pop().i;
	assert(heap[classes].page->a_type == AIN_ARRAY_STRUCT && heap[classes].page->array.struct_refs);
	stack_push(classes); stack_push(object);
	hll_call(0, 0, 0x10002, -1);
	assert(heap[object].ref == 2);
	struct ain_variable class_predicate = { .name = "component", .type = { .data = AIN_REF_STRUCT, .struc = 0 } };
	functions[2].vars = &class_predicate;
	functions[2].nr_args = functions[2].nr_vars = 1;
	struct ain_variable class_temporary = { .name = "found", .type = { .data = AIN_REF_STRUCT, .struc = 0 } };
	functions[3].vars = &class_temporary;
	functions[3].nr_vars = 1;
	ip = 64;
	emit(code, &ip, PUSH, 1, classes);
	emit(code, &ip, PUSH, 1, -1);
	emit(code, &ip, PUSH, 1, 2);
	emit(code, &ip, CALLHLL, 3, 0, 7, 0x10002);
	emit(code, &ip, PUSHLOCALPAGE, 0);
	emit(code, &ip, PUSH, 1, 0);
	emit(code, &ip, X_REF, 1, 1);
	emit(code, &ip, DELETE, 0);
	emit(code, &ip, PUSHLOCALPAGE, 0);
	emit(code, &ip, PUSH, 1, 0);
	emit(code, &ip, X_MOV, 2, 3, 2);
	emit(code, &ip, X_ASSIGN, 1, 1);
	emit(code, &ip, POP, 0);
	emit(code, &ip, RETURN, 0);
	vm_call(3, -1);
	fprintf(stdout, "Array.First class result after local destruction: refs=%d (expected 2)\n", heap[object].ref);
	assert(stack_ptr == 0 && heap[object].ref == 2);
	class_temporary.type = (struct ain_type){ .data = AIN_WRAP, .array_type = &object_type };
	vm_call(3, -1);
	fprintf(stdout, "Array.First wrapped-class local after destruction: refs=%d (expected 2)\n", heap[object].ref);
	assert(stack_ptr == 0 && heap[object].ref == 2);
	stack_push(classes); stack_push(0); stack_push(1);
	hll_call(0, 8, 0x10002, -1);
	assert(stack_pop().i == 1 && heap[object].ref == 1);
	heap_unref(classes);
	puts("PASS: real class-reference array initialization, owning First temporary and range erase release every reference");
	class_temporary.type = (struct ain_type){ .data = AIN_REF_STRUCT, .struc = 0 };
	functions[3].return_type.data = AIN_INT;
	ip = 64;
	emit(code, &ip, NEW, 2, 0, -1);
	emit(code, &ip, PUSHLOCALPAGE, 0);
	emit(code, &ip, PUSH, 1, 0);
	emit(code, &ip, X_REF, 1, 1);
	emit(code, &ip, DELETE, 0);
	emit(code, &ip, PUSHLOCALPAGE, 0);
	emit(code, &ip, PUSH, 1, 0);
	emit(code, &ip, X_MOV, 2, 3, 2);
	emit(code, &ip, X_ASSIGN, 1, 1);
	emit(code, &ip, RETURN, 0);
	vm_call(3, -1);
	int default_created = stack_pop().i;
	fprintf(stdout, "Default NEW after owning temporary destruction: refs=%d (expected 0)\n", heap[default_created].ref);
	assert(stack_ptr == 0 && heap[default_created].ref == 0);
	puts("PASS: default-constructor NEW transfers its original reference to the owning temporary");
	check_resource_construction();
	check_delegate_local_and_registration();
	check_optional_member_ownership();
	return 0;
}
