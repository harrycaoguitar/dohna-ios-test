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
#include <limits.h>
#include "system4.h"
#include "system4/cg.h"
#include "system4/string.h"

#include "xsystem4.h"
#include "asset_manager.h"
#include "parts.h"
#include "parts_internal.h"

static struct parts_construction_process *get_cproc(int parts_no, int state)
{
	return parts_get_construction_process(parts_get(parts_no), state);
}

void parts_cp_op_free(struct parts_cp_op *op)
{
	switch (op->type) {
	case PARTS_CP_CREATE:
	case PARTS_CP_CREATE_PIXEL_ONLY:
	case PARTS_CP_FILL:
	case PARTS_CP_FILL_ALPHA_COLOR:
	case PARTS_CP_FILL_AMAP:
	case PARTS_CP_FILL_WITH_ALPHA:
	case PARTS_CP_DRAW_RECT:
	case PARTS_CP_GRAY_FILTER:
	case PARTS_CP_BLUR_FILTER:
	case PARTS_CP_MUL_AMAP_GRADATION:
	case PARTS_CP_RGB_GRADATION:
	case PARTS_CP_CIRCLE_AMAP:
	case PARTS_CP_CIRCLE_ALPHA_BLEND:
	case PARTS_CP_CIRCLE_IN_RECT:
		break;
	case PARTS_CP_POLYGON_ALPHA_BLEND:
		free(op->polygon.points);
		break;
	case PARTS_CP_CG:
		free_string(op->cg.name);
		break;
	case PARTS_CP_DRAW_CUT_CG:
	case PARTS_CP_COPY_CUT_CG:
		free_string(op->cut_cg.cg_name);
		break;
	case PARTS_CP_DRAW_TEXT:
	case PARTS_CP_COPY_TEXT:
	case PARTS_CP_ONLY_ALPHA_TEXT:
	case PARTS_CP_ALPHA_BLEND_TEXT:
		free_string(op->text.text);
		break;
	}
	free(op);
}

void parts_add_cp_op(struct parts_construction_process *cproc, struct parts_cp_op *op)
{
	TAILQ_INSERT_TAIL(&cproc->ops, op, entry);
}

bool PE_ClearPartsConstructionProcess(int parts_no, int state);

bool PE_AddCreateToPartsConstructionProcess(int parts_no, int w, int h, int state)
{
	if (!parts_state_valid(--state))
		return false;

	struct parts_construction_process *cproc = get_cproc(parts_no, state);
	struct parts_cp_op *op = xcalloc(1, sizeof(struct parts_cp_op));
	op->type = PARTS_CP_CREATE;
	op->create.w = w;
	op->create.h = h;
	parts_add_cp_op(cproc, op);
	return true;
}

bool PE_AddCreatePixelOnlyToPartsConstructionProcess(int parts_no, int w, int h, int state)
{
	if (!parts_state_valid(--state))
		return false;

	struct parts_construction_process *cproc = get_cproc(parts_no, state);
	struct parts_cp_op *op = xcalloc(1, sizeof(struct parts_cp_op));
	op->type = PARTS_CP_CREATE_PIXEL_ONLY;
	op->create.w = w;
	op->create.h = h;
	parts_add_cp_op(cproc, op);
	return true;
}

bool PE_AddCreateCGToProcess(int parts_no, struct string *cg_name, int state)
{
	if (!parts_state_valid(--state))
		return false;

	if (!asset_exists_by_name(ASSET_CG, cg_name->text, NULL)) {
		WARNING("Invalid CG name: %s", display_sjis0(cg_name->text));
		return false;
	}

	struct parts_construction_process *cproc = get_cproc(parts_no, state);
	struct parts_cp_op *op = xcalloc(1, sizeof(struct parts_cp_op));
	op->type = PARTS_CP_CG;
	op->cg.name = string_ref(cg_name);
	parts_add_cp_op(cproc, op);
	return true;
}

bool PE_AddFillToPartsConstructionProcess(int parts_no, int x, int y, int w, int h, int r, int g, int b, int state)
{
	if (!parts_state_valid(--state))
		return false;

	struct parts_construction_process *cproc = get_cproc(parts_no, state);
	struct parts_cp_op *op = xcalloc(1, sizeof(struct parts_cp_op));
	op->type = PARTS_CP_FILL;
	op->fill = (struct parts_cp_fill) {
		.x = x, .y = y, .w = w, .h = h,
		.r = r, .g = g, .b = b, .a = 255
	};

	parts_add_cp_op(cproc, op);
	return true;
}

bool PE_AddFillAlphaColorToPartsConstructionProcess(int parts_no, int x, int y, int w, int h, int r, int g, int b, int a, int state)
{
	if (!parts_state_valid(--state))
		return false;

	struct parts_construction_process *cproc = get_cproc(parts_no, state);
	struct parts_cp_op *op = xcalloc(1, sizeof(struct parts_cp_op));
	op->type = PARTS_CP_FILL_ALPHA_COLOR;
	op->fill = (struct parts_cp_fill) {
		.x = x, .y = y, .w = w, .h = h,
		.r = r, .g = g, .b = b, .a = a
	};

	parts_add_cp_op(cproc, op);
	return true;
}

