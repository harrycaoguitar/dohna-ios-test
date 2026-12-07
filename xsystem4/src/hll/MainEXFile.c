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

#include <string.h>

#include "system4/ain.h"
#include "system4/ex.h"
#include "system4/file.h"
#include "system4/string.h"

#include "xsystem4.h"
#include "hll.h"
#include "vm/heap.h"
#include "vm/page.h"
#include "iarray.h"

#include "system4/utfsjis.h"

static struct ex *ex;
static struct ex_value **handles = NULL;
static unsigned nr_handles = 0;
static struct ex_value *snapshot_base;
static uint64_t snapshot_fingerprint;

static uint64_t snapshot_hash(uint64_t hash, const void *data, size_t len)
{
	const uint8_t *bytes = data;
	for (size_t i = 0; i < len; i++)
		hash = (hash ^ bytes[i]) * UINT64_C(1099511628211);
	return hash;
}

static void snapshot_capture_base(void)
{
	snapshot_base = xcalloc(nr_handles, sizeof(*snapshot_base));
	snapshot_fingerprint = UINT64_C(14695981039346656037);
	// Bind deltas to the complete resource, including names and table schema.
	// Handle IDs alone cannot distinguish differently grouped scalar values.
	if (config.ex_path) {
		size_t size;
		uint8_t *image = file_read(config.ex_path, &size);
		if (!image)
			ERROR("Cannot fingerprint MainEX resource: %s", display_utf0(config.ex_path));
		snapshot_fingerprint = snapshot_hash(snapshot_fingerprint, image, size);
		free(image);
	}
	for (unsigned i = 0; i < ex->nr_blocks; i++)
		snapshot_fingerprint = snapshot_hash(snapshot_fingerprint, ex->blocks[i].name->text, ex->blocks[i].name->size + 1);
	for (unsigned i = 1; i < nr_handles; i++) {
		if (!handles[i])
			continue;
		snapshot_base[i] = *handles[i];
		snapshot_fingerprint = snapshot_hash(snapshot_fingerprint, &i, sizeof(i));
		snapshot_fingerprint = snapshot_hash(snapshot_fingerprint, &handles[i]->type, sizeof(handles[i]->type));
		if (handles[i]->type == EX_STRING) {
			snapshot_base[i].s = string_ref(handles[i]->s);
			snapshot_fingerprint = snapshot_hash(snapshot_fingerprint, handles[i]->s->text, handles[i]->s->size + 1);
		} else if (handles[i]->type == EX_INT || handles[i]->type == EX_FLOAT) {
			snapshot_fingerprint = snapshot_hash(snapshot_fingerprint, &handles[i]->i, sizeof(int32_t));
		}
	}
}

static bool MainEXFile_Save(struct page **data)
{
	if (!snapshot_base || (*data && ((*data)->type != ARRAY_PAGE ||
			(*data)->a_type != AIN_ARRAY_INT || (*data)->array.rank != 1 || (*data)->array.elem_slots > 1)))
		return false;
	struct iarray_writer w;
	iarray_init_writer(&w, "MXD");
	iarray_write(&w, 1);
	iarray_write(&w, (uint32_t)snapshot_fingerprint);
	iarray_write(&w, snapshot_fingerprint >> 32);
	iarray_write(&w, nr_handles);
	unsigned count_pos = iarray_writer_pos(&w), count = 0;
	iarray_write(&w, 0);
	for (unsigned i = 1; i < nr_handles; i++) {
		struct ex_value *v = handles[i], *base = &snapshot_base[i];
		if (!v || v->type != base->type) {
			iarray_free_writer(&w);
			return false;
		}
		bool scalar = v->type == EX_INT || v->type == EX_FLOAT;
		bool changed = scalar ? v->i != base->i
			: v->type == EX_STRING && strcmp(v->s->text, base->s->text);
		if (!changed)
			continue;
		iarray_write(&w, i);
		iarray_write(&w, v->type);
		if (scalar)
			iarray_write(&w, v->i);
		else
			iarray_write_string(&w, v->s);
		count++;
	}
	iarray_write_at(&w, count_pos, count);
	struct page *next = iarray_to_page(&w);
	iarray_free_writer(&w);
	if (*data) {
		delete_page_vars(*data);
		free_page(*data);
	}
	*data = next;
	return true;
}

