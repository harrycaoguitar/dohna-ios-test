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

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include "cJSON.h"

#include "system4.h"
#include "system4/ain.h"
#include "system4/buffer.h"
#include "system4/file.h"
#include "system4/little_endian.h"
#include "system4/savefile.h"
#include "system4/string.h"

#include "savedata.h"
#include "mixer.h"
#include "vm.h"
#include "vm/heap.h"
#include "vm/page.h"
#include "xsystem4.h"

static int current_global;

#define invalid_save_data(msg, data) {					\
		char *str = data ? cJSON_Print(data) : strdup("NULL");	\
		if (!str) str = strdup("PRINTING FAILED");		\
		WARNING("Invalid save data (%d): " msg ": %s", current_global, data); \
		free(str);						\
	}

static bool struct_save_path_write(const char *path, const void *data, size_t size);

int save_json(const char *filename, cJSON *json)
{
	char *str = cJSON_Print(json);
	if (!str) {
		WARNING("Failed to serialize JSON save: %s", display_utf0(filename));
		return 0;
	}
	char *path = savedir_path(filename);
	bool ok = struct_save_path_write(path, str, strlen(str));
	free(path);
	free(str);
	if (!ok)
		WARNING("Failed to write JSON save: %s: %s", display_utf0(filename), strerror(errno));
	return ok;
}

cJSON *load_json(const char *filename)
{
	char *path = savedir_path(filename);
	char *json = file_read(path, NULL);
	free(path);
	if (!json)
		return NULL;
	cJSON *root = cJSON_Parse(json);
	free(json);
	return root;
}

static int get_group_index(const char *name)
{
	for (int i = 0; i < ain->nr_global_groups; i++) {
		if (!strcmp(ain->global_group_names[i], name))
			return i;
	}
	return -1;
}

static int32_t add_value_to_gsave(enum ain_data_type type, union vm_value val, struct gsave *save);

static struct gsave_flat_array *collect_flat_arrays(struct page *page, struct gsave_flat_array *fa, struct gsave *save)
{
	if (page->array.rank > 1) {
		for (int i = 0; i < page->nr_vars; i++)
			fa = collect_flat_arrays(heap_get_page(page->values[i].i), fa, save);
		return fa;
	}
	enum ain_data_type type = variable_type(page, 0, NULL, NULL);
	fa->nr_values = page->nr_vars;
	fa->type = type;
	fa->values = xcalloc(fa->nr_values, sizeof(struct gsave_array_value));
	for (int i = 0; i < page->nr_vars; i++) {
		fa->values[i].type = type;
		fa->values[i].value = add_value_to_gsave(type, page->values[i], save);
	}
	return ++fa;
}

static int32_t add_value_to_gsave(enum ain_data_type type, union vm_value val, struct gsave *save)
{
	switch (type) {
	case AIN_VOID:
	case AIN_INT:
	case AIN_BOOL:
	case AIN_FUNC_TYPE:
	case AIN_DELEGATE:
	case AIN_LONG_INT:
	case AIN_FLOAT:
		return val.i;
	case AIN_STRING:
		return gsave_add_string(save, heap[val.i].s);
	case AIN_STRUCT:
		{
			struct page *page = heap_get_page(val.i);
			assert(page->type == STRUCT_PAGE);
			struct ain_struct *st = &ain->structures[page->index];
			assert(st->nr_members == page->nr_vars);
			struct gsave_record rec = {
				.type = GSAVE_RECORD_STRUCT,
				.struct_name = strdup(st->name),
				.nr_indices = st->nr_members,
				.indices = xcalloc(st->nr_members, sizeof(int32_t)),
			};
			if (save->version >= 7) {
				rec.struct_index = gsave_get_struct_def(save, st->name);
				if (rec.struct_index < 0)
					rec.struct_index = gsave_add_struct_def(save, st);
			}
			for (int i = 0; i < page->nr_vars; i++) {
				enum ain_data_type type = st->members[i].type.data;
				int32_t value = add_value_to_gsave(type, page->values[i], save);
				struct gsave_keyval kv = {
					.name = strdup(st->members[i].name),
					.type = type,
					.value = value,
				};
				rec.indices[i] = gsave_add_keyval(save, &kv);
			}
			return gsave_add_record(save, &rec);
		}
	case AIN_ARRAY_TYPE:
		{
			struct page *page = heap_get_page(val.i);
			if (!page) {
				struct gsave_array array = { .rank = -1 };
				return gsave_add_array(save, &array);
			}
			assert(page->type == ARRAY_PAGE);
			struct gsave_array array = {
				.rank = page->array.rank,
				.dimensions = xcalloc(page->array.rank, sizeof(int32_t)),
				.nr_flat_arrays = 1
			};
			for (struct page *p = page;; p = heap_get_page(page->values[0].i)) {
				array.dimensions[p->array.rank - 1] = p->nr_vars;
				if (p->array.rank == 1)
					break;
				array.nr_flat_arrays *= p->nr_vars;
			}
			array.flat_arrays = xcalloc(array.nr_flat_arrays, sizeof(struct gsave_flat_array));
			collect_flat_arrays(page, array.flat_arrays, save);
			return gsave_add_array(save, &array);
		}
	case AIN_REF_TYPE:
		return -1;
	default:
		WARNING("Unhandled type: %s", ain_strtype(ain, type, -1));
		return -1;
	}
}

static int get_gsave_version(void)
{
	if (AIN_VERSION_GTE(ain, 6, 0)) {
		return config.vm_name ? 5 : 7;
	}
	return AIN_VERSION_GTE(ain, 5, 0) ? 5 : 4;
}

int save_globals(const char *keyname, const char *filename, const char *group_name, int *n_out)
{
	int group = -1;
	int nr_vars = 0;
	if (group_name) {
		if ((group = get_group_index(group_name)) < 0) {
			WARNING("Unregistered global group: %s", display_sjis0(group_name));
		} else {
			for (int i = 0; i < ain->nr_globals; i++) {
				if (ain->globals[i].group_index == group)
					nr_vars++;
			}
		}
	} else {
		nr_vars = ain->nr_globals;
	}

	struct gsave *save = gsave_create(get_gsave_version(), keyname, ain->nr_globals, group_name);
	gsave_add_globals_record(save, nr_vars);

	if (nr_vars > 0) {
		struct gsave_global *global = save->globals;
		for (int i = 0; i < ain->nr_globals; i++) {
			if (group >= 0 && ain->globals[i].group_index != group)
				continue;
			global->name = strdup(ain->globals[i].name);
			global->type = ain->globals[i].type.data;
			global->value = add_value_to_gsave(global->type, global_get(i), save);
			global++;
		}
	}

	char *path = savedir_path(filename);
	FILE *fp = file_open_utf8(path, "wb");
	if (!fp) {
		WARNING("Failed to open save file %s: %s", display_utf0(path), strerror(errno));
		free(path);
		gsave_free(save);
		return 0;
	}
	free(path);

	bool encrypt = !AIN_VERSION_GTE(ain, 6, 0);
	int compression_level = AIN_VERSION_GTE(ain, 6, 0) ? 1 : 9;
	enum savefile_error error = gsave_write(save, fp, encrypt, compression_level);
	if (error != SAVEFILE_SUCCESS)
		WARNING("Failed to write save file: %s", savefile_strerror(error));
	fclose(fp);
	gsave_free(save);
	if (n_out)
		*n_out = nr_vars;
	return error == SAVEFILE_SUCCESS;
}

static union vm_value json_to_vm_value(enum ain_data_type type, enum ain_data_type struct_type, int array_rank, cJSON *json);

void get_array_dims(cJSON *json, int rank, union vm_value *dims)
{
	cJSON *array = json;
	for (int i = 0; i < rank; i++) {
		dims[i].i = cJSON_GetArraySize(array);
		array = cJSON_GetArrayItem(array, 0);
	}
}

void json_load_page(struct page *page, cJSON *vars, bool call_dtors)
{
	int i = 0;
	cJSON *v;
	cJSON_ArrayForEach(v, vars) {
		int struct_type, array_rank;
		enum ain_data_type data_type = variable_type(page, i, &struct_type, &array_rank);
		union vm_value val = json_to_vm_value(data_type, struct_type, array_rank, v);
		if (call_dtors)
			variable_set(page, i, data_type, val);
		else
			page->values[i] = val;
		i++;
	}
}

