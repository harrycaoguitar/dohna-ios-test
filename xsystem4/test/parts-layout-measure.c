#define SDL_MAIN_HANDLED
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "system4/ain.h"
#include "system4/flat.h"
#include "system4/string.h"
#include "vm.h"
#include "vm/heap.h"
#include "vm/page.h"
#include "xsystem4.h"
#include "gfx/private.h"
#include "parts/parts_internal.h"
#ifndef LAYOUT_SOURCE
#define LAYOUT_SOURCE "../src/parts/layoutbox.c"
#endif
#include LAYOUT_SOURCE

static void box(int no,int type,int origin,int align)
{
	PE_SetPos(no,0,0);PE_SetLayoutBoxLayoutType(no,type);
	PE_SetPartsOriginPosMode(no,origin);PE_SetLayoutBoxAlign(no,align);
}

static void panel(int no,int w,int h)
{
	PE_SetPos(no,0,0);PE_SetPanelSize(no,w,h);PE_SetPanelColor(no,80,120,180,255);
}

static Rectangle rect(int no)
{
	struct parts *p=parts_try_get(no);struct parts_common *c=&p->sprites[p->state].common;
	mat4 m;assert(parts_sprite_transform(p,c,m));
	return (Rectangle){lroundf(m[3][0]),lroundf(m[3][1]),c->w,c->h};
}

static void expect_rect(int no,int x,int y,int w,int h)
{
	Rectangle r=rect(no);
	if(r.x!=x||r.y!=y||r.w!=w||r.h!=h)
		printf("Part%d actual[%d,%d,%d,%d] expected[%d,%d,%d,%d]\n",no,r.x,r.y,r.w,r.h,x,y,w,h);
	assert(r.x==x&&r.y==y&&r.w==w&&r.h==h);
}

static SDL_Color *render(int no)
{
	Texture t={0};gfx_init_texture_rgba(&t,160,120,(SDL_Color){0,0,0,0});
	GLuint fbo=gfx_set_framebuffer(GL_DRAW_FRAMEBUFFER,&t,0,0,160,120);
	struct parts *p=parts_try_get(no);parts_sp_render(&p->sp);
	gfx_reset_framebuffer(GL_DRAW_FRAMEBUFFER,fbo);
	SDL_Color *pixels=gfx_get_pixels(&t);gfx_delete_texture(&t);
	assert(glGetError()==GL_NO_ERROR);return pixels;
}

