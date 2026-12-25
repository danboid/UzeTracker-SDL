/*
 *  UzeTracker SDL - window, keyboard, mouse, audio device and main loop
 *  Builds with SDL 3 (UZT_SDL3 defined) or SDL 2.
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 3 of the License, or
 *  (at your option) any later version.
 */
#ifdef UZT_SDL3
	#include <SDL3/SDL.h>
	#include <SDL3/SDL_main.h>
#else
	#include <SDL.h>
#endif
#include "../core/tracker.h"
#include "font.h"
#include <stdio.h>
#include <stdlib.h>

#ifdef _WIN32
	#define WIN32_LEAN_AND_MEAN
	#include <windows.h>
#endif

#ifdef __MSDOS__
	#include <signal.h>
	#include <dpmi.h>
	#include <go32.h>
	#include <sys/exceptn.h>
	#include "mpu401.h"
#endif

#define W 640
#define H 480

/*---------------------------------------------------------------------------
 * SDL 2 / SDL 3 differences
 *-------------------------------------------------------------------------*/
#ifdef UZT_SDL3
	typedef SDL_Mutex mutex_t;
	#define INIT_OK(x)       (x)
	#define EV_QUIT          SDL_EVENT_QUIT
	#define EV_KEYDOWN       SDL_EVENT_KEY_DOWN
	#define EV_KEYUP         SDL_EVENT_KEY_UP
	#define EV_TEXT          SDL_EVENT_TEXT_INPUT
	#define EV_MOTION        SDL_EVENT_MOUSE_MOTION
	#define EV_BUTTON        SDL_EVENT_MOUSE_BUTTON_DOWN
	#define EV_WHEEL         SDL_EVENT_MOUSE_WHEEL
	#define EV_DROP          SDL_EVENT_DROP_FILE
	#define EV_USER          SDL_EVENT_USER
	#define KEY_SCAN(e)      ((e)->key.scancode)
	#define KEY_SYM(e)       ((e)->key.key)
#else
	typedef SDL_mutex mutex_t;
	#define INIT_OK(x)       ((x)==0)
	#define EV_QUIT          SDL_QUIT
	#define EV_KEYDOWN       SDL_KEYDOWN
	#define EV_KEYUP         SDL_KEYUP
	#define EV_TEXT          SDL_TEXTINPUT
	#define EV_MOTION        SDL_MOUSEMOTION
	#define EV_BUTTON        SDL_MOUSEBUTTONDOWN
	#define EV_WHEEL         SDL_MOUSEWHEEL
	#define EV_DROP          SDL_DROPFILE
	#define EV_USER          SDL_USEREVENT
	#define KEY_SCAN(e)      ((e)->key.keysym.scancode)
	#define KEY_SYM(e)       ((e)->key.keysym.sym)
#endif

static SDL_Window* win;
#ifndef __MSDOS__
static SDL_Renderer* ren;
static SDL_Texture* tex;
#endif
static mutex_t* lock;
static bool fullscreen, text_mode;

/* options */
#ifdef __MSDOS__
static int  opt_rate=20000, opt_buffer=0;    /* one that old Sound Blasters can time exactly */
#else
static int  opt_rate=48000, opt_buffer=0;
#endif
static bool opt_8bit, opt_soft;

u8 mouse_x, mouse_y;
static u8 mouse_down;             /* buttons pressed since the last mouse_update() */
static char* dropped;

void plat_lock(void){ SDL_LockMutex(lock); }
void plat_unlock(void){ SDL_UnlockMutex(lock); }
uint32_t plat_ticks(void){ return (uint32_t)SDL_GetTicks(); }

static volatile bool events_on;
void plat_wake(void){
	if(!events_on) return;
	SDL_Event e;
	SDL_zero(e);
	e.type=EV_USER;
	SDL_PushEvent(&e);
}

#ifdef __MSDOS__
/*---------------------------------------------------------------------------
 * Video for DOS: a VESA 640x480 mode with 256 colours. The palette is the
 * Uzebox's, so a pixel is just the console's colour byte.
 *-------------------------------------------------------------------------*/
static struct { float x,y,w,h; } view={0,0,W,H};
static float dens_x=1, dens_y=1;
static u8 shown[SCR_W*SCR_H];
static u32 shown_col[SCR_H];
static bool redraw_all=true, mouse_seen;

static void layout(void){ redraw_all=true; }

static void present(void){
	SDL_Rect dirty[SCR_H]; int n=0;
	SDL_Surface* sf=SDL_GetWindowSurface(win);
	if(!sf) return;
	int ptr=mouse_seen?mouse_y*SCR_W+mouse_x:-1;
	for(int y=0;y<SCR_H;y++){
		u32 col=ui_row_colors(y);
		bool all=redraw_all || col!=shown_col[y];
		int x0=SCR_W, x1=-1;
		for(int x=0;x<SCR_W;x++){
			int i=y*SCR_W+x;
			u8 c=vram[i]^(i==ptr?INV:0);
			if(!all && c==shown[i]) continue;
			shown[i]=c;
			const unsigned char* g=font8[c&0x7f];
			u8 fg=(u8)(c&INV?col>>8:col), bg=(u8)(c&INV?col:col>>8);
			for(int r=0;r<8;r++){
				u8* p=(u8*)sf->pixels+(y*16+r*2)*sf->pitch+x*8, bits=g[r];
				for(int k=0;k<8;k++) p[k]=bits&(0x80>>k)?fg:bg;
				memcpy(p+sf->pitch,p,8);
			}
			if(x<x0) x0=x;
			x1=x;
		}
		shown_col[y]=col;
		if(x1<0) continue;
		if(n && dirty[n-1].y+dirty[n-1].h==y*16 && dirty[n-1].x==x0*8 && dirty[n-1].w==(x1-x0+1)*8) dirty[n-1].h+=16;
		else{ SDL_Rect d={x0*8,y*16,(x1-x0+1)*8,16}; dirty[n++]=d; }
	}
	if(!n) return;
	redraw_all=false;
	SDL_UpdateWindowSurfaceRects(win,dirty,n);
}

