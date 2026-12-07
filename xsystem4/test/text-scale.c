#define SDL_MAIN_HANDLED
#include <assert.h>
#include <stdio.h>
#include <math.h>
#include "gfx/private.h"
#ifndef TEXT_SCALE_SOURCE
#define TEXT_SCALE_SOURCE "../src/text.c"
#endif
#include TEXT_SCALE_SOURCE

struct bounds { int left, right, top, bottom, pixels; };

static struct bounds bounds(Texture *texture, enum text_render_mode mode)
{
	SDL_Color *data = gfx_get_pixels(texture);
	struct bounds b = {texture->w, -1, texture->h, -1, 0};
	for (int y = 0; y < texture->h; y++) for (int x = 0; x < texture->w; x++) {
		SDL_Color p = data[y*texture->w+x];
		bool ink = mode == RENDER_PMAP || mode == RENDER_BLENDED ? p.r > 20 : p.a > 20;
		if (!ink) continue;
		b.left = min(b.left, x); b.right = max(b.right, x);
		b.top = min(b.top, y); b.bottom = max(b.bottom, y); b.pixels++;
	}
	free(data);
	assert(b.pixels > 0);
	return b;
}

static struct bounds render(const char *text, enum text_render_mode mode,
		float scale, float global_scale, float edge, float spacing, float *advance)
{
	Texture texture={0};
	gfx_init_texture_rgba(&texture, 1024, 80, (SDL_Color){0,0,0,
		mode == RENDER_PMAP || mode == RENDER_BLENDED ? 255 : 0});
	config.text_x_scale = global_scale;
	struct text_render_metrics tm={
		.x=32*scale*global_scale, .y=8, .color={255,255,255,255},
		.weight=FONT_WEIGHT_NORMAL, .edge_width=edge,
		.scale_x=scale, .space_scale_x=scale, .font_spacing=spacing,
		.mode=mode, .font_size=gfx_font_get_size(0,32)
	};
	*advance = _gfx_render_text(&texture, (char *)text, &tm);
	struct bounds result = bounds(&texture,mode);
	gfx_delete_texture(&texture);
	assert(glGetError() == GL_NO_ERROR);
	return result;
}

static void check_scaled(const char *label, const char *text, enum text_render_mode mode, float edge)
{
	float base_advance;
	struct bounds base=render(text,mode,1,1,edge,0,&base_advance);
	for (int i=0;i<3;i++) {
		float scale=(float[]){0.5f,1,2}[i], advance;
		struct bounds actual=render(text,mode,scale,1,edge,0,&advance);
		int left_error=abs(actual.left-lroundf(base.left*scale));
		int right_error=abs(actual.right-lroundf((base.right+1)*scale-1));
		printf("GL %s mode=%d edge=%g scale=%g ink=[%d,%d] expected~[%g,%g] advance=%g\n",
			label,mode,edge,scale,actual.left,actual.right,base.left*scale,(base.right+1)*scale-1,advance);
		assert(fabsf(advance-base_advance*scale)<0.01f);
		assert(left_error<=2 && right_error<=2);
		assert(actual.top==base.top && actual.bottom==base.bottom);
	}
	float advance;
	struct bounds combined=render(text,mode,2,0.5f,edge,0,&advance);
	assert(combined.left==base.left && combined.right==base.right);
	assert(fabsf(advance-base_advance)<0.01f);
}

static void check_outline(void)
{
	char mixed[]="\xd6\xd0\xce\xc4MEN100";
	for (int i=0;i<3;i++) {
		float scale=(float[]){0.5f,1,2}[i];
		config.text_x_scale=1;
		struct text_style style={.face=0,.size=32,.weight=400,
			.color={255,255,255,255},.edge_color={255,0,0,255},
			.scale_x=scale,.space_scale_x=scale,.font_spacing=-3};
		text_style_set_edge_width(&style,2);
		Texture texture={0};
		gfx_init_texture_rgba(&texture,1024,80,(SDL_Color){0,0,0,0});
		float advance=gfx_render_textf(&texture,16,8,mixed,&style,false);
		assert(fabsf(advance-gfx_size_text(&style,mixed))<0.01f);
		SDL_Color *data=gfx_get_pixels(&texture);
		int core=0,outline=0;
		for(int j=0;j<texture.w*texture.h;j++) {
			if(data[j].a>20 && data[j].g>150)core++;
			if(data[j].a>20 && data[j].r>100 && data[j].g<80)outline++;
		}
		printf("GL outlined mixed scale=%g core=%d outline=%d authored spacing=-3 advance=%g\n",scale,core,outline,advance);
		assert(core>100 && outline>30);
		free(data);gfx_delete_texture(&texture);
	}
}