static void check_shop(void)
{
	const int root=6000,inner=6001,currency=6002,price=6003,hidden=6004,clipper=6005;
	box(root,PARTS_LAYOUT_HORIZONTAL,PARTS_ALIGN_BOTTOM_RIGHT,PARTS_ALIGN_BOTTOM_LEFT);
	PE_SetPos(root,95,70);
	box(inner,PARTS_LAYOUT_HORIZONTAL,PARTS_ALIGN_BOTTOM_LEFT,PARTS_ALIGN_BOTTOM_LEFT);
	PE_SetParentPartsNumber(inner,root);
	PE_SetPos(currency,0,0);PE_SetFont(currency,0,19,255,255,255,0,0,0,0,0,1);
	struct string *symbol=make_string("$",1);PE_SetText(currency,symbol,1);free_string(symbol);
	PE_SetParentPartsNumber(currency,inner);
	PE_SetPos(price,0,0);PE_SetNumeralShowType(price,2,1);
	PE_SetNumeralFont(price,0,24,255,255,255,0,0,0,0,0,1);PE_SetNumeralSpace(price,-4,1);
	PE_SetNumeralNumber(price,400,1);PE_SetParentPartsNumber(price,inner);
	PE_UpdateComponent(0);
	Rectangle r=rect(price);
	printf("Shop price400 rect[%d,%d,%d,%d], anchored right95\n",r.x,r.y,r.w,r.h);
	assert(r.x+r.w==95);
	assert(rect(currency).x+rect(currency).w==r.x);
	assert(!PE_IsCursorIn(root,94,69,1)); // measured containers acquire no invisible hitbox
	panel(hidden,500,500);PE_SetParentPartsNumber(hidden,root);PE_SetShow(hidden,false);PE_UpdateComponent(0);
	r=rect(price);assert(r.x+r.w==95);
	panel(clipper,100,120);PE_SetPos(clipper,0,0);
	SDL_Color *unclipped=render(price);
	PE_SetPartsAlphaClipperPartsNumber(root,clipper);PE_UpdateComponent(0);
	SDL_Color *clipped=render(price);
	assert(!memcmp(unclipped,clipped,160*120*sizeof(*clipped)));
	free(unclipped);free(clipped);
	const int prices[]={400,1200,4400,28000};
	for(int i=0;i<4;i++) {
		PE_SetNumeralNumber(price,prices[i],1);PE_UpdateComponent(0);
		r=rect(price);printf("Dynamic price%d rect[%d,%d,%d,%d]\n",prices[i],r.x,r.y,r.w,r.h);assert(r.x+r.w==95);
	}
	struct page *saved=NULL,*back=NULL;
	assert(PE_Save(&saved)&&PE_SaveBackScene(&back));
	PE_SetPos(root,120,80);PE_SetNumeralNumber(price,1,1);
	assert(PE_Load(&saved));PE_UpdateComponent(0);
	r=rect(price);assert(r.x+r.w==95);
	assert(PE_LoadBackScene(&back));
	struct parts *bp=parts_back_scene_get(price);assert(bp);
	mat4 m;assert(parts_sprite_transform(bp,&bp->sprites[0].common,m));
	assert(lroundf(m[3][0])+bp->sprites[0].common.w==95);
	assert(bp->sprites[0].num.num==28000);
	PE_ClearBackScene();free_page(back);free_page(saved);
	PE_ReleaseAllParts();
	puts("PASS: nested shop prices400/1200/4400/28000 stay right-anchored inside the alpha clipper through dynamic text width, Save/Load and BackScene");
}

static void check_alignments(void)
{
	for(int vertical=0;vertical<2;vertical++)for(int align=1;align<=9;align++) {
		box(6100,vertical?PARTS_LAYOUT_VERTICAL:PARTS_LAYOUT_HORIZONTAL,PARTS_ALIGN_CENTER,align);
		PE_SetPos(6100,60,60);PE_set_layoutbox_padding(6100,7,8,5,6);
		for(int i=0;i<2;i++) {
			panel(6101+i,4,6);PE_SetPartsOriginPosMode(6101+i,i?PARTS_ALIGN_BOTTOM_RIGHT:PARTS_ALIGN_TOP_LEFT);
			PE_SetComponentMargin(6101+i,3,4,1,2);PE_SetParentPartsNumber(6101+i,6100);
		}
		PE_UpdateComponent(0);
		bool right=align%3==0,bottom=align>=7;
		for(int i=0;i<2;i++) {
			int x=vertical?57:(right?61-7*i:54+7*i);
			int y=vertical?(bottom?63-13*i:50+13*i):56;
			expect_rect(6101+i,x,y,4,6);
		}
		PE_ReleaseAllParts();
	}
	puts("PASS: horizontal and vertical layout honor all nine alignments, asymmetric padding/margins and mixed incoming child origins");
}