bool plat_is_fullscreen(void){ return true; }
void plat_set_fullscreen(bool on){ (void)on; }
void plat_step_scale(int dir){ (void)dir; }
void plat_scale_name(char* out,size_t n){ snprintf(out,n,"640x480"); }
static int cfg_scale;

static bool video_init(void){
	int n=0;
	const SDL_DisplayMode* mode=NULL;
	SDL_DisplayMode** m=SDL_GetFullscreenDisplayModes(SDL_GetPrimaryDisplay(),&n);
	for(int i=0;m && i<n;i++) if(m[i]->w==W && m[i]->h==H && m[i]->format==SDL_PIXELFORMAT_INDEX8) mode=m[i];
	if(!mode){ SDL_SetError("no 640x480 mode with 256 colours: a VESA 1.2 BIOS or driver (such as UniVBE) is needed"); return false; }
	win=SDL_CreateWindow("UzeTracker",W,H,SDL_WINDOW_HIDDEN);
	if(!win || !SDL_SetWindowFullscreenMode(win,mode) || !SDL_SetWindowFullscreen(win,true)) return false;
	SDL_ShowWindow(win);
	SDL_SyncWindow(win);
	SDL_HideCursor();                         /* the pointer is an inverted character */
	SDL_free(m);
	SDL_Surface* sf=SDL_GetWindowSurface(win);
	if(!sf) return false;
	if(sf->format!=SDL_PIXELFORMAT_INDEX8 || sf->w!=W || sf->h!=H){ SDL_SetError("the video mode could not be set"); return false; }
	SDL_Color c[256];
	for(int i=0;i<256;i++){
		c[i].r=(u8)((i&7)*255/7); c[i].g=(u8)(((i>>3)&7)*255/7); c[i].b=(u8)((i>>6)*255/3); c[i].a=255;
	}
	SDL_Palette* pal=SDL_GetSurfacePalette(sf);
	if(!pal) pal=SDL_CreateSurfacePalette(sf);
	return pal && SDL_SetPaletteColors(pal,c,0,256);
}

/* keep DOS and the C library from reacting to Ctrl+C (copy) and Ctrl+Break */
static void dos_init(void){
	signal(SIGINT,SIG_IGN);
	signal(SIGQUIT,SIG_IGN);
	__djgpp_set_ctrl_c(0);
	_go32_want_ctrl_break(1);
	/* SDL's messages would be printed across the graphics screen */
	SDL_SetLogPriorities(SDL_LOG_PRIORITY_CRITICAL);
}

#else
/*---------------------------------------------------------------------------
 * Video: 80x30 characters of 8x16 into a 640x480 texture
 *-------------------------------------------------------------------------*/
static uint32_t pix[W*H];
static u8 shown[SCR_W*SCR_H];
static u32 shown_col[SCR_H];
static bool redraw_all=true;
static struct { float x,y,w,h; } view;       /* where the picture is in the window (pixels) */
static float dens_x=1, dens_y=1;             /* pixels per mouse unit */

/* BBGGGRRR as the Uzebox's DAC puts it out */
static uint32_t rgb(u8 c){
	uint32_t r=(c&7)*255/7, g=((c>>3)&7)*255/7, b=(c>>6)*255/3;
	return 0xff000000u|(r<<16)|(g<<8)|b;
}

/* interface size in percent of 640x480; 0 = automatic */
static const int scales[]={0,100,125,150,175,200,225,250,300,350,400,500,600,800};
#define N_SCALES ((int)(sizeof(scales)/sizeof(scales[0])))
static int cfg_scale;
static SDL_Texture* big;                     /* whole multiple of the picture, for sharp in-between sizes */
static int big_k;

static void set_filter(SDL_Texture* t,bool linear){
#ifdef UZT_SDL3
	SDL_SetTextureScaleMode(t,linear?SDL_SCALEMODE_LINEAR:SDL_SCALEMODE_NEAREST);
#elif SDL_VERSION_ATLEAST(2,0,12)
	SDL_SetTextureScaleMode(t,linear?SDL_ScaleModeLinear:SDL_ScaleModeNearest);
#else
	(void)t; (void)linear;
#endif
}

static void copy(SDL_Texture* t,bool to_view){
#ifdef UZT_SDL3
	SDL_FRect d={view.x,view.y,view.w,view.h};
	SDL_RenderTexture(ren,t,NULL,to_view?&d:NULL);
#else
	SDL_Rect d={(int)view.x,(int)view.y,(int)view.w,(int)view.h};
	SDL_RenderCopy(ren,t,NULL,to_view?&d:NULL);
#endif
}