bool PE_AddFillAMapToPartsConstructionProcess(int parts_no, int x, int y, int w, int h, int a, int state)
{
	if (!parts_state_valid(--state))
		return false;

	struct parts_construction_process *cproc = get_cproc(parts_no, state);
	struct parts_cp_op *op = xcalloc(1, sizeof(struct parts_cp_op));
	op->type = PARTS_CP_FILL_AMAP;
	op->fill = (struct parts_cp_fill) {
		.x = x, .y = y, .w = w, .h = h,
		.r = 0, .g = 0, .b = 0, .a = a
	};

	parts_add_cp_op(cproc, op);
	return true;
}

bool PE_AddFillWithAlphaToPartsConstructionProcess(int parts_no, int x, int y, int w, int h,
		int r, int g, int b, int a, int state)
{
	if (!parts_state_valid(--state))
		return false;

	struct parts_construction_process *cproc = get_cproc(parts_no, state);
	struct parts_cp_op *op = xcalloc(1, sizeof(struct parts_cp_op));
	op->type = PARTS_CP_FILL_WITH_ALPHA;
	op->fill = (struct parts_cp_fill) {
		.x = x, .y = y, .w = w, .h = h,
		.r = r, .g = g, .b = b, .a = a
	};

	parts_add_cp_op(cproc, op);
	return true;
}

static bool add_rgb_gradation(int parts_no, int x, int y, int w, int h,
		int top_r, int top_g, int top_b, int bot_r, int bot_g, int bot_b, bool full_size, int state)
{
	if (!parts_state_valid(state - 1))
		return false;
	struct parts_cp_op *op = xcalloc(1, sizeof(*op));
	op->type = PARTS_CP_RGB_GRADATION;
	op->rgb_gradation = (struct parts_cp_rgb_gradation){
		.x = x, .y = y, .w = w, .h = h,
		.top_r = top_r, .top_g = top_g, .top_b = top_b,
		.bottom_r = bot_r, .bottom_g = bot_g, .bottom_b = bot_b, .full_size = full_size
	};
	parts_add_cp_op(get_cproc(parts_no, state - 1), op);
	return true;
}

bool PE_AddFillGradationHorizonToPartsConstructionProcess(int parts_no, int x, int y, int w, int h,
		int top_r, int top_g, int top_b, int bot_r, int bot_g, int bot_b, int state)
{
	return add_rgb_gradation(parts_no, x, y, w, h, top_r, top_g, top_b, bot_r, bot_g, bot_b, false, state);
}

bool PE_AddDrawRectToPartsConstructionProcess(int parts_no, int x, int y, int w, int h,
		int r, int g, int b, int state)
{
	if (!parts_state_valid(--state))
		return false;

	struct parts_construction_process *cproc = get_cproc(parts_no, state);
	struct parts_cp_op *op = xcalloc(1, sizeof(struct parts_cp_op));
	op->type = PARTS_CP_DRAW_RECT;
	op->fill = (struct parts_cp_fill) {
		.x = x, .y = y, .w = w, .h = h,
		.r = r, .g = g, .b = b, .a = 255
	};

	parts_add_cp_op(cproc, op);
	return true;
}

bool PE_AddDrawCutCGToPartsConstructionProcess(int parts_no, struct string *cg_name,
		int dx, int dy, int dw, int dh, int sx, int sy, int sw, int sh, int interp_type, int state)
{
	if (!parts_state_valid(--state))
		return false;

	if (!asset_exists_by_name(ASSET_CG, cg_name->text, NULL)) {
		WARNING("Invalid CG name: %s", display_sjis0(cg_name->text));
		return false;
	}

	struct parts_construction_process *cproc = get_cproc(parts_no, state);
	struct parts_cp_op *op = xcalloc(1, sizeof(struct parts_cp_op));
	op->type = PARTS_CP_DRAW_CUT_CG;
	op->cut_cg = (struct parts_cp_cut_cg) {
		.cg_name = string_ref(cg_name),
		.dx = dx, .dy = dy, .dw = dw, .dh = dh,
		.sx = sx, .sy = sy, .sw = sw, .sh = sh,
		.interp_type = interp_type
	};

	parts_add_cp_op(cproc, op);
	return true;
}

bool PE_AddCopyCutCGToPartsConstructionProcess(int parts_no, struct string *cg_name,
		int dx, int dy, int dw, int dh, int sx, int sy, int sw, int sh, int interp_type, int state)
{
	if (!parts_state_valid(--state))
		return false;

	if (!asset_exists_by_name(ASSET_CG, cg_name->text, NULL)) {
		WARNING("Invalid CG name: %s", display_sjis0(cg_name->text));
		return false;
	}

	struct parts_construction_process *cproc = get_cproc(parts_no, state);
	struct parts_cp_op *op = xcalloc(1, sizeof(struct parts_cp_op));
	op->type = PARTS_CP_COPY_CUT_CG;
	op->cut_cg = (struct parts_cp_cut_cg) {
		.cg_name = string_ref(cg_name),
		.dx = dx, .dy = dy, .dw = dw, .dh = dh,
		.sx = sx, .sy = sy, .sw = sw, .sh = sh,
		.interp_type = interp_type
	};

	parts_add_cp_op(cproc, op);
	return true;
}

bool PE_AddGrayFilterToPartsConstructionProcess(int parts_no, int x, int y, int w, int h,
		bool full_size, int state)
{
	if (!parts_state_valid(--state))
		return false;

	struct parts_construction_process *cproc = get_cproc(parts_no, state);
	struct parts_cp_op *op = xcalloc(1, sizeof(struct parts_cp_op));
	op->type = PARTS_CP_GRAY_FILTER;
	op->filter = (struct parts_cp_filter) {
		.x = x, .y = y, .w = w, .h = h,
		.full_size = full_size
	};

	parts_add_cp_op(cproc, op);
	return true;
}