static bool MainEXFile_Load(struct page **data)
{
	struct iarray_reader r;
	if (!snapshot_base || !*data || (*data)->type != ARRAY_PAGE || (*data)->a_type != AIN_ARRAY_INT ||
			(*data)->array.rank != 1 || (*data)->array.elem_slots > 1 ||
			!iarray_init_reader(&r, *data, "MXD") || iarray_read(&r) != 1)
		return false;
	uint64_t fingerprint = (uint32_t)iarray_read(&r);
	fingerprint |= (uint64_t)(uint32_t)iarray_read(&r) << 32;
	if (fingerprint != snapshot_fingerprint || (unsigned)iarray_read(&r) != nr_handles)
		return false;
	int count = iarray_read(&r);
	if (r.error || count < 0 || (unsigned)count >= nr_handles)
		return false;
	struct ex_value *pending = xcalloc(nr_handles, sizeof(*pending));
	bool ok = true;
	for (int i = 0; ok && i < count; i++) {
		int id = iarray_read(&r), type = iarray_read(&r);
		if (r.error || id <= 0 || (unsigned)id >= nr_handles || pending[id].type ||
				!handles[id] || type != snapshot_base[id].type ||
				(type != EX_INT && type != EX_FLOAT && type != EX_STRING)) {
			ok = false;
			break;
		}
		pending[id].type = type;
		if (type == EX_STRING) {
			pending[id].s = make_string("", 0);
			int ch;
			while (!r.error && (ch = iarray_read(&r))) {
				bool lead = SJIS_2BYTE((char)ch);
				bool pair = ch > 255 && ch <= 65535 && (ch & 255) && (ch >> 8) && lead;
				bool single = ch >= -128 && ch <= 255 && (ch & 255) && !lead;
				if (!pair && !single) {
					r.error = 1;
					break;
				}
				string_push_back(&pending[id].s, ch);
			}
		} else
			pending[id].i = iarray_read(&r);
		ok = !r.error;
	}
	ok = ok && !r.error && r.pos == r.size;
	if (ok) {
		// Tables/trees are immutable in this API; all scalar edits are deltas
		// against the resource loaded at startup, keeping handles stable.
		for (unsigned i = 1; i < nr_handles; i++) {
			struct ex_value *v = handles[i], *value = pending[i].type ? &pending[i] : &snapshot_base[i];
			if (v->type == EX_STRING) {
				free_string(v->s);
				v->s = string_ref(value->s);
			} else if (v->type == EX_INT || v->type == EX_FLOAT) {
				v->i = value->i;
			}
		}
	}
	for (unsigned i = 1; i < nr_handles; i++)
		if (pending[i].type == EX_STRING)
			free_string(pending[i].s);
	free(pending);
	return ok;
}

static int set_indices(struct ex_value *val, int id)
{
	val->id = id++;

	switch (val->type) {
	case EX_INT:
	case EX_FLOAT:
	case EX_STRING:
		break;
	case EX_TABLE:
		for (unsigned row = 0; row < val->t->nr_rows; row++) {
			for (unsigned col = 0; col < val->t->nr_columns; col++) {
				id = set_indices(&val->t->rows[row][col], id);
			}
		}
		break;
	case EX_LIST:
		for (unsigned i = 0; i < val->list->nr_items; i++) {
			id = set_indices(&val->list->items[i].value, id);
		}
		break;
	case EX_TREE:
		if (val->tree->is_leaf) {
			id = set_indices(&val->tree->leaf.value, id);
		} else {
			for (unsigned i = 0; i < val->tree->nr_children; i++) {
				id = set_indices(&val->tree->_children[i], id);
			}
		}
		break;
	}

	return id;
}

static void map_handles(struct ex_value *val)
{
	handles[val->id] = val;

	switch (val->type) {
	case EX_INT:
	case EX_FLOAT:
	case EX_STRING:
		break;
	case EX_TABLE:
		for (unsigned row = 0; row < val->t->nr_rows; row++) {
			for (unsigned col = 0; col < val->t->nr_columns; col++) {
				map_handles(&val->t->rows[row][col]);
			}
		}
		break;
	case EX_LIST:
		for (unsigned i = 0; i < val->list->nr_items; i++) {
			map_handles(&val->list->items[i].value);
		}
		break;
	case EX_TREE:
		if (val->tree->is_leaf) {
			map_handles(&val->tree->leaf.value);
		} else {
			for (unsigned i = 0; i < val->tree->nr_children; i++) {
				map_handles(&val->tree->_children[i]);
			}
		}
		break;
	}
}

static void MainEXFile_ModuleInit(void)
{
	// load .ex file
	if (!config.ex_path || !(ex = ex_read_file(config.ex_path)))
		ERROR("Failed to load .ex file: %s", display_utf0(config.ex_path));

	// assign IDs to each ex_value
	int id = 1;
	for (unsigned i = 0; i <  ex->nr_blocks; i++) {
		id = set_indices(&ex->blocks[i].val, id);
	}

	// create index mapping IDs to ex_values
	nr_handles = id;
	handles = xcalloc(nr_handles, sizeof(struct ex_value*));
	for (unsigned i = 0; i < ex->nr_blocks; i++) {
		map_handles(&ex->blocks[i].val);
	}
	snapshot_capture_base();
}

static void MainEXFile_ModuleFini(void)
{
	if (snapshot_base) {
		for (unsigned i = 1; i < nr_handles; i++)
			if (snapshot_base[i].type == EX_STRING)
				free_string(snapshot_base[i].s);
		free(snapshot_base);
		snapshot_base = NULL;
	}
	ex_free(ex);
	ex = NULL;
	free(handles);
	handles = NULL;
	nr_handles = 0;
}

HLL_WARN_UNIMPLEMENTED(false, bool, MainEXFile, ReloadDebugEXFile, void);

/*
 * Get handle for top-level value.
 */
static int MainEXFile_Handle(struct string *name)
{
	struct ex_value *v = ex_get(ex, name->text);
	return v ? v->id : 0;
}

static struct ex_table *handle_to_table(int handle)
{
	if (handle <= 0 || (unsigned)handle >= nr_handles)
		return NULL;
	if (handles[handle]->type != EX_TABLE) {
		WARNING("Value is not a table");
		return NULL;
	}
	return handles[handle]->t;
}

static struct ex_list *handle_to_list(int handle)
{
	if (handle <= 0 || (unsigned)handle >= nr_handles)
		return NULL;
	if (handles[handle]->type != EX_LIST) {
		WARNING("Value is not a list");
		return NULL;
	}
	return handles[handle]->list;
}

static int MainEXFile_AHandle(int handle, int index)
{
	struct ex_list *list = handle_to_list(handle);
	if (!list)
		return 0;
	struct ex_value *v = ex_list_get(list, index);
	return v ? v->id : 0;
}

static int MainEXFile_A2Handle(int handle, int row, int col)
{
	struct ex_table *t = handle_to_table(handle);
	if (!t)
		return 0;
	struct ex_value *v = ex_table_get(t, row, col);
	return v ? v->id : 0;
}