static void layout(void){
	int w=W, h=H, ww=W, wh=H;
#ifdef UZT_SDL3
	SDL_GetCurrentRenderOutputSize(ren,&w,&h);
#else
	SDL_GetRendererOutputSize(ren,&w,&h);
#endif
	SDL_GetWindowSize(win,&ww,&wh);
	if(ww>0 && wh>0){ dens_x=(float)w/ww; dens_y=(float)h/wh; }
	float s=(float)w/W, t=(float)h/H;
	if(t<s) s=t;
	/* a window is as large as the scale says (or as the user drags it): fill it.
	   On a full screen the scale sets the size of the picture. */
	if(fullscreen && cfg_scale && s>cfg_scale/100.f*dens_x) s=cfg_scale/100.f*dens_x;
	view.w=(float)(int)(W*s+0.5f); view.h=(float)(int)(H*s+0.5f);
	view.x=(float)(int)((w-view.w)/2); view.y=(float)(int)((h-view.h)/2);

	/* in-between sizes: enlarge to the next whole multiple first, then shrink
	   that smoothly. Letters keep even strokes without getting blurred. */
	int k = view.w==W*(int)s && view.h==H*(int)s ? 0 : (int)s+1;
	if(k>8) k=8;
	if(k!=big_k){
		if(big) SDL_DestroyTexture(big);
		big=k?SDL_CreateTexture(ren,SDL_PIXELFORMAT_ARGB8888,SDL_TEXTUREACCESS_TARGET,W*k,H*k):NULL;
		big_k=k;
		if(big) set_filter(big,true);
	}
	set_filter(tex,k && !big);
	redraw_all=true;
}

/* the area a window can have on its display, in window units */
static SDL_Rect usable(void){
	SDL_Rect a={0,0,W,H};
#ifdef UZT_SDL3
	SDL_DisplayID d=win?SDL_GetDisplayForWindow(win):SDL_GetPrimaryDisplay();
	if(fullscreen) SDL_GetDisplayBounds(d,&a); else SDL_GetDisplayUsableBounds(d,&a);
#else
	int d=win?SDL_GetWindowDisplayIndex(win):0;
	if(fullscreen) SDL_GetDisplayBounds(d,&a); else SDL_GetDisplayUsableBounds(d,&a);
#endif
	return a;
}

/* window size in percent: the chosen scale, or automatically the largest whole
   multiple that leaves some of the desktop visible */
static int window_scale(void){
	SDL_Rect a=usable();
	if(cfg_scale) return cfg_scale;
	int s=1;
	while(s<8 && (s+1)*W<=a.w*9/10 && (s+1)*H<=a.h*9/10) s++;
	return s*100;
}

static void apply_scale(void){
	if(!win) return;
	if(!fullscreen){
		int s=window_scale();
		SDL_RestoreWindow(win);                 /* a maximised window can't be resized */
		SDL_SetWindowSize(win,W*s/100,H*s/100);
		SDL_SetWindowPosition(win,SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED);
	}
	layout();
}

void plat_step_scale(int dir){
	SDL_Rect a=usable();
	int i=0;
	for(int k=0;k<N_SCALES;k++) if(scales[k]<=cfg_scale) i=k;
	for(int n=0;n<N_SCALES;n++){
		i=(i+dir+N_SCALES)%N_SCALES;
		if(scales[i]<=100 || (W*scales[i]/100<=a.w && H*scales[i]/100<=a.h)) break;
	}
	cfg_scale=scales[i];
	apply_scale();
}

void plat_scale_name(char* out,size_t n){
	if(cfg_scale) snprintf(out,n,"%d%% (%dx%d)",cfg_scale,W*cfg_scale/100,H*cfg_scale/100);
	else snprintf(out,n,"AUTO (fits the display)");
}

static void present(void){
	int y0=-1, y1=-1;
	for(int y=0;y<SCR_H;y++){
		u32 col=ui_row_colors(y);
		u8* v=&vram[y*SCR_W], *o=&shown[y*SCR_W];
		bool all=redraw_all || col!=shown_col[y];
		if(!all && !memcmp(v,o,SCR_W)) continue;
		uint32_t bg=rgb((u8)(col>>8)), fg=rgb((u8)col);
		for(int x=0;x<SCR_W;x++){
			if(!all && v[x]==o[x]) continue;
			o[x]=v[x];
			const unsigned char* g=font8[v[x]&0x7f];
			uint32_t f=v[x]&INV?bg:fg, b=v[x]&INV?fg:bg;
			for(int r=0;r<16;r++){
				uint32_t* p=&pix[(y*16+r)*W+x*8];
				u8 bits=g[r>>1];
				for(int k=0;k<8;k++) p[k]=bits&(0x80>>k)?f:b;
			}
		}
		shown_col[y]=col;
		if(y0<0) y0=y;
		y1=y;
	}
	if(y0<0) return;
	redraw_all=false;
	SDL_Rect r={0,y0*16,W,(y1-y0+1)*16};
	SDL_UpdateTexture(tex,&r,&pix[y0*16*W],W*4);
	if(big){
		SDL_SetRenderTarget(ren,big);
		copy(tex,false);
		SDL_SetRenderTarget(ren,NULL);
	}
	SDL_SetRenderDrawColor(ren,0,0,0,255);
	SDL_RenderClear(ren);
	copy(big?big:tex,true);
	SDL_RenderPresent(ren);
}

bool plat_is_fullscreen(void){ return fullscreen; }
void plat_set_fullscreen(bool on){
	fullscreen=on;
	if(!win) return;
#ifdef UZT_SDL3
	SDL_SetWindowFullscreen(win,on);
#else
	SDL_SetWindowFullscreen(win,on?SDL_WINDOW_FULLSCREEN_DESKTOP:0);
#endif
	apply_scale();
}

static bool video_init(void){
	int s=window_scale(), w=W*s/100, h=H*s/100;
#if !defined(UZT_SDL3) && !SDL_VERSION_ATLEAST(2,0,12)
	SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY,"nearest");