bool PE_AddAddFilterToPartsConstructionProcess(int parts_no, int x, int y, int w, int h,
		int r, int g, int b, bool full_size, int state);
bool PE_AddMulFilterToPartsConstructionProcess(int parts_no, int x, int y, int w, int h,
		int r, int g, int b, bool full_size, int state);
bool PE_AddDrawLineToPartsConstructionProcess(int parts_no, int x1, int y1, int x2, int y2,
		int r, int g, int b, int a, int state);

static bool add_text_to_cproc(int parts_no, int x, int y, struct string *text,
		int type, int size, int r, int g, int b, float bold_weight,
		int edge_r, int edge_g, int edge_b, float edge_weight,
		int char_space, int line_space, int state, enum parts_cp_op_type op_type)
{
	if (!parts_state_valid(--state))
		return false;

	struct parts_cp_op *op = xcalloc(1, sizeof(struct parts_cp_op));
	op->type = op_type;
	op->text = (struct parts_cp_text) {
		.text = string_dup(text),
		.x = x,
		.y = y,
		.line_space = line_space,
		.style = {
			.face = type,
			.size = size,
			.bold_width = bold_weight,
			.weight = 0,
			.edge_left = edge_weight,
			.edge_up = edge_weight,
			.edge_right = edge_weight,
			.edge_down = edge_weight,
			.color = { r, g, b, 255 },
			.edge_color = { edge_r, edge_g, edge_b, 255 },
			.scale_x = 1.0f,
			.space_scale_x = 1.0f,
			.font_spacing = char_space
		}
	};

	parts_add_cp_op(get_cproc(parts_no, state), op);
	return true;

}


bool PE_AddDrawTextToPartsConstructionProcess(int parts_no, int x, int y, struct string *text,
		int type, int size, int r, int g, int b, float bold_weight,
		int edge_r, int edge_g, int edge_b, float edge_weight,
		int char_space, int line_space, int state)
{
	return add_text_to_cproc(parts_no, x, y, text, type, size, r, g, b, bold_weight,
			edge_r, edge_g, edge_b, edge_weight, char_space, line_space, state,
			PARTS_CP_DRAW_TEXT);
}

bool PE_AddCopyTextToPartsConstructionProcess(int parts_no, int x, int y, struct string *text,
		int type, int size, int r, int g, int b, float bold_weight,
		int edge_r, int edge_g, int edge_b, float edge_weight,
		int char_space, int line_space, int state)
{
	return add_text_to_cproc(parts_no, x, y, text, type, size, r, g, b, bold_weight,
			edge_r, edge_g, edge_b, edge_weight, char_space, line_space, state,
			PARTS_CP_COPY_TEXT);
}