static union vm_value json_to_vm_value(enum ain_data_type type, enum ain_data_type struct_type, int array_rank, cJSON *json)
{
	char *str;
	int slot;
	union vm_value *dims;
	struct page *page;
	switch (type) {
	case AIN_INT:
	case AIN_BOOL:
	case AIN_LONG_INT:
		if (!cJSON_IsNumber(json)) {
			invalid_save_data("Not a number", json);
			return vm_int(0);
		}
		return vm_int(json->valueint);
	case AIN_FLOAT:
		if (!cJSON_IsNumber(json)) {
			invalid_save_data("Not a number", json);
			return vm_float(0);
		}
		return vm_float(json->valuedouble);
	case AIN_STRING:
		slot = heap_alloc_slot(VM_STRING);
		if (!cJSON_IsString(json)) {
			invalid_save_data("Not a string", json);
			heap[slot].s = string_ref(&EMPTY_STRING);
			return vm_int(slot);
		}
		str = cJSON_GetStringValue(json);
		if (!str[0]) {
			heap[slot].s = string_ref(&EMPTY_STRING);
		} else {
			heap[slot].s = make_string(str, strlen(str));
		}
		return vm_int(slot);
	case AIN_STRUCT:
		slot = alloc_struct(struct_type);
		if (!cJSON_IsArray(json) || cJSON_GetArraySize(json) != ain->structures[struct_type].nr_members) {
			invalid_save_data("Not an array", json);
		} else {
			json_load_page(heap[slot].page, json, false);
		}
		return vm_int(slot);
	case AIN_ARRAY_TYPE:
		slot = heap_alloc_slot(VM_PAGE);
		if (cJSON_IsNull(json)) {
			heap[slot].page = NULL;
			return vm_int(slot);
		}
		if (!cJSON_IsArray(json)) {
			invalid_save_data("Not an array", json);
			heap[slot].page = NULL;
			return vm_int(slot);
		}
		dims = xmalloc(sizeof(union vm_value) * array_rank);
		get_array_dims(json, array_rank, dims);
		page = alloc_array(array_rank, dims, type, struct_type, false);
		heap[slot].page = page;
		free(dims);
		json_load_page(heap[slot].page, json, false);
		return vm_int(slot);
	case AIN_REF_TYPE:
		return vm_int(-1);
	default:
		WARNING("Unhandled data type: %s", ain_strtype(ain, type, -1));
		return vm_int(-1);
	}
}

static cJSON *read_save_file(const char *path)
{
	FILE *f;
	long len;
	char *buf;

	if (!(f = file_open_utf8(path, "rb"))) {
		WARNING("Failed to open save file: %s: %s", display_utf0(path), strerror(errno));
		return NULL;
	}

	fseek(f, 0, SEEK_END);
	len = ftell(f);
	fseek(f, 0, SEEK_SET);

	buf = xmalloc(len+1);
	buf[len] = '\0';
	if (fread(buf, len, 1, f) != 1) {
		WARNING("Failed to read save file: %s", display_utf0(path));
		free(buf);
		return 0;
	}
	fclose(f);

	cJSON *r = cJSON_Parse(buf);
	free(buf);
	return r;
}

static int load_globals_from_json(const char *path, const char *keyname, const char *group_name, int *n)
{
	int retval = 0;
	cJSON *save = read_save_file(path);
	if (!save)
		return 0;
	if (!cJSON_IsObject(save)) {
		invalid_save_data("Not an object", save);
		goto cleanup;
	}

	cJSON *key = cJSON_GetObjectItem(save, "key");
	if (!key || strcmp(keyname, cJSON_GetStringValue(key)))
		VM_ERROR("Attempted to load save data with wrong key: %s", display_sjis0(keyname));

	if (group_name) {
		// TODO?
	}

	cJSON *globals = cJSON_GetObjectItem(save, "globals");
	if (!globals || !cJSON_IsArray(globals)) {
		invalid_save_data("Not an array", globals);
		goto cleanup;
	}

	cJSON *g;
	cJSON_ArrayForEach(g, globals) {
		cJSON *index, *value;
		if (!(index = cJSON_GetObjectItem(g, "index"))) {
			invalid_save_data("Missing index", g);
			goto cleanup;
		}
		if (!(value = cJSON_GetObjectItem(g, "value"))) {
			invalid_save_data("Missing value", g);
			goto cleanup;
		}
		if (!cJSON_IsNumber(index)) {
			invalid_save_data("Not a number", index);
			goto cleanup;
		}

		int i = index->valueint;
		if (i < 0 || i > ain->nr_globals) {
			invalid_save_data("Invalid global index", index);
			goto cleanup;
		}
		current_global = i;

		bool call_dtors = false; // Destructors for old objects are not called.
		global_set(i, json_to_vm_value(ain->globals[i].type.data, ain->globals[i].type.struc, ain->globals[i].type.rank, value), call_dtors);
		if (n)
			(*n)++;
	}

	retval = 1;
cleanup:
	cJSON_Delete(save);
	return retval;
}

static int struct_member_index(struct ain_struct *st, const char *name)
{
	for (int i = 0; i < st->nr_members; i++) {
		if (!strcmp(st->members[i].name, name))
			return i;
	}
	return -1;
}

static union vm_value gsave_to_vm_value(struct gsave *save, enum ain_data_type type, int struct_type, int array_rank, int32_t value);

static struct gsave_flat_array *gsave_load_array(struct gsave *save, struct page *page, struct gsave_flat_array *flat_array)
{
	assert(page->type == ARRAY_PAGE);
	if (page->array.rank > 1) {
		for (int i = 0; i < page->nr_vars; i++)
			flat_array = gsave_load_array(save, heap_get_page(page->values[i].i), flat_array);
		return flat_array;
	}

	if (page->nr_vars != flat_array->nr_values)
		VM_ERROR("Bad save file: unexpected number of array elements");
	for (int i = 0; i < page->nr_vars; i++) {
		int struct_type, array_rank;
		enum ain_data_type data_type = variable_type(page, i, &struct_type, &array_rank);
		if (data_type != flat_array->values[i].type)
			VM_ERROR("Bad save file: unexpected array element type");
		union vm_value val = gsave_to_vm_value(save, data_type, struct_type, array_rank, flat_array->values[i].value);
		page->values[i] = val;
	}
	return flat_array + 1;
}

static union vm_value gsave_to_vm_value(struct gsave *save, enum ain_data_type type, int struct_type, int array_rank, int32_t value)
{
	switch (type) {
	case AIN_VOID:
	case AIN_INT:
	case AIN_BOOL:
	case AIN_LONG_INT:
	case AIN_FLOAT:
		return vm_int(value);
	case AIN_STRING:
		{
			int slot = heap_alloc_slot(VM_STRING);
			heap[slot].s = string_ref(value == GSAVE7_EMPTY_STRING ? &EMPTY_STRING : save->strings[value]);
			return vm_int(slot);
		}
	case AIN_STRUCT:
		{
			struct gsave_record *rec = &save->records[value];
			struct ain_struct *st = &ain->structures[struct_type];
			struct gsave_struct_def *sd =
				save->version >= 7 ? &save->struct_defs[rec->struct_index] : NULL;
			const char *struct_name = sd ? sd->name : rec->struct_name;
			if (strcmp(struct_name, st->name))
				VM_ERROR("Bad save file: structure name mismatch");
			int slot = alloc_struct(struct_type);
			struct page *page = heap[slot].page;
			for (int i = 0; i < rec->nr_indices; i++) {
				struct gsave_keyval *kv = &save->keyvals[rec->indices[i]];
				const char *field_name = sd ? sd->fields[i].name : kv->name;
				enum ain_data_type field_type = sd ? sd->fields[i].type : kv->type;
				int index = struct_member_index(st, field_name);
				if (index < 0) {
					WARNING("structure %s has no member named %s", display_sjis0(struct_name), display_sjis1(field_name));
					continue;
				}
				int struct_type, array_rank;
				enum ain_data_type data_type = variable_type(page, index, &struct_type, &array_rank);
				if (data_type != field_type)
					VM_ERROR("Bad save file: structure member type mismatch");
				union vm_value val = gsave_to_vm_value(save, data_type, struct_type, array_rank, kv->value);
				page->values[index] = val;
			}
			return vm_int(slot);
		}
	case AIN_ARRAY_TYPE:
		{
			struct gsave_array *array = &save->arrays[value];
			int slot = heap_alloc_slot(VM_PAGE);
			if (array->rank == -1) {
				heap[slot].page = NULL;
				return vm_int(slot);
			}
			if (array_rank != array->rank)
				VM_ERROR("Bad save file: array rank mismatch");
			union vm_value *dims = xmalloc(sizeof(union vm_value) * array_rank);
			for (int i = 0; i < array_rank; i++)
				dims[i].i = array->dimensions[array_rank - 1 - i];
			struct page *page = alloc_array(array_rank, dims, type, struct_type, false);
			heap[slot].page = page;
			free(dims);
			gsave_load_array(save, page, array->flat_arrays);
			return vm_int(slot);
		}
	case AIN_REF_TYPE:
		return vm_int(-1);
	default:
		WARNING("Unhandled data type: %s", ain_strtype(ain, type, -1));
		return vm_int(-1);
	}
}