#endif
#ifdef UZT_SDL3
	win=SDL_CreateWindow("UzeTracker",w,h,SDL_WINDOW_RESIZABLE|SDL_WINDOW_HIGH_PIXEL_DENSITY|(fullscreen?SDL_WINDOW_FULLSCREEN:0));
	if(!win) return false;
	ren=SDL_CreateRenderer(win,opt_soft?SDL_SOFTWARE_RENDERER:NULL);
	if(!ren) ren=SDL_CreateRenderer(win,SDL_SOFTWARE_RENDERER);
#else
	win=SDL_CreateWindow("UzeTracker",SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED,w,h,
		SDL_WINDOW_RESIZABLE|SDL_WINDOW_ALLOW_HIGHDPI|(fullscreen?SDL_WINDOW_FULLSCREEN_DESKTOP:0));
	if(!win) return false;
	ren=SDL_CreateRenderer(win,-1,opt_soft?SDL_RENDERER_SOFTWARE:0);
	if(!ren) ren=SDL_CreateRenderer(win,-1,SDL_RENDERER_SOFTWARE);
	SDL_StopTextInput();              /* SDL 2 starts with it on */
#endif
	if(!ren) return false;
	SDL_SetWindowMinimumSize(win,320,240);
	tex=SDL_CreateTexture(ren,SDL_PIXELFORMAT_ARGB8888,SDL_TEXTUREACCESS_STREAMING,W,H);
	if(!tex) return false;
	layout();
	return true;
}

#endif /* !__MSDOS__ */

/*---------------------------------------------------------------------------
 * Keyboard and mouse
 *-------------------------------------------------------------------------*/
static const struct { SDL_Scancode s; u8 k; } keymap[]={
	{SDL_SCANCODE_ESCAPE,K_ESC},{SDL_SCANCODE_F1,K_F1},{SDL_SCANCODE_F2,K_F2},{SDL_SCANCODE_F3,K_F3},
	{SDL_SCANCODE_F4,K_F4},{SDL_SCANCODE_F5,K_F5},{SDL_SCANCODE_F6,K_F6},{SDL_SCANCODE_F7,K_F7},
	{SDL_SCANCODE_F8,K_F8},{SDL_SCANCODE_F9,K_F9},{SDL_SCANCODE_F10,K_F10},
	{SDL_SCANCODE_BACKSPACE,K_BKSP},{SDL_SCANCODE_TAB,K_TAB},{SDL_SCANCODE_RETURN,K_ENTER},{SDL_SCANCODE_SPACE,K_SPACE},
	{SDL_SCANCODE_LSHIFT,K_LSHIFT},{SDL_SCANCODE_RSHIFT,K_RSHIFT},{SDL_SCANCODE_LCTRL,K_LCTRL},{SDL_SCANCODE_RCTRL,K_RCTRL},
	{SDL_SCANCODE_LALT,K_LALT},{SDL_SCANCODE_RALT,K_RALT},
	/* no Right Ctrl on most laptops: Right Cmd (Mac) or the Menu key play the pattern too */
	{SDL_SCANCODE_RGUI,K_RCTRL},{SDL_SCANCODE_APPLICATION,K_RCTRL},
	{SDL_SCANCODE_GRAVE,K_BQUOTE},{SDL_SCANCODE_MINUS,K_MINUS},{SDL_SCANCODE_EQUALS,K_EQUAL},
	{SDL_SCANCODE_BACKSLASH,K_BSLASH},{SDL_SCANCODE_NONUSHASH,K_BSLASH},{SDL_SCANCODE_NONUSBACKSLASH,K_BSLASH},
	{SDL_SCANCODE_APOSTROPHE,K_QUOTE},{SDL_SCANCODE_COMMA,K_COMMA},{SDL_SCANCODE_PERIOD,K_PERIOD},
	{SDL_SCANCODE_SEMICOLON,K_SEMI},{SDL_SCANCODE_SLASH,K_SLASH},{SDL_SCANCODE_LEFTBRACKET,K_LBRACK},{SDL_SCANCODE_RIGHTBRACKET,K_RBRACK},
	{SDL_SCANCODE_1,K_1},{SDL_SCANCODE_2,K_2},{SDL_SCANCODE_3,K_3},{SDL_SCANCODE_4,K_4},{SDL_SCANCODE_5,K_5},
	{SDL_SCANCODE_6,K_6},{SDL_SCANCODE_7,K_7},{SDL_SCANCODE_8,K_8},{SDL_SCANCODE_9,K_9},{SDL_SCANCODE_0,K_0},
	{SDL_SCANCODE_KP_0,K_KP0},{SDL_SCANCODE_KP_1,K_KP1},{SDL_SCANCODE_KP_2,K_KP2},{SDL_SCANCODE_KP_3,K_KP3},
	{SDL_SCANCODE_KP_4,K_KP4},{SDL_SCANCODE_KP_5,K_KP5},{SDL_SCANCODE_KP_6,K_KP6},{SDL_SCANCODE_KP_7,K_KP7},
	{SDL_SCANCODE_KP_8,K_KP8},{SDL_SCANCODE_KP_9,K_KP9},{SDL_SCANCODE_KP_PERIOD,K_KPDOT},{SDL_SCANCODE_KP_PLUS,K_KPPLUS},
	{SDL_SCANCODE_KP_MINUS,K_KPMINUS},{SDL_SCANCODE_KP_MULTIPLY,K_KPMUL},{SDL_SCANCODE_KP_DIVIDE,K_KPDIV},
	{SDL_SCANCODE_KP_ENTER,K_KPENTER},{SDL_SCANCODE_NUMLOCKCLEAR,K_NUMLOCK},
	{SDL_SCANCODE_UP,K_UP},{SDL_SCANCODE_DOWN,K_DOWN},{SDL_SCANCODE_LEFT,K_LEFT},{SDL_SCANCODE_RIGHT,K_RIGHT},
	{SDL_SCANCODE_HOME,K_HOME},{SDL_SCANCODE_END,K_END},{SDL_SCANCODE_PAGEUP,K_PGUP},{SDL_SCANCODE_PAGEDOWN,K_PGDN},
	{SDL_SCANCODE_INSERT,K_INS},{SDL_SCANCODE_DELETE,K_DEL},
};
static const u8 letters[26]={K_A,K_B,K_C,K_D,K_E,K_F,K_G,K_H,K_I,K_J,K_K,K_L,K_M,K_N,K_O,K_P,K_Q,K_R,K_S,K_T,K_U,K_V,K_W,K_X,K_Y,K_Z};