static int MainEXFile_IA2Handle(int handle, int key, struct string *format_name)
{
	struct ex_table *t = handle_to_table(handle);
	if (!t)
		return 0;
	int row = ex_row_at_int_key(t, key);
	if (row < 0)
		return 0;
	int col = ex_col_from_name(t, format_name->text);
	if (col < 0)
		return 0;
	return t->rows[row][col].id;
}

static int MainEXFile_SA2Handle(int handle, struct string *key, struct string *format_name)
{
	struct ex_table *t = handle_to_table(handle);
	if (!t)
		return 0;
	int row = ex_row_at_string_key(t, key->text);
	if (row < 0)
		return 0;
	int col = ex_col_from_name(t, format_name->text);
	if (col < 0)
		return 0;
	return t->rows[row][col].id;
}

static int MainEXFile_RA2Handle(int handle, int row, struct string *format_name)
{
	struct ex_table *t = handle_to_table(handle);
	if (!t)
		return 0;
	if (row < 0 || (unsigned)row >= t->nr_rows)
		return 0;
	int col = ex_col_from_name(t, format_name->text);
	if (col < 0)
		return 0;
	return t->rows[row][col].id;
}

static int MainEXFile_Row(int handle)
{
	struct ex_table *t = handle_to_table(handle);
	return t ? t->nr_rows : 0;
}

static int MainEXFile_Col(int handle)
{
	if (handle > 0 && (unsigned)handle < nr_handles &&
	    handles[handle]->type == EX_LIST)
		return handles[handle]->list->nr_items;
	struct ex_table *t = handle_to_table(handle);
	return t ? t->nr_columns : 0;
}

static int MainEXFile_Type(int handle)
{
	if (handle <= 0 || (unsigned)handle >= nr_handles)
		return 0;
	return handles[handle]->type;
}

static int MainEXFile_AType(int handle, int index)
{
	struct ex_list *list = handle_to_list(handle);
	if (!list)
		return 0;
	struct ex_value *v = ex_list_get(list, index);
	return v ? v->type : 0;
}

static int MainEXFile_A2Type(int handle, int row, int col)
{
	struct ex_table *t = handle_to_table(handle);
	if (!t)
		return 0;
	struct ex_value *v = ex_table_get(t, row, col);
	return v ? v->type : 0;
}

static int MainEXFile_IA2Type(int handle, int key, struct string *format_name)
{
	struct ex_table *t = handle_to_table(handle);
	if (!t)
		return 0;
	int row = ex_row_at_int_key(t, key);
	if (row < 0)
		return 0;
	int col = ex_col_from_name(t, format_name->text);
	if (col < 0)
		return 0;
	return t->rows[row][col].type;
}

static int MainEXFile_SA2Type(int handle, struct string *key, struct string *format_name)
{
	struct ex_table *t = handle_to_table(handle);
	if (!t)
		return 0;
	int row = ex_row_at_string_key(t, key->text);
	if (row < 0)
		return 0;
	int col = ex_col_from_name(t, format_name->text);
	if (col < 0)
		return 0;
	return t->rows[row][col].type;
}

static int MainEXFile_RA2Type(int handle, int row, struct string *format_name)
{
	struct ex_table *t = handle_to_table(handle);
	if (!t)
		return 0;
	if (row < 0 || (unsigned)row >= t->nr_rows)
		return 0;
	int col = ex_col_from_name(t, format_name->text);
	if (col < 0)
		return 0;
	return t->rows[row][col].type;
}

static bool MainEXFile_Exists(int handle)
{
	if (handle <= 0 || (unsigned)handle >= nr_handles)
		return false;
	return true;
}

static bool MainEXFile_AExists(int handle, int index)
{
	struct ex_list *list = handle_to_list(handle);
	if (!list)
		return false;
	return !!ex_list_get(list, index);
}

static bool MainEXFile_A2Exists(int handle, int row, int col)
{
	struct ex_table *t = handle_to_table(handle);
	if (!t)
		return false;
	return !!ex_table_get(t, row, col);
}

static bool MainEXFile_IA2Exists(int handle, int key, struct string *format_name)
{
	struct ex_table *t = handle_to_table(handle);
	if (!t)
		return 0;
	int row = ex_row_at_int_key(t, key);
	if (row < 0)
		return 0;
	return ex_col_from_name(t, format_name->text) >= 0;
}

static bool MainEXFile_SA2Exists(int handle, struct string *key, struct string *format_name)
{
	struct ex_table *t = handle_to_table(handle);
	if (!t)
		return 0;
	int row = ex_row_at_string_key(t, key->text);
	if (row < 0)
		return 0;
	return ex_col_from_name(t, format_name->text) >= 0;
}

static bool MainEXFile_RA2Exists(int handle, int row, struct string *format_name)
{
	struct ex_table *t = handle_to_table(handle);
	if (!t)
		return 0;
	if (row < 0 || (unsigned)row >= t->nr_rows)
		return 0;
	return ex_col_from_name(t, format_name->text) >= 0;
}

static bool MainEXFile_Int(int handle, int *data)
{
	if (handle <= 0 || (unsigned)handle >= nr_handles)
		return 0;
	if (handles[handle]->type != EX_INT) {
		WARNING("Value is not an integer");
		return 0;
	}

	*data = handles[handle]->i;
	return 1;
}

static bool MainEXFile_Float(int handle, float *data)
{
	if (handle <= 0 || (unsigned)handle >= nr_handles)
		return 0;
	if (handles[handle]->type != EX_FLOAT) {
		WARNING("Value is not a float");
		return 0;
	}

	*data = handles[handle]->f;
	return 1;
}

