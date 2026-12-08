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

#include <limits.h>
#include "system4.h"
#include "system4/string.h"
#include "system4/archive.h"
#include "system4/little_endian.h"
#include "system4/hashtable.h"
#include "system4/flat.h"
#include <zlib.h>

#include "vm/page.h"
#include "asset_manager.h"
#include "parts.h"
#include "reign.h"
#include "parts_internal.h"
#include "../hll/iarray.h"

#define CURRENT_SAVE_VERSION 26

// Old save data can store a layout box as this sprite type.
#define LEGACY_SPRITE_LAYOUTBOX 12

static void save_parts_params(struct iarray_writer *w, struct parts_params *params)
{
	iarray_write(w, params->z);
	iarray_write_point(w, &params->pos);
	iarray_write(w, params->show);
	iarray_write(w, params->alpha);
	iarray_write_float(w, params->scale.x);
	iarray_write_float(w, params->scale.y);
	iarray_write_float(w, params->rotation.x);
	iarray_write_float(w, params->rotation.y);
	iarray_write_float(w, params->rotation.z);
	iarray_write_color(w, &params->add_color);
	iarray_write_color(w, &params->multiply_color);
	iarray_write(w, params->alpha_clipper_parts_no);
}

static void load_parts_params(struct iarray_reader *r, struct parts_params *params, int version)
{
	params->z = iarray_read(r);
	iarray_read_point(r, &params->pos);
	params->show = iarray_read(r);
	params->alpha = iarray_read(r);
	params->scale.x = iarray_read_float(r);
	params->scale.y = iarray_read_float(r);
	params->rotation.x = iarray_read_float(r);
	params->rotation.y = iarray_read_float(r);
	params->rotation.z = iarray_read_float(r);
	iarray_read_color(r, &params->add_color);
	iarray_read_color(r, &params->multiply_color);
	if (version >= 7)
		params->alpha_clipper_parts_no = iarray_read(r);
}

static void save_parts_cg(struct iarray_writer *w, struct parts_cg *cg)
{
	iarray_write(w, cg->no);
	iarray_write_string_or_null(w, cg->name);
}

static void load_parts_cg(struct iarray_reader *r, struct parts *parts, struct parts_cg *cg)
{
	int no = iarray_read(r);
	struct string *name = iarray_read_string_or_null(r);
	if (name) {
		parts_cg_set(parts, cg, name);
		free_string(name);
	} else if (no) {
		parts_cg_set_by_index(parts, cg, no);
	}
}

static void save_parts_text(struct iarray_writer *w, struct parts_text *text)
{
	iarray_write(w, text->line_space);
	iarray_write_text_style(w, &text->ts);
	iarray_write(w, text->nr_lines);
	for (unsigned i = 0; i < text->nr_lines; i++) {
		struct string *s = parts_text_line_get(&text->lines[i]);
		iarray_write_string(w, s);
		free_string(s);
	}
}

static void load_parts_text(struct iarray_reader *r, struct parts *parts,
		struct parts_text *text)
{
	// FIXME: this won't accurately restore the text state if the text style
	//        varies per-character
	text->line_space = iarray_read(r);
	iarray_read_text_style(r, &text->ts);

	text->nr_lines = 0;
	text->lines = NULL;
	text->cursor.x = 0;
	text->cursor.y = 0;

	int nr_lines = iarray_read(r);
	for (int i = 0; i < nr_lines; i++) {
		struct string *line = iarray_read_string(r);
		if (i > 0) {
			struct string *nl = make_string("\n", 1);
			parts_text_append(parts, text, nl);
			free_string(nl);
		}
		parts_text_append(parts, text, line);
		free_string(line);
	}
}

static void save_parts_animation(struct iarray_writer *w, struct parts_animation *anim)
{
	iarray_write_string_or_null(w, anim->cg_name);
	iarray_write(w, anim->start_no);
	iarray_write(w, anim->nr_frames);
	iarray_write(w, anim->frame_time);
	iarray_write(w, anim->elapsed);
	iarray_write(w, anim->current_frame);
}

static void load_parts_animation(struct iarray_reader *r, struct parts *parts,
		struct parts_animation *anim)
{
	struct string *cg_name = iarray_read_string_or_null(r);
	int start_no = iarray_read(r);
	int nr_frames = iarray_read(r);
	int frame_time = iarray_read(r);

	if (cg_name) {
		parts_animation_set_cg(parts, anim, cg_name, start_no, nr_frames, frame_time);
		free_string(cg_name);
	} else {
		parts_animation_set_cg_by_index(parts, anim, start_no, nr_frames, frame_time);
	}

	anim->elapsed = iarray_read(r);
	anim->current_frame = iarray_read(r);
	if (anim->nr_frames && anim->current_frame < anim->nr_frames)
		anim->common.texture = anim->frames[anim->current_frame];
}

static void save_parts_numeral(struct iarray_writer *w, struct parts_numeral *num)
{
	iarray_write(w, num->have_num);
	iarray_write(w, num->num);
	iarray_write(w, num->space);
	iarray_write(w, num->show_comma);
	iarray_write(w, num->length);
	iarray_write(w, num->font_no);
	iarray_write(w, num->render_font);
	if (num->render_font) {
		iarray_write(w, num->full_width);
		iarray_write(w, num->zero_pad);
		iarray_write_text_style(w, &num->ts);
	}
}

static void load_parts_numeral(struct iarray_reader *r, struct parts *parts,
		struct parts_numeral *num, int version)
{
	num->have_num = iarray_read(r);
	num->num = iarray_read(r);
	num->space = iarray_read(r);
	num->show_comma = iarray_read(r);
	num->length = iarray_read(r);
	num->font_no = iarray_read(r);
	if (version >= 11 && (num->render_font = iarray_read(r))) {
		num->full_width = iarray_read(r);
		num->zero_pad = iarray_read(r);
		iarray_read_text_style(r, &num->ts);
	}

	if (num->have_num)
		parts_numeral_set_number(parts, num, num->num);
}

static void save_parts_gauge(struct iarray_writer *w, struct parts_gauge *gauge)
{
	iarray_write(w, gauge->cg_no);
	iarray_write_float(w, gauge->rate);
	iarray_write(w, gauge->reverse);
	iarray_write_float(w, gauge->numerator);
	iarray_write_float(w, gauge->denominator);
}

static void load_parts_gauge(struct iarray_reader *r, struct parts *parts,
		struct parts_gauge *gauge, bool vert, int version)
{
	gauge->cg_no = iarray_read(r);
	gauge->rate = iarray_read_float(r);
	gauge->reverse = version >= 10 && iarray_read(r);
	float numerator = version >= 18 ? iarray_read_float(r) : gauge->rate;
	float denominator = version >= 18 ? iarray_read_float(r) : 1.0f;

	if (gauge->cg_no >= 0)
		parts_gauge_set_cg_by_index(parts, gauge, gauge->cg_no);
	if (vert)
		parts_vgauge_set_rate(parts, gauge, gauge->rate);
	else
		parts_hgauge_set_rate(parts, gauge, gauge->rate);
	gauge->numerator = numerator;
	gauge->denominator = denominator;
}