void PE_add_construct_process(int parts_no, int state, const struct parts_cp_command *cmd)
{
	switch (cmd->type) {
	case PARTS_CP_CMD_CREATE:
		PE_AddCreateToPartsConstructionProcess(parts_no, cmd->dw, cmd->dh, state);
		break;
	case PARTS_CP_CMD_CREATE_PIXEL_ONLY:
		PE_AddCreatePixelOnlyToPartsConstructionProcess(parts_no, cmd->dw, cmd->dh, state);
		break;
	case PARTS_CP_CMD_CREATE_CG:
		PE_AddCreateCGToProcess(parts_no, cmd->cg_name, state);
		break;
	case PARTS_CP_CMD_FILL:
		PE_AddFillToPartsConstructionProcess(parts_no,
				cmd->full_size ? 0 : cmd->dx, cmd->full_size ? 0 : cmd->dy,
				cmd->full_size ? -1 : cmd->dw, cmd->full_size ? -1 : cmd->dh,
				cmd->r, cmd->g, cmd->b, state);
		break;
	case PARTS_CP_CMD_FILL_ALPHA_COLOR:
		PE_AddFillAlphaColorToPartsConstructionProcess(parts_no,
				cmd->full_size ? 0 : cmd->dx, cmd->full_size ? 0 : cmd->dy,
				cmd->full_size ? -1 : cmd->dw, cmd->full_size ? -1 : cmd->dh,
				cmd->r, cmd->g, cmd->b, cmd->a, state);
		break;
	case PARTS_CP_CMD_FILL_AMAP:
		PE_AddFillAMapToPartsConstructionProcess(parts_no,
				cmd->full_size ? 0 : cmd->dx, cmd->full_size ? 0 : cmd->dy,
				cmd->full_size ? -1 : cmd->dw, cmd->full_size ? -1 : cmd->dh, cmd->a, state);
		break;
	case PARTS_CP_CMD_FILL_WITH_ALPHA:
	case PARTS_CP_CMD_FILL_RECT_WITH_ALPHA:
		if (cmd->type == PARTS_CP_CMD_FILL_RECT_WITH_ALPHA && (cmd->round_corner || cmd->angle)) {
			WARNING("FillRectWithAlpha: unsupported RoundCorner/Angle (%d/%d)", cmd->round_corner, cmd->angle);
			break;
		}
		PE_AddFillWithAlphaToPartsConstructionProcess(parts_no,
				cmd->full_size ? 0 : cmd->dx, cmd->full_size ? 0 : cmd->dy,
				cmd->full_size ? -1 : cmd->dw, cmd->full_size ? -1 : cmd->dh,
				cmd->r, cmd->g, cmd->b, cmd->a, state);
		break;
	case PARTS_CP_CMD_HBLUR_FILTER:
	case PARTS_CP_CMD_VBLUR_FILTER: {
		if (!parts_state_valid(state - 1))
			break;
		struct parts_cp_op *op = xcalloc(1, sizeof(*op));
		op->type = PARTS_CP_BLUR_FILTER;
		op->blur = (struct parts_cp_blur){
			.x = cmd->dx, .y = cmd->dy, .w = cmd->dw, .h = cmd->dh,
			.radius = cmd->blur, .horizontal = cmd->type == PARTS_CP_CMD_HBLUR_FILTER,
			.full_size = cmd->full_size
		};
		parts_add_cp_op(get_cproc(parts_no, state - 1), op);
		break;
	}
	case PARTS_CP_CMD_DRAW_TEXT:
		PE_AddDrawTextToPartsConstructionProcess(parts_no,
				cmd->dx, cmd->dy, cmd->text, cmd->font_type, cmd->font_size,
				cmd->font_r, cmd->font_g, cmd->font_b, cmd->bold_weight,
				cmd->edge_r, cmd->edge_g, cmd->edge_b, cmd->edge_weight,
				cmd->char_space, cmd->line_space, state);
		break;
	case PARTS_CP_CMD_COPY_TEXT:
		PE_AddCopyTextToPartsConstructionProcess(parts_no,
				cmd->dx, cmd->dy, cmd->text, cmd->font_type, cmd->font_size,
				cmd->font_r, cmd->font_g, cmd->font_b, cmd->bold_weight,
				cmd->edge_r, cmd->edge_g, cmd->edge_b, cmd->edge_weight,
				cmd->char_space, cmd->line_space, state);
		break;
	case PARTS_CP_CMD_ONLY_ALPHA_TEXT:
		add_text_to_cproc(parts_no,cmd->dx,cmd->dy,cmd->text,cmd->font_type,cmd->font_size,
			cmd->font_r,cmd->font_g,cmd->font_b,cmd->bold_weight,
			cmd->edge_r,cmd->edge_g,cmd->edge_b,cmd->edge_weight,
			cmd->char_space,cmd->line_space,state,PARTS_CP_ONLY_ALPHA_TEXT);
		break;
	case PARTS_CP_CMD_ALPHA_BLEND_TEXT:
		add_text_to_cproc(parts_no,cmd->dx,cmd->dy,cmd->text,cmd->font_type,cmd->font_size,
			cmd->font_r,cmd->font_g,cmd->font_b,cmd->bold_weight,
			cmd->edge_r,cmd->edge_g,cmd->edge_b,cmd->edge_weight,
			cmd->char_space,cmd->line_space,state,PARTS_CP_ALPHA_BLEND_TEXT);
		break;
	case PARTS_CP_CMD_FILL_GRADATION_HORIZON: {
		add_rgb_gradation(parts_no,
			cmd->dx, cmd->dy, cmd->dw, cmd->dh, cmd->r, cmd->g, cmd->b,
			cmd->r2, cmd->g2, cmd->b2, cmd->full_size, state);
		break;
	}
	case PARTS_CP_CMD_DRAW_CIRCLE_AMAP:
	case PARTS_CP_CMD_FILL_CIRCLE_AMAP: {
		if (!parts_state_valid(state - 1))
			break;
		struct parts_cp_op *op = xcalloc(1, sizeof(*op));
		op->type = PARTS_CP_CIRCLE_AMAP;
		/* The radius-based circle factories write the same value to X and Y. */
		op->circle = (struct parts_cp_circle){.x = cmd->dx, .y = cmd->dy,
			.radius = cmd->radius_x, .alpha = cmd->a, .line_width = cmd->line_width,
			.filled = cmd->type == PARTS_CP_CMD_FILL_CIRCLE_AMAP};
		parts_add_cp_op(get_cproc(parts_no, state - 1), op);
		break;
	}
	case PARTS_CP_CMD_FILL_POLYGON_ALPHA_BLEND: {
		if (!parts_state_valid(state-1)) break;
		struct parts_cp_op *op=xcalloc(1,sizeof(*op));
		op->type=PARTS_CP_POLYGON_ALPHA_BLEND;
		op->polygon.color=(SDL_Color){cmd->r,cmd->g,cmd->b,cmd->a};
		op->polygon.round_corner=cmd->round_corner;
		op->polygon.angle=cmd->angle;
		if (cmd->positions && cmd->nr_positions>=6 && !(cmd->nr_positions%2) &&
				cmd->nr_positions/2<=PARTS_MAX_POLYGON_POINTS) {
			op->polygon.count=cmd->nr_positions/2;
			op->polygon.points=xcalloc(op->polygon.count,sizeof(Point));
			for (unsigned i=0;i<op->polygon.count;i++)
				op->polygon.points[i]=(Point){cmd->positions[2*i],cmd->positions[2*i+1]};
		}
		parts_add_cp_op(get_cproc(parts_no,state-1),op);
		break;
	}
	case PARTS_CP_CMD_FILL_CIRCLE_ALPHA_BLEND: {
		if (!parts_state_valid(state-1)) break;
		struct parts_cp_op *op=xcalloc(1,sizeof(*op));
		op->type=PARTS_CP_CIRCLE_ALPHA_BLEND;
		op->color_circle=(struct parts_cp_color_circle){cmd->dx,cmd->dy,cmd->radius_x,
			{cmd->r,cmd->g,cmd->b,cmd->a}};
		parts_add_cp_op(get_cproc(parts_no,state-1),op);
		break;
	}
	case PARTS_CP_CMD_FILL_CIRCLE_AMAP_IN_RECT:
	case PARTS_CP_CMD_FILL_CIRCLE_ALPHA_BLEND_IN_RECT:
	case PARTS_CP_CMD_FILL_PIE_WITH_ALPHA_IN_RECT: {
		if (!parts_state_valid(state - 1)) break;
		struct parts_cp_op *op = xcalloc(1, sizeof(*op));
		op->type = PARTS_CP_CIRCLE_IN_RECT;
		op->circle_rect = (struct parts_cp_circle_rect){
			.rect = {cmd->dx, cmd->dy, cmd->dw, cmd->dh},
			.color = {cmd->r, cmd->g, cmd->b, cmd->a}, .command = cmd->type,
			.start_angle = cmd->start_angle, .sweep_angle = cmd->sweep_angle, .angle = cmd->angle
		};
		parts_add_cp_op(get_cproc(parts_no, state - 1), op);
		break;
	}
	case PARTS_CP_CMD_MUL_AMAP_GRADATION_HORIZON:
	case PARTS_CP_CMD_MUL_AMAP_GRADATION_VERTICAL: {
		if (!parts_state_valid(state - 1))
			break;
		struct parts_cp_op *op = xcalloc(1, sizeof(*op));
		op->type = PARTS_CP_MUL_AMAP_GRADATION;
		op->gradation = (struct parts_cp_gradation) {
			.x = cmd->dx, .y = cmd->dy, .w = cmd->dw, .h = cmd->dh,
			.first_a = cmd->a, .last_a = cmd->a2,
			.horizontal = cmd->type == PARTS_CP_CMD_MUL_AMAP_GRADATION_VERTICAL,
			.full_size = cmd->full_size,
		};
		parts_add_cp_op(get_cproc(parts_no, state - 1), op);
		break;
	}
	case PARTS_CP_CMD_DRAW_RECT:
		PE_AddDrawRectToPartsConstructionProcess(parts_no,
				cmd->dx, cmd->dy, cmd->dw, cmd->dh, cmd->r, cmd->g, cmd->b, state);
		break;
	case PARTS_CP_CMD_CUT_CG_BLEND:
		PE_AddDrawCutCGToPartsConstructionProcess(parts_no, cmd->cg_name,
				cmd->dx, cmd->dy, cmd->dw, cmd->dh, cmd->sx, cmd->sy, cmd->dw, cmd->dh,
				cmd->interp_type, state);
		break;
	case PARTS_CP_CMD_CUT_CG_COPY:
		PE_AddCopyCutCGToPartsConstructionProcess(parts_no, cmd->cg_name,
				cmd->dx, cmd->dy, cmd->dw, cmd->dh, cmd->sx, cmd->sy, cmd->dw, cmd->dh,
				cmd->interp_type, state);
		break;
	case PARTS_CP_CMD_CUT_CG_SCALE_BLEND:
		PE_AddDrawCutCGToPartsConstructionProcess(parts_no, cmd->cg_name,
				cmd->dx, cmd->dy, cmd->dw, cmd->dh, cmd->sx, cmd->sy, cmd->sw, cmd->sh,
				cmd->interp_type, state);
		break;
	case PARTS_CP_CMD_CUT_CG_SCALE_COPY:
		PE_AddCopyCutCGToPartsConstructionProcess(parts_no, cmd->cg_name,
				cmd->dx, cmd->dy, cmd->dw, cmd->dh, cmd->sx, cmd->sy, cmd->sw, cmd->sh,
				cmd->interp_type, state);
		break;
	case PARTS_CP_CMD_GRAY_FILTER:
		PE_AddGrayFilterToPartsConstructionProcess(parts_no,
				cmd->dx, cmd->dy, cmd->dw, cmd->dh, cmd->full_size, state);
		break;
	case PARTS_CP_CMD_ADD_FILTER:
		WARNING("AddConstructProcess: AddFilter unimplemented");
		break;
	case PARTS_CP_CMD_MUL_FILTER:
		WARNING("AddConstructProcess: MulFilter unimplemented");
		break;
	case PARTS_CP_CMD_DRAW_LINE:
		WARNING("AddConstructProcess: DrawLine unimplemented");
		break;
	case PARTS_CP_CMD_CG_BLEND:
		// A full CG is composited onto the existing canvas at its natural
		// size. Resolve the dimensions when the deferred process is built.
		PE_AddDrawCutCGToPartsConstructionProcess(parts_no, cmd->cg_name,
				cmd->dx, cmd->dy, -1, -1, 0, 0, -1, -1, cmd->interp_type, state);
		break;
	default:
		WARNING("AddConstructProcess: unknown command %d", cmd->type);
		break;
	}
}