int load_globals_from_gsave(struct gsave *save, const char *keyname, const char *group_name, int *n)
{
	if (strcmp(keyname, save->key))
		VM_ERROR("Attempted to load save data with wrong key: %s", display_sjis0(keyname));
	if (!group_name)
		group_name = "";
	if (!save->group)
		save->group = strdup("");
	if (strcmp(group_name, save->group))
		VM_ERROR("Attempted to load save data with wrong group name: '%s'", display_sjis0(group_name));

	for (struct gsave_global *g = save->globals; g < save->globals + save->nr_globals; g++) {
		int global_index = ain_get_global(ain, g->name);
		if (global_index < 0) {
			WARNING("invalid global name %s", display_sjis0(g->name));
			return 0;
		}
		struct ain_type *type = &ain->globals[global_index].type;
		if (type->data != g->type) {
			WARNING("%s: type mismatch", display_sjis0(g->name));
			return 0;
		}
		bool call_dtors = false; // Destructors for old objects should not be called.
		global_set(global_index, gsave_to_vm_value(save, type->data, type->struc, type->rank, g->value), call_dtors);
		if (n)
			(*n)++;
	}

	return 1;
}

int load_globals(const char *keyname, const char *filename, const char *group_name, int *n)
{
	char *path = savedir_path(filename);
	int retval;

	// First, try reading as a gsave.
	enum savefile_error error;
	struct gsave *save = gsave_read(path, &error);
	switch (error) {
	case SAVEFILE_SUCCESS:
		free(path);
		retval = load_globals_from_gsave(save, keyname, group_name, n);
		gsave_free(save);
		return retval;
	case SAVEFILE_INVALID_SIGNATURE:
		// If not a System4 save file, try reading as a json.
		retval = load_globals_from_json(path, keyname, group_name, n);
		free(path);
		return retval;
	default:
		WARNING("%s: %s", display_utf0(path), savefile_strerror(error));
		free(path);
		return 0;
	}
}

int delete_save_file(const char *filename)
{
	char *path = savedir_path(filename);
	if (!file_exists(path)) {
		free(path);
		return 0;
	}
	if (remove_utf8(path)) {
		WARNING("remove(\"%s\"): %s", display_utf0(path), strerror(errno));
		free(path);
		return 0;
	}
	free(path);
	return 1;
}

/* Serialize the data behind ISavable references, not VM stack frames. */
#define STRUCT_SAVE_MAX (64 * 1024 * 1024)
static const char struct_save_magic[] = "XS4S\1";
enum struct_save_value {
	SV_INT, SV_STRING, SV_STRUCT, SV_ARRAY, SV_NULL_ARRAY,
	SV_DELEGATE, SV_OPTION, SV_NULL_STRUCT,
};

static bool struct_save_scalar(enum ain_data_type type)
{
	switch (type) {
	case AIN_INT:
	case AIN_BOOL:
	case AIN_FLOAT:
	case AIN_LONG_INT:
	case AIN_ENUM:
	case AIN_ENUM2:
	case AIN_VOID:
		return true;
	default:
		return false;
	}
}

static bool struct_save_array_type(enum ain_data_type type)
{
	switch (type) {
	case AIN_ARRAY:
	case AIN_ARRAY_TYPE:
		return true;
	default:
		return false;
	}
}

// The compiler lays out single-value options as a payload followed by
// an AIN_VOID slot holding the tag (Some=0, None=1).
static const struct ain_type *struct_save_option(struct page *p, int i)
{
	if (p->type != STRUCT_PAGE || i + 1 >= p->nr_vars)
		return NULL;
	const struct ain_variable *members = ain->structures[p->index].members;
	const struct ain_type *inner = members[i].type.array_type;
	if (members[i].type.data != AIN_OPTION || members[i + 1].type.data != AIN_VOID || !inner)
		return NULL;
	return struct_save_scalar(inner->data) || inner->data == AIN_STRING
		|| inner->data == AIN_STRUCT || struct_save_array_type(inner->data) ? inner : NULL;
}

static bool struct_save_read_int(struct buffer *in, int *value)
{
	if (buffer_remaining(in) < 4)
		return false;
	*value = buffer_read_int32(in);
	return true;
}

static bool read_struct_value(struct buffer *in, union vm_value *value, enum ain_data_type type,
		int struct_type, int rank, int depth)
{
	if (depth > 64 || !buffer_remaining(in))
		return false;
	int tag = buffer_read_u8(in);
	if (struct_save_scalar(type))
		return tag == SV_INT && struct_save_read_int(in, &value->i);
	if (type == AIN_DELEGATE && tag == SV_DELEGATE) {
		*value = vm_int(heap_alloc_page(NULL));
		return true;
	}
	if (type == AIN_STRUCT && tag == SV_NULL_STRUCT && depth > 0) {
		*value = vm_int(-1);
		return true;
	}
	if (type == AIN_STRING) {
		int len;
		if (tag != SV_STRING || !struct_save_read_int(in, &len) || len < 0
		    || (size_t)len > buffer_remaining(in))
			return false;
		*value = vm_int(heap_alloc_string(make_string(buffer_strdata(in), len)));
		buffer_skip(in, len);
		return true;
	}
	bool array = struct_save_array_type(type);
	if (array && tag == SV_NULL_ARRAY) {
		*value = vm_int(heap_alloc_page(NULL));
		return true;
	}
	if (!(array ? tag == SV_ARRAY : type == AIN_STRUCT && tag == SV_STRUCT))
		return false;

	int index, count, element = -1, saved_rank = 1, refs = 0;
	if (!struct_save_read_int(in, &index))
		return false;
	if (array && (!struct_save_read_int(in, &element) || !struct_save_read_int(in, &saved_rank)
		      || !struct_save_read_int(in, &refs)))
		return false;
	if (!struct_save_read_int(in, &count) || count < 0 || (size_t)count > buffer_remaining(in))
		return false;
	if (array) {
		if (index == AIN_ARRAY || !struct_save_array_type(index) || saved_rank < 1 || saved_rank > 64
		    || (rank > 0 && rank != saved_rank) || refs < 0 || refs > 1
		    || element < -1 || element >= ain->nr_structures
		    || (struct_type >= 0 && struct_type != element)
		    || (type != AIN_ARRAY && type != index))
			return false;
	} else if (index < 0 || index >= ain->nr_structures || index != struct_type
		   || count != ain->structures[index].nr_members) {
		return false;
	}
	struct page *p = alloc_page(array ? ARRAY_PAGE : STRUCT_PAGE, index, count);
	if (array) {
		p->array.struct_type = element;
		p->array.rank = saved_rank;
		p->array.elem_slots = 0;
		p->array.struct_refs = refs;
	}
	for (int i = 0; i < count; i++) {
		int member, member_rank;
		enum ain_data_type dt = variable_type(p, i, &member, &member_rank);
		const struct ain_type *option = struct_save_option(p, i);
		if (option && buffer_remaining(in) >= 2 && buffer_read_u8(in) == SV_OPTION) {
			int option_tag = buffer_read_u8(in);
			p->values[i].i = -1;
			p->values[i + 1].i = option_tag;
			if (option_tag == 1 || (option_tag == 0 && read_struct_value(in, &p->values[i],
						option->data, option->struc, option->rank, depth + 1))) {
				i++;
				continue;
			}
		} else if (!option && read_struct_value(in, &p->values[i], dt, member, member_rank, depth + 1)) {
			continue;
		}
		for (int j = 0; j < i; j++) {
			const struct ain_type *o = struct_save_option(p, j);
			if (o) {
				if (p->values[j + 1].i == 0)
					variable_fini(p->values[j], o->data, false);
				j++;
			} else {
				variable_fini(p->values[j], variable_type(p, j, NULL, NULL), false);
			}
		}
		free_page(p);
		return false;
	}
	*value = vm_int(heap_alloc_page(p));
	return true;
}

static bool struct_save_path_write(const char *path, const void *data, size_t size)
{
	size_t len = strlen(path) + 32;
	char *temp = xmalloc(len);
	snprintf(temp, len, "%s.%ld.tmp", path, (long)getpid());
	FILE *out = file_open_utf8(temp, "wb");
	bool ok = false;
	if (out) {
		bool wrote = fwrite(data, 1, size, out) == size;
		ok = !fclose(out) && wrote && replace_file_utf8(temp, path);
		if (!ok)
			remove_utf8(temp);
	}
	free(temp);
	return ok;
}

bool save_file_atomic(const char *path, const void *data, size_t size)
{
	return struct_save_path_write(path, data, size);
}

bool backup_save_file(const char *filename)
{
	char *path = savedir_path(filename);
	// Registered files need not exist yet on a first launch.
	if (!file_exists(path)) { free(path); return true; }
	size_t size;
	uint8_t *data = file_read(path, &size);
	if (!data) { free(path); return false; }
	size_t len = strlen(path) + 5;
	char *backup = xmalloc(len); snprintf(backup, len, "%s.bak", path);
	bool ok = struct_save_path_write(backup, data, size);
	free(backup); free(data); free(path);
	return ok;
}

static bool struct_save_valid_list(const struct page *roots)
{
	if (!roots || roots->type != ARRAY_PAGE || roots->a_type != AIN_ARRAY_INT
	    || roots->nr_vars <= 0 || roots->nr_vars > 1024)
		return false;
	for (int i = 0; i < roots->nr_vars; i++) {
		int slot = roots->values[i].i;
		if (slot <= 0 || !page_index_valid(slot) || !heap_get_page(slot)
		    || heap_get_page(slot)->type != STRUCT_PAGE)
			return false;
		for (int j = 0; j < i; j++)
			if (roots->values[j].i == slot)
				return false;
	}
	return true;
}

