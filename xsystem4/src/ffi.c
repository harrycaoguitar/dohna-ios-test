/* Copyright (C) 2019 Nunuhara Cabbage <nunuhara@haniwa.technology>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, see <http://gnu.org/licenses/>.
 */

#define VM_PRIVATE

#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <math.h>
#include <ffi.h>
#include <SDL.h>
#define PCRE2_CODE_UNIT_WIDTH 8
#include <pcre2.h>
#include <ctype.h>
#include <stdio.h>
#include "system4/ain.h"
#include "system4/file.h"
#include "gfx/font.h"

// Simple HashMap pool for AIN v14 HashMap HLL
struct hm_entry {
	char *key;
	int32_t value;
};
struct hm_table {
	bool used;
	struct hm_entry *entries;
	int count;
	int cap;
};
static struct hm_table *hm_pool = NULL;
static int hm_pool_cap = 0;

static int hm_create(void) {
	for (int i = 1; i < hm_pool_cap; i++) {
		if (!hm_pool[i].used) {
			hm_pool[i].used = true;
			hm_pool[i].entries = NULL;
			hm_pool[i].count = 0;
			hm_pool[i].cap = 0;
			return i;
		}
	}
	int new_cap = hm_pool_cap ? hm_pool_cap * 2 : 64;
	hm_pool = realloc(hm_pool, sizeof(struct hm_table) * new_cap);
	memset(hm_pool + hm_pool_cap, 0, sizeof(struct hm_table) * (new_cap - hm_pool_cap));
	int id = hm_pool_cap ? hm_pool_cap : 1;
	hm_pool_cap = new_cap;
	hm_pool[id].used = true;
	return id;
}

static struct hm_table *hm_get(int id) {
	if (id <= 0 || id >= hm_pool_cap || !hm_pool[id].used)
		return NULL;
	return &hm_pool[id];
}

static void hm_clear(struct hm_table *t) {
	if (!t) return;
	for (int i = 0; i < t->count; i++) free(t->entries[i].key);
	free(t->entries);
	t->entries = NULL;
	t->count = 0;
	t->cap = 0;
}
#include "system4/string.h"
#include "system4/utfsjis.h"
#include "vm.h"
#include "vm/heap.h"
#include "vm/page.h"
#include "savedata.h"
#include "xsystem4.h"
#include "hll/iarray.h"
#include "system4/hashtable.h"

#define HM_SNAPSHOT_MAGIC 0x31504d48 /* HMP1 */
#define HM_SNAPSHOT_VERSION 1

static bool hm_image_page(const struct page *p)
{
	return p && p->type == ARRAY_PAGE && p->a_type == AIN_ARRAY_INT &&
		p->array.rank == 1 && p->array.elem_slots <= 1;
}

static void hm_destroy_pool(struct hm_table *pool, int capacity)
{
	for (int i = 0; i < capacity; i++)
		hm_clear(&pool[i]);
	free(pool);
}

static bool hm_save(int slot)
{
	if (!page_index_valid(slot))
		return false;
	struct page *old = heap[slot].page;
	if (old && !hm_image_page(old))
		return false;
	// One flag per pool slot preserves released IDs and bounds Load's allocation.
	size_t words = 6 + (hm_pool_cap ? hm_pool_cap - 1 : 0);
	int used = 0;
	for (int i = 1; i < hm_pool_cap; i++) {
		struct hm_table *t = &hm_pool[i];
		if (!t->used)
			continue;
		used++;
		words++;
		for (int j = 0; j < t->count; j++) {
			size_t len = strlen(t->entries[j].key);
			if (len > INT_MAX - 2 || words > INT_MAX - len - 2)
				return false;
			words += len + 2;
		}
	}
	if (words > INT_MAX)
		return false;
	struct iarray_writer out;
	iarray_init_writer(&out, NULL);
	iarray_write(&out, HM_SNAPSHOT_MAGIC);
	iarray_write(&out, HM_SNAPSHOT_VERSION);
	iarray_write(&out, AIN_STRING);
	iarray_write(&out, AIN_INT);
	iarray_write(&out, hm_pool_cap);
	iarray_write(&out, used);
	for (int i = 1; i < hm_pool_cap; i++) {
		struct hm_table *t = &hm_pool[i];
		iarray_write(&out, t->used);
		if (!t->used)
			continue;
		iarray_write(&out, t->count);
		for (int j = 0; j < t->count; j++) {
			const unsigned char *key = (const unsigned char *)t->entries[j].key;
			iarray_write(&out, strlen(t->entries[j].key));
			// Preserve the original key bytes without encoding conversion.
			for (const unsigned char *p = key; *p; p++)
				iarray_write(&out, *p);
			iarray_write(&out, t->entries[j].value);
		}
	}
	struct page *image = iarray_to_page(&out);
	iarray_free_writer(&out);
	heap_set_page(slot, image);
	if (old) {
		delete_page_vars(old);
		free_page(old);
	}
	return true;
}

static bool hm_load(int slot)
{
	if (!page_index_valid(slot) || !hm_image_page(heap[slot].page))
		return false;
	const struct page *image = heap[slot].page;
	if (image->nr_vars < 6 || image->values[0].i != HM_SNAPSHOT_MAGIC ||
		image->values[1].i != HM_SNAPSHOT_VERSION || image->values[2].i != AIN_STRING ||
		image->values[3].i != AIN_INT)
		return false;
	int capacity = image->values[4].i, expected_used = image->values[5].i;
	if (capacity < 0 || capacity == 1 || capacity > image->nr_vars - 5 ||
		expected_used < 0 || expected_used > (capacity ? capacity - 1 : 0))
		return false;
	struct hm_table *next = capacity ? calloc(capacity, sizeof(*next)) : NULL;
	if (capacity && !next)
		return false;
	int pos = 6, used = 0;
	struct hash_table *keys = NULL;
	for (int id = 1; id < capacity; id++) {
		if (pos == image->nr_vars)
			goto invalid;
		int flag = image->values[pos++].i;
		if (flag != 0 && flag != 1)
			goto invalid;
		if (!flag)
			continue;
		if (pos == image->nr_vars)
			goto invalid;
		int count = image->values[pos++].i;
		if (count < 0 || count > (image->nr_vars - pos) / 2)
			goto invalid;
		struct hm_table *t = &next[id];
		t->used = true;
		t->entries = count ? calloc(count, sizeof(*t->entries)) : NULL;
		if (count && !t->entries)
			goto invalid;
		t->count = t->cap = count;
		used++;
		keys = ht_create(64);
		for (int j = 0; j < count; j++) {
			if (pos == image->nr_vars)
				goto invalid;
			int len = image->values[pos++].i;
			if (len < 0 || len >= image->nr_vars - pos)
				goto invalid;
			char *key = malloc((size_t)len + 1);
			if (!key)
				goto invalid;
			t->entries[j].key = key;
			for (int k = 0; k < len; k++) {
				int byte = image->values[pos++].i;
				if (byte < 1 || byte > 255)
					goto invalid;
				key[k] = byte;
			}
			key[len] = '\0';
			void *duplicate;
			if (_ht_get(keys, key, &duplicate))
				goto invalid;
			ht_put(keys, key, (void *)1);
			t->entries[j].value = image->values[pos++].i;
		}
		ht_free(keys);
		keys = NULL;
	}
	if (pos != image->nr_vars || used != expected_used)
		goto invalid;
	// Native tables own their keys and scalar values; no VM references are transferred.
	struct hm_table *old = hm_pool;
	int old_capacity = hm_pool_cap;
	hm_pool = next;
	hm_pool_cap = capacity;
	hm_destroy_pool(old, old_capacity);
	return true;
invalid:
	if (keys)
		ht_free(keys);
	hm_destroy_pool(next, capacity);
	return false;
}

#define HLL_MAX_ARGS 64

struct hll_function {
	void *fun;
	ffi_cif cif;
	unsigned int nr_args;
	ffi_type **args;
	ffi_type *return_type;
};

static struct hll_function **libraries = NULL;

static size_t split_character_size(const char *text, const char *end)
{
	if (end - text < 2)
		return 1;
	uint8_t lead = text[0], trail = text[1];
	bool lead_byte = use_gbk ? lead >= 0x81 && lead <= 0xfe
		: (lead >= 0x81 && lead <= 0x9f) || (lead >= 0xe0 && lead <= 0xfc);
	bool trail_byte = trail >= 0x40 && trail <= (use_gbk ? 0xfe : 0xfc) && trail != 0x7f;
	return lead_byte && trail_byte ? 2 : 1;
}

static struct page *split_append(struct page *array, const char *text, size_t length)
{
	int slot = heap_alloc_string(make_string(text, length));
	return array_pushback(array, (union vm_value){ .i = slot }, AIN_ARRAY_STRING, -1);
}

bool library_exists(int libno)
{
	return libraries[libno];
}

bool library_function_exists(int libno, int fno)
{
	return libraries[libno] && libraries[libno][fno].fun;
}

/*
 * Primitive HLL function tracing facility.
 */
//#define TRACE_HLL
#ifdef TRACE_HLL
#include "system4/string.h"

struct traced_library {
	const char *name;
	bool (*should_trace)(struct ain_hll_function *f, union vm_value **args);
};

static bool chipmunk_should_trace(struct ain_hll_function *f, union vm_value **args)
{
	const char *no_trace[] = {
		"SYSTEM_SetReadMessageSkipping",
		"Update",
		"KeepPreviousView",
		"Sleep",
	};
	for (unsigned i = 0; i < sizeof(no_trace) / sizeof(*no_trace); i++) {
		if (!strcmp(f->name, no_trace[i]))
			return false;
	}
	return true;
}

#include "parts.h"
#include "parts/parts_internal.h"
static bool gui_engine_should_trace(struct ain_hll_function *f, union vm_value **args)
{
	const char *no_trace[] = {
		"Parts_UpdateMotionTime",
		"UpdateInputState",
		"UpdateComponent",
		"UpdateParts",
		"GetMessageType",
		"ReleaseMessage",
		"Parts_SetPartsPixelDecide",
		"Parts_GetPartsShow",
		"Parts_IsCursorIn",
		"Parts_GetPartsAlpha",
	};
	for (unsigned i = 0; i < sizeof(no_trace) / sizeof(*no_trace); i++) {
		if (!strcmp(f->name, no_trace[i]))
			return false;
	}
	if (!strcmp(f->name, "Parts_SetPartsCG")) {
		static char *u = NULL;
		if (!u)
			u = utf2sjis("システム／ボタン／メニュー／通常", 0);
		struct string ***strs = (void*)args;
		struct string *s = *strs[1];
		return strcmp(s->text, u);
	}
	if (!strcmp(f->name, "Parts_SetPos")) {
		if (args[1]->i < 0 || args[2]->i < 0)
			return false;
		return PE_GetPartsX(args[0]->i) != args[1]->i || PE_GetPartsY(args[0]->i) != args[2]->i;
	}
	if (!strcmp(f->name, "Parts_SetZ"))
		return PE_GetPartsZ(args[0]->i) != args[1]->i;
	if (!strcmp(f->name, "Parts_SetShow"))
		return PE_GetPartsShow(args[0]->i) != args[1]->i;
	if (!strcmp(f->name, "Parts_SetAlpha"))
		return PE_GetPartsAlpha(args[0]->i) != args[1]->i;
	if (!strcmp(f->name, "Parts_SetPartsCGSurfaceArea")) {
		return false;
		struct parts *p = parts_try_get(args[0]->i);
		if (!p)
			return true;
		Rectangle *r = &p->sprites[args[5]->i].common.surface_area;
		return args[1]->i != r->x || args[2]->i != r->y
			|| args[3]->i != r->w || args[4]->i != r->h;
	}
	if (!strcmp(f->name, "Parts_SetAddColor")) {
		struct parts *p = parts_try_get(args[0]->i);
		if (!p)
			return true;
		SDL_Color *c = &p->local.add_color;
		return args[1]->i != c->r || args[2]->i != c->g || args[3]->i != c->b;
	}
	if (!strcmp(f->name, "Parts_GetPartsX"))
		return false;
	return true;
}

static bool parts_engine_should_trace(struct ain_hll_function *f, union vm_value **args)
{
	if (!strcmp(f->name, "Update"))
		return false;
	if (!strcmp(f->name, "SetAddColor"))
		return false;
	if (!strcmp(f->name, "SetAlpha"))
		return PE_GetPartsAlpha(args[0]->i) != args[1]->i;
	if (!strcmp(f->name, "SetPartsCGSurfaceArea"))
		return args[1]->i >= 0 && args[2]->i >= 0;
	if (!strcmp(f->name, "SetPartsConstructionSurfaceArea"))
		return args[1]->i >= 0 && args[2]->i >= 0;
	if (!strcmp(f->name, "SetPartsMagX"))
		return args[1]->f > 1.001 || args[1]->f < -1.001;
	if (!strcmp(f->name, "SetPartsMagY"))
		return args[1]->f > 1.001 || args[1]->f < -1.001;
	if (!strcmp(f->name, "SetPartsOriginPosMode"))
		return PE_GetPartsOriginPosMode(args[0]->i) != args[1]->i;
	if (!strcmp(f->name, "SetPartsRotateZ"))
		return args[1]->f > 0.001 || args[1]->f < -0.001;
	if (!strcmp(f->name, "SetPos"))
		return PE_GetPartsX(args[0]->i) != args[1]->i || PE_GetPartsX(args[0]->i) != args[2]->i;
	if (!strcmp(f->name, "SetShow")) {
		if (args[0]->i == 0)
			return false; // ???
		return PE_GetPartsShow(args[0]->i) != args[1]->i;
	}
	if (!strcmp(f->name, "SetZ"))
		return PE_GetPartsZ(args[0]->i) != args[1]->i;
	return true;
}

static bool sact_should_trace(struct ain_hll_function *f, union vm_value **args)
{
	const char *no_trace[] = {
		"Key_IsDown",
		"Mouse_ClearWheel",
		"Mouse_GetPos",
		"Mouse_GetWheel",
		"SP_GetWidth",
		"SP_GetHeight",
		"SP_ExistAlpha",
		"Update",
	};
	for (unsigned i = 0; i < sizeof(no_trace) / sizeof(*no_trace); i++) {
		if (!strcmp(f->name, no_trace[i]))
			return false;
	}
	return true;
}

struct traced_library traced_libraries[] = {
	{ "ChipmunkSpriteEngine", chipmunk_should_trace },
	{ "GUIEngine", gui_engine_should_trace },
	{ "PartsEngine", parts_engine_should_trace },
	{ "SACTDX", sact_should_trace },
};

static void print_hll_trace(struct ain_library *lib, struct ain_hll_function *f,
		      struct hll_function *fun, union vm_value *r, void *_args)
{
	sys_message("(%s) ", display_sjis0(ain->functions[call_stack[call_stack_ptr-1].fno].name));
	sys_message("%s.%s(", lib->name, f->name);
	union vm_value **args = _args;
	for (int i = 0; i < f->nr_arguments; i++) {
		if (i > 0) {
			sys_message(", ");
		}
		sys_message("%s=", display_sjis0(f->arguments[i].name));
		switch (f->arguments[i].type.data) {
		case AIN_INT:
		case AIN_LONG_INT:
			sys_message("%d", args[i]->i);
			break;
		case AIN_FLOAT:
			sys_message("%f", args[i]->f);
			break;
		case AIN_STRING: {
			struct string ***strs = _args;
			struct string *s = *strs[i];
			sys_message("\"%s\"", display_sjis0(s->text));
			break;
		}
		case AIN_BOOL:
			sys_message("%s", args[i]->i ? "true" : "false");
			break;
		case AIN_STRUCT:
			sys_message("<struct>");
			break;
		case AIN_ARRAY_TYPE:
			sys_message("<array>");
			break;
		case AIN_REF_TYPE:
			sys_message("<ref>");
			break;
		default:
			sys_message("<%d>", f->arguments[i].type.data);
			break;
		}
	}
	sys_message(")");

	ffi_call(&fun->cif, (void*)fun->fun, r, _args);

	switch (f->return_type.data) {
	case AIN_VOID:
		break;
	case AIN_INT:
		sys_message(" -> %d", r->i);
		break;
	case AIN_FLOAT:
		sys_message(" -> %f", r->f);
		break;
	case AIN_STRING:
		sys_message(" -> \"%s\"", display_sjis0(((struct string*)r->ref)->text));
		break;
	case AIN_BOOL:
		sys_message(" -> %s", r->i ? "true" : "false");
		break;
	default:
		sys_message(" -> <%d>", f->return_type.data);
		break;
	}
	for (int i = 0; i < f->nr_arguments; i++) {
		union vm_value ***args = _args;
		switch (f->arguments[i].type.data) {
		case AIN_REF_INT:
			sys_message(" (%s=%d)", display_sjis0(f->arguments[i].name), (*args[i])->i);
			break;
		case AIN_REF_FLOAT:
			sys_message(" (%s=%f)", display_sjis0(f->arguments[i].name), (*args[i])->f);
			break;
		default:
			break;
		}
	}
	sys_message("\n");
}

