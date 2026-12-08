/* Copyright (C) 2026 kichikuou <KichikuouChrome@gmail.com>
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

#include "system4.h"
#include "system4/archive.h"
#include "system4/buffer.h"
#include "system4/ex.h"
#include "system4/hashtable.h"
#include "system4/little_endian.h"
#include "system4/string.h"
#include "system4/utfsjis.h"
#include "system4/zlib.h"

#include "asset_manager.h"
#include "xsystem4.h"
#include "parts.h"
#include "parts_internal.h"
#include "vm/page.h"
#include "../hll/iarray.h"

enum pact_component_type {
	PACT_COMPONENT_BUTTON = 0,
	PACT_COMPONENT_CHECKBOX = 1,
	PACT_COMPONENT_VSCROLLBAR = 2,
	PACT_COMPONENT_HSCROLLBAR = 3,
	PACT_COMPONENT_MULTILINE_TEXT = 7,
	PACT_COMPONENT_LAYOUTBOX = 8,
	PACT_COMPONENT_RADIOBOX = 9,
	PACT_COMPONENT_SPRITE = 10,
};

enum pact_sprite_type {
	PACT_SPRITE_CG = 11,
	PACT_SPRITE_TEXT = 13,
	PACT_SPRITE_RECT = 17,
	PACT_SPRITE_CONSTRUCTION = 18,
	PACT_SPRITE_FLAT = 20,
};

enum pact_link {
	PACT_LINK_ALPHA_CLIPPER,
	PACT_LINK_ON_CURSOR_SHOW,
	PACT_LINK_SCROLL_POS_X,
	PACT_LINK_SCROLL_POS_Y,
	PACT_LINK_SCROLL_ALPHA,
	PACT_LINK_CHECKBOX_SHOW,
	PACT_NR_LINKS
};

#define PACT_NR_MOTIONS 11

struct activity_names {
	int count;
	const char **values;
};

struct activity_part {
	const char *name;
	int number;  // assigned at load time, not read from the .pact file
	struct activity_names children;
	const char *links[PACT_NR_LINKS];
	struct activity_names radio_members;
};

struct activity_intent {
	const char *name;
	struct activity_names destinations;
	int type;
};

struct activity_function_pair {
	const char *map_id;
	const char *function;
};

struct activity_function_state {
	int state;
	int nr_pairs;
	struct activity_function_pair *pairs;
};

struct activity_functions {
	const char *name;
	int nr_states;
	struct activity_function_state *states;
};

struct activity {
	int nr_owned_strings;
	struct string **owned_strings;
	uint8_t *image;  // owns the strings that the other fields point to
	struct ex *ex;   // owns strings for .pactex activities
	int nr_parts;
	struct activity_part *parts;
	int nr_intents;
	struct activity_intent *intents;
	int nr_functions;
	struct activity_functions *functions;
	int nr_end_keys;
	int *end_keys;
};

static struct activity_names pact_names(struct buffer *r)
{
	struct activity_names names = { .count = buffer_read_int32(r) };
	names.values = xcalloc(names.count, sizeof(*names.values));
	for (int i = 0; i < names.count; i++)
		names.values[i] = buffer_skip_string(r);
	return names;
}

static void pact_skip_names(struct buffer *r)
{
	int count = buffer_read_int32(r);
	for (int i = 0; i < count; i++)
		buffer_skip_string(r);
}

static void pact_skip_int_list(struct buffer *r)
{
	int count = buffer_read_int32(r);
	buffer_skip(r, (size_t)count * 4);
}

static void pact_skip(struct buffer *r, const char *schema)
{
	for (; *schema; schema++) {
		switch (*schema) {
		case 'i': case 'f': buffer_skip(r, 4); break;
		case 'b': buffer_skip(r, 1); break;
		case 's': buffer_skip_string(r); break;
		}
	}
}

static struct string *pact_string(struct buffer *r)
{
	return cstr_to_string(buffer_skip_string(r));
}

static SDL_Rect pact_surface_rect(struct buffer *r)
{
	SDL_Rect rect;
	rect.x = buffer_read_int32(r);
	rect.y = buffer_read_int32(r);
	rect.w = buffer_read_int32(r);
	rect.h = buffer_read_int32(r);
	return rect;
}

static void activity_set_surface(struct parts *p, int state, SDL_Rect rect)
{
	parts_set_surface_area(p, &p->sprites[state].common, rect.x, rect.y, rect.w, rect.h);
}

static void activity_set_cg(struct parts *p, int state, const char *name)
{
	struct string *s = cstr_to_string(name);
	struct parts_cg *cg = parts_get_cg(p, state);
	if (*name)
		parts_cg_set(p, cg, s);
	else
		cg->name = string_ref(s);
	free_string(s);
}

static void pact_sprite_cg(struct buffer *r, struct parts *p, int state)
{
	const char *name = buffer_skip_string(r);
	int deform = buffer_read_int32(r);
	SDL_Rect surface = pact_surface_rect(r);
	if (!p)
		return;
	activity_set_cg(p, state, name);
	p->sprite_deform = deform;
	activity_set_surface(p, state, surface);
}

struct pact_text_decoration {
	int face;
	int size;
	SDL_Color color;
	float bold_width;
	float edge_width;
	SDL_Color edge_color;
	int font_spacing;
	int line_space;
};

static SDL_Color pact_color(struct buffer *r)
{
	int red = buffer_read_int32(r);
	int green = buffer_read_int32(r);
	int blue = buffer_read_int32(r);
	return (SDL_Color){red, green, blue, 255};
}

static SDL_Color pact_color_bgr(struct buffer *r)
{
	int blue = buffer_read_int32(r);
	int green = buffer_read_int32(r);
	int red = buffer_read_int32(r);
	return (SDL_Color){red, green, blue, 255};
}

static struct pact_text_decoration pact_decoration(struct buffer *r)
{
	struct pact_text_decoration d;
	d.face = buffer_read_int32(r);
	d.size = buffer_read_int32(r);
	d.color = pact_color(r);
	d.bold_width = buffer_read_float(r);
	d.edge_width = buffer_read_float(r);
	d.edge_color = pact_color(r);
	d.font_spacing = buffer_read_int32(r);
	d.line_space = buffer_read_int32(r);
	return d;
}

static void pact_sprite_text(struct buffer *r, struct parts *p, int state)
{
	struct pact_text_decoration d = pact_decoration(r);
	pact_decoration(r);  // ruby decoration
	pact_skip(r, "biii");  // count return, elapsed time, show time, text pos
	SDL_Rect surface = pact_surface_rect(r);
	int nr_highlights = buffer_read_int32(r);
	buffer_skip(r, (size_t)nr_highlights * 20);  // start, length, r, g, b
	struct string *text = pact_string(r);
	pact_skip(r, "bb");  // enable tag, join dashes
	if (p) {
		struct parts_text *t = parts_get_text(p, state);
		t->ts.face = d.face;
		t->ts.size = d.size;
		t->ts.color = d.color;
		t->ts.bold_width = d.bold_width;
		t->ts.weight = d.bold_width * 1000;
		text_style_set_edge_width(&t->ts, d.edge_width);
		t->ts.edge_color = d.edge_color;
		t->ts.font_spacing = d.font_spacing;
		t->line_space = d.line_space;
		parts_text_append(p, t, text);
		activity_set_surface(p, state, surface);
	}
	free_string(text);
}

static void pact_sprite_rect(struct buffer *r, struct parts *p, int state)
{
	pact_skip(r, "bffffffff");  // detection mode, 4 vertices (x, y)
	SDL_Rect surface = pact_surface_rect(r);
	if (!p)
		return;
	parts_get_sprite(p, state, PARTS_SPRITE_RECT_DETECTION);
	activity_set_surface(p, state, surface);
}

static void pact_process_dest(struct buffer *r, struct parts_cp_command *cmd)
{
	cmd->dx = buffer_read_int32(r);
	cmd->dy = buffer_read_int32(r);
	cmd->dw = buffer_read_int32(r);
	cmd->dh = buffer_read_int32(r);
}

static void pact_process_color(struct buffer *r, struct parts_cp_command *cmd)
{
	cmd->r = buffer_read_int32(r);
	cmd->g = buffer_read_int32(r);
	cmd->b = buffer_read_int32(r);
}

static void pact_process_text(struct buffer *r, struct parts_cp_command *cmd)
{
	cmd->dx = buffer_read_int32(r);
	cmd->dy = buffer_read_int32(r);
	cmd->text = pact_string(r);
	cmd->font_type = buffer_read_int32(r);
	cmd->font_size = buffer_read_int32(r);
	cmd->font_r = buffer_read_int32(r);
	cmd->font_g = buffer_read_int32(r);
	cmd->font_b = buffer_read_int32(r);
	cmd->bold_weight = buffer_read_float(r);
	cmd->edge_r = buffer_read_int32(r);
	cmd->edge_g = buffer_read_int32(r);
	cmd->edge_b = buffer_read_int32(r);
	cmd->edge_weight = buffer_read_float(r);
	cmd->char_space = buffer_read_int32(r);
	cmd->line_space = buffer_read_int32(r);
}

static void pact_process_cut_cg(struct buffer *r, struct parts_cp_command *cmd)
{
	cmd->cg_name = pact_string(r);
	pact_process_dest(r, cmd);
	cmd->sx = buffer_read_int32(r);
	cmd->sy = buffer_read_int32(r);
	cmd->sw = buffer_read_int32(r);
	cmd->sh = buffer_read_int32(r);
	cmd->interp_type = buffer_read_int32(r);
}

static bool pact_process(struct buffer *r, struct parts *p, int state)
{
	struct parts_cp_command cmd = { .type = buffer_read_int32(r) };
	switch (cmd.type) {
	case PARTS_CP_CMD_CREATE:
	case PARTS_CP_CMD_CREATE_PIXEL_ONLY:
		cmd.dw = buffer_read_int32(r);
		cmd.dh = buffer_read_int32(r);
		break;
	case PARTS_CP_CMD_CREATE_CG:
		cmd.cg_name = pact_string(r);
		break;
	case PARTS_CP_CMD_FILL:
	case PARTS_CP_CMD_DRAW_RECT:
		pact_process_dest(r, &cmd);
		pact_process_color(r, &cmd);
		break;
	case PARTS_CP_CMD_FILL_ALPHA_COLOR:
	case PARTS_CP_CMD_FILL_WITH_ALPHA:
		pact_process_dest(r, &cmd);
		pact_process_color(r, &cmd);
		cmd.a = buffer_read_int32(r);
		break;
	case PARTS_CP_CMD_FILL_AMAP:
		pact_process_dest(r, &cmd);
		cmd.a = buffer_read_int32(r);
		break;
	case PARTS_CP_CMD_DRAW_TEXT:
	case PARTS_CP_CMD_COPY_TEXT:
		pact_process_text(r, &cmd);
		break;
	case PARTS_CP_CMD_CUT_CG_BLEND:
	case PARTS_CP_CMD_CUT_CG_COPY:
	case PARTS_CP_CMD_CUT_CG_SCALE_BLEND:
	case PARTS_CP_CMD_CUT_CG_SCALE_COPY:
		pact_process_cut_cg(r, &cmd);
		break;
	case PARTS_CP_CMD_GRAY_FILTER:
		pact_process_dest(r, &cmd);
		cmd.full_size = buffer_read_u8(r);
		break;
	case PARTS_CP_CMD_FILL_GRADATION_HORIZON:
		pact_skip(r, "iiiiiiiiii");
		break;
	case PARTS_CP_CMD_ADD_FILTER:
	case PARTS_CP_CMD_MUL_FILTER:
		pact_skip(r, "iiiiiiib");
		break;
	case PARTS_CP_CMD_DRAW_LINE:
		pact_skip(r, "iiiiiiii");
		break;
	default:
		WARNING("Unsupported construction process command %d", cmd.type);
		return false;
	}
	if (p)
		PE_add_construct_process(p->no, state + 1, &cmd);
	if (cmd.text)
		free_string(cmd.text);
	if (cmd.cg_name)
		free_string(cmd.cg_name);
	return true;
}

static bool pact_sprite_construction(struct buffer *r, struct parts *p, int state)
{
	if (p)
		parts_get_construction_process(p, state);
	int count = buffer_read_int32(r);
	for (int i = 0; i < count; i++) {
		if (!pact_process(r, p, state))
			return false;
	}
	SDL_Rect surface = pact_surface_rect(r);
	if (p) {
		parts_build_construction_process(p, &p->sprites[state].cproc);
		activity_set_surface(p, state, surface);
	}
	return true;
}

static void pact_sprite_flat(struct buffer *r, struct parts *p, int state)
{
	struct string *name = pact_string(r);
	SDL_Rect surface = pact_surface_rect(r);
	for (int list = 0; list < 2; list++) {
		int count = buffer_read_int32(r);
		for (int i = 0; i < count; i++)
			pact_skip(r, "ss");  // resource substitutions
	}
	float speed = buffer_read_float(r);
	if (p) {
		struct parts_flat *f = parts_get_flat(p, state);
		if (name->size)
			parts_flat_load(p, f, name);
		f->update_speed_rate = speed;
		activity_set_surface(p, state, surface);
	}
	free_string(name);
}

static bool pact_sprite(struct buffer *r, struct parts *p, int state)
{
	int type = buffer_read_int32(r);
	switch (type) {
	case PACT_SPRITE_CG:
		pact_sprite_cg(r, p, state);
		return true;
	case PACT_SPRITE_TEXT:
		pact_sprite_text(r, p, state);
		return true;
	case PACT_SPRITE_RECT:
		pact_sprite_rect(r, p, state);
		return true;
	case PACT_SPRITE_CONSTRUCTION:
		return pact_sprite_construction(r, p, state);
	case PACT_SPRITE_FLAT:
		pact_sprite_flat(r, p, state);
		return true;
	default:
		WARNING("Unsupported sprite type %d", type);
		return false;
	}
}

static void pact_button(struct buffer *r, struct parts *p, bool checkbox)
{
	struct parts_button *button = checkbox ? NULL : parts_get_button(p);
	struct parts_checkbox *cb = checkbox ? parts_get_checkbox(p) : NULL;
	struct parts_button_style *s = checkbox ? &cb->style : &button->style;
	s->w = buffer_read_int32(r);
	s->h = buffer_read_int32(r);
	if (checkbox)
		cb->checked = buffer_read_u8(r);
	else
		button->enabled = buffer_read_u8(r);
	s->r = buffer_read_int32(r);
	s->g = buffer_read_int32(r);
	s->b = buffer_read_int32(r);
	s->font.face = buffer_read_int32(r);
	s->font.size = buffer_read_int32(r);
	s->font.color = pact_color_bgr(r);
	s->font.bold_width = buffer_read_float(r);
	text_style_set_edge_width(&s->font, buffer_read_float(r));
	s->font.edge_color = pact_color_bgr(r);
	free_string(s->cg_name);
	free_string(s->flat_name);
	free_string(s->text);
	s->cg_name = pact_string(r);
	s->flat_name = pact_string(r);
	s->text = pact_string(r);
	s->text_align = buffer_read_int32(r);
	if (checkbox)
		cb->button_mode = buffer_read_u8(r);
	s->font.font_spacing = buffer_read_int32(r);
	s->line_space = buffer_read_int32(r);
	if (checkbox)
		parts_checkbox_rebuild(p);
	else
		parts_button_rebuild(p);
}

static void pact_scrollbar(struct buffer *r, struct parts *p, bool horizontal)
{
	struct parts_scrollbar *s = parts_get_scrollbar(p, horizontal);
	s->length = buffer_read_int32(r);
	s->thickness = buffer_read_int32(r);
	s->leading = buffer_read_int32(r);
	s->trailing = buffer_read_int32(r);
	s->total_size = buffer_read_int32(r);
	s->view_size = buffer_read_int32(r);
	s->pos = buffer_read_int32(r);
	s->rate = buffer_read_float(r);
	s->move_size = buffer_read_int32(r);
	free_string(s->cg_name);
	s->cg_name = pact_string(r);
	buffer_skip_string(r); // Flat-backed scrollbar rendering is not implemented.
	parts_scrollbar_rebuild(p);
}

static void pact_layoutbox(struct buffer *r, struct parts *p)
{
	struct parts_layoutbox *l = parts_get_layoutbox(p);
	l->layout_type = buffer_read_int32(r);
	l->wrap = buffer_read_u8(r);
	l->wrap_size = buffer_read_float(r);
	pact_skip(r, "b");  // ReturnSizeForRate
	l->align = buffer_read_int32(r);
	l->padding_top = buffer_read_int32(r);
	l->padding_bottom = buffer_read_int32(r);
	l->padding_left = buffer_read_int32(r);
	l->padding_right = buffer_read_int32(r);
}

static bool pact_sprite_component(struct buffer *r, struct parts *p)
{
	pact_skip(r, "b");  // !lock_input_state (unused)
	int count = buffer_read_int32(r);
	for (int i = 0; i < count; i++) {
		// Slot 0 is unused.
		int state = i - 1;
		if (!pact_sprite(r, parts_state_valid(state) ? p : NULL, state))
			return false;
	}
	return true;
}

static bool pact_component(struct buffer *r, struct parts *p, int *component_type)
{
	int type = *component_type = buffer_read_int32(r);
	switch (type) {
	case PACT_COMPONENT_BUTTON:
	case PACT_COMPONENT_CHECKBOX:
		pact_button(r, p, type == PACT_COMPONENT_CHECKBOX);
		return true;
	case PACT_COMPONENT_VSCROLLBAR:
	case PACT_COMPONENT_HSCROLLBAR:
		pact_scrollbar(r, p, type == PACT_COMPONENT_HSCROLLBAR);
		return true;
	case PACT_COMPONENT_MULTILINE_TEXT:
		pact_skip(r, "iiiiiiiffiiibsiiiiiiiiiiiiiiisii");
		return true;
	case PACT_COMPONENT_LAYOUTBOX:
		pact_layoutbox(r, p);
		return true;
	case PACT_COMPONENT_RADIOBOX:
		pact_skip_int_list(r);  // radio member numbers (unused for .pact)
		parts_get_radiobox(p);
		return true;
	case PACT_COMPONENT_SPRITE:
		return pact_sprite_component(r, p);
	default:
		WARNING("Unsupported component type %d", type);
		return false;
	}
}

static void pact_skip_motion_entries(struct buffer *r)
{
	int count = buffer_read_int32(r);
	for (int i = 0; i < count; i++)
		pact_skip(r, "ssiiii");
}

static void pact_skip_motion(struct buffer *r)
{
	pact_skip_motion_entries(r);
	int count = buffer_read_int32(r);
	for (int i = 0; i < count; i++)
		pact_skip_motion_entries(r);
}

static void pact_common(struct buffer *r, struct parts *p)
{
	p->delegate_index = buffer_read_int32(r);
	p->want_save = buffer_read_u8(r);
	p->lock_input_state = buffer_read_u8(r);
	p->local.pos.x = buffer_read_float(r);
	p->local.pos.y = buffer_read_float(r);
	p->local.z = buffer_read_int32(r);
	p->origin_mode = buffer_read_int32(r);
	p->local.show = buffer_read_u8(r);
	p->message_window = buffer_read_u8(r);
	p->local.alpha = buffer_read_int32(r);
	p->local.add_color.r = buffer_read_int32(r);
	p->local.add_color.g = buffer_read_int32(r);
	p->local.add_color.b = buffer_read_int32(r);
	p->local.multiply_color.r = buffer_read_int32(r);
	p->local.multiply_color.g = buffer_read_int32(r);
	p->local.multiply_color.b = buffer_read_int32(r);
	p->draw_filter = buffer_read_int32(r);
	p->local.scale.x = buffer_read_float(r);
	p->local.scale.y = buffer_read_float(r);
	p->local.rotation.x = buffer_read_float(r);
	p->local.rotation.y = buffer_read_float(r);
	p->local.rotation.z = buffer_read_float(r);
	p->margin_top = buffer_read_int32(r);
	p->margin_bottom = buffer_read_int32(r);
	p->margin_left = buffer_read_int32(r);
	p->margin_right = buffer_read_int32(r);
	pact_skip(r, "iiiiii");  // link part numbers (unused for .pact)
	pact_skip(r, "ibi");  // texture filter, mipmap, message skip speedup
	pact_skip(r, "i");  // parent (unused for .pact)
	pact_skip_int_list(r);  // children (unused for .pact)
	pact_skip(r, "ii");  // unknown
	for (int i = 0; i < PACT_NR_MOTIONS; i++)
		pact_skip_motion(r);
	pact_skip(r, "ii");  // unknown
	for (int i = 0; i < PACT_NR_MOTIONS; i++)
		pact_skip_motion(r);
	pact_skip_int_list(r);  // unknown
	pact_skip_int_list(r);  // unknown
	p->clickable = buffer_read_u8(r);
	p->pass_cursor = buffer_read_u8(r);
	p->draggable = buffer_read_u8(r);
	pact_skip(r, "bb");  // unknown
	for (int state = 0; state <= PARTS_NR_STATES; state++) {
		struct string *name = cstr_to_string(buffer_skip_string(r));
		// Slot 0 is unused.
		if (state != 0)
			PE_SetPartsSoundName(p->no, name, state);
		free_string(name);
	}
	pact_skip(r, "iiii");  // ResetTimerByChangeInputStatus for each state
}

static bool pact_part(struct buffer *r, struct activity_part *part)
{
	part->number = PE_GetFreeNumber();
	part->name = buffer_skip_string(r);
	part->children = pact_names(r);
	for (int i = 0; i < PACT_NR_LINKS; i++) {
		if (buffer_read_u8(r))
			part->links[i] = buffer_skip_string(r);
	}
	struct parts *p = parts_get(part->number);
	pact_common(r, p);
	int component_type;
	if (!pact_component(r, p, &component_type))
		return false;
	if (component_type == PACT_COMPONENT_RADIOBOX)
		part->radio_members = pact_names(r);
	parts_component_dirty(p);
	parts_dirty(p);
	return true;
}

static void pact_intents(struct buffer *r, struct activity *a)
{
	a->nr_intents = buffer_read_int32(r);
	a->intents = xcalloc(a->nr_intents, sizeof(*a->intents));
	for (int i = 0; i < a->nr_intents; i++) {
		a->intents[i].name = buffer_skip_string(r);
		a->intents[i].destinations = pact_names(r);
		a->intents[i].type = buffer_read_int32(r);
	}
}

static void pact_function_state(struct buffer *r, struct activity_function_state *s)
{
	s->state = buffer_read_int32(r);
	s->nr_pairs = buffer_read_int32(r);
	s->pairs = xcalloc(s->nr_pairs, sizeof(*s->pairs));
	for (int i = 0; i < s->nr_pairs; i++) {
		s->pairs[i].map_id = buffer_skip_string(r);
		s->pairs[i].function = buffer_skip_string(r);
	}
}

static void pact_functions(struct buffer *r, struct activity *a)
{
	a->nr_functions = buffer_read_int32(r);
	a->functions = xcalloc(a->nr_functions, sizeof(*a->functions));
	for (int i = 0; i < a->nr_functions; i++) {
		struct activity_functions *f = &a->functions[i];
		f->name = buffer_skip_string(r);
		f->nr_states = buffer_read_int32(r);
		f->states = xcalloc(f->nr_states, sizeof(*f->states));
		for (int j = 0; j < f->nr_states; j++)
			pact_function_state(r, &f->states[j]);
	}
}

static void pact_end_keys(struct buffer *r, struct activity *a)
{
	a->nr_end_keys = buffer_read_int32(r);
	a->end_keys = xcalloc(a->nr_end_keys, sizeof(*a->end_keys));
	for (int i = 0; i < a->nr_end_keys; i++)
		a->end_keys[i] = buffer_read_int32(r);
}

static struct activity_part *activity_find_part_by_name(struct activity *a, const char *name)
{
	for (int i = 0; i < a->nr_parts; i++) {
		if (!strcmp(a->parts[i].name, name))
			return &a->parts[i];
	}
	return NULL;
}

static int activity_part_number(struct activity *a, const char *name)
{
	struct activity_part *part = name ? activity_find_part_by_name(a, name) : NULL;
	return part ? part->number : 0;
}

static bool activity_restore_radiobox(struct activity *a, struct activity_part *entry)
{
	int count = entry->radio_members.count;
	if (!count)
		return true;
	int *members = xcalloc(count, sizeof(*members));
	for (int i = 0; i < count; i++) {
		members[i] = activity_part_number(a, entry->radio_members.values[i]);
		if (!members[i]) {
			free(members);
			return false;
		}
	}
	struct parts_radiobox *box = parts_get_radiobox(parts_get(entry->number));
	box->count = count;
	box->members = members;
	return true;
}

static bool activity_restore_links(struct activity *a)
{
	for (int i = 0; i < a->nr_parts; i++) {
		struct activity_part *entry = &a->parts[i];
		struct parts *p = parts_get(entry->number);
		for (int j = 0; j < entry->children.count; j++) {
			int child_no = activity_part_number(a, entry->children.values[j]);
			if (!child_no)
				return false;
			struct parts *child = parts_get(child_no);
			parts_set_parent(child, p);
			parts_component_dirty(child);
		}
		int link_numbers[PACT_NR_LINKS];
		for (int j = 0; j < PACT_NR_LINKS; j++) {
			link_numbers[j] = activity_part_number(a, entry->links[j]);
			if (entry->links[j] && !link_numbers[j])
				return false;
		}
		if (link_numbers[PACT_LINK_ALPHA_CLIPPER])
			PE_SetPartsAlphaClipperPartsNumber(entry->number,
					link_numbers[PACT_LINK_ALPHA_CLIPPER]);
		if (link_numbers[PACT_LINK_ON_CURSOR_SHOW])
			PE_SetOnCursorShowLinkPartsNumber(entry->number,
					link_numbers[PACT_LINK_ON_CURSOR_SHOW]);
		p->checkbox_show_link = link_numbers[PACT_LINK_CHECKBOX_SHOW];
		if (!activity_restore_radiobox(a, entry))
			return false;
	}
	return true;
}

static bool activity_deserialize(struct activity *a, struct buffer *r)
{
	int version = buffer_read_int32(r);
	if (version != 6 && version != 7) {
		WARNING("Unsupported activity version %d", version);
		return false;
	}
	pact_skip(r, "i");  // unknown, always 1
	a->nr_parts = buffer_read_int32(r);
	a->parts = xcalloc(a->nr_parts, sizeof(*a->parts));
	for (int i = 0; i < a->nr_parts; i++) {
		if (!pact_part(r, &a->parts[i]))
			return false;
	}
	if (!activity_restore_links(a))
		return false;
	pact_skip_names(r);  // ClosePartsName
	pact_intents(r, a);
	pact_functions(r, a);
	pact_end_keys(r, a);
	return true;
}

static void activity_free(struct activity *a)
{
	if (!a) return;
	for (int i = 0; i < a->nr_owned_strings; i++) free_string(a->owned_strings[i]);
	free(a->owned_strings);
	for (int i = 0; i < a->nr_parts; i++) {
		free(a->parts[i].children.values);
		free(a->parts[i].radio_members.values);
	}
	for (int i = 0; i < a->nr_intents; i++)
		free(a->intents[i].destinations.values);
	for (int i = 0; i < a->nr_functions; i++) {
		for (int j = 0; j < a->functions[i].nr_states; j++)
			free(a->functions[i].states[j].pairs);
		free(a->functions[i].states);
	}
	free(a->parts);
	free(a->intents);
	free(a->functions);
	free(a->end_keys);
	free(a->image);
	if (a->ex)
		ex_free(a->ex);
	free(a);
}

static int pactex_leaf_int(struct ex_tree *t, uint32_t idx, int dflt)
{
	if (!t || t->is_leaf || idx >= t->nr_children) return dflt;
	struct ex_tree *c = &t->children[idx];
	if (!c->is_leaf) return dflt;
	if (c->leaf.value.type == EX_INT) return c->leaf.value.i;
	if (c->leaf.value.type == EX_FLOAT) return (int)c->leaf.value.f;
	return dflt;
}

static float pactex_leaf_float(struct ex_tree *t, uint32_t idx, float dflt)
{
	if (!t || t->is_leaf || idx >= t->nr_children) return dflt;
	struct ex_tree *c = &t->children[idx];
	if (!c->is_leaf) return dflt;
	if (c->leaf.value.type == EX_FLOAT) return c->leaf.value.f;
	if (c->leaf.value.type == EX_INT) return (float)c->leaf.value.i;
	return dflt;
}

static struct string *pactex_leaf_str(struct ex_tree *t, uint32_t idx)
{
	if (!t || t->is_leaf || idx >= t->nr_children) return NULL;
	struct ex_tree *c = &t->children[idx];
	if (!c->is_leaf || c->leaf.value.type != EX_STRING) return NULL;
	return c->leaf.value.s;
}

static struct ex_list *pactex_leaf_list(struct ex_tree *t, uint32_t idx)
{
	if (!t || t->is_leaf || idx >= t->nr_children) return NULL;
	struct ex_tree *c = &t->children[idx];
	if (!c->is_leaf || c->leaf.value.type != EX_LIST) return NULL;
	return c->leaf.value.list;
}

static int pactex_list_int(struct ex_list *l, uint32_t idx, int dflt)
{
	if (!l || idx >= l->nr_items) return dflt;
	struct ex_value *v = &l->items[idx].value;
	if (v->type == EX_INT) return v->i;
	if (v->type == EX_FLOAT) return (int)v->f;
	return dflt;
}

static float pactex_list_float(struct ex_list *l, uint32_t idx, float dflt)
{
	if (!l || idx >= l->nr_items) return dflt;
	struct ex_value *v = &l->items[idx].value;
	if (v->type == EX_FLOAT) return v->f;
	if (v->type == EX_INT) return (float)v->i;
	return dflt;
}

static uint32_t pactex_field(struct ex_tree *tree, const char *name)
{
	struct ex_tree *child = ex_tree_get_child(tree, name);
	return child ? (uint32_t)(child - tree->children) : UINT32_MAX;
}

static uint32_t pactex_field_or(struct ex_tree *tree, const char *name, uint32_t fallback)
{
	uint32_t field = pactex_field(tree, name);
	return field == UINT32_MAX ? fallback : field;
}

static void pactex_apply_construction(int no, struct ex_tree *tree, int state)
{
	struct ex_list *surface = pactex_leaf_list(tree, 1);
	struct ex_tree *steps = &tree->children[2];
	PE_SetComponentType(no, 26, state);
	int w = 0, h = 0;
	for (uint32_t i = 0; i < steps->nr_children; i++) {
		struct ex_tree *step = &steps->children[i];
		// Pactex stores named fields, and the same release emits several
		// different orders for these construction records.
#define FIELD(name) pactex_field(step, name)
		int command = pactex_leaf_int(step, FIELD("\xa5\xb3\xa5\xde\xa5\xf3\xa5\xc9"), -1);
		if (!((command >= PARTS_CP_CMD_CREATE && command <= PARTS_CP_CMD_GRAY_FILTER) ||
			command == PARTS_CP_CMD_MUL_AMAP_GRADATION_HORIZON ||
			command == PARTS_CP_CMD_MUL_AMAP_GRADATION_VERTICAL ||
			command == PARTS_CP_CMD_HBLUR_FILTER || command == PARTS_CP_CMD_VBLUR_FILTER ||
			command == PARTS_CP_CMD_CG_BLEND || command == PARTS_CP_CMD_DRAW_CIRCLE_AMAP ||
			command == PARTS_CP_CMD_FILL_CIRCLE_AMAP || command == PARTS_CP_CMD_FILL_CIRCLE_ALPHA_BLEND ||
			command == PARTS_CP_CMD_FILL_RECT_WITH_ALPHA ||
			command == PARTS_CP_CMD_FILL_CIRCLE_AMAP_IN_RECT ||
			command == PARTS_CP_CMD_FILL_CIRCLE_ALPHA_BLEND_IN_RECT ||
			command == PARTS_CP_CMD_FILL_PIE_WITH_ALPHA_IN_RECT ||
			command == PARTS_CP_CMD_ONLY_ALPHA_TEXT || command == PARTS_CP_CMD_ALPHA_BLEND_TEXT))
			continue;
#define FONT "\xa5\xd5\xa5\xa9\xa5\xf3\xa5\xc8"
#define EDGE "\xbf\x46\xc8\xa1\xa4\xea"
		struct ex_list *src = pactex_leaf_list(step, FIELD("\xd4\xaa\xbe\xd8\xd0\xce"));
		struct ex_list *dst = pactex_leaf_list(step, FIELD("\xcf\xc8\xbe\xd8\xd0\xce"));
		struct ex_list *color = pactex_leaf_list(step, FIELD("\xc9\xab\xa3\xb1"));
		struct ex_list *color2 = pactex_leaf_list(step, FIELD("\xc9\xab\xa3\xb2"));
		struct ex_list *radius = pactex_leaf_list(step, FIELD("\xb0\xeb\xbe\xb6"));
		struct ex_list *rounding = pactex_leaf_list(step, FIELD("\xcd\xe8\xa4\xe1"));
		struct ex_list *arc = pactex_leaf_list(step, FIELD("\x83\xd2\xbb\xa1\xbd\xc7\xb6\xc8"));
		struct ex_list *font_color = pactex_leaf_list(step, FIELD(FONT "\xc9\xab"));
		struct ex_list *edge_color = pactex_leaf_list(step, FIELD(FONT EDGE "\xc9\xab"));
		uint32_t char_space = FIELD("\xd7\xd6\xe9\x67\xb8\xf4");
		if (char_space == UINT32_MAX)
			char_space = FIELD("\xce\xc4\xd7\xd6\xe9\x67\xb8\xf4");
		struct parts_cp_command cmd = {
			.type = command,
			.interp_type = pactex_leaf_int(step, FIELD("\xd1\x61\xe9\x67\xa5\xbf\xa5\xa4\xa5\xd7"), 0),
			.sx = pactex_list_int(src, 0, 0), .sy = pactex_list_int(src, 1, 0),
			.sw = pactex_list_int(src, 2, 0), .sh = pactex_list_int(src, 3, 0),
			.dx = pactex_list_int(dst, 0, 0), .dy = pactex_list_int(dst, 1, 0),
			.dx2 = pactex_list_int(dst, 2, 0), .dy2 = pactex_list_int(dst, 3, 0),
			.dw = pactex_list_int(dst, 4, 0), .dh = pactex_list_int(dst, 5, 0),
			.r = pactex_list_int(color, 0, 0), .g = pactex_list_int(color, 1, 0),
			.b = pactex_list_int(color, 2, 0), .a = pactex_list_int(color, 3, 255),
			.r2 = pactex_list_int(color2, 0, 0), .g2 = pactex_list_int(color2, 1, 0),
			.b2 = pactex_list_int(color2, 2, 0), .a2 = pactex_list_int(color2, 3, 0),
			.blur = pactex_leaf_int(step, FIELD("\xa5\xd6\xa5\xe9\xa9\x60"), 0),
			.radius_x = pactex_list_int(radius, 0, 0), .radius_y = pactex_list_int(radius, 1, 0),
			.line_width = pactex_leaf_int(step, FIELD("\xcf\xdf\xa4\xce\xb7\xf9"), 0),
			.round_edge = pactex_list_int(rounding, 0, 0), .round_corner = pactex_list_int(rounding, 1, 0),
			.angle = pactex_leaf_int(step, FIELD("\xd0\xfd\xd7\xaa\xbd\xc7\xb6\xc8"), 0),
			.start_angle = pactex_list_int(arc, 0, 0), .sweep_angle = pactex_list_int(arc, 1, 0),
			.char_space = pactex_leaf_int(step, char_space, 0),
			.line_space = pactex_leaf_int(step, FIELD("\xd0\xd0\xe9\x67\xb8\xf4"), 0),
			.font_type = pactex_leaf_int(step, FIELD(FONT "\xa5\xbf\xa5\xa4\xa5\xd7"), 0),
			.font_size = pactex_leaf_int(step, FIELD(FONT "\xa5\xb5\xa5\xa4\xa5\xba"), 0),
			.font_r = pactex_list_int(font_color, 0, 0), .font_g = pactex_list_int(font_color, 1, 0),
			.font_b = pactex_list_int(font_color, 2, 0),
			.bold_weight = pactex_leaf_float(step, FIELD(FONT "\xcc\xab\xa4\xb5"), 0),
			.edge_weight = pactex_leaf_float(step, FIELD(FONT EDGE), 0),
			.edge_r = pactex_list_int(edge_color, 0, 0), .edge_g = pactex_list_int(edge_color, 1, 0),
			.edge_b = pactex_list_int(edge_color, 2, 0),
			.text = pactex_leaf_str(step, FIELD("\xce\xc4\xb1\xbe")),
			.cg_name = pactex_leaf_str(step, FIELD("\xa3\xc3\xa3\xc7\xc3\xfb")),
			.full_size = pactex_leaf_int(step, FIELD("\xc8\xab\xcc\xe5"), 0),
		};
#undef EDGE
#undef FONT
#undef FIELD
		if (cmd.type == PARTS_CP_CMD_CREATE || cmd.type == PARTS_CP_CMD_CREATE_PIXEL_ONLY) {
			w = cmd.dw;
			h = cmd.dh;
		} else if (cmd.full_size && w > 0 && h > 0) {
			cmd.dx = cmd.dy = 0;
			cmd.dw = w;
			cmd.dh = h;
		}
		if ((cmd.type == PARTS_CP_CMD_CREATE_CG || cmd.type == PARTS_CP_CMD_CG_BLEND ||
				(cmd.type >= PARTS_CP_CMD_CUT_CG_BLEND && cmd.type <= PARTS_CP_CMD_CUT_CG_SCALE_COPY))
				&& (!cmd.cg_name || !cmd.cg_name->size))
			continue;
		if ((cmd.type == PARTS_CP_CMD_DRAW_TEXT || cmd.type == PARTS_CP_CMD_COPY_TEXT ||
				cmd.type == PARTS_CP_CMD_ONLY_ALPHA_TEXT || cmd.type == PARTS_CP_CMD_ALPHA_BLEND_TEXT) &&
				(!cmd.text || !cmd.text->size))
			continue;
		PE_add_construct_process(no, state, &cmd);
	}
	if (steps->nr_children)
		PE_BuildPartsConstructionProcess(no, state);
	int sw = pactex_list_int(surface, 2, 0);
	int sh = pactex_list_int(surface, 3, 0);
	if (sw > 0 && sh > 0)
		activity_set_surface(parts_get(no), state - 1, (SDL_Rect){
			pactex_list_int(surface, 0, 0), pactex_list_int(surface, 1, 0), sw, sh
		});
}

static void pactex_apply_sprite_state(int no, struct ex_tree *st_tree, int state)
{
	if (!st_tree || st_tree->is_leaf || st_tree->nr_children == 0)
		return;
	// The construction sprite can be empty: scripts still use its type to
	// locate the destination where they will compose a character.
	struct string *type = pactex_leaf_str(st_tree, 0);
	if (st_tree->nr_children == 3 && !st_tree->children[2].is_leaf && type &&
			!strcmp(type->text, "\x98\x8b\xba\x42\xb2\xbf\xbc\xfe")) { // 構築部件
		pactex_apply_construction(no, st_tree, state);
		return;
	}
	if (st_tree->nr_children == 6 && type) {
		bool horizontal = !strcmp(type->text, "\xba\xe1\xa5\xb2\xa9\x60\xa5\xb8\xb2\xbf\xbc\xfe");
		bool vertical = !strcmp(type->text, "\xca\xfa\xa5\xb2\xa9\x60\xa5\xb8\xb2\xbf\xbc\xfe")
			|| !strcmp(type->text, "\xbf\x6b\xa5\xb2\xa9\x60\xa5\xb8\xb2\xbf\xbc\xfe");
		if (horizontal || vertical) {
			PE_SetComponentType(no, horizontal ? 22 : 23, state);
			struct parts *p = parts_get(no);
			struct parts_gauge *g = horizontal ? parts_get_hgauge(p, state - 1) : parts_get_vgauge(p, state - 1);
			struct string *cg = pactex_leaf_str(st_tree, 1);
			struct ex_list *surface = pactex_leaf_list(st_tree, 2);
			if (!cg) {
				cg = pactex_leaf_str(st_tree, 2);
				surface = pactex_leaf_list(st_tree, 1);
			}
			g->reverse = !!pactex_leaf_int(st_tree, 5, 0);
			if (cg && cg->size && parts_gauge_set_cg(p, g, cg)) {
				float denominator = pactex_leaf_float(st_tree, 3, 1);
				if (horizontal)
					PE_SetHGaugeRate(no, pactex_leaf_float(st_tree, 4, 0), denominator, state);
				else
					PE_SetVGaugeRate(no, pactex_leaf_float(st_tree, 4, 0), denominator, state);
			}
			int w = pactex_list_int(surface, 2, 0);
			int h = pactex_list_int(surface, 3, 0);
			if (w > 0 && h > 0)
				activity_set_surface(p, state - 1, (SDL_Rect){
					pactex_list_int(surface, 0, 0), pactex_list_int(surface, 1, 0), w, h
				});
			return;
		}
	}
	// Check by child structure (encoding-independent!)
	// Rect sprite: 7 children (type, rect_mode, tl, tr, bl, br, surface_area)
	if (st_tree->nr_children == 7) {
		// Some records place the surface area before the mode and corners.
		struct ex_list *surface = pactex_leaf_list(st_tree, 1);
		bool surface_first = surface && surface->nr_items == 4;
		if (!surface_first)
			surface = pactex_leaf_list(st_tree, 6);
		PE_SetComponentType(no, 25, state);
		struct ex_list *tl = pactex_leaf_list(st_tree, surface_first ? 3 : 2);
		struct ex_list *br = pactex_leaf_list(st_tree, surface_first ? 6 : 5);
		int w = (tl && br) ? (int)(pactex_list_float(br, 0, 0) - pactex_list_float(tl, 0, 0)) : 0;
		int h = (tl && br) ? (int)(pactex_list_float(br, 1, 0) - pactex_list_float(tl, 1, 0)) : 0;
		if (w > 0 && h > 0)
			PE_SetPartsRectangleDetectionSize(no, w, h, state);
		int sw = pactex_list_int(surface, 2, 0);
		int sh = pactex_list_int(surface, 3, 0);
		if (sw > 0 && sh > 0) {
			struct parts *part = parts_get(no);
			parts_set_surface_area(part, &part->sprites[state - 1].common,
					pactex_list_int(surface, 0, 0), pactex_list_int(surface, 1, 0), sw, sh);
		}
		return;
	}
	// CG detector records can also have four fields, just like drawable CGs.
	if (type && !strcmp(type->text, "\xa3\xc3\xa3\xc7\xc5\xd0\xb6\xa8\xb2\xbf\xbc\xfe")) {
		struct string *cg_name = NULL;
		struct ex_list *surface = NULL;
		for (uint32_t k = 1; k < st_tree->nr_children; k++) {
			if (pactex_leaf_str(st_tree, k))
				cg_name = pactex_leaf_str(st_tree, k);
			else if (pactex_leaf_list(st_tree, k))
				surface = pactex_leaf_list(st_tree, k);
		}
		PE_SetComponentType(no, 27, state);
		PE_SetPartsCGDetectionSize(no, cg_name, state);
		int w = pactex_list_int(surface, 2, 0);
		int h = pactex_list_int(surface, 3, 0);
		if (w > 0 && h > 0) {
			struct parts *p = parts_get(no);
			parts_set_surface_area(p, &p->sprites[state - 1].common,
				pactex_list_int(surface, 0, 0), pactex_list_int(surface, 1, 0), w, h);
		}
		return;
	}
	// CG sprite: 4 children in any order — [0]=type(STR), plus cg_name(STR), deform(INT), surface_area(LIST[4])
	if (st_tree->nr_children == 4) {
		struct string *cg_name = NULL;
		struct ex_list *sa = NULL;
		int deform = 0;
		for (uint32_t k = 1; k < 4; k++) {
			if (!st_tree->children[k].is_leaf) continue;
			struct ex_value *v = &st_tree->children[k].leaf.value;
			if (v->type == EX_STRING) cg_name = v->s;
			else if (v->type == EX_INT) deform = v->i;
			else if (v->type == EX_LIST) sa = v->list;
		}
		if (cg_name && sa) {
			// The editor serializes empty CG records for unused input states.
			// Leave them as NONE so state selection falls back to the visible sprite.
			if (state > 1 && !cg_name->size)
				return;
			PE_SetComponentType(no, 19, state);
			if (cg_name->size > 0)
				PE_SetPartsCG(no, cg_name, deform, state);
			int sw = pactex_list_int(sa, 2, 0);
			int sh = pactex_list_int(sa, 3, 0);
			if (sw > 0 && sh > 0) {
				struct parts *p = parts_get(no);
				parts_set_surface_area(p, &p->sprites[state - 1].common,
					pactex_list_int(sa, 0, 0), pactex_list_int(sa, 1, 0), sw, sh);
			}
			return;
		}
	}
	// Text sprite (文本部件): 10-14 children in any order, containing a style subtree (nr_children >= 8)
	if (st_tree->nr_children >= 10 && st_tree->nr_children <= 14) {
		struct ex_tree *style = NULL;
		struct ex_list *sa = NULL;
		struct string *txt = NULL;
		for (uint32_t k = 1; k < st_tree->nr_children; k++) {
			struct ex_tree *ck = &st_tree->children[k];
			if (!ck->is_leaf && ck->nr_children >= 8 && !style) {
				style = ck;
			} else if (ck->is_leaf) {
				struct ex_value *v = &ck->leaf.value;
				if (v->type == EX_LIST && v->list && v->list->nr_items == 4 && !sa)
					sa = v->list;
				else if (v->type == EX_STRING && v->s && !txt)
					txt = v->s;
			}
		}
		if (style) {
			PE_SetComponentType(no, 21, state);
			struct parts *p = parts_get(no);
			struct parts_text *t = parts_get_text(p, state - 1);
			// The core style fields stay together; spacing may precede or follow them.
			int color_field = 2;
			if (!pactex_leaf_list(style, color_field)) {
				if (pactex_leaf_list(style, 3))
					color_field = 3;
				else if (pactex_leaf_list(style, 4))
					color_field = 4;
			}
			int face = pactex_leaf_int(style, color_field - 2, 0);
			int fsize = pactex_leaf_int(style, color_field - 1, 24);
			t->ts.face = (face == 0 || face == 1) ? face : 0;
			t->ts.size = (fsize >= 6 && fsize <= 200) ? fsize : 24;
			struct ex_list *fc = pactex_leaf_list(style, color_field);
			if (fc) {
				t->ts.color = (SDL_Color){
					pactex_list_int(fc, 0, 255),
					pactex_list_int(fc, 1, 255),
					pactex_list_int(fc, 2, 255), 255
				};
			}
			float bw = pactex_leaf_float(style, color_field + 1, 0.0f);
			float ew = pactex_leaf_float(style, color_field + 2, 0.0f);
			t->ts.bold_width = (bw >= 0.0f && bw <= 16.0f) ? bw : 0.0f;
			text_style_set_edge_width(&t->ts, (ew >= 0.0f && ew <= 16.0f) ? ew : 0.0f);
			struct ex_list *ec = pactex_leaf_list(style, color_field + 3);
			if (ec) {
				t->ts.edge_color = (SDL_Color){
					pactex_list_int(ec, 0, 0),
					pactex_list_int(ec, 1, 0),
					pactex_list_int(ec, 2, 0), 255
				};
			}
			// Spacing fields may also be swapped within the same style order.
			t->ts.font_spacing = pactex_leaf_int(style,
				pactex_field(style, "\xd7\xd6\xe9\x67\xb8\xf4"), 0);
			t->line_space = pactex_leaf_int(style,
				pactex_field(style, "\xd0\xd0\xe9\x67\xb8\xf4"), 12);
			if (sa) {
				int sw = pactex_list_int(sa, 2, 0);
				int sh = pactex_list_int(sa, 3, 0);
				if (sw > 0 && sh > 0)
					PE_SetPartsTextSurfaceArea(no, pactex_list_int(sa, 0, 0), pactex_list_int(sa, 1, 0), sw, sh, state);
			}
			if (txt && txt->size > 0)
				PE_SetText(no, txt, state);
			return;
		}
	}
	if (type && !strcmp(type->text, "\xca\xfd\xd7\xd6\xb2\xbf\xbc\xfe")) { // 数字部件
		struct string *cg_name = pactex_leaf_str(st_tree, pactex_field(st_tree, "\xa3\xc3\xa3\xc7\xc3\xfb"));
		PE_SetComponentType(no, 24, state);
		struct parts *part = parts_get(no);
		struct parts_numeral *num = parts_get_numeral(part, state - 1);
		int mode = pactex_leaf_int(st_tree, pactex_field(st_tree, "\xb1\xed\xca\xbe\xa5\xbf\xa5\xa4\xa5\xd7"), 0);
		if (mode == 2) {
#define FIELD(name) pactex_field(st_tree, name)
#define FONT "\xa5\xd5\xa5\xa9\xa5\xf3\xa5\xc8"
#define EDGE "\xbf\x46\xc8\xa1\xa4\xea"
			num->render_font = true;
			num->ts = (struct text_style){
				.face = pactex_leaf_int(st_tree, FIELD(FONT "\xa5\xbf\xa5\xa4\xa5\xd7"), 0),
				.size = max(1, pactex_leaf_int(st_tree, FIELD(FONT "\xa5\xb5\xa5\xa4\xa5\xba"), 16)),
				.scale_x = 1, .space_scale_x = 1,
				.bold_width = max(0, pactex_leaf_float(st_tree, FIELD(FONT "\xcc\xab\xa4\xb5"), 0)),
			};
			struct ex_list *color = pactex_leaf_list(st_tree, FIELD(FONT "\xc9\xab"));
			struct ex_list *edge = pactex_leaf_list(st_tree, FIELD(FONT EDGE "\xc9\xab"));
			num->ts.color = (SDL_Color){ pactex_list_int(color, 0, 255),
				pactex_list_int(color, 1, 255), pactex_list_int(color, 2, 255), 255 };
			num->ts.edge_color = (SDL_Color){ pactex_list_int(edge, 0, 0),
				pactex_list_int(edge, 1, 0), pactex_list_int(edge, 2, 0), 255 };
			text_style_set_edge_width(&num->ts, max(0, pactex_leaf_float(st_tree, FIELD(FONT EDGE), 0)));
			num->space = pactex_leaf_int(st_tree, FIELD("\xd7\xd6\xe9\x67\xb8\xf4"), 0);
			num->show_comma = !!pactex_leaf_int(st_tree, FIELD("\xa5\xb3\xa5\xf3\xa5\xde\xb1\xed\xca\xbe"), 0);
			num->full_width = !!pactex_leaf_int(st_tree, FIELD("\xc8\xab\xbd\xc7"), 0);
			num->length = pactex_leaf_int(st_tree, FIELD("\xe8\xec\xca\xfd"), 1);
			num->zero_pad = !!pactex_leaf_int(st_tree, FIELD("\xa5\xbc\xa5\xed\xa5\xd1\xa5\xc7\xa5\xa3\xa5\xf3\xa5\xb0"), 0);
			struct ex_list *area = pactex_leaf_list(st_tree, FIELD("\xa5\xb5\xa9\x60\xa5\xd5\xa5\xa7\xa5\xa4\xa5\xb9\xa5\xa8\xa5\xea\xa5\xa2"));
			if (area)
				parts_set_surface_area(part, &num->common,
					pactex_list_int(area, 0, 0), pactex_list_int(area, 1, 0),
					pactex_list_int(area, 2, 0), pactex_list_int(area, 3, 0));
			parts_numeral_set_number(part, num,
				pactex_leaf_int(st_tree, FIELD("\xca\xfd\xd6\xb5"), 0));
#undef EDGE
#undef FONT
#undef FIELD
		} else if (cg_name && cg_name->size) {
			PE_SetNumeralCG(no, cg_name, state);
		}
		return;
	}
	// Flat sprite: [0]=type(str), [1]=flat_name(STR) or [2]=flat_name(STR)
	struct string *s1 = pactex_leaf_str(st_tree, 1);
	struct string *s2 = pactex_leaf_str(st_tree, 2);
	if (st_tree->nr_children >= 5) {
		struct string *fn = (s1 && s1->size > 0) ? s1 : (s2 && s2->size > 0 ? s2 : NULL);
		if (fn) {
			PE_SetComponentType(no, 28, state);
			PE_SetPartsFlat(no, fn, state);
			return;
		}
	}
}

static int pactex_count_parts(struct ex_tree *node)
{
	if (!node || node->is_leaf) return 0;
	int count = 1;
	// Find 子部件 tree (non-leaf child after 种类別情報, i.e., child whose own children are part trees)
	for (uint32_t i = 40; i < node->nr_children; i++) {
		struct ex_tree *c = &node->children[i];
		if (!c->is_leaf && c->nr_children > 0 && !c->children[0].is_leaf) {
			for (uint32_t j = 0; j < c->nr_children; j++)
				count += pactex_count_parts(&c->children[j]);
		}
	}
	return count;
}

static int pactex_load_part(struct activity *a, struct ex_tree *node, int parent_no, int *cursor)
{
	int no = PE_GetFreeNumber();
	struct parts *p = parts_get(no);
	struct activity_part *ap = &a->parts[(*cursor)++];
	ap->name = node->name ? node->name->text : "";
	ap->number = no;

	// Common properties (indices 0..43)
	struct ex_list *pos = pactex_leaf_list(node, 0);
	bool pos_for_rate = !!pactex_leaf_int(node, 35, 0);
	if (pos) {
		float px = pactex_list_float(pos, 0, 0);
		float py = pactex_list_float(pos, 1, 0);
		if (pos_for_rate && px >= -2.0f && px <= 2.0f && py >= -2.0f && py <= 2.0f) {
			px *= (float)config.view_width;
			py *= (float)config.view_height;
		}
		PE_SetPos(no, (int)px, (int)py);
		PE_SetZ(no, pactex_list_int(pos, 2, 0));
	}
	PE_SetPartsOriginPosMode(no, pactex_leaf_int(node, 2, 1));
	PE_SetShow(no, !!pactex_leaf_int(node, 5, 1));
	// Translated pactex templates retain editor guides, including complete
	// Header/Footer mock-ups. Keep their parts addressable, but do not let
	// those previews cover the runtime components created by the game.
	struct string *comment = pactex_leaf_str(node, 40);
	if (use_gbk && comment && !strcmp(comment->text, "Guide")
			&& !pactex_leaf_int(node, 6, 1))
		PE_SetShow(no, false);
	PE_SetPartsMessageWindowShowLink(no, !!pactex_leaf_int(node, 7, 0));
	PE_SetAlpha(no, pactex_leaf_int(node, 9, 255));

	struct ex_list *addc = pactex_leaf_list(node, 10);
	if (addc)
		PE_SetAddColor(no, pactex_list_int(addc, 0, 0), pactex_list_int(addc, 1, 0), pactex_list_int(addc, 2, 0));
	struct ex_list *mulc = pactex_leaf_list(node, 12);
	if (mulc)
		PE_SetMultiplyColor(no, pactex_list_int(mulc, 0, 255), pactex_list_int(mulc, 1, 255), pactex_list_int(mulc, 2, 255));
	PE_SetPartsDrawFilter(no, pactex_leaf_int(node, 13, 0));

	struct ex_list *scale = pactex_leaf_list(node, 14);
	if (scale) {
		PE_SetPartsMagX(no, pactex_list_float(scale, 0, 1.0f));
		PE_SetPartsMagY(no, pactex_list_float(scale, 1, 1.0f));
	}
	struct ex_list *rot = pactex_leaf_list(node, 15);
	if (rot) {
		PE_SetPartsRotateX(no, pactex_list_float(rot, 0, 0.0f));
		PE_SetPartsRotateY(no, pactex_list_float(rot, 1, 0.0f));
		PE_SetPartsRotateZ(no, pactex_list_float(rot, 2, 0.0f));
	}
	struct ex_list *clip = pactex_leaf_list(node, 17);
	if (clip) {
		p->clip_enabled = !!pactex_list_int(clip, 0, 0);
		p->clip_area = (Rectangle){
			pactex_list_int(clip, 1, 0), pactex_list_int(clip, 2, 0),
			pactex_list_int(clip, 3, 0), pactex_list_int(clip, 4, 0),
		};
	}
	struct ex_list *margin = pactex_leaf_list(node, 18);
	if (margin)
		PE_SetComponentMargin(no, pactex_list_int(margin, 0, 0), pactex_list_int(margin, 1, 0),
			pactex_list_int(margin, 2, 0), pactex_list_int(margin, 3, 0));

	struct string *link0 = pactex_leaf_str(node, 19);
	if (link0 && link0->size > 0) ap->links[PACT_LINK_ALPHA_CLIPPER] = link0->text;
	struct string *link1 = pactex_leaf_str(node, 20);
	if (link1 && link1->size > 0) ap->links[PACT_LINK_ON_CURSOR_SHOW] = link1->text;
	struct string *link2 = pactex_leaf_str(node, 21);
	if (link2 && link2->size > 0) ap->links[PACT_LINK_SCROLL_POS_X] = link2->text;
	struct string *link3 = pactex_leaf_str(node, 22);
	if (link3 && link3->size > 0) ap->links[PACT_LINK_SCROLL_POS_Y] = link3->text;
	struct string *link4 = pactex_leaf_str(node, 23);
	if (link4 && link4->size > 0) ap->links[PACT_LINK_SCROLL_ALPHA] = link4->text;
	struct string *link5 = pactex_leaf_str(node, 24);
	if (link5 && link5->size > 0) ap->links[PACT_LINK_CHECKBOX_SHOW] = link5->text;

	PE_SetClickable(no, !!pactex_leaf_int(node, 28, 0));
	PE_SetPassCursor(no, !!pactex_leaf_int(node, 29, 0));
	p->pixel_decide = !!pactex_leaf_int(node, 34, 0);

	struct string *snd_hover = pactex_leaf_str(node, 38);
	if (snd_hover && snd_hover->size > 0) PE_SetPartsSoundName(no, snd_hover, 2);
	struct string *snd_click = pactex_leaf_str(node, 39);
	if (snd_click && snd_click->size > 0) PE_SetPartsSoundName(no, snd_click, 3);

	if (parent_no > 0)
		PE_SetParentPartsNumber(no, parent_no);

	// Scan children >= 40 for 种类別情報 and 子部件
	for (uint32_t i = 40; i < node->nr_children; i++) {
		struct ex_tree *c = &node->children[i];
		if (c->is_leaf) continue;
		if (c->nr_children > 0 && c->children[0].is_leaf && c->children[0].leaf.value.type == EX_STRING) {
			// 种类別情報
			const char *type = c->children[0].leaf.value.s->text;
			// GBK System 4.3 scrollbar records have a distinct layout from .pact.
			bool vertical = !strcmp(type, "\xca\xfa\xb9\xf6\xb6\xaf\xcc\xf5"); // 竖滚动条
			bool horizontal = !strcmp(type, "\xba\xe1\xb9\xf6\xb6\xaf\xcc\xf5"); // 横滚动条
			if ((vertical || horizontal) && c->nr_children >= 11) {
				struct parts_scrollbar *s = parts_get_scrollbar(p, horizontal);
				// Some records put the base Flat name before the dimensions.
				int first = pactex_leaf_str(c, 2) ? 3 : 2;
				s->length = pactex_leaf_int(c, first, s->length);
				s->thickness = pactex_leaf_int(c, first + 1, s->thickness);
				s->leading = pactex_leaf_int(c, first + 2, s->leading);
				s->trailing = pactex_leaf_int(c, first + 3, s->trailing);
				s->total_size = pactex_leaf_int(c, first + 4, s->total_size);
				s->view_size = pactex_leaf_int(c, first + 5, s->view_size);
				s->pos = pactex_leaf_int(c, first + 6, s->pos);
				s->rate = pactex_leaf_float(c, first + 7, s->rate);
				s->move_size = pactex_leaf_int(c, first + 8, s->move_size);
				struct string *cg = pactex_leaf_str(c, 1);
				if (cg) {
					free_string(s->cg_name);
					s->cg_name = string_ref(cg);
				}
				for (int j = 0; j < 4; j++) {
					struct string *override = pactex_leaf_str(c, first + 9 + j);
					s->cg_override[j] = override ? string_ref(override) : NULL;
				}
				parts_scrollbar_rebuild(p);
			} else if (c->nr_children == 5 && !c->children[2].is_leaf && !c->children[3].is_leaf && !c->children[4].is_leaf) {
				// 低等级部件 (Sprite with 3 states: Normal, Hover, Down)
				pactex_apply_sprite_state(no, &c->children[2], 1);
				pactex_apply_sprite_state(no, &c->children[3], 2);
				pactex_apply_sprite_state(no, &c->children[4], 3);
			} else if (c->nr_children == 4) {
				// パネル (Panel: size [w, h], color [r, g, b, a] in any child order)
				struct ex_list *sz = NULL, *col = NULL;
				struct ex_list *gradation = pactex_leaf_list(c, pactex_field_or(c,
					"\xa5\xa2\xa5\xeb\xa5\xd5\xa5\xa1\xa5\xb0\xa5\xe9\xa5\xc7\xa9\x60\xa5\xb7\xa5\xe7\xa5\xf3", 3));
				for (uint32_t k = 1; k < 4; k++) {
					struct ex_list *l = pactex_leaf_list(c, k);
					if (!l || l == gradation) continue;
					if (l->nr_items == 2 && !sz) sz = l;
					else if (l->nr_items >= 3 && !col) col = l;
				}
				if (sz && col) {
					PE_SetComponentType(no, 14, 1);
					int w = pactex_list_int(sz, 0, 0);
					int h = pactex_list_int(sz, 1, 0);
					if (w > 0 && h > 0) {
						PE_AddCreateToPartsConstructionProcess(no, w, h, 1);
						PE_AddFillWithAlphaToPartsConstructionProcess(no, 0, 0, w, h,
							pactex_list_int(col, 0, 255), pactex_list_int(col, 1, 255),
							pactex_list_int(col, 2, 255), pactex_list_int(col, 3, 255), 1);
						PE_BuildPartsConstructionProcess(no, 1);
						if (pactex_list_int(gradation, 0, 0) > 0)
							PE_SetPanelAlphaGradationTop(no, pactex_list_int(gradation, 0, 0));
						if (pactex_list_int(gradation, 1, 0) > 0)
							PE_SetPanelAlphaGradationBottom(no, pactex_list_int(gradation, 1, 0));
						if (pactex_list_int(gradation, 2, 0) > 0)
							PE_SetPanelAlphaGradationLeft(no, pactex_list_int(gradation, 2, 0));
						if (pactex_list_int(gradation, 3, 0) > 0)
							PE_SetPanelAlphaGradationRight(no, pactex_list_int(gradation, 3, 0));
					}
				}
			} else if (c->nr_children == 7 && pactex_leaf_list(c, 6)) {
				// レイアウトボックス (LayoutBox)
				PE_SetComponentType(no, PARTS_TYPE_LAYOUTBOX, 1);
				PE_SetLayoutBoxLayoutType(no, pactex_leaf_int(c, 1, 0));
				PE_SetLayoutBoxReturn(no, !!pactex_leaf_int(c, 2, 0), pactex_leaf_int(c, 3, 200));
				PE_SetLayoutBoxAlign(no, pactex_leaf_int(c, 5, 1));
				struct ex_list *pad = pactex_leaf_list(c, 6);
				PE_set_layoutbox_padding(no, pactex_list_int(pad, 0, 0), pactex_list_int(pad, 1, 0),
					pactex_list_int(pad, 2, 0), pactex_list_int(pad, 3, 0));
			} else if (c->nr_children == 16 || (c->nr_children == 22 &&
			           !strcmp(type, "\xbc\xec\xb2\xe9\xa5\xdc\xa5\xc3\xa5\xaf\xa5\xb9"))) {
				// Buttons are serialized in three field orders:
				// Layout A (c[1]==EX_STRING): [1]=cg, [2]=sz, [3]=en, [4]=col, [5]=face, [6]=fsize,
				//   [7]=fcol, [8]=bold, [9]=edge, [10]=ecol, [11]=flat, [12]=txt, [13]=align, [14]=fspace, [15]=lspace
				// Layout B (c[1]==EX_INT): [1]=fspace, [2]=lspace, [3]=face, [4]=fsize, [5]=fcol,
				//   [6]=bold, [7]=edge, [8]=ecol, [9]=txt, [10]=cg, [11]=align, [12]=sz, [13]=en, [14]=col, [15]=flat
				// Layout C (c[1]==EX_LIST): size, enabled, button color,
				//   font properties, then the CG/Flat names and label.
				bool layout_b = (c->children[1].is_leaf && c->children[1].leaf.value.type == EX_INT);
				bool layout_c = pactex_leaf_list(c, 1) != NULL;
				bool checkbox = c->nr_children == 22;
				struct parts_checkbox *cb = checkbox ? parts_get_checkbox(p) : NULL;
				struct parts_button *button = checkbox ? NULL : parts_get_button(p);
				struct parts_button_style *s = checkbox ? &cb->style : &button->style;
				// Size-first records use several different orders even within one
				// game. Resolve named fields before applying legacy positional defaults.
#define FIELD(name, fallback) pactex_field_or(c, name, fallback)
#define FONT "\xa5\xd5\xa5\xa9\xa5\xf3\xa5\xc8"
#define EDGE "\xbf\x46\xc8\xa1\xa4\xea"
				struct string *cg = pactex_leaf_str(c, FIELD("\xa3\xc3\xa3\xc7\xc3\xfb", layout_b ? 10 : layout_c ? (checkbox ? 2 : 10) : 1));
				struct ex_list *sz = pactex_leaf_list(c, FIELD("\xa5\xb5\xa5\xa4\xa5\xba", layout_b ? 12 : layout_c ? 1 : 2));
				struct ex_list *col = pactex_leaf_list(c, FIELD("\xb0\xb4\xc5\xa5\xa4\xce\xc9\xab", checkbox && layout_c ? 14 : checkbox ? 13 : layout_b ? 14 : 4 - layout_c));
				int font = layout_b ? 3 : layout_c && !checkbox ? 4 : 5;
				struct ex_list *fcol = pactex_leaf_list(c, FIELD(FONT "\xc9\xab", font + 2));
				struct ex_list *ecol = pactex_leaf_list(c, FIELD(FONT EDGE "\xc9\xab", font + 5));
				struct string *flat = pactex_leaf_str(c, FIELD("\xa5\xd5\xa5\xe9\xa5\xc3\xa5\xc8\xc3\xfb", checkbox && layout_c ? 17 : checkbox ? 14 : layout_b ? 15 : 11));
				struct string *txt = pactex_leaf_str(c, FIELD("\xce\xc4\xb1\xbe", layout_b ? 9 : checkbox && layout_c ? 4 : 12));
				if (sz) {
					s->w = pactex_list_int(sz, 0, 100);
					s->h = pactex_list_int(sz, 1, 40);
				}
				if (checkbox) {
					cb->checked = !!pactex_leaf_int(c, FIELD("\xbc\xec\xb2\xe9\xd7\xb4\x91\x42", layout_c ? 13 : 16), 0);
					cb->button_mode = !!pactex_leaf_int(c, FIELD("\xb0\xb4\xc5\xa5\xc4\xa3\xca\xbd", layout_c ? 20 : 21), 0);
				} else {
					button->enabled = !!pactex_leaf_int(c, FIELD("\xd3\xd0\x84\xbf", layout_b ? 13 : 3 - layout_c), 1);
				}
				if (col) {
					s->r = pactex_list_int(col, 0, 200);
					s->g = pactex_list_int(col, 1, 200);
					s->b = pactex_list_int(col, 2, 200);
				}
				s->font.face = pactex_leaf_int(c, FIELD(FONT "\xa5\xbf\xa5\xa4\xa5\xd7", font), 0);
				s->font.size = pactex_leaf_int(c, FIELD(FONT "\xa5\xb5\xa5\xa4\xa5\xba", font + 1), 32);
				if (fcol) {
					s->font.color = (SDL_Color){
						pactex_list_int(fcol, 0, 255),
						pactex_list_int(fcol, 1, 255),
						pactex_list_int(fcol, 2, 255), 255
					};
				}
				s->font.bold_width = pactex_leaf_float(c, FIELD(FONT "\xcc\xab\xa4\xb5", font + 3), 0.0f);
				text_style_set_edge_width(&s->font, pactex_leaf_float(c, FIELD(FONT EDGE, font + 4), 0.0f));
				if (ecol) {
					s->font.edge_color = (SDL_Color){
						pactex_list_int(ecol, 0, 0),
						pactex_list_int(ecol, 1, 0),
						pactex_list_int(ecol, 2, 0), 255
					};
				}
				free_string(s->cg_name);
				s->cg_name = cg ? string_ref(cg) : string_ref(&EMPTY_STRING);
				free_string(s->flat_name);
				s->flat_name = flat ? string_ref(flat) : string_ref(&EMPTY_STRING);
				free_string(s->text);
				s->text = txt ? string_ref(txt) : string_ref(&EMPTY_STRING);
				s->text_align = pactex_leaf_int(c, FIELD("\xce\xc4\xb1\xbe\xce\xbb\xd6\xc3", layout_b ? 11 : checkbox && layout_c ? 3 : 13), 5);
				s->font.font_spacing = pactex_leaf_int(c, FIELD("\xce\xc4\xd7\xd6\xe9\x67\xb8\xf4", layout_b ? 1 : checkbox && layout_c ? 21 : 14), 0);
				s->line_space = pactex_leaf_int(c, FIELD("\xd0\xd0\xe9\x67\xb8\xf4", layout_b ? 2 : checkbox && layout_c ? 11 : 15), 12);
#undef EDGE
#undef FONT
#undef FIELD
				if (checkbox)
					parts_checkbox_rebuild(p);
				else
					parts_button_rebuild(p);
			} else if (c->nr_children == 22 && (pactex_leaf_list(c, 6)
					|| !strcmp(type, "\xd0\xc5\xcf\xa2\xb4\xb0\xbf\xda"))) {
				// メッセージウィンドウ (MessageWindow):
				// [3]=cg_name, [6]=text_area[x,y,w,h], [8]=font_face, [9]=font_size,
				// [10]=font_color[r,g,b], [11]=bold, [12]=edge_width, [13]=edge_color[r,g,b],
				// [15]=char_space, [16]=line_space
				extern void PartsEngine_SetMessageWindowCGName(int no, struct string *name);
				extern void PartsEngine_SetMessageWindowFlatName(int no, struct string *name);
				extern void PartsEngine_SetMessageWindowTextOriginPosMode(int no, int mode);
				extern void PartsEngine_SetKeyWaitCGName(int no, struct string *name, int start, int count, int time);
				extern void PartsEngine_SetKeyWaitFlatName(int no, struct string *name);
				extern void PartsEngine_SetKeyWaitPos(int no, int x, int y, int z);
				extern void PartsEngine_SetMessageWindowTextArea(int no, int x, int y, int w, int h);
				extern void PartsEngine_SetMessageWindowTextFont(int no, int type, int size, int r, int g, int b,
					float bold, int er, int eg, int eb, float edge);
				extern void PartsEngine_SetMessageWindowTextSpace(int no, int char_space, int line_space);
				extern void PartsEngine_SetMessageWindowText(int no, struct string *text, int msg_num,
					struct string *func_name, int ver, int step);
				bool font_first = pactex_leaf_list(c, 15) != NULL;
				int font = font_first ? 3 : 8;
				PE_SetComponentType(no, 10, 1);
				struct string *cg = pactex_leaf_str(c, pactex_field_or(c, "\xa3\xc3\xa3\xc7\xc3\xfb", font_first ? 10 : 3));
				if (cg && cg->size > 0)
					PartsEngine_SetMessageWindowCGName(no, cg);
				struct ex_list *ta = pactex_leaf_list(c, font_first ? 15 : 6);
				if (ta) {
					PartsEngine_SetMessageWindowTextArea(no,
						pactex_list_int(ta, 0, 360), pactex_list_int(ta, 1, 600),
						pactex_list_int(ta, 2, 940), pactex_list_int(ta, 3, 181));
				}
				struct ex_list *fc = pactex_leaf_list(c, font + 2);
				struct ex_list *ec = pactex_leaf_list(c, font + 5);
				PartsEngine_SetMessageWindowTextFont(no,
					pactex_leaf_int(c, font, 0), pactex_leaf_int(c, font + 1, 25),
					fc ? pactex_list_int(fc, 0, 255) : 255,
					fc ? pactex_list_int(fc, 1, 255) : 255,
					fc ? pactex_list_int(fc, 2, 255) : 255,
					pactex_leaf_float(c, font + 3, 0.0f),
					ec ? pactex_list_int(ec, 0, 0) : 0,
					ec ? pactex_list_int(ec, 1, 0) : 0,
					ec ? pactex_list_int(ec, 2, 0) : 0,
					pactex_leaf_float(c, font + 4, 1.5f));
				PartsEngine_SetMessageWindowTextSpace(no,
					pactex_leaf_int(c, font_first ? 1 : 15, 0), pactex_leaf_int(c, font_first ? 2 : 16, 8));
				struct string *text = pactex_leaf_str(c, pactex_field(c, "\xce\xc4\xb1\xbe"));
				if (text && text->size)
					PartsEngine_SetMessageWindowText(no, text, 0, &EMPTY_STRING, 0, 0);
				if (font_first && p->msgwin) {
					p->msgwin->speed = pactex_leaf_int(c, 16, 0);
					p->msgwin->wrapping = pactex_leaf_int(c, 17, 0);
					PartsEngine_SetMessageWindowTextOriginPosMode(no, pactex_leaf_int(c, 11, 1));
					struct string *flat = pactex_leaf_str(c, 12);
					if (flat && flat->size) PartsEngine_SetMessageWindowFlatName(no, flat);
					struct ex_tree *key = &c->children[20];
					if (!key->is_leaf && key->nr_children >= 6) {
						struct ex_list *position = pactex_leaf_list(key, 0);
						PartsEngine_SetKeyWaitPos(no, pactex_list_int(position, 0, 0),
							pactex_list_int(position, 1, 0), pactex_list_int(position, 2, 0));
						struct string *cg = pactex_leaf_str(key, 1);
						struct string *flat = pactex_leaf_str(key, 2);
						if (cg && cg->size) PartsEngine_SetKeyWaitCGName(no, cg,
							pactex_leaf_int(key, 3, 0), pactex_leaf_int(key, 4, 0), pactex_leaf_int(key, 5, 0));
						if (flat && flat->size) PartsEngine_SetKeyWaitFlatName(no, flat);
					}
				}
			} else if ((c->nr_children == 2 || c->nr_children == 3) &&
			           c->children[1].is_leaf && c->children[1].leaf.value.type == EX_STRING) {
				// ユーザコンポーネント (UserComponent: [0]=type, [1]=component_name, [2]=optional data)
				PE_SetComponentType(no, 17, 1);
				if (c->children[1].leaf.value.s)
					PE_SetUserComponentName(no, c->children[1].leaf.value.s);
				if (c->nr_children == 3) {
					struct ex_tree *dt = &c->children[2];
					if (dt->is_leaf && dt->leaf.value.type == EX_STRING && dt->leaf.value.s) {
						PE_SetUserComponentData(no, dt->name ? dt->name : &EMPTY_STRING, dt->leaf.value.s);
					} else if (dt->is_leaf && dt->leaf.value.type == EX_LIST && dt->leaf.value.list) {
						struct ex_list *l = dt->leaf.value.list;
						for (uint32_t k = 0; k + 1 < l->nr_items; k += 2) {
							struct ex_value *vk = &l->items[k].value;
							struct ex_value *vv = &l->items[k + 1].value;
							if (vk->type == EX_STRING && vk->s && vv->type == EX_STRING && vv->s)
								PE_SetUserComponentData(no, vk->s, vv->s);
						}
					} else if (!dt->is_leaf) {
						for (uint32_t k = 0; k < dt->nr_children; k++) {
							struct ex_tree *kv = &dt->children[k];
							if (kv->is_leaf && kv->leaf.value.type == EX_STRING && kv->name && kv->leaf.value.s)
								PE_SetUserComponentData(no, kv->name, kv->leaf.value.s);
						}
					}
				}
			}
		} else if (c->nr_children > 0 && !c->children[0].is_leaf) {
			// 子部件
			for (uint32_t j = 0; j < c->nr_children; j++) {
				pactex_load_part(a, &c->children[j], no, cursor);
			}
		}
	}
	(void)p;
	return no;
}

static struct activity *activity_read_pactex(uint8_t *bytes, size_t size)
{
	struct ex *ex = ex_read(bytes, size);
	if (!ex)
		return NULL;
	if (ex->nr_blocks == 0 || ex->blocks[0].val.type != EX_TREE || !ex->blocks[0].val.tree) {
		ex_free(ex);
		return NULL;
	}
	struct ex_tree *act_tree = ex->blocks[0].val.tree;
	int total = 0;
	for (uint32_t i = 0; i < act_tree->nr_children; i++)
		total += pactex_count_parts(&act_tree->children[i]);

	struct activity *a = xcalloc(1, sizeof(*a));
	a->ex = ex;
	a->nr_parts = total;
	a->parts = total ? xcalloc(total, sizeof(*a->parts)) : NULL;
	int cursor = 0;
	for (uint32_t i = 0; i < act_tree->nr_children; i++)
		pactex_load_part(a, &act_tree->children[i], 0, &cursor);

	activity_restore_links(a);
	return a;
}

static struct activity *activity_read_bytes(uint8_t *bytes, size_t size)
{
	if (size <= 4)
		return NULL;
	if (memcmp(bytes, "HEAD", 4) == 0)
		return activity_read_pactex(bytes, size);
	uint32_t expected = LittleEndian_getDW(bytes, 0);
	if (!expected)
		return NULL;
	uint8_t *image = xmalloc(expected);
	if (!zlib_decompress_exact(image, expected, bytes + 4, size - 4)) {
		free(image);
		return NULL;
	}
	struct activity *a = xcalloc(1, sizeof(*a));
	a->image = image;
	struct buffer r;
	buffer_init(&r, image, expected);
	if (!activity_deserialize(a, &r)) {
		WARNING("Failed to deserialize activity at offset %#zx", r.index);
		activity_free(a);
		return NULL;
	}
	return a;
}

static struct hash_table *activities;

static struct activity *activity_get(const char *name)
{
	return activities ? ht_get(activities, name, NULL) : NULL;
}

// VM snapshots restore script activity handles. Preserve the native name/number
// registry too; otherwise a replay destroys the handles of its caller's scene.
static void activity_write_text(struct iarray_writer *w, const char *text)
{
	struct string *s = cstr_to_string(text ? text : "");
	iarray_write_string(w, s); free_string(s);
}

static void activity_write_names(struct iarray_writer *w, struct activity_names *names)
{
	iarray_write(w, names->count);
	for (int i = 0; i < names->count; i++) activity_write_text(w, names->values[i]);
}

static void activity_write_entry(struct ht_slot *slot, void *data)
{
	struct iarray_writer *w = data; struct activity *a = slot->value;
	if (!a) return;
	activity_write_text(w, slot->key); iarray_write(w, a->nr_parts);
	for (int i = 0; i < a->nr_parts; i++) {
		struct activity_part *p = &a->parts[i];
		activity_write_text(w, p->name); iarray_write(w, p->number);
		activity_write_names(w, &p->children); activity_write_names(w, &p->radio_members);
		for (int j = 0; j < PACT_NR_LINKS; j++) {
			iarray_write(w, !!p->links[j]);
			if (p->links[j]) activity_write_text(w, p->links[j]);
		}
	}
	iarray_write(w, a->nr_intents);
	for (int i = 0; i < a->nr_intents; i++) {
		activity_write_text(w, a->intents[i].name);
		activity_write_names(w, &a->intents[i].destinations); iarray_write(w, a->intents[i].type);
	}
	iarray_write(w, a->nr_functions);
	for (int i = 0; i < a->nr_functions; i++) {
		struct activity_functions *f = &a->functions[i];
		activity_write_text(w, f->name); iarray_write(w, f->nr_states);
		for (int j = 0; j < f->nr_states; j++) {
			struct activity_function_state *state = &f->states[j];
			iarray_write(w, state->state); iarray_write(w, state->nr_pairs);
			for (int k = 0; k < state->nr_pairs; k++) {
				activity_write_text(w, state->pairs[k].map_id);
				activity_write_text(w, state->pairs[k].function);
			}
		}
	}
	iarray_write(w, a->nr_end_keys);
	for (int i = 0; i < a->nr_end_keys; i++) iarray_write(w, a->end_keys[i]);
}

static void activity_count_entry(struct ht_slot *slot, void *data)
{
	if (slot->value) (*(int*)data)++;
}

void parts_activity_save(struct iarray_writer *w)
{
	int count = 0; if (activities) ht_foreach(activities, activity_count_entry, &count);
	iarray_write(w, count); if (activities) ht_foreach(activities, activity_write_entry, w);
}

static int activity_read_count(struct iarray_reader *r)
{
	int count = iarray_read(r);
	if (count < 0 || (unsigned)count > r->size - r->pos) { r->error = 1; return 0; }
	return count;
}

static const char *activity_read_text(struct iarray_reader *r, struct activity *a)
{
	struct string *s = iarray_read_string(r);
	a->owned_strings = xrealloc_array(a->owned_strings, a->nr_owned_strings,
		a->nr_owned_strings + 1, sizeof(*a->owned_strings));
	a->owned_strings[a->nr_owned_strings++] = s; return s->text;
}

static struct activity_names activity_read_names(struct iarray_reader *r, struct activity *a)
{
	struct activity_names names = {.count = activity_read_count(r)};
	names.values = xcalloc(names.count, sizeof(*names.values));
	for (int i = 0; !r->error && i < names.count; i++) names.values[i] = activity_read_text(r, a);
	return names;
}

static void activity_free_registry(struct hash_table *table)
{
	if (!table) return;
	ht_foreach_value(table, (void(*)(void*))activity_free); ht_free(table);
}

static struct activity *activity_read_entry(struct iarray_reader *r, const char **name)
{
	struct activity *a = xcalloc(1, sizeof(*a));
	*name = activity_read_text(r, a); a->nr_parts = activity_read_count(r);
	a->parts = xcalloc(a->nr_parts, sizeof(*a->parts));
	for (int i = 0; !r->error && i < a->nr_parts; i++) {
		struct activity_part *p = &a->parts[i];
		p->name = activity_read_text(r, a); p->number = iarray_read(r);
		if (p->number < 0) r->error = 1;
		p->children = activity_read_names(r, a); p->radio_members = activity_read_names(r, a);
		for (int j = 0; !r->error && j < PACT_NR_LINKS; j++) {
			int exists = iarray_read(r); if (exists != 0 && exists != 1) r->error = 1;
			if (exists == 1) p->links[j] = activity_read_text(r, a);
		}
	}
	a->nr_intents = activity_read_count(r); a->intents = xcalloc(a->nr_intents, sizeof(*a->intents));
	for (int i = 0; !r->error && i < a->nr_intents; i++) {
		a->intents[i].name = activity_read_text(r, a);
		a->intents[i].destinations = activity_read_names(r, a); a->intents[i].type = iarray_read(r);
	}
	a->nr_functions = activity_read_count(r); a->functions = xcalloc(a->nr_functions, sizeof(*a->functions));
	for (int i = 0; !r->error && i < a->nr_functions; i++) {
		struct activity_functions *f = &a->functions[i];
		f->name = activity_read_text(r, a); f->nr_states = activity_read_count(r);
		f->states = xcalloc(f->nr_states, sizeof(*f->states));
		for (int j = 0; !r->error && j < f->nr_states; j++) {
			struct activity_function_state *state = &f->states[j];
			state->state = iarray_read(r); state->nr_pairs = activity_read_count(r);
			state->pairs = xcalloc(state->nr_pairs, sizeof(*state->pairs));
			for (int k = 0; !r->error && k < state->nr_pairs; k++) {
				state->pairs[k].map_id = activity_read_text(r, a);
				state->pairs[k].function = activity_read_text(r, a);
			}
		}
	}
	a->nr_end_keys = activity_read_count(r); a->end_keys = xcalloc(a->nr_end_keys, sizeof(*a->end_keys));
	for (int i = 0; !r->error && i < a->nr_end_keys; i++) a->end_keys[i] = iarray_read(r);
	return a;
}

bool parts_activity_load(struct iarray_reader *r)
{
	struct hash_table *restored = ht_create(32); int count = activity_read_count(r);
	for (int i = 0; !r->error && i < count; i++) {
		const char *name; struct activity *a = activity_read_entry(r, &name);
		if (r->error || !*name || ht_get(restored, name, NULL)) { activity_free(a); r->error = 1; break; }
		ht_put(restored, name, NULL)->value = a;
	}
	if (r->error) { activity_free_registry(restored); return false; }
	activity_free_registry(activities); activities = restored; return true;
}

// Stores the delegate index of each part in erase_number_list, not the part
// number.
bool PE_ReleaseActivity(struct string *name, struct page **erase_number_list)
{
	struct activity *a = activity_get(name->text);
	if (!a)
		return false;
	int nr_parts = a->nr_parts;
	int *indices = nr_parts ? xcalloc(nr_parts, sizeof(*indices)) : NULL;
	for (int i = 0; i < nr_parts; i++) {
		int number = a->parts[i].number;
		struct parts *p = parts_try_get(number);
		indices[i] = PE_GetDelegateIndex(number);
		if (p && p->controller_no == PARTS_CONTROLLER_SYSTEM_OVERLAY)
			WARNING("Cannot release system part %d", number);
		else
			parts_release(number);
	}
	ht_put(activities, name->text, NULL)->value = NULL;
	activity_free(a);
	if (nr_parts) {
		union vm_value dim = vm_int(nr_parts);
		*erase_number_list = realloc_array(*erase_number_list, 1, &dim,
				AIN_ARRAY_INT, 0, false);
		for (int i = 0; i < nr_parts; i++)
			(*erase_number_list)->values[i].i = indices[i];
	}
	free(indices);
	return true;
}

static struct archive_data *activity_load_asset(const char *filename)
{
	struct archive_data *data = asset_get_by_name(ASSET_PACT, filename, NULL);
	if (data)
		return data;
	// System 4.3 (Dohna Dohna) passes "Scene/20_Title/Title/SceneLogo" while
	// dohnadohnaPact.afa stores "Scene\\20_Title\\Title\\SceneLogo.pactex".
	size_t len = strlen(filename);
	char *buf = xmalloc(len + 16);
	for (size_t i = 0; i <= len; i++)
		buf[i] = (filename[i] == '/') ? '\\' : filename[i];
	data = asset_get_by_name(ASSET_PACT, buf, NULL);
	if (!data) {
		strcpy(buf + len, ".pactex");
		data = asset_get_by_name(ASSET_PACT, buf, NULL);
	}
	if (!data) {
		strcpy(buf + len, ".pact");
		data = asset_get_by_name(ASSET_PACT, buf, NULL);
	}
	free(buf);
	return data;
}

bool PE_activity_is_exist_file(struct string *filename)
{
	if (asset_exists_by_name(ASSET_PACT, filename->text, NULL))
		return true;
	struct archive_data *data = activity_load_asset(filename->text);
	if (data) {
		archive_free_data(data);
		return true;
	}
	return false;
}

static bool pactex_is_resource(const char *path, const char *resource)
{
	size_t len = strlen(resource);
	for (size_t i=0;i<len;i++) {
		char ch=path[i];
		if (!ch) return false;
		if (ch=='\\') ch='/';
		if (ch!=resource[i]) return false;
	}
	const char *suffix=path+len;
	return !*suffix || !strcmp(suffix,".pactex");
}

static void pactex_layout_config_sound(struct activity *a, const char *path)
{
	static const char resource[] = "Scene/90_System/Config/\xc9\xe8\xb6\xa8\xa3\xaf\xa3\xb0\xa3\xb4\xa3\xaf\xc9\xf9\xd2\xf4\xd2\xb3";
	char normalized[sizeof(resource) + 8];
	size_t len = strlen(path);
	if (len >= sizeof(normalized)) return;
	for (size_t i = 0; i <= len; i++) normalized[i] = path[i] == '\\' ? '/' : path[i];
	if (strcmp(normalized, resource) &&
			(strncmp(normalized, resource, sizeof(resource)-1) || strcmp(normalized+sizeof(resource)-1, ".pactex")))
		return;
	static const char *names[] = {
		"\xb1\xb3\xbe\xb0\xd3\xef\xd2\xf4\xa5\xe9\xa5\xd9\xa5\xeb", "SYS_\xb1\xb3\xbe\xb0\xd3\xef\xd2\xf4\xb0\xb4\xc5\xa5",
		"\xa3\xc3\xa3\xc7\xb2\xbf\xbc\xfe_000:0:0:0:0", "SYS_\xb1\xb3\xbe\xb0\xd3\xef\xd2\xf4\xbb\xac\xbf\xe9", "SYS_\xb1\xb3\xbe\xb0\xd3\xef\xd2\xf4\xcf\xfb\xd2\xf4",
		"\xc5\xae\xd0\xd4\xa5\xe9\xa5\xd9\xa5\xeb", "SYS_\xc5\xae\xd0\xd4\xb0\xb4\xc5\xa5", "\xc5\xae\xd0\xd4\xcf\xc2\xb5\xd8", "SYS_\xc5\xae\xd0\xd4\xbb\xac\xbf\xe9", "SYS_\xc5\xae\xd0\xd4\xcf\xfb\xd2\xf4",
		"\xc4\xd0\xd0\xd4\xa5\xe9\xa5\xd9\xa5\xeb", "SYS_\xc4\xd0\xd0\xd4\xb0\xb4\xc5\xa5", "\xc4\xd0\xd0\xd4\xcf\xc2\xb5\xd8", "SYS_\xc4\xd0\xd0\xd4\xbb\xac\xbf\xe9", "SYS_\xc4\xd0\xd0\xd4\xcf\xfb\xd2\xf4",
		"\xc4\xd0\xd0\xd4\xc6\xe4\xcb\xfb\xa5\xe9\xa5\xd9\xa5\xeb", "SYS_\xc4\xd0\xd0\xd4\xc6\xe4\xcb\xfb\xb0\xb4\xc5\xa5", "\xc4\xd0\xd0\xd4\xc6\xe4\xcb\xfb\xcf\xc2\xb5\xd8", "SYS_\xc4\xd0\xd0\xd4\xc6\xe4\xcb\xfb\xbb\xac\xbf\xe9", "SYS_\xc4\xd0\xd0\xd4\xc6\xe4\xcb\xfb\xcf\xfb\xd2\xf4",
		"SYS_\xcf\xd4\xca\xbe\xcf\xc2\xd2\xbb\xcc\xf5\xd0\xc5\xcf\xa2\xca\xb1\xa3\xac\xca\xb9\xd3\xef\xd2\xf4\xd6\xd0\xd6\xb9",
		"SYS_\xb2\xa5\xb7\xc5\xd3\xef\xd2\xf4\xca\xb1\xbd\xb5\xb5\xcd\xa3\xc2\xa3\xc7\xa3\xcd\xd2\xf4\xc1\xbf",
		"SYS_\xb4\xb0\xbf\xda\xb4\xa6\xd3\xda\xb7\xc7\xbc\xa4\xbb\xee\xd7\xb4\xcc\xac\xba\xf3\xbe\xb2\xd2\xf4"
	};
	static const Point authored[] = {{500,360},{1048,352},{596,354},{601,358},{1008,362},
		{623,389},{1045,385},{668,386},{671,389},{1005,391},
		{657,453},{1045,425},{668,426},{671,429},{1005,431},
		{561,470},{1045,465},{668,466},{671,469},{1005,471}, {500,532},{500,564},{500,596}};
	struct parts *parts[23];
	// This translation left the added background-voice row over the voice
	// and per-character rows. Repair only its exact editor-default geometry;
	// keep every control, identifier, binding and customized layout intact.
	for (unsigned i = 0; i < 23; i++) {
		int no = activity_part_number(a, names[i]);
		parts[i] = no > 0 ? parts_try_get(no) : NULL;
		if (!parts[i] || parts[i]->local.pos.x != authored[i].x || parts[i]->local.pos.y != authored[i].y)
			return;
	}
	for (unsigned i = 0; i < 23; i++) {
		int delta = i < 5 ? 18 : i < 20 ? 33 + (i/5-1)*8 : 38;
		PE_SetPos(parts[i]->no, authored[i].x, authored[i].y + delta);
		if (i >= 5 && i < 20 && i % 5 == 0) {
			struct parts_common *c = &parts[i]->sprites[0].common;
			int row = (i / 5 - 1) * 48 + 419;
			PE_SetPos(parts[i]->no, 658 - c->origin_offset.x - c->w,
				row + (32-c->h)/2 - c->origin_offset.y);
		}
	}
}

static void pactex_hide_preview_parts(struct activity *a, const char *path)
{
	if (pactex_is_resource(path, "Scene/80_Collection/CGMode/SceneCgModeDetail")) {
		int number = activity_part_number(a, "\xa3\xc3\xa3\xc7\xb2\xbf\xbc\xfe_000");
		struct parts *sample = number > 0 ? parts_try_get(number) : NULL;
		struct parts *host = parts_try_get(activity_part_number(a, "CgParent"));
		// The script populates CgParent with the selected image strip. The
		// separate full-screen editor CG sits above it and never changes.
		if (sample && host && sample->parent == host->parent &&
				sample->sprites[0].type == PARTS_SPRITE_CG)
			PE_SetShow(number, false);
		return;
	}
	if (pactex_is_resource(path, "Scene/90_System/Tutorial/SceneTutorial")) {
		// This scene owns separate Previous/Next/Close controls. Configure its
		// otherwise unconfigured footer bar through the original script's four
		// empty button slots; hiding the host would also remove the footer bar.
		for (int i = 0; i < a->nr_parts; i++) {
			struct parts *part = parts_try_get(a->parts[i].number);
			if (part && part->raw_component_type == 17 && !part->nr_uc_data &&
					part->user_component_name && !strcmp(part->user_component_name->text, "Fotter")) {
				struct string *key = cstr_to_string("Button"), *value = cstr_to_string(",,,");
				PE_SetUserComponentData(part->no, key, value);
				free_string(key); free_string(value);
			}
		}
		return;
	}
	if (pactex_is_resource(path, "Scene/31_Member/Status/SceneStatus")) {
		int number = activity_part_number(a, "Params_temp:0");
		struct parts *part = number > 0 ? parts_try_get(number) : NULL;
		// The separate editor instance is never updated with the live Player.
		// Otherwise its old numerals overlap the actual Params after item use.
		if (part && part->raw_component_type == 17 && !part->nr_uc_data
				&& part->user_component_name
				&& !strcmp(part->user_component_name->text, "PlayerParamDetailView"))
			PE_SetShow(number, false);
		return;
	}
	bool item_operation = pactex_is_resource(path, "Scene/32_Worker/Operation/ItemOperation");
	if (item_operation || pactex_is_resource(path, "Scene/31_Member/Status/StatusHomeView")) {
		// This page embeds an unused Fotter in addition to SceneStatus's live
		// footer. Its default buttons cover the real controls with blank faces.
		for (int i = 0; i < a->nr_parts; i++) {
			struct parts *part = parts_try_get(a->parts[i].number);
			if (part && part->raw_component_type == 17 && !part->nr_uc_data
					&& part->user_component_name
					&& (!strcmp(part->user_component_name->text, "Fotter")
						|| (item_operation && !strcmp(part->user_component_name->text, "Header"))))
				PE_SetShow(part->no, false);
		}
		return;
	}
	if (pactex_is_resource(path, "Scene/00_Component/Common/Footer/Footer")) {
		// Resource-default compatibility: the tutorial creates Fotter without
		// SetInfoText, leaving these exact authoring samples visible. This is
		// not a claim that the original VM clears arbitrary template strings.
		static const char sample[]="\xb2\xbf\xbc\xfe\xce\xc4\xb1\xbe";
		static const char *const labels[]={"Text1","Text2"};
		for (size_t i=0;i<sizeof(labels)/sizeof(*labels);i++) {
			int number=activity_part_number(a,labels[i]);
			struct parts *part=number>0?parts_try_get(number):NULL;
			if (!part || part->sprites[0].type!=PARTS_SPRITE_TEXT) continue;
			struct string *value=PE_GetText(number,1);
			if (!strcmp(value->text,sample)) {
				struct parts_common *common=&part->sprites[0].common;
				int width=common->w,height=common->h;
				PE_SetText(number,&EMPTY_STRING,1);
				parts_set_dims(part,common,width,height);
			}
			free_string(value);
		}
		return;
	}
	const char *base = path;
	for (const char *p = path; *p; p++) {
		if (*p == '/' || *p == '\\')
			base = p + 1;
	}
	size_t len = strlen(base);
	if (len >= 7 && !strcmp(base + len - 7, ".pactex"))
		len -= 7;

	if (len == sizeof("ShadowButton") - 1 && !memcmp(base, "ShadowButton", len)) {
		int number = activity_part_number(a, "Shadow");
		struct parts *part = number > 0 ? parts_try_get(number) : NULL;
		// The separate construction mock-up contains a literal sample label
		// and otherwise covers the live button's detector.
		if (part && part->sprites[0].type == PARTS_SPRITE_CONSTRUCTION_PROCESS)
			PE_SetShow(number, false);
		return;
	}

	if (len == sizeof("SceneHome") - 1 && !memcmp(base, "SceneHome", len)) {
		int number = activity_part_number(a, "NumDay");
		int sample = activity_part_number(a, "TextDay");
		struct parts *num = number > 0 ? parts_try_get(number) : NULL;
		struct parts *text = sample > 0 ? parts_try_get(sample) : NULL;
		// The separate text mock-up overlaps the live date counter.
		if (num && text && num->parent == text->parent &&
				num->sprites[0].type == PARTS_SPRITE_NUMERAL &&
				num->sprites[0].num.render_font) {
			struct string *value = PE_GetText(sample, 1);
			if (!strcmp(value->text, "123"))
				PE_SetShow(sample, false);
			free_string(value);
		}
		return;
	}

	static const char *const battle_templates[] = {
		"BattlePlayerParamViewEnemy", "BattlePlayerParamViewLastBoss",
		"BattlePlayerParamViewPlayer",
	};
	bool battle = false;
	for (size_t i = 0; i < sizeof(battle_templates) / sizeof(*battle_templates); i++) {
		if (strlen(battle_templates[i]) == len && !memcmp(base, battle_templates[i], len))
			battle = true;
	}
	if (!battle)
		return;

	// These parameter panels ship with the same sample character as a
	// translucent mock-up. The actual actors are separate components.
	static const char sample[] = "\xe7\xb2\xc7\x89\xe7\xb2\xc7\x89\xa3\xaf\xb4\xfd\xbb\xfa\xa3\xaf\xa3\xb0\xa3\xb1";
	for (int i = 0; i < a->nr_parts; i++) {
		struct parts *part = parts_try_get(a->parts[i].number);
		if (!part || part->local.alpha != 128)
			continue;
		struct parts_sprite *sprite = &part->sprites[PARTS_STATE_DEFAULT];
		if (sprite->type == PARTS_SPRITE_CG && sprite->cg.name &&
				!strcmp(sprite->cg.name->text, sample))
			PE_SetShow(part->no, false);
	}
}

static void pactex_center_config_labels(struct activity *a, const char *path)
{
	static const char prefix[] = "Scene/90_System/Config/";
	for (unsigned i = 0; i < sizeof(prefix) - 1; i++)
		if (!path[i] || (path[i] == '\\' ? '/' : path[i]) != prefix[i]) return;
	PE_UpdateComponent(0);
	for (int i = 0; i < a->nr_parts; i++) {
		struct parts *label = parts_try_get(a->parts[i].number);
		if (!label || label->sprites[0].type != PARTS_SPRITE_TEXT) continue;
		struct parts_text *text = &label->sprites[0].text;
		if (!text->nr_lines || text->nr_lines > 2) continue;
		struct parts *box = NULL; float best = INFINITY; bool child = false;
		for (int j = 0; j < a->nr_parts; j++) {
			struct parts *p = parts_try_get(a->parts[j].number);
			if (!p || p == label || (p != label->parent && p->parent != label->parent)) continue;
			const char *name = a->parts[j].name;
			size_t len = strlen(name);
			bool selected_button = p->sprites[0].type == PARTS_SPRITE_CG && len >= 4
				&& !strcmp(name + len - 4, "\xb0\xb4\xc5\xa5");
			if (p->type != PARTS_TYPE_BUTTON && !selected_button && strncmp(name, "Round", 5)) continue;
			struct parts_common *c = &p->sprites[0].common;
			if (c->w < 40 || c->h < 20 || c->h > 100) continue;
			bool is_parent = p == label->parent;
			int x = (is_parent ? 0 : p->local.pos.x) + c->origin_offset.x;
			int y = (is_parent ? 0 : p->local.pos.y) + c->origin_offset.y;
			if (label->local.pos.x < x || label->local.pos.x >= x + c->w
					|| label->local.pos.y < y || label->local.pos.y >= y + c->h) continue;
			float score = c->w * c->h;
			if (score < best) { best = score; box = p; child = is_parent; }
		}
		if (!box) continue;
		struct string *value = parts_text_get(text); Rectangle ink;
		bool measured = gfx_text_ink_bounds(&text->ts, value->text, text->lines[0].height, text->line_space, &ink);
		free_string(value); if (!measured) continue;
		struct parts_common *c = &box->sprites[0].common;
		// Keep the authored style/origin and input regions; move only the
		// label so its visible ink shares the background's center.
		PE_SetPos(label->no,
			lroundf((child ? 0 : box->local.pos.x) + c->origin_offset.x + c->w / 2.0f - text->common.origin_offset.x - ink.x - ink.w / 2.0f),
			lroundf((child ? 0 : box->local.pos.y) + c->origin_offset.y + c->h / 2.0f - text->common.origin_offset.y - ink.y - ink.h / 2.0f));
	}
}

bool PE_activity_read_file(struct string *name, struct string *filename)
{
	if (activity_get(name->text))
		return false;
	struct archive_data *data = activity_load_asset(filename->text);
	if (!data)
		return false;
	struct activity *a = activity_read_bytes(data->data, data->size);
	archive_free_data(data);
	if (!a)
		return false;
	if (use_gbk && a->ex)
		pactex_hide_preview_parts(a, filename->text);
	if (use_gbk && a->ex)
		pactex_layout_config_sound(a, filename->text);
	if (use_gbk && a->ex)
		pactex_center_config_labels(a, filename->text);
	static const char header[] = "Scene/00_Component/Common/Header/Header";
	if (use_gbk && a->ex && !strncmp(name->text, header, sizeof(header) - 1)
			&& (name->text[sizeof(header) - 1] == '\0' || name->text[sizeof(header) - 1] == ':')) {
		int lead = activity_part_number(a, "Caption1");
		int trailing = activity_part_number(a, "Caption2");
		struct parts *caption = trailing > 0 ? parts_try_get(trailing) : NULL;
		struct parts *first = lead > 0 ? parts_try_get(lead) : NULL;
		if (caption && first) {
			first->header_caption = caption->header_caption = true;
			caption->leading_caption = lead;
		}
	}
	if (!activities)
		activities = ht_create(32);
	ht_put(activities, name->text, NULL)->value = a;
	return true;
}

bool PE_activity_is_loaded(struct string *name)
{
	return !!activity_get(name->text);
}

int PE_activity_numof_parts(struct string *name)
{
	struct activity *a = activity_get(name->text);
	return a ? a->nr_parts : 0;
}

static void set_string(struct string **dst, const char *text)
{
	if (*dst)
		free_string(*dst);
	*dst = *text ? cstr_to_string(text) : string_ref(&EMPTY_STRING);
}

bool PE_activity_get_parts(struct string *name, int index, struct string **parts_name,
		int *number)
{
	struct activity *a = activity_get(name->text);
	struct activity_part *part = a && index >= 0 && index < a->nr_parts
		? &a->parts[index] : NULL;
	set_string(parts_name, part ? part->name : "");
	*number = part ? part->number : 0;
	return !!part;
}

bool PE_activity_is_exist_parts_by_name(struct string *name, struct string *parts_name)
{
	struct activity *a = activity_get(name->text);
	return a && activity_find_part_by_name(a, parts_name->text);
}

static struct activity_part *activity_find_part_by_number(struct activity *a, int number)
{
	for (int i = 0; i < a->nr_parts; i++) {
		if (a->parts[i].number == number)
			return &a->parts[i];
	}
	return NULL;
}

bool PE_activity_is_exist_parts_by_number(struct string *name, int number)
{
	struct activity *a = activity_get(name->text);
	return a && activity_find_part_by_number(a, number);
}

int PE_activity_get_parts_number(struct string *name, struct string *parts_name)
{
	struct activity *a = activity_get(name->text);
	return a ? activity_part_number(a, parts_name->text) : 0;
}

bool PE_activity_remove_parts(struct string *name, struct string *parts_name)
{
	struct activity *a = activity_get(name->text);
	if (!a)
		return false;
	for (int i = 0; i < a->nr_parts; i++) {
		if (!strcmp(a->parts[i].name, parts_name->text)) {
			PE_ReleaseParts(a->parts[i].number);
			a->parts[i].name = "";
			a->parts[i].number = 0;
			return true;
		}
	}
	return false;
}

void PE_activity_get_parts_name(struct string *name, int number, struct string **parts_name)
{
	struct activity *a = activity_get(name->text);
	struct activity_part *part = a ? activity_find_part_by_number(a, number) : NULL;
	set_string(parts_name, part ? part->name : "");
}

static struct activity_intent *activity_get_intent(struct string *name,
		struct string *parts_name)
{
	struct activity *a = activity_get(name->text);
	if (!a)
		return NULL;
	for (int i = 0; i < a->nr_intents; i++) {
		if (!strcmp(a->intents[i].name, parts_name->text))
			return &a->intents[i];
	}
	return NULL;
}

bool PE_activity_is_exist_intent_data(struct string *name, struct string *parts_name)
{
	return !!activity_get_intent(name, parts_name);
}

int PE_activity_numof_intent_data_destination(struct string *name, struct string *parts_name)
{
	struct activity_intent *intent = activity_get_intent(name, parts_name);
	return intent ? intent->destinations.count : 0;
}

void PE_activity_get_intent_data_destination(struct string *name, struct string *parts_name,
		int index, struct string **destination)
{
	struct activity_intent *intent = activity_get_intent(name, parts_name);
	const char *text = intent && index >= 0 && index < intent->destinations.count
		? intent->destinations.values[index] : "";
	set_string(destination, text);
}

int PE_activity_get_intent_data_type(struct string *name, struct string *parts_name)
{
	struct activity_intent *intent = activity_get_intent(name, parts_name);
	return intent ? intent->type : 0;
}

void PE_activity_get_func(struct string *name, struct string *parts_name, int state,
		struct string *map_id, struct string **function)
{
	struct activity *a = activity_get(name->text);
	if (a) {
		for (int i = 0; i < a->nr_functions; i++) {
			struct activity_functions *f = &a->functions[i];
			if (strcmp(f->name, parts_name->text))
				continue;
			for (int j = 0; j < f->nr_states; j++) {
				struct activity_function_state *s = &f->states[j];
				if (s->state != state)
					continue;
				for (int k = 0; k < s->nr_pairs; k++) {
					if (!strcmp(s->pairs[k].map_id, map_id->text)) {
						set_string(function, s->pairs[k].function);
						return;
					}
				}
			}
		}
	}
	set_string(function, "");
}

int PE_activity_numof_end_key(struct string *name)
{
	struct activity *a = activity_get(name->text);
	return a ? a->nr_end_keys : 0;
}

int PE_activity_get_end_key(struct string *name, int index)
{
	struct activity *a = activity_get(name->text);
	if (!a || index < 0 || index >= a->nr_end_keys)
		return 0;
	return a->end_keys[index];
}
