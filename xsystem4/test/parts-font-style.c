#define SDL_MAIN_HANDLED
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "system4/ain.h"
#include "system4/string.h"
#include "system4/utfsjis.h"
#include "vm.h"
#include "vm/heap.h"
#include "parts.h"
#include "xsystem4.h"
#include "gfx/private.h"
#include "parts/parts_internal.h"

static SDL_Color *render(int no)
{
	Texture target={0}; gfx_init_texture_rgba(&target,480,100,(SDL_Color){0});
	GLuint fbo=gfx_set_framebuffer(GL_DRAW_FRAMEBUFFER,&target,0,0,480,100);
	struct parts *p=parts_try_get(no); p->sp.render(&p->sp);
	gfx_reset_framebuffer(GL_DRAW_FRAMEBUFFER,fbo);
	SDL_Color *pixels=gfx_get_pixels(&target);gfx_delete_texture(&target);return pixels;
}

static bool compare(float bold, float edge)
{
	int bulk=79100, fields=79101;
	assert(PE_SetFont(bulk,0,24,255,255,255,bold,0,0,0,edge,1));
	assert(PE_SetPartsFontType(fields,0,1)); assert(PE_SetPartsFontSize(fields,24,1));
	assert(PE_SetPartsFontColor(fields,255,255,255,1));
	assert(PE_SetPartsFontBoldWeight(fields,bold,1));
	assert(PE_SetPartsFontEdgeColor(fields,0,0,0,1));
	assert(PE_SetPartsFontEdgeWeight(fields,edge,1));
	struct string *s=cstr_to_string("\xd6\xd0\xce\xc4\xd0\xd4\xc4\xdc\xb2\xe2\xca\xd4 Killer MEN 100");
	for(int no=bulk;no<=fields;no++){
		assert(PE_SetTextCharSpace(no,-3,1));assert(PE_SetText(no,s,1));PE_SetPos(no,16,12);
	}
	free_string(s);PE_Update(0,true);
	SDL_Color *a=render(bulk),*b=render(fields);int different=0;
	for(int i=0;i<480*100;i++)if(memcmp(&a[i],&b[i],4))different++;
	struct parts_text *x=&parts_try_get(bulk)->sprites[0].text,*y=&parts_try_get(fields)->sprites[0].text;
	printf("Actual Parts SetFont vs scalar properties: bold %.2f edge %.2f weights %u/%u width%d/%d pixels different%d\n",
		bold,edge,x->ts.weight,y->ts.weight,x->common.w,y->common.w,different);
	bool same=!different && x->common.w==y->common.w;
	int face,size,r,g,blue,er,eg,eb;float returned_bold,returned_edge;
	PE_GetPartsTextFontProperty(fields,&face,&size,&r,&g,&blue,&returned_bold,&er,&eg,&eb,&returned_edge,1);
	assert(PE_SetFont(fields,face,size,r,g,blue,returned_bold,er,eg,eb,returned_edge,1));
	PE_Update(0,true);SDL_Color *roundtrip=render(fields);
	int restored_differences=0;
	for(int i=0;i<480*100;i++)if(memcmp(&b[i],&roundtrip[i],4))restored_differences++;
	printf("GetFontProperty -> SetFont unchanged style: differing pixels%d\n",restored_differences);
	same &= !restored_differences;free(roundtrip);
	free(a);free(b);PE_ReleaseParts(bulk);PE_ReleaseParts(fields);return same;
}

int main(int argc,char **argv)
{
	assert(argc==2);setvbuf(stdout,NULL,_IONBF,0);SDL_SetMainReady();
	config.game_name="Typography style parity";config.game_dir=".";
	config.view_width=480;config.view_height=100;config.text_x_scale=1;config.proportional_text=true;
	config.font_paths[0]=config.font_paths[1]=argv[1];use_gbk=true;
	struct ain program={.version=14};ain=&program;heap_init();
	gfx_init();gfx_font_init();SDL_HideWindow(sdl.window);PE_Init();
	bool ok=true;
	for(int i=0;i<4;i++)ok=compare((float[]){0.2f,0.4f,0.6f,0.8f}[i],0)&&ok;
	ok=compare(0.6f,2)&&ok; PE_Reset();assert(glGetError()==GL_NO_ERROR);assert(ok);
	puts("PASS: bulk and scalar font APIs produce identical mixed CJK/Latin rasters, including bold widths and outlines");return 0;
}