static void check_stretch_source_offset(void)
{
	SDL_Color source[12];
	for (int i=0;i<12;i++) source[i]=(SDL_Color){i*20,255-i*15,i*10,255};
	Texture src={0},dst={0};
	gfx_init_texture_with_pixels(&src,12,1,source);
	gfx_init_texture_rgba(&dst,24,1,(SDL_Color){0,0,0,0});
	// A one-pixel source cropped at x=4 must expand into a constant two-pixel block.
	gfx_copy_stretch(&dst,5,0,2,1,&src,4,0,1,1);
	SDL_Color *data=gfx_get_pixels(&dst);
	printf("GL source crop sx=4, horizontal scale=2: RGB %d,%d,%d / %d,%d,%d\n",
		data[5].r,data[5].g,data[5].b,data[6].r,data[6].g,data[6].b);
	// Linear sampling straddles the source pixel center by a quarter texel.
	assert(abs(data[5].r-source[4].r)<=5 && abs(data[6].r-source[4].r)<=5);
	assert(data[4].r==0 && data[7].r==0);
	free(data);gfx_delete_texture(&src);gfx_delete_texture(&dst);
}

static void print_authored_spacing_metrics(void)
{
	const char *chars[]={"M","E","N","\xd6\xd0"};
	const char *labels[]={"M","E","N","CJK"};
	struct font_size *size=gfx_font_get_size(0,16);
	for(int i=0;i<4;i++) {
		uint32_t code=char_to_code(chars[i],size->font->charmap);
		struct glyph *glyph=font_get_glyph(size,code,FONT_WEIGHT_NORMAL);
		SDL_Color *pixels=gfx_get_pixels(&glyph->t[FONT_WEIGHT_NORMAL]);
		int left=glyph->t[0].w,right=-1;
		for(int y=0;y<glyph->t[0].h;y++)for(int x=0;x<glyph->t[0].w;x++)
			if(pixels[y*glyph->t[0].w+x].r>128){left=min(left,x);right=max(right,x);}
		printf("METRIC MSYH size16 %s advance=%g ink=[%d,%d] spacing=-3 => next-origin=%g\n",
			labels[i],glyph->advance,left-glyph->rect.x,right-glyph->rect.x,glyph->advance-3);
		free(pixels);
	}
}

int main(void)
{
	setvbuf(stdout,NULL,_IONBF,0);
	SDL_SetMainReady();
	config.game_name="Text horizontal scaling regression";
	config.game_dir=".";
	config.view_width=1024;config.view_height=80;
	config.text_x_scale=1;config.proportional_text=true;
	config.font_paths[0]=config.font_paths[1]="C:/Windows/Fonts/msyh.ttc";
	use_gbk=true;
	gfx_init();gfx_font_init();SDL_HideWindow(sdl.window);
	while(glGetError()!=GL_NO_ERROR){}
	print_authored_spacing_metrics();
	check_stretch_source_offset();
	const char *samples[]={"\xd6\xd0", "MEN", "\xd6\xd0\xce\xc4MEN100"};
	const char *labels[]={"CJK", "Latin", "mixed"};
	for(int mode=RENDER_COPY;mode<=RENDER_AMAP;mode++) {
		for(int sample=0;sample<3;sample++)check_scaled(labels[sample],samples[sample],mode,0);
		if(mode==RENDER_COPY || mode==RENDER_BLENDED)check_scaled("outlined mixed",samples[2],mode,2);
	}
	check_outline();
	puts("PASS: GL glyph ink and advance agree at scale_x .5/1/2, combined global scale, all four render modes, CJK/Latin/mixed and outlined negative-spacing text");
	return 0;
}