static bool build_create(struct parts *parts, struct parts_construction_process *cproc,
		struct parts_cp_create *op)
{
	gfx_delete_texture(&cproc->common.texture);
	gfx_init_texture_rgba(&cproc->common.texture, op->w, op->h, (SDL_Color){0,0,0,255});
	if (!cproc->common.texture.handle)
		return false;
	parts_set_dims(parts, &cproc->common, op->w, op->h);
	return true;
}

static bool build_create_pixel_only(struct parts *parts, struct parts_construction_process *cproc,
		struct parts_cp_create *op)
{
	gfx_delete_texture(&cproc->common.texture);
	gfx_init_texture_rgb(&cproc->common.texture, op->w, op->h, (SDL_Color){0,0,0,255});
	if (!cproc->common.texture.handle)
		return false;
	parts_set_dims(parts, &cproc->common, op->w, op->h);
	return true;
}

static bool build_cg(struct parts *parts, struct parts_construction_process *cproc, struct parts_cp_cg *op)
{
	struct cg *cg = asset_cg_load_by_name(op->name->text, NULL);
	if (!cg)
		return false;
	gfx_delete_texture(&cproc->common.texture);
	gfx_init_texture_with_cg(&cproc->common.texture, cg);
	parts_set_dims(parts, &cproc->common, cg->metrics.w, cg->metrics.h);
	cg_free(cg);
	return true;
}