static bool MainEXFile_String(int handle, struct string **data)
{
	if (handle <= 0 || (unsigned)handle >= nr_handles)
		return 0;
	if (handles[handle]->type != EX_STRING) {
		WARNING("Value is not a string");
		return 0;
	}

	*data = string_ref(handles[handle]->s);
	return 1;
}

static bool MainEXFile_AInt(int handle, int index, int *data)
{
	struct ex_list *list = handle_to_list(handle);
	if (!list)
		return 0;

	struct ex_value *v = ex_list_get(list, index);
	if (!v)
		return 0;
	if (v->type != EX_INT) {
		WARNING("Value is not an integer");
		return 0;
	}

	*data = v->i;
	return 1;
}

static bool MainEXFile_AFloat(int handle, int index, float *data)
{
	struct ex_list *list = handle_to_list(handle);
	if (!list)
		return 0;

	struct ex_value *v = ex_list_get(list, index);
	if (!v)
		return 0;
	if (v->type != EX_FLOAT) {
		WARNING("Value is not a float");
		return 0;
	}

	*data = v->f;
	return 1;
}

static bool MainEXFile_AString(int handle, int index, struct string **data)
{
	struct ex_list *list = handle_to_list(handle);
	if (!list)
		return 0;

	struct ex_value *v = ex_list_get(list, index);
	if (!v)
		return 0;
	if (v->type != EX_STRING) {
		WARNING("Value is not a string");
		return 0;
	}

	*data = string_ref(v->s);
	return 1;
}

static bool MainEXFile_A2Int(int handle, int row, int col, int *data)
{
	struct ex_table *t = handle_to_table(handle);
	if (!t)
		return 0;

	struct ex_value *v = ex_table_get(t, row, col);
	if (!v)
		return 0;
	if (v->type != EX_INT) {
		WARNING("Value is not an integer");
		return 0;
	}

	*data = v->i;
	return 1;
}

static bool MainEXFile_A2Float(int handle, int row, int col, float *data)
{
	struct ex_table *t = handle_to_table(handle);
	if (!t)
		return 0;

	struct ex_value *v = ex_table_get(t, row, col);
	if (!v)
		return 0;
	if (v->type != EX_FLOAT) {
		WARNING("Value is not a float");
		return 0;
	}

	*data = v->f;
	return 1;
}

static bool MainEXFile_A2String(int handle, int row, int col, struct string **data)
{
	struct ex_table *t = handle_to_table(handle);
	if (!t)
		return 0;

	struct ex_value *v = ex_table_get(t, row, col);
	if (!v)
		return 0;
	if (v->type != EX_STRING) {
		WARNING("Value is not a string");
		return 0;
	}

	*data = string_ref(v->s);
	return 1;
}

static int MainEXFile_GetRowAtIntKey(int handle, int key)
{
	struct ex_table *t = handle_to_table(handle);
	if (!t)
		return -1;
	return ex_row_at_int_key(t, key);
}

static int MainEXFile_GetRowAtStringKey(int handle, struct string *key)
{
	struct ex_table *t = handle_to_table(handle);
	if (!t)
		return -1;
	return ex_row_at_string_key(t, key->text);
}

static bool MainEXFile_IA2Int(int handle, int key, struct string *format_name, int *data)
{
	int v_handle = MainEXFile_IA2Handle(handle, key, format_name);
	if (v_handle <= 0)
		return false;
	return MainEXFile_Int(v_handle, data);
}

static bool MainEXFile_IA2Float(int handle, int key, struct string *format_name, float *data)
{
	int v_handle = MainEXFile_IA2Handle(handle, key, format_name);
	if (v_handle <= 0)
		return false;
	return MainEXFile_Float(v_handle, data);
}

static bool MainEXFile_IA2String(int handle, int key, struct string *format_name, struct string **data)
{
	int v_handle = MainEXFile_IA2Handle(handle, key, format_name);
	if (v_handle <= 0)
		return false;
	return MainEXFile_String(v_handle, data);
}

static bool MainEXFile_SA2Int(int handle, struct string *key, struct string *format_name, int *data)
{
	int v_handle = MainEXFile_SA2Handle(handle, key, format_name);
	if (v_handle <= 0)
		return false;
	return MainEXFile_Int(v_handle, data);
}

static bool MainEXFile_SA2Float(int handle, struct string *key, struct string *format_name, float *data)
{
	int v_handle = MainEXFile_SA2Handle(handle, key, format_name);
	if (v_handle <= 0)
		return false;
	return MainEXFile_Float(v_handle, data);
}

static bool MainEXFile_SA2String(int handle, struct string *key, struct string *format_name, struct string **data)
{
	int v_handle = MainEXFile_SA2Handle(handle, key, format_name);
	if (v_handle <= 0)
		return false;
	return MainEXFile_String(v_handle, data);
}

static bool MainEXFile_RA2Int(int handle, int row, struct string *format_name, int *data)
{
	int v_handle = MainEXFile_RA2Handle(handle, row, format_name);
	if (v_handle <= 0)
		return false;
	return MainEXFile_Int(v_handle, data);
}

static bool MainEXFile_RA2Float(int handle, int row, struct string *format_name, float *data)
{
	int v_handle = MainEXFile_RA2Handle(handle, row, format_name);
	if (v_handle <= 0)
		return false;
	return MainEXFile_Float(v_handle, data);
}

static bool MainEXFile_RA2String(int handle, int row, struct string *format_name, struct string **data)
{
	int v_handle = MainEXFile_RA2Handle(handle, row, format_name);
	if (v_handle <= 0)
		return false;
	return MainEXFile_String(v_handle, data);
}