static void save_parts_cp_op(struct iarray_writer *w, struct parts_cp_op *op)
{
	iarray_write(w, op->type);
	switch (op->type) {
	case PARTS_CP_CREATE:
	case PARTS_CP_CREATE_PIXEL_ONLY:
		iarray_write(w, op->create.w);
		iarray_write(w, op->create.h);
		break;
	case PARTS_CP_CG:
		iarray_write_string(w, op->cg.name);
		break;
	case PARTS_CP_FILL:
	case PARTS_CP_FILL_ALPHA_COLOR:
	case PARTS_CP_FILL_AMAP:
	case PARTS_CP_FILL_WITH_ALPHA:
	case PARTS_CP_DRAW_RECT:
		iarray_write(w, op->fill.x);
		iarray_write(w, op->fill.y);
		iarray_write(w, op->fill.w);
		iarray_write(w, op->fill.h);
		iarray_write(w, op->fill.r);
		iarray_write(w, op->fill.g);
		iarray_write(w, op->fill.b);
		iarray_write(w, op->fill.a);
		break;
	case PARTS_CP_DRAW_CUT_CG:
	case PARTS_CP_COPY_CUT_CG:
		iarray_write_string(w, op->cut_cg.cg_name);
		iarray_write(w, op->cut_cg.dx);
		iarray_write(w, op->cut_cg.dy);
		iarray_write(w, op->cut_cg.dw);
		iarray_write(w, op->cut_cg.dh);
		iarray_write(w, op->cut_cg.sx);
		iarray_write(w, op->cut_cg.sy);
		iarray_write(w, op->cut_cg.sw);
		iarray_write(w, op->cut_cg.sh);
		iarray_write(w, op->cut_cg.interp_type);
		break;
	case PARTS_CP_DRAW_TEXT:
	case PARTS_CP_COPY_TEXT:
	case PARTS_CP_ONLY_ALPHA_TEXT:
	case PARTS_CP_ALPHA_BLEND_TEXT:
		iarray_write_string(w, op->text.text);
		iarray_write(w, op->text.x);
		iarray_write(w, op->text.y);
		iarray_write(w, op->text.line_space);
		iarray_write_text_style(w, &op->text.style);
		break;
	case PARTS_CP_GRAY_FILTER:
		iarray_write(w, op->filter.x);
		iarray_write(w, op->filter.y);
		iarray_write(w, op->filter.w);
		iarray_write(w, op->filter.h);
		iarray_write(w, op->filter.full_size);
		break;
	case PARTS_CP_BLUR_FILTER:
		iarray_write(w, op->blur.x); iarray_write(w, op->blur.y);
		iarray_write(w, op->blur.w); iarray_write(w, op->blur.h);
		iarray_write(w, op->blur.radius);
		iarray_write(w, op->blur.horizontal); iarray_write(w, op->blur.full_size);
		break;
	case PARTS_CP_MUL_AMAP_GRADATION:
		iarray_write(w, op->gradation.x);
		iarray_write(w, op->gradation.y);
		iarray_write(w, op->gradation.w);
		iarray_write(w, op->gradation.h);
		iarray_write(w, op->gradation.first_a);
		iarray_write(w, op->gradation.last_a);
		iarray_write(w, op->gradation.horizontal);
		iarray_write(w, op->gradation.full_size);
		break;
	case PARTS_CP_RGB_GRADATION:
		iarray_write(w, op->rgb_gradation.x);
		iarray_write(w, op->rgb_gradation.y);
		iarray_write(w, op->rgb_gradation.w);
		iarray_write(w, op->rgb_gradation.h);
		iarray_write(w, op->rgb_gradation.top_r);
		iarray_write(w, op->rgb_gradation.top_g);
		iarray_write(w, op->rgb_gradation.top_b);
		iarray_write(w, op->rgb_gradation.bottom_r);
		iarray_write(w, op->rgb_gradation.bottom_g);
		iarray_write(w, op->rgb_gradation.bottom_b);
		iarray_write(w, op->rgb_gradation.full_size);
		break;
	case PARTS_CP_CIRCLE_AMAP:
		iarray_write(w, op->circle.x);
		iarray_write(w, op->circle.y);
		iarray_write(w, op->circle.radius);
		iarray_write(w, op->circle.alpha);
		iarray_write(w, op->circle.line_width);
		iarray_write(w, op->circle.filled);
		break;
	case PARTS_CP_POLYGON_ALPHA_BLEND:
		iarray_write(w,op->polygon.count);
		for (unsigned i=0;i<op->polygon.count;i++) iarray_write_point(w,&op->polygon.points[i]);
		iarray_write_color(w,&op->polygon.color);
		iarray_write(w,op->polygon.round_corner);
		iarray_write(w,op->polygon.angle);
		break;
	case PARTS_CP_CIRCLE_ALPHA_BLEND:
		iarray_write(w,op->color_circle.x); iarray_write(w,op->color_circle.y);
		iarray_write(w,op->color_circle.radius); iarray_write_color(w,&op->color_circle.color);
		break;
	case PARTS_CP_CIRCLE_IN_RECT:
		iarray_write(w, op->circle_rect.rect.x); iarray_write(w, op->circle_rect.rect.y);
		iarray_write(w, op->circle_rect.rect.w); iarray_write(w, op->circle_rect.rect.h);
		iarray_write_color(w, &op->circle_rect.color);
		iarray_write(w, op->circle_rect.command); iarray_write(w, op->circle_rect.start_angle);
		iarray_write(w, op->circle_rect.sweep_angle); iarray_write(w, op->circle_rect.angle);
		break;
	}
}

static struct string *load_cp_cg_name(struct iarray_reader *r, int version)
{
	if (version >= 5)
		return iarray_read_string(r);
	// In version 4 and earlier, the CG name was stored as an integer ID.
	// Convert it to a string name by looking up the asset.
	int cg_no = iarray_read(r);
	if (cg_no <= 0)
		return string_ref(&EMPTY_STRING);
	struct archive_data *data = asset_get(ASSET_CG, cg_no);
	if (!data)
		return string_ref(&EMPTY_STRING);
	struct string *name = cstr_to_string(data->name);
	archive_free_data(data);
	return name;
}

static void load_cp_blend_color(struct iarray_reader *r, SDL_Color *color)
{
	int channels[4];
	for (int i=0;i<4;i++) {
		channels[i]=iarray_read(r);
		if (channels[i]<0 || channels[i]>255) r->error=1;
	}
	*color=(SDL_Color){channels[0],channels[1],channels[2],channels[3]};
}

