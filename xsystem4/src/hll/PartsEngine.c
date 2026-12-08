/* Copyright (C) 2023 Nunuhara Cabbage <nunuhara@haniwa.technology>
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
#include <SDL.h>

#include "system4/ain.h"
#include "system4/string.h"

#include "vm/heap.h"
#include "vm/page.h"
#include "parts.h"
#include "parts/parts_internal.h"
#include "movie.h"
#include "sact.h"
#include "sprite.h"
#include "hll.h"

static void PartsEngine_ModuleInit(void)
{
	PE_Init();
}

static void PartsEngine_ModuleFini(void)
{
	PE_Reset();
}

static void PartsEngine_Update(int passed_time, bool is_skip, bool message_window_show)
{
	PE_Update(passed_time, message_window_show);
}

static void PartsEngine_UpdateComponent_v43(int passed_time, int scaled_passed_time,
		bool message_window_show, float mul_color_rate, float alpha_rate)
{
	struct parts *part;
	PARTS_LIST_FOREACH(part) {
		if (!part->msgwin) continue;
		float mul = fminf(1, fmaxf(0, mul_color_rate));
		float alpha = fminf(1, fmaxf(0, alpha_rate));
		if (part->msgwin->mul_color_rate != mul || part->msgwin->alpha_rate != alpha) {
			part->msgwin->mul_color_rate = mul; part->msgwin->alpha_rate = alpha; parts_dirty(part);
		}
	}
	static uint32_t last_frame_ms = 0;
	uint32_t now = SDL_GetTicks();
	if (last_frame_ms && now - last_frame_ms < 16) {
		SDL_Delay(16 - (now - last_frame_ms));
		now = SDL_GetTicks();
	}
	last_frame_ms = now;
	PE_Update(passed_time, message_window_show);
	if (PE_IsMotion())
		PE_UpdateMotionTime(scaled_passed_time, false);
}

static void PartsEngine_Update_Pascha3PC(struct string *xxx1, struct string *xxx2, int passed_time, bool is_skip, bool message_window_show)
{
	PE_Update(passed_time, message_window_show);
}

// Oyako Rankan
static bool PartsEngine_AddDrawCutCGToPartsConstructionProcess_old(int parts_no,
		struct string *cg_name, int dx, int dy, int sx, int sy, int w, int h,
		int state)
{
	return PE_AddDrawCutCGToPartsConstructionProcess(parts_no, cg_name, dx, dy, w, h,
			sx, sy, w, h, 0, state);
}

// Oyako Rankan
static bool PartsEngine_AddCopyCutCGToPartsConstructionProcess_old(int parts_no,
		struct string *cg_name, int dx, int dy, int sx, int sy, int w, int h,
		int state)
{
	return PE_AddCopyCutCGToPartsConstructionProcess(parts_no, cg_name, dx, dy, w, h,
			sx, sy, w, h, 0, state);
}

// Rance 9: argument types changed from int to float
static void PartsEngine_SetComponentPos(int parts_no, float x, float y)
{
	PE_SetPos(parts_no, x, y);
}

// Rance 9: return type changed from int to float
static float PartsEngine_Parts_GetPartsUpperLeftPosX(int parts_no, int state)
{
	return PE_GetPartsUpperLeftPosX(parts_no, state);
}

static float PartsEngine_Parts_GetPartsUpperLeftPosY(int parts_no, int state)
{
	return PE_GetPartsUpperLeftPosY(parts_no, state);
}

static void PartsEngine_Parts_GetPartsUpperLeftPos(int parts_no, float *x, float *y, int state)
{
	*x = PE_GetPartsUpperLeftPosX(parts_no, state);
	*y = PE_GetPartsUpperLeftPosY(parts_no, state);
}

#define PARTS_COLOR_CHANNEL(function, getter, channel) \
	static int function(int parts_no) \
	{ \
		int rgb[3]; \
		getter(parts_no, &rgb[0], &rgb[1], &rgb[2]); \
		return rgb[channel]; \
	}

PARTS_COLOR_CHANNEL(PartsEngine_GetComponentAddColorR, PE_GetAddColor, 0)
PARTS_COLOR_CHANNEL(PartsEngine_GetComponentAddColorG, PE_GetAddColor, 1)
PARTS_COLOR_CHANNEL(PartsEngine_GetComponentAddColorB, PE_GetAddColor, 2)
PARTS_COLOR_CHANNEL(PartsEngine_GetComponentMulColorR, PE_GetMultiplyColor, 0)
PARTS_COLOR_CHANNEL(PartsEngine_GetComponentMulColorG, PE_GetMultiplyColor, 1)
PARTS_COLOR_CHANNEL(PartsEngine_GetComponentMulColorB, PE_GetMultiplyColor, 2)
#undef PARTS_COLOR_CHANNEL

// Rance 9: return type changed from int to float
static float PartsEngine_Parts_GetComponentPosX(int parts_no)
{
	return PE_GetPartsX(parts_no);
}

static float PartsEngine_GetComponentPosY(int parts_no)
{
	return PE_GetPartsY(parts_no);
}

// Rance 9: X/Y coordinate types changed from int to float
static void PartsEngine_AddComponentMotionPos(int parts_no, float begin_x, float begin_y,
		float end_x, float end_y, int begin_t, int end_t,
		struct string *curve_name)
{
	PE_AddMotionPos_curve(parts_no, begin_x, begin_y, end_x, end_y,
			begin_t, end_t, curve_name);
}

// Evenicle: return type changed from int to float
static float PartsEngine_GetLayoutBoxReturnSize_float(int parts_no)
{
	return PE_GetLayoutBoxReturnSize(parts_no);
}

static void PartsEngine_add_construction_process_positions(int parts_no, int state, union vm_value *ints,
		unsigned nr_ints, union vm_value *floats, union vm_value *strings, bool extended,
		const int *positions, unsigned nr_positions)
{
	/* Canonical indices are the legacy layout, which has no A2 at slot 19. */
#define CP_INT(n) ((unsigned)((n) + ((n) >= 19 && extended)) < nr_ints ? ints[(n) + ((n) >= 19 && extended)].i : 0)
	struct parts_cp_command cmd = {
		.type = CP_INT(0), .interp_type = CP_INT(1),
		.sx = CP_INT(2), .sy = CP_INT(3), .sw = CP_INT(4), .sh = CP_INT(5),
		.dx = CP_INT(6), .dy = CP_INT(7), .dx2 = CP_INT(8), .dy2 = CP_INT(9),
		.dw = CP_INT(10), .dh = CP_INT(11),
		.r = CP_INT(12), .g = CP_INT(13), .b = CP_INT(14), .a = CP_INT(15),
		.r2 = CP_INT(16), .g2 = CP_INT(17), .b2 = CP_INT(18), .a2 = extended ? ints[19].i : 0,
		.char_space = CP_INT(19), .line_space = CP_INT(20), .font_type = CP_INT(21), .font_size = CP_INT(22),
		.font_r = CP_INT(23), .font_g = CP_INT(24), .font_b = CP_INT(25),
		.edge_r = CP_INT(26), .edge_g = CP_INT(27), .edge_b = CP_INT(28), .full_size = CP_INT(29),
		.blur = CP_INT(30), .radius_x = CP_INT(31), .radius_y = CP_INT(32), .line_width = CP_INT(33),
		.round_edge = CP_INT(34), .round_corner = CP_INT(35), .angle = CP_INT(36),
		.start_angle = CP_INT(37), .sweep_angle = CP_INT(38),
		.bold_weight = floats[0].f,
		.edge_weight = floats[1].f,
		.text        = heap_get_string(strings[0].i),
		.cg_name     = heap_get_string(strings[1].i),
		.positions = positions, .nr_positions = nr_positions,
	};
#undef CP_INT
	PE_add_construct_process(parts_no, state, &cmd);
}

static void PartsEngine_add_construction_process(int parts_no, int state, union vm_value *ints,
		unsigned nr_ints, union vm_value *floats, union vm_value *strings, bool extended)
{
	PartsEngine_add_construction_process_positions(parts_no,state,ints,nr_ints,floats,strings,extended,NULL,0);
}

static void PartsEngine_AddPartsConstructionProcess(int parts_no, struct page **ints,
		struct page **floats, struct page **strings, struct page **positions, int state)
{
	if (!ints || !*ints || (*ints)->nr_vars < 30 ||
			!floats || !*floats || (*floats)->nr_vars < 2 ||
			!strings || !*strings || (*strings)->nr_vars < 2) {
		WARNING("Invalid construction process argument arrays");
		return;
	}
	unsigned count=positions && *positions ? (*positions)->nr_vars : 0;
	int *coords=NULL;
	if (count && count<=2*PARTS_MAX_POLYGON_POINTS &&
			(*positions)->type==ARRAY_PAGE && (*positions)->index==AIN_ARRAY_INT) {
		coords=xcalloc(count,sizeof(int));
		for (unsigned i=0;i<count;i++) coords[i]=(*positions)->values[i].i;
	}
	PartsEngine_add_construction_process_positions(parts_no, state, (*ints)->values, (*ints)->nr_vars,
			(*floats)->values, (*strings)->values, (*ints)->nr_vars >= 31,coords,count);
	free(coords);
}

// Rance9 predates the layer functions at func_id 3-5.  Use the numbering from
// later PartsEngine versions as canonical and adjust Rance9's ids to match.
static bool parts_func_uses_rance9_ids;

// Generic dispatch function for PartsEngine operations.
// func_id selects the operation; arguments and return values are passed
// through three typed arrays (int/bool, float, string).
//
// Calling convention (from game script):
//   1. Push input values into the appropriate arrays.
//   2. Push a placeholder (0 or "") for each output slot.
//   3. Call PartsFunc; outputs are written back into the placeholder slots.
static int PartsEngine_PartsFunc(int func_id, struct page **array_int,
		struct page **array_float, struct page **array_string)
{
	int nr_ints = (array_int && *array_int) ? (*array_int)->nr_vars : 0;
	union vm_value *ints = nr_ints ? (*array_int)->values : NULL;
	int nr_floats = (array_float && *array_float) ? (*array_float)->nr_vars : 0;
	union vm_value *floats = nr_floats ? (*array_float)->values : NULL;
	int nr_strings = (array_string && *array_string) ? (*array_string)->nr_vars : 0;
	union vm_value *strings = nr_strings ? (*array_string)->values : NULL;

#define REQUIRE_INTS(n) \
	if (nr_ints != (n)) VM_ERROR("Invalid arguments for PartsFunc %d: expected %d ints, got %d", func_id, (n), nr_ints)
#define REQUIRE_FLOATS(n) \
	if (nr_floats < (n)) VM_ERROR("Invalid arguments for PartsFunc %d: expected %d floats, got %d", func_id, (n), nr_floats)
#define REQUIRE_STRINGS(n) \
	if (nr_strings < (n)) VM_ERROR("Invalid arguments for PartsFunc %d: expected %d strings, got %d", func_id, (n), nr_strings)

	int canonical_func_id = func_id;
	if (parts_func_uses_rance9_ids && canonical_func_id > 2)
		canonical_func_id += 3;