static void trace_hll_call(struct ain_library *lib, struct ain_hll_function *f,
		      struct hll_function *fun, union vm_value *r, void *_args)
{
	for (unsigned i = 0; i < sizeof(traced_libraries)/sizeof(*traced_libraries); i++) {
		struct traced_library *l = &traced_libraries[i];
		if (!strcmp(lib->name, l->name)) {
			if (!l->should_trace || l->should_trace(f, _args)) {
				print_hll_trace(lib, f, fun, r, _args);
				return;
			}
			break;
		}
	}

	ffi_call(&fun->cif, (void*)fun->fun, r, _args);
}
#endif /* TRACE_HLL */

static int qsort_cmp_str(const void *a, const void *b)
{
	const union vm_value *va = a, *vb = b;
	struct string *sa = (va->i >= 0 && heap_index_valid(va->i) && heap[va->i].type == VM_STRING) ? heap[va->i].s : &EMPTY_STRING;
	struct string *sb = (vb->i >= 0 && heap_index_valid(vb->i) && heap[vb->i].type == VM_STRING) ? heap[vb->i].s : &EMPTY_STRING;
	return strcmp(sa->text, sb->text);
}

static int qsort_cmp_int(const void *a, const void *b)
{
	const union vm_value *va = a, *vb = b;
	return (va->i > vb->i) ? 1 : (va->i < vb->i ? -1 : 0);
}

static struct page *safe_get_array(int slot)
{
	if (slot <= 0 || !heap_index_valid(slot) || heap[slot].type != VM_PAGE)
		return NULL;
	struct page *p = heap[slot].page;
	return (p && p->type == ARRAY_PAGE) ? p : NULL;
}


static struct string *string_regex_replace(const struct string *subject,
		const struct string *pattern, const struct string *replacement)
{
	// Match characters, not GBK/SJIS trail bytes that may equal regex syntax.
	char *text = sjis2utf(subject->text, subject->size);
	char *regex = sjis2utf(pattern->text, pattern->size);
	char *replace = sjis2utf(replacement->text, replacement->size);
	int error;
	PCRE2_SIZE offset;
	pcre2_code *code = pcre2_compile((PCRE2_SPTR)regex, PCRE2_ZERO_TERMINATED,
			PCRE2_UTF | PCRE2_UCP, &error, &offset, NULL);
	if (!code)
		VM_ERROR("Invalid String.ReplaceRegex pattern at byte %zu (PCRE2 %d)", (size_t)offset, error);
	PCRE2_SIZE capacity = max(strlen(text) + 1, 64), length = capacity;
	uint8_t *out = xmalloc(capacity);
	int count = pcre2_substitute(code, (PCRE2_SPTR)text, strlen(text), 0,
			PCRE2_SUBSTITUTE_GLOBAL | PCRE2_SUBSTITUTE_OVERFLOW_LENGTH,
			NULL, NULL, (PCRE2_SPTR)replace, strlen(replace), out, &length);
	if (count == PCRE2_ERROR_NOMEMORY) {
		capacity = length;
		out = xrealloc(out, capacity);
		count = pcre2_substitute(code, (PCRE2_SPTR)text, strlen(text), 0,
				PCRE2_SUBSTITUTE_GLOBAL, NULL, NULL,
				(PCRE2_SPTR)replace, strlen(replace), out, &length);
	}
	if (count < 0)
		VM_ERROR("String.ReplaceRegex failed (PCRE2 %d)", count);
	char *encoded = utf2sjis((char *)out, length);
	struct string *result = make_string(encoded, strlen(encoded));
	free(encoded); free(out); free(text); free(regex); free(replace);
	pcre2_code_free(code);
	return result;
}

static bool string_regex(const struct string *subject, const struct string *pattern,
		int result_slot, bool full, bool all)
{
	if (!subject || !pattern)
		return false;

	int error;
	PCRE2_SIZE offset;
	uint32_t options = full ? PCRE2_ANCHORED | PCRE2_ENDANCHORED : 0;
	pcre2_code *code = pcre2_compile((PCRE2_SPTR)pattern->text, pattern->size,
			options, &error, &offset, NULL);
	if (!code)
		return false;

	pcre2_match_data *match = pcre2_match_data_create_from_pattern(code, NULL);
	bool found = false;
	struct page *out = NULL;
	if (result_slot >= 0) {
		out = alloc_page(ARRAY_PAGE, AIN_ARRAY_STRING, 0);
		out->array.rank = 1;
		out->array.struct_type = -1;
		out->array.elem_slots = 1;
	}
	for (offset = 0; match && offset <= subject->size;) {
		int count = pcre2_match(code, (PCRE2_SPTR)subject->text, subject->size,
				offset, 0, match, NULL);
		if (count < 0)
			break;

		found = true;
		PCRE2_SIZE *span = pcre2_get_ovector_pointer(match);
		if (out) {
			int entries = all ? 1 : (int)pcre2_get_ovector_count(match);
			for (int i = 0; i < entries; i++) {
				PCRE2_SIZE start = span[2 * i], end = span[2 * i + 1];
				int slot = heap_alloc_slot(VM_STRING);
				heap[slot].s = start == PCRE2_UNSET ? string_ref(&EMPTY_STRING)
					: make_string(subject->text + start, end - start);
				out = array_pushback(out, (union vm_value){ .i = slot }, AIN_ARRAY_STRING, -1);
			}
		}
		if (!all)
			break;
		offset = span[1] + (span[1] == span[0]);
	}
	if (out) {
		delete_page(result_slot);
		heap_set_page(result_slot, out);
	}
	pcre2_match_data_free(match);
	pcre2_code_free(code);
	return found;
}

static bool callback_argument_needs_retain(int fno, int slot)
{
	if (!AIN_VERSION_GTE(ain, 14, 0))
		return true;
	// vm_call retains structs and old-style references itself. Wrapped
	// references borrow their targets; only these value types consume an
	// array-owned argument without retaining it in function_call.
	switch (ain->functions[fno].vars[slot].type.data) {
	case AIN_STRING:
	case AIN_DELEGATE:
	case AIN_ARRAY_TYPE:
	case AIN_ARRAY:
		return true;
	default:
		return false;
	}
}