static void apply_struct_save(struct page *live, struct page *loaded)
{
	if (!loaded || !live || loaded->type != STRUCT_PAGE || live->type != STRUCT_PAGE
	    || loaded->index != live->index || loaded->nr_vars != live->nr_vars)
		return;
	for (int i = 0; i < loaded->nr_vars; i++) {
		enum ain_data_type dt = variable_type(loaded, i, NULL, NULL);
		if (dt == AIN_DELEGATE)
			continue;
		if (dt == AIN_STRUCT) {
			int old_slot = live->values[i].i;
			int new_slot = loaded->values[i].i;
			if (old_slot > 0 && new_slot > 0 && page_index_valid(old_slot) && page_index_valid(new_slot)) {
				struct page *old_child = heap_get_page(old_slot);
				struct page *new_child = heap_get_page(new_slot);
				if (old_child && new_child && old_child->type == STRUCT_PAGE
				    && new_child->type == STRUCT_PAGE && old_child->index == new_child->index
				    && old_child->nr_vars == new_child->nr_vars) {
					apply_struct_save(old_child, new_child);
					continue;
				}
			}
		}
		union vm_value old = live->values[i];
		live->values[i] = loaded->values[i];
		loaded->values[i] = old;
	}
}

/* Version 2 stores heap identities independently of VM heap indices.  Parsing
 * never creates VM objects: malformed input cannot partially alter live state. */
static const char struct_graph_magic[] = "XS4S\2";
enum sg_kind { SG_STRING = 1, SG_STRUCT, SG_ARRAY, SG_NULL };
enum sg_value { SG_INT, SG_REF, SG_CALLBACK, SG_NONE };
struct sg_node {
	int kind, slot;
	struct page *page;
	struct string *string;
	uint8_t *tags;
};
struct sg_graph {
	struct sg_node *nodes;
	int count, capacity;
	int *slots, *roots;
	int nr_roots;
};

static void sg_free(struct sg_graph *g)
{
	for (int i = 0; i < g->count; i++) {
		free_page(g->nodes[i].page);
		if (g->nodes[i].string)
			free_string(g->nodes[i].string);
		free(g->nodes[i].tags);
	}
	free(g->nodes);
	free(g->slots);
	free(g->roots);
}

static const struct ain_type *sg_unwrap(const struct ain_type *t)
{
	for (int depth = 0; t && t->data == AIN_WRAP && depth < 16; depth++)
		t = t->array_type;
	return t && t->data != AIN_WRAP ? t : NULL;
}

static bool sg_interface(const struct ain_type *t)
{
	return t && (t->data == AIN_IFACE || t->data == AIN_IFACE_WRAP);
}

typedef bool (*sg_visit)(void *, struct page *, int, const struct ain_type *, int);

static bool sg_walk_value(struct page *p, int i, const struct ain_type *decl,
		sg_visit visit, void *context, int *width)
{
	const struct ain_type *t = sg_unwrap(decl);
	if (!t)
		return false;
	bool optional = t->data == AIN_OPTION;
	if (optional)
		t = sg_unwrap(t->array_type);
	if (!t || t->data == AIN_OPTION)
		return false;
	int payload = sg_interface(t) ? 2 : 1;
	*width = payload + optional;
	if (i + *width > p->nr_vars)
		return false;
	if (p->type == STRUCT_PAGE) {
		for (int j = 1; j < *width; j++)
			if (ain->structures[p->index].members[i + j].type.data != AIN_VOID)
				return false;
	}
	int tag = optional ? p->values[i + payload].i : 0;
	if (tag != 0 && tag != 1)
		return false;
	int kind;
	if (optional && tag == 1) {
		kind = SG_NONE;
	} else if (t->data == AIN_DELEGATE) {
		kind = SG_CALLBACK;
	} else if (t->data == AIN_STRING || t->data == AIN_STRUCT || t->data == AIN_REF_STRUCT
			|| sg_interface(t) || struct_save_array_type(t->data)) {
		kind = SG_REF;
	} else if (struct_save_scalar(t->data) || t->data == AIN_FUNC_TYPE) {
		// Wrap<scalar> is a reference into a VM frame, not persistent data.
		if (decl->data == AIN_WRAP)
			return false;
		kind = SG_INT;
	} else {
		return false;
	}
	if (!visit(context, p, i, t, kind))
		return false;
	struct ain_type integer = { .data = AIN_INT, .struc = -1 };
	for (int j = 1; j < *width; j++)
		if (!visit(context, p, i + j, &integer, SG_INT))
			return false;
	return true;
}

static bool sg_walk(struct page *p, sg_visit visit, void *context)
{
	if (p->type == STRUCT_PAGE) {
		if (p->index < 0 || p->index >= ain->nr_structures ||
				p->nr_vars != ain->structures[p->index].nr_members)
			return false;
		for (int i = 0; i < p->nr_vars;) {
			int width;
			if (!sg_walk_value(p, i, &ain->structures[p->index].members[i].type, visit, context, &width))
				return false;
			i += width;
		}
		return true;
	}
	if (p->type != ARRAY_PAGE || p->a_type == AIN_ARRAY || !struct_save_array_type(p->a_type)
			|| p->array.rank < 1 || p->array.rank > 64 || p->array.elem_slots < 0
			|| p->array.elem_slots > 3 || p->array.struct_type < -1
			|| p->array.struct_type >= ain->nr_structures)
		return false;
	if (p->a_type == AIN_ARRAY_STRUCT && p->array.struct_type < 0)
		return false;
	if (p->array.struct_refs && p->a_type != AIN_ARRAY_STRUCT)
		return false;
	int stride = max(1, p->array.elem_slots);
	struct ain_type t = { .data = p->array.rank > 1 ? p->a_type : array_type(p->a_type),
		.struc = p->array.struct_type, .rank = p->array.rank - 1 };
	if (p->array.rank > 1 && stride != 1)
		return false;
	if (p->array.rank == 1 && t.data == AIN_STRUCT && t.struc >= 0
			&& ain->structures[t.struc].is_interface)
		t.data = AIN_IFACE_WRAP;
	int payload = sg_interface(&t) ? 2 : 1;
	struct ain_type option = { .data = AIN_OPTION, .array_type = &t };
	if ((stride != payload && stride != payload + 1) || p->nr_vars % stride)
		return false;
	for (int i = 0; i < p->nr_vars; i += stride) {
		int width;
		if (!sg_walk_value(p, i, stride == payload ? &t : &option, visit, context, &width))
			return false;
	}
	return true;
}

static bool sg_assignable(int concrete, int declared)
{
	if (concrete < 0 || concrete >= ain->nr_structures || declared < 0 || declared >= ain->nr_structures)
		return false;
	if (concrete == declared)
		return true;
	const struct ain_struct *s = &ain->structures[concrete];
	for (int i = 0; i < s->nr_interfaces; i++)
		if (s->interfaces[i].struct_type == declared)
			return true;
	return false;
}

static bool sg_ref_type(struct sg_node *n, const struct ain_type *t, int offset)
{
	if (t->data == AIN_STRING)
		return n->kind == SG_STRING;
	if (t->data == AIN_STRUCT || t->data == AIN_REF_STRUCT || sg_interface(t)) {
		if (n->kind != SG_STRUCT || !sg_assignable(n->page->index, t->struc))
			return false;
		if (sg_interface(t)) {
			const struct ain_struct *s = &ain->structures[n->page->index];
			for (int i = 0; i < s->nr_interfaces; i++)
				if (s->interfaces[i].struct_type == t->struc && s->interfaces[i].vtable_offset == offset)
					return true;
			return n->page->index == t->struc && offset == 0;
		}
		return true;
	}
	if (!struct_save_array_type(t->data) || (n->kind != SG_ARRAY && n->kind != SG_NULL))
		return false;
	if (n->kind == SG_NULL)
		return true;
	struct page *p = n->page;
	if ((t->rank > 0 && t->rank != p->array.rank) || (t->data != AIN_ARRAY && t->data != p->a_type))
		return false;
	if (t->data != AIN_ARRAY)
		return t->struc < 0 || t->struc == p->array.struct_type;
	const struct ain_type *element = sg_unwrap(t->array_type);
	if (!element)
		return false;
	bool optional = element->data == AIN_OPTION;
	if (optional)
		element = sg_unwrap(element->array_type);
	if (!element)
		return false;
	int width = (sg_interface(element) ? 2 : 1) + optional;
	if (max(1, p->array.elem_slots) != width)
		return false;
	int data = sg_interface(element) || element->data == AIN_REF_STRUCT ? AIN_STRUCT : element->data;
	if (data == AIN_ENUM || data == AIN_ENUM2)
		return array_type(p->a_type) == AIN_INT && element->struc == p->array.struct_type;
	return data == array_type(p->a_type) && (data != AIN_STRUCT || element->struc == p->array.struct_type);
}