	switch (canonical_func_id) {
	case 0:  // void SetActiveLayer(int layer)
		REQUIRE_INTS(1);
		PE_set_active_controller(ints[0].i);
		return 1;
	case 1:  // int GetActiveLayer()
		REQUIRE_INTS(1);
		ints[0].i = PE_get_active_controller();
		return 1;
	case 2:  // int GetSystemOverlayLayer()
		REQUIRE_INTS(1);
		ints[0].i = PE_get_system_controller();
		return 1;
	// Layers are identified by their index in the controller stack, so the
	// layer id and index conversions are identity functions.
	case 3:  // int GetLayerIndex(int layer_id)
	case 4:  // int GetLayerID(int layer_index)
		REQUIRE_INTS(2);
		ints[1].i = ints[0].i;
		return 1;
	case 5:  // int NumofLayer()
		REQUIRE_INTS(1);
		ints[0].i = PE_get_nr_controllers();
		return 1;
	case 6:  // void PauseMotion(bool pause)
		REQUIRE_INTS(1);
		PE_PauseMotion(!!ints[0].i);
		return 1;
	case 7:  // void SetWantSave(int parts_no, bool want_save)
		REQUIRE_INTS(2);
		PE_parts_set_want_save(ints[0].i, !!ints[1].i);
		return 1;
	case 9:  // bool SaveThumbnail(string filename, int reduction_factor)
		REQUIRE_INTS(2);
		REQUIRE_STRINGS(1);
		ints[1].i = PE_save_thumbnail(heap_get_string(strings[0].i), ints[0].i);
		return 1;
	case 10:  // bool Activity_IsLoaded(string Name)
		REQUIRE_STRINGS(1);
		REQUIRE_INTS(1);
		ints[0].i = PE_activity_is_loaded(heap_get_string(strings[0].i));
		return 1;
	case 15:  // int Activity_NumofParts(string Name)
		REQUIRE_STRINGS(1);
		REQUIRE_INTS(1);
		ints[0].i = PE_activity_numof_parts(heap_get_string(strings[0].i));
		return 1;
	case 16:  // bool Activity_GetParts(int Index, string Name, ref string PartsName, ref int Number)
		REQUIRE_STRINGS(2);
		REQUIRE_INTS(3);
		ints[2].i = PE_activity_get_parts(heap_get_string(strings[0].i), ints[0].i,
				&heap[strings[1].i].s, &ints[1].i);
		return 1;
	case 17:  // bool Activity_IsExistPartsByName(string Name, string PartsName)
		REQUIRE_STRINGS(2);
		REQUIRE_INTS(1);
		ints[0].i = PE_activity_is_exist_parts_by_name(heap_get_string(strings[0].i),
				heap_get_string(strings[1].i));
		return 1;
	case 18:  // bool Activity_IsExistPartsByNumber(string Name, int Number)
		REQUIRE_STRINGS(1);
		REQUIRE_INTS(2);
		ints[1].i = PE_activity_is_exist_parts_by_number(heap_get_string(strings[0].i),
				ints[0].i);
		return 1;
	case 19:  // int Activity_GetPartsNumber(string Name, string PartsName)
		REQUIRE_STRINGS(2);
		REQUIRE_INTS(1);
		ints[0].i = PE_activity_get_parts_number(heap_get_string(strings[0].i),
				heap_get_string(strings[1].i));
		return 1;
	case 20:  // string Activity_GetPartsName(string Name, int Number)
		REQUIRE_STRINGS(2);
		REQUIRE_INTS(1);
		PE_activity_get_parts_name(heap_get_string(strings[0].i), ints[0].i,
				&heap[strings[1].i].s);
		return 1;
	case 21:  // Activity_ReadFile(string Name, string FileName)
		REQUIRE_STRINGS(2);
		REQUIRE_INTS(1);
		ints[0].i = PE_activity_read_file(heap_get_string(strings[0].i),
				heap_get_string(strings[1].i));
		return 1;
	case 23:  // bool Activity_IsExistFile(string FileName)
		REQUIRE_STRINGS(1);
		REQUIRE_INTS(1);
		ints[0].i = PE_activity_is_exist_file(heap_get_string(strings[0].i));
		return 1;
	case 26:  // bool Activity_IsExistIntentData(string Name, string PartsName)
		REQUIRE_STRINGS(2);
		REQUIRE_INTS(1);
		ints[0].i = PE_activity_is_exist_intent_data(heap_get_string(strings[0].i),
				heap_get_string(strings[1].i));
		return 1;
	case 27:  // int Activity_NumofIntentDataDestination(string Name, string PartsName)
		REQUIRE_STRINGS(2);
		REQUIRE_INTS(1);
		ints[0].i = PE_activity_numof_intent_data_destination(heap_get_string(strings[0].i),
				heap_get_string(strings[1].i));
		return 1;
	case 28:  // string Activity_GetIntentDataDestination(int Index, string Name, string PartsName)
		REQUIRE_STRINGS(3);
		REQUIRE_INTS(1);
		PE_activity_get_intent_data_destination(heap_get_string(strings[0].i),
				heap_get_string(strings[1].i), ints[0].i, &heap[strings[2].i].s);
		return 1;
	case 29:  // int Activity_GetIntentDataType(string Name, string PartsName)
		REQUIRE_STRINGS(2);
		REQUIRE_INTS(1);
		ints[0].i = PE_activity_get_intent_data_type(heap_get_string(strings[0].i),
				heap_get_string(strings[1].i));
		return 1;
	case 31:  // string Activity_GetFunc(string Name, string PartsName, int State, string MapID)
		REQUIRE_STRINGS(4);
		REQUIRE_INTS(1);
		PE_activity_get_func(heap_get_string(strings[0].i), heap_get_string(strings[1].i),
				ints[0].i, heap_get_string(strings[2].i), &heap[strings[3].i].s);
		return 1;
	case 41:  // int Activity_NumofEndKey(string Name)
		REQUIRE_STRINGS(1);
		REQUIRE_INTS(1);
		ints[0].i = PE_activity_numof_end_key(heap_get_string(strings[0].i));
		return 1;
	case 42:  // int Activity_GetEndKey(string Name, int Index)
		REQUIRE_STRINGS(1);
		REQUIRE_INTS(2);
		ints[1].i = PE_activity_get_end_key(heap_get_string(strings[0].i), ints[0].i);
		return 1;
	case 43:  // float PARTS_GetAbsoluteX(int number)
		REQUIRE_INTS(1);
		REQUIRE_FLOATS(1);
		floats[0].f = PE_parts_get_absolute_x(ints[0].i);
		return 1;
	case 44:  // float PARTS_GetAbsoluteY(int number)
		REQUIRE_INTS(1);
		REQUIRE_FLOATS(1);
		floats[0].f = PE_parts_get_absolute_y(ints[0].i);
		return 1;
	case 45:  // int PARTS_GetAbsoluteZ(int number)
		REQUIRE_INTS(2);
		ints[1].i = PE_parts_get_absolute_z(ints[0].i);
		return 1;
	case 46:  // int PARTS_GetAbsoluteMaxZ(int number)
		REQUIRE_INTS(2);
		ints[1].i = PE_parts_get_absolute_max_z(ints[0].i);
		return 1;
	case 48:  // void PARTS_SetLockInputState(int number, bool lock)
		REQUIRE_INTS(2);
		PE_parts_set_lock_input_state(ints[0].i, !!ints[1].i);
		return 1;
	case 60:  // void AppendChild(int number, int child_number)
		REQUIRE_INTS(2);
		PE_SetParentPartsNumber(ints[1].i, ints[0].i);
		return 1;
	case 94:  // void SetLayoutBoxPadding(int parts_no, int top, int bottom, int left, int right)
		REQUIRE_INTS(5);
		PE_set_layoutbox_padding(ints[0].i, ints[1].i, ints[2].i, ints[3].i, ints[4].i);
		return 1;
	case 95:  // int GetLayoutBoxPaddingTop(int parts_no)
		REQUIRE_INTS(2);
		ints[1].i = PE_get_layoutbox_padding_top(ints[0].i);
		return 1;
	case 96:  // int GetLayoutBoxPaddingBottom(int parts_no)
		REQUIRE_INTS(2);
		ints[1].i = PE_get_layoutbox_padding_bottom(ints[0].i);
		return 1;
	case 97:  // int GetLayoutBoxPaddingLeft(int parts_no)
		REQUIRE_INTS(2);
		ints[1].i = PE_get_layoutbox_padding_left(ints[0].i);
		return 1;
	case 98:  // int GetLayoutBoxPaddingRight(int parts_no)
		REQUIRE_INTS(2);
		ints[1].i = PE_get_layoutbox_padding_right(ints[0].i);
		return 1;
	case 106:  // void GetPartsCGSurfaceArea(int parts_no, int *x, int *y, int *w, int *h, int state)
		REQUIRE_INTS(6);
		PE_GetPartsCGSurfaceArea(ints[0].i, &ints[1].i, &ints[2].i, &ints[3].i, &ints[4].i, ints[5].i);
		return 1;
	case 112: {  // string GetText(int parts_no, int state)
		REQUIRE_INTS(2);
		REQUIRE_STRINGS(1);
		struct string *text = PE_GetText(ints[0].i, ints[1].i);
		if (text) {
			heap_string_assign(strings[0].i, text);
			free_string(text);
		}
		return 1;
	}
	case 158:  // void SetFlatUpdateSpeedRate(int parts_no, float rate, int state)
		REQUIRE_INTS(2);
		REQUIRE_FLOATS(1);
		PE_SetFlatUpdateSpeedRate(ints[0].i, floats[0].f, ints[1].i);
		return 1;
	case 162:  // AddConstructProcess(ArrayInt[32], ArrayFloat[2], ArrayString[2])
		REQUIRE_INTS(32);
		REQUIRE_FLOATS(2);
		REQUIRE_STRINGS(2);
		PartsEngine_add_construction_process(ints[0].i, ints[1].i, ints + 2, nr_ints - 2, floats, strings, false);
		return 1;
	case 165:  // bool InitPartsMovie(int parts_no, int width, int height, int bg_r, int bg_g, int bg_b, int state)
		REQUIRE_INTS(8);
		ints[7].i = PE_init_parts_movie(ints[0].i, ints[1].i, ints[2].i, ints[3].i, ints[4].i, ints[5].i, ints[6].i);
		return 1;
	case 166:  // int GetMovieSprite(int parts_no, int state)
		REQUIRE_INTS(3);
		ints[2].i = PE_get_movie_sprite(ints[0].i, ints[1].i);
		return 1;
	default:
		WARNING("Unknown func_id: %d", func_id);
		return 0;
	}
#undef REQUIRE_INTS
}

HLL_WARN_UNIMPLEMENTED(, void, PartsEngine, StopSoundWithoutSystemSound);

static bool PartsEngine_ReadActivityFile(struct string *name, struct string *filename, bool edit)
{
	(void)edit;
	return PE_activity_read_file(name, filename);
}
static bool PartsEngine_GetActivityParts(int index, struct string *name, struct string **parts_name, int *number)
{
	return PE_activity_get_parts(name, index, parts_name, number);
}
static struct string *PartsEngine_GetActivityPartsName(struct string *name, int number)
{
	struct string *s = NULL;
	PE_activity_get_parts_name(name, number, &s);
	return s ? s : string_ref(&EMPTY_STRING);
}
static bool PartsEngine_IsExistActivityEndKey(struct string *name, int key)
{
	int n = PE_activity_numof_end_key(name);
	for (int i = 0; i < n; i++) {
		if (PE_activity_get_end_key(name, i) == key)
			return true;
	}
	return false;
}

static void PartsEngine_Parts_GetPartsSize(int parts_no, int *w, int *h, int state)
{
	if (w) *w = PE_GetPartsWidth(parts_no, state);
	if (h) *h = PE_GetPartsHeight(parts_no, state);
}

static float PartsEngine_GetComponentMagX(int parts_no)
{
	return PE_GetPartsMagX(parts_no);
}

static float PartsEngine_GetComponentMagY(int parts_no)
{
	return PE_GetPartsMagY(parts_no);
}

static void PartsEngine_PreLink(void);

static struct string *PartsEngine_Parts_GetPartsCGName(int parts_no, int state)
{
	struct string *name = NULL;
	PE_GetPartsCGName(parts_no, &name, state);
	return name ? name : string_ref(&EMPTY_STRING);
}

// System 4.3 MessageWindow support (backed by a child PARTS_SPRITE_TEXT part)
static struct pe_msgwin *pe_get_msgwin(int parts_no, bool create)
{
	struct parts *parts = create ? parts_get(parts_no) : parts_try_get(parts_no);
	if (!parts)
		return NULL;
	if (parts->msgwin || !create)
		return parts->msgwin;
	struct pe_msgwin *mw = parts->msgwin = xcalloc(1, sizeof(*mw));
	mw->parts_no = parts_no;
	mw->text_no = -1;
	mw->key_wait_no = -1;
	mw->text_origin_mode = PARTS_ALIGN_TOP_LEFT;
	mw->area_x = 180;
	mw->area_y = 540;
	mw->area_w = 920;
	mw->area_h = 160;
	mw->font_face = 0;
	mw->font_size = 28;
	mw->fr = 255; mw->fg = 255; mw->fb = 255;
	mw->edge_weight = 1.5f;
	mw->mul_color_rate = mw->alpha_rate = 1;
	mw->line_space = 8;
	mw->wrapping = true;
	mw->fixed = true;
	mw->text = string_ref(&EMPTY_STRING);
	mw->cg_name = string_ref(&EMPTY_STRING);
	mw->flat_name = string_ref(&EMPTY_STRING);
	mw->key_wait_cg_name = string_ref(&EMPTY_STRING);
	mw->key_wait_flat_name = string_ref(&EMPTY_STRING);
	return mw;
}

static void pe_msgwin_ensure_text_part(struct pe_msgwin *mw)
{
	struct parts *text = mw->text_no > 0 ? parts_try_get(mw->text_no) : NULL;
	if (!text || text->sprites[0].type != PARTS_SPRITE_TEXT
			|| (AIN_VERSION_GTE(ain, 14, 0) && (!text->parent || text->parent->no != mw->parts_no))) {
		mw->text_no = PE_GetFreeNumber();
		PE_SetComponentType(mw->text_no, 21, 1);
		PE_SetPartsOriginPosMode(mw->text_no, 1);
		PE_SetShow(mw->text_no, true);
		PE_SetPassCursor(mw->text_no, true);
	}
	PE_SetPartsOriginPosMode(mw->text_no, mw->text_origin_mode);
	if (AIN_VERSION_GTE(ain, 14, 0)) {
		// Message text is positioned in the window image, including its
		// origin and inherited scale (the settings preview is 0.66 scale).
		struct parts *window = parts_get(mw->parts_no);
		struct parts_common *c = &window->sprites[window->state].common;
		PE_SetParentPartsNumber(mw->text_no, mw->parts_no);
		PE_SetPos(mw->text_no, mw->area_x + c->origin_offset.x, mw->area_y + c->origin_offset.y);
		PE_SetZ(mw->text_no, 1);
	} else {
		int parent = PE_GetParentPartsNumber(mw->parts_no);
		PE_SetParentPartsNumber(mw->text_no, parent);
		PE_SetPos(mw->text_no, mw->area_x, mw->area_y);
		PE_SetZ(mw->text_no, PE_GetPartsZ(mw->parts_no) + 2);
	}
}

// This backend creates GL textures on the render thread. Synchronous
// completion still satisfies the VM's poll-then-dispatch contract.
static bool PartsEngine_SetPartsCGThread(int no, struct string *name, int state)
{
	return PE_SetPartsCG(no, name, 0, state);
}

static bool PartsEngine_IsThreadLoading(int no, int state)
{
	return false;
}

void PartsEngine_SetMessageWindowActive(int no, bool active)
{
	(void)no; (void)active;
}

void PartsEngine_SetMessageWindowCGName(int no, struct string *name)
{
	struct pe_msgwin *mw = pe_get_msgwin(no, true);
	if (mw && name) {
		free_string(mw->cg_name);
		mw->cg_name = string_ref(name);
		free_string(mw->flat_name);
		mw->flat_name = string_ref(&EMPTY_STRING);
	}
	if (name && name->size > 0 && PE_SetPartsCG(no, name, 0, 1) && mw && mw->text_no > 0)
		pe_msgwin_ensure_text_part(mw);
}

static struct string *PartsEngine_GetMessageWindowCGName(int no)
{
	struct pe_msgwin *mw = pe_get_msgwin(no, false);
	return (mw && mw->cg_name) ? string_ref(mw->cg_name) : string_ref(&EMPTY_STRING);
}

void PartsEngine_SetMessageWindowFlatName(int no, struct string *name)
{
	struct pe_msgwin *mw = pe_get_msgwin(no, true);
	if (!mw || !name) return;
	if (name->size && !PE_SetPartsFlat(no, name, 1)) return;
	free_string(mw->flat_name); mw->flat_name = string_ref(name);
	if (name->size) {
		free_string(mw->cg_name); mw->cg_name = string_ref(&EMPTY_STRING);
	}
	if (mw->text_no > 0) pe_msgwin_ensure_text_part(mw);
}

static struct string *PartsEngine_GetMessageWindowFlatName(int no)
{
	struct pe_msgwin *mw = pe_get_msgwin(no, false);
	return string_ref(mw && mw->flat_name ? mw->flat_name : &EMPTY_STRING);
}

void PartsEngine_SetMessageWindowTextOriginPosMode(int no, int mode)
{
	if (!parts_align_valid(mode)) return;
	struct pe_msgwin *mw = pe_get_msgwin(no, true);
	mw->text_origin_mode = mode;
	if (mw->text_no > 0) pe_msgwin_ensure_text_part(mw);
}

static int PartsEngine_GetMessageWindowTextOriginPosMode(int no)
{
	struct pe_msgwin *mw = pe_get_msgwin(no, false);
	return mw ? mw->text_origin_mode : PARTS_ALIGN_TOP_LEFT;
}

static int pe_msgwin_ensure_key_wait(struct pe_msgwin *mw)
{
	struct parts *child = parts_try_get(mw->key_wait_no);
	if (!child || !child->parent || child->parent->no != mw->parts_no) {
		mw->key_wait_no = PE_GetFreeNumber();
		PE_SetComponentType(mw->key_wait_no, 10, 1);
		PE_SetParentPartsNumber(mw->key_wait_no, mw->parts_no);
		PE_SetPassCursor(mw->key_wait_no, true);
		PE_SetClickable(mw->key_wait_no, false);
	}
	struct parts *window = parts_get(mw->parts_no);
	struct parts_common *c = &window->sprites[window->state].common;
	PE_SetPos(mw->key_wait_no, mw->key_wait_x + c->origin_offset.x,
		mw->key_wait_y + c->origin_offset.y);
	PE_SetZ(mw->key_wait_no, mw->key_wait_z);
	PE_SetShow(mw->key_wait_no, mw->key_wait_show);
	return mw->key_wait_no;
}

void PartsEngine_SetKeyWaitCGName(int no, struct string *name, int start, int count, int time)
{
	struct pe_msgwin *mw = pe_get_msgwin(no, true);
	if (!name || start < 0 || count < 0 || time < 0) return;
	int child = pe_msgwin_ensure_key_wait(mw);
	if (name->size) {
		bool ok = count > 0 ? PE_SetLoopCG(child, name, start, count, max(1, time), 1)
			: PE_SetPartsCG(child, name, 0, 1);
		if (!ok) return;
	} else parts_sprite_reset(&parts_get(child)->sprites[0], PARTS_SPRITE_NONE);
	free_string(mw->key_wait_cg_name); mw->key_wait_cg_name = string_ref(name);
	free_string(mw->key_wait_flat_name); mw->key_wait_flat_name = string_ref(&EMPTY_STRING);
	mw->key_wait_start = start; mw->key_wait_count = count; mw->key_wait_time = time;
}

