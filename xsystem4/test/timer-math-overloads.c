#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "system4/ain.h"
#include "system4/instructions.h"
#include "vm.h"
#include "vm/heap.h"
#include "vm/page.h"

static int structure(const char *name)
{
	for (int i = 0; i < ain->nr_structures; i++)
		if (!strcmp(ain->structures[i].name, name)) return i;
	assert(!"Original AIN structure missing");
	return -1;
}

static bool check_math(void)
{
	int checked = 0;
	bool ok = true;
	struct ain_library *lib = &ain->libraries[24];
	assert(!strcmp(lib->name, "Math"));
	for (int i = 0; i < lib->nr_functions; i++) {
		struct ain_hll_function *f = &lib->functions[i];
		bool minimum = !strcmp(f->name, "Min");
		if (!minimum && strcmp(f->name, "Max")) continue;
		if (f->nr_arguments != 2 && f->nr_arguments != 3) continue;
		bool floating = f->return_type.data == AIN_FLOAT;
		assert(floating || f->return_type.data == AIN_INT);
		for (int j = 0; j < f->nr_arguments; j++) {
			assert(f->arguments[j].type.data == f->return_type.data);
			int value = j == 0 ? 8 : j == 1 ? 5 : minimum ? -2 : 22;
			stack_push(floating ? (union vm_value){.f = value + 0.25f}
				: (union vm_value){.i = value});
		}
		hll_call(24, i, 0, -1);
		union vm_value result = stack_pop();
		int expected = minimum ? (f->nr_arguments == 3 ? -2 : 5)
			: (f->nr_arguments == 3 ? 22 : 8);
		bool matched = floating ? result.f == expected + 0.25f : result.i == expected;
		printf("Original Math.%s(%s x%d): result %.9g expected %.9g %s\n",
			f->name, floating ? "float" : "int", f->nr_arguments,
			floating ? result.f : (double)result.i,
			floating ? expected + 0.25 : (double)expected, matched ? "PASS" : "FAIL");
		ok &= matched;
		checked++;
		assert(stack_ptr == 0);
	}
	assert(checked == 8);
	return ok;
}

static bool check_delayed_clock(void)
{
	int manager = alloc_struct(structure("CASTimerManager"));
	vm_call(444, manager); // Original UpdateRate, with both rate tables empty.
	float rate = heap_get_page(manager)->values[4].f;
	printf("Original CASTimerManager.UpdateRate empty tables: %.9g expected 1\n", rate);
	union vm_value task;
	create_struct(structure("CASTask"), &task);
	stack_push(1700);
	vm_call(20652, task.i); // SetSpan returns an additional owning reference.
	heap_unref(stack_pop().i);
	stack_push(1);
	vm_call(20654, task.i);
	heap_unref(stack_pop().i);
	int motion_clock = alloc_struct(structure("RCASTimer"));
	heap_get_page(motion_clock)->values[0].i = 0;
	int elapsed = 0;
	for (; elapsed < 2000; ) {
		stack_push(16);
		stack_push((int)(16 * rate));
		vm_call(20640, task.i); // Original CASTask.UpdateEvent(raw, scaled).
		stack_push(16);
		vm_call(27257, motion_clock); // Original RCASTimer.AddTime.
		elapsed += 16;
		if (heap_get_page(task.i)->values[0].i >= 1700) break;
	}
	int motion_time = heap_get_page(motion_clock)->values[0].i;
	printf("Original 1700ms scaled task expires at raw %dms, RCASTimer %dms; expected 1712ms\n",
		elapsed, motion_time);
	assert(stack_ptr == 0);
	bool ok = rate == 1.f && elapsed == 1712 && motion_time == 1712.f;
	heap_unref(task.i);
	heap_unref(motion_clock);
	heap_unref(manager);
	return ok;
}

int main(int argc, char **argv)
{
	assert(argc == 2);
	setvbuf(stdout, NULL, _IONBF, 0);
	int error;
	ain = ain_open(argv[1], &error);
	assert(ain && ain->version == 14);
	for (int i = 0; i < ain->nr_libraries; i++) {
		const char *name = ain->libraries[i].name;
		if (strcmp(name, "Math") && strcmp(name, "Array") && strcmp(name, "Delegate")) {
			ain->libraries[i].name = "Math";
			ain->libraries[i].nr_functions = 0;
		}
	}
	heap_init();
	heap[0].ref = 1;
	heap[0].type = VM_PAGE;
	heap[0].page = alloc_page(GLOBAL_PAGE, 0, ain->nr_globals);
	for (int i = 0; i < ain->nr_globals; i++)
		heap[0].page->values[i] = variable_initval(ain->globals[i].type.data);
	stack = calloc(4096, sizeof(*stack));
	assert(stack);
	initialize_instructions(14);
	init_libraries();
	bool math_ok = check_math();
	bool clock_ok = check_delayed_clock();
	assert(math_ok && clock_ok);
	puts("PASS: actual AIN Math Min/Max overloads and scaled delayed task agree with the RCASTimer clock");
	return 0;
}