void hll_call(int libno, int fno, int type_arg, int aref_temporary)
{
	struct ain_library *lib = &ain->libraries[libno];
	struct ain_hll_function *f = &lib->functions[fno];

	// AIN v14 built-in system HLL fast-path
	if (AIN_VERSION_GTE(ain, 11, 0) && !strcmp(lib->name, "system")) {
		if (AIN_VERSION_GTE(ain, 14, 0) && !strcmp(f->name, "ResumeSave") && f->nr_arguments == 3) {
			vm_hll_resume_save();
			return;
		}
		if (AIN_VERSION_GTE(ain, 14, 0) && !strcmp(f->name, "ResumeLoad") && f->nr_arguments == 2) {
			vm_hll_resume_load();
			return;
		}
		if (!strcmp(f->name, "Reset") && f->nr_arguments == 0)
			vm_reset();
		if (!strcmp(f->name, "GetTime")) {
			stack_push((int32_t)SDL_GetTicks());
			return;
		}
		if (!strcmp(f->name, "GetFuncStackName") && f->nr_arguments == 1) {
			stack_push(heap_alloc_string(vm_get_func_stack_name(stack_pop().i)));
			return;
		}
		if (!strcmp(f->name, "IsDebugMode")) {
			stack_push(0);
			return;
		}
		if (!strcmp(f->name, "Peek") || !strcmp(f->name, "PeekAll") || !strcmp(f->name, "LockPeek") || !strcmp(f->name, "UnlockPeek")) {
			return;
		}
		if (!strcmp(f->name, "Sleep") && f->nr_arguments == 1) {
			int ms = stack_pop().i;
			if (ms > 0) SDL_Delay(ms);
			return;
		}
		if (!strcmp(f->name, "Exit") && f->nr_arguments == 1) {
			vm_exit(stack_pop().i);
			return;
		}
		if (!strcmp(f->name, "MsgBoxOkCancel") && f->nr_arguments == 1) {
			vm_hll_msgbox_ok_cancel();
			return;
		}
		if ((!strcmp(f->name, "Error") || !strcmp(f->name, "Output") || !strcmp(f->name, "MsgBox"))
		    && f->nr_arguments == 1) {
			int s = stack_pop().i;
			struct string *str = s >= 0 ? heap_get_string(s) : NULL;
			if (str) {
				char *utf = sjis2utf(str->text, str->size);
				WARNING("[system.%s] %s", f->name, utf);
				free(utf);
				heap_unref(s);
			}
			if (f->return_type.data == AIN_STRING) {
				int rslot = heap_alloc_slot(VM_STRING);
				heap[rslot].s = string_ref(&EMPTY_STRING);
				stack_push(rslot);
			} else if (f->return_type.data != AIN_VOID) {
				stack_push(0);
			}
			return;
		}
		if (!strcmp(f->name, "GetSaveFolderName") && f->nr_arguments == 0) {
			const char *dir = config.save_dir ? config.save_dir : "SaveData";
			// HLL strings use the game's encoding; savedir_path converts them
			// back to UTF-8 before opening files.
			char *game_path = utf2sjis(dir, 0);
			stack_push(heap_alloc_string(cstr_to_string(game_path)));
			free(game_path);
			return;
		}
		if ((!strcmp(f->name, "ExistSaveFile") || !strcmp(f->name, "ExistsSaveFile")) && f->nr_arguments == 1) {
			int s = stack_pop().i;
			struct string *str = (s >= 0 && heap_index_valid(s) && heap[s].type == VM_STRING) ? heap[s].s : NULL;
			int exists = 0;
			if (str && str->size > 0) {
				char *path = savedir_path(str->text);
				exists = file_exists(path) ? 1 : 0;
				free(path);
			}
			if (s >= 0) heap_unref(s);
			stack_push(exists);
			return;
		}
		if (!strcmp(f->name, "DeleteSaveFile") && f->nr_arguments == 1) {
			int s = stack_pop().i;
			struct string *str = (s >= 0 && heap_index_valid(s) && heap[s].type == VM_STRING) ? heap[s].s : NULL;
			int ok = 0;
			if (str && str->size > 0) {
				char *path = savedir_path(str->text);
				ok = (remove(path) == 0) ? 1 : 0;
				free(path);
			}
			if (s >= 0) heap_unref(s);
			stack_push(ok);
			return;
		}
		if (!strcmp(f->name, "CopySaveFile") && f->nr_arguments == 2) {
			vm_copy_save_file();
			return;
		}
		if (f->nr_arguments == 3 && (!strcmp(f->name, "SerializeStruct") || !strcmp(f->name, "DeserializeStruct"))) {
			bool in_save_folder = stack_pop().i;
			int list_slot = stack_pop().i;
			int fn_slot = stack_pop().i;
			bool ok = string_index_valid(fn_slot)
				&& struct_save_file(heap_get_string(fn_slot)->text, safe_get_array(list_slot),
					in_save_folder, f->name[0] == 'D');
			heap_unref(list_slot);
			heap_unref(fn_slot);
			stack_push(ok);
			return;
		}
		if (f->nr_arguments == 3 && (!strcmp(f->name, "WriteSerializeStructComment") || !strcmp(f->name, "ReadSerializeStructComment"))) {
			bool in_save_folder = stack_pop().i;
			int comment_slot = stack_pop().i;
			int fn_slot = stack_pop().i;
			bool ok = false;
			if (string_index_valid(fn_slot) && string_index_valid(comment_slot)) {
				const char *filename = heap_get_string(fn_slot)->text;
				if (f->name[0] == 'W')
					ok = struct_save_comment(filename, in_save_folder, heap_get_string(comment_slot));
				else {
					struct string *comment = struct_load_comment(filename, in_save_folder);
					ok = comment != NULL;
					heap_string_assign(comment_slot, ok ? comment : string_ref(&EMPTY_STRING));
				}
			}
			if (f->name[0] == 'W')
				heap_unref(comment_slot);
			heap_unref(fn_slot);
			stack_push(ok);
			return;
		}
	}

	// AIN v14 built-in generic Array HLL fast-path
	if (AIN_VERSION_GTE(ain, 11, 0) && !strcmp(lib->name, "Array")) {
		if (!strcmp(f->name, "SYSTEMONLY_GetStructPageList") && f->nr_arguments == 1) {
			int slot = stack_pop().i;
			struct page *src = safe_get_array(slot);
			int width = src ? max(1, src->array.elem_slots) : 1;
			int count = src ? src->nr_vars / width : 0;
			struct page *arr = alloc_page(ARRAY_PAGE, AIN_ARRAY_INT, count);
			arr->array.struct_type = -1;
			arr->array.rank = 1;
			for (int i = 0; i < count; i++)
				arr->values[i] = src->values[i * width];
			stack_push(heap_alloc_page(arr));
			return;
		}
		if (!strcmp(f->name, "EmplaceBack") && f->nr_arguments == 1) {
			int slot = stack_pop().i;
			struct page *old = slot > 0 ? heap_get_page(slot) : NULL;
			if (old && old->type != ARRAY_PAGE) old = NULL;
			enum ain_data_type dt = old ? old->a_type : AIN_ARRAY_INT;
			int st = old ? old->array.struct_type : -1;
			int new_idx = old ? old->nr_vars : 0;
			union vm_value elem = { .i = 0 };
			if (dt == AIN_ARRAY_STRUCT && st >= 0 && st < ain->nr_structures) {
				create_struct(st, &elem);
			} else if (dt == AIN_ARRAY_STRING) {
				int sslot = heap_alloc_slot(VM_STRING);
				heap[sslot].s = string_ref(&EMPTY_STRING);
				elem.i = sslot;
			} else if (type_arg == 2) {
				WARNING("[EMPLACE-0] slot=%d old=%p dt=%d st=%d type_arg=%d", slot, (void*)old, dt, st, type_arg);
			}
			if (slot > 0) {
				struct page *np = array_pushback(old, elem, dt, st);
				heap_set_page(slot, np);
				new_idx = np ? np->nr_vars - 1 : 0;
			}
			if (type_arg == 1) {
				if (slot > 0) heap_ref(slot);
				stack_push(slot);
				stack_push(new_idx);
			} else {
				if ((dt == AIN_ARRAY_STRUCT || dt == AIN_ARRAY_STRING) && elem.i > 0)
					heap_ref(elem.i);
				stack_push(elem);
			}
			return;
		}
		if (!strcmp(f->name, "At") && f->nr_arguments == 2) {
			int idx = stack_pop().i;
			int slot = stack_pop().i;
			struct page *p = safe_get_array(slot);
			int es = (p && p->array.elem_slots > 1) ? p->array.elem_slots : 1;
			if (type_arg == 1 || (fno & 1)) {
				if (!p || idx < 0 || idx * es >= p->nr_vars) {
					stack_push(-1);
					stack_push(0);
				} else {
					heap_ref(slot);
					stack_push(slot);
					stack_push(idx * es);
				}
			} else {
				if (!p || idx < 0 || idx * es >= p->nr_vars) {
					stack_push(-1);
					if (es == 2) stack_push(0);
				} else {
					if ((p->a_type == AIN_ARRAY_STRUCT || p->a_type == AIN_ARRAY_STRING || es == 2) && p->values[idx * es].i > 0)
						heap_ref(p->values[idx * es].i);
					stack_push(p->values[idx * es]);
					if (es == 2) stack_push(p->values[idx * es + 1]);
				}
			}
			return;
		}
		if ((!strcmp(f->name, "Last") || !strcmp(f->name, "Back")) && f->nr_arguments == 1) {
			int slot = stack_pop().i;
			struct page *p = safe_get_array(slot);
			int es = (p && p->array.elem_slots > 1) ? p->array.elem_slots : 1;
			if (type_arg == 1 || (fno & 1)) {
				if (!p || p->nr_vars <= 0) {
					stack_push(-1);
					stack_push(0);
				} else {
					heap_ref(slot);
					stack_push(slot);
					stack_push(p->nr_vars - es);
				}
			} else {
				if (!p || p->nr_vars <= 0) {
					stack_push(-1);
					if (es == 2) stack_push(0);
				} else {
					int idx = p->nr_vars - es;
					if ((p->a_type == AIN_ARRAY_STRUCT || p->a_type == AIN_ARRAY_STRING || es == 2) && p->values[idx].i > 0)
						heap_ref(p->values[idx].i);
					stack_push(p->values[idx]);
					if (es == 2) stack_push(p->values[idx + 1]);
				}
			}
			return;
		}
		if ((!strcmp(f->name, "First") || !strcmp(f->name, "Front")) && f->nr_arguments == 1) {
			int slot = stack_pop().i;
			struct page *p = safe_get_array(slot);
			int es = (p && p->array.elem_slots > 1) ? p->array.elem_slots : 1;
			if (type_arg == 1 || (fno & 1)) {
				if (!p || p->nr_vars <= 0) {
					stack_push(-1);
					stack_push(0);
				} else {
					heap_ref(slot);
					stack_push(slot);
					stack_push(0);
				}
			} else {
				if (!p || p->nr_vars <= 0) {
					stack_push(-1);
					if (es == 2) stack_push(0);
				} else {
					if ((p->a_type == AIN_ARRAY_STRUCT || p->a_type == AIN_ARRAY_STRING || es == 2) && p->values[0].i > 0)
						heap_ref(p->values[0].i);
					stack_push(p->values[0]);
					if (es == 2) stack_push(p->values[1]);
				}
			}
			return;
		}
		if (!strcmp(f->name, "First") && f->nr_arguments == 2) {
			int pred_fno = stack_pop().i;
			int pred_obj = stack_pop().i;
			int slot = stack_pop().i;
			struct page *p = slot > 0 ? heap_get_page(slot) : NULL;
			union vm_value found = { .i = -1 };
			int ta_kind = (type_arg & 0xFFFF);
			// A ref to an optional element is a page and a slot offset,
			// not the optional payload and tag stored at that offset.
			bool optional_ref = AIN_VERSION_GTE(ain, 14, 0) && (type_arg >> 16) == 3;
			if (optional_ref) {
				int stride = p && p->type == ARRAY_PAGE && p->array.elem_slots > 1
					? p->array.elem_slots : (ta_kind == 3 ? 3 : 2);
				if (p && p->type == ARRAY_PAGE && pred_fno > 0 && pred_fno < ain->nr_functions) {
					for (int i = 0; i + stride <= p->nr_vars; i += stride) {
						for (int j = 0; j < stride; j++)
							stack_push(p->values[i + j]);
						vm_call(pred_fno, pred_obj);
						if (stack_pop().i) {
							heap_ref(slot);
							stack_push(slot);
							stack_push(i);
							return;
						}
					}
				}
				// The caller dereferences the result unconditionally.
				struct page *none = alloc_page(ARRAY_PAGE, AIN_ARRAY_INT, stride);
				none->array.rank = 1;
				none->array.elem_slots = stride;
				none->values[0].i = -1;
				none->values[stride - 1].i = 1;
				stack_push(heap_alloc_page(none));
				stack_push(0);
				return;
			}
			int es = ((p && p->array.elem_slots == 2) || ta_kind == 3) ? 2 : 1;
			union vm_value found_second = { .i = 0 };
			if (p && p->type == ARRAY_PAGE && pred_fno > 0 && pred_fno < ain->nr_functions) {
				for (int i = 0; i + es <= p->nr_vars; i += es) {
					if ((p->a_type == AIN_ARRAY_STRING || p->a_type == AIN_ARRAY_STRUCT || ta_kind == 2) &&
					    p->values[i].i > 0 && heap_index_valid(p->values[i].i) && callback_argument_needs_retain(pred_fno, 0))
						heap_ref(p->values[i].i);
					stack_push(p->values[i]);
					if (es == 2)
						stack_push(p->values[i + 1]);
					vm_call(pred_fno, pred_obj);
					int matched = stack_pop().i;
					if (matched) {
						found = p->values[i];
						if (es == 2)
							found_second = p->values[i + 1];
						if ((p->a_type == AIN_ARRAY_STRING || p->a_type == AIN_ARRAY_STRUCT || ta_kind == 2) &&
						    found.i > 0 && heap_index_valid(found.i))
							heap_ref(found.i);
						break;
					}
				}
			}
			stack_push(found);
			if (es == 2)
				stack_push(found_second);
			return;
		}
		if (!strcmp(f->name, "Last") && f->nr_arguments == 2) {
			int pred_fno = stack_pop().i;
			int pred_obj = stack_pop().i;
			int slot = stack_pop().i;
			struct page *p = safe_get_array(slot);
			union vm_value found = { .i = -1 };
			if (p && pred_fno > 0 && pred_fno < ain->nr_functions) {
				for (int i = p->nr_vars - 1; i >= 0; i--) {
					if ((p->a_type == AIN_ARRAY_STRING || p->a_type == AIN_ARRAY_STRUCT) && p->values[i].i > 0 && callback_argument_needs_retain(pred_fno, 0))
						heap_ref(p->values[i].i);
					stack_push(p->values[i]);
					vm_call(pred_fno, pred_obj);
					if (stack_pop().i) {
						found = p->values[i];
						if ((p->a_type == AIN_ARRAY_STRING || p->a_type == AIN_ARRAY_STRUCT) && found.i > 0)
							heap_ref(found.i);
						break;
					}
				}
			}
			stack_push(found);
			return;
		}
		if ((!strcmp(f->name, "Max") || !strcmp(f->name, "Min")) && (f->nr_arguments == 1 || f->nr_arguments == 2)) {
			bool is_max = !strcmp(f->name, "Max");
			int cmp_fno = -1, cmp_obj = -1;
			if (f->nr_arguments == 2) {
				cmp_fno = stack_pop().i;
				cmp_obj = stack_pop().i;
			}
			int slot = stack_pop().i;
			struct page *p = safe_get_array(slot);
			int best = -1;
			if (p && p->nr_vars > 0) {
				best = 0;
				for (int i = 1; i < p->nr_vars; i++) {
					bool better = false;
					if (cmp_fno > 0 && cmp_fno < ain->nr_functions) {
						// Comparator is less-than: cmp(a, b) == true iff a < b
						union vm_value a = is_max ? p->values[best] : p->values[i];
						union vm_value b = is_max ? p->values[i] : p->values[best];
						if ((p->a_type == AIN_ARRAY_STRING || p->a_type == AIN_ARRAY_STRUCT) && a.i > 0 && callback_argument_needs_retain(cmp_fno, 0))
							heap_ref(a.i);
						stack_push(a);
						if ((p->a_type == AIN_ARRAY_STRING || p->a_type == AIN_ARRAY_STRUCT) && b.i > 0 && callback_argument_needs_retain(cmp_fno, 1))
							heap_ref(b.i);
						stack_push(b);
						vm_call(cmp_fno, cmp_obj);
						better = stack_pop().i != 0;
					} else if (p->a_type == AIN_ARRAY_FLOAT) {
						better = is_max ? (p->values[i].f > p->values[best].f) : (p->values[i].f < p->values[best].f);
					} else if (p->a_type == AIN_ARRAY_STRING) {
						struct string *sa = p->values[i].i >= 0 ? heap_get_string(p->values[i].i) : &EMPTY_STRING;
						struct string *sb = p->values[best].i >= 0 ? heap_get_string(p->values[best].i) : &EMPTY_STRING;
						int c = strcmp(sa->text, sb->text);
						better = is_max ? (c > 0) : (c < 0);
					} else {
						better = is_max ? (p->values[i].i > p->values[best].i) : (p->values[i].i < p->values[best].i);
					}
					if (better) best = i;
				}
			}
			if (type_arg == 1) {
				if (best < 0) {
					stack_push(-1);
					stack_push(0);
				} else {
					heap_ref(slot);
					stack_push(slot);
					stack_push(best);
				}
			} else {
				if (best < 0) {
					stack_push(-1);
				} else {
					if ((p->a_type == AIN_ARRAY_STRUCT || p->a_type == AIN_ARRAY_STRING) && p->values[best].i > 0)
						heap_ref(p->values[best].i);
					stack_push(p->values[best]);
				}
			}
			return;
		}
		if (!strcmp(f->name, "All") && f->nr_arguments == 2) {
			int pred_fno = stack_pop().i;
			int pred_obj = stack_pop().i;
			int slot = stack_pop().i;
			struct page *p = safe_get_array(slot);
			int all = 1;
			if (p && pred_fno > 0 && pred_fno < ain->nr_functions) {
				for (int i = 0; i < p->nr_vars; i++) {
					if ((p->a_type == AIN_ARRAY_STRING || p->a_type == AIN_ARRAY_STRUCT) && p->values[i].i > 0 && callback_argument_needs_retain(pred_fno, 0))
						heap_ref(p->values[i].i);
					stack_push(p->values[i]);
					vm_call(pred_fno, pred_obj);
					if (!stack_pop().i) { all = 0; break; }
				}
			}
			stack_push(all);
			return;
		}
		if (!strcmp(f->name, "Remain") && f->nr_arguments == 2) {
			int pred_fno = stack_pop().i;
			int pred_obj = stack_pop().i;
			int slot = stack_pop().i;
			struct page *p = safe_get_array(slot);
			if (p && p->nr_vars > 0 && pred_fno > 0 && pred_fno < ain->nr_functions) {
				enum ain_data_type dt = p->a_type;
				int st = p->array.struct_type;
				union vm_value *tmp = xmalloc(p->nr_vars * sizeof(union vm_value));
				int kept_cnt = 0;
				for (int i = 0; i < p->nr_vars; i++) {
					if ((dt == AIN_ARRAY_STRUCT || dt == AIN_ARRAY_STRING) && p->values[i].i > 0 && callback_argument_needs_retain(pred_fno, 0))
						heap_ref(p->values[i].i);
					stack_push(p->values[i]);
					vm_call(pred_fno, pred_obj);
					if (stack_pop().i) {
						tmp[kept_cnt++] = p->values[i];
					} else if ((dt == AIN_ARRAY_STRUCT || dt == AIN_ARRAY_STRING) && p->values[i].i > 0) {
						heap_unref(p->values[i].i);
					}
				}
				struct page *kept = alloc_page(ARRAY_PAGE, dt, kept_cnt);
				kept->array.struct_type = st;
				kept->array.rank = 1;
				if (kept_cnt > 0) memcpy(kept->values, tmp, kept_cnt * sizeof(union vm_value));
				free(tmp);
				free_page(p);
				heap_set_page(slot, kept);
			}
			if (slot > 0) heap_ref(slot);
			stack_push(slot);
			return;
		}
		if (!strcmp(f->name, "IsExist") && f->nr_arguments == 2) {
			if (f->arguments[1].type.data == 95) {
				int pred_fno = stack_pop().i;
				int pred_obj = stack_pop().i;
				int slot = stack_pop().i;
				struct page *p = safe_get_array(slot);
				int found = 0;
				if (p && pred_fno > 0 && pred_fno < ain->nr_functions) {
					int es = (p->array.elem_slots == 2 || (type_arg & 0xFFFF) == 3) ? 2 : 1;
					for (int i = 0; i + es <= p->nr_vars; i += es) {
						if ((p->a_type == AIN_ARRAY_STRING || p->a_type == AIN_ARRAY_STRUCT) && p->values[i].i > 0 && callback_argument_needs_retain(pred_fno, 0))
							heap_ref(p->values[i].i);
						stack_push(p->values[i]);
						if (es == 2)
							stack_push(p->values[i + 1]);
						vm_call(pred_fno, pred_obj);
						if (stack_pop().i) { found = 1; break; }
					}
				}
				stack_push(found);
				return;
			} else {
				union vm_value val = stack_pop();
				int slot = stack_pop().i;
				struct page *p = safe_get_array(slot);
				int found = 0;
				if (p) {
					for (int i = 0; i < p->nr_vars; i++) {
						if (p->a_type == AIN_ARRAY_STRING) {
							struct string *a = p->values[i].i >= 0 ? heap_get_string(p->values[i].i) : NULL;
							struct string *b = val.i >= 0 ? heap_get_string(val.i) : NULL;
							if (a && b && !strcmp(a->text, b->text)) { found = 1; break; }
						} else if (p->values[i].i == val.i) {
							found = 1; break;
						}
					}
					if (p->a_type == AIN_ARRAY_STRING && val.i >= 0) heap_unref(val.i);
				}
				stack_push(found);
				return;
			}
		}
		if ((!strcmp(f->name, "Find") || !strcmp(f->name, "FindLast")) &&
				f->nr_arguments >= 2 && f->nr_arguments <= 4) {
			bool reverse = !strcmp(f->name, "FindLast");
			bool is_pred = (f->arguments[f->nr_arguments - 1].type.data == 95);
			int pred_fno = 0, pred_obj = 0;
			union vm_value val = {0};
			if (is_pred) {
				pred_fno = stack_pop().i;
				pred_obj = stack_pop().i;
			} else {
				val = stack_pop();
			}
			int end = -1, begin = 0;
			if (f->nr_arguments == 4) {
				end = stack_pop().i;
				begin = stack_pop().i;
			} else if (f->nr_arguments == 3) {
				begin = stack_pop().i;
			}
			int slot = stack_pop().i;
			struct page *p = safe_get_array(slot);
			int found = -1;
			if (p && p->type == ARRAY_PAGE) {
				int es = (p->array.elem_slots > 1) ? p->array.elem_slots : 1;
				int n = p->nr_vars / es;
				if (begin < 0) begin = 0;
				if (end < 0 || end > n) end = n;
				if (is_pred) {
					if (pred_fno > 0 && pred_fno < ain->nr_functions) {
						for (int j = begin; j < end; j++) {
							int i = reverse ? end - 1 - (j - begin) : j;
							int idx = i * es;
							if ((p->a_type == AIN_ARRAY_STRING || p->a_type == AIN_ARRAY_STRUCT || es == 2) && p->values[idx].i > 0 && callback_argument_needs_retain(pred_fno, 0))
								heap_ref(p->values[idx].i);
							for (int k = 0; k < es; k++)
								stack_push(p->values[idx + k]);
							vm_call(pred_fno, pred_obj);
							if (stack_pop().i) { found = i; break; }
						}
					}
				} else {
					for (int j = begin; j < end; j++) {
						int i = reverse ? end - 1 - (j - begin) : j;
						int idx = i * es;
						if (p->a_type == AIN_ARRAY_STRING) {
							struct string *a = p->values[idx].i >= 0 ? heap_get_string(p->values[idx].i) : NULL;
							struct string *b = val.i >= 0 ? heap_get_string(val.i) : NULL;
							if (a && b && !strcmp(a->text, b->text)) { found = i; break; }
						} else if (p->values[idx].i == val.i) {
							found = i; break;
						}
					}
					if (p->a_type == AIN_ARRAY_STRING && val.i >= 0) heap_unref(val.i);
				}
			}
			stack_push(found);
			return;
		}
		if (!strcmp(f->name, "Erase") && f->nr_arguments == 2) {
			if (f->arguments[1].type.data == AIN_HLL_FUNC) {
				int pred_fno = stack_pop().i;
				int pred_obj = stack_pop().i;
				int slot = stack_pop().i;
				bool ok = false;
				struct page *p = safe_get_array(slot);
				if (p && pred_fno > 0 && pred_fno < ain->nr_functions) {
					int stride = max(p->array.elem_slots, (type_arg & 0xffff) == 3 ? 2 : 1);
					if (stride != ain->functions[pred_fno].nr_args || p->nr_vars % stride)
						VM_ERROR("Array.Erase predicate has the wrong number of argument slots");
					for (int i = 0; i < p->nr_vars; i += stride) {
						if ((p->a_type == AIN_ARRAY_STRING || p->a_type == AIN_ARRAY_STRUCT) && p->values[i].i > 0 && callback_argument_needs_retain(pred_fno, 0))
							heap_ref(p->values[i].i);
						for (int j = 0; j < stride; j++)
							stack_push(p->values[i + j]);
						vm_call(pred_fno, pred_obj);
						if (stack_pop().i) {
							p->array.elem_slots = stride;
							p = array_erase(p, i / stride, &ok);
							heap_set_page(slot, p);
							break;
						}
					}
				}
				if (f->return_type.data != AIN_VOID)
					stack_push(ok ? 1 : 0);
				return;
			}
			int idx = stack_pop().i;
			int slot = stack_pop().i;
			bool ok = false;
			if (slot > 0) {
				struct page *old = heap_get_page(slot);
				if (old && old->type == ARRAY_PAGE)
					heap_set_page(slot, array_erase(old, idx, &ok));
			}
			if (f->return_type.data != AIN_VOID)
				stack_push(ok ? 1 : 0);
			return;
		}
		if ((!strcmp(f->name, "Numof") || !strcmp(f->name, "Count")) && f->nr_arguments == 1) {
			int slot = stack_pop().i;
			struct page *p = slot > 0 ? heap_get_page(slot) : NULL;
			int es = (p && p->type == ARRAY_PAGE && p->array.elem_slots > 1) ? p->array.elem_slots : 1;
			stack_push((p && p->type == ARRAY_PAGE) ? (p->nr_vars / es) : 0);
			return;
		}
		if ((!strcmp(f->name, "Count") || !strcmp(f->name, "Numof")) && f->nr_arguments == 2 && f->arguments[1].type.data == 95) {
			int pred_fno = stack_pop().i;
			int pred_obj = stack_pop().i;
			int slot = stack_pop().i;
			struct page *p = safe_get_array(slot);
			int cnt = 0;
			if (p && pred_fno > 0 && pred_fno < ain->nr_functions) {
				for (int i = 0; i < p->nr_vars; i++) {
					if ((p->a_type == AIN_ARRAY_STRING || p->a_type == AIN_ARRAY_STRUCT) && p->values[i].i > 0 && callback_argument_needs_retain(pred_fno, 0))
						heap_ref(p->values[i].i);
					stack_push(p->values[i]);
					vm_call(pred_fno, pred_obj);
					if (stack_pop().i) cnt++;
				}
			}
			stack_push(cnt);
			return;
		}
		if (!strcmp(f->name, "Shuffle") && (f->nr_arguments == 1 || f->nr_arguments == 2)) {
			uint32_t seed = (f->nr_arguments == 2) ? (uint32_t)stack_pop().i : (uint32_t)rand();
			int slot = stack_pop().i;
			struct page *p = safe_get_array(slot);
			if (p && p->nr_vars > 1) {
				int es = (p->array.elem_slots > 1) ? p->array.elem_slots : 1;
				int n = p->nr_vars / es;
				uint32_t st = seed ? seed : 0x12345678u;
				for (int i = n - 1; i > 0; i--) {
					st = st * 1664525u + 1013904223u;
					int j = (int)(st % (uint32_t)(i + 1));
					for (int k = 0; k < es; k++) {
						union vm_value tmp = p->values[i * es + k];
						p->values[i * es + k] = p->values[j * es + k];
						p->values[j * es + k] = tmp;
					}
				}
			}
			return;
		}
		if (!strcmp(f->name, "Empty") && f->nr_arguments == 1) {
			int slot = stack_pop().i;
			struct page *p = slot > 0 ? heap_get_page(slot) : NULL;
			stack_push((!p || p->type != ARRAY_PAGE || p->nr_vars == 0) ? 1 : 0);
			return;
		}
		if (!strcmp(f->name, "Any") && f->nr_arguments == 1) {
			int slot = stack_pop().i;
			struct page *p = slot > 0 ? heap_get_page(slot) : NULL;
			stack_push((p && p->type == ARRAY_PAGE && p->nr_vars > 0) ? 1 : 0);
			return;
		}
		if (!strcmp(f->name, "Any") && f->nr_arguments == 2) {
			int pred_fno = stack_pop().i;
			int pred_obj = stack_pop().i;
			int slot = stack_pop().i;
			struct page *p = safe_get_array(slot);
			int any = 0;
			if (p && pred_fno > 0 && pred_fno < ain->nr_functions) {
				int stride = max(p->array.elem_slots, (type_arg & 0xFFFF) == 3 ? 2 : 1);
				if (stride != ain->functions[pred_fno].nr_args)
					VM_ERROR("Array.Any predicate has the wrong number of argument slots");
				for (int i = 0; i + stride <= p->nr_vars; i += stride) {
					if ((p->a_type == AIN_ARRAY_STRING || p->a_type == AIN_ARRAY_STRUCT) && p->values[i].i > 0 && callback_argument_needs_retain(pred_fno, 0))
						heap_ref(p->values[i].i);
					for (int j = 0; j < stride; j++)
						stack_push(p->values[i + j]);
					vm_call(pred_fno, pred_obj);
					if (stack_pop().i) { any = 1; break; }
				}
			}
			stack_push(any);
			return;
		}
		if ((!strcmp(f->name, "Alloc") || !strcmp(f->name, "Realloc")) && f->nr_arguments == 2) {
			union vm_value dim = stack_pop();
			int slot = stack_pop().i;
			if (slot > 0) {
				struct page *old = safe_get_array(slot);
				enum ain_data_type dt = old ? old->a_type : AIN_ARRAY_INT;
				int st = old ? old->array.struct_type : -1;
				bool preserve = !strcmp(f->name, "Realloc");
				bool optional = AIN_VERSION_GTE(ain, 14, 0) && (type_arg >> 16) == 3;
				int stride = old && old->array.elem_slots > 1 ? old->array.elem_slots : 1;
				if (optional && stride == 1)
					stride = (type_arg & 0xFFFF) == 3 ? 3 : 2;
				if (dim.i < 0 || dim.i > INT_MAX / stride)
					VM_ERROR("Invalid Array.%s length: %d", f->name, dim.i);
				if (stride > 1) {
					int count = dim.i * stride;
					int copied = preserve && old ? min(old->nr_vars, count) : 0;
					if ((type_arg & 0xFFFF) == 3)
						dt = AIN_ARRAY_STRUCT;
					struct page *next = alloc_page(ARRAY_PAGE, dt, count);
					if (old)
						next->array = old->array;
					next->array.rank = 1;
					next->array.struct_type = st;
					next->array.elem_slots = stride;
					next->array.struct_refs = dt == AIN_ARRAY_STRUCT;
					if (copied)
						memcpy(next->values, old->values, copied * sizeof(*next->values));
					for (int i = copied; i < count; i += stride) {
						next->values[i].i = -1;
						for (int j = 1; j < stride; j++)
							next->values[i + j].i = 0;
						if (optional)
							next->values[i + stride - 1].i = 1;
					}
					if (old) {
						// Preserved elements transfer ownership to the new page.
						for (int i = copied; i < old->nr_vars; i++)
							variable_fini(old->values[i], variable_type(old, i, NULL, NULL), true);
						free_page(old);
					}
					heap_set_page(slot, next);
				} else if (preserve && old) {
					heap_set_page(slot, realloc_array(old, 1, &dim, dt, st, true));
				} else {
					bool struct_refs = old && old->array.struct_refs;
					if (old) {
						delete_page_vars(old);
						free_page(old);
					}
					struct page *next = alloc_array(1, &dim, dt, st, true);
					if (next)
						next->array.struct_refs = struct_refs;
					heap_set_page(slot, next);
				}
			}
			return;
		}
		if ((!strcmp(f->name, "Free") || !strcmp(f->name, "Clear")) && f->nr_arguments == 1) {
			int slot = stack_pop().i;
			if (slot > 0) {
				struct page *old = heap_get_page(slot);
				if (old && old->type == ARRAY_PAGE) {
					struct page *np = alloc_page(ARRAY_PAGE, old->a_type, 0);
					np->array = old->array;
					delete_page_vars(old);
					free_page(old);
					heap_set_page(slot, np);
				}
			}
			return;
		}
		if ((!strcmp(f->name, "PushBack") || !strcmp(f->name, "Add")) && f->nr_arguments == 2) {
			int kind = type_arg & 0xFFFF;
			int es = kind == 3 ? 2 : 1;
			// The optional form appends the tag after the payload slots.
			if (AIN_VERSION_GTE(ain, 14, 0) && (type_arg >> 16) == 3)
				es++;
			union vm_value values[3];
			for (int i = es - 1; i >= 0; i--)
				values[i] = stack_pop();
			int slot = stack_pop().i;
			// A_REF already created an owned copy. A direct wrapped value
			// or an interface payload is borrowed and still needs retaining.
			bool owns_value = es == 1 && values[0].i == aref_temporary && aref_temporary > 0;
			if (slot > 0) {
				struct page *old = heap_get_page(slot);
				if (old && old->type != ARRAY_PAGE) old = NULL;
				enum ain_data_type dt = old ? old->a_type : AIN_ARRAY_INT;
				int st = old ? old->array.struct_type : -1;
				if (!owns_value && (dt == AIN_ARRAY_STRUCT || dt == AIN_ARRAY_STRING || kind == 2 || kind == 3) &&
				    values[0].i > 0 && heap_index_valid(values[0].i))
					heap_ref(values[0].i);
				struct page *np = old;
				for (int i = 0; i < es; i++)
					np = array_pushback(np, values[i], dt, st);
				if (es > 1)
					np->array.elem_slots = es;
				heap_set_page(slot, np);
			} else if (owns_value)
				heap_unref(aref_temporary);
			return;
		}
		if ((!strcmp(f->name, "Concat") || !strcmp(f->name, "AddRange")) && f->nr_arguments == 2) {
			int src_slot = stack_pop().i;
			int dst_slot = stack_pop().i;
			struct page *src = safe_get_array(src_slot);
			if (dst_slot > 0 && src && src->nr_vars > 0) {
				struct page *dst = safe_get_array(dst_slot);
				enum ain_data_type dt = dst ? dst->a_type : src->a_type;
				int st = dst ? dst->array.struct_type : src->array.struct_type;
				for (int i = 0; i < src->nr_vars; i++) {
					enum ain_data_type item_type = variable_type(src, i, NULL, NULL);
					if ((item_type == AIN_STRUCT || item_type == AIN_STRING) && src->values[i].i > 0)
						heap_ref(src->values[i].i);
					dst = array_pushback(dst, src->values[i], dt, st);
				}
				if (dst)
					dst->array = src->array;
				heap_set_page(dst_slot, dst);
			}
			return;
		}
		if (!strcmp(f->name, "ShallowCopy") && f->nr_arguments == 1) {
			int slot = stack_pop().i;
			struct page *p = safe_get_array(slot);
			int rslot = heap_alloc_slot(VM_PAGE);
			if (p) {
				struct page *np = alloc_page(ARRAY_PAGE, p->a_type, p->nr_vars);
				np->array = p->array;
				// ShallowCopy returns references even when the source stores
				// structs by value. Preserve those identities on subsequent
				// A_REF copies of the returned array.
				if (AIN_VERSION_GTE(ain, 14, 0) && p->array.rank == 1 &&
						p->a_type == AIN_ARRAY_STRUCT)
					np->array.struct_refs = true;
				for (int i = 0; i < p->nr_vars; i++) {
					np->values[i] = p->values[i];
					enum ain_data_type item_type = variable_type(p, i, NULL, NULL);
					if ((item_type == AIN_STRUCT || item_type == AIN_STRING) && p->values[i].i > 0)
						heap_ref(p->values[i].i);
				}
				heap_set_page(rslot, np);
			} else {
				heap_set_page(rslot, alloc_page(ARRAY_PAGE, AIN_ARRAY_INT, 0));
			}
			stack_push(rslot);
			return;
		}
		if (!strcmp(f->name, "Copy") && f->nr_arguments >= 2 && f->nr_arguments <= 5) {
			int length = -1, src_idx = 0, dst_idx = 0, src_slot = -1, dst_slot = -1;
			if (f->nr_arguments == 5) {
				length = stack_pop().i;
				src_idx = stack_pop().i;
				src_slot = stack_pop().i;
				dst_idx = stack_pop().i;
				dst_slot = stack_pop().i;
			} else if (f->nr_arguments == 4) {
				length = stack_pop().i;
				src_idx = stack_pop().i;
				src_slot = stack_pop().i;
				dst_slot = stack_pop().i;
			} else if (f->nr_arguments == 3) {
				src_slot = stack_pop().i;
				dst_idx = stack_pop().i;
				dst_slot = stack_pop().i;
			} else {
				src_slot = stack_pop().i;
				dst_slot = stack_pop().i;
			}
			struct page *dst = safe_get_array(dst_slot);
			struct page *src = safe_get_array(src_slot);
			int copied = 0;
			if (dst && src && dst_idx >= 0 && src_idx >= 0) {
				int es = (dst->array.elem_slots > 1) ? dst->array.elem_slots : 1;
				int src_len = src->nr_vars / es;
				int dst_len = dst->nr_vars / es;
				if (length < 0) length = src_len - src_idx;
				if (src_idx + length > src_len) length = src_len - src_idx;
				if (dst_idx + length > dst_len) length = dst_len - dst_idx;
				for (int i = 0; i < length; i++) {
					int di = (dst_idx + i) * es;
					int si = (src_idx + i) * es;
					union vm_value value = src->values[si];
					enum ain_data_type element = variable_type(dst, di, NULL, NULL);
					if (element == AIN_STRUCT || element == AIN_STRING) {
						// Realloc initializes destination elements, even in the
						// per-frame callback snapshot. Replacing them must release
						// those owners, not just retain the incoming value.
						if (value.i > 0)
							heap_ref(value.i);
						variable_set(dst, di, element, value);
					} else {
						if (es == 2 && value.i > 0)
							heap_ref(value.i);
						dst->values[di] = value;
					}
					if (es == 2) dst->values[di + 1] = src->values[si + 1];
					copied++;
				}
			}
			stack_push(copied);
			return;
		}
		if (!strcmp(f->name, "Reverse") && f->nr_arguments == 1) {
			int slot = stack_pop().i;
			struct page *p = safe_get_array(slot);
			if (p && p->nr_vars > 1) {
				int es = (p->array.elem_slots > 1) ? p->array.elem_slots : 1;
				int n = p->nr_vars / es;
				for (int i = 0; i < n / 2; i++) {
					int j = n - 1 - i;
					for (int k = 0; k < es; k++) {
						union vm_value tmp = p->values[i * es + k];
						p->values[i * es + k] = p->values[j * es + k];
						p->values[j * es + k] = tmp;
					}
				}
			}
			return;
		}
		if (!strcmp(f->name, "PopBack") && f->nr_arguments == 1) {
			int slot = stack_pop().i;
			if (slot > 0) {
				struct page *old = heap_get_page(slot);
				if (old && old->type == ARRAY_PAGE && old->nr_vars > 0)
					heap_set_page(slot, array_popback(old));
			}
			return;
		}
		if (!strcmp(f->name, "Fill") && f->nr_arguments == 2 && (type_arg & 0xffff) == 1) {
			union vm_value value = stack_pop();
			struct page *p = safe_get_array(stack_pop().i);
			stack_push(array_fill(p, 0, p ? p->nr_vars : 0, value));
			return;
		}
		if (!strcmp(f->name, "Fill") && f->nr_arguments == 4) {
			union vm_value val = stack_pop();
			int count = stack_pop().i;
			int pos = stack_pop().i;
			int slot = stack_pop().i;
			int filled = 0;
			if (slot > 0) {
				struct page *p = heap_get_page(slot);
				if (p && p->type == ARRAY_PAGE && pos >= 0 && count > 0) {
					for (int i = 0; i < count && pos + i < p->nr_vars; i++) {
						p->values[pos + i] = val;
						filled++;
					}
				}
			}
			if (f->return_type.data != AIN_VOID)
				stack_push(filled);
			return;
		}
		if (!strcmp(f->name, "Where") && f->nr_arguments == 2) {
			int pred_fno = stack_pop().i;
			int pred_obj = stack_pop().i;
			int slot = stack_pop().i;
			struct page *p = slot > 0 ? heap_get_page(slot) : NULL;
			enum ain_data_type dt = (p && p->type == ARRAY_PAGE) ? p->a_type : AIN_ARRAY_INT;
			int st = (p && p->type == ARRAY_PAGE) ? p->array.struct_type : -1;
			int es = (p && p->type == ARRAY_PAGE && p->array.elem_slots > 1) ? p->array.elem_slots : (((type_arg & 0xFFFF) == 3) ? 2 : 1);
			int count = 0;
			union vm_value *tmp = (p && p->type == ARRAY_PAGE && p->nr_vars > 0) ? xmalloc(p->nr_vars * sizeof(union vm_value)) : NULL;
			if (tmp && pred_fno > 0 && pred_fno < ain->nr_functions) {
				for (int i = 0; i + es <= p->nr_vars; i += es) {
					if ((dt == AIN_ARRAY_STRUCT || dt == AIN_ARRAY_STRING || es == 2) && p->values[i].i > 0 && callback_argument_needs_retain(pred_fno, 0))
						heap_ref(p->values[i].i);
					stack_push(p->values[i]);
					if (es == 2)
						stack_push(p->values[i + 1]);
					vm_call(pred_fno, pred_obj);
					if (stack_pop().i) {
						if ((dt == AIN_ARRAY_STRUCT || dt == AIN_ARRAY_STRING || es == 2) && p->values[i].i > 0)
							heap_ref(p->values[i].i);
						tmp[count++] = p->values[i];
						if (es == 2)
							tmp[count++] = p->values[i + 1];
					}
				}
			}
			struct page *res = alloc_page(ARRAY_PAGE, dt, count);
			if (p)
				res->array = p->array;
			res->array.struct_type = st;
			res->array.rank = 1;
			res->array.elem_slots = es;
			if (count > 0) memcpy(res->values, tmp, count * sizeof(union vm_value));
			free(tmp);
			int rslot = heap_alloc_slot(VM_PAGE);
			heap_set_page(rslot, res);
			stack_push(rslot);
			return;
		}
		if (!strcmp(f->name, "EraseAll") && f->nr_arguments == 2) {
			int pred_fno = stack_pop().i;
			int pred_obj = stack_pop().i;
			int slot = stack_pop().i;
			int erased = 0;
			struct page *p = slot > 0 ? heap_get_page(slot) : NULL;
			if (p && p->type == ARRAY_PAGE && p->nr_vars > 0 && pred_fno > 0 && pred_fno < ain->nr_functions) {
				enum ain_data_type dt = p->a_type;
				int st = p->array.struct_type;
				int es = (p->array.elem_slots > 1) ? p->array.elem_slots : (((type_arg & 0xFFFF) == 3) ? 2 : 1);
				union vm_value *tmp = xmalloc(p->nr_vars * sizeof(union vm_value));
				int kept_cnt = 0;
				for (int i = 0; i + es <= p->nr_vars; i += es) {
					if ((dt == AIN_ARRAY_STRUCT || dt == AIN_ARRAY_STRING || es == 2) && p->values[i].i > 0 && callback_argument_needs_retain(pred_fno, 0))
						heap_ref(p->values[i].i);
					stack_push(p->values[i]);
					if (es == 2)
						stack_push(p->values[i + 1]);
					vm_call(pred_fno, pred_obj);
					if (stack_pop().i) {
						erased++;
						variable_fini(p->values[i], variable_type(p, i, NULL, NULL), true);
					} else {
						tmp[kept_cnt++] = p->values[i];
						if (es == 2)
							tmp[kept_cnt++] = p->values[i + 1];
					}
				}
				struct page *kept = alloc_page(ARRAY_PAGE, dt, kept_cnt);
				kept->array = p->array;
				kept->array.struct_type = st;
				kept->array.rank = 1;
				kept->array.elem_slots = es;
				if (kept_cnt > 0) memcpy(kept->values, tmp, kept_cnt * sizeof(union vm_value));
				free(tmp);
				free_page(p);
				heap_set_page(slot, kept);
			}
			stack_push(erased > 0 ? 1 : 0);
			return;
		}
		if (!strcmp(f->name, "Insert") && f->nr_arguments == 3) {
			int es = ((type_arg & 0xFFFF) == 3) ? 2 : 1;
			union vm_value val1 = {0}, val0;
			if (es == 2) val1 = stack_pop();
			val0 = stack_pop();
			int idx = stack_pop().i;
			int slot = stack_pop().i;
			if (slot > 0) {
				struct page *old = heap_get_page(slot);
				if (old && old->type != ARRAY_PAGE) old = NULL;
				enum ain_data_type dt = old ? old->a_type : AIN_ARRAY_INT;
				int st = old ? old->array.struct_type : -1;
				int ta_kind = (type_arg & 0xFFFF);
				if ((dt == AIN_ARRAY_STRUCT || dt == AIN_ARRAY_STRING || ta_kind == 2 || es == 2) &&
				    val0.i > 0 && heap_index_valid(val0.i))
					heap_ref(val0.i);
				int pos = idx * es;
				struct page *np;
				if (!old || pos >= old->nr_vars) {
					np = array_pushback(old, val0, dt, st);
					if (es == 2) {
						np = array_pushback(np, val1, dt, st);
						if (np) np->array.elem_slots = 2;
					}
				} else {
					np = array_insert(old, pos, val0, dt, st);
					if (es == 2) {
						np = array_insert(np, pos + 1, val1, dt, st);
						if (np) np->array.elem_slots = 2;
					}
				}
				heap_set_page(slot, np);
			}
			return;
		}
		if (!strcmp(f->name, "Erase") && f->nr_arguments == 3) {
			int len = stack_pop().i;
			int idx = stack_pop().i;
			int slot = stack_pop().i;
			int ok = 0;
			if (slot > 0 && len > 0) {
				struct page *p = heap_get_page(slot);
				if (p && p->type == ARRAY_PAGE && idx >= 0) {
					for (int k = 0; k < len && p && idx < p->nr_vars / max(1, p->array.elem_slots); k++) {
						bool eok = false;
						p = array_erase(p, idx, &eok);
						if (eok) ok = 1;
					}
					heap_set_page(slot, p);
				}
			}
			stack_push(ok);
			return;
		}
		if (!strcmp(f->name, "LowerBound") && f->nr_arguments == 2) {
			if (f->arguments[1].type.data == 95) {
				int pred_fno = stack_pop().i;
				int pred_obj = stack_pop().i;
				int slot = stack_pop().i;
				struct page *p = safe_get_array(slot);
				int res = p ? p->nr_vars : 0;
				if (p && pred_fno > 0 && pred_fno < ain->nr_functions) {
					int lo = 0, hi = p->nr_vars;
					while (lo < hi) {
						int mid = lo + (hi - lo) / 2;
						if ((p->a_type == AIN_ARRAY_STRING || p->a_type == AIN_ARRAY_STRUCT) && p->values[mid].i > 0 && callback_argument_needs_retain(pred_fno, 0))
							heap_ref(p->values[mid].i);
						stack_push(p->values[mid]);
						vm_call(pred_fno, pred_obj);
						if (stack_pop().i < 0) lo = mid + 1;
						else hi = mid;
					}
					res = lo;
				}
				stack_push(res);
				return;
			} else {
				union vm_value key = stack_pop();
				int slot = stack_pop().i;
				struct page *p = safe_get_array(slot);
				int res = p ? p->nr_vars : 0;
				if (p) {
					int lo = 0, hi = p->nr_vars;
					if (p->a_type == AIN_ARRAY_STRING) {
						struct string *ks = key.i >= 0 ? heap_get_string(key.i) : &EMPTY_STRING;
						while (lo < hi) {
							int mid = lo + (hi - lo) / 2;
							struct string *es = p->values[mid].i >= 0 ? heap_get_string(p->values[mid].i) : &EMPTY_STRING;
							if (strcmp(es->text, ks->text) < 0) lo = mid + 1;
							else hi = mid;
						}
						if (key.i >= 0) heap_unref(key.i);
					} else {
						while (lo < hi) {
							int mid = lo + (hi - lo) / 2;
							if (p->values[mid].i < key.i) lo = mid + 1;
							else hi = mid;
						}
					}
					res = lo;
				}
				stack_push(res);
				return;
			}
		}
		if (!strcmp(f->name, "BinarySearch") && f->nr_arguments == 2) {
			if (f->arguments[1].type.data == 95) {
				int pred_fno = stack_pop().i;
				int pred_obj = stack_pop().i;
				int slot = stack_pop().i;
				struct page *p = safe_get_array(slot);
				int res = -1;
				if (p && pred_fno > 0 && pred_fno < ain->nr_functions) {
					int lo = 0, hi = p->nr_vars - 1;
					while (lo <= hi) {
						int mid = lo + (hi - lo) / 2;
						if ((p->a_type == AIN_ARRAY_STRING || p->a_type == AIN_ARRAY_STRUCT) && p->values[mid].i > 0 && callback_argument_needs_retain(pred_fno, 0))
							heap_ref(p->values[mid].i);
						stack_push(p->values[mid]);
						vm_call(pred_fno, pred_obj);
						int cmp = stack_pop().i;
						if (cmp == 0) { res = mid; break; }
						else if (cmp < 0) lo = mid + 1;
						else hi = mid - 1;
					}
					if (res == -1) {
						for (int i = 0; i < p->nr_vars; i++) {
							if ((p->a_type == AIN_ARRAY_STRING || p->a_type == AIN_ARRAY_STRUCT) && p->values[i].i > 0 && callback_argument_needs_retain(pred_fno, 0))
								heap_ref(p->values[i].i);
							stack_push(p->values[i]);
							vm_call(pred_fno, pred_obj);
							if (stack_pop().i == 0) { res = i; break; }
						}
					}
				}
				stack_push(res);
				return;
			} else {
				union vm_value key = stack_pop();
				int slot = stack_pop().i;
				struct page *p = safe_get_array(slot);
				int res = -1;
				if (p) {
					int lo = 0, hi = p->nr_vars - 1;
					if (p->a_type == AIN_ARRAY_STRING) {
						struct string *ks = key.i >= 0 ? heap_get_string(key.i) : &EMPTY_STRING;
						while (lo <= hi) {
							int mid = lo + (hi - lo) / 2;
							struct string *es = p->values[mid].i >= 0 ? heap_get_string(p->values[mid].i) : &EMPTY_STRING;
							int cmp = strcmp(es->text, ks->text);
							if (cmp == 0) { res = mid; break; }
							else if (cmp < 0) lo = mid + 1;
							else hi = mid - 1;
						}
						if (key.i >= 0) heap_unref(key.i);
					} else {
						while (lo <= hi) {
							int mid = lo + (hi - lo) / 2;
							if (p->values[mid].i == key.i) { res = mid; break; }
							else if (p->values[mid].i < key.i) lo = mid + 1;
							else hi = mid - 1;
						}
					}
				}
				stack_push(res);
				return;
			}
		}
		if (!strcmp(f->name, "Sort") && f->nr_arguments == 2) {
			int compare = stack_pop().i;
			int receiver = stack_pop().i;
			int slot = stack_pop().i;
			struct page *p = safe_get_array(slot);
			if (p && compare > 0 && compare < ain->nr_functions) {
				int stride = max(p->array.elem_slots, 1);
				int count = p->nr_vars / stride;
				struct ain_function *fn = &ain->functions[compare];
				if (fn->nr_args != 2 * stride)
					VM_ERROR("Array.Sort comparator has the wrong number of argument slots");
				bool managed = p->a_type == AIN_ARRAY_STRING || p->a_type == AIN_ARRAY_STRUCT ||
					(type_arg & 0xFFFF) == 2 || (type_arg & 0xFFFF) == 3;
				union vm_value *values = p->values;
				union vm_value *element = xmalloc(stride * sizeof(*element));
				// The AIN comparator returns true when its left element sorts first.
				for (int i = 1; i < count; i++) {
					memcpy(element, values + i * stride, stride * sizeof(*element));
					int j = i;
					for (; j > 0; j--) {
						union vm_value *prev = values + (j - 1) * stride;
						if (managed && fn->vars[0].type.data == AIN_STRING)
							heap_ref(element[0].i);
						if (managed && fn->vars[stride].type.data == AIN_STRING)
							heap_ref(prev[0].i);
						for (int k = 0; k < stride; k++)
							stack_push(element[k]);
						for (int k = 0; k < stride; k++)
							stack_push(prev[k]);
						vm_call(compare, receiver);
						if (!stack_pop().i)
							break;
						memcpy(values + j * stride, prev, stride * sizeof(*element));
					}
					memcpy(values + j * stride, element, stride * sizeof(*element));
				}
				free(element);
			}
			heap_ref(slot);
			stack_push(slot);
			return;
		}
		if (!strcmp(f->name, "Sort") && f->nr_arguments == 1) {
			int slot = stack_pop().i;
			struct page *p = safe_get_array(slot);
			if (p && p->array.elem_slots <= 1)
				array_sort(p, 0);
			heap_ref(slot);
			stack_push(slot);
			return;
		}
		if (!strcmp(f->name, "QuickSort") && (f->nr_arguments == 1 || f->nr_arguments == 2)) {
			int pred_fno = -1, pred_obj = -1;
			if (f->nr_arguments == 2) {
				pred_fno = stack_pop().i;
				pred_obj = stack_pop().i;
			}
			int slot = stack_pop().i;
			struct page *p = slot > 0 ? heap_get_page(slot) : NULL;
			if (p && p->type == ARRAY_PAGE && p->nr_vars > 1) {
				if (pred_fno < 0) {
					qsort(p->values, p->nr_vars, sizeof(union vm_value),
						p->a_type == AIN_ARRAY_STRING ? qsort_cmp_str : qsort_cmp_int);
				}
				(void)pred_obj;
			}
			if (f->return_type.data != AIN_VOID) {
				if (slot > 0) heap_ref(slot);
				stack_push(slot);
			}
			return;
		}
		if ((!strcmp(f->name, "Unique") || !strcmp(f->name, "UniqueSorted")) && f->nr_arguments == 1) {
			int slot = stack_pop().i;
			struct page *p = slot > 0 ? heap_get_page(slot) : NULL;
			if (p && p->type == ARRAY_PAGE && p->nr_vars > 1) {
				int w = 1;
				for (int i = 1; i < p->nr_vars; i++) {
					bool dup = false;
					if (p->a_type == AIN_ARRAY_STRING) {
						struct string *a = p->values[w - 1].i >= 0 ? heap_get_string(p->values[w - 1].i) : &EMPTY_STRING;
						struct string *b = p->values[i].i >= 0 ? heap_get_string(p->values[i].i) : &EMPTY_STRING;
						dup = (strcmp(a->text, b->text) == 0);
					} else {
						dup = (p->values[w - 1].i == p->values[i].i);
					}
					if (!dup) p->values[w++] = p->values[i];
				}
				p->nr_vars = w;
			}
			return;
		}
	}

	// AIN v14 built-in HashMap HLL
	if (AIN_VERSION_GTE(ain, 11, 0) && !strcmp(lib->name, "HashMap")) {
		if ((!strcmp(f->name, "Save") || !strcmp(f->name, "Load")) && f->nr_arguments == 1) {
			int slot = stack_pop().i;
			stack_push(!strcmp(f->name, "Save") ? hm_save(slot) : hm_load(slot));
			return;
		}
		if (!strcmp(f->name, "Create")) {
			stack_push(hm_create());
			return;
		}
		if (!strcmp(f->name, "Release") && f->nr_arguments == 1) {
			int id = stack_pop().i;
			struct hm_table *t = hm_get(id);
			if (t) { hm_clear(t); t->used = false; }
			return;
		}
		if (!strcmp(f->name, "Free") && f->nr_arguments == 1) {
			int id = stack_pop().i;
			hm_clear(hm_get(id));
			return;
		}
		if (!strcmp(f->name, "Add") && f->nr_arguments == 3) {
			int32_t val = stack_pop().i;
			int kslot = stack_pop().i;
			int id = stack_pop().i;
			struct hm_table *t = hm_get(id);
			struct string *ks = kslot >= 0 ? heap_get_string(kslot) : NULL;
			int ok = 0;
			if (t && ks) {
				bool exists = false;
				for (int i = 0; i < t->count; i++) {
					if (!strcmp(t->entries[i].key, ks->text)) {
						t->entries[i].value = val;
						exists = true;
						break;
					}
				}
				if (!exists) {
					if (t->count >= t->cap) {
						t->cap = t->cap ? t->cap * 2 : 16;
						t->entries = xrealloc(t->entries, sizeof(struct hm_entry) * t->cap);
					}
					t->entries[t->count].key = strdup(ks->text);
					t->entries[t->count].value = val;
					t->count++;
				}
				ok = 1;
			}
			if (kslot >= 0) heap_unref(kslot);
			stack_push(ok);
			return;
		}
		if (!strcmp(f->name, "Erase") && f->nr_arguments == 2) {
			int kslot = stack_pop().i;
			int id = stack_pop().i;
			struct hm_table *t = hm_get(id);
			struct string *ks = kslot >= 0 ? heap_get_string(kslot) : NULL;
			if (t && ks) {
				for (int i = 0; i < t->count; i++) {
					if (!strcmp(t->entries[i].key, ks->text)) {
						free(t->entries[i].key);
						t->entries[i] = t->entries[t->count - 1];
						t->count--;
						break;
					}
				}
			}
			if (kslot >= 0) heap_unref(kslot);
			return;
		}
		if (!strcmp(f->name, "Numof") && f->nr_arguments == 1) {
			struct hm_table *t = hm_get(stack_pop().i);
			stack_push(t ? t->count : 0);
			return;
		}
		if (!strcmp(f->name, "Empty") && f->nr_arguments == 1) {
			struct hm_table *t = hm_get(stack_pop().i);
			stack_push((!t || t->count == 0) ? 1 : 0);
			return;
		}
		if (!strcmp(f->name, "Any") && f->nr_arguments == 1) {
			struct hm_table *t = hm_get(stack_pop().i);
			stack_push((t && t->count > 0) ? 1 : 0);
			return;
		}
		if (!strcmp(f->name, "Any") && f->nr_arguments == 2) {
			int kslot = stack_pop().i;
			int id = stack_pop().i;
			struct hm_table *t = hm_get(id);
			struct string *ks = kslot >= 0 ? heap_get_string(kslot) : NULL;
			int found = 0;
			if (t && ks) {
				for (int i = 0; i < t->count; i++) {
					if (!strcmp(t->entries[i].key, ks->text)) { found = 1; break; }
				}
			}
			if (kslot >= 0) heap_unref(kslot);
			stack_push(found);
			return;
		}
		if (!strcmp(f->name, "At") && f->nr_arguments == 3) {
			int varno = stack_pop().i;
			int pageno = stack_pop().i;
			int kslot = stack_pop().i;
			int id = stack_pop().i;
			struct hm_table *t = hm_get(id);
			struct string *ks = kslot >= 0 ? heap_get_string(kslot) : NULL;
			int found = 0;
			if (t && ks) {
				for (int i = 0; i < t->count; i++) {
					if (!strcmp(t->entries[i].key, ks->text)) {
						if (heap_index_valid(pageno) && heap[pageno].page && varno >= 0 && varno < heap[pageno].page->nr_vars)
							heap[pageno].page->values[varno].i = t->entries[i].value;
						found = 1;
						break;
					}
				}
			}
			if (kslot >= 0) heap_unref(kslot);
			stack_push(found);
			return;
		}
	}

	// AIN v14 built-in Int / Float / String HLLs
	if (AIN_VERSION_GTE(ain, 11, 0) && !strcmp(lib->name, "Int")) {
		if ((!strcmp(f->name, "ToString") || !strcmp(f->name, "ToWideString")) && f->nr_arguments == 2) {
			int pad = stack_pop().i;
			int varno = stack_pop().i;
			int pageno = stack_pop().i;
			int32_t v = (heap_index_valid(pageno) && heap[pageno].page && varno >= 0 && varno < heap[pageno].page->nr_vars)
				? heap[pageno].page->values[varno].i : 0;
			char buf[64];
			if (pad > 0 && pad < 32) snprintf(buf, sizeof(buf), "%0*d", pad, v);
			else snprintf(buf, sizeof(buf), "%d", v);
			int sslot = heap_alloc_slot(VM_STRING);
			heap[sslot].s = make_string(buf, strlen(buf));
			stack_push(sslot);
			return;
		}
		if ((!strcmp(f->name, "ToHexString") || !strcmp(f->name, "ToLowerHexString")) && f->nr_arguments == 2) {
			int pad = stack_pop().i;
			int varno = stack_pop().i;
			int pageno = stack_pop().i;
			uint32_t v = (heap_index_valid(pageno) && heap[pageno].page && varno >= 0 && varno < heap[pageno].page->nr_vars)
				? (uint32_t)heap[pageno].page->values[varno].i : 0;
			char buf[64];
			const char *fmt = !strcmp(f->name, "ToHexString") ? "%0*X" : "%0*x";
			snprintf(buf, sizeof(buf), fmt, pad > 0 ? pad : 1, v);
			int sslot = heap_alloc_slot(VM_STRING);
			heap[sslot].s = make_string(buf, strlen(buf));
			stack_push(sslot);
			return;
		}
	}

	if (AIN_VERSION_GTE(ain, 11, 0) && !strcmp(lib->name, "Float")) {
		if ((!strcmp(f->name, "ToString") || !strcmp(f->name, "ToWideString")) && f->nr_arguments == 3) {
			int pad = stack_pop().i;
			int dec = stack_pop().i;
			int varno = stack_pop().i;
			int pageno = stack_pop().i;
			float v = (heap_index_valid(pageno) && heap[pageno].page && varno >= 0 && varno < heap[pageno].page->nr_vars)
				? heap[pageno].page->values[varno].f : 0.0f;
			char buf[64];
			if (dec >= 0 && dec < 16) snprintf(buf, sizeof(buf), "%.*f", dec, v);
			else snprintf(buf, sizeof(buf), "%g", v);
			(void)pad;
			int sslot = heap_alloc_slot(VM_STRING);
			heap[sslot].s = make_string(buf, strlen(buf));
			stack_push(sslot);
			return;
		}
	}

	if (AIN_VERSION_GTE(ain, 11, 0) && !strcmp(lib->name, "String")) {
		if (!strcmp(f->name, "ReplaceRegex") && f->nr_arguments == 3) {
			int replace_slot = stack_pop().i;
			int regex_slot = stack_pop().i;
			int self = stack_pop().i;
			struct string *result = string_regex_replace(heap_get_string(self),
					heap_get_string(regex_slot), heap_get_string(replace_slot));
			heap_unref(regex_slot); heap_unref(replace_slot);
			stack_push(heap_alloc_string(result));
			return;
		}
		if (!strcmp(f->name, "ToLower") && f->nr_arguments == 1) {
			struct string *source = heap_get_string(stack_pop().i);
			struct string *result = make_string(source->text, source->size);
			for (char *p = result->text, *end = p + result->size; p < end;) {
				size_t width = split_character_size(p, end);
				if (width == 1 && *p >= 'A' && *p <= 'Z')
					*p += 'a' - 'A';
				p += width;
			}
			stack_push(heap_alloc_string(result));
			return;
		}
		if (!strcmp(f->name, "LengthByte") && f->nr_arguments == 1) {
			int sslot = stack_pop().i;
			struct string *s = sslot >= 0 ? heap_get_string(sslot) : NULL;
			stack_push(s ? (int32_t)s->size : 0);
			return;
		}
		if (!strcmp(f->name, "Length") && f->nr_arguments == 1) {
			int sslot = stack_pop().i;
			struct string *s = sslot >= 0 ? heap_get_string(sslot) : NULL;
			stack_push(s ? sjis_count_char(s->text) : 0);
			return;
		}
		if (!strcmp(f->name, "Empty") && f->nr_arguments == 1) {
			int sslot = stack_pop().i;
			struct string *s = sslot >= 0 ? heap_get_string(sslot) : NULL;
			stack_push((!s || s->size == 0) ? 1 : 0);
			return;
		}
		if (!strcmp(f->name, "ToInt") && f->nr_arguments == 1) {
			int sslot = stack_pop().i;
			struct string *s = sslot >= 0 ? heap_get_string(sslot) : NULL;
			// Event names contain full-width numeric suffixes.
			stack_push(s ? string_to_integer(s) : 0);
			return;
		}
		if (!strcmp(f->name, "ToFloat") && f->nr_arguments == 1) {
			int sslot = stack_pop().i;
			struct string *s = sslot >= 0 ? heap_get_string(sslot) : NULL;
			union vm_value r; r.f = s ? (float)atof(s->text) : 0.0f;
			stack_push(r);
			return;
		}
		if (!strcmp(f->name, "Find") && f->nr_arguments == 2) {
			int kslot = stack_pop().i;
			int sslot = stack_pop().i;
			struct string *k = kslot >= 0 ? heap_get_string(kslot) : NULL;
			struct string *s = sslot >= 0 ? heap_get_string(sslot) : NULL;
			int idx = -1;
			if (s && k) {
				char *p = strstr(s->text, k->text);
				if (p) idx = (int)(p - s->text);
			}
			if (kslot >= 0) heap_unref(kslot);
			stack_push(idx);
			return;
		}
		if (!strcmp(f->name, "FindLast") && f->nr_arguments == 2) {
			int kslot = stack_pop().i;
			int sslot = stack_pop().i;
			struct string *k = string_index_valid(kslot) ? heap_get_string(kslot) : NULL;
			struct string *s = string_index_valid(sslot) ? heap_get_string(sslot) : NULL;
			int found = -1;
			if (s && k) {
				int i = 0;
				for (const char *p = s->text, *end = p + s->size; p <= end; i++) {
					if ((size_t)(end - p) >= k->size && !memcmp(p, k->text, k->size))
						found = i;
					if (p == end)
						break;
					p += end - p >= 2 && SJIS_2BYTE(*p) ? 2 : 1;
				}
			}
			heap_unref(kslot);
			stack_push(found);
			return;
		}
		if (!strcmp(f->name, "Contains") && f->nr_arguments == 2) {
			int kslot = stack_pop().i;
			int sslot = stack_pop().i;
			struct string *k = kslot >= 0 ? heap_get_string(kslot) : NULL;
			struct string *s = sslot >= 0 ? heap_get_string(sslot) : NULL;
			int found = (s && k && strstr(s->text, k->text) != NULL) ? 1 : 0;
			if (kslot >= 0) heap_unref(kslot);
			stack_push(found);
			return;
		}
		if (!strcmp(f->name, "Replace") && f->nr_arguments == 3) {
			int replacement_slot = stack_pop().i;
			int key_slot = stack_pop().i;
			int source_slot = stack_pop().i;
			struct string *source = string_index_valid(source_slot) ? heap_get_string(source_slot) : &EMPTY_STRING;
			struct string *key = string_index_valid(key_slot) ? heap_get_string(key_slot) : &EMPTY_STRING;
			struct string *replacement = string_index_valid(replacement_slot) ? heap_get_string(replacement_slot) : &EMPTY_STRING;
			struct string *result = make_string("", 0);
			const char *p = source->text, *start = p, *end = p + source->size;
			while (key->size > 0 && p < end) {
				if ((size_t)(end - p) >= key->size && !memcmp(p, key->text, key->size)) {
					string_append_cstr(&result, start, p - start);
					string_append_cstr(&result, replacement->text, replacement->size);
					start = p += key->size;
				} else {
					p += end - p >= 2 && SJIS_2BYTE(*p) ? 2 : 1;
				}
			}
			string_append_cstr(&result, start, end - start);
			heap_unref(key_slot);
			heap_unref(replacement_slot);
			stack_push(heap_alloc_string(result));
			return;
		}
		if (!strcmp(f->name, "StartsWith") && f->nr_arguments == 2) {
			int kslot = stack_pop().i;
			int sslot = stack_pop().i;
			struct string *k = kslot >= 0 ? heap_get_string(kslot) : NULL;
			struct string *s = sslot >= 0 ? heap_get_string(sslot) : NULL;
			int ok = (s && k && s->size >= k->size && memcmp(s->text, k->text, k->size) == 0) ? 1 : 0;
			if (kslot >= 0) heap_unref(kslot);
			stack_push(ok);
			return;
		}
		if ((!strcmp(f->name, "Search") || !strcmp(f->name, "Match") ||
		     !strcmp(f->name, "SearchAll")) && (f->nr_arguments == 2 || f->nr_arguments == 3)) {
			int rslot = stack_pop().i;
			int out = f->nr_arguments == 3 ? stack_pop().i : -1;
			int sslot = stack_pop().i;
			struct page *out_page = out >= 0 && page_index_valid(out) ? heap_get_page(out) : NULL;
			if (!page_index_valid(out) || (out_page && out_page->type != ARRAY_PAGE))
				out = -1;
			struct string *pattern = rslot >= 0 ? heap_get_string(rslot) : NULL;
			struct string *subject = sslot >= 0 ? heap_get_string(sslot) : NULL;
			bool ok = string_regex(subject, pattern, out, !strcmp(f->name, "Match"),
					!strcmp(f->name, "SearchAll"));
			heap_unref(rslot);
			stack_push(ok);
			return;
		}
		if (!strcmp(f->name, "EndsWith") && f->nr_arguments == 2) {
			int kslot = stack_pop().i;
			int sslot = stack_pop().i;
			struct string *k = kslot >= 0 ? heap_get_string(kslot) : NULL;
			struct string *s = sslot >= 0 ? heap_get_string(sslot) : NULL;
			int ok = (s && k && s->size >= k->size && memcmp(s->text + s->size - k->size, k->text, k->size) == 0) ? 1 : 0;
			if (kslot >= 0) heap_unref(kslot);
			stack_push(ok);
			return;
		}
		if ((!strcmp(f->name, "Trim") || !strcmp(f->name, "TrimStart") || !strcmp(f->name, "TrimEnd")) && (f->nr_arguments == 1 || f->nr_arguments == 2)) {
			int cslot = (f->nr_arguments == 2) ? stack_pop().i : -1;
			int sslot = stack_pop().i;
			struct string *s = sslot >= 0 ? heap_get_string(sslot) : NULL;
			const char *chars = (cslot >= 0 && heap_get_string(cslot)) ? heap_get_string(cslot)->text : " \t\r\n";
			const char *start = s ? s->text : "";
			size_t len = s ? s->size : 0;
			size_t a = 0, b = len;
			if (strcmp(f->name, "TrimEnd") != 0) {
				while (a < b && strchr(chars, start[a])) a++;
			}
			if (strcmp(f->name, "TrimStart") != 0) {
				while (b > a && strchr(chars, start[b - 1])) b--;
			}
			if (cslot >= 0) heap_unref(cslot);
			int rslot = heap_alloc_slot(VM_STRING);
			heap[rslot].s = make_string(start + a, b - a);
			stack_push(rslot);
			return;
		}
		if (!strcmp(f->name, "Split") && f->nr_arguments == 3) {
			int mode = stack_pop().i;
			int sepslot = stack_pop().i;
			int sslot = stack_pop().i;
			struct string *s = sslot >= 0 ? heap_get_string(sslot) : NULL;
			struct string *sep = sepslot >= 0 ? heap_get_string(sepslot) : NULL;
			const char *seps = (sep && sep->size > 0) ? sep->text : ",";
			const char *seps_end = seps + ((sep && sep->size > 0) ? sep->size : 1);
			/* Mode 1 tokenizes operators; mode 2 preserves positional CSV fields. */
			bool keep_separators = mode == 1;
			bool keep_empty = mode != 0 && mode != 1;
			struct page *arr = alloc_page(ARRAY_PAGE, AIN_ARRAY_STRING, 0);
			arr->array.struct_type = -1;
			arr->array.rank = 1;
			if (s) {
				const char *p = s->text;
				const char *end = s->text + s->size;
				const char *tok = p;
				while (p < end) {
					size_t width = split_character_size(p, end);
					bool separator = false;
					for (const char *q = seps; q < seps_end;) {
						size_t sep_width = split_character_size(q, seps_end);
						if (width == sep_width && !memcmp(p, q, width)) {
							separator = true;
							break;
						}
						q += sep_width;
					}
					if (separator) {
						size_t tlen = (size_t)(p - tok);
						if (tlen > 0 || keep_empty)
							arr = split_append(arr, tok, tlen);
						if (keep_separators)
							arr = split_append(arr, p, width);
						tok = p + width;
					}
					p += width;
				}
				if (end > tok || keep_empty)
					arr = split_append(arr, tok, end - tok);
			}
			if (sepslot >= 0) heap_unref(sepslot);
			int aslot = heap_alloc_slot(VM_PAGE);
			heap_set_page(aslot, arr);
			stack_push(aslot);
			return;
		}
		if (!strcmp(f->name, "GetPart") && (f->nr_arguments == 2 || f->nr_arguments == 3)) {
			int len = f->nr_arguments == 3 ? stack_pop().i : INT_MAX;
			int idx = stack_pop().i;
			int sslot = stack_pop().i;
			struct string *s = string_index_valid(sslot) ? heap_get_string(sslot) : &EMPTY_STRING;
			stack_push(heap_alloc_string(string_copy(s, idx, len)));
			return;
		}
		if (!strcmp(f->name, "Erase") && f->nr_arguments == 3) {
			int len = stack_pop().i;
			int idx = stack_pop().i;
			int sslot = stack_pop().i;
			if (sslot >= 0 && heap_index_valid(sslot) && heap[sslot].type == VM_STRING && heap[sslot].s) {
				struct string *s = heap[sslot].s;
				if (idx >= 0 && (size_t)idx < s->size && len > 0) {
					size_t end = (size_t)idx + (size_t)len;
					if (end > s->size) end = s->size;
					size_t new_len = (size_t)idx + (s->size - end);
					char *buf = xmalloc(new_len + 1);
					memcpy(buf, s->text, (size_t)idx);
					memcpy(buf + idx, s->text + end, s->size - end);
					buf[new_len] = '\0';
					struct string *ns = make_string(buf, new_len);
					free(buf);
					free_string(s);
					heap[sslot].s = ns;
				}
			}
			return;
		}
	}

	if (AIN_VERSION_GTE(ain, 11, 0) && !strcmp(lib->name, "TextSurfaceManager")) {
		if (!strcmp(f->name, "GetFontWidth") && f->nr_arguments == 12) {
			stack_pop(); stack_pop(); stack_pop(); // edge RGB
			float edge = stack_pop().f;
			float bold = stack_pop().f;
			stack_pop(); stack_pop(); stack_pop(); // RGB
			int size = stack_pop().i;
			int face = stack_pop().i;
			int w_varno = stack_pop().i;
			int w_pageno = stack_pop().i;
			int tslot = stack_pop().i;
			int width = 0;
			if (string_index_valid(tslot) && size > 0) {
				struct text_style style = {
					.face = face, .size = size, .bold_width = bold,
					.scale_x = 1, .space_scale_x = 1,
				};
				text_style_set_edge_width(&style, edge);
				float measured = ceilf(gfx_size_text(&style, heap_get_string(tslot)->text));
				if (measured > 0)
					width = measured >= INT_MAX ? INT_MAX : (int)measured;
			}
			if (heap_index_valid(w_pageno) && heap[w_pageno].type == VM_PAGE &&
			    heap[w_pageno].page && w_varno >= 0 && w_varno < heap[w_pageno].page->nr_vars)
				heap[w_pageno].page->values[w_varno].i = width;
			if (tslot >= 0) heap_unref(tslot);
			stack_push(1);
			return;
		}
	}

	if (AIN_VERSION_GTE(ain, 11, 0) && !strcmp(lib->name, "Delegate")) {
		if (!strcmp(f->name, "Numof") && f->nr_arguments == 1) {
			int slot = stack_pop().i;
			struct page *p = (heap_index_valid(slot) && heap[slot].type == VM_PAGE) ? heap[slot].page : NULL;
			stack_push(p ? delegate_numof(p) : 0);
			return;
		}
		if (!strcmp(f->name, "Empty") && f->nr_arguments == 1) {
			int slot = stack_pop().i;
			struct page *p = (heap_index_valid(slot) && heap[slot].type == VM_PAGE) ? heap[slot].page : NULL;
			stack_push((!p || delegate_numof(p) == 0) ? 1 : 0);
			return;
		}
		if (!strcmp(f->name, "Clear") && f->nr_arguments == 1) {
			int slot = stack_pop().i;
			if (heap_index_valid(slot) && heap[slot].type == VM_PAGE && heap[slot].page)
				heap_set_page(slot, delegate_clear(heap[slot].page));
			return;
		}
		if (!strcmp(f->name, "IsExist") && f->nr_arguments == 2) {
			int fun = stack_pop().i;
			int obj = stack_pop().i;
			int slot = stack_pop().i;
			struct page *p = (heap_index_valid(slot) && heap[slot].type == VM_PAGE) ? heap[slot].page : NULL;
			stack_push(p ? delegate_contains(p, obj, fun) : 0);
			return;
		}
		if (!strcmp(f->name, "Erase") && f->nr_arguments == 2) {
			int fun = stack_pop().i;
			int obj = stack_pop().i;
			int slot = stack_pop().i;
			if (heap_index_valid(slot) && heap[slot].type == VM_PAGE && heap[slot].page)
				delegate_erase(heap[slot].page, obj, fun);
			return;
		}
		if ((!strcmp(f->name, "Add") || !strcmp(f->name, "Set")) && f->nr_arguments == 2) {
			int fun = stack_pop().i;
			int obj = stack_pop().i;
			int slot = stack_pop().i;
			if (heap_index_valid(slot) && heap[slot].type == VM_PAGE) {
				struct page *p = heap[slot].page;
				if (!strcmp(f->name, "Set") && p)
					p = delegate_clear(p);
				heap_set_page(slot, delegate_append(p, obj, fun));
			}
			return;
		}
	}

	if (AIN_VERSION_GTE(ain, 11, 0) && !strcmp(lib->name, "TextFile")) {
		if (!strcmp(f->name, "ReadAll") && f->nr_arguments == 2) {
			int out_slot = stack_pop().i;
			int fn_slot = stack_pop().i;
			struct string *fn = (fn_slot >= 0 && heap_index_valid(fn_slot) && heap[fn_slot].type == VM_STRING) ? heap[fn_slot].s : NULL;
			int ok = 0;
			if (fn && fn->size > 0) {
				size_t sz = 0;
				uint8_t *buf = file_read(fn->text, &sz);
				if (!buf && config.game_dir) {
					char *p = path_join(config.game_dir, fn->text);
					buf = file_read(p, &sz);
					free(p);
				}
				if (!buf) {
					char *p = savedir_path(fn->text);
					buf = file_read(p, &sz);
					free(p);
				}
				if (buf) {
					if (out_slot >= 0 && heap_index_valid(out_slot) && heap[out_slot].type == VM_STRING) {
						if (heap[out_slot].s) free_string(heap[out_slot].s);
						heap[out_slot].s = make_string((const char *)buf, sz);
					}
					free(buf);
					ok = 1;
				}
			}
			if (fn_slot >= 0) heap_unref(fn_slot);
			stack_push(ok);
			return;
		}
		if (!strcmp(f->name, "WriteAll") && f->nr_arguments == 2) {
			int txt_slot = stack_pop().i;
			int fn_slot = stack_pop().i;
			struct string *fn = (fn_slot >= 0 && heap_index_valid(fn_slot) && heap[fn_slot].type == VM_STRING) ? heap[fn_slot].s : NULL;
			struct string *txt = (txt_slot >= 0 && heap_index_valid(txt_slot) && heap[txt_slot].type == VM_STRING) ? heap[txt_slot].s : NULL;
			int ok = 0;
			if (fn && fn->size > 0 && txt) {
				char *p = savedir_path(fn->text);
				FILE *fp = fopen(p, "wb");
				if (fp) {
					fwrite(txt->text, 1, txt->size, fp);
					fclose(fp);
					ok = 1;
				}
				free(p);
			}
			if (txt_slot >= 0) heap_unref(txt_slot);
			if (fn_slot >= 0) heap_unref(fn_slot);
			stack_push(ok);
			return;
		}
	}

	if (AIN_VERSION_GTE(ain, 11, 0) && !strcmp(lib->name, "Sys43VM")) {
		if (!strcmp(f->name, "GetFunctionNameList") && f->nr_arguments == 1) {
			int slot = stack_pop().i;
			if (slot > 0) {
				struct page *arr = alloc_page(ARRAY_PAGE, AIN_ARRAY_STRING, ain->nr_functions);
				arr->array.struct_type = -1;
				arr->array.rank = 1;
				for (int i = 0; i < ain->nr_functions; i++) {
					int sslot = heap_alloc_slot(VM_STRING);
					const char *nm = ain->functions[i].name ? ain->functions[i].name : "";
					heap[sslot].s = make_string(nm, strlen(nm));
					arr->values[i].i = sslot;
				}
				struct page *old = heap_get_page(slot);
				if (old) { delete_page_vars(old); free_page(old); }
				heap_set_page(slot, arr);
			}
			stack_push(1);
			return;
		}
	}

	if (AIN_VERSION_GTE(ain, 11, 0) && !strcmp(lib->name, "SystemService")) {
		if (!strcmp(f->name, "GetGameVersionByText") && f->nr_arguments == 0) {
			static const char *ver = "sd40006sd00000008f6300004";
			int r = heap_alloc_slot(VM_STRING);
			heap[r].s = make_string(ver, strlen(ver));
			stack_push(r);
			return;
		}
		if (!strcmp(f->name, "GetGameFolderPath") && f->nr_arguments == 0) {
			const char *dir = config.game_dir ? config.game_dir : ".";
			int r = heap_alloc_slot(VM_STRING);
			heap[r].s = make_string(dir, strlen(dir));
			stack_push(r);
			return;
		}
		if (!strcmp(f->name, "GetGameViewScaleRate") && f->nr_arguments == 0) {
			union vm_value v;
			v.f = 1.0f;
			stack_push(v);
			return;
		}
	}

	if (AIN_VERSION_GTE(ain, 11, 0) && !strcmp(lib->name, "Math")) {
		// System 4.3 overloads share names, unlike the older MinF/MaxF
		// exports. Dispatching them by name alone calls the integer ABI for
		// floats, and silently ignores the third argument of ternary forms.
		bool scalar_extrema = f->return_type.data == AIN_INT || f->return_type.data == AIN_FLOAT;
		for (int i = 0; scalar_extrema && i < f->nr_arguments; i++)
			scalar_extrema = f->arguments[i].type.data == f->return_type.data;
		if ((!strcmp(f->name, "Min") || !strcmp(f->name, "Max")) &&
				(f->nr_arguments == 2 || f->nr_arguments == 3) && scalar_extrema) {
			bool minimum = !strcmp(f->name, "Min");
			if (f->return_type.data == AIN_FLOAT) {
				float result = stack_pop().f;
				for (int i = 1; i < f->nr_arguments; i++) {
					float value = stack_pop().f;
					result = minimum ? fminf(value, result) : fmaxf(value, result);
				}
				stack_push((union vm_value){ .f = result });
			} else {
				int32_t result = stack_pop().i;
				for (int i = 1; i < f->nr_arguments; i++) {
					int32_t value = stack_pop().i;
					result = minimum ? min(value, result) : max(value, result);
				}
				stack_push(result);
			}
			return;
		}
		if (!strcmp(f->name, "Floor") && f->nr_arguments == 1) {
			float v = stack_pop().f;
			stack_push((int32_t)floorf(v));
			return;
		}
		if (!strcmp(f->name, "Ceil") && f->nr_arguments == 1) {
			float v = stack_pop().f;
			stack_push((int32_t)ceilf(v));
			return;
		}
		if (!strcmp(f->name, "Round") && f->nr_arguments == 1) {
			float v = stack_pop().f;
			stack_push((int32_t)roundf(v));
			return;
		}
		if (!strcmp(f->name, "Clamp") && f->nr_arguments == 3) {
			if (f->return_type.data == AIN_FLOAT) {
				float hi = stack_pop().f, lo = stack_pop().f, v = stack_pop().f;
				union vm_value r; r.f = v < lo ? lo : (v > hi ? hi : v);
				stack_push(r);
			} else {
				int32_t hi = stack_pop().i, lo = stack_pop().i, v = stack_pop().i;
				stack_push(v < lo ? lo : (v > hi ? hi : v));
			}
			return;
		}
	}

	// AIN v14 built-in Delegate HLL
	if (AIN_VERSION_GTE(ain, 11, 0) && !strcmp(lib->name, "Delegate")) {
		if ((!strcmp(f->name, "Add") || !strcmp(f->name, "Set")) && f->nr_arguments == 2) {
			int fno = stack_pop().i;
			int obj = stack_pop().i;
			int dg_slot = stack_pop().i;
			if (dg_slot > 0) {
				struct page *dg = heap_get_page(dg_slot);
				if (!strcmp(f->name, "Set") && dg) {
					dg = delegate_clear(dg);
				}
				heap_set_page(dg_slot, delegate_append(dg, obj, fno));
			}
			return;
		}
		if (!strcmp(f->name, "Erase") && f->nr_arguments == 2) {
			int fno = stack_pop().i;
			int obj = stack_pop().i;
			int dg_slot = stack_pop().i;
			if (dg_slot > 0) {
				struct page *dg = heap_get_page(dg_slot);
				if (dg) delegate_erase(dg, obj, fno);
			}
			return;
		}
		if (!strcmp(f->name, "Clear") && f->nr_arguments == 1) {
			int dg_slot = stack_pop().i;
			if (dg_slot > 0) {
				struct page *dg = heap_get_page(dg_slot);
				if (dg) heap_set_page(dg_slot, delegate_clear(dg));
			}
			return;
		}
		if (!strcmp(f->name, "Numof") && f->nr_arguments == 1) {
			int dg_slot = stack_pop().i;
			struct page *dg = dg_slot > 0 ? heap_get_page(dg_slot) : NULL;
			stack_push(dg ? delegate_numof(dg) : 0);
			return;
		}
		if (!strcmp(f->name, "Empty") && f->nr_arguments == 1) {
			int dg_slot = stack_pop().i;
			struct page *dg = dg_slot > 0 ? heap_get_page(dg_slot) : NULL;
			stack_push((!dg || delegate_numof(dg) == 0) ? 1 : 0);
			return;
		}
		if (!strcmp(f->name, "IsExist") && f->nr_arguments == 2) {
			int fno = stack_pop().i;
			int obj = stack_pop().i;
			int dg_slot = stack_pop().i;
			struct page *dg = dg_slot > 0 ? heap_get_page(dg_slot) : NULL;
			stack_push((dg && delegate_contains(dg, obj, fno)) ? 1 : 0);
			return;
		}
	}

	if (!libraries[libno] || !libraries[libno][fno].fun) {
#ifdef ALLOW_HLL_STUBS
		static uint8_t stub_seen[64][1024];
		if (libno < 64 && fno < 1024 && !stub_seen[libno][fno]) {
			stub_seen[libno][fno] = 1;
			WARNING("[HLL-STUB] Unimplemented HLL call: %s.%s (args=%d, ret=%d)",
				ain->libraries[libno].name, f->name, f->nr_arguments, f->return_type.data);
		}
		for (int i = f->nr_arguments - 1; i >= 0; i--) {
			enum ain_data_type dt = f->arguments[i].type.data;
			switch (dt) {
			case AIN_REF_INT:
			case AIN_REF_LONG_INT:
			case AIN_REF_BOOL:
			case AIN_REF_FLOAT:
			case AIN_REF_HLL_PARAM:
			case AIN_OPTION:
			case AIN_IFACE:
			case 95: // AIN_METHOD (obj, fno)
				stack_ptr -= 2;
				break;
			case AIN_WRAP: {
				enum ain_data_type inner = f->arguments[i].type.array_type ? f->arguments[i].type.array_type->data : AIN_VOID;
				if (inner == AIN_IFACE || inner == AIN_INT || inner == AIN_FLOAT || inner == AIN_BOOL || inner == AIN_LONG_INT ||
				    inner == AIN_REF_INT || inner == AIN_REF_FLOAT || inner == AIN_REF_BOOL || inner == AIN_REF_LONG_INT)
					stack_ptr -= 2;
				else
					stack_ptr -= 1;
				break;
			}
			case AIN_REF_STRING:
			case AIN_REF_STRUCT:
			case AIN_REF_ARRAY_TYPE:
			case AIN_REF_ARRAY:
			case AIN_REF_FUNC_TYPE:
			case AIN_REF_DELEGATE:
				stack_ptr--;
				break;
			default:
				stack_ptr--;
				variable_fini(stack[stack_ptr], dt, false);
				break;
			}
		}
		switch (f->return_type.data) {
		case AIN_VOID:
			break;
		case AIN_REF_HLL_PARAM:
			stack_push(-1);
			break;
		case AIN_OPTION:
		case AIN_IFACE:
			stack_push(-1);
			stack_push(0);
			break;
		case AIN_WRAP:
			stack_push(-1);
			if (f->return_type.array_type && f->return_type.array_type->data == AIN_IFACE)
				stack_push(0);
			break;
		case AIN_STRING: {
			int slot = heap_alloc_slot(VM_STRING);
			heap[slot].s = string_ref(&EMPTY_STRING);
			stack_push(slot);
			break;
		}
		default:
			stack_push(0);
			break;
		}
		return;
#else
		VM_ERROR("Unimplemented HLL function: %s.%s", ain->libraries[libno].name, f->name);
#endif
	}

	struct hll_function *fun = &libraries[libno][fno];

	void *args[HLL_MAX_ARGS];
	void *ptrs[HLL_MAX_ARGS];
	// Copy reference arguments to the stack to protect against heap
	// reallocation during HLL calls.
	void *heap_ptrs[HLL_MAX_ARGS];
	int heap_slots[HLL_MAX_ARGS];

	for (int i = f->nr_arguments - 1; i >= 0; i--) {
		enum ain_data_type dt = f->arguments[i].type.data;
		if (dt == AIN_WRAP && f->arguments[i].type.array_type) {
			enum ain_data_type inner = f->arguments[i].type.array_type->data;
			switch (inner) {
			case AIN_INT:      dt = AIN_REF_INT; break;
			case AIN_LONG_INT: dt = AIN_REF_LONG_INT; break;
			case AIN_BOOL:     dt = AIN_REF_BOOL; break;
			case AIN_FLOAT:    dt = AIN_REF_FLOAT; break;
			case AIN_STRING:   dt = AIN_REF_STRING; break;
			case AIN_STRUCT:   dt = AIN_REF_STRUCT; break;
			case AIN_ARRAY:    dt = AIN_REF_ARRAY; break;
			default:           dt = inner; break;
			}
		}
		switch (dt) {
		case AIN_REF_INT:
		case AIN_REF_LONG_INT:
		case AIN_REF_BOOL:
		case AIN_REF_FLOAT: {
			// need to create pointer for immediate ref types
			stack_ptr -= 2;
			int pageno = stack[stack_ptr].i;
			int varno  = stack[stack_ptr+1].i;
			ptrs[i] = &heap[pageno].page->values[varno];
			args[i] = &ptrs[i];
			break;
		}
		case AIN_STRING: {
			stack_ptr--;
			int sslot = stack[stack_ptr].i;
			heap_ptrs[i] = (sslot >= 0 && heap_index_valid(sslot) && heap[sslot].type == VM_STRING && heap[sslot].s)
				? heap[sslot].s : &EMPTY_STRING;
			args[i] = &heap_ptrs[i];
			break;
		}
		case AIN_REF_STRING:
			stack_ptr--;
			heap_slots[i] = stack[stack_ptr].i;
			heap_ptrs[i] = heap[stack[stack_ptr].i].s;
			ptrs[i] = &heap_ptrs[i];
			args[i] = &ptrs[i];
			break;
		case AIN_STRUCT:
		case AIN_ARRAY_TYPE:
		case AIN_ARRAY:
			stack_ptr--;
			args[i] = &heap[stack[stack_ptr].i].page;
			break;
		case AIN_REF_STRUCT:
		case AIN_REF_ARRAY_TYPE:
		case AIN_REF_ARRAY:
			stack_ptr--;
			heap_slots[i] = stack[stack_ptr].i;
			heap_ptrs[i] = heap[stack[stack_ptr].i].page;
			ptrs[i] = &heap_ptrs[i];
			args[i] = &ptrs[i];
			break;
		default:
			stack_ptr--;
			args[i] = &stack[stack_ptr];
			break;
		}
	}

	union vm_value r;
#ifdef TRACE_HLL
	trace_hll_call(&ain->libraries[libno], f, fun, &r, args);
#else
	ffi_call(&fun->cif, (void*)fun->fun, &r, args);
#endif


	for (int i = 0, j = 0; i < f->nr_arguments; i++, j++) {
		// XXX: We don't increase the ref count when passing ref arguments to HLL
		//      functions, so we need to avoid decreasing it via variable_fini
		enum ain_data_type dt = f->arguments[i].type.data;
		if (dt == AIN_WRAP && f->arguments[i].type.array_type) {
			enum ain_data_type inner = f->arguments[i].type.array_type->data;
			switch (inner) {
			case AIN_INT:      dt = AIN_REF_INT; break;
			case AIN_LONG_INT: dt = AIN_REF_LONG_INT; break;
			case AIN_BOOL:     dt = AIN_REF_BOOL; break;
			case AIN_FLOAT:    dt = AIN_REF_FLOAT; break;
			case AIN_STRING:   dt = AIN_REF_STRING; break;
			case AIN_STRUCT:   dt = AIN_REF_STRUCT; break;
			case AIN_ARRAY:    dt = AIN_REF_ARRAY; break;
			default:           dt = inner; break;
			}
		}
		switch (dt) {
		case AIN_REF_INT:
		case AIN_REF_LONG_INT:
		case AIN_REF_BOOL:
		case AIN_REF_FLOAT:
			j++;
			break;
		case AIN_REF_STRING:
			heap[heap_slots[i]].s = heap_ptrs[i];
			break;
		case AIN_REF_STRUCT:
		case AIN_REF_ARRAY_TYPE:
		case AIN_REF_ARRAY:
			heap[heap_slots[i]].page = heap_ptrs[i];
			break;
		case AIN_REF_FUNC_TYPE:
			break;
		case AIN_ARRAY_TYPE:
		case AIN_ARRAY:
			// Sys41VM doesn't make a copy when passing an array by value.
			if (ain->version <= 1)
				break;
			// fallthrough
		default:
			variable_fini(stack[stack_ptr+j], dt, false);
			break;
		}
	}

	int slot;
	switch (f->return_type.data) {
	case AIN_VOID:
		break;
	case AIN_STRING:
		slot = heap_alloc_slot(VM_STRING);
		heap[slot].s = r.ref;
		stack_push(slot);
		break;
	case AIN_BOOL:
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wstrict-aliasing"
		stack_push(*(bool*)&r);
#pragma GCC diagnostic pop
		break;
	default:
		stack_push(r);
		break;
	}
}

