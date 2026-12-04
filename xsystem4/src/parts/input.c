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

#include "system4.h"
#include "system4/ain.h"
#include "system4/string.h"
#include "vm.h"

#include "asset_manager.h"
#include "audio.h"
#include "input.h"
#include "xsystem4.h"
#include "parts_internal.h"
#include "hit-test.h"

// Evenicle's PartsEngine plays all parts sounds through this SE ID.
#define PARTS_SE_ID 3

// true between calls to BeginClick and EndClick
bool parts_began_click = false;

// the mouse position at last update
static Point parts_prev_pos = {0};
// true when the left mouse button was down last update
static bool prev_clicking = false;
// the last (fully) clicked parts number
static int clicked_parts = 0;
// the current (partially) clicked parts number
static int click_down_parts = 0;

// drag state
static struct parts *drag_parts = NULL;
static bool is_dragging = false;
static Point drag_initial_pos;
static Point drag_start_cursor;
static struct parts *drop_target = NULL;
static int input_scope_depth;

// A frame made by clearing the inside of a solid canvas must not
// consume the pointer in the hole. Keep explicitly interactive
// construction sprites on their configured hit regions.
static bool parts_in_construct_hole(struct parts *parts, int state, float x, float y)
{
	struct parts_sprite *sprite = &parts->sprites[state];
	if (sprite->type != PARTS_SPRITE_CONSTRUCTION_PROCESS ||
			parts->type != PARTS_TYPE_SPRITE || parts->clickable || parts->draggable)
		return false;
	struct parts_cp_op *create = TAILQ_FIRST(&sprite->cproc.ops);
	if (!create || create->type != PARTS_CP_CREATE)
		return false;
	struct parts_cp_op *clear = TAILQ_NEXT(create, entry);
	if (!clear || TAILQ_NEXT(clear, entry) || clear->type != PARTS_CP_FILL_AMAP || clear->fill.a)
		return false;
	return x >= clear->fill.x && x - clear->fill.x < clear->fill.w &&
		y >= clear->fill.y && y - clear->fill.y < clear->fill.h;
}

static bool parts_hittest(struct parts *parts, int state, Point pos)
{
	struct parts_common *c = &parts->sprites[state].common;
	if (c->w <= 0 || c->h <= 0)
		return false;
	Rectangle clip;
	if (parts_get_clip_rect(parts, &clip) && !SDL_PointInRect(&pos, &clip))
		return false;
	mat4 transform;
	if (!parts_sprite_transform(parts, c, transform))
		return false;
	float x, y;
	if (!parts_hit_local(transform, pos.x + 0.5f, pos.y + 0.5f, &x, &y))
		return false;
	enum parts_sprite_type type = parts->sprites[state].type;
	if (type != PARTS_SPRITE_TEXT && type != PARTS_SPRITE_FLAT &&
			type != PARTS_SPRITE_FLASH && type != PARTS_SPRITE_RECT_DETECTION) {
		if (parts->sprite_deform == 1)
			x = c->w - x;
		if (parts->sprite_deform == 2)
			y = c->h - y;
	}
	if (!(x >= 0 && y >= 0 && x < c->w && y < c->h))
		return false;
	Rectangle crop = c->surface_area;
	if ((crop.w || crop.h) && !(x >= crop.x && y >= crop.y &&
			x - crop.x < crop.w && y - crop.y < crop.h))
		return false;
	if (parts_in_construct_hole(parts, state, x, y))
		return false;
	if (parts->pixel_decide && c->alpha_mask) {
		size_t idx = (size_t)(int)y * (size_t)c->w + (size_t)(int)x;
		return (c->alpha_mask[idx >> 3] & (1u << (idx & 7))) != 0;
	}
	return true;
}

static void drag_state_reset(void)
{
	drag_parts = NULL;
	is_dragging = false;
	drop_target = NULL;
}

void parts_input_reset_drag(struct parts *parts)
{
	if (parts == drag_parts)
		drag_state_reset();
	else if (parts == drop_target)
		drop_target = NULL;
}

static void play_parts_sound(int sound_no, struct string *sound_name)
{
	audio_play_sound(sound_no);
	if (sound_name && sound_name->size > 0)
		audio_se_play(PARTS_SE_ID, sound_name);
}