static void PartsEngine_GetKeyWaitCGName(int no, struct string **name, int *start, int *count, int *time)
{
	struct pe_msgwin *mw = pe_get_msgwin(no, false);
	if (*name) free_string(*name);
	*name = string_ref(mw && mw->key_wait_cg_name ? mw->key_wait_cg_name : &EMPTY_STRING);
	*start = mw ? mw->key_wait_start : 0; *count = mw ? mw->key_wait_count : 0;
	*time = mw ? mw->key_wait_time : 0;
}

void PartsEngine_SetKeyWaitFlatName(int no, struct string *name)
{
	struct pe_msgwin *mw = pe_get_msgwin(no, true);
	if (!name) return;
	int child = pe_msgwin_ensure_key_wait(mw);
	if (name->size && !PE_SetPartsFlat(child, name, 1)) return;
	if (!name->size) parts_sprite_reset(&parts_get(child)->sprites[0], PARTS_SPRITE_NONE);
	free_string(mw->key_wait_flat_name); mw->key_wait_flat_name = string_ref(name);
	free_string(mw->key_wait_cg_name); mw->key_wait_cg_name = string_ref(&EMPTY_STRING);
}

static struct string *PartsEngine_GetKeyWaitFlatName(int no)
{
	struct pe_msgwin *mw = pe_get_msgwin(no, false);
	return string_ref(mw && mw->key_wait_flat_name ? mw->key_wait_flat_name : &EMPTY_STRING);
}

void PartsEngine_SetKeyWaitPos(int no, int x, int y, int z)
{
	struct pe_msgwin *mw = pe_get_msgwin(no, true);
	mw->key_wait_x = x; mw->key_wait_y = y; mw->key_wait_z = z;
	pe_msgwin_ensure_key_wait(mw);
}

static int PartsEngine_GetKeyWaitPosX(int no) { struct pe_msgwin *mw = pe_get_msgwin(no, false); return mw ? mw->key_wait_x : 0; }
static int PartsEngine_GetKeyWaitPosY(int no) { struct pe_msgwin *mw = pe_get_msgwin(no, false); return mw ? mw->key_wait_y : 0; }
static int PartsEngine_GetKeyWaitPosZ(int no) { struct pe_msgwin *mw = pe_get_msgwin(no, false); return mw ? mw->key_wait_z : 0; }

void PartsEngine_SetKeyWaitShow(int no, bool show)
{
	struct pe_msgwin *mw = pe_get_msgwin(no, true); mw->key_wait_show = show;
	pe_msgwin_ensure_key_wait(mw);
}

static bool PartsEngine_IsKeyWaitShow(int no)
{
	struct pe_msgwin *mw = pe_get_msgwin(no, false); return mw && mw->key_wait_show;
}

static void PartsEngine_SetMessageWindowFlatShowWaitFrameNumber(int no, int frame)
{
	pe_get_msgwin(no, true)->flat_wait_frame = max(0, frame);
}

static int PartsEngine_GetMessageWindowFlatShowWaitFrameNumber(int no)
{
	struct pe_msgwin *mw = pe_get_msgwin(no, false); return mw ? mw->flat_wait_frame : 0;
}

static bool PartsEngine_IsOverMessageWindowFlatShowWaitFrame(int no)
{
	struct parts *p = parts_try_get(no);
	return !p || p->sprites[0].type != PARTS_SPRITE_FLAT ||
		PE_GetPartsFlatCurrentFrameNumber(no, 1) >= PartsEngine_GetMessageWindowFlatShowWaitFrameNumber(no);
}

static bool PartsEngine_BackMessageWindowFlatBeginFrame(int no) { return PE_BackPartsFlatBeginFrame(no, 1); }
static bool PartsEngine_StepMessageWindowFlatFinalFrame(int no) { return PE_StepPartsFlatFinalFrame(no, 1); }

void PartsEngine_SetMessageWindowTextArea(int no, int x, int y, int w, int h)
{
	struct pe_msgwin *mw = pe_get_msgwin(no, true);
	if (!mw) return;
	mw->area_x = x; mw->area_y = y; mw->area_w = w; mw->area_h = h;
	if (mw->text_no > 0 && PE_IsExist(mw->text_no)) {
		pe_msgwin_ensure_text_part(mw);
		if (w > 0 && h > 0)
			PE_SetPartsTextSurfaceArea(mw->text_no, 0, 0, w, h, 1);
	}
}

static void PartsEngine_GetMessageWindowTextArea(int no, int *x, int *y, int *w, int *h)
{
	struct pe_msgwin *mw = pe_get_msgwin(no, false);
	if (!mw) return;
	if (x) *x = mw->area_x;
	if (y) *y = mw->area_y;
	if (w) *w = mw->area_w;
	if (h) *h = mw->area_h;
}

void PartsEngine_SetMessageWindowTextFont(int no, int type, int size, int r, int g, int b,
		float bold, int er, int eg, int eb, float edge)
{
	struct pe_msgwin *mw = pe_get_msgwin(no, true);
	if (!mw) return;
	mw->font_face = type;
	mw->font_size = size > 0 ? size : 28;
	mw->fr = r; mw->fg = g; mw->fb = b;
	mw->bold_weight = bold;
	mw->er = er; mw->eg = eg; mw->eb = eb;
	mw->edge_weight = edge;
}

static void PartsEngine_GetMessageWindowTextFont(int no, int *type, int *size, int *r, int *g, int *b,
		float *bold, int *er, int *eg, int *eb, float *edge)
{
	struct pe_msgwin *mw = pe_get_msgwin(no, false);
	if (!mw) return;
	if (type) *type = mw->font_face;
	if (size) *size = mw->font_size;
	if (r) *r = mw->fr;
	if (g) *g = mw->fg;
	if (b) *b = mw->fb;
	if (bold) *bold = mw->bold_weight;
	if (er) *er = mw->er;
	if (eg) *eg = mw->eg;
	if (eb) *eb = mw->eb;
	if (edge) *edge = mw->edge_weight;
}

void PartsEngine_SetMessageWindowTextSpace(int no, int char_space, int line_space)
{
	struct pe_msgwin *mw = pe_get_msgwin(no, true);
	if (!mw) return;
	mw->char_space = char_space;
	mw->line_space = line_space;
}

void PartsEngine_SetMessageWindowText(int no, struct string *text, int msg_num,
		struct string *func_name, int ver, int step)
{
	(void)msg_num; (void)func_name; (void)ver; (void)step;
	struct pe_msgwin *mw = pe_get_msgwin(no, true);
	if (!mw) return;
	free_string(mw->text);
	mw->text = text ? string_ref(text) : string_ref(&EMPTY_STRING);
	pe_msgwin_ensure_text_part(mw);
	PE_SetFont(mw->text_no, mw->font_face, mw->font_size, mw->fr, mw->fg, mw->fb,
		mw->bold_weight, mw->er, mw->eg, mw->eb, mw->edge_weight, 1);
	PE_SetTextCharSpace(mw->text_no, mw->char_space, 1);
	PE_SetTextLineSpace(mw->text_no, mw->line_space, 1);
	if (mw->area_w > 0 && mw->area_h > 0)
		PE_SetPartsTextSurfaceArea(mw->text_no, 0, 0, mw->area_w, mw->area_h, 1);
	PE_SetText(mw->text_no, mw->text, 1);
	mw->fixed = true;
}

static struct string *PartsEngine_GetMessageWindowText(int no)
{
	struct pe_msgwin *mw = pe_get_msgwin(no, false);
	return (mw && mw->text) ? string_ref(mw->text) : string_ref(&EMPTY_STRING);
}

static void PartsEngine_FixMessageWindowText(int no)
{
	struct pe_msgwin *mw = pe_get_msgwin(no, true);
	if (mw) mw->fixed = true;
}

static bool PartsEngine_IsFixedMessageWindowText(int no)
{
	struct pe_msgwin *mw = pe_get_msgwin(no, false);
	return mw ? mw->fixed : true;
}

static void PartsEngine_SetMessageWindowTextSpeed(int no, int speed)
{
	struct pe_msgwin *mw = pe_get_msgwin(no, true);
	if (mw) mw->speed = speed;
}

static int PartsEngine_GetMessageWindowTextSpeed(int no)
{
	struct pe_msgwin *mw = pe_get_msgwin(no, false);
	return mw ? mw->speed : 0;
}

static void PartsEngine_SetEnableMessageWindowTextWrapping(int no, bool enable)
{
	struct pe_msgwin *mw = pe_get_msgwin(no, true);
	if (mw) mw->wrapping = enable;
}

static bool PartsEngine_IsEnableMessageWindowTextWrapping(int no)
{
	struct pe_msgwin *mw = pe_get_msgwin(no, false);
	return mw ? mw->wrapping : true;
}

static void PartsEngine_AddChild(int parent_no, int child_no)
{
	// Modern AddChild(Number, ChildNumber) uses the same inherited transform
	// and input hierarchy as SetParentPartsNumber(ChildNumber, Number).
	PE_SetParentPartsNumber(child_no,parent_no);
}

static struct parts_movie *try_get_parts_movie(int parts_no, int state)
{
	if (!parts_state_valid(--state)) return NULL;
	struct parts *parts = parts_try_get(parts_no);
	return parts && parts->sprites[state].type == PARTS_SPRITE_MOVIE
		? &parts->sprites[state].movie : NULL;
}

static bool PartsEngine_CreatePartsMovie(int parts_no, struct string *filename,
		int sound_id, int sound_group, int red, int green, int blue, int state)
{
	if (!parts_state_valid(state - 1) || !filename || !filename->size) return false;
	struct parts *parts = parts_try_get(parts_no);
	// Release the prior channel before installing a new movie with the same sound ID.
	if (parts && parts->sprites[state-1].type == PARTS_SPRITE_MOVIE)
		parts_sprite_reset(&parts->sprites[state-1], PARTS_SPRITE_NONE);
	struct movie_context *mc = movie_load_apeg(filename->text, sound_id, sound_group);
	if (!mc) return false;
	// APEG callers use studio YCbCr black as the initial surface color.
	if (red == 16 && green == 128 && blue == 128) red = green = blue = 0;
	if (!PE_init_parts_movie(parts_no, movie_get_width(mc), movie_get_height(mc),
			red, green, blue, state)) {
		movie_free(mc);
		return false;
	}
	struct parts_movie *movie = try_get_parts_movie(parts_no, state);
	movie->mc = mc;
	if (!movie_draw(mc, sact_try_get_sprite(movie->sprite_no))) {
		parts_sprite_reset(&parts_try_get(parts_no)->sprites[state-1], PARTS_SPRITE_NONE);
		return false;
	}
	parts_dirty(parts_try_get(parts_no));
	return true;
}

static bool PartsEngine_ReleasePartsMovie(int parts_no, int state)
{
	struct parts_movie *movie = try_get_parts_movie(parts_no, state);
	if (!movie) return false;
	struct parts *parts = parts_try_get(parts_no);
	parts_sprite_reset(&parts->sprites[state-1], PARTS_SPRITE_NONE);
	parts_dirty(parts);
	return true;
}

static bool PartsEngine_PlayPartsMovie(int parts_no, int msec, int state)
{
	struct parts_movie *movie = try_get_parts_movie(parts_no, state);
	if (!movie || !movie->mc) return false;
	struct sact_sprite *sprite = sact_try_get_sprite(movie->sprite_no);
	if (!sprite || !movie_play_at(movie->mc, msec) || !movie_draw(movie->mc, sprite)) return false;
	parts_dirty(parts_try_get(parts_no));
	return true;
}

static bool PartsEngine_PlayPartsMovie_v6(int parts_no, int state)
{
	return PartsEngine_PlayPartsMovie(parts_no, 0, state);
}

static void PartsEngine_SetMovieTime(int parts_no, int msec, int state)
{
	struct parts_movie *movie = try_get_parts_movie(parts_no, state);
	if (!movie || !movie->mc) return;
	struct sact_sprite *sprite = sact_try_get_sprite(movie->sprite_no);
	if (!sprite || !movie_set_time(movie->mc, msec) || !movie_draw(movie->mc, sprite)) {
		WARNING("PartsEngine.SetMovieTime failed for parts %d", parts_no);
		return;
	}
	parts_dirty(parts_try_get(parts_no));
}

static bool PartsEngine_IsEndPartsMovie(int parts_no, int state)
{
	struct parts_movie *movie = try_get_parts_movie(parts_no, state);
	return !movie || !movie->mc || movie_is_end(movie->mc);
}

static int PartsEngine_GetPartsMovieEndTime(int parts_no, int state)
{
	struct parts_movie *movie = try_get_parts_movie(parts_no, state);
	return movie && movie->mc ? movie_get_end_time(movie->mc) : 0;
}

static int PartsEngine_GetPartsMovieCurrentTime(int parts_no, int state)
{
	struct parts_movie *movie = try_get_parts_movie(parts_no, state);
	return movie && movie->mc ? movie_get_position(movie->mc) : 0;
}