extern struct static_library lib_ACXLoader;
extern struct static_library lib_ACXLoaderP2;
extern struct static_library lib_ADVSYS;
extern struct static_library lib_AFAFactory;
extern struct static_library lib_AliceLogo;
extern struct static_library lib_AliceLogo2;
extern struct static_library lib_AliceLogo3;
extern struct static_library lib_AliceLogo4;
extern struct static_library lib_AliceLogo5;
extern struct static_library lib_AnteaterADVEngine;
extern struct static_library lib_AnteaterADVLogList;
extern struct static_library lib_Array;
extern struct static_library lib_BanMisc;
extern struct static_library lib_Bitarray;
extern struct static_library lib_CalcTable;
extern struct static_library lib_CGManager;
extern struct static_library lib_ChipmunkSpriteEngine;
extern struct static_library lib_ChrLoader;
extern struct static_library lib_CommonSystemData;
extern struct static_library lib_Confirm;
extern struct static_library lib_Confirm2;
extern struct static_library lib_Confirm3;
extern struct static_library lib_CrayfishLogViewer;
extern struct static_library lib_Cursor;
extern struct static_library lib_DALKDemo;
extern struct static_library lib_DALKEDemo;
extern struct static_library lib_Data;
extern struct static_library lib_DataFile;
extern struct static_library lib_Discord;
extern struct static_library lib_DrawDungeon;
extern struct static_library lib_DrawDungeon2;
extern struct static_library lib_DrawDungeon14;
extern struct static_library lib_DrawEffect;
extern struct static_library lib_DrawField;
extern struct static_library lib_DrawGraph;
extern struct static_library lib_DrawMovie;
extern struct static_library lib_DrawMovie2;
extern struct static_library lib_DrawMovie3;
extern struct static_library lib_DrawNumeral;
extern struct static_library lib_DrawPluginManager;
extern struct static_library lib_DrawRain;
extern struct static_library lib_DrawRipple;
extern struct static_library lib_DrawSimpleText;
extern struct static_library lib_DrawSnow;
extern struct static_library lib_File;
extern struct static_library lib_File2;
extern struct static_library lib_FileOperation;
extern struct static_library lib_FillAngle;
extern struct static_library lib_GoatGUIEngine;
extern struct static_library lib_Gpx2Plus;
extern struct static_library lib_GUIEngine;
extern struct static_library lib_HTTPDownloader;
extern struct static_library lib_IbisInputEngine;
extern struct static_library lib_InputDevice;
extern struct static_library lib_InputString;
extern struct static_library lib_KiwiSoundEngine;
extern struct static_library lib_LoadCG;
extern struct static_library lib_MADLoader;
extern struct static_library lib_MainEXFile;
extern struct static_library lib_MainSurface;
extern struct static_library lib_MamanyoDemo;
extern struct static_library lib_MamanyoSDemo;
extern struct static_library lib_MarmotModelEngine;
extern struct static_library lib_Math;
extern struct static_library lib_MapLoader;
extern struct static_library lib_MenuMsg;
extern struct static_library lib_MonsterInfo;
extern struct static_library lib_MsgLogManager;
extern struct static_library lib_MsgLogViewer;
extern struct static_library lib_MsgSkip;
extern struct static_library lib_MusicSystem;
extern struct static_library lib_NewFont;
extern struct static_library lib_OutputLog;
extern struct static_library lib_P3MapSprite;
extern struct static_library lib_P3SquareSprite;
extern struct static_library lib_PassRegister;
extern struct static_library lib_PastelChime2;
extern struct static_library lib_PartsEngine;
extern struct static_library lib_PixelRestore;
extern struct static_library lib_PlayDemo;
extern struct static_library lib_PlayMovie;
extern struct static_library lib_ReignEngine;
extern struct static_library lib_SACT2;
extern struct static_library lib_SACTDX;
extern struct static_library lib_SealEngine;
extern struct static_library lib_SengokuRanceFont;
extern struct static_library lib_Sound2ex;
extern struct static_library lib_SoundFilePlayer;
extern struct static_library lib_StoatSpriteEngine;
extern struct static_library lib_StretchHelper;
extern struct static_library lib_SystemService;
extern struct static_library lib_SystemServiceEx;
extern struct static_library lib_TapirEngine;
extern struct static_library lib_Timer;
extern struct static_library lib_Toushin3Loader;
extern struct static_library lib_vmAnime;
extern struct static_library lib_vmArray;
extern struct static_library lib_vmCG;
extern struct static_library lib_vmChrLoader;
extern struct static_library lib_vmCursor;
extern struct static_library lib_vmDalkGaiden;
extern struct static_library lib_vmData;
extern struct static_library lib_vmDialog;
extern struct static_library lib_vmDrawGauge;
extern struct static_library lib_vmDrawMsg;
extern struct static_library lib_vmDrawNumber;
extern struct static_library lib_vmFile;
extern struct static_library lib_vmGraph;
extern struct static_library lib_vmGraphQuake;
extern struct static_library lib_vmKey;
extern struct static_library lib_vmMapLoader;
extern struct static_library lib_vmMsgLog;
extern struct static_library lib_vmMsgSkip;
extern struct static_library lib_vmMusic;
extern struct static_library lib_vmSound;
extern struct static_library lib_vmSprite;
extern struct static_library lib_vmString;
extern struct static_library lib_vmSurface;
extern struct static_library lib_vmSystem;
extern struct static_library lib_vmTimer;
extern struct static_library lib_ValueEncryption;
extern struct static_library lib_VSFile;