static void parts_update_mouse(struct parts *parts, Point cur_pos, bool cur_clicking,
		int passed_time, bool *hover_consumed, bool *click_consumed)
{
	// Always use DEFAULT state hitbox regardless of the current display state.
	bool is_hovered = !parts->disable_input_process
		&& parts_is_visible(parts)
		&& (parts->global.alpha > 0 || parts->clickable || parts_is_button(parts))
		&& parts_hittest(parts, PARTS_STATE_DEFAULT, cur_pos)
		&& !*hover_consumed;

	bool was_hovered = parts->is_hovered;
	parts->is_hovered = is_hovered;

	// !pass_cursor parts consume the cursor for parts behind them
	if (is_hovered && !parts->pass_cursor)
		*hover_consumed = true;

	if (parts->linked_from >= 0 && is_hovered != was_hovered) {
		parts_dirty(parts_get(parts->linked_from));
	}
	if (parts_is_scrollbar(parts)) {
		bool trigger = parts_began_click && cur_clicking && !prev_clicking && !*click_consumed;
		parts_scrollbar_mouse(parts, cur_pos, cur_clicking, trigger, is_hovered, passed_time);
		if (trigger && is_hovered)
			*click_consumed = true;
		return;
	}

	if (!parts_began_click)
		return;

	if (is_hovered && !was_hovered) {
		parts_msg_push(parts, PARTS_MSG_MOUSE_ENTER, "ii", cur_pos.x, cur_pos.y);
		parts->hover_time = 0;
	}
	if (!is_hovered && was_hovered) {
		parts_msg_push(parts, PARTS_MSG_MOUSE_LEAVE, "ii", cur_pos.x, cur_pos.y);
	}

	if (is_hovered) {
		// MOUSE_ON message fires every frame while hovering
		parts_msg_push(parts, PARTS_MSG_MOUSE_ON,
				"iii", cur_pos.x, cur_pos.y, parts->hover_time);
		parts->hover_time += passed_time;

		// MOUSE_MOVE message fires when cursor moves while hovering
		if (cur_pos.x != parts_prev_pos.x || cur_pos.y != parts_prev_pos.y) {
			parts_msg_push(parts, PARTS_MSG_MOUSE_MOVE, "ii", cur_pos.x, cur_pos.y);
		}
	}

	if (!is_hovered) {
		parts_set_state(parts, PARTS_STATE_DEFAULT);
		return;
	}

	bool click_eligible = parts_is_button(parts) || parts->clickable || !parts->pass_cursor;
	if (!click_eligible || *click_consumed) {
		if (!was_hovered)
			play_parts_sound(parts->on_cursor_sound, parts->sound_names[PARTS_STATE_HOVERED]);
		parts_set_state(parts, PARTS_STATE_HOVERED);
		return;
	}

	// click down: first eligible part captures the click
	if (cur_clicking && !prev_clicking) {
		click_down_parts = parts->no;
		*click_consumed = true;

		drag_parts = parts;
		drag_initial_pos = parts->local.pos;
		drag_start_cursor = cur_pos;

		// KEY_TRIGGER message fires on press transition
		parts_msg_push(parts, PARTS_MSG_KEY_TRIGGER, "i", VK_LBUTTON);
	}

	// System 4.3 state providers listen for KeyDown, including on the only
	// pressed frame of a short touch; KeyTrigger has a separate delegate.
	if (cur_clicking && (prev_clicking || AIN_VERSION_GTE(ain, 14, 0))
			&& click_down_parts == parts->no) {
		parts_msg_push(parts, PARTS_MSG_KEY_DOWN, "i", VK_LBUTTON);
	}

	if (cur_clicking && click_down_parts == parts->no) {
		parts_set_state(parts, PARTS_STATE_CLICKED);
	} else {
		if (!was_hovered) {
			play_parts_sound(parts->on_cursor_sound, parts->sound_names[PARTS_STATE_HOVERED]);
		}
		parts_set_state(parts, PARTS_STATE_HOVERED);
	}

	// click event: only if the click down event had same parts number
	if ((parts_is_button(parts) || parts->clickable) && prev_clicking && !cur_clicking
			&& click_down_parts == parts->no) {
		play_parts_sound(parts->on_click_sound, parts->sound_names[PARTS_STATE_CLICKED]);
		// Button widgets do not publish their click numbers through GetClickNumber.
		if (!parts_is_button(parts))
			clicked_parts = parts->no;

		// A checkbox emits its own click after updating the checked state.
		if (parts->type != PARTS_TYPE_CHECKBOX &&
				(parts->type != PARTS_TYPE_BUTTON || parts->widget.button->enabled)) {
			parts_msg_push(parts, PARTS_MSG_MOUSE_CLICK,
					"iii", cur_pos.x, cur_pos.y, VK_LBUTTON);
			if (parts->type == PARTS_TYPE_BUTTON && AIN_VERSION_GTE(ain, 14, 0))
				parts_msg_push(parts, PARTS_MSG_SELECTED, "i", 0);
		}
		parts_msg_push(parts, PARTS_MSG_KEY_UP, "i", VK_LBUTTON);
	}
	// A checkbox toggles on left-button release while hovered.
	if (parts->type == PARTS_TYPE_CHECKBOX && prev_clicking && !cur_clicking
			&& click_down_parts == parts->no)
		parts_checkbox_click(parts, cur_pos);
}

