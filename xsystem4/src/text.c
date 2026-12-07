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

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

#include "system4.h"
#include "system4/fnl.h"
#include "system4/hashtable.h"
#include "system4/string.h"
#include "system4/utfsjis.h"

#include "gfx/gfx.h"
#include "gfx/font.h"
#include "xsystem4.h"

/*
 * NOTE: There are two different text rendering APIs: SACT2 and DrawGraph.
 *
 *       SACT2 is a stateless API which uses the text_metrics structure.
 *       It is implemented via the single function gfx_render_text and
 *       supports bold and outlined font styles.
 *
 *       DrawGraph is a stateful API that uses the font_metrics structure.
 *       The various gfx_setfont_* and gfx_draw_text* functions implement
 *       this API. It supports bold, underline and strikethrough font
 *       styles and two different rendering modes (pixel map and alpha map)
 */

#define DEFAULT_FONT_GOTHIC "fonts/VL-Gothic-Regular.ttf"
#define DEFAULT_FONT_MINCHO "fonts/HanaMinA.ttf"

#define MAX_FNL_FONTS 32
struct font *font_ttf[2] = {0};
struct font *font_fnl[MAX_FNL_FONTS] = {0};

// Controls whether edge widths are taken into account during text layout.
bool gfx_text_advance_edges = false;

static struct font *load_font(enum font_face type)
{
	static const char *local_font_paths[] = {
		[FONT_GOTHIC] = DEFAULT_FONT_GOTHIC,
		[FONT_MINCHO] = DEFAULT_FONT_MINCHO
	};
	static const char *default_font_paths[] = {
		[FONT_GOTHIC] = XSYS4_DATA_DIR "/" DEFAULT_FONT_GOTHIC,
		[FONT_MINCHO] = XSYS4_DATA_DIR "/" DEFAULT_FONT_MINCHO
	};

	struct font *font;
	// user specified font
	if (config.font_paths[type]) {
		if ((font = ft_font_load(config.font_paths[type])))
			return font;
		WARNING("Failed to load font '%s'; using the default font", config.font_paths[type]);
	}
	// When running a GBK Chinese game, prefer a CJK/Chinese system font
	if (use_gbk) {
		static const char *gbk_font_paths[] = {
#ifdef __APPLE__
			"/System/Library/Fonts/CoreUI/PingFang.ttc",
			"/System/Library/Fonts/LanguageSupport/PingFang.ttc",
			"/System/Library/Fonts/Core/PingFang.ttc",
			"/System/Library/Fonts/STHeiti Medium.ttc",
#elif defined(_WIN32)
			"C:/Windows/Fonts/msyh.ttc",
			"C:/Windows/Fonts/simhei.ttf",
			"C:/Windows/Fonts/simsun.ttc",
#endif
			"fonts/NotoSansCJK-Regular.ttc",
			NULL
		};
		for (int i = 0; gbk_font_paths[i]; i++) {
			if ((font = ft_font_load(gbk_font_paths[i])))
				return font;
		}
	}
	// App bundle fonts (iOS/macOS after chdir to GameData)
	const char *bundle_dir = getenv("XSYS4_BUNDLE_DIR");
	if (bundle_dir && *bundle_dir) {
		char bpath[PATH_MAX];
		if (use_gbk) {
			snprintf(bpath, sizeof(bpath), "%s/fonts/HanaMinA.ttf", bundle_dir);
			if ((font = ft_font_load(bpath)))
				return font;
		}
		snprintf(bpath, sizeof(bpath), "%s/%s", bundle_dir, local_font_paths[type]);
		if ((font = ft_font_load(bpath)))
			return font;
	}
	// installed default font
	if ((font = ft_font_load(default_font_paths[type])))
		return font;
	// local default font
	if ((font = ft_font_load(local_font_paths[type])))
		return font;
	ERROR("Failed to load %s font", type == FONT_GOTHIC ? "gothic" : "mincho");
}

static bool font_initialized = false;