static u8 key_of(SDL_Scancode s){
	if(s>=SDL_SCANCODE_A && s<=SDL_SCANCODE_Z) return letters[s-SDL_SCANCODE_A];
	for(size_t i=0;i<sizeof(keymap)/sizeof(keymap[0]);i++) if(keymap[i].s==s) return keymap[i].k;
	return 0;
}

void plat_set_text_input(bool on){
	text_mode=on;
#ifdef UZT_SDL3
	if(!win) return;
	if(on) SDL_StartTextInput(win); else SDL_StopTextInput(win);
#else
	if(on) SDL_StartTextInput(); else SDL_StopTextInput();
#endif
}

static void pointer(float x,float y){
	x=(x*dens_x-view.x)*W/view.w/8;
	y=(y*dens_y-view.y)*H/view.h/16;
	mouse_x = x<0?0 : x>=SCR_W?SCR_W-1 : (u8)x;
	mouse_y = y<0?0 : y>=SCR_H?SCR_H-1 : (u8)y;
}

u8 mouse_update(void){ u8 b=mouse_down; mouse_down=0; return b; }

static void event(const SDL_Event* e){
	switch(e->type){
		case EV_QUIT: quit_request=true; break;
		case EV_KEYDOWN: case EV_KEYUP: {
			bool down=e->type==EV_KEYDOWN, rep=e->key.repeat!=0;
			SDL_Scancode sc=KEY_SCAN(e);
			if(sc==SDL_SCANCODE_F11){ if(down && !rep) plat_set_fullscreen(!fullscreen); redraw|=RD_ALL; break; }
			u8 k=key_of(sc), l=k;
			if(!k) break;
			int sym=(int)KEY_SYM(e);
			if(sym>='A' && sym<='Z') sym+=32;
			if(sym>='a' && sym<='z') l=letters[sym-'a'];
			kbd_event(k,l,down,rep);
			break;
		}
		case EV_TEXT:
			if(text_mode) for(const char* s=e->text.text;*s;s++) if(*s>=32 && *s<127) kbd_text(*s);
			break;
#ifdef __MSDOS__
		case EV_MOTION: if(e->motion.xrel || e->motion.yrel) mouse_seen=true; pointer((float)e->motion.x,(float)e->motion.y); break;
#else
		case EV_MOTION: pointer((float)e->motion.x,(float)e->motion.y); break;
#endif
		case EV_BUTTON:
			pointer((float)e->button.x,(float)e->button.y);
			if(e->button.button==SDL_BUTTON_LEFT) mouse_down|=MB_LEFT;
			if(e->button.button==SDL_BUTTON_RIGHT) mouse_down|=MB_RIGHT;
			break;
		case EV_WHEEL: {
			int n=(int)e->wheel.y;
			for(;n>0;n--) kbd_push_key(K_UP);
			for(;n<0;n++) kbd_push_key(K_DOWN);
			break;
		}
		case EV_DROP:
			SDL_free(dropped);
#ifdef UZT_SDL3
			dropped=e->drop.data?SDL_strdup(e->drop.data):NULL;
#else
			dropped=e->drop.file;
#endif
			break;
#ifdef UZT_SDL3
		case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: case SDL_EVENT_WINDOW_RESIZED: case SDL_EVENT_WINDOW_EXPOSED:
		case SDL_EVENT_RENDER_TARGETS_RESET:
			layout(); break;
#else
		case SDL_WINDOWEVENT:
			if(e->window.event==SDL_WINDOWEVENT_SIZE_CHANGED || e->window.event==SDL_WINDOWEVENT_EXPOSED) layout();
			break;
		case SDL_RENDER_TARGETS_RESET: layout(); break;
#endif
	}
}

/*---------------------------------------------------------------------------
 * Audio: mono, 16 or 8 bit
 *-------------------------------------------------------------------------*/
static bool audio_ok;
static double null_time;       /* no sound device: keep the sequencer running by the clock */

static void render_audio(uint8_t* out,int bytes){
#ifdef __MSDOS__
	rtm_poll();                               /* a port without an interrupt */
#endif
	float f[512];
	int size=opt_8bit?1:2, n=bytes/size;
	while(n>0){
		int c=n>512?512:n;
		snd_render(f,c);
		for(int i=0;i<c;i++){
			int v=(int)(f[i]*(opt_8bit?128:32768));
			if(opt_8bit) *out++=(uint8_t)((v<-128?-128:v>127?127:v)+128);
			else{ int16_t s=(int16_t)(v<-32768?-32768:v>32767?32767:v); memcpy(out,&s,2); out+=2; }
		}
		n-=c;
	}
}