static struct parts_cp_op *load_parts_cp_op(struct iarray_reader *r, int version)
{
	struct parts_cp_op *op = xcalloc(1, sizeof(struct parts_cp_op));
	op->type = iarray_read(r);
	if (op->type<0 || op->type>=PARTS_NR_CP_TYPES ||
			(version<16 && op->type>=PARTS_CP_POLYGON_ALPHA_BLEND) ||
			(version<17 && op->type>=PARTS_CP_ONLY_ALPHA_TEXT) ||
			(version<20 && op->type>=PARTS_CP_ALPHA_BLEND_TEXT) ||
			(version<21 && op->type>=PARTS_CP_BLUR_FILTER) ||
			(version<23 && op->type>=PARTS_CP_CIRCLE_IN_RECT)) {
		r->error=1;
		free(op);
		return NULL;
	}
	switch (op->type) {
	case PARTS_CP_CREATE:
	case PARTS_CP_CREATE_PIXEL_ONLY:
		op->create.w = iarray_read(r);
		op->create.h = iarray_read(r);
		break;
	case PARTS_CP_CG:
		op->cg.name = load_cp_cg_name(r, version);
		break;
	case PARTS_CP_FILL:
	case PARTS_CP_FILL_ALPHA_COLOR:
	case PARTS_CP_FILL_AMAP:
	case PARTS_CP_FILL_WITH_ALPHA:
	case PARTS_CP_DRAW_RECT:
		op->fill.x = iarray_read(r);
		op->fill.y = iarray_read(r);
		op->fill.w = iarray_read(r);
		op->fill.h = iarray_read(r);
		op->fill.r = iarray_read(r);
		op->fill.g = iarray_read(r);
		op->fill.b = iarray_read(r);
		op->fill.a = iarray_read(r);
		break;
	case PARTS_CP_DRAW_CUT_CG:
	case PARTS_CP_COPY_CUT_CG:
		op->cut_cg.cg_name = load_cp_cg_name(r, version);
		op->cut_cg.dx = iarray_read(r);
		op->cut_cg.dy = iarray_read(r);
		op->cut_cg.dw = iarray_read(r);
		op->cut_cg.dh = iarray_read(r);
		op->cut_cg.sx = iarray_read(r);
		op->cut_cg.sy = iarray_read(r);
		op->cut_cg.sw = iarray_read(r);
		op->cut_cg.sh = iarray_read(r);
		op->cut_cg.interp_type = iarray_read(r);
		break;
	case PARTS_CP_DRAW_TEXT:
	case PARTS_CP_COPY_TEXT:
	case PARTS_CP_ONLY_ALPHA_TEXT:
	case PARTS_CP_ALPHA_BLEND_TEXT:
		op->text.text = iarray_read_string(r);
		op->text.x = iarray_read(r);
		op->text.y = iarray_read(r);
		op->text.line_space = iarray_read(r);
		iarray_read_text_style(r, &op->text.style);
		break;
	case PARTS_CP_GRAY_FILTER:
		op->filter.x = iarray_read(r);
		op->filter.y = iarray_read(r);
		op->filter.w = iarray_read(r);
		op->filter.h = iarray_read(r);
		op->filter.full_size = !!iarray_read(r);
		break;
	case PARTS_CP_BLUR_FILTER:
		op->blur.x = iarray_read(r); op->blur.y = iarray_read(r);
		op->blur.w = iarray_read(r); op->blur.h = iarray_read(r);
		op->blur.radius = iarray_read(r);
		op->blur.horizontal = !!iarray_read(r); op->blur.full_size = !!iarray_read(r);
		if (op->blur.radius < 0) r->error = 1;
		break;
	case PARTS_CP_MUL_AMAP_GRADATION:
		op->gradation.x = iarray_read(r);
		op->gradation.y = iarray_read(r);
		op->gradation.w = iarray_read(r);
		op->gradation.h = iarray_read(r);
		op->gradation.first_a = iarray_read(r);
		op->gradation.last_a = iarray_read(r);
		op->gradation.horizontal = !!iarray_read(r);
		op->gradation.full_size = !!iarray_read(r);
		break;
	case PARTS_CP_RGB_GRADATION:
		op->rgb_gradation.x = iarray_read(r);
		op->rgb_gradation.y = iarray_read(r);
		op->rgb_gradation.w = iarray_read(r);
		op->rgb_gradation.h = iarray_read(r);
		op->rgb_gradation.top_r = iarray_read(r);
		op->rgb_gradation.top_g = iarray_read(r);
		op->rgb_gradation.top_b = iarray_read(r);
		op->rgb_gradation.bottom_r = iarray_read(r);
		op->rgb_gradation.bottom_g = iarray_read(r);
		op->rgb_gradation.bottom_b = iarray_read(r);
		op->rgb_gradation.full_size = !!iarray_read(r);
		break;
	case PARTS_CP_CIRCLE_AMAP:
		op->circle.x = iarray_read(r);
		op->circle.y = iarray_read(r);
		op->circle.radius = iarray_read(r);
		op->circle.alpha = iarray_read(r);
		op->circle.line_width = iarray_read(r);
		op->circle.filled = !!iarray_read(r);
		break;
	case PARTS_CP_POLYGON_ALPHA_BLEND: {
		int count=iarray_read(r);
		if (count<3 || count>PARTS_MAX_POLYGON_POINTS || r->pos>r->size ||
				r->size-r->pos<6 || (unsigned)count>(r->size-r->pos-6)/2) {
			r->error=1; free(op); return NULL;
		}
		op->polygon.count=count;
		op->polygon.points=xcalloc(count,sizeof(Point));
		for (int i=0;i<count;i++) iarray_read_point(r,&op->polygon.points[i]);
		load_cp_blend_color(r,&op->polygon.color);
		int rounded=iarray_read(r);
		if (rounded!=0 && rounded!=1) r->error=1;
		op->polygon.round_corner=rounded; op->polygon.angle=iarray_read(r);
		break;
	}
	case PARTS_CP_CIRCLE_ALPHA_BLEND:
		op->color_circle.x=iarray_read(r); op->color_circle.y=iarray_read(r);
		op->color_circle.radius=iarray_read(r); load_cp_blend_color(r,&op->color_circle.color);
		if (op->color_circle.radius<0 || op->color_circle.radius>INT_MAX/2) r->error=1;
		break;
	case PARTS_CP_CIRCLE_IN_RECT:
		op->circle_rect.rect.x = iarray_read(r); op->circle_rect.rect.y = iarray_read(r);
		op->circle_rect.rect.w = iarray_read(r); op->circle_rect.rect.h = iarray_read(r);
		load_cp_blend_color(r, &op->circle_rect.color);
		op->circle_rect.command = iarray_read(r); op->circle_rect.start_angle = iarray_read(r);
		op->circle_rect.sweep_angle = iarray_read(r); op->circle_rect.angle = iarray_read(r);
		if (op->circle_rect.rect.w < 0 || op->circle_rect.rect.h < 0 ||
				(op->circle_rect.command != PARTS_CP_CMD_FILL_CIRCLE_AMAP_IN_RECT &&
				 op->circle_rect.command != PARTS_CP_CMD_FILL_CIRCLE_ALPHA_BLEND_IN_RECT &&
				 op->circle_rect.command != PARTS_CP_CMD_FILL_PIE_WITH_ALPHA_IN_RECT)) r->error = 1;
		break;
	}
	if (r->error) {parts_cp_op_free(op);return NULL;}
	return op;
}

static void save_parts_construction_process(struct iarray_writer *w,
		struct parts_construction_process *cproc)
{
	unsigned ops_count_pos = iarray_writer_pos(w);
	iarray_write(w, 0); // size of ops list

	unsigned ops_count = 0;
	struct parts_cp_op *op;
	TAILQ_FOREACH(op, &cproc->ops, entry) {
		save_parts_cp_op(w, op);
		ops_count++;
	}

	iarray_write_at(w, ops_count_pos, ops_count);
}

static void load_parts_construction_process(struct iarray_reader *r, struct parts *parts,
		struct parts_construction_process *cproc, int version)
{
	int ops_count = iarray_read(r);
	if (ops_count<0 || r->pos>r->size || (unsigned)ops_count>r->size-r->pos) {r->error=1;return;}
	for (int i = 0; i < ops_count; i++) {
		struct parts_cp_op *op = load_parts_cp_op(r, version);
		if (!op) {r->error=1;return;}
		parts_add_cp_op(cproc, op);
	}
	if (!parts_build_construction_process(parts, cproc)) r->error=1;
}

static void save_parts_flash(struct iarray_writer *w, struct parts_flash *flash)
{
	iarray_write_string_or_null(w, flash->name);
	iarray_write(w, flash->stopped);
	iarray_write(w, flash->current_frame);
}

static void load_parts_flash(struct iarray_reader *r, struct parts *parts,
		struct parts_flash *flash)
{
	struct string *name = iarray_read_string_or_null(r);
	parts_flash_load(parts, flash, name);
	free_string(name);
	flash->stopped = !!iarray_read(r);
	parts_flash_seek(flash, iarray_read(r));
}