void gfx_font_init(void)
{
	if (font_initialized)
		return;
	ft_font_init();
	font_ttf[FONT_GOTHIC] = load_font(FONT_GOTHIC);
	font_ttf[FONT_MINCHO] = load_font(FONT_MINCHO);

	if (config.fnl_path) {
		struct fnl *fnl = fnl_open(config.fnl_path);
		if (!fnl)
			ERROR("Failed to load .fnl font library '%s'", config.fnl_path);
		if (!fnl->nr_fonts)
			ERROR("No fonts in .fnl font library '%s'", config.fnl_path);
		for (unsigned i = 0; i < fnl->nr_fonts && i < MAX_FNL_FONTS; i++) {
			font_fnl[i] = fnl_font_load(fnl, i);
		}
	}
	font_initialized = true;
}

static struct font *get_font(unsigned face)
{
	if (face > 255) {
		face -= 256;
		if (face >= MAX_FNL_FONTS || !font_fnl[face]) {
			WARNING("Invalid fnl face: %u", face);
			return font_ttf[0];
		}
		return font_fnl[face];
	}
	if (face > 1)
		return font_ttf[0];
	return font_ttf[face];
}

struct font_size *gfx_font_get_size(unsigned face, float size)
{
	struct font *font = get_font(face);
	return font->get_size(font, size);
}

static struct font_size *text_style_font_size(struct text_style *ts)
{
	if (ts->font_size)
		return ts->font_size;
	return ts->font_size = gfx_font_get_size(ts->face, ts->size);
}

static struct glyph *font_get_glyph(struct font_size *size, uint32_t code, enum font_weight weight)
{
	if (!size->glyph_table)
		size->glyph_table = ht_create(4096);
	// return cached glyph if available
	struct ht_slot *slot = ht_put_int(size->glyph_table, code, NULL);
	if (slot->value && ((struct glyph*)slot->value)->t[weight].handle)
		return slot->value;
	// alloc if necessary
	if (!slot->value)
		slot->value = xcalloc(1, sizeof(struct glyph));
	// render glyph
	if (!size->font->get_glyph(size, slot->value, code, weight))
		return NULL;
	return slot->value;
}

static float font_size_char(struct font_size *size, uint32_t code)
{
	return size->font->size_char(size, code);
}

static uint32_t char_to_code(const char *ch, enum charmap charmap)
{
	if (charmap == CHARMAP_SJIS)
		return sjis_code(ch);
	int c;
	sjis_char2unicode(ch, &c);
	if (c == '^' && game_rance02_mg)
		return 0xE9; // é
	// half-width katakana 'no' (ﾉ)
	if (c == 0xFF89 && game_rance6_mg)
		return 0xE9; // é
	return c;
}

float gfx_size_char_unstyled(struct text_style *ts, const char *ch)
{
	struct font_size *size = text_style_font_size(ts);
	return font_size_char(size, char_to_code(ch, size->font->charmap));
}

float gfx_size_char(struct text_style *ts, const char *ch)
{
	float w = gfx_size_char_unstyled(ts, ch);
	if (gfx_text_advance_edges)
		w += ts->edge_left + ts->edge_right + ceilf(ts->bold_width)*2;
	return w * ts->scale_x;
}

/*
 * Like gfx_size_char, but also large enough to contain the rendered glyph.
 * Glyphs in proportional fonts can be wider than their nominal size (e.g.
 * 'M' or 'W' in a non-monospace font is wider than size/2).
 */
float gfx_size_char_extent(struct text_style *ts, const char *ch)
{
	float w = gfx_size_char(ts, ch);
	struct font_size *size = text_style_font_size(ts);
	uint32_t code = char_to_code(ch, size->font->charmap);
	struct glyph *glyph = font_get_glyph(size, code, gfx_int_to_font_weight(ts->weight));
	if (!glyph)
		return w;
	float glyph_w = glyph->rect.w * config.text_x_scale;
	if (gfx_text_advance_edges)
		glyph_w += ts->edge_left + ts->edge_right + ceilf(ts->bold_width)*2;
	return max(w, glyph_w * ts->scale_x);
}