void PE_UpdateInputState(int passed_time)
{
	Point cur_pos;
	bool cur_clicking = key_is_down(VK_LBUTTON);
	mouse_get_pos(&cur_pos.x, &cur_pos.y);

	bool hover_consumed = false;
	bool click_consumed = false;
	struct parts *parts;
	// Iterate front-to-back (highest z first) for proper cursor consumption
	PARTS_LIST_FOREACH_REVERSE(parts) {
		parts_update_mouse(parts, cur_pos, cur_clicking, passed_time,
				&hover_consumed, &click_consumed);
	}

	// Drag movement processing
	if (drag_parts && cur_clicking) {
		bool cursor_moved = (cur_pos.x != parts_prev_pos.x ||
				cur_pos.y != parts_prev_pos.y);
		if (cursor_moved && drag_parts->draggable) {
			Point new_pos = {
				drag_initial_pos.x + (cur_pos.x - drag_start_cursor.x),
				drag_initial_pos.y + (cur_pos.y - drag_start_cursor.y)
			};
			parts_set_pos(drag_parts, new_pos);
			if (!is_dragging) {
				parts_msg_push(drag_parts, PARTS_MSG_DRAG_BEGIN, "");
			}
			parts_msg_push(drag_parts, PARTS_MSG_DRAGGING, "iiii",
					drag_start_cursor.x, drag_start_cursor.y, cur_pos.x, cur_pos.y);
			is_dragging = true;
		}

		// Drop target tracking
		if (cursor_moved && is_dragging) {
			struct parts *new_drop = NULL;
			PARTS_LIST_FOREACH_REVERSE(parts) {
				if (parts == drag_parts)
					continue;
				if (parts_hittest(parts, PARTS_STATE_DEFAULT, cur_pos)) {
					new_drop = parts;
					if (!parts->pass_cursor)
						break;
				}
			}
			if (new_drop != drop_target) {
				if (drop_target) {
					parts_msg_push(drop_target, PARTS_MSG_DROP_LEAVE,
							"i", drag_parts->no);
				}
				if (new_drop) {
					parts_msg_push(new_drop, PARTS_MSG_DROP_ENTER,
							"i", drag_parts->no);
				}
				drop_target = new_drop;
			} else if (drop_target) {
				parts_msg_push(drop_target, PARTS_MSG_DROP_ON,
						"iii", drag_parts->no, cur_pos.x, cur_pos.y);
			}
		}
	}

	// Release handling
	if (prev_clicking && !cur_clicking) {
		if (is_dragging && drag_parts && drag_parts->draggable) {
			parts_msg_push(drag_parts, PARTS_MSG_DRAG_END, "");
		}
		if (drop_target && drag_parts) {
			parts_msg_push(drop_target, PARTS_MSG_DROPPED,
					"iii", drag_parts->no, cur_pos.x, cur_pos.y);
			parts_msg_push(drop_target, PARTS_MSG_DROP_LEAVE, "i", drag_parts->no);
		}
		drag_state_reset();

		if (!click_down_parts) {
			// TODO: play misclick sound
		}
		click_down_parts = 0;
	}

	prev_clicking = cur_clicking;
	parts_prev_pos = cur_pos;
}