static int sg_add(struct sg_graph *g, int slot)
{
	if (slot <= 0 || !heap_index_valid(slot))
		return -1;
	if (g->slots[slot])
		return g->slots[slot] - 1;
	if (g->count >= STRUCT_SAVE_MAX / 16)
		return -1;
	if (g->count == g->capacity) {
		g->capacity = g->capacity ? g->capacity * 2 : 64;
		g->nodes = xrealloc(g->nodes, g->capacity * sizeof(*g->nodes));
	}
	int id = g->count++;
	g->nodes[id] = (struct sg_node){ .slot = slot };
	g->slots[slot] = id + 1;
	if (string_index_valid(slot)) {
		g->nodes[id].kind = SG_STRING;
		struct string *s = heap_get_string(slot);
		g->nodes[id].string = make_string(s->text, s->size);
	} else if (page_index_valid(slot)) {
		struct page *p = heap_get_page(slot);
		if (!p) {
			g->nodes[id].kind = SG_NULL;
		} else if (p->type == STRUCT_PAGE || p->type == ARRAY_PAGE) {
			g->nodes[id].kind = p->type == STRUCT_PAGE ? SG_STRUCT : SG_ARRAY;
			struct page *copy = alloc_page(p->type, p->index, p->nr_vars);
			copy->array = p->array;
			memcpy(copy->values, p->values, p->nr_vars * sizeof(*p->values));
			g->nodes[id].page = copy;
			g->nodes[id].tags = xcalloc(p->nr_vars, 1);
		} else {
			return -1;
		}
	} else {
		return -1;
	}
	return id;
}

struct sg_context { struct sg_graph *g; int node; };
static bool sg_capture_value(void *context, struct page *p, int i, const struct ain_type *t, int kind)
{
	struct sg_context *c = context;
	int value = p->values[i].i;
	if (kind == SG_REF && value != -1) {
		int id = sg_add(c->g, value);
		if (id < 0 || !sg_ref_type(&c->g->nodes[id], t, sg_interface(t) ? p->values[i + 1].i : 0))
			return false;
		value = id;
	} else if (kind == SG_REF && !(t->data == AIN_STRUCT || t->data == AIN_REF_STRUCT || sg_interface(t))) {
		return false;
	} else if (kind == SG_NONE) {
		value = -1;
	} else if (kind == SG_CALLBACK) {
		value = 0;
	}
	c->g->nodes[c->node].tags[i] = kind;
	c->g->nodes[c->node].page->values[i].i = value;
	return true;
}

static bool sg_write(struct buffer *out, const struct page *roots)
{
	struct sg_graph g = { .nr_roots = roots->nr_vars };
	g.slots = xcalloc(heap_size, sizeof(*g.slots));
	g.roots = xcalloc(g.nr_roots, sizeof(*g.roots));
	bool ok = true;
	for (int i = 0; ok && i < g.nr_roots; i++)
		ok = (g.roots[i] = sg_add(&g, roots->values[i].i)) >= 0;
	for (int i = 0; ok && i < g.count; i++) {
		struct page *p = g.nodes[i].page;
		if (p) {
			// Read from the live page; the detached copy is rewritten to IDs.
			struct sg_context c = { &g, i };
			ok = sg_walk(heap_get_page(g.nodes[i].slot), sg_capture_value, &c);
		}
	}
	if (ok) {
		buffer_write_bytes(out, (const uint8_t *)struct_graph_magic, sizeof(struct_graph_magic));
		buffer_write_int32(out, g.nr_roots);
		buffer_write_int32(out, g.count);
		for (int i = 0; i < g.nr_roots; i++)
			buffer_write_int32(out, g.roots[i]);
		for (int i = 0; i < g.count && out->index <= STRUCT_SAVE_MAX; i++) {
			struct sg_node *n = &g.nodes[i];
			buffer_write_int8(out, n->kind);
			if (n->kind == SG_STRING) {
				buffer_write_pascal_string(out, n->string);
			} else if (n->page) {
				struct page *p = n->page;
				buffer_write_int32(out, p->index);
				if (n->kind == SG_ARRAY) {
					buffer_write_int32(out, p->array.struct_type);
					buffer_write_int32(out, p->array.rank);
					buffer_write_int32(out, p->array.elem_slots);
					buffer_write_int32(out, p->array.struct_refs);
				}
				buffer_write_int32(out, p->nr_vars);
				for (int j = 0; j < p->nr_vars; j++) {
					buffer_write_int8(out, n->tags[j]);
					buffer_write_int32(out, p->values[j].i);
				}
			}
		}
		ok = out->index <= STRUCT_SAVE_MAX;
	}
	sg_free(&g);
	return ok;
}

static bool sg_validate_value(void *context, struct page *p, int i, const struct ain_type *t, int kind)
{
	struct sg_context *c = context;
	int value = p->values[i].i;
	if (c->g->nodes[c->node].tags[i] != kind)
		return false;
	if (kind == SG_REF) {
		if (value == -1)
			return t->data == AIN_STRUCT || t->data == AIN_REF_STRUCT || sg_interface(t);
		return value >= 0 && value < c->g->count
			&& sg_ref_type(&c->g->nodes[value], t, sg_interface(t) ? p->values[i + 1].i : 0);
	}
	return kind == SG_NONE ? value == -1 : kind != SG_CALLBACK || value == 0;
}

static bool sg_read(struct buffer *in, struct sg_graph *g, const struct page *roots)
{
	int node_count;
	if (!struct_save_read_int(in, &g->nr_roots) || g->nr_roots != roots->nr_vars
			|| !struct_save_read_int(in, &node_count) || node_count < g->nr_roots
			|| node_count > STRUCT_SAVE_MAX / 16 || (size_t)node_count > buffer_remaining(in))
		return false;
	g->count = node_count;
	g->nodes = xcalloc(g->count, sizeof(*g->nodes));
	g->roots = xcalloc(g->nr_roots, sizeof(*g->roots));
	for (int i = 0; i < g->nr_roots; i++) {
		if (!struct_save_read_int(in, &g->roots[i]) || g->roots[i] < 0 || g->roots[i] >= g->count)
			return false;
		for (int j = 0; j < i; j++)
			if (g->roots[i] == g->roots[j])
				return false;
	}
	for (int i = 0; i < g->count; i++) {
		struct sg_node *n = &g->nodes[i];
		if (!buffer_remaining(in))
			return false;
		n->kind = buffer_read_u8(in);
		int count, index, st = -1, rank = 0, stride = 0, refs = 0;
		if (n->kind == SG_NULL)
			continue;
		if (n->kind == SG_STRING) {
			if (!struct_save_read_int(in, &count) || count < 0 || (size_t)count > buffer_remaining(in))
				return false;
			n->string = make_string(buffer_strdata(in), count);
			buffer_skip(in, count);
			continue;
		}
		if ((n->kind != SG_STRUCT && n->kind != SG_ARRAY) || !struct_save_read_int(in, &index))
			return false;
		if (n->kind == SG_ARRAY && (!struct_save_read_int(in, &st) || !struct_save_read_int(in, &rank)
				|| !struct_save_read_int(in, &stride) || !struct_save_read_int(in, &refs) || refs < 0 || refs > 1))
			return false;
		if (!struct_save_read_int(in, &count) || count < 0 || (size_t)count > buffer_remaining(in) / 5)
			return false;
		if (n->kind == SG_STRUCT && (index < 0 || index >= ain->nr_structures
				|| count != ain->structures[index].nr_members))
			return false;
		n->page = alloc_page(n->kind == SG_STRUCT ? STRUCT_PAGE : ARRAY_PAGE, index, count);
		n->page->array.struct_type = st;
		n->page->array.rank = rank;
		n->page->array.elem_slots = stride;
		n->page->array.struct_refs = refs;
		n->tags = xcalloc(count, 1);
		for (int j = 0; j < count; j++) {
			n->tags[j] = buffer_read_u8(in);
			n->page->values[j].i = buffer_read_int32(in);
		}
	}
	if (buffer_remaining(in))
		return false;
	for (int i = 0; i < g->nr_roots; i++) {
		struct sg_node *n = &g->nodes[g->roots[i]];
		if (n->kind != SG_STRUCT || n->page->index != heap_get_page(roots->values[i].i)->index)
			return false;
	}
	for (int i = 0; i < g->count; i++) {
		struct sg_context c = { g, i };
		if (g->nodes[i].page && !sg_walk(g->nodes[i].page, sg_validate_value, &c))
			return false;
	}
	// Reject unattached records; every allocated node must have a root owner.
	int *queue = xcalloc(g->count, sizeof(*queue));
	uint8_t *seen = xcalloc(g->count, 1);
	int nr = 0;
	for (int i = 0; i < g->nr_roots; i++) {
		int id = g->roots[i];
		seen[id] = 1;
		queue[nr++] = id;
	}
	for (int i = 0; i < nr; i++) {
		struct sg_node *n = &g->nodes[queue[i]];
		for (int j = 0; n->page && j < n->page->nr_vars; j++) {
			int id = n->page->values[j].i;
			if (n->tags[j] == SG_REF && id >= 0 && !seen[id]) {
				seen[id] = 1;
				queue[nr++] = id;
			}
		}
	}
	free(queue);
	free(seen);
	return nr == g->count;
}