static int MainEXFile_GetNodeNameCount(struct string *tree_path)
{
	struct ex_value *v = ex_get(ex, tree_path->text);
	if (!v || v->type != EX_TREE || v->tree->is_leaf)
		return 0;

	int count = 0;
	for (unsigned i = 0; i < v->tree->nr_children; i++) {
		if (!v->tree->children[i].is_leaf)
			count++;
	}
	return count;
}

static int MainEXFile_GetEXNameCount(struct string *tree_path)
{
	struct ex_value *v = ex_get(ex, tree_path->text);
	if (!v || v->type != EX_TREE || v->tree->is_leaf)
		return 0;

	int count = 0;
	for (unsigned i = 0; i < v->tree->nr_children; i++) {
		if (v->tree->children[i].is_leaf)
			count++;
	}
	return count;
}

static bool MainEXFile_GetNodeName(struct string *tree_path, int index, struct string **node_name)
{
	struct ex_value *v = ex_get(ex, tree_path->text);
	if (!v || v->type != EX_TREE || v->tree->is_leaf)
		return false;
	if (index < 0 || (unsigned)index >= v->tree->nr_children)
		return false;

	for (unsigned i = 0, count = 0; i < v->tree->nr_children; i++) {
		if (v->tree->children[i].is_leaf)
			continue;
		if (count == (unsigned)index) {
			*node_name = string_ref(v->tree->children[i].name);
			return true;
		}
		count++;
	}

	return false;
}

static bool MainEXFile_GetEXName(struct string *tree_path, int index, struct string **ex_name)
{
	struct ex_value *v = ex_get(ex, tree_path->text);
	if (!v || v->type != EX_TREE || v->tree->is_leaf)
		return false;
	if (index < 0 || (unsigned)index >= v->tree->nr_children)
		return false;

	for (unsigned i = 0, count = 0; i < v->tree->nr_children; i++) {
		if (!v->tree->children[i].is_leaf)
			continue;
		if (count == (unsigned)index) {
			*ex_name = string_ref(v->tree->children[i].leaf.name);
			return true;
		}
		count++;
	}

	return false;
}

// Some games pass an EX name instead of a handle.
#define MAIN_EX_NAME_FUNCTIONS(X) \
	X(int, Row, (struct string *name), (MainEXFile_Handle(name))) \
	X(int, Col, (struct string *name), (MainEXFile_Handle(name))) \
	X(int, Type, (struct string *name), (MainEXFile_Handle(name))) \
	X(int, AType, (struct string *name, int index), (MainEXFile_Handle(name), index)) \
	X(int, A2Type, (struct string *name, int row, int col), (MainEXFile_Handle(name), row, col)) \
	X(int, IA2Type, (struct string *name, int key, struct string *format), (MainEXFile_Handle(name), key, format)) \
	X(int, SA2Type, (struct string *name, struct string *key, struct string *format), (MainEXFile_Handle(name), key, format)) \
	X(int, RA2Type, (struct string *name, int row, struct string *format), (MainEXFile_Handle(name), row, format)) \
	X(bool, Exists, (struct string *name), (MainEXFile_Handle(name))) \
	X(bool, AExists, (struct string *name, int index), (MainEXFile_Handle(name), index)) \
	X(bool, A2Exists, (struct string *name, int row, int col), (MainEXFile_Handle(name), row, col)) \
	X(bool, IA2Exists, (struct string *name, int key, struct string *format), (MainEXFile_Handle(name), key, format)) \
	X(bool, SA2Exists, (struct string *name, struct string *key, struct string *format), (MainEXFile_Handle(name), key, format)) \
	X(bool, RA2Exists, (struct string *name, int row, struct string *format), (MainEXFile_Handle(name), row, format)) \
	X(bool, Int, (struct string *name, int *data), (MainEXFile_Handle(name), data)) \
	X(bool, Float, (struct string *name, float *data), (MainEXFile_Handle(name), data)) \
	X(bool, String, (struct string *name, struct string **data), (MainEXFile_Handle(name), data)) \
	X(bool, AInt, (struct string *name, int index, int *data), (MainEXFile_Handle(name), index, data)) \
	X(bool, AFloat, (struct string *name, int index, float *data), (MainEXFile_Handle(name), index, data)) \
	X(bool, AString, (struct string *name, int index, struct string **data), (MainEXFile_Handle(name), index, data)) \
	X(bool, A2Int, (struct string *name, int row, int col, int *data), (MainEXFile_Handle(name), row, col, data)) \
	X(bool, A2Float, (struct string *name, int row, int col, float *data), (MainEXFile_Handle(name), row, col, data)) \
	X(bool, A2String, (struct string *name, int row, int col, struct string **data), (MainEXFile_Handle(name), row, col, data)) \
	X(int, GetRowAtIntKey, (struct string *name, int key), (MainEXFile_Handle(name), key)) \
	X(int, GetRowAtStringKey, (struct string *name, struct string *key), (MainEXFile_Handle(name), key)) \
	X(bool, IA2Int, (struct string *name, int key, struct string *format, int *data), (MainEXFile_Handle(name), key, format, data)) \
	X(bool, IA2Float, (struct string *name, int key, struct string *format, float *data), (MainEXFile_Handle(name), key, format, data)) \
	X(bool, IA2String, (struct string *name, int key, struct string *format, struct string **data), (MainEXFile_Handle(name), key, format, data)) \
	X(bool, SA2Int, (struct string *name, struct string *key, struct string *format, int *data), (MainEXFile_Handle(name), key, format, data)) \
	X(bool, SA2Float, (struct string *name, struct string *key, struct string *format, float *data), (MainEXFile_Handle(name), key, format, data)) \
	X(bool, SA2String, (struct string *name, struct string *key, struct string *format, struct string **data), (MainEXFile_Handle(name), key, format, data)) \
	X(bool, RA2Int, (struct string *name, int row, struct string *format, int *data), (MainEXFile_Handle(name), row, format, data)) \
	X(bool, RA2Float, (struct string *name, int row, struct string *format, float *data), (MainEXFile_Handle(name), row, format, data)) \
	X(bool, RA2String, (struct string *name, int row, struct string *format, struct string **data), (MainEXFile_Handle(name), row, format, data))