#ifdef UZT_SDL3
static SDL_AudioStream* stream;
static void SDLCALL audio_cb(void* u,SDL_AudioStream* s,int need,int total){
	(void)u; (void)total;
	uint8_t b[1024];
	while(need>0){
		int n=need>(int)sizeof(b)?(int)sizeof(b):(need+1)&~1;
		render_audio(b,n);
		SDL_PutAudioStreamData(s,b,n);
		need-=n;
	}
}
static void audio_init(void){
	char t[16];
	snprintf(t,sizeof(t),"%d",opt_buffer);
	SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES,t);
	SDL_AudioSpec spec={opt_8bit?SDL_AUDIO_U8:SDL_AUDIO_S16,1,opt_rate};
	stream=SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,&spec,audio_cb,NULL);
	/* SDL uses the first sound system that answers, even one without outputs: with
	   PipeWire running only for screen sharing it never gets to ALSA. Try the others. */
	if(!stream && !SDL_GetHint(SDL_HINT_AUDIO_DRIVER)){
		const char* c=SDL_GetCurrentAudioDriver();
		char first[32];
		snprintf(first,sizeof(first),"%s",c?c:"");
		for(int i=0;!stream && i<SDL_GetNumAudioDrivers();i++){
			const char* n=SDL_GetAudioDriver(i);
			if(!strcmp(n,first) || !strcmp(n,"disk") || !strcmp(n,"dummy")) continue;
			SDL_QuitSubSystem(SDL_INIT_AUDIO);
			SDL_SetHint(SDL_HINT_AUDIO_DRIVER,n);
			if(SDL_InitSubSystem(SDL_INIT_AUDIO))
				stream=SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,&spec,audio_cb,NULL);
		}
	}
	audio_ok=stream!=NULL;
	if(audio_ok) SDL_ResumeAudioStreamDevice(stream);
}
static void audio_quit(void){ if(stream) SDL_DestroyAudioStream(stream); }
#else
static SDL_AudioDeviceID dev;
static void SDLCALL audio_cb(void* u,Uint8* out,int len){ (void)u; render_audio(out,len); }
static void audio_init(void){
	SDL_AudioSpec want, have;
	SDL_zero(want);
	want.freq=opt_rate; want.format=opt_8bit?AUDIO_U8:AUDIO_S16SYS; want.channels=1;
	want.samples=(Uint16)opt_buffer; want.callback=audio_cb;
	dev=SDL_OpenAudioDevice(NULL,0,&want,&have,0);
	audio_ok=dev!=0;
	if(audio_ok) SDL_PauseAudioDevice(dev,0);
}
static void audio_quit(void){ if(dev) SDL_CloseAudioDevice(dev); }
#endif

/* slow machines take a while to render a WAV */
void plat_progress(int percent){
	static uint32_t last;
	char t[40];
	if(!win || plat_ticks()-last<200) return;
	last=plat_ticks();
	if(percent<0) snprintf(t,sizeof(t),"RENDERING WAV...");
	else snprintf(t,sizeof(t),"RENDERING WAV... %d%%",percent);
	ui_status(t);
	present();
}

static void null_audio(void){
	double now=SDL_GetTicks()/1000.0;
	float f[256];
	if(now-null_time>0.5) null_time=now-0.5;
	for(;null_time<now;null_time+=256.0/opt_rate) snd_render(f,256);
}

/*---------------------------------------------------------------------------
 * The core's idea of a frame: called with the lock held
 *-------------------------------------------------------------------------*/
void WaitVsync(int frames){
	if(!win) return;
	SDL_Event e;
	plat_unlock();
	while(frames-->0){
		present();
		rtm_poll();
		if(SDL_WaitEventTimeout(&e,16)){
			do event(&e); while(SDL_PollEvent(&e));
		}
		if(!audio_ok) null_audio();
	}
	plat_lock();
}

/*---------------------------------------------------------------------------
 * Settings
 *-------------------------------------------------------------------------*/
static char ini_path[1024];
static char cfg_in[256], cfg_out[256], cfg_dir[1024];

static void settings_load(void){
#ifdef __MSDOS__
	const char* base=SDL_GetBasePath();       /* next to the program */
	if(!base) return;
	fs_join(ini_path,sizeof(ini_path),base,"uzetrack.ini");
#else
	char* pref=SDL_GetPrefPath("Uzebox","UzeTracker");
	if(!pref) return;
	fs_join(ini_path,sizeof(ini_path),pref,"uzetracker.ini");
	SDL_free(pref);
#endif
	size_t n;
	char* t=fs_exists(ini_path)?(char*)fs_load(ini_path,&n,65536):NULL;
	if(!t) return;
	for(char* l=t;*l;){
		char* e=l+strcspn(l,"\r\n"), *next=e;
		while(*next=='\r'||*next=='\n') next++;
		*e=0;
		char* v=strchr(l,'=');
		if(v){
			*v++=0;
#ifdef __MSDOS__
			if(!strcmp(l,"mpu")) mpu_option(v);
#endif
			if(!strcmp(l,"midi_in")) snprintf(cfg_in,sizeof(cfg_in),"%s",v);
			if(!strcmp(l,"midi_out")) snprintf(cfg_out,sizeof(cfg_out),"%s",v);
			if(!strcmp(l,"folder")) snprintf(cfg_dir,sizeof(cfg_dir),"%s",v);
			if(!strcmp(l,"vsync_mixer")) cfg_vsync_mixer=atoi(v)!=0;
			if(!strcmp(l,"raw")) cfg_raw=atoi(v)!=0;
			if(!strcmp(l,"scale")){ int p=atoi(v); if(p==0 || (p>=50 && p<=800)) cfg_scale=p; }
			if(!strcmp(l,"fullscreen")) fullscreen=atoi(v)!=0;
			if(!strcmp(l,"wav_rate")){ int r=atoi(v); if(r==0 || (r>=8000 && r<=192000)) cfg_wavrate=r; }
		}
		l=next;
	}
	free(t);
}