static bool sg_live_compatible(struct sg_node *n, int slot)
{
	if (slot <= 0 || !heap_index_valid(slot))
		return false;
	if (n->kind == SG_STRING)
		return string_index_valid(slot);
	if (!page_index_valid(slot))
		return false;
	struct page *p = heap_get_page(slot);
	if (!p || !n->page)
		return !p && n->kind == SG_NULL;
	return p->type == n->page->type && p->index == n->page->index
		&& (p->type == STRUCT_PAGE || (p->array.rank == n->page->array.rank
			&& p->array.struct_type == n->page->array.struct_type
			&& p->array.elem_slots == n->page->array.elem_slots));
}

static bool sg_live_tags(void *tags, struct page *p, int i, const struct ain_type *t, int kind)
{
	((uint8_t *)tags)[i] = kind;
	return true;
}

/* Release discarded state with its actual ownership schema.  exit_unref's
 * generic walk predates owning Wrap/Option members, so detach those edges
 * before freeing a page.  Saved objects never run game destructors. */
static void sg_unref(int slot);
static bool sg_release_value(void *unused, struct page *p, int i, const struct ain_type *t, int kind)
{
	if (kind == SG_REF || kind == SG_CALLBACK) {
		int slot = p->values[i].i;
		p->values[i].i = -1;
		sg_unref(slot);
	} else if (kind == SG_NONE) {
		p->values[i].i = -1;
	}
	return true;
}

static void sg_unref(int slot)
{
	if (slot <= 0 || !heap_index_valid(slot))
		return;
	if (heap[slot].ref == 1 && page_index_valid(slot)) {
		struct page *p = heap_get_page(slot);
		if (p && (p->type == STRUCT_PAGE || p->type == ARRAY_PAGE))
			sg_walk(p, sg_release_value, NULL);
	}
	exit_unref(slot);
}

static void sg_apply(struct sg_graph *g, const struct page *roots)
{
	int *used = xcalloc(heap_size, sizeof(*used));
	int *queue = xcalloc(g->count, sizeof(*queue));
	int nr = 0;
	for (int i = 0; i < g->nr_roots; i++) {
		int id = g->roots[i], slot = roots->values[i].i;
		g->nodes[id].slot = slot;
		used[slot] = id + 1;
		queue[nr++] = id;
	}
	// Value members anchor their existing objects before references are followed.
	// Otherwise an earlier Wrap alias could steal the identity of an embedded
	// Player when the live aliases have diverged since the save was written.
	int embedded_cursor = 0;
	for (int i = 0; i < nr; ) {
		bool embedded = embedded_cursor < nr;
		int current = embedded ? embedded_cursor++ : i++;
		struct sg_node *n = &g->nodes[queue[current]];
		struct page *live = page_index_valid(n->slot) ? heap_get_page(n->slot) : NULL;
		uint8_t *live_tags = live ? xcalloc(live->nr_vars, 1) : NULL;
		if (live && !sg_walk(live, sg_live_tags, live_tags)) {
			free(live_tags);
			continue;
		}
		for (int j = 0; n->page && live && j < min(n->page->nr_vars, live->nr_vars); j++) {
			int id = n->page->values[j].i, slot = live->values[j].i;
			bool value_member = live->type == STRUCT_PAGE
				? (ain->structures[live->index].members[j].type.data == AIN_STRUCT
					|| struct_save_array_type(ain->structures[live->index].members[j].type.data))
				: !live->array.struct_refs;
			if (embedded && !value_member)
				continue;
			if (n->tags[j] == SG_REF && live_tags[j] == SG_REF && id >= 0 && !g->nodes[id].slot
					&& sg_live_compatible(&g->nodes[id], slot) && !used[slot]) {
				g->nodes[id].slot = slot;
				used[slot] = id + 1;
				queue[nr++] = id;
			}
		}
		free(live_tags);
	}
	free(used);
	free(queue);
	struct page **old = xcalloc(g->count, sizeof(*old));
	for (int i = 0; i < g->count; i++) {
		struct sg_node *n = &g->nodes[i];
		if (n->slot) {
			heap_ref(n->slot); // pin before replacing any old owner
		} else if (n->kind == SG_STRING) {
			n->slot = heap_alloc_string(make_string(n->string->text, n->string->size));
		} else {
			n->slot = heap_alloc_page(NULL);
		}
	}
	for (int i = 0; i < g->count; i++) {
		struct sg_node *n = &g->nodes[i];
		if (!n->page) {
			if (n->kind == SG_STRING) {
				struct string *s = make_string(n->string->text, n->string->size);
				heap_string_assign(n->slot, s);
				free_string(s);
			}
			continue;
		}
		struct page *p = n->page;
		old[i] = heap_get_page(n->slot);
		for (int j = 0; j < p->nr_vars; j++) {
			if (n->tags[j] == SG_REF && p->values[j].i >= 0) {
				p->values[j].i = g->nodes[p->values[j].i].slot;
				heap_ref(p->values[j].i);
			} else if (n->tags[j] == SG_CALLBACK) {
				if (old[i] && j < old[i]->nr_vars) {
					p->values[j] = old[i]->values[j];
					heap_ref(p->values[j].i);
				} else {
					p->values[j].i = heap_alloc_page(NULL);
				}
			}
		}
		heap_set_page(n->slot, p);
		n->page = NULL;
	}
	for (int i = 0; i < g->count; i++) {
		if (old[i]) {
			sg_walk(old[i], sg_release_value, NULL);
			free_page(old[i]);
		}
	}
	for (int i = 0; i < g->count; i++)
		sg_unref(g->nodes[i].slot); // release staging pins, graph edges now own nodes
	free(old);
}

/* Original System4 SerializeStruct v9 uses the GD container and schema names.
 * Decode into the existing detached graph, so a bad import never mutates live
 * objects and the same identity-preserving application path is used. */
static bool original9_string(struct buffer *r, char **out)
{
    const char *s = buffer_strdata(r);
    const char *end = memchr(s, 0, buffer_remaining(r));
    if (!end) return false;
    *out = xstrdup(s); buffer_skip(r, end - s + 1); return true;
}

static bool original9_count(struct buffer *r, int *value, int width)
{
    return struct_save_read_int(r, value) && *value >= 0
        && (size_t)*value <= buffer_remaining(r) / width;
}

static bool original9_type(struct buffer *r, enum ain_data_type *type)
{
    int first, second;
    if (!struct_save_read_int(r, &first) || !struct_save_read_int(r, &second) || first != second)
        return false;
    *type = first; return true;
}

