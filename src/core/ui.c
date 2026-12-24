/*
 *  UzeTracker - text UI primitives (128 glyphs + inverse video) and song memory
 */
#include "tracker.h"
#include <string.h>

/* Colours are BBGGGRRR */
#define C_BLACK  0x00
#define C_WHITE  0xFF
#define C_BLUE   0x80
#define C_DBLUE  0x40
#define C_GRAY   0x52
#define C_LGRAY  0xA4
#define C_YELLOW 0x3F
#define C_GREEN  0x38
#define C_CYAN   0xF8

u8 vram[SCR_W*SCR_H];    /* character-32, bit 7 = inverse */

static bool cursor_band=true;

/* one entry per colour band */
static const struct { u8 row,bg,fg; } bands[]={
	{0,  C_BLUE,  C_WHITE},   /* title */
	{1,  C_GRAY,  C_WHITE},   /* panel */
	{6,  C_BLACK, C_YELLOW},  /* separator + channel header */
	{PAT_Y0, C_BLACK, C_LGRAY},
	{PAT_CY, C_DBLUE, C_WHITE},
	{PAT_CY+1, C_BLACK, C_LGRAY},
	{HELP_Y, C_BLACK, C_GRAY},
	{STAT_Y, C_GRAY,  C_WHITE},
};

u32 ui_row_colors(u8 y){
	u8 i=sizeof(bands)/sizeof(bands[0])-1;
	while(i && bands[i].row>y) i--;
	if(bands[i].row==PAT_CY && !cursor_band) i--;
	return ((u32)bands[i].bg<<8)|bands[i].fg;
}

void ui_init(void){
	memset(vram,0,sizeof(vram));
}

void ui_cursor_band(bool on){
	cursor_band=on;
}

void ui_putc(u8 x,u8 y,u8 c,u8 inv){
	if(x>=SCR_W || y>=SCR_H) return;
	if(c<32 || c>=160) c=' ';
	vram[y*SCR_W+x]=(u8)(c-32)|inv;
}

u8 ui_puts(u8 x,u8 y,const char* s,u8 inv){
	char c;
	while((c=*s++)!=0 && x<SCR_W) ui_putc(x++,y,c,inv);
	return x;
}

u8 ui_puts_P(u8 x,u8 y,const char* s,u8 inv){
	char c;
	while((c=pgm_read_byte(s++))!=0 && x<SCR_W) ui_putc(x++,y,c,inv);
	return x;
}

void ui_inst_name(u8 x,u8 y,u8 i){
	char nm[INST_NAMELEN];
	sr_read(inst_addr(i)+INST_NAME,nm,INST_NAMELEN);
	ui_putsn(x,y,nm,INST_NAMELEN,0);
}

void ui_putsn(u8 x,u8 y,const char* s,u8 n,u8 inv){
	while(n--){
		char c=*s;
		if(c) s++; else c=' ';
		ui_putc(x++,y,c,inv);
	}
}

const char hexd[] PROGMEM = "0123456789ABCDEF";

void ui_hex2(u8 x,u8 y,u8 v,u8 inv){
	ui_putc(x,y,pgm_read_byte(&hexd[v>>4]),inv);
	ui_putc(x+1,y,pgm_read_byte(&hexd[v&15]),inv);
}

void ui_dec(u8 x,u8 y,u16 v,u8 digits,u8 inv){
	x+=digits;
	while(digits--){
		ui_putc(--x,y,'0'+(v%10),inv);
		v/=10;
	}
}

void ui_sdec(u8 x,u8 y,s8 v,u8 inv){
	char b[5]; u8 n=0; u16 a = v<0 ? -(s16)v : v;
	b[4]=0;
	for(s8 i=3;i>=0;i--){
		if(a || i==3){ b[i]='0'+a%10; a/=10; n=i; }
		else b[i]=' ';
	}
	if(v<0) b[n-1]='-';
	ui_puts(x,y,b,inv);
}

void ui_fill(u8 x,u8 y,u8 w,u8 c,u8 inv){
	while(w--) ui_putc(x++,y,c,inv);
}

void ui_invert(u8 x,u8 y,u8 w){
	u8* p=&vram[y*SCR_W+x];
	while(w--) *p++^=0x80;
}

void ui_clear_rows(u8 y,u8 n){
	memset(&vram[y*SCR_W],0,n*SCR_W);
}

void ui_status_P(const char* s){
	ui_clear_rows(STAT_Y,1);
	ui_puts_P(1,STAT_Y,s,0);
}

void ui_status(const char* s){
	ui_clear_rows(STAT_Y,1);
	ui_puts(1,STAT_Y,s,0);
}

/*---------------------------------------------------------------------------
 * Song memory
 *-------------------------------------------------------------------------*/
static u8 mem[MEM_SIZE];

/* n bytes at a, cut at the end of the memory */
static u32 room(u32 a,u32 n){ return a>=MEM_SIZE?0:n>MEM_SIZE-a?MEM_SIZE-a:n; }

u8   sr_rd(u32 a){ return a<MEM_SIZE?mem[a]:0; }
void sr_wr(u32 a,u8 v){ if(a<MEM_SIZE) mem[a]=v; }
void sr_read(u32 a,void* d,u16 n){ u32 k=room(a,n); memcpy(d,mem+a,k); memset((u8*)d+k,0,n-k); }
void sr_write(u32 a,const void* s,u16 n){ memcpy(mem+a,s,room(a,n)); }
void sr_fill(u32 a,u8 v,u16 n){ memset(mem+a,v,room(a,n)); }
void sr_copy(u32 dst,u32 src,u16 n){ memmove(mem+dst,mem+src,room(dst,room(src,n))); }

/* patterns 0-79 below 128K, the rest from A_PAT_HI */
u32 pat_base(u8 p){ return ((u32)p<<10)+(p<PAT_LO?A_PAT:A_PAT_HI-((u32)PAT_LO<<10)); }

u32 pat_addr(u8 p,u8 row,u8 ch){ return pat_base(p)+((u16)row<<4)+(ch<<2); }
u32 inst_addr(u8 i){ return A_INST+((u16)i<<7); }
u8  order_get(u8 pos){ return sr_rd(A_ORDERS+pos); }
void order_set(u8 pos,u8 p){ sr_wr(A_ORDERS+pos,p); }

/*---------------------------------------------------------------------------
 * Notes
 *-------------------------------------------------------------------------*/
static const char nnames[] PROGMEM = "C-C#D-D#E-F-F#G-G#A-A#B-";

void note_name(u8 note,char* out){
	if(note==NOTE_NONE){ out[0]=out[1]=out[2]='-'; }
	else if(note==NOTE_OFF){ out[0]='O'; out[1]='F'; out[2]='F'; }
	else{
		u8 o=note/12, n=note%12;
		out[0]=pgm_read_byte(&nnames[n*2]);
		out[1]=pgm_read_byte(&nnames[n*2+1]);
		out[2]= o==0 ? '-' : '0'+(o-1);   /* MIDI octave numbering, C-4 = 60 */
	}
}