static void settings_save(void){
	char t[2048];
	if(!ini_path[0]) return;
	int n=snprintf(t,sizeof(t),"midi_in=%s\nmidi_out=%s\nvsync_mixer=%d\nraw=%d\nwav_rate=%d\nfullscreen=%d\nscale=%d\nfolder=%s\n",
		rtm_available()?rtm_in_name():cfg_in,rtm_available()?rtm_out_name():cfg_out,
		cfg_vsync_mixer,cfg_raw,cfg_wavrate,fullscreen,cfg_scale,diskop_dir());
#ifdef __MSDOS__
	char mpu[16];
	mpu_option_text(mpu,sizeof(mpu));
	if(mpu[0] && n>0 && n<(int)sizeof(t)-32) n+=snprintf(t+n,sizeof(t)-n,"mpu=%s\n",mpu);
#endif
	if(n>0 && n<(int)sizeof(t)) fs_save(ini_path,t,(size_t)n);
}

/*---------------------------------------------------------------------------
 * Main
 *-------------------------------------------------------------------------*/
static void usage(void){
	puts("UzeTracker " VERSION_STR " - Uzebox music tracker\n\n"
	"usage: uzetracker [options] [song.uzt | patches.inc | tune.mid | folder]\n\n"
	"  --fullscreen, --window   full screen / window (F11 switches)\n"
	"  --scale PERCENT          interface size: 100 = 640x480, 150, 200 ... 800; 0 = automatic\n"
	"  --software               software rendering (no GPU)\n"
#ifdef __MSDOS__
	"  --rate HZ                audio rate (default 20000)\n"
#else
	"  --rate HZ                audio rate (default 48000)\n"
#endif
	"  --buffer FRAMES          audio buffer size\n"
	"  --8bit                   8 bit mono audio output\n"
	"  --raw                    no resampling filter: least CPU, stepped sound\n"
	"  --mixer inline|vsync     which kernel mixer to emulate\n"
	"  --no-midi                don't open MIDI ports\n"
#ifdef __MSDOS__
	"  --mpu PORT[,IRQ]         MPU-401 address (hex) and IRQ, if BLASTER doesn't say;\n"
	"                           remembered; \"off\" = no MIDI\n"
#endif
	"\n"
	"Convert without opening a window:\n"
	"  --export-wav FILE        write the song as a WAV, up to its loop point\n"
	"  --fade                   ... play on into the loop and fade out\n"
	"  --wav-rate HZ            44100 by default, 0 = the console's 15734 Hz 8 bit samples\n"
	"  --export-inc FILE        write the song for the kernel's music player\n"
	"  --save FILE              write a .uzt, e.g. from an imported .mid");
}

static void status_text(char* out){
	int n=SCR_W;
	for(int i=0;i<SCR_W;i++) out[i]=(char)((vram[STAT_Y*SCR_W+i]&0x7f)+32);
	while(n && out[n-1]==' ') n--;
	out[n]=0;
}

/* conversions report the status line; returns the exit code */
static int report(bool ok){
	char t[SCR_W+1];
	status_text(t);
	fprintf(ok?stdout:stderr,"%s\n",t+(t[0]==' '));
	return ok?0:1;
}

static int convert(const char* in,const char* wav,const char* inc,const char* uzt,const char* extra,bool fade){
	const char* f[2]={in,extra};
	for(int i=0;i<2;i++) if(f[i]){
		if(!fs_exists(f[i])){ fprintf(stderr,"%s: not found\n",f[i]); return 1; }
		last_song_file[0]=0;
		open_any(f[i],false);
		report(true);
	}
	if(!in){ fputs("no song given\n",stderr); return 1; }
	int r=0;
	if(uzt) r|=report(save_song_file(uzt));
	if(inc) r|=report(export_song_file(inc));
	if(wav) r|=report(export_wav_file(wav,fade));
	return r;
}

static int number(const char* opt,const char* v,int lo,int hi){
	char* e; long n=v?strtol(v,&e,10):0;
	if(!v || !*v || *e || n<lo || n>hi){ fprintf(stderr,"%s needs a number from %d to %d\n",opt,lo,hi); exit(2); }
	return (int)n;
}