#define DEFINE_NAME_WRAPPER(ret, name, params, args) \
	static ret MainEXFile_Name_##name params { return MainEXFile_##name args; }
MAIN_EX_NAME_FUNCTIONS(DEFINE_NAME_WRAPPER)
#undef DEFINE_NAME_WRAPPER

static void MainEXFile_PreLink(void);
static int MainEXFile_V43_GetColAtFormatName(struct string *name, struct string *format, int id);
static bool MainEXFile_V43_GetNodeNameList(struct string *path, struct page **list, int id);
static bool MainEXFile_V43_GetEXNameList(struct string *path, struct page **list, int id);
static bool MainEXFile_V43_GetFormatNameList(struct string *name, struct page **list, int id);

HLL_LIBRARY(MainEXFile,
	    HLL_EXPORT(_PreLink, MainEXFile_PreLink),
	    HLL_EXPORT(_ModuleInit, MainEXFile_ModuleInit),
	    HLL_EXPORT(_ModuleFini, MainEXFile_ModuleFini),
	    HLL_EXPORT(Save, MainEXFile_Save),
	    HLL_EXPORT(Load, MainEXFile_Load),
	    HLL_EXPORT(ReloadDebugEXFile, MainEXFile_ReloadDebugEXFile),
	    HLL_EXPORT(Handle, MainEXFile_Handle),
	    HLL_EXPORT(AHandle, MainEXFile_AHandle),
	    HLL_EXPORT(A2Handle, MainEXFile_A2Handle),
	    HLL_EXPORT(IA2Handle, MainEXFile_IA2Handle),
	    HLL_EXPORT(SA2Handle, MainEXFile_SA2Handle),
	    HLL_EXPORT(RA2Handle, MainEXFile_RA2Handle),
	    HLL_EXPORT(Row, MainEXFile_Row),
	    HLL_EXPORT(Col, MainEXFile_Col),
	    HLL_EXPORT(Type, MainEXFile_Type),
	    HLL_EXPORT(AType, MainEXFile_AType),
	    HLL_EXPORT(A2Type, MainEXFile_A2Type),
	    HLL_EXPORT(IA2Type, MainEXFile_IA2Type),
	    HLL_EXPORT(SA2Type, MainEXFile_SA2Type),
	    HLL_EXPORT(RA2Type, MainEXFile_RA2Type),
	    HLL_EXPORT(Exists, MainEXFile_Exists),
	    HLL_EXPORT(AExists, MainEXFile_AExists),
	    HLL_EXPORT(A2Exists, MainEXFile_A2Exists),
	    HLL_EXPORT(IA2Exists, MainEXFile_IA2Exists),
	    HLL_EXPORT(SA2Exists, MainEXFile_SA2Exists),
	    HLL_EXPORT(RA2Exists, MainEXFile_RA2Exists),
	    HLL_EXPORT(Int, MainEXFile_Int),
	    HLL_EXPORT(Float, MainEXFile_Float),
	    HLL_EXPORT(String, MainEXFile_String),
	    HLL_EXPORT(AInt, MainEXFile_AInt),
	    HLL_EXPORT(AFloat, MainEXFile_AFloat),
	    HLL_EXPORT(AString, MainEXFile_AString),
	    HLL_EXPORT(A2Int, MainEXFile_A2Int),
	    HLL_EXPORT(A2Float, MainEXFile_A2Float),
	    HLL_EXPORT(A2String, MainEXFile_A2String),
	    HLL_EXPORT(GetRowAtIntKey, MainEXFile_GetRowAtIntKey),
	    HLL_EXPORT(GetRowAtStringKey, MainEXFile_GetRowAtStringKey),
	    HLL_EXPORT(GetColAtFormatName, MainEXFile_V43_GetColAtFormatName),
	    HLL_EXPORT(IA2Int, MainEXFile_IA2Int),
	    HLL_EXPORT(IA2Float, MainEXFile_IA2Float),
	    HLL_EXPORT(IA2String, MainEXFile_IA2String),
	    HLL_EXPORT(SA2Int, MainEXFile_SA2Int),
	    HLL_EXPORT(SA2Float, MainEXFile_SA2Float),
	    HLL_EXPORT(SA2String, MainEXFile_SA2String),
	    HLL_EXPORT(RA2Int, MainEXFile_RA2Int),
	    HLL_EXPORT(RA2Float, MainEXFile_RA2Float),
	    HLL_EXPORT(RA2String, MainEXFile_RA2String),
	    HLL_EXPORT(GetNodeNameCount, MainEXFile_GetNodeNameCount),
	    HLL_EXPORT(GetEXNameCount, MainEXFile_GetEXNameCount),
	    HLL_EXPORT(GetNodeName, MainEXFile_GetNodeName),
	    HLL_EXPORT(GetEXName, MainEXFile_GetEXName),
	    HLL_EXPORT(GetNodeNameList, MainEXFile_V43_GetNodeNameList),
	    HLL_EXPORT(GetEXNameList, MainEXFile_V43_GetEXNameList),
	    HLL_EXPORT(GetFormatNameList, MainEXFile_V43_GetFormatNameList));