static void save_parts_flat(struct iarray_writer *w, struct parts_flat *flat)
{
	iarray_write_string_or_null(w, flat->name);
}

static void load_parts_flat(struct iarray_reader *r, struct parts *parts,
		struct parts_flat *flat)
{
	struct string *name = iarray_read_string_or_null(r);
	parts_flat_load(parts, flat, name);
	if (name)
		free_string(name);
	flat->needs_advance = true;
}

static void save_back_flat_state(struct iarray_writer *w, struct flat_layer_state *state)
{
	iarray_write(w, state->current_frame);
	iarray_write(w, state->stopped);
	iarray_write(w, state->suppress_advance);
	iarray_write(w, state->jump_target);
	iarray_write(w, state->nr_timelines);
	for (size_t i = 0; i < state->nr_timelines; i++) {
		iarray_write(w, state->last_script_keys[i]);
		iarray_write(w, !!state->children[i]);
		if (state->children[i])
			save_back_flat_state(w, state->children[i]);
	}
}

static bool load_back_flat_state(struct iarray_reader *r, struct parts_flat *flat,
		struct flat_layer_state *state, struct flat_timeline *timelines,
		size_t nr_timelines, unsigned depth)
{
	if (!state || depth > FLAT_MAX_ANCESTOR_DEPTH) {
		r->error = 1;
		return false;
	}
	state->current_frame = iarray_read(r);
	state->stopped = iarray_read(r);
	state->suppress_advance = iarray_read(r);
	state->jump_target = iarray_read(r);
	int count = iarray_read(r);
	if (r->error || state->current_frame < 0 || count < 0 ||
		(size_t)count != nr_timelines || (unsigned)count > (r->size - r->pos) / 2) {
		r->error = 1;
		return false;
	}
	for (int i = 0; i < count; i++) {
		state->last_script_keys[i] = iarray_read(r);
		int child = iarray_read(r);
		if (r->error || (child != 0 && child != 1)) {
			r->error = 1;
			return false;
		}
		if (!child)
			continue;
		int library = parts_flat_find_library(flat->flat, timelines[i].library_name->text);
		if (library < 0 || flat->flat->libraries[library].type != FLAT_LIB_TIMELINE) {
			r->error = 1;
			return false;
		}
		struct flat_library *lib = &flat->flat->libraries[library];
		struct flat_layer_state *next = xcalloc(1, sizeof(*next));
		next->nr_timelines = lib->timeline.nr_timelines;
		next->last_script_keys = xcalloc(next->nr_timelines, sizeof(int));
		next->children = xcalloc(next->nr_timelines, sizeof(*next->children));
		state->children[i] = next;
		if (!load_back_flat_state(r, flat, next, lib->timeline.timelines,
			lib->timeline.nr_timelines, depth + 1))
			return false;
	}
	return !r->error;
}

static void save_back_scene_runtime(struct iarray_writer *w, struct parts *parts)
{
	for (int i = 0; i < PARTS_NR_STATES; i++) {
		struct parts_sprite *sprite = &parts->sprites[i];
		bool flat = sprite->type == PARTS_SPRITE_FLAT && sprite->flat.root_state;
		iarray_write(w, flat);
		if (flat)
			save_back_flat_state(w, sprite->flat.root_state);
	}
}

static bool load_back_scene_runtime(struct iarray_reader *r, struct parts *parts)
{
	for (int i = 0; i < PARTS_NR_STATES; i++) {
		int present = iarray_read(r);
		if (r->error || (present != 0 && present != 1))
			return false;
		if (!present)
			continue;
		struct parts_sprite *sprite = &parts->sprites[i];
		if (sprite->type != PARTS_SPRITE_FLAT || !sprite->flat.flat)
			return false;
		struct parts_flat *flat = &sprite->flat;
		if (!load_back_flat_state(r, flat, flat->root_state, flat->flat->timelines,
			flat->flat->nr_timelines, 0))
			return false;
		flat->needs_advance = false;
		flat->stopped = true;
	}
	return !r->error;
}

static void save_parts_3dlayer(struct iarray_writer *w, struct parts_3dlayer *l)
{
	struct RE_plugin *plugin = l->plugin >= 0 ? RE_get_plugin(l->plugin) : NULL;
	iarray_write(w, !!plugin);
	if (plugin)
		RE_plugin_serialize(plugin, w);
}

static void load_parts_3dlayer(struct iarray_reader *r, struct parts_3dlayer *l,
		int version)
{
	if (!iarray_read(r))
		return;
	if (!parts_3dlayer_create_plugin(l))
		VM_ERROR("cannot create 3D layer plugin");
	RE_plugin_deserialize(RE_get_plugin(l->plugin), r, version);
}

static void save_parts_layoutbox(struct iarray_writer *w, struct parts_layoutbox *lb)
{
	iarray_write(w, lb->layout_type);
	iarray_write(w, lb->wrap);
	iarray_write(w, lb->wrap_size);
	iarray_write(w, lb->align);
	iarray_write(w, lb->padding_top);
	iarray_write(w, lb->padding_bottom);
	iarray_write(w, lb->padding_left);
	iarray_write(w, lb->padding_right);
}

static void load_parts_layoutbox(struct iarray_reader *r, struct parts_layoutbox *lb)
{
	lb->layout_type = iarray_read(r);
	lb->wrap = iarray_read(r);
	lb->wrap_size = iarray_read(r);
	lb->align = iarray_read(r);
	lb->padding_top = iarray_read(r);
	lb->padding_bottom = iarray_read(r);
	lb->padding_left = iarray_read(r);
	lb->padding_right = iarray_read(r);
}

static void save_parts_sprite(struct iarray_writer *w, struct parts_sprite *sprite)
{
	iarray_write(w, sprite->type);
	iarray_write(w, sprite->common.w);
	iarray_write(w, sprite->common.h);
	iarray_write_point(w, &sprite->common.origin_offset);
	iarray_write_rectangle(w, &sprite->common.hitbox);
	iarray_write_rectangle(w, &sprite->common.surface_area);
	switch (sprite->type) {
	case PARTS_SPRITE_NONE:
	case PARTS_SPRITE_MOVIE:
	case PARTS_SPRITE_RECT_DETECTION:
		break;
	case PARTS_SPRITE_3DLAYER:
		save_parts_3dlayer(w, &sprite->layer3d);
		break;
	case PARTS_SPRITE_CG:
		save_parts_cg(w, &sprite->cg);
		break;
	case PARTS_SPRITE_TEXT:
		save_parts_text(w, &sprite->text);
		break;
	case PARTS_SPRITE_ANIMATION:
		save_parts_animation(w, &sprite->anim);
		break;
	case PARTS_SPRITE_NUMERAL:
		save_parts_numeral(w, &sprite->num);
		break;
	case PARTS_SPRITE_HGAUGE:
	case PARTS_SPRITE_VGAUGE:
		save_parts_gauge(w, &sprite->gauge);
		break;
	case PARTS_SPRITE_CONSTRUCTION_PROCESS:
		save_parts_construction_process(w, &sprite->cproc);
		break;
	case PARTS_SPRITE_FLASH:
		save_parts_flash(w, &sprite->flash);
		break;
	case PARTS_SPRITE_FLAT:
		save_parts_flat(w, &sprite->flat);
		break;
	}
}