float gfx_size_text(struct text_style *ts, const char *text)
{
	struct font_size *size = text_style_font_size(ts);
	float edge_advance = gfx_text_advance_edges
		? 2 * (text_style_edge_width(ts) + ceilf(ts->bold_width))
		: 0.0f;
	float x = 0.0f, width = 0.0f;
	while (*text) {
		if (*text == '\n') {
			width = max(width, x);
			x = 0;
			text++;
			continue;
		}
		if (*text == '\r') {
			text++;
			continue;
		}
		float scale = *text == ' ' ? ts->space_scale_x : ts->scale_x;
		x += font_size_char(size, char_to_code(text, size->font->charmap)) * scale * config.text_x_scale;
		x += edge_advance + ts->font_spacing;
		text = sjis_skip_char(text);
	}
	return max(width, x);
}

float gfx_get_actual_font_size(unsigned face, float size)
{
	struct font *font = get_font(face);
	return font->get_actual_size(font, size);
}

bool gfx_text_ink_bounds(struct text_style *ts, const char *text, int line_height, int line_space, Rectangle *bounds)
{
	struct font_size *size = text_style_font_size(ts);
	enum font_weight weight = gfx_int_to_font_weight(ts->weight);
	float edge = text_style_edge_width(ts), dilation = max(edge, ts->bold_width);
	float spacing = gfx_text_advance_edges ? edge + ceilf(ts->bold_width) : 0;
	float x = 0, left = INFINITY, right = -INFINITY, top = INFINITY, bottom = -INFINITY;
	int y = size->y_offset + lroundf(spacing);
	while (*text) {
		if (*text == '\n') { x = 0; y += line_height + line_space; text++; continue; }
		float scale = (*text == ' ' ? ts->space_scale_x : ts->scale_x) * config.text_x_scale;
		struct glyph *g = font_get_glyph(size, char_to_code(text, size->font->charmap), weight);
		x += spacing;
		if (g && g->ink[weight].w) {
			Rectangle ink = g->ink[weight];
			left = fminf(left, x + (ink.x - dilation) * scale);
			right = fmaxf(right, x + (ink.x + ink.w + dilation) * scale);
			top = fminf(top, y + ink.y - dilation);
			bottom = fmaxf(bottom, y + ink.y + ink.h + dilation);
		}
		if (g) x += g->advance * scale + ts->font_spacing + spacing;
		text = sjis_skip_char(text);
	}
	if (!isfinite(left)) { *bounds = (Rectangle){0}; return false; }
	*bounds = (Rectangle){floorf(left), floorf(top), ceilf(right) - floorf(left), ceilf(bottom) - floorf(top)};
	return true;
}

float gfx_get_actual_font_size_round_down(unsigned face, float size)
{
	struct font *font = get_font(face);
	return font->get_actual_size_round_down(font, size);
}

float _gfx_render_text(Texture *dst, char *msg, struct text_render_metrics *tm)
{
	float pos_x = tm->x;
	int pos_y = tm->y + tm->font_size->y_offset;

	while (*msg) {
		pos_x += tm->edge_spacing;
		// get glyph for character
		float scale_x = *msg == ' ' ? tm->space_scale_x : tm->scale_x;
		uint32_t code = char_to_code(msg, tm->font_size->font->charmap);
		msg += SJIS_2BYTE(*msg) ? 2 : 1;
		struct glyph *glyph = font_get_glyph(tm->font_size, code, tm->weight);
		if (!glyph)
			continue;

		// render glyph
		Texture *t = &glyph->t[tm->weight];
		float render_scale_x = scale_x * config.text_x_scale;
		if (tm->mode == RENDER_COPY) {
			float x = pos_x - glyph->rect.x * render_scale_x;
			int y = pos_y - glyph->rect.y;
			gfx_draw_glyph(dst, x, y, t, tm->color, render_scale_x, tm->edge_width, false);
		} else if (tm->mode == RENDER_BLENDED) {
			float x = pos_x - glyph->rect.x * render_scale_x;
			int y = pos_y - glyph->rect.y;
			gfx_draw_glyph(dst, x, y, t, tm->color, render_scale_x, tm->edge_width, true);
		} else if (tm->mode == RENDER_PMAP) {
			gfx_draw_glyph_to_pmap(dst, pos_x, pos_y, t, glyph->rect, tm->color, render_scale_x);
		} else if (tm->mode == RENDER_AMAP) {
			gfx_draw_glyph_to_amap(dst, pos_x, pos_y, t, glyph->rect, render_scale_x);
		} else if (tm->mode == RENDER_ALPHA_ONLY) {
			gfx_draw_glyph_only_alpha(dst,pos_x-glyph->rect.x*render_scale_x,
				pos_y-glyph->rect.y,t,render_scale_x,tm->edge_width);
		} else if (tm->mode == RENDER_BLEND_ALPHA) {
			gfx_draw_glyph_blend_alpha(dst,pos_x-glyph->rect.x*render_scale_x,
				pos_y-glyph->rect.y,t,tm->color,render_scale_x,tm->edge_width);
		}

		// advance
		pos_x += glyph->advance * render_scale_x + tm->font_spacing;
		pos_x += tm->edge_spacing;
	}
	return pos_x - tm->x;
}