static struct static_library *static_libraries[] = {
	&lib_ACXLoader,
	&lib_ACXLoaderP2,
	&lib_ADVSYS,
	&lib_AFAFactory,
	&lib_AliceLogo,
	&lib_AliceLogo2,
	&lib_AliceLogo3,
	&lib_AliceLogo4,
	&lib_AliceLogo5,
	&lib_AnteaterADVEngine,
	&lib_AnteaterADVLogList,
	&lib_Array,
	&lib_BanMisc,
	&lib_Bitarray,
	&lib_CalcTable,
	&lib_CGManager,
	&lib_ChipmunkSpriteEngine,
	&lib_ChrLoader,
	&lib_CommonSystemData,
	&lib_Confirm,
	&lib_Confirm2,
	&lib_Confirm3,
	&lib_CrayfishLogViewer,
	&lib_Cursor,
	&lib_DALKDemo,
	&lib_DALKEDemo,
	&lib_Data,
	&lib_DataFile,
	&lib_Discord,
	&lib_DrawDungeon,
	&lib_DrawDungeon2,
	&lib_DrawDungeon14,
	&lib_DrawEffect,
	&lib_DrawField,
	&lib_DrawGraph,
	&lib_DrawMovie,
	&lib_DrawMovie2,
	&lib_DrawMovie3,
	&lib_DrawNumeral,
	&lib_DrawPluginManager,
	&lib_DrawRain,
	&lib_DrawRipple,
	&lib_DrawSimpleText,
	&lib_DrawSnow,
	&lib_File,
	&lib_File2,
	&lib_FileOperation,
	&lib_FillAngle,
	&lib_GoatGUIEngine,
	&lib_Gpx2Plus,
	&lib_GUIEngine,
	&lib_HTTPDownloader,
	&lib_IbisInputEngine,
	&lib_InputDevice,
	&lib_InputString,
	&lib_KiwiSoundEngine,
	&lib_LoadCG,
	&lib_MADLoader,
	&lib_MainEXFile,
	&lib_MainSurface,
	&lib_MamanyoDemo,
	&lib_MamanyoSDemo,
	&lib_MarmotModelEngine,
	&lib_Math,
	&lib_MapLoader,
	&lib_MenuMsg,
	&lib_MonsterInfo,
	&lib_MsgLogManager,
	&lib_MsgLogViewer,
	&lib_MsgSkip,
	&lib_MusicSystem,
	&lib_NewFont,
	&lib_OutputLog,
	&lib_P3MapSprite,
	&lib_P3SquareSprite,
	&lib_PassRegister,
	&lib_PastelChime2,
	&lib_PartsEngine,
	&lib_PixelRestore,
	&lib_PlayDemo,
	&lib_PlayMovie,
	&lib_ReignEngine,
	&lib_SACT2,
	&lib_SACTDX,
	&lib_SealEngine,
	&lib_SengokuRanceFont,
	&lib_Sound2ex,
	&lib_SoundFilePlayer,
	&lib_StoatSpriteEngine,
	&lib_StretchHelper,
	&lib_SystemService,
	&lib_SystemServiceEx,
	&lib_TapirEngine,
	&lib_Timer,
	&lib_Toushin3Loader,
	&lib_vmAnime,
	&lib_vmArray,
	&lib_vmCG,
	&lib_vmChrLoader,
	&lib_vmCursor,
	&lib_vmDalkGaiden,
	&lib_vmData,
	&lib_vmDialog,
	&lib_vmDrawGauge,
	&lib_vmDrawMsg,
	&lib_vmDrawNumber,
	&lib_vmFile,
	&lib_vmGraph,
	&lib_vmGraphQuake,
	&lib_vmKey,
	&lib_vmMapLoader,
	&lib_vmMsgLog,
	&lib_vmMsgSkip,
	&lib_vmMusic,
	&lib_vmSound,
	&lib_vmSprite,
	&lib_vmString,
	&lib_vmSurface,
	&lib_vmSystem,
	&lib_vmTimer,
	&lib_ValueEncryption,
	&lib_VSFile,
	NULL
};