static void load_parts_sprite(struct iarray_reader *r, struct parts *parts,
		struct parts_sprite *sprite, int version)
{
	int type = iarray_read(r);
	if (type == LEGACY_SPRITE_LAYOUTBOX)
		VM_ERROR("layout box sprite in save data is not supported");
	parts_sprite_reset(sprite, type);
	sprite->common.w = iarray_read(r);
	sprite->common.h = iarray_read(r);
	iarray_read_point(r, &sprite->common.origin_offset);
	iarray_read_rectangle(r, &sprite->common.hitbox);
	iarray_read_rectangle(r, &sprite->common.surface_area);
	switch (sprite->type) {
	case PARTS_SPRITE_NONE:
	case PARTS_SPRITE_MOVIE:
	case PARTS_SPRITE_RECT_DETECTION:
		break;
	case PARTS_SPRITE_3DLAYER:
		if (version > 5)
			load_parts_3dlayer(r, &sprite->layer3d, version);
		break;
	case PARTS_SPRITE_CG:
		load_parts_cg(r, parts, &sprite->cg);
		break;
	case PARTS_SPRITE_TEXT:
		load_parts_text(r, parts, &sprite->text);
		break;
	case PARTS_SPRITE_ANIMATION:
		load_parts_animation(r, parts, &sprite->anim);
		break;
	case PARTS_SPRITE_NUMERAL:
		load_parts_numeral(r, parts, &sprite->num, version);
		break;
	case PARTS_SPRITE_HGAUGE:
		load_parts_gauge(r, parts, &sprite->gauge, false, version);
		break;
	case PARTS_SPRITE_VGAUGE:
		load_parts_gauge(r, parts, &sprite->gauge, true, version);
		break;
	case PARTS_SPRITE_CONSTRUCTION_PROCESS:
		load_parts_construction_process(r, parts, &sprite->cproc, version);
		break;
	case PARTS_SPRITE_FLASH:
		load_parts_flash(r, parts, &sprite->flash);
		break;
	case PARTS_SPRITE_FLAT:
		load_parts_flat(r, parts, &sprite->flat);
		break;
	}
}

static void save_parts_motion(struct iarray_writer *w, struct parts_motion *motion)
{
	iarray_write(w, motion->type);
	switch (motion->type) {
	case PARTS_MOTION_POS:
		iarray_write(w, motion->begin.x);
		iarray_write(w, motion->begin.y);
		iarray_write(w, motion->end.x);
		iarray_write(w, motion->end.y);
		break;
	case PARTS_MOTION_ALPHA:
	case PARTS_MOTION_CG:
	case PARTS_MOTION_NUMERAL_NUMBER:
		iarray_write(w, motion->begin.i);
		iarray_write(w, motion->end.i);
		break;
	case PARTS_MOTION_HGAUGE_RATE:
	case PARTS_MOTION_VGAUGE_RATE:
	case PARTS_MOTION_MAG_X:
	case PARTS_MOTION_MAG_Y:
	case PARTS_MOTION_ROTATE_X:
	case PARTS_MOTION_ROTATE_Y:
	case PARTS_MOTION_ROTATE_Z:
		iarray_write_float(w, motion->begin.f);
		iarray_write_float(w, motion->end.f);
		break;
	case PARTS_MOTION_VIBRATION_SIZE:
		iarray_write(w, motion->begin.x);
		iarray_write(w, motion->begin.y);
		break;
	}
	iarray_write(w, motion->begin_time);
	iarray_write(w, motion->end_time);
}

static struct parts_motion *load_parts_motion(struct iarray_reader *r)
{
	struct parts_motion *motion = xcalloc(1, sizeof(struct parts_motion));
	motion->type = iarray_read(r);
	switch (motion->type) {
	case PARTS_MOTION_POS:
		motion->begin.x = iarray_read(r);
		motion->begin.y = iarray_read(r);
		motion->end.x = iarray_read(r);
		motion->end.y = iarray_read(r);
		break;
	case PARTS_MOTION_ALPHA:
	case PARTS_MOTION_CG:
	case PARTS_MOTION_NUMERAL_NUMBER:
		motion->begin.i = iarray_read(r);
		motion->end.i = iarray_read(r);
		break;
	case PARTS_MOTION_HGAUGE_RATE:
	case PARTS_MOTION_VGAUGE_RATE:
	case PARTS_MOTION_MAG_X:
	case PARTS_MOTION_MAG_Y:
	case PARTS_MOTION_ROTATE_X:
	case PARTS_MOTION_ROTATE_Y:
	case PARTS_MOTION_ROTATE_Z:
		motion->begin.f = iarray_read_float(r);
		motion->end.f = iarray_read_float(r);
		break;
	case PARTS_MOTION_VIBRATION_SIZE:
		motion->begin.x = iarray_read(r);
		motion->begin.y = iarray_read(r);
		break;
	}
	motion->begin_time = iarray_read(r);
	motion->end_time = iarray_read(r);
	return motion;
}

static void save_parts_button_style(struct iarray_writer *w, struct parts_button_style *s)
{
	iarray_write(w, s->w);
	iarray_write(w, s->h);
	iarray_write(w, s->r);
	iarray_write(w, s->g);
	iarray_write(w, s->b);
	iarray_write_text_style(w, &s->font);
	iarray_write_string(w, s->cg_name);
	iarray_write_string(w, s->flat_name);
	iarray_write_string(w, s->text);
	iarray_write(w, s->text_align);
	iarray_write(w, s->line_space);
}

static void load_parts_button_style(struct iarray_reader *r, struct parts_button_style *s)
{
	s->w = iarray_read(r);
	s->h = iarray_read(r);
	s->r = iarray_read(r);
	s->g = iarray_read(r);
	s->b = iarray_read(r);
	iarray_read_text_style(r, &s->font);
	free_string(s->cg_name);
	free_string(s->flat_name);
	free_string(s->text);
	s->cg_name = iarray_read_string(r);
	s->flat_name = iarray_read_string(r);
	s->text = iarray_read_string(r);
	s->text_align = iarray_read(r);
	s->line_space = iarray_read(r);
}

static void save_parts_button(struct iarray_writer *w, struct parts_button *b)
{
	save_parts_button_style(w, &b->style);
	iarray_write(w, b->enabled);
}

static void load_parts_button(struct iarray_reader *r, struct parts *parts)
{
	struct parts_button *b = parts_get_button(parts);
	load_parts_button_style(r, &b->style);
	b->enabled = iarray_read(r);
	parts_button_rebuild(parts);
}

static void save_parts_checkbox(struct iarray_writer *w, struct parts_checkbox *c)
{
	save_parts_button_style(w, &c->style);
	iarray_write(w, c->checked);
	iarray_write(w, c->button_mode);
}

static void load_parts_checkbox(struct iarray_reader *r, struct parts *parts)
{
	struct parts_checkbox *c = parts_get_checkbox(parts);
	load_parts_button_style(r, &c->style);
	c->checked = iarray_read(r);
	c->button_mode = iarray_read(r);
	parts_checkbox_rebuild(parts);
}

static void save_parts_scrollbar(struct iarray_writer *w, struct parts_scrollbar *s)
{
	iarray_write(w, s->length);
	iarray_write(w, s->thickness);
	iarray_write(w, s->leading);
	iarray_write(w, s->trailing);
	iarray_write(w, s->total_size);
	iarray_write(w, s->view_size);
	iarray_write(w, s->pos);
	iarray_write_float(w, s->rate);
	iarray_write(w, s->move_size);
	iarray_write_string(w, s->cg_name);
}

static void load_parts_scrollbar(struct iarray_reader *r, struct parts *parts, bool horizontal)
{
	struct parts_scrollbar *s = parts_get_scrollbar(parts, horizontal);
	s->length = iarray_read(r);
	s->thickness = iarray_read(r);
	s->leading = iarray_read(r);
	s->trailing = iarray_read(r);
	s->total_size = iarray_read(r);
	s->view_size = iarray_read(r);
	s->pos = iarray_read(r);
	s->rate = iarray_read_float(r);
	s->move_size = iarray_read(r);
	free_string(s->cg_name);
	s->cg_name = iarray_read_string(r);
	parts_scrollbar_rebuild(parts);
}