static bool build_fill(struct parts_construction_process *cproc, struct parts_cp_fill *op)
{
	if (!cproc->common.texture.handle)
		return false;
	Texture *t = &cproc->common.texture;
	gfx_fill(t, op->x, op->y, op->w < 0 ? t->w : op->w,
			op->h < 0 ? t->h : op->h, op->r, op->g, op->b);
	return true;
}

static bool build_fill_alpha_color(struct parts_construction_process *cproc, struct parts_cp_fill *op)
{
	if (!cproc->common.texture.handle)
		return false;
	Texture *t = &cproc->common.texture;
	gfx_fill_alpha_color(t, op->x, op->y, op->w < 0 ? t->w : op->w,
			op->h < 0 ? t->h : op->h, op->r, op->g, op->b, op->a);
	return true;
}

static bool build_fill_amap(struct parts_construction_process *cproc, struct parts_cp_fill *op)
{
	if (!cproc->common.texture.handle)
		return false;
	Texture *t = &cproc->common.texture;
	gfx_fill_amap(t, op->x, op->y, op->w < 0 ? t->w : op->w,
			op->h < 0 ? t->h : op->h, op->a);
	return true;
}

static bool build_fill_with_alpha(struct parts_construction_process *cproc, struct parts_cp_fill *op)
{
	if (!cproc->common.texture.handle)
		return false;
	int w = op->w < 0 ? cproc->common.texture.w : op->w;
	int h = op->h < 0 ? cproc->common.texture.h : op->h;
	gfx_fill_with_alpha(&cproc->common.texture, op->x, op->y, w, h, op->r, op->g, op->b, op->a);
	return true;
}

static bool build_draw_rect(struct parts_construction_process *cproc, struct parts_cp_fill *op)
{
	if (!cproc->common.texture.handle)
		return false;
	int x2 = op->x + op->w - 1;
	int y2 = op->y + op->h - 1;
	gfx_draw_line(&cproc->common.texture, op->x, op->y, x2, op->y, op->r, op->g, op->b);
	gfx_draw_line(&cproc->common.texture, op->x, op->y, op->x, y2, op->r, op->g, op->b);
	gfx_draw_line(&cproc->common.texture, x2, op->y, x2, y2, op->r, op->g, op->b);
	gfx_draw_line(&cproc->common.texture, op->x, y2, x2, y2, op->r, op->g, op->b);
	return true;
}

static bool build_draw_cut_cg(struct parts_construction_process *cproc, struct parts_cp_cut_cg *op)
{
	if (!cproc->common.texture.handle)
		return false;

	struct cg *cg = asset_cg_load_by_name(op->cg_name->text, NULL);
	if (!cg)
		return false;

	Texture src;
	gfx_init_texture_with_cg(&src, cg);
	cg_free(cg);

	gfx_copy_stretch_blend_amap(&cproc->common.texture, op->dx, op->dy,
			op->dw < 0 ? src.w : op->dw, op->dh < 0 ? src.h : op->dh,
			&src, op->sx, op->sy, op->sw < 0 ? src.w : op->sw, op->sh < 0 ? src.h : op->sh);
	gfx_delete_texture(&src);
	return true;
}

static bool build_copy_cut_cg(struct parts_construction_process *cproc, struct parts_cp_cut_cg *op)
{
	if (!cproc->common.texture.handle)
		return false;

	struct cg *cg = asset_cg_load_by_name(op->cg_name->text, NULL);
	assert(cg);

	Texture src;
	gfx_init_texture_with_cg(&src, cg);
	cg_free(cg);

	gfx_copy_stretch_with_alpha_map(&cproc->common.texture, op->dx, op->dy, op->dw, op->dh,
			&src, op->sx, op->sy, op->sw, op->sh);
	gfx_delete_texture(&src);
	return true;
}

static bool build_draw_text(struct parts_construction_process *cproc, struct parts_cp_text *op)
{
	if (!cproc->common.texture.handle)
		return false;
	gfx_render_text(&cproc->common.texture, op->x, op->y, op->text->text, &op->style, true);
	return true;
}

static bool build_copy_text(struct parts_construction_process *cproc, struct parts_cp_text *op)
{
	if (!cproc->common.texture.handle)
		return false;
	int w = ceilf(gfx_size_text (&op->style, op->text->text));
	int h = ceilf(op->style.size + op->style.edge_up + op->style.edge_down);
	gfx_fill_with_alpha(&cproc->common.texture, op->x, op->y, w, h,
			op->style.edge_color.r, op->style.edge_color.g, op->style.edge_color.b, 0);
	gfx_render_text(&cproc->common.texture, op->x, op->y, op->text->text, &op->style, false);
	return true;
}