static ffi_type *ain_to_ffi_type(enum ain_data_type type)
{
	switch (type) {
	case AIN_VOID:
		return &ffi_type_void;
	case AIN_INT:
	case AIN_BOOL:
		return &ffi_type_sint32;
	case AIN_LONG_INT:
		return &ffi_type_sint64;
	case AIN_FLOAT:
		return &ffi_type_float;
	case AIN_STRING:
	case AIN_STRUCT:
	case AIN_FUNC_TYPE:
	case AIN_DELEGATE:
	case AIN_ARRAY_TYPE:
	case AIN_REF_TYPE:
	case AIN_IMAIN_SYSTEM: // ???
		return &ffi_type_pointer;
	case AIN_WRAP:
	case AIN_ARRAY:
		return &ffi_type_pointer;
	default:
#ifdef ALLOW_HLL_STUBS
		WARNING("[HLL-STUB] Unhandled type in HLL function (%d), treating as pointer", type);
		return &ffi_type_pointer;
#else
		ERROR("Unhandled type in HLL function: %s", ain_strtype(ain, type, -1));
#endif
	}
}

static void link_static_library_function(struct hll_function *dst, struct ain_hll_function *src, void *funcptr)
{
	dst->fun = funcptr;
	dst->nr_args = src->nr_arguments;
	dst->args = xcalloc(dst->nr_args, sizeof(ffi_type*));

	for (unsigned int i = 0; i < dst->nr_args; i++) {
		dst->args[i] = ain_to_ffi_type(src->arguments[i].type.data);
	}
	dst->return_type = ain_to_ffi_type(src->return_type.data);

	if (ffi_prep_cif(&dst->cif, FFI_DEFAULT_ABI, dst->nr_args, dst->return_type, dst->args) != FFI_OK)
		ERROR("Failed to link HLL function");
}