static void save_parts_radiobox(struct iarray_writer *w, struct parts_radiobox *box)
{
	iarray_write(w, box->count);
	for (int i = 0; i < box->count; i++)
		iarray_write(w, box->members[i]);
}

static void load_parts_radiobox(struct iarray_reader *r, struct parts *parts)
{
	struct parts_radiobox *box = parts_get_radiobox(parts);
	free(box->members);
	box->count = iarray_read(r);
	box->members = box->count > 0 ? xcalloc(box->count, sizeof(*box->members)) : NULL;
	for (int i = 0; i < box->count; i++)
		box->members[i] = iarray_read(r);
}

static void save_parts_widget(struct iarray_writer *w, struct parts *parts)
{
	iarray_write(w, parts->type);
	switch (parts->type) {
	case PARTS_TYPE_SPRITE:
		break;
	case PARTS_TYPE_BUTTON:
		save_parts_button(w, parts->widget.button);
		break;
	case PARTS_TYPE_CHECKBOX:
		save_parts_checkbox(w, parts->widget.checkbox);
		break;
	case PARTS_TYPE_VSCROLLBAR:
	case PARTS_TYPE_HSCROLLBAR:
		save_parts_scrollbar(w, parts->widget.scrollbar);
		break;
	case PARTS_TYPE_LAYOUTBOX:
		save_parts_layoutbox(w, parts->widget.layoutbox);
		break;
	case PARTS_TYPE_RADIOBOX:
		save_parts_radiobox(w, parts->widget.radiobox);
		break;
	}
}

static void load_parts_widget(struct iarray_reader *r, struct parts *parts)
{
	int type = iarray_read(r);
	switch (type) {
	case PARTS_TYPE_SPRITE:
		break;
	case PARTS_TYPE_BUTTON:
		load_parts_button(r, parts);
		break;
	case PARTS_TYPE_CHECKBOX:
		load_parts_checkbox(r, parts);
		break;
	case PARTS_TYPE_VSCROLLBAR:
	case PARTS_TYPE_HSCROLLBAR:
		load_parts_scrollbar(r, parts, type == PARTS_TYPE_HSCROLLBAR);
		break;
	case PARTS_TYPE_LAYOUTBOX:
		load_parts_layoutbox(r, parts_get_layoutbox(parts));
		break;
	case PARTS_TYPE_RADIOBOX:
		load_parts_radiobox(r, parts);
		break;
	default:
		VM_ERROR("invalid saved widget type %d", type);
	}
}

static void save_message_window(struct iarray_writer *w, struct pe_msgwin *mw)
{
	iarray_write(w, mw != NULL);
	if (!mw) return;
	const int values[] = {mw->text_no, mw->area_x, mw->area_y, mw->area_w, mw->area_h,
		mw->font_face, mw->font_size, mw->fr, mw->fg, mw->fb, mw->er, mw->eg, mw->eb,
		mw->char_space, mw->line_space, mw->speed, mw->wrapping, mw->fixed};
	for (unsigned i = 0; i < sizeof(values) / sizeof(*values); i++) iarray_write(w, values[i]);
	iarray_write_float(w, mw->bold_weight); iarray_write_float(w, mw->edge_weight);
	iarray_write_float(w, mw->mul_color_rate); iarray_write_float(w, mw->alpha_rate);
	iarray_write_string(w, mw->text); iarray_write_string(w, mw->cg_name);
}

static struct pe_msgwin *load_message_window(struct iarray_reader *r, int parts_no)
{
	if (!iarray_read(r)) return NULL;
	struct pe_msgwin *mw = xcalloc(1, sizeof(*mw)); mw->parts_no = parts_no;
	mw->text_origin_mode = PARTS_ALIGN_TOP_LEFT; mw->key_wait_no = -1;
	mw->flat_name = string_ref(&EMPTY_STRING);
	mw->key_wait_cg_name = string_ref(&EMPTY_STRING);
	mw->key_wait_flat_name = string_ref(&EMPTY_STRING);
	int *values[] = {&mw->text_no, &mw->area_x, &mw->area_y, &mw->area_w, &mw->area_h,
		&mw->font_face, &mw->font_size, &mw->fr, &mw->fg, &mw->fb, &mw->er, &mw->eg, &mw->eb,
		&mw->char_space, &mw->line_space, &mw->speed};
	for (unsigned i = 0; i < sizeof(values) / sizeof(*values); i++) *values[i] = iarray_read(r);
	mw->wrapping = iarray_read(r); mw->fixed = iarray_read(r);
	mw->bold_weight = iarray_read_float(r); mw->edge_weight = iarray_read_float(r);
	mw->mul_color_rate = iarray_read_float(r); mw->alpha_rate = iarray_read_float(r);
	mw->text = iarray_read_string(r); mw->cg_name = iarray_read_string(r);
	if (mw->text_no == parts_no || mw->area_w < 0 || mw->area_h < 0 || mw->font_size <= 0)
		r->error = 1;
	return mw;
}

static void save_parts(struct iarray_writer *w, struct parts *parts)
{
	iarray_write(w, parts->no);
	iarray_write(w, parts->state);
	for (int i = 0; i < PARTS_NR_STATES; i++) {
		save_parts_sprite(w, &parts->sprites[i]);
	}

	save_parts_params(w, &parts->local);
	save_parts_params(w, &parts->global);
	iarray_write(w, parts->parent ? parts->parent->no : -1);
	iarray_write(w, parts->delegate_index);
	iarray_write(w, parts->sprite_deform);
	iarray_write(w, parts->clickable);
	iarray_write(w, parts->on_cursor_sound);
	iarray_write(w, parts->on_click_sound);
	iarray_write(w, parts->origin_mode);
	// XXX: no need to save pending parent since we called UpdateComponent first
	iarray_write(w, parts->linked_to);
	iarray_write(w, parts->linked_from);
	iarray_write(w, parts->draw_filter);
	iarray_write(w, parts->message_window);
	iarray_write(w, parts->controller_no);
	iarray_write(w, parts->pass_cursor);
	iarray_write(w, parts->lock_input_state);
	iarray_write(w, parts->margin_top);
	iarray_write(w, parts->margin_bottom);
	iarray_write(w, parts->margin_left);
	iarray_write(w, parts->margin_right);
	iarray_write(w, parts->draggable);
	for (int i = 0; i < PARTS_NR_STATES; i++)
		iarray_write_string_or_null(w, parts->sound_names[i]);

	unsigned motion_count_pos = iarray_writer_pos(w);
	iarray_write(w, 0); // size of motion list

	unsigned motion_count = 0;
	struct parts_motion *motion;
	TAILQ_FOREACH(motion, &parts->motion, entry) {
		save_parts_motion(w, motion);
		motion_count++;
	}

	iarray_write_at(w, motion_count_pos, motion_count);
	iarray_write(w, parts->checkbox_show_link);
	save_parts_widget(w, parts);
	iarray_write(w, parts->clip_enabled);
	iarray_write_rectangle(w, &parts->clip_area);
	iarray_write(w, parts->raw_component_type);
	iarray_write(w, parts->event_delegate_index);
	iarray_write(w, parts->unique_id);
	iarray_write(w, parts->disable_input_process);
	iarray_write(w, parts->want_save_back_scene);
	iarray_write(w, parts->local.reverse_tb);
	iarray_write(w, parts->local.reverse_lr);
	iarray_write(w, parts->wheelable);
	save_message_window(w, parts->msgwin);
	iarray_write(w, parts->swipe_type);
	if (parts->msgwin) {
		struct pe_msgwin *mw = parts->msgwin;
		const int extra[] = {mw->text_origin_mode, mw->key_wait_no, mw->key_wait_x,
			mw->key_wait_y, mw->key_wait_z, mw->key_wait_start, mw->key_wait_count,
			mw->key_wait_time, mw->flat_wait_frame, mw->key_wait_show};
		for (unsigned i = 0; i < sizeof(extra)/sizeof(*extra); i++) iarray_write(w, extra[i]);
		iarray_write_string(w, mw->flat_name);
		iarray_write_string(w, mw->key_wait_cg_name);
		iarray_write_string(w, mw->key_wait_flat_name);
	}
	iarray_write_string_or_null(w, parts->user_component_name);
	iarray_write(w, parts->nr_uc_data);
	for (int i = 0; i < parts->nr_uc_data; i++) {
		iarray_write_string(w, parts->uc_keys[i]);
		iarray_write_string(w, parts->uc_vals[i]);
	}
}

