#define SDL_MAIN_HANDLED
#include <assert.h>
#include <stdio.h>
#include "system4/file.h"
#include "gfx/private.h"
#ifndef FONT_BITMAP_SOURCE
#define FONT_BITMAP_SOURCE "../src/font_freetype.c"
#endif
#include FONT_BITMAP_SOURCE

int main(void)
{
	SDL_SetMainReady();setvbuf(stdout,NULL,_IONBF,0);
	config.game_name="Font bitmap row stride regression";config.game_dir=".";
	config.view_width=80;config.view_height=80;config.text_x_scale=1;
	gfx_init();SDL_HideWindow(sdl.window);
	ft_font_init();
	char *home=SDL_GetPrefPath("xsystem4-tests","unicode-font");assert(home);
	char leaf[80];snprintf(leaf,sizeof(leaf),"font-%llu-\xe5\xad\x97\xe4\xbd\x93.ttf",(unsigned long long)SDL_GetPerformanceCounter());
	char *path=path_join(home,leaf);SDL_free(home);
	size_t bytes;uint8_t *file=file_read("fonts/VL-Gothic-Regular.ttf",&bytes);assert(file);
	assert(file_write(path,file,bytes));free(file);
	struct font *loaded=ft_font_load(path);
	printf("FreeType load through UTF-8 CJK filename: %s\n",loaded?"PASS":"FAIL");
	bool utf8_ok=loaded!=NULL;
	if(loaded){
		struct font_ft *font=(struct font_ft*)loaded;FT_Done_Face(font->font);
#ifndef FONT_BITMAP_LEGACY_SOURCE
		SDL_free(font->font_data);
#endif
		free(font);
	}
	assert(!remove_utf8(path));free(path);
	uint8_t tight[15]={0,80,255,90,0,10,180,255,200,30,20,255,180,80,0};
	uint8_t padded[24],negative[24];memset(padded,241,sizeof(padded));memset(negative,241,sizeof(negative));
	for(int y=0;y<3;y++){
		memcpy(padded+8*y,tight+5*y,5);memcpy(negative+8*(2-y),tight+5*y,5);
	}
	FT_Bitmap bitmaps[]={
		{.rows=3,.width=5,.pitch=5,.buffer=tight,.num_grays=256,.pixel_mode=FT_PIXEL_MODE_GRAY},
		{.rows=3,.width=5,.pitch=8,.buffer=padded,.num_grays=256,.pixel_mode=FT_PIXEL_MODE_GRAY},
		{.rows=3,.width=5,.pitch=-8,.buffer=negative+16,.num_grays=256,.pixel_mode=FT_PIXEL_MODE_GRAY}
	};
	SDL_Color *reference=NULL;bool ok=true;
	for(int i=0;i<3;i++){
		Texture t={0};init_glyph_texture(&t,&bitmaps[i],0,16,16,false);
		SDL_Color *pixels=gfx_get_pixels(&t);int differences=0;
		if(reference)for(int j=0;j<t.w*t.h;j++)differences+=memcmp(&reference[j],&pixels[j],4)!=0;
		printf("Identical glyph bitmap pitch%d: raster differences%d\n",bitmaps[i].pitch,differences);
		ok &= !differences;if(!reference)reference=pixels;else free(pixels);gfx_delete_texture(&t);
	}
	free(reference);assert(glGetError()==GL_NO_ERROR);assert(ok && utf8_ok);
	puts("PASS: tight, padded and upward-flow FreeType bitmaps render identical glyph edges");return 0;
}
