#define SDL_MAIN_HANDLED
#define NOGDI
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "parts.h"
#include "gfx/private.h"
#include "parts/parts_internal.h"
#ifndef BACKLOG_VM_SOURCE
#define BACKLOG_VM_SOURCE "../src/vm.c"
#endif
#include BACKLOG_VM_SOURCE
#ifdef DELETE
#undef DELETE
#endif

static void emit(uint8_t *code, size_t *ip, enum opcode op, int count, ...)
{
	code[(*ip)++] = op;
	code[(*ip)++] = op >> 8;
	va_list values;
	va_start(values, count);
	for (int i = 0; i < count; i++) {
		uint32_t value = va_arg(values, int);
		for (int j = 0; j < 4; j++) code[(*ip)++] = value >> (8 * j);
	}
	va_end(values);
}

static void check_accessor(int array, int unit, int accessor, bool reference)
{
	int fno = ain->nr_functions++;
	ain->functions = xrealloc(ain->functions, ain->nr_functions * sizeof(*ain->functions));
	struct ain_variable *vars = xcalloc(2, sizeof(*vars));
	struct ain_type *object = xcalloc(1, sizeof(*object));
	*object = (struct ain_type){.data = AIN_STRUCT, .struc = 129};
	vars[0] = (struct ain_variable){.name = "result", .type = {
		.data = reference ? AIN_REF_INT : AIN_WRAP, .array_type = object}};
	vars[1] = (struct ain_variable){.name = "offset", .type = {.data = AIN_VOID}};
	size_t ip = ain->code_size;
	ain->code = xrealloc(ain->code, ip + 256);
	ain->functions[fno] = (struct ain_function){.name = "BacklogAccessorProbe", .address = ip,
		.return_type = {.data = AIN_VOID}, .nr_vars = 2, .vars = vars};
	emit(ain->code, &ip, PUSH, 1, array);
	if (!strcmp(ain->libraries[4].functions[accessor].name, "At"))
		emit(ain->code, &ip, PUSH, 1, 0);
	emit(ain->code, &ip, CALLHLL, 3, 4, accessor, 2);
	// The same owning-local assignment sequence emitted in the real AIN.
	emit(ain->code, &ip, PUSHLOCALPAGE, 0);
	emit(ain->code, &ip, PUSH, 1, 0);
	emit(ain->code, &ip, X_REF, 1, 1);
	emit(ain->code, &ip, DELETE, 0);
	emit(ain->code, &ip, PUSHLOCALPAGE, 0);
	emit(ain->code, &ip, PUSH, 1, 0);
	emit(ain->code, &ip, X_MOV, 2, reference ? 4 : 3, 2);
	emit(ain->code, &ip, X_ASSIGN, 1, reference ? 2 : 1);
	emit(ain->code, &ip, POP, 0);
	if (reference) emit(ain->code, &ip, POP, 0);
	emit(ain->code, &ip, RETURN, 0);
	ain->code_size = ip;
	int array_refs = heap[array].ref;
	vm_call(fno, -1);
	assert(stack_ptr == 0 && call_stack_ptr == 0);
	assert(heap[unit].ref == 1 && heap[array].ref == array_refs);
	printf("PASS: Array.%s %s overload preserves exactly one array owner\n",
		ain->libraries[4].functions[accessor].name, reference ? "array/index" : "class value");
}

static int unit_native_number(int unit)
{
	int text = heap_get_page(unit)->values[0].i;
	assert(page_index_valid(text));
	assert(heap_get_page(text)->index == 340);
	return heap_get_page(text)->values[1].i;
}

int main(int argc, char **argv)
{
	assert(argc == 2);
	setvbuf(stdout, NULL, _IONBF, 0);
	SDL_SetMainReady();
	config.game_name = "Backlog ownership regression";
	config.game_dir = ".";
	config.view_width = 128;
	config.view_height = 96;
	int error;
	ain = ain_open(argv[1], &error);
	assert(ain && ain->version == 14);
	assert(!strcmp(ain->functions[3448].name, "backlog::detail::CBackLogUnitList@PushUnit"));
	assert(!strcmp(ain->structures[129].name, "backlog::detail::CBackLogUnit"));
	for (int i = 0; i < ain->libraries[4].nr_functions; i++) {
		struct ain_hll_function *f = &ain->libraries[4].functions[i];
		if (!strcmp(f->name, "EmplaceBack") || !strcmp(f->name, "At") ||
				!strcmp(f->name, "First") || !strcmp(f->name, "Last"))
			printf("Array[%d] %s args=%d return=%d\n", i, f->name,
				f->nr_arguments, f->return_type.data);
	}
	for (int i = 0; i < ain->nr_libraries; i++) {
		const char *name = ain->libraries[i].name;
		if (strcmp(name, "PartsEngine") && strcmp(name, "Array") &&
				strcmp(name, "Delegate") && strcmp(name, "Math")) {
			ain->libraries[i].name = "Math";
			ain->libraries[i].nr_functions = 0;
		}
	}
	gfx_init();
	SDL_HideWindow(sdl.window);
	heap_init();
	heap[0].ref = 1;
	heap[0].type = VM_PAGE;
	heap[0].page = alloc_page(GLOBAL_PAGE, 0, ain->nr_globals);
	stack = calloc(4096, sizeof(*stack));
	assert(stack);
	initialize_instructions(14);
	PE_enable_multi_controller();
	init_libraries();
	union vm_value manager, list, model;
	create_struct(328, &manager);
	heap[0].page->values[1] = manager;
	create_struct(130, &list);
	create_struct(132, &model);
	for (int round = 0; round < 100; round++) {
		vm_call(3448, list.i);
		assert(stack_ptr == 0 && call_stack_ptr == 0);
		int array = heap_get_page(list.i)->values[2].i;
		assert(heap_get_page(array)->nr_vars == 1);
		int unit = heap_get_page(array)->values[0].i;
		int native = unit_native_number(unit);
		assert(PE_IsExist(native));
		for (int line = 0; line < 2; line++) {
			stack_push(model);
			vm_call(3446, list.i);
			assert(stack_ptr == 0 && call_stack_ptr == 0);
		}
		printf("Round %d: original AIN unit ref=%d native=%d before Free\n",
			round, heap[unit].ref, native);
		int before = heap[unit].ref;
		vm_call(3444, list.i);
		assert(heap_get_page(array)->nr_vars == 0);
		printf("After Free: unit ref=%d native exists=%d\n", heap[unit].ref,
			PE_IsExist(native));
		assert(before == 1);
		assert(heap[unit].ref == 0);
		assert(!PE_IsExist(native));
	}
	vm_call(3448, list.i);
	int array = heap_get_page(list.i)->values[2].i;
	int unit = heap_get_page(array)->values[0].i;
	for (int i = 65; i <= 72; i++) {
		if (i == 69 || i == 70) continue; // predicate overloads have their own contract
		check_accessor(array, unit, i, i & 1);
	}
	int native = unit_native_number(unit);
	vm_call(3444, list.i);
	assert(!PE_IsExist(native));
	heap_unref(model.i);
	heap_unref(list.i);
	PE_ReleaseMessage();
	puts("PASS: 100 original AIN UnitList construct/EmplaceBack/Last/AddLog/Free cycles release the unit, wrapper and native text part");
	return 0;
}