int main(int argc,char** argv){
	const char *file=NULL, *extra=NULL, *o_wav=NULL, *o_inc=NULL, *o_uzt=NULL;
	bool fade=false, midi=true;

#ifdef _WIN32
	/* a windowed program has no console: use the one it was started from, if any */
	if(!GetStdHandle(STD_OUTPUT_HANDLE) && AttachConsole(ATTACH_PARENT_PROCESS)){
		freopen("CONOUT$","w",stdout);
		freopen("CONOUT$","w",stderr);
	}
#endif
#ifdef __MSDOS__
	dos_init();
#endif
	lock=SDL_CreateMutex();
	settings_load();
	for(int i=1;i<argc;i++){
		const char* a=argv[i], *v=i+1<argc?argv[i+1]:NULL;
		if(a[0]!='-'){ if(!file) file=a; else extra=a; continue; }
		if(!strcmp(a,"--fullscreen")) fullscreen=true;
		else if(!strcmp(a,"--window")) fullscreen=false;
		else if(!strcmp(a,"--software")) opt_soft=true;
		else if(!strcmp(a,"--8bit")) opt_8bit=true;
		else if(!strcmp(a,"--raw")) cfg_raw=true;
		else if(!strcmp(a,"--fade")) fade=true;
		else if(!strcmp(a,"--no-midi")) midi=false;
		else if(!strcmp(a,"--scale")){ cfg_scale=number(a,v,0,800); if(cfg_scale && cfg_scale<10) cfg_scale*=100; if(cfg_scale && cfg_scale<50) cfg_scale=50; i++; }
		else if(!strcmp(a,"--rate")){ opt_rate=number(a,v,8000,192000); i++; }
		else if(!strcmp(a,"--buffer")){ opt_buffer=number(a,v,64,16384); i++; }
		else if(!strcmp(a,"--wav-rate")){ cfg_wavrate=number(a,v,0,192000); if(cfg_wavrate && cfg_wavrate<8000) cfg_wavrate=8000; i++; }
#ifdef __MSDOS__
		else if(!strcmp(a,"--mpu") && v){
			if(!mpu_option(v)){ fprintf(stderr,"--mpu needs a port and maybe an IRQ, such as 330 or 330,9, or \"off\"\n"); return 2; }
			i++;
		}
#endif
		else if(!strcmp(a,"--mixer") && v && (!strcmp(v,"inline")||!strcmp(v,"vsync"))){ cfg_vsync_mixer=v[0]=='v'; i++; }
		else if(!strcmp(a,"--export-wav") && v){ o_wav=v; i++; }
		else if(!strcmp(a,"--export-inc") && v){ o_inc=v; i++; }
		else if(!strcmp(a,"--save") && v){ o_uzt=v; i++; }
		else{
			bool help=!strcmp(a,"--help")||!strcmp(a,"-h");
			if(!help) fprintf(stderr,"unknown or incomplete option: %s\n\n",a);
			usage();
			return help?0:2;
		}
	}
	if(!opt_buffer) opt_buffer=opt_rate>=32000?512:256;

	plat_lock();
	snd_init(opt_rate);
	snd_set_raw(cfg_raw);
	snd_set_mixer(cfg_vsync_mixer?SND_MIX_VSYNC:SND_MIX_INLINE);
	ui_init();
	player_init();
	song_new();
	song_clear_instruments();
	editor_init();
	bool convert_only=o_wav||o_inc||o_uzt;
	if(convert_only || !cfg_dir[0] || !diskop_set_dir(cfg_dir)){
		diskop_set_dir(".");
		/* started from a desktop: the home folder is more useful than / */
		if(!strcmp(diskop_dir(),"/") && getenv("HOME")) diskop_set_dir(getenv("HOME"));
	}
	if(file && fs_exists(file) && !convert_only){
		/* the song's folder is the start folder, its PATCHES.INC the start-up bank */
		char d[1024];
		fs_abspath(file,d,sizeof(d));
		if(!fs_is_dir(d)) fs_parent(d);
		diskop_set_dir(d);
	}
	diskop_autoload();
	song_mark_saved();
	if(convert_only) return convert(file,o_wav,o_inc,o_uzt,extra,fade);

#ifdef UZT_SDL3
	/* else sound mixers list it as "SDL Application", with the volume of any other such program */
	SDL_SetAppMetadata("UzeTracker SDL",NULL,NULL);
#endif
	if(!INIT_OK(SDL_Init(SDL_INIT_VIDEO)) || !video_init()){
		char e[256];
		snprintf(e,sizeof(e),"%s",SDL_GetError());
		SDL_Quit();                               /* on DOS: back to text mode first */
		fprintf(stderr,"can't open a window: %s\n",e);
		return 1;
	}
	events_on=true;
	bool have_audio=INIT_OK(SDL_InitSubSystem(SDL_INIT_AUDIO));
	plat_unlock();
	if(have_audio) audio_init();
	null_time=SDL_GetTicks()/1000.0;
	if(midi) rtm_init(cfg_in,cfg_out);
	plat_lock();
	if(file){
		if(fs_exists(file)) open_any(file,false);
		else ui_status_P(PSTR("FILE NOT FOUND"));
		if(extra) open_any(extra,false);
	}
	if(!audio_ok) ui_status_P(PSTR("NO SOUND DEVICE"));

	kev_t ev;
	u8 pmode=PLAY_STOP;
	int midi_state=-1;
	for(;;){
		editor_draw();
		WaitVsync(1);
		midi_poll();
		for(u8 n=0;n<16 && kbd_get(&ev);n++) if(ev.key) editor_key(&ev);
		u8 pressed=mouse_update();
		if(pressed) editor_mouse(pressed);
		editor_follow();
		if(play_mode!=pmode){ pmode=play_mode; editor_after_stop(); redraw|=RD_PANEL; }
		int ms=rtm_in_open()*1000+rtm_in_count()*100+rtm_out_count()*2+rtm_out_open();
		if(ms!=midi_state){ midi_state=ms; redraw|=RD_PANEL; }
		if(dropped){
			char* f=dropped; dropped=NULL;
			open_any(f,true);
			SDL_free(f);
		}
		if(quit_request){
			quit_request=false;
			player_stop();
			if(!song_modified()) break;
			if(ask_yes_no_P(PSTR("SONG NOT SAVED. QUIT ANYWAY?")) || quit_request) break;
		}
	}
	player_stop();
	plat_unlock();
	events_on=false;
	settings_save();
	if(midi) rtm_quit();                      /* before the audio: on DOS they may share an interrupt */
	audio_quit();
	SDL_DestroyWindow(win);
	SDL_Quit();
	return 0;
}