static int MainEXFile_V43_Row(struct string *name, int id) { (void)id; return MainEXFile_Row(MainEXFile_Handle(name)); }
static int MainEXFile_V43_Col(struct string *name, int id) { (void)id; return MainEXFile_Col(MainEXFile_Handle(name)); }
static int MainEXFile_V43_Type(struct string *name, int id) { (void)id; return MainEXFile_Type(MainEXFile_Handle(name)); }
static int MainEXFile_V43_AType(struct string *name, int index, int id) { (void)id; return MainEXFile_AType(MainEXFile_Handle(name), index); }
static int MainEXFile_V43_A2Type(struct string *name, int row, int col, int id) { (void)id; return MainEXFile_A2Type(MainEXFile_Handle(name), row, col); }
static bool MainEXFile_V43_Exists(struct string *name, int id) { (void)id; return MainEXFile_Exists(MainEXFile_Handle(name)); }
static bool MainEXFile_V43_AExists(struct string *name, int index, int id) { (void)id; return MainEXFile_AExists(MainEXFile_Handle(name), index); }
static bool MainEXFile_V43_A2Exists(struct string *name, int row, int col, int id) { (void)id; return MainEXFile_A2Exists(MainEXFile_Handle(name), row, col); }
static int MainEXFile_V43_Int(struct string *name, int def, int id) {
	(void)id;
	int v = def;
	return MainEXFile_Int(MainEXFile_Handle(name), &v) ? v : def;
}
static float MainEXFile_V43_Float(struct string *name, float def, int id) {
	(void)id;
	float v = def;
	return MainEXFile_Float(MainEXFile_Handle(name), &v) ? v : def;
}
static struct string *MainEXFile_V43_String(struct string *name, struct string *def, int id) {
	(void)id;
	struct string *v = string_ref(def ? def : &EMPTY_STRING);
	if (!MainEXFile_String(MainEXFile_Handle(name), &v))
		return v;
	return v;
}
static int MainEXFile_V43_AInt(struct string *name, int index, int def, int id) {
	(void)id;
	int v = def;
	return MainEXFile_AInt(MainEXFile_Handle(name), index, &v) ? v : def;
}
static float MainEXFile_V43_AFloat(struct string *name, int index, float def, int id) {
	(void)id;
	float v = def;
	return MainEXFile_AFloat(MainEXFile_Handle(name), index, &v) ? v : def;
}
static struct string *MainEXFile_V43_AString(struct string *name, int index, struct string *def, int id) {
	(void)id;
	struct string *v = string_ref(def ? def : &EMPTY_STRING);
	MainEXFile_AString(MainEXFile_Handle(name), index, &v);
	return v;
}
static int MainEXFile_V43_A2Int(struct string *name, int row, int col, int def, int id) {
	(void)id;
	int v = def;
	return MainEXFile_A2Int(MainEXFile_Handle(name), row, col, &v) ? v : def;
}
static float MainEXFile_V43_A2Float(struct string *name, int row, int col, float def, int id) {
	(void)id;
	float v = def;
	return MainEXFile_A2Float(MainEXFile_Handle(name), row, col, &v) ? v : def;
}
static struct string *MainEXFile_V43_A2String(struct string *name, int row, int col, struct string *def, int id) {
	(void)id;
	struct string *v = string_ref(def ? def : &EMPTY_STRING);
	MainEXFile_A2String(MainEXFile_Handle(name), row, col, &v);
	return v;
}
static int MainEXFile_V43_GetRowAtIntKey(struct string *name, int key, int id) { (void)id; return MainEXFile_GetRowAtIntKey(MainEXFile_Handle(name), key); }
static int MainEXFile_V43_GetRowAtStringKey(struct string *name, struct string *key, int id) { (void)id; return MainEXFile_GetRowAtStringKey(MainEXFile_Handle(name), key); }
static int MainEXFile_V43_GetColAtFormatName(struct string *name, struct string *format, int id) {
	(void)id;
	if (!name || !format)
		return -1;
	int h = MainEXFile_Handle(name);
	if (h <= 0 || (unsigned)h >= nr_handles || !handles[h] || handles[h]->type != EX_TABLE)
		return -1;
	struct ex_table *t = handles[h]->t;
	if (!t || !t->fields)
		return -1;
	for (unsigned c = 0; c < t->nr_fields; c++) {
		if (t->fields[c].name && !strcmp(t->fields[c].name->text, format->text))
			return (int)c;
	}
	return -1;
}
static int MainEXFile_V43_GetNodeNameCount(struct string *path, int id) { (void)id; return MainEXFile_GetNodeNameCount(path); }
static int MainEXFile_V43_GetEXNameCount(struct string *path, int id) { (void)id; return MainEXFile_GetEXNameCount(path); }
static bool MainEXFile_V43_GetNodeName(struct string *path, int index, struct string **out, int id) { (void)id; return MainEXFile_GetNodeName(path, index, out); }
static bool MainEXFile_V43_GetEXName(struct string *path, int index, struct string **out, int id) { (void)id; return MainEXFile_GetEXName(path, index, out); }