HLL_LIBRARY(PartsEngine,
	    HLL_EXPORT(AddChild, PartsEngine_AddChild),
	    HLL_EXPORT(Parts_GetTextLineSpace, PE_GetTextLineSpace),
	    HLL_EXPORT(GetTextLineSpace, PE_GetTextLineSpace),
	    HLL_EXPORT(_PreLink, PartsEngine_PreLink),
	    // for versions without PartsEngine.Init
	    HLL_EXPORT(_ModuleInit, PartsEngine_ModuleInit),
	    HLL_EXPORT(_ModuleFini, PartsEngine_ModuleFini),
	    HLL_EXPORT(CreatePartsMovie, PartsEngine_CreatePartsMovie),
	    HLL_EXPORT(ReleasePartsMovie, PartsEngine_ReleasePartsMovie),
	    HLL_EXPORT(PlayPartsMovie, PartsEngine_PlayPartsMovie),
	    HLL_EXPORT(SetMovieTime, PartsEngine_SetMovieTime),
	    HLL_EXPORT(IsEndPartsMovie, PartsEngine_IsEndPartsMovie),
	    HLL_EXPORT(GetPartsMovieEndTime, PartsEngine_GetPartsMovieEndTime),
	    HLL_EXPORT(GetPartsMovieCurrentTime, PartsEngine_GetPartsMovieCurrentTime),
	    // Oyako Rankan
	    HLL_EXPORT(Init, PE_Init),
	    HLL_EXPORT(Update, PartsEngine_Update),
	    HLL_TODO_EXPORT(UpdateGUIController, PartsEngine_UpdateGUIController),
	    HLL_EXPORT(GetFreeSystemPartsNumber, PE_GetFreeNumber),
	    // FIXME: what is the difference?
	    HLL_EXPORT(GetFreeSystemPartsNumberNotSaved, PE_GetFreeNumber),
	    HLL_EXPORT(IsExistParts, PE_IsExist),
	    HLL_EXPORT(SetPartsCG, PE_SetPartsCG),
	    HLL_EXPORT(GetPartsCGName, PE_GetPartsCGName),
	    HLL_EXPORT(SetPartsCGSurfaceArea, PE_SetPartsCGSurfaceArea),
	    HLL_EXPORT(SetLoopCG, PE_SetLoopCG),
	    HLL_EXPORT(SetLoopCGSurfaceArea, PE_SetLoopCGSurfaceArea),
	    HLL_EXPORT(SetText, PE_SetText),
	    HLL_EXPORT(AddPartsText, PE_AddPartsText),
	    HLL_TODO_EXPORT(DeletePartsTopTextLine, PartsEngine_DeletePartsTopTextLine),
	    HLL_EXPORT(SetPartsTextSurfaceArea, PE_SetPartsTextSurfaceArea),
	    HLL_TODO_EXPORT(SetPartsTextHighlight, PartsEngine_SetPartsTextHighlight),
	    HLL_TODO_EXPORT(AddPartsTextHighlight, PartsEngine_AddPartsTextHighlight),
	    HLL_TODO_EXPORT(ClearPartsTextHighlight, PartsEngine_ClearPartsTextHighlight),
	    HLL_TODO_EXPORT(SetPartsTextCountReturn, PartsEngine_SetPartsTextCountReturn),
	    HLL_TODO_EXPORT(GetPartsTextCountReturn, PartsEngine_GetPartsTextCountReturn),
	    HLL_EXPORT(SetFont, PE_SetFont),
	    HLL_EXPORT(SetPartsFontType, PE_SetPartsFontType),
	    HLL_EXPORT(SetPartsFontSize, PE_SetPartsFontSize),
	    HLL_EXPORT(SetPartsFontColor, PE_SetPartsFontColor),
	    HLL_EXPORT(SetPartsFontBoldWeight, PE_SetPartsFontBoldWeight),
	    HLL_EXPORT(SetPartsFontEdgeColor, PE_SetPartsFontEdgeColor),
	    HLL_EXPORT(SetPartsFontEdgeWeight, PE_SetPartsFontEdgeWeight),
	    HLL_EXPORT(SetTextCharSpace, PE_SetTextCharSpace),
	    HLL_EXPORT(SetTextLineSpace, PE_SetTextLineSpace),
	    HLL_EXPORT(SetHGaugeCG, PE_SetHGaugeCG),
	    HLL_EXPORT(SetHGaugeRate, PE_SetHGaugeRate_int),
	    HLL_EXPORT(SetVGaugeCG, PE_SetVGaugeCG),
	    HLL_EXPORT(SetVGaugeRate, PE_SetVGaugeRate_int),
	    HLL_EXPORT(SetHGaugeSurfaceArea, PE_SetHGaugeSurfaceArea),
	    HLL_EXPORT(SetVGaugeSurfaceArea, PE_SetVGaugeSurfaceArea),
	    HLL_EXPORT(SetNumeralCG, PE_SetNumeralCG),
	    HLL_EXPORT(SetNumeralLinkedCGNumberWidthWidthList, PE_SetNumeralLinkedCGNumberWidthWidthList),
	    HLL_TODO_EXPORT(SetNumeralFont, PartsEngine_SetNumeralFont),
	    HLL_EXPORT(SetNumeralShowType, PE_SetNumeralShowType),
	    HLL_EXPORT(SetNumeralNumber, PE_SetNumeralNumber),
	    HLL_EXPORT(SetNumeralShowComma, PE_SetNumeralShowComma),
	    HLL_EXPORT(SetNumeralSpace, PE_SetNumeralSpace),
	    HLL_EXPORT(SetNumeralLength, PE_SetNumeralLength),
	    HLL_EXPORT(SetNumeralSurfaceArea, PE_SetNumeralSurfaceArea),
	    HLL_EXPORT(SetPartsRectangleDetectionSize, PE_SetPartsRectangleDetectionSize),
	    HLL_TODO_EXPORT(SetPartsRectangleDetectionSurfaceArea, PartsEngine_SetPartsRectangleDetectionSurfaceArea),
	    HLL_EXPORT(SetPartsCGDetectionSize, PE_SetPartsCGDetectionSize),
	    HLL_TODO_EXPORT(SetPartsCGDetectionSurfaceArea, PartsEngine_SetPartsCGDetectionSurfaceArea),
	    HLL_EXPORT(SetPartsFlash, PE_SetPartsFlash),
	    HLL_EXPORT(IsPartsFlashEnd, PE_IsPartsFlashEnd),
	    HLL_EXPORT(GetPartsFlashCurrentFrameNumber, PE_GetPartsFlashCurrentFrameNumber),
	    HLL_EXPORT(BackPartsFlashBeginFrame, PE_BackPartsFlashBeginFrame),
	    HLL_EXPORT(StepPartsFlashFinalFrame, PE_StepPartsFlashFinalFrame),
	    HLL_TODO_EXPORT(SetPartsFlashSurfaceArea, PE_SetPartsFlashSurfaceArea),
	    HLL_EXPORT(SetPartsFlashAndStop, PE_SetPartsFlashAndStop),
	    HLL_EXPORT(StopPartsFlash, PE_StopPartsFlash),
	    HLL_EXPORT(StartPartsFlash, PE_StartPartsFlash),
	    HLL_EXPORT(GoFramePartsFlash, PE_GoFramePartsFlash),
	    HLL_EXPORT(GetPartsFlashEndFrame, PE_GetPartsFlashEndFrame),
	    HLL_EXPORT(ExistsFlashFile, PE_ExistsFlashFile),
	    HLL_EXPORT(ClearPartsConstructionProcess, PE_ClearPartsConstructionProcess),
	    HLL_EXPORT(AddCreateToPartsConstructionProcess, PE_AddCreateToPartsConstructionProcess),
	    HLL_EXPORT(AddCreatePixelOnlyToPartsConstructionProcess, PE_AddCreatePixelOnlyToPartsConstructionProcess),
	    HLL_EXPORT(AddCreateCGToProcess, PE_AddCreateCGToProcess),
	    HLL_EXPORT(AddFillToPartsConstructionProcess, PE_AddFillToPartsConstructionProcess),
	    HLL_EXPORT(AddFillAlphaColorToPartsConstructionProcess, PE_AddFillAlphaColorToPartsConstructionProcess),
	    HLL_EXPORT(AddFillAMapToPartsConstructionProcess, PE_AddFillAMapToPartsConstructionProcess),
	    HLL_EXPORT(AddFillWithAlphaToPartsConstructionProcess, PE_AddFillWithAlphaToPartsConstructionProcess),
	    HLL_EXPORT(AddFillGradationHorizonToPartsConstructionProcess, PE_AddFillGradationHorizonToPartsConstructionProcess),
	    HLL_EXPORT(AddDrawRectToPartsConstructionProcess, PE_AddDrawRectToPartsConstructionProcess),
	    HLL_EXPORT(AddDrawCutCGToPartsConstructionProcess, PartsEngine_AddDrawCutCGToPartsConstructionProcess_old),
	    HLL_EXPORT(AddCopyCutCGToPartsConstructionProcess, PartsEngine_AddCopyCutCGToPartsConstructionProcess_old),
	    HLL_EXPORT(AddGrayFilterToPartsConstructionProcess, PE_AddGrayFilterToPartsConstructionProcess),
	    HLL_TODO_EXPORT(AddAddFilterToPartsConstructionProcess, PartsEngine_AddAddFilterToPartsConstructionProcess),
	    HLL_TODO_EXPORT(AddMulFilterToPartsConstructionProcess, PartsEngine_AddMulFilterToPartsConstructionProcess),
	    HLL_EXPORT(BuildPartsConstructionProcess, PE_BuildPartsConstructionProcess),
	    HLL_EXPORT(AddDrawTextToPartsConstructionProcess, PE_AddDrawTextToPartsConstructionProcess),
	    HLL_EXPORT(AddCopyTextToPartsConstructionProcess, PE_AddCopyTextToPartsConstructionProcess),
	    HLL_EXPORT(SetPartsConstructionSurfaceArea, PE_SetPartsConstructionSurfaceArea),
	    HLL_EXPORT(ReleaseParts, PE_ReleaseParts),
	    HLL_EXPORT(ReleaseAllParts, PE_ReleaseAllParts),
	    HLL_EXPORT(ReleaseAllPartsWithoutSystem, PE_ReleaseAllPartsWithoutSystem),
	    HLL_EXPORT(SetPos, PE_SetPos),
	    HLL_EXPORT(SetZ, PE_SetZ),
	    HLL_EXPORT(SetShow, PE_SetShow),
	    HLL_EXPORT(SetAlpha, PE_SetAlpha),
	    HLL_EXPORT(SetPartsDrawFilter, PE_SetPartsDrawFilter),
	    HLL_EXPORT(SetAddColor, PE_SetAddColor),
	    HLL_EXPORT(SetMultiplyColor, PE_SetMultiplyColor),
	    HLL_EXPORT(SetPassCursor, PE_SetPassCursor),
	    HLL_EXPORT(SetClickable, PE_SetClickable),
	    HLL_EXPORT(SetSpeedupRateByMessageSkip, PE_SetSpeedupRateByMessageSkip),
	    HLL_TODO_EXPORT(SetResetTimerByChangeInputStatus, PartsEngine_SetResetTimerByChangeInputStatus),
	    HLL_EXPORT(GetPartsX, PE_GetPartsX),
	    HLL_EXPORT(GetPartsY, PE_GetPartsY),
	    HLL_EXPORT(GetPartsZ, PE_GetPartsZ),
	    HLL_EXPORT(GetPartsShow, PE_GetPartsShow),
	    HLL_EXPORT(GetPartsAlpha, PE_GetPartsAlpha),
	    HLL_TODO_EXPORT(GetAddColor, PartsEngine_GetAddColor),
	    HLL_TODO_EXPORT(GetMultiplyColor, PartsEngine_GetMultiplyColor),
	    HLL_EXPORT(GetPartsPassCursor, PE_GetPartsPassCursor),
	    HLL_EXPORT(GetPartsClickable, PE_GetPartsClickable),
	    HLL_TODO_EXPORT(GetPartsSpeedupRateByMessageSkip, PartsEngine_GetPartsSpeedupRateByMessageSkip),
	    HLL_TODO_EXPORT(GetResetTimerByChangeInputStatus, PartsEngine_GetResetTimerByChangeInputStatus),
	    HLL_EXPORT(GetPartsUpperLeftPosX, PE_GetPartsUpperLeftPosX),
	    HLL_EXPORT(GetPartsUpperLeftPosY, PE_GetPartsUpperLeftPosY),
	    HLL_EXPORT(GetPartsWidth, PE_GetPartsWidth),
	    HLL_EXPORT(GetPartsHeight, PE_GetPartsHeight),
	    HLL_EXPORT(SetInputState, PE_SetInputState),
	    HLL_EXPORT(GetInputState, PE_GetInputState),
	    HLL_EXPORT(SetPartsOriginPosMode, PE_SetPartsOriginPosMode),
	    HLL_EXPORT(GetPartsOriginPosMode, PE_GetPartsOriginPosMode),
	    HLL_EXPORT(SetParentPartsNumber, PE_SetParentPartsNumber),
	    HLL_EXPORT(SetPartsGroupNumber, PE_SetPartsGroupNumber),
	    HLL_EXPORT(SetPartsGroupDecideOnCursor, PE_SetPartsGroupDecideOnCursor),
	    HLL_EXPORT(SetPartsGroupDecideClick, PE_SetPartsGroupDecideClick),
	    HLL_EXPORT(SetOnCursorShowLinkPartsNumber, PE_SetOnCursorShowLinkPartsNumber),
	    HLL_EXPORT(SetPartsMessageWindowShowLink, PE_SetPartsMessageWindowShowLink),
	    HLL_EXPORT(GetPartsMessageWindowShowLink, PE_GetPartsMessageWindowShowLink),
	    HLL_EXPORT(AddMotionPos, PE_AddMotionPos_curve),
	    HLL_EXPORT(AddMotionAlpha, PE_AddMotionAlpha_curve),
	    HLL_TODO_EXPORT(AddMotionCG, PartsEngine_AddMotionCG),
	    HLL_EXPORT(AddMotionHGaugeRate, PE_AddMotionHGaugeRate_curve),
	    HLL_EXPORT(AddMotionVGaugeRate, PE_AddMotionVGaugeRate_curve),
	    HLL_EXPORT(AddMotionNumeralNumber, PE_AddMotionNumeralNumber_curve),
	    HLL_EXPORT(AddMotionMagX, PE_AddMotionMagX_curve),
	    HLL_EXPORT(AddMotionMagY, PE_AddMotionMagY_curve),
	    HLL_EXPORT(AddMotionRotateX, PE_AddMotionRotateX_curve),
	    HLL_EXPORT(AddMotionRotateY, PE_AddMotionRotateY_curve),
	    HLL_EXPORT(AddMotionRotateZ, PE_AddMotionRotateZ_curve),
	    HLL_EXPORT(AddMotionVibrationSize, PE_AddMotionVibrationSize),
	    HLL_EXPORT(AddWholeMotionVibrationSize, PE_AddWholeMotionVibrationSize),
	    HLL_EXPORT(AddMotionSound, PE_AddMotionSound),
	    HLL_TODO_EXPORT(SetSoundNumber, PartsEngine_SetSoundNumber),
	    HLL_TODO_EXPORT(GetSoundNumber, PartsEngine_GetSoundNumber),
	    HLL_EXPORT(SetClickMissSoundNumber, PE_SetClickMissSoundNumber),
	    HLL_TODO_EXPORT(GetClickMissSoundNumber, PartsEngine_GetClickMissSoundNumber),
	    HLL_EXPORT(BeginMotion, PE_BeginMotion),
	    HLL_EXPORT(EndMotion, PE_EndMotion),
	    HLL_EXPORT(IsMotion, PE_IsMotion),
	    HLL_EXPORT(SeekEndMotion, PE_SeekEndMotion),
	    HLL_EXPORT(UpdateMotionTime, PE_UpdateMotionTime),
	    HLL_EXPORT(BeginInput, PE_BeginInputScope),
	    HLL_EXPORT(SaveThumbnail, PE_save_thumbnail_width),
	    HLL_EXPORT(EndInput, PE_EndInputScope),
	    HLL_EXPORT(SetEnableInput, PE_SetEnableInput),
	    HLL_EXPORT(IsEnableInput, PE_IsEnableInput),
	    HLL_EXPORT(SetEnableInputProcess, PE_SetEnableInputProcess),
	    HLL_EXPORT(IsEnableInputProcess, PE_IsEnableInputProcess),
	    HLL_EXPORT(SetEventID, PE_SetEventID),
	    HLL_EXPORT(SetWantSaveBackScene, PE_SetWantSaveBackScene),
	    HLL_EXPORT(IsWantSaveBackScene, PE_IsWantSaveBackScene),
	    HLL_EXPORT(GetMessageUniqueID, PE_GetMessageUniqueID),
	    HLL_EXPORT(GetClickPartsNumber, PE_GetClickPartsNumber),
	    HLL_TODO_EXPORT(GetFocusPartsNumber, PartsEngine_GetFocusPartsNumber),
	    HLL_TODO_EXPORT(SetFocusPartsNumber, PartsEngine_SetFocusPartsNumber),
	    HLL_TODO_EXPORT(PushGUIController, PartsEngine_PushGUIController),
	    HLL_TODO_EXPORT(PopGUIController, PartsEngine_PopGUIController),
	    HLL_EXPORT(SetPartsMagX, PE_SetPartsMagX),
	    HLL_EXPORT(SetPartsMagY, PE_SetPartsMagY),
	    HLL_EXPORT(SetPartsRotateX, PE_SetPartsRotateX),
	    HLL_EXPORT(SetPartsRotateY, PE_SetPartsRotateY),
	    HLL_EXPORT(SetPartsRotateZ, PE_SetPartsRotateZ),
	    HLL_EXPORT(SetPartsAlphaClipperPartsNumber, PE_SetPartsAlphaClipperPartsNumber),
	    HLL_EXPORT(SetPartsPixelDecide, PE_SetPartsPixelDecide),
	    HLL_EXPORT(IsCursorIn, PE_IsCursorIn),
	    HLL_EXPORT(SetThumbnailReductionSize, PE_SetThumbnailReductionSize),
	    HLL_EXPORT(SetThumbnailMode, PE_SetThumbnailMode),
	    HLL_EXPORT(Save, PE_Save),
	    HLL_EXPORT(SaveWithoutHideParts, PE_SaveWithoutHideParts),
	    HLL_EXPORT(Load, PE_Load),
	    // Rance 9
	    HLL_EXPORT(PartsFunc, PartsEngine_PartsFunc),
	    HLL_EXPORT(Release, PE_ReleaseParts),
	    HLL_TODO_EXPORT(ReleaseAll, PartsEngine_ReleaseAll),
	    HLL_EXPORT(ReleaseAllWithoutSystem, PE_ReleaseAllWithoutSystem),
	    HLL_EXPORT(GetFreeNumber, PE_GetFreeNumber),
	    HLL_EXPORT(IsExist, PE_IsExist),
	    HLL_EXPORT(AddController, PE_AddController),
	    HLL_EXPORT(RemoveController, PE_RemoveController),
	    HLL_EXPORT(SetActiveController, PE_set_active_controller),
	    HLL_EXPORT(GetActiveController, PE_get_active_controller),
	    HLL_EXPORT(GetControllerIndex, PE_get_controller_index),
	    HLL_EXPORT(GetControllerID, PE_get_controller_id),
	    HLL_EXPORT(GetControllerLength, PE_get_nr_controllers),
	    HLL_EXPORT(GetSystemOverlayController, PE_get_system_controller),
	    HLL_EXPORT(IsExistActivity, PE_activity_is_loaded),
	    HLL_EXPORT(ReadActivityFile, PartsEngine_ReadActivityFile),
	    HLL_EXPORT(IsExistActivityFile, PE_activity_is_exist_file),
	    HLL_EXPORT(NumofActivityParts, PE_activity_numof_parts),
	    HLL_EXPORT(GetActivityParts, PartsEngine_GetActivityParts),
	    HLL_EXPORT(IsExistActivityPartsByName, PE_activity_is_exist_parts_by_name),
	    HLL_EXPORT(IsExistActivityPartsByNumber, PE_activity_is_exist_parts_by_number),
	    HLL_EXPORT(GetActivityPartsNumber, PE_activity_get_parts_number),
	    HLL_EXPORT(GetActivityPartsName, PartsEngine_GetActivityPartsName),
	    HLL_EXPORT(IsExistActivityEndKey, PartsEngine_IsExistActivityEndKey),
	    HLL_EXPORT(NumofActivityEndKey, PE_activity_numof_end_key),
	    HLL_EXPORT(GetActivityEndKey, PE_activity_get_end_key),
	    HLL_EXPORT(NumofChild, PE_NumofChild),
	    HLL_EXPORT(GetChildIndex, PE_GetChildIndex),
	    HLL_EXPORT(GetChild, PE_GetChild),
	    HLL_EXPORT(SetPanelSize, PE_SetPanelSize),
	    HLL_EXPORT(SetPanelColor, PE_SetPanelColor),
	    HLL_EXPORT(SetPanelAlphaGradationTop, PE_SetPanelAlphaGradationTop),
	    HLL_EXPORT(SetPanelAlphaGradationBottom, PE_SetPanelAlphaGradationBottom),
	    HLL_EXPORT(SetPanelAlphaGradationLeft, PE_SetPanelAlphaGradationLeft),
	    HLL_EXPORT(SetPanelAlphaGradationRight, PE_SetPanelAlphaGradationRight),
	    HLL_EXPORT(UpdateComponent, PartsEngine_Update),
	    HLL_EXPORT(Parts_SetThumbnailReductionSize, PE_SetThumbnailReductionSize),
	    HLL_EXPORT(Parts_SetThumbnailMode, PE_SetThumbnailMode),
	    HLL_EXPORT(GetClickNumber, PE_GetClickPartsNumber),
	    HLL_EXPORT(StopSoundWithoutSystemSound, PartsEngine_StopSoundWithoutSystemSound),
	    HLL_EXPORT(ReleaseActivity, PE_ReleaseActivity),
	    HLL_TODO_EXPORT(CrateActivityBinary, PartsEngine_CrateActivityBinary),
	    HLL_TODO_EXPORT(ReadActivityBinary, PartsEngine_ReadActivityBinary),
	    HLL_EXPORT(ReleaseMessage, PE_ReleaseMessage),
	    HLL_EXPORT(PopMessage, PE_PopMessage),
	    HLL_EXPORT(GetMessagePartsNumber, PE_GetMessagePartsNumber),
	    HLL_EXPORT(GetMessageDelegateIndex, PE_GetMessageDelegateIndex),
	    HLL_EXPORT(GetDelegateIndex, PE_GetDelegateIndex),
	    HLL_EXPORT(GetMessageType, PE_GetMessageType),
	    HLL_EXPORT(GetMessageVariableCount, PE_GetMessageVariableCount),
	    HLL_EXPORT(GetMessageVariableType, PE_GetMessageVariableType),
	    HLL_EXPORT(GetMessageVariableInt, PE_GetMessageVariableInt),
	    HLL_EXPORT(GetMessageVariableFloat, PE_GetMessageVariableFloat),
	    HLL_EXPORT(GetMessageVariableBool, PE_GetMessageVariableBool),
	    HLL_EXPORT(GetMessageVariableString, PE_GetMessageVariableString),
	    HLL_EXPORT(SetDelegateIndex, PE_SetDelegateIndex),
	    HLL_TODO_EXPORT(SetFocus, PartsEngine_SetFocus),
	    HLL_TODO_EXPORT(IsFocus, PartsEngine_IsFocus),
	    HLL_EXPORT(SetComponentType, PE_SetComponentType),
	    HLL_EXPORT(GetComponentType, PE_GetComponentType),
	    HLL_EXPORT(SetComponentPos, PartsEngine_SetComponentPos),
	    HLL_EXPORT(SetComponentPosZ, PE_SetZ),
	    HLL_EXPORT(GetComponentPosX, PartsEngine_Parts_GetComponentPosX),
	    HLL_EXPORT(GetComponentPosY, PartsEngine_GetComponentPosY),
	    HLL_EXPORT(GetComponentPosZ, PE_GetPartsZ),
	    HLL_EXPORT(Parts_GetPartsUpperLeftPos, PartsEngine_Parts_GetPartsUpperLeftPos),
	    HLL_EXPORT(Parts_GetPartsUpperLeftPosX, PartsEngine_Parts_GetPartsUpperLeftPosX),
	    HLL_EXPORT(Parts_GetPartsUpperLeftPosY, PartsEngine_Parts_GetPartsUpperLeftPosY),
	    HLL_EXPORT(SetComponentOriginPosMode, PE_SetPartsOriginPosMode),
	    HLL_EXPORT(GetComponentOriginPosMode, PE_GetPartsOriginPosMode),
	    HLL_TODO_EXPORT(GetComponentWidth, PartsEngine_GetComponentWidth),
	    HLL_TODO_EXPORT(GetComponentHeight, PartsEngine_GetComponentHeight),
	    HLL_EXPORT(Parts_GetPartsSize, PartsEngine_Parts_GetPartsSize),
	    HLL_EXPORT(Parts_GetPartsWidth, PE_GetPartsWidth),
	    HLL_EXPORT(Parts_GetPartsHeight, PE_GetPartsHeight),
	    HLL_EXPORT(SetComponentShow, PE_SetShow),
	    HLL_EXPORT(IsComponentShow, PE_GetPartsShow),
	    HLL_EXPORT(SetComponentMessageWindowShowLink, PE_SetPartsMessageWindowShowLink),
	    HLL_EXPORT(IsComponentMessageWindowShowLink, PE_GetPartsMessageWindowShowLink),
	    HLL_EXPORT(SetMessageWindowActive, PartsEngine_SetMessageWindowActive),
	    HLL_EXPORT(SetMessageWindowCGName, PartsEngine_SetMessageWindowCGName),
	    HLL_EXPORT(GetMessageWindowCGName, PartsEngine_GetMessageWindowCGName),
	    HLL_EXPORT(SetMessageWindowFlatName, PartsEngine_SetMessageWindowFlatName),
	    HLL_EXPORT(GetMessageWindowFlatName, PartsEngine_GetMessageWindowFlatName),
	    HLL_EXPORT(SetMessageWindowFlatShowWaitFrameNumber, PartsEngine_SetMessageWindowFlatShowWaitFrameNumber),
	    HLL_EXPORT(GetMessageWindowFlatShowWaitFrameNumber, PartsEngine_GetMessageWindowFlatShowWaitFrameNumber),
	    HLL_EXPORT(IsOverMessageWindowFlatShowWaitFrame, PartsEngine_IsOverMessageWindowFlatShowWaitFrame),
	    HLL_EXPORT(BackMessageWindowFlatBeginFrame, PartsEngine_BackMessageWindowFlatBeginFrame),
	    HLL_EXPORT(StepMessageWindowFlatFinalFrame, PartsEngine_StepMessageWindowFlatFinalFrame),
	    HLL_EXPORT(SetKeyWaitCGName, PartsEngine_SetKeyWaitCGName),
	    HLL_EXPORT(GetKeyWaitCGName, PartsEngine_GetKeyWaitCGName),
	    HLL_EXPORT(SetKeyWaitFlatName, PartsEngine_SetKeyWaitFlatName),
	    HLL_EXPORT(GetKeyWaitFlatName, PartsEngine_GetKeyWaitFlatName),
	    HLL_EXPORT(SetKeyWaitPos, PartsEngine_SetKeyWaitPos),
	    HLL_EXPORT(GetKeyWaitPosX, PartsEngine_GetKeyWaitPosX),
	    HLL_EXPORT(GetKeyWaitPosY, PartsEngine_GetKeyWaitPosY),
	    HLL_EXPORT(GetKeyWaitPosZ, PartsEngine_GetKeyWaitPosZ),
	    HLL_EXPORT(SetKeyWaitShow, PartsEngine_SetKeyWaitShow),
	    HLL_EXPORT(IsKeyWaitShow, PartsEngine_IsKeyWaitShow),
	    HLL_EXPORT(SetMessageWindowTextArea, PartsEngine_SetMessageWindowTextArea),
	    HLL_EXPORT(GetMessageWindowTextArea, PartsEngine_GetMessageWindowTextArea),
	    HLL_EXPORT(SetMessageWindowTextOriginPosMode, PartsEngine_SetMessageWindowTextOriginPosMode),
	    HLL_EXPORT(GetMessageWindowTextOriginPosMode, PartsEngine_GetMessageWindowTextOriginPosMode),
	    HLL_EXPORT(SetMessageWindowTextFont, PartsEngine_SetMessageWindowTextFont),
	    HLL_EXPORT(GetMessageWindowTextFont, PartsEngine_GetMessageWindowTextFont),
	    HLL_EXPORT(SetMessageWindowTextSpace, PartsEngine_SetMessageWindowTextSpace),
	    HLL_EXPORT(SetMessageWindowText, PartsEngine_SetMessageWindowText),
	    HLL_EXPORT(GetMessageWindowText, PartsEngine_GetMessageWindowText),
	    HLL_EXPORT(FixMessageWindowText, PartsEngine_FixMessageWindowText),
	    HLL_EXPORT(IsFixedMessageWindowText, PartsEngine_IsFixedMessageWindowText),
	    HLL_EXPORT(SetMessageWindowTextSpeed, PartsEngine_SetMessageWindowTextSpeed),
	    HLL_EXPORT(GetMessageWindowTextSpeed, PartsEngine_GetMessageWindowTextSpeed),
	    HLL_EXPORT(SetEnableMessageWindowTextWrapping, PartsEngine_SetEnableMessageWindowTextWrapping),
	    HLL_EXPORT(IsEnableMessageWindowTextWrapping, PartsEngine_IsEnableMessageWindowTextWrapping),
	    HLL_EXPORT(SetComponentAlpha, PE_SetAlpha),
	    HLL_EXPORT(GetComponentAlpha, PE_GetPartsAlpha),
	    HLL_EXPORT(SetComponentAddColor, PE_SetAddColor),
	    HLL_EXPORT(GetComponentAddColorR, PartsEngine_GetComponentAddColorR),
	    HLL_EXPORT(GetComponentAddColorG, PartsEngine_GetComponentAddColorG),
	    HLL_EXPORT(GetComponentAddColorB, PartsEngine_GetComponentAddColorB),
	    HLL_EXPORT(SetComponentMulColor, PE_SetMultiplyColor),
	    HLL_EXPORT(GetComponentMulColorR, PartsEngine_GetComponentMulColorR),
	    HLL_EXPORT(GetComponentMulColorG, PartsEngine_GetComponentMulColorG),
	    HLL_EXPORT(GetComponentMulColorB, PartsEngine_GetComponentMulColorB),
	    HLL_EXPORT(SetComponentDrawFilter, PE_SetPartsDrawFilter),
	    HLL_TODO_EXPORT(GetComponentDrawFilter, PartsEngine_GetComponentDrawFilter),
	    HLL_EXPORT(SetComponentMagX, PE_SetPartsMagX),
	    HLL_EXPORT(SetComponentMagY, PE_SetPartsMagY),
	    HLL_EXPORT(GetComponentMagX, PartsEngine_GetComponentMagX),
	    HLL_EXPORT(GetComponentMagY, PartsEngine_GetComponentMagY),
	    HLL_EXPORT(SetComponentReverseTB, PE_SetComponentReverseTB),
	    HLL_EXPORT(GetComponentReverseTB, PE_IsComponentReverseTB),
	    HLL_EXPORT(SetComponentReverseLR, PE_SetComponentReverseLR),
	    HLL_EXPORT(GetComponentReverseLR, PE_IsComponentReverseLR),
	    HLL_EXPORT(SetComponentRotateX, PE_SetPartsRotateX),
	    HLL_EXPORT(SetComponentRotateY, PE_SetPartsRotateY),
	    HLL_EXPORT(SetComponentRotateZ, PE_SetPartsRotateZ),
	    HLL_TODO_EXPORT(GetComponentRotateX, PartsEngine_GetComponentRotateX),
	    HLL_TODO_EXPORT(GetComponentRotateY, PartsEngine_GetComponentRotateY),
	    HLL_EXPORT(GetComponentRotateZ, PE_GetPartsRotateZ),
	    HLL_EXPORT(SetComponentMargin, PE_SetComponentMargin),
	    HLL_EXPORT(SetComponentClipArea, PE_SetComponentClipArea),
	    HLL_EXPORT(SetComponentEnableClipArea, PE_SetComponentEnableClipArea),
	    HLL_EXPORT(IsComponentEnableClipArea, PE_IsComponentEnableClipArea),
	    HLL_EXPORT(GetComponentClipAreaPosX, PE_GetComponentClipAreaPosX),
	    HLL_EXPORT(GetComponentClipAreaPosY, PE_GetComponentClipAreaPosY),
	    HLL_EXPORT(GetComponentClipAreaPosWidth, PE_GetComponentClipAreaPosWidth),
	    HLL_EXPORT(GetComponentClipAreaPosHeight, PE_GetComponentClipAreaPosHeight),
	    HLL_EXPORT(GetComponentMarginTop, PE_GetComponentMarginTop),
	    HLL_EXPORT(GetComponentMarginBottom, PE_GetComponentMarginBottom),
	    HLL_EXPORT(GetComponentMarginLeft, PE_GetComponentMarginLeft),
	    HLL_EXPORT(GetComponentMarginRight, PE_GetComponentMarginRight),
	    HLL_EXPORT(SetComponentAlphaClipper, PE_SetPartsAlphaClipperPartsNumber),
	    HLL_TODO_EXPORT(GetComponentAlphaClipper, PartsEngine_GetComponentAlphaClipper),
	    HLL_TODO_EXPORT(SetComponentTextureFilterType, PartsEngine_SetComponentTextureFilterType),
	    HLL_TODO_EXPORT(GetComponentTextureFilterType, PartsEngine_GetComponentTextureFilterType),
	    HLL_TODO_EXPORT(SetComponentMipmap, PartsEngine_SetComponentMipmap),
	    HLL_TODO_EXPORT(IsComponentMipmap, PartsEngine_IsComponentMipmap),
	    HLL_EXPORT(SetComponentSpeedupRateByMessageSkip, PE_SetSpeedupRateByMessageSkip),
	    HLL_EXPORT(GetComponentSpeedupRateByMessageSkip, PE_GetSpeedupRateByMessageSkip),
	    HLL_EXPORT(AddComponentMotionPos, PartsEngine_AddComponentMotionPos),
	    HLL_EXPORT(AddComponentMotionAlpha, PE_AddMotionAlpha_curve),
	    HLL_TODO_EXPORT(AddComponentMotionCG, PartsEngine_AddComponentMotionCG),
	    HLL_TODO_EXPORT(AddComponentMotionCGTermination, PartsEngine_AddComponentMotionCGTermination),
	    HLL_EXPORT(AddComponentMotionHGaugeRate, PE_AddMotionHGaugeRate_curve),
	    HLL_EXPORT(AddComponentMotionVGaugeRate, PE_AddMotionVGaugeRate_curve),
	    HLL_EXPORT(AddComponentMotionNumeralNumber, PE_AddMotionNumeralNumber_curve),
	    HLL_EXPORT(AddComponentMotionMagX, PE_AddMotionMagX_curve),
	    HLL_EXPORT(AddComponentMotionMagY, PE_AddMotionMagY_curve),
	    HLL_EXPORT(AddComponentMotionRotateX, PE_AddMotionRotateX_curve),
	    HLL_EXPORT(AddComponentMotionRotateY, PE_AddMotionRotateY_curve),
	    HLL_EXPORT(AddComponentMotionRotateZ, PE_AddMotionRotateZ_curve),
	    HLL_EXPORT(AddComponentMotionVibrationSize, PE_AddMotionVibrationSize),
	    HLL_TODO_EXPORT(SuspendBuildView, PartsEngine_SuspendBuildView),
	    HLL_TODO_EXPORT(SuspendBuildViewAt, PartsEngine_SuspendBuildViewAt),
	    HLL_TODO_EXPORT(ResumeBuildView, PartsEngine_ResumeBuildView),
	    HLL_EXPORT(SetButtonSize, PE_SetButtonSize),
	    HLL_TODO_EXPORT(SetButtonDrag, PartsEngine_SetButtonDrag),
	    HLL_TODO_EXPORT(IsButtonDrag, PartsEngine_IsButtonDrag),
	    HLL_EXPORT(SetButtonEnable, PE_SetButtonEnable),
	    HLL_EXPORT(IsButtonEnable, PE_IsButtonEnable),
	    HLL_EXPORT(SetButtonPixelDecide, PE_SetButtonPixelDecide),
	    HLL_EXPORT(IsButtonPixelDecide, PE_IsButtonPixelDecide),
	    HLL_TODO_EXPORT(SetButtonColor, PartsEngine_SetButtonColor),
	    HLL_TODO_EXPORT(GetButtonR, PartsEngine_GetButtonR),
	    HLL_TODO_EXPORT(GetButtonG, PartsEngine_GetButtonG),
	    HLL_TODO_EXPORT(GetButtonB, PartsEngine_GetButtonB),
	    HLL_TODO_EXPORT(SetButtonFontProperty, PartsEngine_SetButtonFontProperty),
	    HLL_TODO_EXPORT(GetButtonFontProperty, PartsEngine_GetButtonFontProperty),
	    HLL_TODO_EXPORT(SetButtonOnCursorSoundNumber, PartsEngine_SetButtonOnCursorSoundNumber),
	    HLL_TODO_EXPORT(SetButtonClickSoundNumber, PartsEngine_SetButtonClickSoundNumber),
	    HLL_TODO_EXPORT(GetButtonOnCursorSoundNumber, PartsEngine_GetButtonOnCursorSoundNumber),
	    HLL_TODO_EXPORT(GetButtonClickSoundNumber, PartsEngine_GetButtonClickSoundNumber),
	    HLL_EXPORT(SetButtonCGName, PE_SetButtonCGName),
	    HLL_EXPORT(GetButtonCGName, PE_GetButtonCGName),
	    HLL_EXPORT(SetButtonText, PE_SetButtonText),
	    HLL_EXPORT(GetButtonText, PE_GetButtonText),
	    HLL_EXPORT(SetCheckBoxSize, PE_SetCheckBoxSize),
	    HLL_TODO_EXPORT(SetCheckBoxDrag, PartsEngine_SetCheckBoxDrag),
	    HLL_TODO_EXPORT(IsCheckBoxDrag, PartsEngine_IsCheckBoxDrag),
	    HLL_EXPORT(CheckBoxChecked, PE_CheckBoxChecked),
	    HLL_EXPORT(IsCheckBoxChecked, PE_IsCheckBoxChecked),
	    HLL_EXPORT(SetCheckBoxColor, PE_SetCheckBoxColor),
	    HLL_TODO_EXPORT(GetCheckBoxR, PartsEngine_GetCheckBoxR),
	    HLL_TODO_EXPORT(GetCheckBoxG, PartsEngine_GetCheckBoxG),
	    HLL_TODO_EXPORT(GetCheckBoxB, PartsEngine_GetCheckBoxB),
	    HLL_TODO_EXPORT(SetCheckBoxFontProperty, PartsEngine_SetCheckBoxFontProperty),
	    HLL_TODO_EXPORT(GetCheckBoxFontProperty, PartsEngine_GetCheckBoxFontProperty),
	    HLL_TODO_EXPORT(SetCheckBoxOnCursorSoundNumber, PartsEngine_SetCheckBoxOnCursorSoundNumber),
	    HLL_TODO_EXPORT(SetCheckBoxClickSoundNumber, PartsEngine_SetCheckBoxClickSoundNumber),
	    HLL_TODO_EXPORT(GetCheckBoxOnCursorSoundNumber, PartsEngine_GetCheckBoxOnCursorSoundNumber),
	    HLL_TODO_EXPORT(GetCheckBoxClickSoundNumber, PartsEngine_GetCheckBoxClickSoundNumber),
	    HLL_EXPORT(SetCheckBoxCGName, PE_SetCheckBoxCGName),
	    HLL_EXPORT(GetCheckBoxCGName, PE_GetCheckBoxCGName),
	    HLL_EXPORT(SetCheckBoxText, PE_SetCheckBoxText),
	    HLL_EXPORT(GetCheckBoxText, PE_GetCheckBoxText),
	    HLL_TODO_EXPORT(SetVScrollbarOnCursorSoundNumber, PartsEngine_SetVScrollbarOnCursorSoundNumber),
	    HLL_TODO_EXPORT(SetVScrollbarClickSoundNumber, PartsEngine_SetVScrollbarClickSoundNumber),
	    HLL_TODO_EXPORT(GetVScrollbarOnCursorSoundNumber, PartsEngine_GetVScrollbarOnCursorSoundNumber),
	    HLL_TODO_EXPORT(GetVScrollbarClickSoundNumber, PartsEngine_GetVScrollbarClickSoundNumber),
	    HLL_TODO_EXPORT(SetVScrollbarSize, PartsEngine_SetVScrollbarSize),
	    HLL_TODO_EXPORT(SetVScrollbarUpHeight, PartsEngine_SetVScrollbarUpHeight),
	    HLL_TODO_EXPORT(SetVScrollbarDownHeight, PartsEngine_SetVScrollbarDownHeight),
	    HLL_TODO_EXPORT(GetVScrollbarUpHeight, PartsEngine_GetVScrollbarUpHeight),
	    HLL_TODO_EXPORT(GetVScrollbarDownHeight, PartsEngine_GetVScrollbarDownHeight),
	    HLL_EXPORT(SetVScrollbarTotalSize, PE_SetVScrollbarTotalSize),
	    HLL_EXPORT(SetVScrollbarViewSize, PE_SetVScrollbarViewSize),
	    HLL_EXPORT(SetVScrollbarScrollPos, PE_SetVScrollbarScrollPos),
	    HLL_EXPORT(SetVScrollbarScrollRate, PE_SetVScrollbarScrollRate),
	    HLL_TODO_EXPORT(SetVScrollbarMoveSizeByButton, PartsEngine_SetVScrollbarMoveSizeByButton),
	    HLL_TODO_EXPORT(GetVScrollbarTotalSize, PartsEngine_GetVScrollbarTotalSize),
	    HLL_EXPORT(GetVScrollbarViewSize, PE_GetVScrollbarViewSize),
	    HLL_EXPORT(GetVScrollbarScrollPos, PE_GetVScrollbarScrollPos),
	    HLL_EXPORT(GetVScrollbarScrollRate, PE_GetVScrollbarScrollRate),
	    HLL_EXPORT(GetVScrollbarMoveSizeByButton, PE_GetVScrollbarMoveSizeByButton),
	    HLL_TODO_EXPORT(SetVScrollbarCGName, PartsEngine_SetVScrollbarCGName),
	    HLL_TODO_EXPORT(GetVScrollbarCGName, PartsEngine_GetVScrollbarCGName),
	    HLL_TODO_EXPORT(SetHScrollbarOnCursorSoundNumber, PartsEngine_SetHScrollbarOnCursorSoundNumber),
	    HLL_TODO_EXPORT(SetHScrollbarClickSoundNumber, PartsEngine_SetHScrollbarClickSoundNumber),
	    HLL_TODO_EXPORT(GetHScrollbarOnCursorSoundNumber, PartsEngine_GetHScrollbarOnCursorSoundNumber),
	    HLL_TODO_EXPORT(GetHScrollbarClickSoundNumber, PartsEngine_GetHScrollbarClickSoundNumber),
	    HLL_TODO_EXPORT(SetHScrollbarSize, PartsEngine_SetHScrollbarSize),
	    HLL_TODO_EXPORT(SetHScrollbarLeftWidth, PartsEngine_SetHScrollbarLeftWidth),
	    HLL_TODO_EXPORT(SetHScrollbarRightWidth, PartsEngine_SetHScrollbarRightWidth),
	    HLL_TODO_EXPORT(GetHScrollbarLeftWidth, PartsEngine_GetHScrollbarLeftWidth),
	    HLL_TODO_EXPORT(GetHScrollbarRightWidth, PartsEngine_GetHScrollbarRightWidth),
	    HLL_EXPORT(SetHScrollbarTotalSize, PE_SetHScrollbarTotalSize),
	    HLL_EXPORT(SetHScrollbarViewSize, PE_SetHScrollbarViewSize),
	    HLL_EXPORT(SetHScrollbarScrollPos, PE_SetHScrollbarScrollPos),
	    HLL_EXPORT(SetHScrollbarScrollRate, PE_SetHScrollbarScrollRate),
	    HLL_TODO_EXPORT(SetHScrollbarMoveSizeByButton, PartsEngine_SetHScrollbarMoveSizeByButton),
	    HLL_TODO_EXPORT(GetHScrollbarTotalSize, PartsEngine_GetHScrollbarTotalSize),
	    HLL_EXPORT(GetHScrollbarViewSize, PE_GetHScrollbarViewSize),
	    HLL_EXPORT(GetHScrollbarScrollPos, PE_GetHScrollbarScrollPos),
	    HLL_EXPORT(GetHScrollbarScrollRate, PE_GetHScrollbarScrollRate),
	    HLL_EXPORT(GetHScrollbarMoveSizeByButton, PE_GetHScrollbarMoveSizeByButton),
	    HLL_TODO_EXPORT(SetHScrollbarCGName, PartsEngine_SetHScrollbarCGName),
	    HLL_TODO_EXPORT(GetHScrollbarCGName, PartsEngine_GetHScrollbarCGName),
	    HLL_TODO_EXPORT(SetTextBoxSize, PartsEngine_SetTextBoxSize),
	    HLL_TODO_EXPORT(SetTextBoxFontProperty, PartsEngine_SetTextBoxFontProperty),
	    HLL_TODO_EXPORT(GetTextBoxFontProperty, PartsEngine_GetTextBoxFontProperty),
	    HLL_TODO_EXPORT(SetTextBoxText, PartsEngine_SetTextBoxText),
	    HLL_TODO_EXPORT(GetTextBoxText, PartsEngine_GetTextBoxText),
	    HLL_TODO_EXPORT(SetTextBoxMaxTextLength, PartsEngine_SetTextBoxMaxTextLength),
	    HLL_TODO_EXPORT(GetTextBoxMaxTextLength, PartsEngine_GetTextBoxMaxTextLength),
	    HLL_TODO_EXPORT(SetTextBoxSelectColor, PartsEngine_SetTextBoxSelectColor),
	    HLL_TODO_EXPORT(GetTextBoxSelectR, PartsEngine_GetTextBoxSelectR),
	    HLL_TODO_EXPORT(GetTextBoxSelectG, PartsEngine_GetTextBoxSelectG),
	    HLL_TODO_EXPORT(GetTextBoxSelectB, PartsEngine_GetTextBoxSelectB),
	    HLL_TODO_EXPORT(SetTextBoxCGName, PartsEngine_SetTextBoxCGName),
	    HLL_TODO_EXPORT(GetTextBoxCGName, PartsEngine_GetTextBoxCGName),
	    HLL_TODO_EXPORT(OpenTextBoxIME, PartsEngine_OpenTextBoxIME),
	    HLL_TODO_EXPORT(CloseTextBoxIME, PartsEngine_CloseTextBoxIME),
	    HLL_TODO_EXPORT(SetListBoxSize, PartsEngine_SetListBoxSize),
	    HLL_TODO_EXPORT(SetListBoxLineHeight, PartsEngine_SetListBoxLineHeight),
	    HLL_TODO_EXPORT(GetListBoxLineHeight, PartsEngine_GetListBoxLineHeight),
	    HLL_TODO_EXPORT(SetListBoxMargin, PartsEngine_SetListBoxMargin),
	    HLL_TODO_EXPORT(GetListBoxWidthMargin, PartsEngine_GetListBoxWidthMargin),
	    HLL_TODO_EXPORT(GetListBoxHeightMargin, PartsEngine_GetListBoxHeightMargin),
	    HLL_TODO_EXPORT(SetListBoxCGName, PartsEngine_SetListBoxCGName),
	    HLL_TODO_EXPORT(GetListBoxCGName, PartsEngine_GetListBoxCGName),
	    HLL_TODO_EXPORT(SetListBoxScrollPos, PartsEngine_SetListBoxScrollPos),
	    HLL_TODO_EXPORT(GetListBoxScrollPos, PartsEngine_GetListBoxScrollPos),
	    HLL_TODO_EXPORT(AddListBoxItem, PartsEngine_AddListBoxItem),
	    HLL_TODO_EXPORT(InsertListBoxItem, PartsEngine_InsertListBoxItem),
	    HLL_TODO_EXPORT(SetListBoxItem, PartsEngine_SetListBoxItem),
	    HLL_TODO_EXPORT(GetListBoxItemCount, PartsEngine_GetListBoxItemCount),
	    HLL_TODO_EXPORT(GetListBoxItem, PartsEngine_GetListBoxItem),
	    HLL_TODO_EXPORT(EraseListBoxItem, PartsEngine_EraseListBoxItem),
	    HLL_TODO_EXPORT(ClearListBoxItem, PartsEngine_ClearListBoxItem),
	    HLL_TODO_EXPORT(GetListBoxOnCursorItemIndex, PartsEngine_GetListBoxOnCursorItemIndex),
	    HLL_TODO_EXPORT(GetListBoxOnCursorItem, PartsEngine_GetListBoxOnCursorItem),
	    HLL_TODO_EXPORT(SetListBoxFontProperty, PartsEngine_SetListBoxFontProperty),
	    HLL_TODO_EXPORT(GetListBoxFontProperty, PartsEngine_GetListBoxFontProperty),
	    HLL_TODO_EXPORT(SetListBoxSelectIndex, PartsEngine_SetListBoxSelectIndex),
	    HLL_TODO_EXPORT(GetListBoxSelectIndex, PartsEngine_GetListBoxSelectIndex),
	    HLL_TODO_EXPORT(SetComboBoxSize, PartsEngine_SetComboBoxSize),
	    HLL_TODO_EXPORT(SetComboBoxTextMargin, PartsEngine_SetComboBoxTextMargin),
	    HLL_TODO_EXPORT(GetComboBoxTextWidthMargin, PartsEngine_GetComboBoxTextWidthMargin),
	    HLL_TODO_EXPORT(GetComboBoxTextHeightMargin, PartsEngine_GetComboBoxTextHeightMargin),
	    HLL_TODO_EXPORT(SetComboBoxCGName, PartsEngine_SetComboBoxCGName),
	    HLL_TODO_EXPORT(GetComboBoxCGName, PartsEngine_GetComboBoxCGName),
	    HLL_TODO_EXPORT(SetComboBoxText, PartsEngine_SetComboBoxText),
	    HLL_TODO_EXPORT(GetComboBoxText, PartsEngine_GetComboBoxText),
	    HLL_TODO_EXPORT(SetComboBoxFontProperty, PartsEngine_SetComboBoxFontProperty),
	    HLL_TODO_EXPORT(GetComboBoxFontProperty, PartsEngine_GetComboBoxFontProperty),
	    HLL_TODO_EXPORT(SetMultiTextBoxSize, PartsEngine_SetMultiTextBoxSize),
	    HLL_TODO_EXPORT(SetMultiTextBoxFontProperty, PartsEngine_SetMultiTextBoxFontProperty),
	    HLL_TODO_EXPORT(GetMultiTextBoxFontProperty, PartsEngine_GetMultiTextBoxFontProperty),
	    HLL_TODO_EXPORT(SetMultiTextBoxText, PartsEngine_SetMultiTextBoxText),
	    HLL_TODO_EXPORT(GetMultiTextBoxText, PartsEngine_GetMultiTextBoxText),
	    HLL_TODO_EXPORT(SetMultiTextBoxMaxTextLength, PartsEngine_SetMultiTextBoxMaxTextLength),
	    HLL_TODO_EXPORT(GetMultiTextBoxMaxTextLength, PartsEngine_GetMultiTextBoxMaxTextLength),
	    HLL_TODO_EXPORT(SetMultiTextBoxSelectColor, PartsEngine_SetMultiTextBoxSelectColor),
	    HLL_TODO_EXPORT(GetMultiTextBoxSelectR, PartsEngine_GetMultiTextBoxSelectR),
	    HLL_TODO_EXPORT(GetMultiTextBoxSelectG, PartsEngine_GetMultiTextBoxSelectG),
	    HLL_TODO_EXPORT(GetMultiTextBoxSelectB, PartsEngine_GetMultiTextBoxSelectB),
	    HLL_TODO_EXPORT(SetMultiTextBoxCGName, PartsEngine_SetMultiTextBoxCGName),
	    HLL_TODO_EXPORT(GetMultiTextBoxCGName, PartsEngine_GetMultiTextBoxCGName),
	    HLL_EXPORT(SetLayoutBoxLayoutType, PE_SetLayoutBoxLayoutType),
	    HLL_EXPORT(GetLayoutBoxLayoutType, PE_GetLayoutBoxLayoutType),
	    HLL_EXPORT(SetLayoutBoxReturn, PE_SetLayoutBoxReturn),
	    HLL_EXPORT(IsLayoutBoxReturn, PE_IsLayoutBoxReturn),
	    HLL_EXPORT(GetLayoutBoxReturnSize, PE_GetLayoutBoxReturnSize),
	    HLL_EXPORT(SetLayoutBoxAlign, PE_SetLayoutBoxAlign),
	    HLL_EXPORT(GetLayoutBoxAlign, PE_GetLayoutBoxAlign),
	    HLL_EXPORT(Parts_SetPartsCG, PE_SetPartsCG),
	    HLL_EXPORT(Parts_SetPartsCGThread, PartsEngine_SetPartsCGThread),
	    HLL_EXPORT(Parts_SetPartsFlatThread, PE_SetPartsFlat),
	    HLL_EXPORT(Parts_BuildPartsConstructionProcessThread, PE_BuildPartsConstructionProcess),
	    HLL_EXPORT(Parts_IsThreadLoading, PartsEngine_IsThreadLoading),
	    HLL_EXPORT(Parts_GetPartsCGName, PartsEngine_Parts_GetPartsCGName),
	    HLL_EXPORT(Parts_GetPartsCGDeform, PE_GetPartsCGDeform),
	    HLL_EXPORT(Parts_SetPartsCGSurfaceArea, PE_SetPartsCGSurfaceArea),
	    HLL_EXPORT(Parts_SetLoopCG, PE_SetLoopCG),
	    HLL_EXPORT(Parts_SetLoopCGSurfaceArea, PE_SetLoopCGSurfaceArea),
	    HLL_EXPORT(Parts_SetText, PE_SetText),
	    HLL_EXPORT(GetTextPartsText, PE_GetText),
	    HLL_EXPORT(GetPartsTextFontProperty, PE_GetPartsTextFontProperty),
	    HLL_EXPORT(Parts_AddPartsText, PE_AddPartsText),
	    HLL_TODO_EXPORT(Parts_DeletePartsTopTextLine, PartsEngine_Parts_DeletePartsTopTextLine),
	    HLL_EXPORT(Parts_SetPartsTextSurfaceArea, PE_SetPartsTextSurfaceArea),
	    HLL_TODO_EXPORT(Parts_SetPartsTextHighlight, PartsEngine_Parts_SetPartsTextHighlight),
	    HLL_TODO_EXPORT(Parts_AddPartsTextHighlight, PartsEngine_Parts_AddPartsTextHighlight),
	    HLL_TODO_EXPORT(Parts_ClearPartsTextHighlight, PartsEngine_Parts_ClearPartsTextHighlight),
	    HLL_TODO_EXPORT(Parts_SetPartsTextCountReturn, PartsEngine_Parts_SetPartsTextCountReturn),
	    HLL_TODO_EXPORT(Parts_GetPartsTextCountReturn, PartsEngine_Parts_GetPartsTextCountReturn),
	    HLL_EXPORT(Parts_SetFont, PE_SetFont),
	    HLL_EXPORT(Parts_SetPartsFontType, PE_SetPartsFontType),
	    HLL_EXPORT(Parts_SetPartsFontSize, PE_SetPartsFontSize),
	    HLL_EXPORT(Parts_SetPartsFontColor, PE_SetPartsFontColor),
	    HLL_EXPORT(Parts_SetPartsFontBoldWeight, PE_SetPartsFontBoldWeight),
	    HLL_EXPORT(Parts_SetPartsFontEdgeColor, PE_SetPartsFontEdgeColor),
	    HLL_EXPORT(Parts_SetPartsFontEdgeWeight, PE_SetPartsFontEdgeWeight),
	    HLL_EXPORT(Parts_SetTextCharSpace, PE_SetTextCharSpace),
	    HLL_EXPORT(Parts_GetTextCharSpace, PE_GetTextCharSpace),
	    HLL_EXPORT(Parts_SetTextLineSpace, PE_SetTextLineSpace),
	    HLL_EXPORT(Parts_SetHGaugeCG, PE_SetHGaugeCG),
	    HLL_EXPORT(Parts_SetHGaugeRate, PE_SetHGaugeRate),
	    HLL_EXPORT(Parts_GetHGaugeNumerator, PE_GetHGaugeNumerator),
	    HLL_EXPORT(Parts_GetHGaugeDenominator, PE_GetHGaugeDenominator),
	    HLL_EXPORT(Parts_SetHGaugeReverse, PE_SetHGaugeReverse),
	    HLL_EXPORT(Parts_IsHGaugeReverse, PE_IsHGaugeReverse),
	    HLL_EXPORT(Parts_SetVGaugeCG, PE_SetVGaugeCG),
	    HLL_EXPORT(Parts_SetVGaugeRate, PE_SetVGaugeRate),
	    HLL_EXPORT(Parts_SetHGaugeSurfaceArea, PE_SetHGaugeSurfaceArea),
	    HLL_EXPORT(Parts_SetVGaugeSurfaceArea, PE_SetVGaugeSurfaceArea),
	    HLL_EXPORT(Parts_SetNumeralCG, PE_SetNumeralCG),
	    HLL_EXPORT(Parts_SetNumeralLinkedCGNumberWidthWidthList, PE_SetNumeralLinkedCGNumberWidthWidthList),
	    HLL_TODO_EXPORT(Parts_SetNumeralFont, PartsEngine_Parts_SetNumeralFont),
	    HLL_EXPORT(Parts_SetNumeralNumber, PE_SetNumeralNumber),
	    HLL_EXPORT(Parts_GetNumeralNumber, PE_GetNumeralNumber),
	    HLL_EXPORT(Parts_SetNumeralShowComma, PE_SetNumeralShowComma),
	    HLL_EXPORT(Parts_SetNumeralSpace, PE_SetNumeralSpace),
	    HLL_EXPORT(Parts_SetNumeralLength, PE_SetNumeralLength),
	    HLL_EXPORT(Parts_SetNumeralSurfaceArea, PE_SetNumeralSurfaceArea),
	    HLL_EXPORT(Parts_SetPartsRectangleDetectionSize, PE_SetPartsRectangleDetectionSize),
	    HLL_TODO_EXPORT(Parts_SetPartsRectangleDetectionSurfaceArea, PartsEngine_Parts_SetPartsRectangleDetectionSurfaceArea),
	    HLL_EXPORT(Parts_SetPartsCGDetectionSize, PE_SetPartsCGDetectionSize),
	    HLL_TODO_EXPORT(Parts_SetPartsCGDetectionSurfaceArea, PartsEngine_Parts_SetPartsCGDetectionSurfaceArea),
	    HLL_EXPORT(Parts_SetPartsFlat, PE_SetPartsFlat),
	    HLL_EXPORT(Parts_IsPartsFlatEnd, PE_IsPartsFlatEnd),
	    HLL_EXPORT(Parts_GetPartsFlatCurrentFrameNumber, PE_GetPartsFlatCurrentFrameNumber),
	    HLL_EXPORT(Parts_BackPartsFlatBeginFrame, PE_BackPartsFlatBeginFrame),
	    HLL_EXPORT(Parts_StepPartsFlatFinalFrame, PE_StepPartsFlatFinalFrame),
	    HLL_EXPORT(Parts_SetPartsFlatSurfaceArea, PE_SetPartsFlatSurfaceArea),
	    HLL_EXPORT(Parts_SetPartsFlatAndStop, PE_SetPartsFlatAndStop),
	    HLL_EXPORT(Parts_StopPartsFlat, PE_StopPartsFlat),
	    HLL_EXPORT(Parts_StartPartsFlat, PE_StartPartsFlat),
	    HLL_EXPORT(Parts_GoFramePartsFlat, PE_GoFramePartsFlat),
	    HLL_EXPORT(Parts_GetPartsFlatEndFrame, PE_GetPartsFlatEndFrame),
	    HLL_EXPORT(Parts_ExistsFlatFile, PE_ExistsFlatFile),
	    HLL_TODO_EXPORT(Parts_GetPartsFlatDataInfo, PartsEngine_Parts_GetPartsFlatDataInfo),
	    HLL_TODO_EXPORT(Parts_ChangeFlatCG, PartsEngine_Parts_ChangeFlatCG),
	    HLL_TODO_EXPORT(Parts_ChangeFlatSound, PartsEngine_Parts_ChangeFlatSound),
	    HLL_EXPORT(Parts_ClearPartsConstructionProcess, PE_ClearPartsConstructionProcess),
	    HLL_EXPORT(Parts_AddCreateToPartsConstructionProcess, PE_AddCreateToPartsConstructionProcess),
	    HLL_EXPORT(Parts_AddCreatePixelOnlyToPartsConstructionProcess, PE_AddCreatePixelOnlyToPartsConstructionProcess),
	    HLL_EXPORT(Parts_AddCreateCGToProcess, PE_AddCreateCGToProcess),
	    HLL_EXPORT(Parts_AddFillToPartsConstructionProcess, PE_AddFillToPartsConstructionProcess),
	    HLL_EXPORT(Parts_AddFillAlphaColorToPartsConstructionProcess, PE_AddFillAlphaColorToPartsConstructionProcess),
	    HLL_EXPORT(Parts_AddFillAMapToPartsConstructionProcess, PE_AddFillAMapToPartsConstructionProcess),
	    HLL_EXPORT(Parts_AddFillWithAlphaToPartsConstructionProcess, PE_AddFillWithAlphaToPartsConstructionProcess),
	    HLL_EXPORT(Parts_AddFillGradationHorizonToPartsConstructionProcess, PE_AddFillGradationHorizonToPartsConstructionProcess),
	    HLL_EXPORT(Parts_AddDrawRectToPartsConstructionProcess, PE_AddDrawRectToPartsConstructionProcess),
	    HLL_EXPORT(Parts_AddDrawCutCGToPartsConstructionProcess, PE_AddDrawCutCGToPartsConstructionProcess),
	    HLL_EXPORT(Parts_AddCopyCutCGToPartsConstructionProcess, PE_AddCopyCutCGToPartsConstructionProcess),
	    HLL_EXPORT(Parts_AddGrayFilterToPartsConstructionProcess, PE_AddGrayFilterToPartsConstructionProcess),
	    HLL_TODO_EXPORT(Parts_AddAddFilterToPartsConstructionProcess, PartsEngine_Parts_AddAddFilterToPartsConstructionProcess),
	    HLL_TODO_EXPORT(Parts_AddMulFilterToPartsConstructionProcess, PartsEngine_Parts_AddMulFilterToPartsConstructionProcess),
	    HLL_TODO_EXPORT(Parts_AddDrawLineToPartsConstructionProcess, PartsEngine_Parts_AddDrawLineToPartsConstructionProcess),
	    HLL_EXPORT(Parts_BuildPartsConstructionProcess, PE_BuildPartsConstructionProcess),
	    HLL_EXPORT(AddPartsConstructionProcess, PartsEngine_AddPartsConstructionProcess),
	    HLL_EXPORT(Parts_AddDrawTextToPartsConstructionProcess, PE_AddDrawTextToPartsConstructionProcess),
	    HLL_EXPORT(Parts_AddCopyTextToPartsConstructionProcess, PE_AddCopyTextToPartsConstructionProcess),
	    HLL_EXPORT(Parts_SetPartsConstructionSurfaceArea, PE_SetPartsConstructionSurfaceArea),
	    HLL_EXPORT(Parts_CreateParts3DLayerPluginID, PE_CreateParts3DLayerPluginID),
	    HLL_EXPORT(Parts_GetParts3DLayerPluginID, PE_GetParts3DLayerPluginID),
	    HLL_EXPORT(Parts_ReleaseParts3DLayerPluginID, PE_ReleaseParts3DLayerPluginID),
	    HLL_EXPORT(Parts_SetPassCursor, PE_SetPassCursor),
	    HLL_EXPORT(Parts_SetClickable, PE_SetClickable),
	    HLL_TODO_EXPORT(Parts_SetResetTimerByChangeInputStatus, PartsEngine_Parts_SetResetTimerByChangeInputStatus),
	    HLL_EXPORT(Parts_SetDrag, PE_SetDrag),
	    HLL_EXPORT(Parts_SetWheelable, PE_SetWheelable),
	    HLL_EXPORT(Parts_SetSwipeType, PE_SetSwipeType),
	    HLL_EXPORT(Parts_GetSwipeType, PE_GetSwipeType),
	    HLL_EXPORT(Parts_StopSwipe, PE_StopSwipe),
	    HLL_EXPORT(Parts_SetParentPartsNumber, PE_SetParentPartsNumber),
	    HLL_EXPORT(Parts_SetInputState, PE_SetInputState),
	    HLL_EXPORT(Parts_SetOnCursorShowLinkPartsNumber, PE_SetOnCursorShowLinkPartsNumber),
	    HLL_TODO_EXPORT(Parts_SetSoundNumber, PartsEngine_Parts_SetSoundNumber),
	    HLL_EXPORT(Parts_SetPartsPixelDecide, PE_SetPartsPixelDecide),
	    HLL_EXPORT(Parts_GetPartsPassCursor, PE_GetPartsPassCursor),
	    HLL_EXPORT(Parts_GetPartsClickable, PE_GetPartsClickable),
	    HLL_TODO_EXPORT(Parts_GetResetTimerByChangeInputStatus, PartsEngine_Parts_GetResetTimerByChangeInputStatus),
	    HLL_TODO_EXPORT(Parts_GetPartsDrag, PartsEngine_Parts_GetPartsDrag),
	    HLL_EXPORT(Parts_GetParentPartsNumber, PE_GetParentPartsNumber),
	    HLL_EXPORT(SetUserComponentName, PE_SetUserComponentName),
	    HLL_EXPORT(GetUserComponentName, PE_GetUserComponentName),
	    HLL_EXPORT(SetUserComponentData, PE_SetUserComponentData),
	    HLL_EXPORT(GetUserComponentData, PE_GetUserComponentData),
	    HLL_EXPORT(Parts_GetInputState, PE_GetInputState),
	    HLL_TODO_EXPORT(Parts_GetOnCursorShowLinkPartsNumber, PartsEngine_Parts_GetOnCursorShowLinkPartsNumber),
	    HLL_TODO_EXPORT(Parts_GetSoundNumber, PartsEngine_Parts_GetSoundNumber),
	    HLL_TODO_EXPORT(Parts_IsPartsPixelDecide, PartsEngine_Parts_IsPartsPixelDecide),
	    HLL_EXPORT(Parts_IsCursorIn, PE_IsCursorIn),
	    HLL_TODO_EXPORT(SaveParts, PartsEngine_SaveParts),
	    HLL_TODO_EXPORT(LoadParts, PartsEngine_LoadParts),
	    // Evenicle
	    HLL_TODO_EXPORT(GetActiveParts, PartsEngine_GetActiveParts),
	    HLL_EXPORT(SetClickMissSoundName, PE_SetClickMissSoundName),
	    HLL_TODO_EXPORT(GetClickMissSoundName, PartsEngine_GetClickMissSoundName),
	    HLL_TODO_EXPORT(AddComponentMotionAddColor, PartsEngine_AddComponentMotionAddColor),
	    HLL_TODO_EXPORT(AddComponentMotionMulColor, PartsEngine_AddComponentMotionMulColor),
	    HLL_EXPORT(Parts_SetSoundName, PE_SetPartsSoundName),
	    HLL_TODO_EXPORT(Parts_GetSoundName, PartsEngine_Parts_GetSoundName),
	    HLL_TODO_EXPORT(Parts_SetPosForRate, PartsEngine_Parts_SetPosForRate),
	    HLL_TODO_EXPORT(Parts_IsPosForRate, PartsEngine_Parts_IsPosForRate),
	    HLL_EXPORT(SetButtonFlatName, PE_SetButtonFlatName),
	    HLL_EXPORT(GetButtonFlatName, PE_GetButtonFlatName),
	    HLL_EXPORT(SetCheckBoxFlatName, PE_SetCheckBoxFlatName),
	    HLL_EXPORT(GetCheckBoxFlatName, PE_GetCheckBoxFlatName),
	    HLL_EXPORT(RemoveActivityParts, PE_activity_remove_parts),
	    HLL_TODO_EXPORT(SetVScrollbarFlatName, PartsEngine_SetVScrollbarFlatName),
	    HLL_TODO_EXPORT(GetVScrollbarFlatName, PartsEngine_GetVScrollbarFlatName),
	    HLL_TODO_EXPORT(SetHScrollbarFlatName, PartsEngine_SetHScrollbarFlatName),
	    HLL_TODO_EXPORT(GetHScrollbarFlatName, PartsEngine_GetHScrollbarFlatName),
	    HLL_TODO_EXPORT(SetTextBoxBGColor, PartsEngine_SetTextBoxBGColor),
	    HLL_TODO_EXPORT(GetTextBoxBGR, PartsEngine_GetTextBoxBGR),
	    HLL_TODO_EXPORT(GetTextBoxBGG, PartsEngine_GetTextBoxBGG),
	    HLL_TODO_EXPORT(GetTextBoxBGB, PartsEngine_GetTextBoxBGB),
	    HLL_TODO_EXPORT(SetTextBoxReadOnlyBGColor, PartsEngine_SetTextBoxReadOnlyBGColor),
	    HLL_TODO_EXPORT(GetTextBoxReadOnlyBGR, PartsEngine_GetTextBoxReadOnlyBGR),
	    HLL_TODO_EXPORT(GetTextBoxReadOnlyBGG, PartsEngine_GetTextBoxReadOnlyBGG),
	    HLL_TODO_EXPORT(GetTextBoxReadOnlyBGB, PartsEngine_GetTextBoxReadOnlyBGB),
	    HLL_TODO_EXPORT(SetTextBoxFrameColor, PartsEngine_SetTextBoxFrameColor),
	    HLL_TODO_EXPORT(GetTextBoxFrameR, PartsEngine_GetTextBoxFrameR),
	    HLL_TODO_EXPORT(GetTextBoxFrameG, PartsEngine_GetTextBoxFrameG),
	    HLL_TODO_EXPORT(GetTextBoxFrameB, PartsEngine_GetTextBoxFrameB),
	    HLL_TODO_EXPORT(SetOpenTextBoxIME, PartsEngine_SetOpenTextBoxIME),
	    HLL_TODO_EXPORT(IsOpenTextBoxIME, PartsEngine_IsOpenTextBoxIME),
	    HLL_TODO_EXPORT(SetMultiTextBoxReadOnly, PartsEngine_SetMultiTextBoxReadOnly),
	    HLL_TODO_EXPORT(IsMultiTextBoxReadOnly, PartsEngine_IsMultiTextBoxReadOnly),
	    HLL_TODO_EXPORT(SetMultiTextBoxBGColor, PartsEngine_SetMultiTextBoxBGColor),
	    HLL_TODO_EXPORT(GetMultiTextBoxBGR, PartsEngine_GetMultiTextBoxBGR),
	    HLL_TODO_EXPORT(GetMultiTextBoxBGG, PartsEngine_GetMultiTextBoxBGG),
	    HLL_TODO_EXPORT(GetMultiTextBoxBGB, PartsEngine_GetMultiTextBoxBGB),
	    HLL_TODO_EXPORT(SetMultiTextBoxReadOnlyBGColor, PartsEngine_SetMultiTextBoxReadOnlyBGColor),
	    HLL_TODO_EXPORT(GetMultiTextBoxReadOnlyBGR, PartsEngine_GetMultiTextBoxReadOnlyBGR),
	    HLL_TODO_EXPORT(GetMultiTextBoxReadOnlyBGG, PartsEngine_GetMultiTextBoxReadOnlyBGG),
	    HLL_TODO_EXPORT(GetMultiTextBoxReadOnlyBGB, PartsEngine_GetMultiTextBoxReadOnlyBGB),
	    HLL_TODO_EXPORT(SetMultiTextBoxFrameColor, PartsEngine_SetMultiTextBoxFrameColor),
	    HLL_TODO_EXPORT(GetMultiTextBoxFrameR, PartsEngine_GetMultiTextBoxFrameR),
	    HLL_TODO_EXPORT(GetMultiTextBoxFrameG, PartsEngine_GetMultiTextBoxFrameG),
	    HLL_TODO_EXPORT(GetMultiTextBoxFrameB, PartsEngine_GetMultiTextBoxFrameB),
	    HLL_TODO_EXPORT(SetLayoutBoxReturnSizeForRate, PartsEngine_SetLayoutBoxReturnSizeForRate),
	    HLL_TODO_EXPORT(IsLayoutBoxReturnSizeForRate, PartsEngine_IsLayoutBoxReturnSizeForRate),
	    HLL_TODO_EXPORT(Parts_SetTextShowTime, PartsEngine_Parts_SetTextShowTime),
	    HLL_TODO_EXPORT(Parts_GetTextShowTime, PartsEngine_Parts_GetTextShowTime),
	    HLL_TODO_EXPORT(Parts_SetTextPos, PartsEngine_Parts_SetTextPos),
	    HLL_TODO_EXPORT(Parts_GetTextPos, PartsEngine_Parts_GetTextPos),
	    HLL_TODO_EXPORT(Parts_SetTextEnableTag, PartsEngine_Parts_SetTextEnableTag),
	    HLL_TODO_EXPORT(Parts_IsTextEnableTag, PartsEngine_Parts_IsTextEnableTag),
	    HLL_TODO_EXPORT(Parts_SetRubyFont, PartsEngine_Parts_SetRubyFont),
	    HLL_TODO_EXPORT(Parts_GetRubyFont, PartsEngine_Parts_GetRubyFont),
	    HLL_TODO_EXPORT(Parts_SetRubyCharSpace, PartsEngine_Parts_SetRubyCharSpace),
	    HLL_TODO_EXPORT(Parts_GetRubyCharSpace, PartsEngine_Parts_GetRubyCharSpace),
	    HLL_TODO_EXPORT(Parts_JumpFlatLabel, PartsEngine_Parts_JumpFlatLabel),
	    HLL_TODO_EXPORT(Parts_PlaySound, PartsEngine_Parts_PlaySound),
	    HLL_EXPORT(ClearBackScene, PE_ClearBackScene),
	    HLL_EXPORT(SetFontColorForBackScene, PE_SetFontColorForBackScene),
	    HLL_EXPORT(SetMulColorForBackScene, PE_SetMulColorForBackScene),
	    HLL_EXPORT(SetAlphaForBackScene, PE_SetAlphaForBackScene),
	    HLL_EXPORT(SetShowForBackScene, PE_SetShowForBackScene),
	    HLL_EXPORT(SaveBackScene, PE_SaveBackScene),
	    HLL_EXPORT(LoadBackScene, PE_LoadBackScene)
	    );