static bool original9_parse(uint8_t *data, size_t len, struct gsave *s)
{
    struct buffer r; buffer_init(&r, data, len);
    int header, end, trailing, offsets[5], counts[5];
    if (!original9_string(&r, &s->key) || strcmp(s->key, "serialize_struct")
        || !struct_save_read_int(&r, &s->uk1) || s->uk1 != 1000
        || !struct_save_read_int(&r, &s->version) || s->version != 9
        || !struct_save_read_int(&r, &header) || header != 64
        || !struct_save_read_int(&r, &s->nr_ain_globals) || s->nr_ain_globals < 1) return false;
    for (int i = 0; i < 5; i++) {
        if (!struct_save_read_int(&r, &offsets[i]) || !struct_save_read_int(&r, &counts[i])
            || offsets[i] < 0 || (size_t)offsets[i] > len || counts[i] < 0
            || (size_t)counts[i] > len / 4 || (i && offsets[i] < offsets[i-1])) return false;
    }
    if (!struct_save_read_int(&r, &end) || end != len || !struct_save_read_int(&r, &trailing)
        || trailing || !original9_string(&r, &s->group) || strcmp(s->group, s->key)
        || r.index != offsets[0]) return false;
    s->nr_records=counts[0]; s->nr_globals=counts[1]; s->nr_strings=counts[2];
    s->nr_arrays=counts[3]; s->nr_keyvals=counts[4];
    if (s->nr_ain_globals > s->nr_globals) return false;
    s->records=xcalloc(s->nr_records,sizeof(*s->records));
    r.size=offsets[1];
    for (int i=0;i<s->nr_records;i++) {
        struct gsave_record *p=&s->records[i];
        if (!struct_save_read_int(&r,&p->struct_index) || p->struct_index < -1
            || !original9_count(&r,&p->nr_indices,4)) return false;
        p->indices=xcalloc(p->nr_indices,sizeof(*p->indices));
        for(int j=0;j<p->nr_indices;j++)
            if(!struct_save_read_int(&r,&p->indices[j]) || p->indices[j]<0
                || p->indices[j]>=(p->struct_index<0?s->nr_globals:s->nr_keyvals)) return false;
    }
    if(r.index!=r.size) return false;
    r.size=offsets[2];s->globals=xcalloc(s->nr_globals,sizeof(*s->globals));
    for(int i=0;i<s->nr_globals;i++)
        if(!original9_type(&r,&s->globals[i].type) || !struct_save_read_int(&r,&s->globals[i].value)
            || !original9_string(&r,&s->globals[i].name)
            || !struct_save_read_int(&r,&s->globals[i].unknown)) return false;
    if(r.index!=r.size) return false;
    r.size=offsets[3];s->strings=xcalloc(s->nr_strings,sizeof(*s->strings));
    for(int i=0;i<s->nr_strings;i++){
        char *v=NULL;if(!original9_string(&r,&v))return false;
        s->strings[i]=cstr_to_string(v);free(v);
    }
    if(r.index!=r.size) return false;
    r.size=offsets[4];s->arrays=xcalloc(s->nr_arrays,sizeof(*s->arrays));
    for(int i=0;i<s->nr_arrays;i++){
        struct gsave_array *a=&s->arrays[i];
        if(!struct_save_read_int(&r,&a->rank) || (a->rank!=-1 && a->rank!=1))return false;
        if(a->rank==1){
            a->dimensions=xcalloc(1,sizeof(*a->dimensions));
            if(!original9_count(&r,&a->dimensions[0],4))return false;
        }
        if(!struct_save_read_int(&r,&a->nr_flat_arrays) || a->nr_flat_arrays!=(a->rank==1))return false;
        a->flat_arrays=xcalloc(a->nr_flat_arrays,sizeof(*a->flat_arrays));
        for(int j=0;j<a->nr_flat_arrays;j++){
            struct gsave_flat_array *f=&a->flat_arrays[j];
            if(!original9_count(&r,&f->nr_values,4) || f->nr_values!=a->dimensions[0]
                || !struct_save_read_int(&r,(int*)&f->type))return false;
            f->values=xcalloc(f->nr_values,sizeof(*f->values));
            for(int k=0;k<f->nr_values;k++){
                f->values[k].type=f->type;
                if(!struct_save_read_int(&r,&f->values[k].value))return false;
            }
        }
    }
    if(r.index!=r.size) return false;
    r.size=len;s->keyvals=xcalloc(s->nr_keyvals,sizeof(*s->keyvals));
    for(int i=0;i<s->nr_keyvals;i++)
        if(!struct_save_read_int(&r,&s->keyvals[i].value))return false;
    if(!original9_count(&r,&s->nr_struct_defs,5))return false;
    s->struct_defs=xcalloc(s->nr_struct_defs,sizeof(*s->struct_defs));
    for(int i=0;i<s->nr_struct_defs;i++){
        struct gsave_struct_def *d=&s->struct_defs[i];
        if(!original9_string(&r,&d->name) || !original9_count(&r,&d->nr_fields,9))return false;
        d->fields=xcalloc(d->nr_fields,sizeof(*d->fields));
        for(int j=0;j<d->nr_fields;j++)
            if(!original9_type(&r,&d->fields[j].type) || !original9_string(&r,&d->fields[j].name))return false;
    }
    return !buffer_remaining(&r);
}

struct original9_import { struct gsave *save; struct sg_graph *graph; int *records, *arrays, *strings; };

static int original9_node(struct sg_graph *g, int kind, struct page *p)
{
    if(g->count>=STRUCT_SAVE_MAX/16)return -1;
    if(g->count==g->capacity){
        g->capacity=g->capacity?g->capacity*2:64;
        g->nodes=xrealloc(g->nodes,g->capacity*sizeof(*g->nodes));
    }
    int id=g->count++;g->nodes[id]=(struct sg_node){.kind=kind,.page=p};
    if(p)g->nodes[id].tags=xcalloc(p->nr_vars,1);
    return id;
}

static bool original9_value(struct original9_import *c, const struct ain_type *decl, int value, int live, int *out, int depth)
{
    const struct ain_type *t=sg_unwrap(decl);
    struct gsave *s=c->save;struct sg_graph *g=c->graph;
    if(!t || depth>64)return false;
    if(struct_save_scalar(t->data) || t->data==AIN_FUNC_TYPE){*out=value;return true;}
    if(t->data==AIN_STRING){
        if(value==GSAVE7_EMPTY_STRING){
            int id=original9_node(g,SG_STRING,NULL);if(id<0)return false;
            g->nodes[id].string=string_ref(&EMPTY_STRING);*out=id;return true;
        }
        if(value<0 || value>=s->nr_strings)return false;
        if(c->strings[value]<0){
            int id=original9_node(g,SG_STRING,NULL);if(id<0)return false;
            g->nodes[id].string=string_ref(s->strings[value]);c->strings[value]=id;
        }
        *out=c->strings[value];return true;
    }
    if(t->data==AIN_STRUCT){
        if(value==-1){*out=-1;return true;}
        if(value<0 || value>=s->nr_records)return false;
        struct gsave_record *r=&s->records[value];
        if(r->struct_index<0 || r->struct_index>=s->nr_struct_defs || t->struc<0 || t->struc>=ain->nr_structures)return false;
        struct gsave_struct_def *d=&s->struct_defs[r->struct_index];
        struct ain_struct *st=&ain->structures[t->struc];
        if(strcmp(d->name,st->name) || r->nr_indices!=d->nr_fields || d->nr_fields!=st->nr_members)return false;
        if(c->records[value]>=0){*out=c->records[value];return g->nodes[*out].page->index==t->struc;}
        struct page *p=alloc_page(STRUCT_PAGE,t->struc,st->nr_members);
        int id=original9_node(g,SG_STRUCT,p);if(id<0){free_page(p);return false;}
        c->records[value]=id;
        struct page *template=page_index_valid(live)?heap_get_page(live):NULL;
        if(template && (template->type!=STRUCT_PAGE || template->index!=t->struc))template=NULL;
        for(int i=0;i<d->nr_fields;i++){
            int member=struct_member_index(st,d->fields[i].name);
            if(member!=i || st->members[member].type.data!=d->fields[i].type)return false;
            int old=template?template->values[member].i:-1;
            if(!strcmp(d->fields[i].name,"<vtable>")){
                if(!template || !page_index_valid(old))return false;
                int begin=g->count, node=sg_add(g,old);if(node<0)return false;
                for(int j=begin;j<g->count;j++)if(g->nodes[j].page){
                    struct sg_context context={g,j};
                    if(!sg_walk(heap_get_page(g->nodes[j].slot),sg_capture_value,&context))return false;
                }
                p->values[member].i=node;
            }else if(!original9_value(c,&st->members[member].type,s->keyvals[r->indices[i]].value,old,&p->values[member].i,depth+1))return false;
        }
        if(!sg_walk(p,sg_live_tags,g->nodes[id].tags))return false;
        *out=id;return true;
    }
    if(t->data!=AIN_ARRAY || value<0 || value>=s->nr_arrays)return false;
    struct gsave_array *a=&s->arrays[value];const struct ain_type *e=sg_unwrap(t->array_type);
    if(!e || t->rank>1)return false;
    if(c->arrays[value]>=0){*out=c->arrays[value];return true;}
    if(a->rank==-1){
        int id=original9_node(g,SG_NULL,NULL);if(id<0)return false;
        c->arrays[value]=id;*out=id;return true;
    }
    struct gsave_flat_array *flat=&a->flat_arrays[0];
    if(flat->type!=e->data || !(struct_save_scalar(e->data)||e->data==AIN_STRING||e->data==AIN_STRUCT))return false;
    int type=e->data==AIN_STRUCT?AIN_ARRAY_STRUCT:e->data==AIN_STRING?AIN_ARRAY_STRING:
        e->data==AIN_FLOAT?AIN_ARRAY_FLOAT:e->data==AIN_BOOL?AIN_ARRAY_BOOL:AIN_ARRAY_INT;
    struct page *p=alloc_page(ARRAY_PAGE,type,flat->nr_values);
    p->array.rank=1;p->array.elem_slots=1;p->array.struct_type=e->struc;
    p->array.struct_refs=t->array_type->data==AIN_WRAP;
    int id=original9_node(g,SG_ARRAY,p);if(id<0){free_page(p);return false;}
    c->arrays[value]=id;
    for(int i=0;i<p->nr_vars;i++)
        if(!original9_value(c,e,flat->values[i].value,-1,&p->values[i].i,depth+1))return false;
    if(!sg_walk(p,sg_live_tags,g->nodes[id].tags))return false;
    *out=id;return true;
}