enum font_weight gfx_int_to_font_weight(int weight)
{
	// 0 -> 550 = LIGHT
	if (weight <= 550)
		return FONT_WEIGHT_NORMAL;
	// 551 -> 999 = BOLD
	if (weight <= 999)
		return FONT_WEIGHT_BOLD;
	// 1000 = LIGHT
	if (weight == 1000)
		return FONT_WEIGHT_NORMAL;
	// x001 -> x550 = MEDIUM
	// x551 -> x999 = HEAVY-BOLD
	// NOTE: we don't distinguish between MEDIUM and BOLD (they are nearly identical)
	return (weight % 1000) < 551 ? FONT_WEIGHT_BOLD : FONT_WEIGHT_HEAVY;
}

static float render_text_mode(Texture *dst, float x, int y, char *msg,
		struct text_style *ts, enum text_render_mode mode)
{
	enum font_weight weight = gfx_int_to_font_weight(ts->weight);
	struct font_size *font_size = text_style_font_size(ts);
	float edge_width = text_style_edge_width(ts);

	float edge_advance = gfx_text_advance_edges
		? edge_width + ceilf(ts->bold_width)
		: 0.f;

	if (edge_width > 0.01f) {
		struct text_render_metrics metrics = {
			.x = x,
			.y = y + lroundf(edge_advance),
			.color = ts->edge_color,
			.weight = weight,
			.edge_width = edge_width,
			.scale_x = ts->scale_x,
			.space_scale_x = ts->space_scale_x,
			.font_spacing = ts->font_spacing,
			.edge_spacing = edge_advance,
			.mode = mode,
			.font_size = font_size,
		};
		_gfx_render_text(dst, msg, &metrics);
		if (mode != RENDER_ALPHA_ONLY && mode != RENDER_BLEND_ALPHA)
			mode = RENDER_BLENDED;  // core text is blended on top of the edge
	}
	struct text_render_metrics metrics = {
		.x = x,
		.y = y + lroundf(edge_advance),
		.color = ts->color,
		.weight = weight,
		.edge_width = ts->bold_width,
		.scale_x = ts->scale_x,
		.space_scale_x = ts->space_scale_x,
		.font_spacing = ts->font_spacing,
		.edge_spacing = edge_advance,
		.mode = mode,
		.font_size = font_size,
	};
	return _gfx_render_text(dst, msg, &metrics);
}

float gfx_render_textf(Texture *dst, float x, int y, char *msg, struct text_style *ts, bool blend)
{
	return render_text_mode(dst,x,y,msg,ts,blend?RENDER_BLENDED:RENDER_COPY);
}

float gfx_render_text_only_alpha(Texture *dst, float x, int y, char *msg, struct text_style *ts)
{
	return render_text_mode(dst,x,y,msg,ts,RENDER_ALPHA_ONLY);
}

float gfx_render_text_blend_alpha(Texture *dst, float x, int y, char *msg, struct text_style *ts)
{
	return render_text_mode(dst,x,y,msg,ts,RENDER_BLEND_ALPHA);
}

int gfx_render_text(Texture *dst, float x, int y, char *msg, struct text_style *ts, bool blend)
{
	return lroundf(gfx_render_textf(dst, x, y, msg, ts, blend));
}