void PE_SetPassCursor(int parts_no, bool pass)
{
	parts_get(parts_no)->pass_cursor = !!pass;
}

bool PE_GetPartsPassCursor(int parts_no)
{
	return parts_get(parts_no)->pass_cursor;
}

void PE_SetClickable(int parts_no, bool clickable)
{
	parts_get(parts_no)->clickable = !!clickable;
}

bool PE_GetPartsClickable(int parts_no)
{
	return parts_get(parts_no)->clickable;
}

void PE_SetPartsGroupDecideOnCursor(possibly_unused int group_no, possibly_unused bool decide_on_cursor)
{
	UNIMPLEMENTED("(%d, %s)", group_no, decide_on_cursor ? "true" : "false");
}

void PE_SetPartsGroupDecideClick(possibly_unused int group_no, possibly_unused bool decide_click)
{
	UNIMPLEMENTED("(%d, %s)", group_no, decide_click ? "true" : "false");
}

void PE_SetOnCursorShowLinkPartsNumber(int parts_no, int link_parts_no)
{
	struct parts *parts = parts_get(parts_no);
	struct parts *link_parts = parts_get(link_parts_no);
	parts->linked_to = link_parts_no;
	link_parts->linked_from = parts_no;
}

int PE_GetOnCursorShowLinkPartsNumber(int parts_no)
{
	return parts_get(parts_no)->linked_to;
}

bool PE_SetPartsOnCursorSoundNumber(int parts_no, int sound_no)
{
	if (!asset_exists(ASSET_SOUND, sound_no)) {
		WARNING("Invalid sound number: %d", sound_no);
		return false;
	}

	struct parts *parts = parts_get(parts_no);
	parts->on_cursor_sound = sound_no;
	return true;
}

bool PE_SetPartsClickSoundNumber(int parts_no, int sound_no)
{
	if (!asset_exists(ASSET_SOUND, sound_no)) {
		WARNING("Invalid sound number: %d", sound_no);
		return false;
	}

	struct parts *parts = parts_get(parts_no);
	parts->on_click_sound = sound_no;
	return true;
}

void PE_SetPartsSoundName(int parts_no, struct string *sound_name, int state)
{
	if (!parts_state_valid(--state))
		return;
	struct parts *parts = parts_get(parts_no);
	if (parts->sound_names[state])
		free_string(parts->sound_names[state]);
	parts->sound_names[state] = string_ref(sound_name);
}

bool PE_SetClickMissSoundNumber(possibly_unused int sound_no)
{
	UNIMPLEMENTED("(%d)", sound_no);
	return true;
}

void PE_SetClickMissSoundName(struct string *sound_name)
{
	if (sound_name->size > 0)
		UNIMPLEMENTED("(%s)", display_sjis0(sound_name->text));
}

void PE_BeginInput(void)
{
	parts_began_click = true;
}

void PE_EndInput(void)
{
	parts_began_click = false;
	struct parts *parts;
	PARTS_LIST_FOREACH(parts) {
		parts_widget_end_input(parts);
	}
	clicked_parts = 0;
	drag_state_reset();
}

void PE_BeginInputScope(void)
{
	if (AIN_VERSION_GTE(ain, 14, 0))
		input_scope_depth++;
	PE_BeginInput();
}

void PE_EndInputScope(void)
{
	// WaitForClick can be re-entered by a callback to run another
	// animation or scene. Its inner EndInput must not stop its caller.
	if (AIN_VERSION_GTE(ain, 14, 0) && input_scope_depth > 0
			&& --input_scope_depth > 0)
		return;
	PE_EndInput();
}

void PE_SetEnableInput(bool enable)
{
	if (enable)
		PE_BeginInput();
	else
		PE_EndInput();
}

bool PE_IsEnableInput(void)
{
	return parts_began_click;
}

void PE_SetDrag(int parts_no, bool enable)
{
	parts_get(parts_no)->draggable = !!enable;
}

int PE_GetClickPartsNumber(void)
{
	return clicked_parts;
}

bool PE_IsCursorIn(int parts_no, int mouse_x, int mouse_y, int state)
{
	if (!parts_state_valid(--state))
		return false;

	struct parts *parts = parts_try_get(parts_no);
	if (!parts)
		return false;

	Point mouse_pos = { mouse_x, mouse_y };
	return parts_hittest(parts, state, mouse_pos);
}