static struct parts *load_parts(struct iarray_reader *r, int version)
{
	int no = iarray_read(r);
	struct parts *parts = parts_get(no);
	parts->state = iarray_read(r);
	if (r->error || !parts_state_valid(parts->state)) {
		r->error = 1;
		return parts;
	}
	for (int i = 0; i < PARTS_NR_STATES; i++) {
		load_parts_sprite(r, parts, &parts->sprites[i], version);
	}

	load_parts_params(r, &parts->local, version);
	load_parts_params(r, &parts->global, version);
	parts->pending_parent = iarray_read(r);
	parts->delegate_index = iarray_read(r);
	parts->sprite_deform = iarray_read(r);
	parts->clickable = iarray_read(r);
	parts->on_cursor_sound = iarray_read(r);
	parts->on_click_sound = iarray_read(r);
	parts->origin_mode = iarray_read(r);
	parts->linked_to = iarray_read(r);
	parts->linked_from = iarray_read(r);
	parts->draw_filter = iarray_read(r);
	if (version > 0)
		parts->message_window = iarray_read(r);
	if (version > 2 && version < 7)
		parts->local.alpha_clipper_parts_no = iarray_read(r);
	if (version > 3 || (version == 3 && parts_multi_controller)) {
		parts->controller_no = iarray_read(r);
		parts->pass_cursor = iarray_read(r);
		parts->lock_input_state = iarray_read(r);
		parts->margin_top = iarray_read(r);
		parts->margin_bottom = iarray_read(r);
		parts->margin_left = iarray_read(r);
		parts->margin_right = iarray_read(r);
		parts->draggable = iarray_read(r);
	}
	if (version >= 9) {
		for (int i = 0; i < PARTS_NR_STATES; i++)
			parts->sound_names[i] = iarray_read_string_or_null(r);
	}

	int motion_count = iarray_read(r);
	for (int i = 0; i < motion_count; i++) {
		struct parts_motion *motion = load_parts_motion(r);
		parts_add_motion(parts, motion);
	}

	if (version >= 8) {
		parts->checkbox_show_link = iarray_read(r);
		load_parts_widget(r, parts);
	}
	if (version >= 11) {
		parts->clip_enabled = iarray_read(r);
		iarray_read_rectangle(r, &parts->clip_area);
		parts->raw_component_type = iarray_read(r);
	}
	if (version >= 12) {
		parts->event_delegate_index = iarray_read(r);
		parts->unique_id = iarray_read(r);
		parts->disable_input_process = iarray_read(r);
	}
	if (version >= 13)
		parts->want_save_back_scene = iarray_read(r);
	parts->local.reverse_tb = version >= 15 && iarray_read(r);
	parts->global.reverse_tb = false; // recomputed from the restored hierarchy
	parts->local.reverse_lr = version >= 18 && iarray_read(r);
	parts->global.reverse_lr = false;
	parts->wheelable = version >= 19 && iarray_read(r);
	if (version >= 22) parts->msgwin = load_message_window(r, no);
	parts->swipe_type = version >= 24 ? iarray_read(r) : 0;
	if (parts->swipe_type < 0 || parts->swipe_type > 4) r->error = 1;
	if (parts->msgwin && version >= 25) {
		struct pe_msgwin *mw = parts->msgwin;
		int *extra[] = {&mw->text_origin_mode, &mw->key_wait_no, &mw->key_wait_x,
			&mw->key_wait_y, &mw->key_wait_z, &mw->key_wait_start, &mw->key_wait_count,
			&mw->key_wait_time, &mw->flat_wait_frame};
		for (unsigned i = 0; i < sizeof(extra)/sizeof(*extra); i++) *extra[i] = iarray_read(r);
		mw->key_wait_show = iarray_read(r);
		free_string(mw->flat_name); mw->flat_name = iarray_read_string(r);
		free_string(mw->key_wait_cg_name); mw->key_wait_cg_name = iarray_read_string(r);
		free_string(mw->key_wait_flat_name); mw->key_wait_flat_name = iarray_read_string(r);
		if (!parts_align_valid(mw->text_origin_mode) || mw->key_wait_no < -1 ||
			mw->key_wait_no == no || (mw->key_wait_no > 0 && mw->key_wait_no == mw->text_no) ||
			mw->key_wait_start < 0 || mw->key_wait_count < 0 || mw->key_wait_count > 10000 ||
			mw->key_wait_time < 0 || mw->flat_wait_frame < 0) r->error = 1;
	}

	if (version >= 26) {
		struct string *name = iarray_read_string_or_null(r);
		PE_SetUserComponentName(no, name);
		if (name) free_string(name);
		int count = iarray_read(r);
		if (count < 0 || (unsigned)count > (r->size - r->pos) / 2) r->error = 1;
		for (int i = 0; !r->error && i < count; i++) {
			struct string *key = iarray_read_string(r), *value = iarray_read_string(r);
			if (!r->error) PE_SetUserComponentData(no, key, value);
			free_string(key); free_string(value);
		}
	}
	parts_list_resort(parts);
	parts_component_dirty(parts);
	parts_recalculate_hitbox(parts);
	return parts;
}

static void save_numeral_fonts(struct iarray_writer *w)
{
	iarray_write(w, parts_nr_numeral_fonts);
	for (int i = 0; i < parts_nr_numeral_fonts; i++) {
		struct parts_numeral_font *font = &parts_numeral_fonts[i];
		iarray_write(w, font->type);
		iarray_write(w, font->cg_no);
		for (int i = 0; i < 12; i++) {
			iarray_write(w, font->width[i]);
		}
	}
}

static bool load_numeral_fonts(struct iarray_reader *r)
{
	parts_nr_numeral_fonts = iarray_read(r);
	if (r->error || parts_nr_numeral_fonts < 0 ||
		(unsigned)parts_nr_numeral_fonts > (r->size - r->pos) / 14) {
		parts_nr_numeral_fonts = 0;
		return false;
	}
	parts_numeral_fonts = xcalloc(parts_nr_numeral_fonts, sizeof(struct parts_numeral_font));
	for (int i = 0; i < parts_nr_numeral_fonts; i++) {
		struct parts_numeral_font *font = &parts_numeral_fonts[i];
		font->type = iarray_read(r);
		font->cg_no = iarray_read(r);
		for (int i = 0; i < 12; i++) {
			font->width[i] = iarray_read(r);
		}
		parts_numeral_font_init(font);
	}
	return !r->error;
}