static bool MainEXFile_V43_GetNodeNameList(struct string *path, struct page **list, int id)
{
	(void)id;
	int cnt = MainEXFile_GetNodeNameCount(path);
	if (cnt < 0)
		return false;
	struct page *arr = alloc_page(ARRAY_PAGE, AIN_ARRAY_STRING, cnt);
	arr->array.struct_type = -1;
	arr->array.rank = 1;
	for (int i = 0; i < cnt; i++) {
		struct string *s = NULL;
		MainEXFile_GetNodeName(path, i, &s);
		int sslot = heap_alloc_slot(VM_STRING);
		heap[sslot].s = s ? s : string_ref(&EMPTY_STRING);
		arr->values[i].i = sslot;
	}
	if (*list) {
		delete_page_vars(*list);
		free_page(*list);
	}
	*list = arr;
	return true;
}

static bool MainEXFile_V43_GetEXNameList(struct string *path, struct page **list, int id)
{
	(void)id;
	int cnt = MainEXFile_GetEXNameCount(path);
	if (cnt < 0)
		return false;
	struct page *arr = alloc_page(ARRAY_PAGE, AIN_ARRAY_STRING, cnt);
	arr->array.struct_type = -1;
	arr->array.rank = 1;
	for (int i = 0; i < cnt; i++) {
		struct string *s = NULL;
		MainEXFile_GetEXName(path, i, &s);
		int sslot = heap_alloc_slot(VM_STRING);
		heap[sslot].s = s ? s : string_ref(&EMPTY_STRING);
		arr->values[i].i = sslot;
	}
	if (*list) {
		delete_page_vars(*list);
		free_page(*list);
	}
	*list = arr;
	return true;
}

static bool MainEXFile_V43_GetFormatNameList(struct string *name, struct page **list, int id)
{
	(void)id;
	int h = MainEXFile_Handle(name);
	if (h <= 0 || (unsigned)h >= nr_handles || !handles[h] || handles[h]->type != EX_TABLE)
		return false;
	struct ex_table *t = handles[h]->t;
	if (!t || !t->fields)
		return false;
	struct page *arr = alloc_page(ARRAY_PAGE, AIN_ARRAY_STRING, (int)t->nr_fields);
	arr->array.struct_type = -1;
	arr->array.rank = 1;
	for (unsigned c = 0; c < t->nr_fields; c++) {
		int sslot = heap_alloc_slot(VM_STRING);
		heap[sslot].s = t->fields[c].name ? string_ref(t->fields[c].name) : string_ref(&EMPTY_STRING);
		arr->values[c].i = sslot;
	}
	if (*list) {
		delete_page_vars(*list);
		free_page(*list);
	}
	*list = arr;
	return true;
}

static void MainEXFile_PreLink(void)
{
	int libno = ain_get_library(ain, "MainEXFile");
	if (libno < 0)
		return;
	int row = ain_get_library_function(ain, libno, "Row");
	if (row < 0 || ain->libraries[libno].functions[row].nr_arguments < 1 ||
	    ain->libraries[libno].functions[row].arguments[0].type.data != AIN_STRING)
		return;

	if (ain->libraries[libno].functions[row].nr_arguments == 2) {
		static_library_replace(&lib_MainEXFile, "Row", MainEXFile_V43_Row);
		static_library_replace(&lib_MainEXFile, "Col", MainEXFile_V43_Col);
		static_library_replace(&lib_MainEXFile, "Type", MainEXFile_V43_Type);
		static_library_replace(&lib_MainEXFile, "AType", MainEXFile_V43_AType);
		static_library_replace(&lib_MainEXFile, "A2Type", MainEXFile_V43_A2Type);
		static_library_replace(&lib_MainEXFile, "Exists", MainEXFile_V43_Exists);
		static_library_replace(&lib_MainEXFile, "AExists", MainEXFile_V43_AExists);
		static_library_replace(&lib_MainEXFile, "A2Exists", MainEXFile_V43_A2Exists);
		static_library_replace(&lib_MainEXFile, "Int", MainEXFile_V43_Int);
		static_library_replace(&lib_MainEXFile, "Float", MainEXFile_V43_Float);
		static_library_replace(&lib_MainEXFile, "String", MainEXFile_V43_String);
		static_library_replace(&lib_MainEXFile, "AInt", MainEXFile_V43_AInt);
		static_library_replace(&lib_MainEXFile, "AFloat", MainEXFile_V43_AFloat);
		static_library_replace(&lib_MainEXFile, "AString", MainEXFile_V43_AString);
		static_library_replace(&lib_MainEXFile, "A2Int", MainEXFile_V43_A2Int);
		static_library_replace(&lib_MainEXFile, "A2Float", MainEXFile_V43_A2Float);
		static_library_replace(&lib_MainEXFile, "A2String", MainEXFile_V43_A2String);
		static_library_replace(&lib_MainEXFile, "GetRowAtIntKey", MainEXFile_V43_GetRowAtIntKey);
		static_library_replace(&lib_MainEXFile, "GetRowAtStringKey", MainEXFile_V43_GetRowAtStringKey);
		static_library_replace(&lib_MainEXFile, "GetColAtFormatName", MainEXFile_V43_GetColAtFormatName);
		static_library_replace(&lib_MainEXFile, "GetNodeNameCount", MainEXFile_V43_GetNodeNameCount);
		static_library_replace(&lib_MainEXFile, "GetEXNameCount", MainEXFile_V43_GetEXNameCount);
		static_library_replace(&lib_MainEXFile, "GetNodeName", MainEXFile_V43_GetNodeName);
		static_library_replace(&lib_MainEXFile, "GetEXName", MainEXFile_V43_GetEXName);
		return;
	}

#define USE_NAME_WRAPPER(ret, name, params, args) \
	static_library_replace(&lib_MainEXFile, #name, MainEXFile_Name_##name);
	MAIN_EX_NAME_FUNCTIONS(USE_NAME_WRAPPER)
#undef USE_NAME_WRAPPER
}

#undef MAIN_EX_NAME_FUNCTIONS