static void check_nested_and_wrapped(void)
{
	box(6200,PARTS_LAYOUT_HORIZONTAL,PARTS_ALIGN_TOP_LEFT,PARTS_ALIGN_TOP_LEFT);
	box(6201,PARTS_LAYOUT_VERTICAL,PARTS_ALIGN_TOP_LEFT,PARTS_ALIGN_TOP_LEFT);
	PE_SetParentPartsNumber(6201,6200);PE_set_layoutbox_padding(6201,2,3,4,5);
	panel(6202,6,7);panel(6203,9,11);PE_SetParentPartsNumber(6202,6201);PE_SetParentPartsNumber(6203,6201);
	panel(6204,3,4);PE_SetParentPartsNumber(6204,6200);PE_UpdateComponent(0);
	expect_rect(6202,4,2,6,7);expect_rect(6203,4,9,9,11);expect_rect(6204,18,0,3,4);
	PE_SetShow(6203,false);PE_UpdateComponent(0);expect_rect(6204,15,0,3,4);
	PE_SetShow(6201,false);PE_UpdateComponent(0);expect_rect(6204,0,0,3,4);
	PE_SetShow(6201,true);PE_UpdateComponent(0);expect_rect(6204,15,0,3,4);
	PE_set_layoutbox_padding(6201,2,3,7,5);PE_UpdateComponent(0);expect_rect(6204,18,0,3,4);
	PE_ReleaseParts(6202);PE_UpdateComponent(0);expect_rect(6204,12,0,3,4);
	PE_ReleaseAllParts();
	for(int vertical=0;vertical<2;vertical++) {
		box(6300,vertical?PARTS_LAYOUT_VERTICAL:PARTS_LAYOUT_HORIZONTAL,PARTS_ALIGN_BOTTOM_RIGHT,PARTS_ALIGN_BOTTOM_RIGHT);
		PE_SetPos(6300,60,60);PE_SetLayoutBoxReturn(6300,true,vertical?12:8);
		for(int i=0;i<3;i++){panel(6301+i,4,6);PE_SetParentPartsNumber(6301+i,6300);}
		PE_UpdateComponent(0);
		expect_rect(6301,56,54,4,6);
		expect_rect(6302,vertical?56:52,vertical?48:54,4,6);
		expect_rect(6303,vertical?52:56,vertical?54:48,4,6);
		PE_ReleaseAllParts();
	}
	puts("PASS: mixed-axis nested measurements react in one update to hidden children, and wrapped rows/columns retain bottom/right anchoring");
}

static void check_part_types(void)
{
	box(6400,PARTS_LAYOUT_HORIZONTAL,PARTS_ALIGN_TOP_LEFT,PARTS_ALIGN_TOP_LEFT);
	struct parts *flat_part=parts_get(6401);
	struct parts_flat *flat=parts_get_flat(flat_part,0);
	struct flat definition={0};definition.hdr.width=9;definition.hdr.height=11;
	flat->flat=&definition;flat->common.w=128;flat->common.h=128;
	PE_SetParentPartsNumber(6401,6400);
	PE_SetPos(6402,0,0);PE_SetFont(6402,0,12,255,255,255,0,0,0,0,0,1);
	struct string *text=make_string("AB",2);PE_SetText(6402,text,1);free_string(text);
	PE_SetParentPartsNumber(6402,6400);
	PE_SetPos(6403,0,0);PE_SetNumeralShowType(6403,2,1);
	PE_SetNumeralFont(6403,0,12,255,255,255,0,0,0,0,0,1);PE_SetNumeralNumber(6403,123,1);
	PE_SetParentPartsNumber(6403,6400);PE_UpdateComponent(0);
	Rectangle a=rect(6402),b=rect(6403);assert(a.x==9 && b.x==9+a.w);
	PE_SetPartsOriginPosMode(6400,PARTS_ALIGN_TOP_RIGHT);PE_UpdateComponent(0);
	b=rect(6403);assert(b.x+b.w==0);
	flat->flat=NULL;PE_ReleaseAllParts();
	puts("PASS: Flat header sizes, rendered text and numeral extents coexist without changing incoming sprite bounds or creating layout hitboxes");
}

int main(void)
{
	setvbuf(stdout,NULL,_IONBF,0);SDL_SetMainReady();
	struct ain program={.version=14,.minor_version=1};ain=&program;heap_init();
	config.game_name="Nested layout regression";config.game_dir=".";
	config.view_width=160;config.view_height=120;config.text_x_scale=1;config.proportional_text=true;
	config.font_paths[0]="C:/Windows/Fonts/arial.ttf";config.font_paths[1]="C:/Windows/Fonts/arial.ttf";
	gfx_init();gfx_font_init();SDL_HideWindow(sdl.window);while(glGetError()!=GL_NO_ERROR){}
	PE_enable_multi_controller();PE_Init();
	check_shop();check_alignments();check_nested_and_wrapped();check_part_types();
	assert(glGetError()==GL_NO_ERROR);return 0;
}