static bool original9_load(const char *path, const struct page *roots)
{
    enum savefile_error error;struct savefile *file=savefile_read(path,&error);
    if(!file)return false;
    struct gsave *s=xcalloc(1,sizeof(*s));struct sg_graph graph={.nr_roots=roots->nr_vars};
    bool ok=file->len<=STRUCT_SAVE_MAX && original9_parse(file->buf,file->len,s)
        && s->nr_ain_globals==roots->nr_vars;
    savefile_free(file);
    struct original9_import c={.save=s,.graph=&graph};
    if(ok){
        c.records=xmalloc(s->nr_records*sizeof(int));c.arrays=xmalloc(s->nr_arrays*sizeof(int));c.strings=xmalloc(s->nr_strings*sizeof(int));
        for(int i=0;i<s->nr_records;i++)c.records[i]=-1;
        for(int i=0;i<s->nr_arrays;i++)c.arrays[i]=-1;
        for(int i=0;i<s->nr_strings;i++)c.strings[i]=-1;
        graph.roots=xcalloc(graph.nr_roots,sizeof(int));graph.slots=xcalloc(heap_size,sizeof(int));
        for(int i=0;ok&&i<roots->nr_vars;i++){
            int live=roots->values[i].i;struct ain_type t={.data=AIN_STRUCT,.struc=heap_get_page(live)->index};
            ok=s->globals[i].type==AIN_STRUCT && original9_value(&c,&t,s->globals[i].value,live,&graph.roots[i],0);
        }
        for(int i=0;ok&&i<graph.count;i++){
            struct sg_context context={&graph,i};
            if(graph.nodes[i].page)ok=sg_walk(graph.nodes[i].page,sg_validate_value,&context);
        }
    }
    if(ok)sg_apply(&graph,roots);
    free(c.records);free(c.arrays);free(c.strings);sg_free(&graph);
    for(int i=0;s->arrays && i<s->nr_arrays;i++)
        if(!s->arrays[i].flat_arrays)s->arrays[i].nr_flat_arrays=0;
    for(int i=0;s->struct_defs && i<s->nr_struct_defs;i++)
        if(!s->struct_defs[i].fields)s->struct_defs[i].nr_fields=0;
    gsave_free(s);
    return ok;
}

bool import_replay_collection_seed(void)
{
    const char *seed_path = getenv("XSYSTEM4_REPLAY_UNLOCK_FILE");
    if (!seed_path || !*seed_path) return true;
    char *path = savedir_path("Collection.asd");
    char *marker = xmalloc(strlen(path) + sizeof(".replay-unlock-v1"));
    sprintf(marker, "%s.replay-unlock-v1", path);
    bool marked = file_exists(marker);
    // The game rewrites Collection.asd as replay progress changes. A one-time
    // marker must not prevent restoring the bundled all-unlocked catalogue
    // after such a write. The first pre-import copy remains the rollback point.

    off_t seed_size = file_size(seed_path);
    size_t size = 0;
    uint8_t *source = seed_size >= 8 && seed_size <= STRUCT_SAVE_MAX ? file_read(seed_path, &size) : NULL;
    if (!source || size != (size_t)seed_size || memcmp(source, "GD\x01\x01", 4)
            || LittleEndian_getDW(source, 4) > STRUCT_SAVE_MAX) {
        free(source); free(path); free(marker); return false;
    }
    enum savefile_error error;
    struct savefile *container = savefile_read(seed_path, &error);
    struct gsave *parsed = xcalloc(1, sizeof(*parsed));
    bool valid = container && original9_parse(container->buf, container->len, parsed)
        && parsed->nr_ain_globals == 1 && parsed->nr_globals > 0
        && parsed->globals[0].type == AIN_STRUCT;
    if (valid) {
        int id = parsed->globals[0].value;
        valid = id >= 0 && id < parsed->nr_records;
        if (valid) {
            int type = parsed->records[id].struct_index;
            valid = type >= 0 && type < parsed->nr_struct_defs
                && !strcmp(parsed->struct_defs[type].name, "Collection");
        }
    }
    // The parser may have stopped before allocating a counted array/definition.
    for (int i=0; parsed->arrays && i<parsed->nr_arrays; i++)
        if (!parsed->arrays[i].flat_arrays) parsed->arrays[i].nr_flat_arrays=0;
    for (int i=0; parsed->struct_defs && i<parsed->nr_struct_defs; i++)
        if (!parsed->struct_defs[i].fields) parsed->struct_defs[i].nr_fields=0;
    gsave_free(parsed);
    if (container) savefile_free(container);
    if (!valid) { free(source); free(path); free(marker); return false; }

    size_t old_size = 0;
    uint8_t *old = file_read(path, &old_size);
    bool same = old && old_size == size && !memcmp(old, source, size);
    free(old);
    bool ok = true;
    if (!same) {
        if (file_exists(path)) {
            char *backup = xmalloc(strlen(path) + sizeof(".before-replay-unlock.bak"));
            sprintf(backup, "%s.before-replay-unlock.bak", path);
            ok = file_exists(backup) || file_copy(path, backup);
            free(backup);
        }
        if (ok) ok = save_file_atomic(path, source, size);
        if (ok) NOTICE("Installed complete replay Collection.asd; previous file retained in .before-replay-unlock.bak");
    }
    if (ok && !marked) {
        static const char imported[] = "replay-unlock-v1\n";
        ok = save_file_atomic(marker, imported, sizeof(imported) - 1);
    }
    free(source); free(path); free(marker);
    return ok;
}

bool struct_save_file(const char *filename, const struct page *roots, bool save_folder, bool load)
{
	if (!*filename || !struct_save_valid_list(roots))
		return false;
	char *path = save_folder ? savedir_path(filename) : gamedir_path(filename);
	bool ok = true;
	if (!load) {
		struct buffer out = {0};
		ok = sg_write(&out, roots);
		if (!ok)
			WARNING("Cannot serialize structure graph: %s", display_utf0(path));
		ok = ok && out.index <= STRUCT_SAVE_MAX && struct_save_path_write(path, out.buf, out.index);
		free(out.buf);
		// CASConfigData serializes script settings, while native mixer gains
		// live outside that graph (the original engine persists them itself).
		// Snapshot only at the explicit settings-save boundary, not on fades.
		if (ok && save_folder && roots->nr_vars == 1) {
			struct page *root = heap_get_page(roots->values[0].i);
			if (root && root->type == STRUCT_PAGE &&
					!strcmp(ain->structures[root->index].name, "CASConfigData"))
				ok = mixer_save_preferences();
		}
	} else {
		off_t disk_size = file_size(path);
		size_t len = 0;
		uint8_t *data = disk_size > 0 && disk_size <= STRUCT_SAVE_MAX ? file_read(path, &len) : NULL;
		if (data && len >= 8 && !memcmp(data, "GD\x01\x01", 4)) {
			bool valid_size = LittleEndian_getDW(data, 4) <= STRUCT_SAVE_MAX;
			free(data);
			ok = valid_size && original9_load(path, roots);
			free(path);
			return ok;
		}
		struct buffer in;
		buffer_init(&in, data, len);
		if (data && buffer_check_bytes(&in, struct_graph_magic, sizeof(struct_graph_magic))) {
			struct sg_graph graph = {0};
			ok = sg_read(&in, &graph, roots);
			if (ok)
				sg_apply(&graph, roots);
			sg_free(&graph);
			free(data);
			free(path);
			return ok;
		}
		buffer_init(&in, data, len);
		int count;
		ok = data && len <= STRUCT_SAVE_MAX && buffer_check_bytes(&in, struct_save_magic, sizeof(struct_save_magic))
			&& struct_save_read_int(&in, &count) && count == roots->nr_vars;
		union vm_value *values = xcalloc(roots->nr_vars, sizeof(*values));
		int parsed = 0;
		while (ok && parsed < roots->nr_vars) {
			int dest = roots->values[parsed].i;
			ok = read_struct_value(&in, &values[parsed], AIN_STRUCT, heap_get_page(dest)->index, 0, 0);
			if (ok)
				parsed++;
		}
		ok = ok && !buffer_remaining(&in);
		// Apply only after the entire document validates. The destination's
		// embedded objects keep their identities and live callbacks.
		for (int i = 0; i < parsed; i++) {
			int src = values[i].i;
			if (ok)
				apply_struct_save(heap_get_page(roots->values[i].i), heap_get_page(src));
			exit_unref(src);
		}
		free(values);
		free(data);
	}
	free(path);
	return ok;
}

static char *struct_comment_path(const char *filename, bool save_folder)
{
	char *base = save_folder ? savedir_path(filename) : gamedir_path(filename);
	size_t n = strlen(base) + sizeof(".comment");
	base = xrealloc(base, n);
	strcat(base, ".comment");
	return base;
}

bool struct_save_comment(const char *filename, bool save_folder, const struct string *comment)
{
	if (!*filename)
		return false;
	char *path = struct_comment_path(filename, save_folder);
	bool ok = struct_save_path_write(path, comment->text, comment->size);
	free(path);
	return ok;
}

struct string *struct_load_comment(const char *filename, bool save_folder)
{
	if (!*filename)
		return NULL;
	char *path = struct_comment_path(filename, save_folder);
	off_t length = file_size(path);
	size_t size = 0;
	char *bytes = length > 0 && length <= STRUCT_SAVE_MAX ? file_read(path, &size) : NULL;
	free(path);
	struct string *result = bytes && size <= STRUCT_SAVE_MAX ? make_string(bytes, size)
		: length == 0 ? string_ref(&EMPTY_STRING) : NULL;
	free(bytes);
	return result;
}