static bool build_only_alpha_text(struct parts_construction_process *cproc, struct parts_cp_text *op)
{
	if (!cproc->common.texture.handle || !op->text || op->style.size<=0)
		return false;
	char *text=xstrdup(op->text->text);
	int height=ceilf(text_style_height(&op->style)), y=op->y;
	for (char *line=text;line;) {
		char *next=strchr(line,'\n');
		if (next) *next++='\0';
		if (*line) {
			int width=ceilf(gfx_size_text(&op->style,line)+max(0.f,-op->style.font_spacing));
			gfx_fill_amap(&cproc->common.texture,op->x,y,width,height,0);
			gfx_render_text_only_alpha(&cproc->common.texture,op->x,y,line,&op->style);
		}
		y+=height+op->line_space;
		line=next;
	}
	free(text);
	return true;
}

static bool build_alpha_blend_text(struct parts_construction_process *cproc, struct parts_cp_text *op)
{
	if (!cproc->common.texture.handle || !op->text || op->style.size<=0) return false;
	char *text=xstrdup(op->text->text);
	int height=ceilf(text_style_height(&op->style)), y=op->y;
	for (char *line=text;line;) {
		char *next=strchr(line,'\n');if (next) *next++='\0';
		if (*line) gfx_render_text_blend_alpha(&cproc->common.texture,op->x,y,line,&op->style);
		y+=height+op->line_space;
		line=next;
	}
	free(text);
	return true;
}

static bool build_gray_filter(struct parts_construction_process *cproc, struct parts_cp_filter *op)
{
	if (!cproc->common.texture.handle)
		return false;
	int x = op->x, y = op->y, w = op->w, h = op->h;
	if (op->full_size) {
		x = 0; y = 0;
		w = cproc->common.texture.w;
		h = cproc->common.texture.h;
	}

	gfx_copy_grayscale(&cproc->common.texture, x, y, &cproc->common.texture, x, y, w, h);
	return true;
}

static bool build_blur_filter(struct parts_construction_process *cproc, struct parts_cp_blur *op)
{
	Texture *t = &cproc->common.texture;
	if (!t->handle || op->radius < 0)
		return false;
	Rectangle requested = op->full_size ? (Rectangle){0, 0, t->w, t->h}
		: (Rectangle){op->x, op->y, op->w, op->h};
	Rectangle bounds = {0, 0, t->w, t->h}, r;
	if (!SDL_IntersectRect(&requested, &bounds, &r) || !op->radius)
		return true;
	int radius = min(op->radius, (op->horizontal ? r.w : r.h) - 1);
	if (!radius)
		return true;
	// Sampling a texture while drawing into it is undefined. Keep alpha on
	// the destination and use the existing RGB blur against a stable copy.
	Texture source = {0};
	gfx_init_texture_rgba(&source, t->w, t->h, (SDL_Color){0});
	gfx_copy_with_alpha_map(&source, 0, 0, t, 0, 0, t->w, t->h);
	if (op->horizontal)
		gfx_copy_width_blur(t, r.x, r.y, &source, r.x, r.y, r.w, r.h, radius);
	else
		gfx_copy_height_blur(t, r.x, r.y, &source, r.x, r.y, r.w, r.h, radius);
	gfx_delete_texture(&source);
	return true;
}

static bool build_mul_amap_gradation(struct parts_construction_process *cproc,
		struct parts_cp_gradation *op)
{
	Texture *t = &cproc->common.texture;
	if (!t->handle)
		return false;
	gfx_mul_amap_gradation(t, op->full_size ? 0 : op->x, op->full_size ? 0 : op->y,
			op->full_size ? t->w : op->w, op->full_size ? t->h : op->h,
			op->first_a, op->last_a, op->horizontal);
	return true;
}

static bool build_rgb_gradation(struct parts_construction_process *cproc, struct parts_cp_rgb_gradation *op)
{
	Texture *texture = &cproc->common.texture;
	if (!texture->handle)
		return false;
	gfx_fill_rgb_gradation_ud(texture, op->full_size ? 0 : op->x, op->full_size ? 0 : op->y,
		op->full_size ? texture->w : op->w, op->full_size ? texture->h : op->h,
		op->top_r, op->top_g, op->top_b, op->bottom_r, op->bottom_g, op->bottom_b);
	return true;
}

static bool build_circle_amap(struct parts_construction_process *cproc, struct parts_cp_circle *op)
{
	Texture *texture = &cproc->common.texture;
	if (!texture->handle)
		return false;
	gfx_circle_amap(texture, op->x, op->y, op->radius, op->alpha, op->line_width, op->filled);
	return true;
}

