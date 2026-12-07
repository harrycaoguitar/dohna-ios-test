#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
static int expected_result, dialog_error, dialogs;
static int qa_show_messagebox(const SDL_MessageBoxData *box, int *result)
{
	assert(box->numbuttons == 2);
	assert(box->buttons[0].buttonid == 1 && box->buttons[1].buttonid == 0);
	assert(!strcmp(box->message, "确认退出？"));
	dialogs++;
	*result = expected_result;
	return dialog_error;
}
#define SDL_ShowMessageBox qa_show_messagebox
#ifndef CONFIRM_VM_SOURCE
#define CONFIRM_VM_SOURCE "../src/vm.c"
#endif
#include CONFIRM_VM_SOURCE
#undef SDL_ShowMessageBox

static void check(bool hll, int result, int error)
{
	expected_result = result; dialog_error = error; dialogs = 0;
	int slot = heap_alloc_string(cstr_to_string("\xc8\xb7\xc8\xcf\xcd\xcb\xb3\xf6\xa3\xbf"));
	heap_ref(slot); // Observe the call consuming exactly one owning argument.
	stack_push(slot);
	if (hll) hll_call(0, 0, 0, -1);
	else system_call(SYS_MSGBOX_OK_CANCEL);
	int actual = stack_pop().i;
	printf("%s confirmation choice=%d dialog_error=%d -> result%d dialogs%d refs%d\n",
		hll ? "HLL" : "syscall", result, error, actual, dialogs, heap[slot].ref);
	assert(dialogs == 1 && actual == (!error && result == 1) && heap[slot].ref == 1);
	heap_unref(slot); assert(stack_ptr == 0);
}

int main(void)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	use_gbk = true;
	struct ain_hll_argument arg = {.type={.data=AIN_STRING}};
	struct ain_hll_function fn = {.name="MsgBoxOkCancel",.nr_arguments=1,.arguments=&arg,.return_type={.data=AIN_INT}};
	struct ain_library lib = {.name="system",.nr_functions=1,.functions=&fn};
	struct ain program = {.version=14,.nr_libraries=1,.libraries=&lib};
	ain = &program; heap_init(); stack = xcalloc(128, sizeof(*stack)); init_libraries();
	for (int hll=1;hll>=0;hll--) {
		check(hll, 0, 0); check(hll, 1, 0); check(hll, -1, 0); check(hll, 1, -1);
	}
	exit_libraries();
	puts("PASS: HLL and syscall confirmation show identical GBK text, obey OK/cancel/error and balance ownership");
	return 0;
}