static void back_scene_require_part(struct hash_table *required, struct parts *parts)
{
	if (!parts)
		return;
	struct ht_slot *slot = ht_put_int(required, parts->no, NULL);
	if (slot->value)
		return;
	slot->value = parts;
	back_scene_require_part(required, parts->parent);
	if (parts->msgwin)
		back_scene_require_part(required, parts_try_get(parts->msgwin->text_no));
	const int links[] = {parts->global.alpha_clipper_parts_no, parts->checkbox_show_link,
		parts->linked_to, parts->leading_caption};
	for (unsigned i = 0; i < sizeof(links) / sizeof(*links); i++) {
		if (links[i] > 0)
			back_scene_require_part(required, parts_try_get(links[i]));
	}
}

static bool parts_engine_save(struct page **buffer, bool save_hidden, bool back_only)
{
	// get parts into clean state first
	PE_UpdateComponent(0);

	struct iarray_writer w;
	iarray_init_writer(&w, back_only ? "XBP" : "XPE");
	iarray_write(&w, CURRENT_SAVE_VERSION);
	if (CURRENT_SAVE_VERSION > 1)
		save_numeral_fonts(&w);

	iarray_write(&w, ctrl_stack.active);
	iarray_write(&w, ctrl_stack.nr_controllers);
	for (int i = 0; i < ctrl_stack.nr_controllers; i++)
		iarray_write(&w, ctrl_stack.order[i]);

	unsigned count_pos = iarray_writer_pos(&w);
	iarray_write(&w, 0); // size of parts list

	unsigned count = 0;
	struct parts *parts;
	struct hash_table *required = back_only ? ht_create(1024) : NULL;
	if (back_only) {
		PARTS_LIST_FOREACH(parts) {
			if (parts->want_save_back_scene)
				back_scene_require_part(required, parts);
		}
	}
	PARTS_LIST_FOREACH(parts) {
		if (!save_hidden && !parts->global.show)
			continue;
		if (back_only ? !ht_get_int(required, parts->no, NULL) : !parts->want_save)
			continue;
		save_parts(&w, parts);
		if (back_only)
			save_back_scene_runtime(&w, parts);
		count++;
	}
	if (required)
		ht_free_int(required);

	iarray_write_at(&w, count_pos, count);
	if (!back_only) parts_activity_save(&w);

	if (*buffer) {
		delete_page_vars(*buffer);
		free_page(*buffer);
	}
	*buffer = iarray_to_page(&w);;
	iarray_free_writer(&w);
	return true;

}

bool PE_SaveWithoutHideParts(struct page **buffer)
{
	return parts_engine_save(buffer, false, false);
}

bool PE_Save(struct page **buffer)
{
	return parts_engine_save(buffer, true, false);
}

static bool parts_engine_load(struct iarray_reader *reader, int version, bool back_only)
{
	struct iarray_reader r = *reader;
	parts_release_all();

	if (version > 1 && !load_numeral_fonts(&r))
		return false;

	if (version > 3 || (version == 3 && parts_multi_controller)) {
		int active = iarray_read(&r);
		int count = iarray_read(&r);
		if (count < 1 || count > PARTS_CONTROLLER_STACK_MAX)
			return false;
		int order[PARTS_CONTROLLER_STACK_MAX];
		if (version >= 10) {
			for (int i = 0; i < count; i++)
				order[i] = iarray_read(&r);
		}
		if (!parts_set_controller_order(active, version >= 10 ? order : NULL, count))
			return false;
	}

	int nr_parts = iarray_read(&r);
	if (r.error || nr_parts < 0 || (unsigned)nr_parts > r.size - r.pos) {
		WARNING("invalid parts count");
		return false;
	}

	for (int i = 0; i < nr_parts; i++) {
		struct parts *parts = load_parts(&r, version);
		if (r.error || (back_only && !load_back_scene_runtime(&r, parts)))
			return false;
	}

	if (!back_only && version >= 26 && !parts_activity_load(&r)) return false;
	parts_engine_clean();
	*reader = r;
	return !r.error;
}

bool PE_Load(struct page **buffer)
{
	if (!(*buffer)) {
		WARNING("savedata array is empty");
		return false;
	}
	struct iarray_reader r;
	if (!iarray_init_reader(&r, *buffer, "XPE")) {
		WARNING("unrecognized savedata magic");
		return false;
	}
	int version = iarray_read(&r);
	if (version < 0 || version > CURRENT_SAVE_VERSION) {
		WARNING("unrecognized savedata version");
		return false;
	}
	return parts_engine_load(&r, version, false);
}

static bool back_scene_array(struct page *page)
{
	return page && page->type == ARRAY_PAGE && page->a_type == AIN_ARRAY_INT &&
		page->array.rank == 1 && page->array.elem_slots <= 1;
}

static uint32_t back_scene_crc(struct page *page)
{
	uLong crc = crc32(0, Z_NULL, 0);
	for (int i = 0; i < page->nr_vars; i++) {
		if (i == 8)
			continue;
		uint8_t word[4];
		LittleEndian_putDW(word, 0, page->values[i].i);
		crc = crc32(crc, word, sizeof(word));
	}
	return crc;
}

bool PE_SaveBackScene(struct page **buffer)
{
	if (!buffer || (*buffer && !back_scene_array(*buffer)))
		return false;
	struct page *payload = NULL;
	if (!parts_engine_save(&payload, true, true))
		return false;
	struct iarray_writer w;
	iarray_init_writer(&w, "XBS");
	iarray_write(&w, 1);
	Point origin = parts_get_global_pos();
	iarray_write_point(&w, &origin);
	iarray_write(&w, payload->nr_vars);
	iarray_write(&w, 0); // integrity check, not a substitute for the component codec
	for (int i = 0; i < payload->nr_vars; i++)
		iarray_write(&w, payload->values[i].i);
	free_page(payload);
	struct page *saved = iarray_to_page(&w);
	iarray_free_writer(&w);
	saved->values[8].i = back_scene_crc(saved);
	if (*buffer) {
		delete_page_vars(*buffer);
		free_page(*buffer);
	}
	*buffer = saved;
	return true;
}

bool PE_LoadBackScene(struct page **buffer)
{
	if (!buffer || !back_scene_array(*buffer) || (*buffer)->nr_vars < 14)
		return false;
	struct page *saved = *buffer;
	struct iarray_reader r;
	if (!iarray_init_reader(&r, saved, "XBS") || iarray_read(&r) != 1)
		return false;
	Point origin;
	iarray_read_point(&r, &origin);
	int words = iarray_read(&r);
	uint32_t crc = iarray_read(&r);
	if (r.error || words < 5 || (unsigned)words != r.size - r.pos ||
		crc != back_scene_crc(saved))
		return false;
	/* Give the existing codec a bounded view of the verified payload. */
	struct page *payload = alloc_page(ARRAY_PAGE, AIN_ARRAY_INT, words);
	payload->array.rank = 1;
	memcpy(payload->values, saved->values + r.pos, words * sizeof(*payload->values));
	bool valid = iarray_init_reader(&r, payload, "XBP");
	int version = iarray_read(&r);
	if (!valid || r.error || version < 13 || version > CURRENT_SAVE_VERSION) {
		free_page(payload);
		return false;
	}
	struct parts_context *context = parts_context_create(origin);
	parts_context_enter(context);
	bool loaded = parts_engine_load(&r, version, true) && !r.error && r.pos == r.size;
	if (loaded) {
		PE_UpdateComponent(0);
		parts_render_update();
	}
	parts_context_leave(context);
	free_page(payload);
	if (!loaded) {
		parts_context_free(context);
		return false;
	}
	parts_context_publish_back_scene(context);
	return true;
}