bool parts_build_construction_process(struct parts *parts,
		struct parts_construction_process *cproc)
{
	struct parts_cp_op *op;
	TAILQ_FOREACH(op, &cproc->ops, entry) {
		switch (op->type) {
		case PARTS_CP_CREATE:
			if (!build_create(parts, cproc, &op->create))
				return false;
			break;
		case PARTS_CP_CREATE_PIXEL_ONLY:
			if (!build_create_pixel_only(parts, cproc, &op->create))
				return false;
			break;
		case PARTS_CP_CG:
			if (!build_cg(parts, cproc, &op->cg))
				return false;
			break;
		case PARTS_CP_FILL:
			if (!build_fill(cproc, &op->fill))
				return false;
			break;
		case PARTS_CP_FILL_ALPHA_COLOR:
			if (!build_fill_alpha_color(cproc, &op->fill))
				return false;
			break;
		case PARTS_CP_FILL_AMAP:
			if (!build_fill_amap(cproc, &op->fill))
				return false;
			break;
		case PARTS_CP_FILL_WITH_ALPHA:
			if (!build_fill_with_alpha(cproc, &op->fill))
				return false;
			break;
		case PARTS_CP_DRAW_RECT:
			if (!build_draw_rect(cproc, &op->fill))
				return false;
			break;
		case PARTS_CP_DRAW_CUT_CG:
			if (!build_draw_cut_cg(cproc, &op->cut_cg))
				return false;
			break;
		case PARTS_CP_COPY_CUT_CG:
			if (!build_copy_cut_cg(cproc, &op->cut_cg))
				return false;
			break;
		case PARTS_CP_DRAW_TEXT:
			if (!build_draw_text(cproc, &op->text))
				return false;
			break;
		case PARTS_CP_COPY_TEXT:
			if (!build_copy_text(cproc, &op->text))
				return false;
			break;
		case PARTS_CP_ONLY_ALPHA_TEXT:
			if (!build_only_alpha_text(cproc,&op->text)) return false;
			break;
		case PARTS_CP_ALPHA_BLEND_TEXT:
			if (!build_alpha_blend_text(cproc,&op->text)) return false;
			break;
		case PARTS_CP_GRAY_FILTER:
			if (!build_gray_filter(cproc, &op->filter))
				return false;
			break;
		case PARTS_CP_BLUR_FILTER:
			if (!build_blur_filter(cproc, &op->blur))
				return false;
			break;
		case PARTS_CP_MUL_AMAP_GRADATION:
			if (!build_mul_amap_gradation(cproc, &op->gradation))
				return false;
			break;
		case PARTS_CP_RGB_GRADATION:
			if (!build_rgb_gradation(cproc, &op->rgb_gradation))
				return false;
			break;
		case PARTS_CP_CIRCLE_AMAP:
			if (!build_circle_amap(cproc, &op->circle))
				return false;
			break;
		case PARTS_CP_POLYGON_ALPHA_BLEND:
			if (op->polygon.count<3 || op->polygon.count>PARTS_MAX_POLYGON_POINTS ||
					!op->polygon.points || op->polygon.round_corner || op->polygon.angle) {
				WARNING("FillPolygonAlphaBlend: invalid positions or unsupported RoundCorner/Angle (%u/%d/%d)",
					op->polygon.count,op->polygon.round_corner,op->polygon.angle);
				return false;
			}
			if (!cproc->common.texture.handle) return false;
			gfx_polygon_alpha_blend(&cproc->common.texture,op->polygon.points,op->polygon.count,op->polygon.color);
			break;
		case PARTS_CP_CIRCLE_ALPHA_BLEND:
			if (!cproc->common.texture.handle || op->color_circle.radius<0 || op->color_circle.radius>INT_MAX/2)
				return false;
			gfx_circle_alpha_blend(&cproc->common.texture,op->color_circle.x,op->color_circle.y,
				op->color_circle.radius,op->color_circle.color);
			break;
		case PARTS_CP_CIRCLE_IN_RECT: {
			struct parts_cp_circle_rect *c = &op->circle_rect;
			if (!cproc->common.texture.handle || c->rect.w < 0 || c->rect.h < 0) return false;
			bool pie = c->command == PARTS_CP_CMD_FILL_PIE_WITH_ALPHA_IN_RECT;
			enum gfx_shape_write mode = pie ? GFX_SHAPE_REPLACE
				: c->command == PARTS_CP_CMD_FILL_CIRCLE_AMAP_IN_RECT ? GFX_SHAPE_ALPHA : GFX_SHAPE_BLEND;
			gfx_circle_in_rect(&cproc->common.texture, c->rect, c->color, mode,
				pie ? c->start_angle % 360 + c->angle % 360 : 0, pie ? c->sweep_angle : 360);
			break;
		}
		}
	}
	parts_dirty(parts);
	return true;
}

bool PE_BuildPartsConstructionProcess(int parts_no, int state)
{
	if (!parts_state_valid(--state))
		return false;

	struct parts *parts = parts_get(parts_no);
	struct parts_construction_process *cproc = parts_get_construction_process(parts, state);
	return parts_build_construction_process(parts, cproc);
}

bool parts_clear_construction_process(struct parts_construction_process *cproc)
{
	while (!TAILQ_EMPTY(&cproc->ops)) {
		struct parts_cp_op *op = TAILQ_FIRST(&cproc->ops);
		TAILQ_REMOVE(&cproc->ops, op, entry);
		parts_cp_op_free(op);
	}
	return true;
}

bool PE_ClearPartsConstructionProcess(int parts_no, int state)
{
	if (!parts_state_valid(--state))
		return false;
	struct parts *parts = parts_get(parts_no);
	struct parts_construction_process *cproc = parts_get_construction_process(parts, state);
	return parts_clear_construction_process(cproc);
}

bool PE_SetPartsConstructionSurfaceArea(int parts_no, int x, int y, int w, int h, int state)
{
	if (!parts_state_valid(--state))
		return false;

	struct parts *parts = parts_get(parts_no);
	struct parts_construction_process *cproc = parts_get_construction_process(parts, state);
	parts_set_surface_area(parts, &cproc->common, x, y, w, h);
	return true;
}