static struct ain_hll_function *get_fun(int libno, const char *name)
{
	int fno = ain_get_library_function(ain, libno, name);
	return fno >= 0 ? &ain->libraries[libno].functions[fno] : NULL;
}

static void PartsEngine_PreLink(void)
{
	struct ain_hll_function *fun;
	int libno = ain_get_library(ain, "PartsEngine");
	assert(libno >= 0);
	fun = get_fun(libno, "PlayPartsMovie");
	if (fun && fun->nr_arguments == 2)
		static_library_replace(&lib_PartsEngine, "PlayPartsMovie", PartsEngine_PlayPartsMovie_v6);

	fun = get_fun(libno, "SetNumeralFont");
	if (fun && fun->nr_arguments == 12 && fun->return_type.data == AIN_VOID &&
			fun->arguments[6].type.data == AIN_FLOAT && fun->arguments[10].type.data == AIN_FLOAT)
		static_library_replace(&lib_PartsEngine, "SetNumeralFont", PE_SetNumeralFont);

	fun = get_fun(libno, "AddDrawCutCGToPartsConstructionProcess");
	if (fun && fun->nr_arguments == 12) {
		static_library_replace(&lib_PartsEngine, "AddDrawCutCGToPartsConstructionProcess",
				PE_AddDrawCutCGToPartsConstructionProcess);
	}
	fun = get_fun(libno, "AddCopyCutCGToPartsConstructionProcess");
	if (fun && fun->nr_arguments == 12) {
		static_library_replace(&lib_PartsEngine, "AddCopyCutCGToPartsConstructionProcess",
				PE_AddCopyCutCGToPartsConstructionProcess);
	}
	fun = get_fun(libno, "Update");
	if (fun && fun->nr_arguments == 5) {
		static_library_replace(&lib_PartsEngine, "Update",
				PartsEngine_Update_Pascha3PC);
	}
	fun = get_fun(libno, "UpdateComponent");
	if (fun && fun->nr_arguments == 5) {
		static_library_replace(&lib_PartsEngine, "UpdateComponent",
				PartsEngine_UpdateComponent_v43);
	}
	fun = get_fun(libno, "AddMotionSound");
	if (fun && fun->nr_arguments == 2 && fun->arguments[0].type.data == AIN_STRING) {
		static_library_replace(&lib_PartsEngine, "AddMotionSound", PE_AddMotionSound_by_name);
	}
	fun = get_fun(libno, "SetLayoutBoxReturn");
	if (fun && fun->nr_arguments == 3 && fun->arguments[2].type.data == AIN_FLOAT) {
		static_library_replace(&lib_PartsEngine, "SetLayoutBoxReturn", NULL);
	}
	fun = get_fun(libno, "GetLayoutBoxReturnSize");
	if (fun && fun->return_type.data == AIN_FLOAT) {
		static_library_replace(&lib_PartsEngine, "GetLayoutBoxReturnSize",
				PartsEngine_GetLayoutBoxReturnSize_float);
	}
	if (get_fun(libno, "AddController")) {
		PE_enable_multi_controller();
	}
	parts_func_uses_rance9_ids = ain_get_function(ain, "PARTS_GetLayerIndex") < 0;
}