/*
 * "Link" a library that has been compiled into the xsystem4 executable.
 */
static struct hll_function *link_static_library(struct ain_library *ainlib, struct static_library *lib)
{
	struct hll_function *dst = xcalloc(ainlib->nr_functions, sizeof(struct hll_function));

	for (int i = 0; i < ainlib->nr_functions; i++) {
		for (int j = 0; lib->functions[j].name; j++) {
			if (!strcmp(ainlib->functions[i].name, lib->functions[j].name)) {
				link_static_library_function(&dst[i], &ainlib->functions[i], lib->functions[j].fun);
				break;
			}
		}
		if (!dst[i].fun)
			;//WARNING("Unimplemented library function: %s.%s", ainlib->name, ainlib->functions[i].name);
		else if (ainlib->functions[i].nr_arguments >= HLL_MAX_ARGS)
			ERROR("Too many arguments to library function: %s", ainlib->functions[i].name);
	}

	return dst;
}

static void library_run(struct static_library *lib, const char *name)
{
	for (int i = 0; lib->functions[i].name; i++) {
		if (!strcmp(lib->functions[i].name, name)) {
			((void(*)(void))lib->functions[i].fun)();
			break;
		}
	}
}

static void library_run_all(const char *name)
{
	for (int i = 0; i < ain->nr_libraries; i++) {
		for (int j = 0; static_libraries[j]; j++) {
			if (!strcmp(ain->libraries[i].name, static_libraries[j]->name)) {
				library_run(static_libraries[j], name);
				break;
			}
		}
	}
}

static void link_libraries(void)
{
	if (libraries)
		return;

	libraries = xcalloc(ain->nr_libraries, sizeof(struct hll_function*));

	for (int i = 0; i < ain->nr_libraries; i++) {
		for (int j = 0; static_libraries[j]; j++) {
			if (!strcmp(ain->libraries[i].name, static_libraries[j]->name)) {
				libraries[i] = link_static_library(&ain->libraries[i], static_libraries[j]);
				break;
			}
		}
		if (!libraries[i])
			WARNING("Unimplemented library: %s", ain->libraries[i].name);
	}
}

bool libraries_initialized = false;

void init_libraries(void)
{
	library_run_all("_PreLink");
	link_libraries();
	library_run_all("_ModuleInit");
	libraries_initialized = true;
}

void exit_libraries(void)
{
	if (libraries_initialized)
		library_run_all("_ModuleFini");
}

void static_library_replace(struct static_library *lib, const char *name, void *fun)
{
	for (int i = 0; lib->functions[i].name; i++) {
		if (!strcmp(lib->functions[i].name, name)) {
			lib->functions[i].fun = fun;
			return;
		}
	}
	ERROR("No library function '%s.%s'", lib->name, name);
}