void gfx_render_dash_text(Texture *dst, struct text_style *ts)
{
	Texture glyph;
	gfx_init_texture_rgba(&glyph, dst->w, dst->h, COLOR(0, 0, 0, 0));

	// draw a horizontal line
	int x = lroundf(ts->size * 0.12f);
	int w = dst->w - x * 2;
	int h = max(1, lroundf(ts->size * 0.06f));
	int y = (ts->size - h) / 2;
	gfx_fill(&glyph, x, y, w, h, 255, 255, 255);

	float edge_width = text_style_edge_width(ts);
	if (edge_width > 0.01f) {
		gfx_draw_glyph(dst, 0, 0, &glyph, ts->edge_color, 1.f, edge_width, false);
	}
	gfx_draw_glyph(dst, 0, 0, &glyph, ts->color, 1.f, ts->bold_width, false);

	gfx_delete_texture(&glyph);
}

struct font_metrics {
	int size;
	enum font_face face;
	int weight;
	bool underline;
	bool strikeout;
	int space;
	SDL_Color color;
};

// current font state
static struct font_metrics font_metrics = {
	.size = 16,
	.face = FONT_GOTHIC,
	.weight = FW_BOLD,
	.underline = false,
	.strikeout = false,
	.space = 0,
	.color = {
		.r = 255,
		.g = 255,
		.b = 255,
		.a = 255
	}
};

static void gfx_draw_text(Texture *dst, int x, int y, char *text, enum text_render_mode mode)
{
	struct font_size *font_size = gfx_font_get_size(font_metrics.face, font_metrics.size);
	struct text_render_metrics metrics = {
		.x = x,
		.y = y,
		.color = font_metrics.color,
		.weight = gfx_int_to_font_weight(font_metrics.weight),
		.edge_width = 0.0f,
		.scale_x = 1.0f,
		.space_scale_x = 1.0f,
		.font_spacing = font_metrics.space,
		.mode = mode,
		.font_size = font_size,
	};
	// TODO: underline and strikethrough
	_gfx_render_text(dst, text, &metrics);
}

void gfx_draw_text_to_amap(Texture *dst, int x, int y, char *text)
{
	gfx_draw_text(dst, x, y, text, RENDER_AMAP);
}

void gfx_draw_text_to_pmap(Texture *dst, int x, int y, char *text)
{
	gfx_draw_text(dst, x, y, text, RENDER_PMAP);
}

bool gfx_set_font_size(unsigned int size)
{
	font_metrics.size = size;
	return true;
}

int gfx_get_font_size(void)
{
	return font_metrics.size;
}

bool gfx_set_font_face(enum font_face face)
{
	font_metrics.face = face;
	return true;
}

enum font_face gfx_get_font_face(void)
{
	return font_metrics.face;
}

bool gfx_set_font_weight(int weight)
{
	font_metrics.weight = weight;
	return true;
}

int gfx_get_font_weight(void)
{
	return font_metrics.weight;
}

bool gfx_set_font_underline(bool on)
{
	font_metrics.underline = on;
	return true;
}

bool gfx_get_font_underline(void)
{
	return font_metrics.underline;
}

bool gfx_set_font_strikeout(bool on)
{
	font_metrics.strikeout = on;
	return true;
}

bool gfx_get_font_strikeout(void)
{
	return font_metrics.strikeout;
}

bool gfx_set_font_space(int space)
{
	font_metrics.space = space;
	return true;
}

int gfx_get_font_space(void)
{
	return font_metrics.space;
}

bool gfx_set_font_color(SDL_Color color)
{
	font_metrics.color = color;
	return true;
}

SDL_Color gfx_get_font_color(void)
{
	return font_metrics.color;
}

void gfx_set_font_name(const char *name)
{
	static const char mincho_name[] = { 0x82, 0x6c, 0x82, 0x72, 0x20, 0x96, 0xbe, 0x92, 0xa9, 0 };
	static const char gothic_name[] = { 0x82, 0x6c, 0x82, 0x72, 0x20, 0x83, 0x53, 0x83, 0x56, 0x83, 0x62, 0x83, 0x4e, 0 };
	if (!strcmp(name, mincho_name)) {
		font_metrics.face = FONT_MINCHO;
	} else if (!strcmp(name, gothic_name)) {
		font_metrics.face = FONT_GOTHIC;
	} else {
		WARNING("Unhandled font name: \"%s\"", display_sjis0(name));
	}
}
