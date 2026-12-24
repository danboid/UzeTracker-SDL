/*
 *  UzeTracker SDL - keyboard event queue
 *
 *  Key ids are the PS/2 set 2 scancodes of the console version; the SDL
 *  scancodes are translated in main_sdl.c.
 */
#include "tracker.h"

#define KQ_SIZE 64
static kev_t kq[KQ_SIZE];
static u8 kq_in, kq_out;
u8 kbd_mods;

static u8 mod_bit(u8 key){
	switch(key){
		case K_LSHIFT: return KM_LSHIFT;
		case K_RSHIFT: return KM_RSHIFT;
		case K_LCTRL:  return KM_LCTRL;
		case K_RCTRL:  return KM_RCTRL;
		case K_LALT:   return KM_LALT;
		case K_RALT:   return KM_RALT;
	}
	return 0;
}

static void push(u8 key,u8 lkey,u8 flags,char ch){
	u8 n=(kq_in+1)&(KQ_SIZE-1);
	if(n==kq_out) return; /* full: drop */
	kev_t e={key,flags,kbd_mods,lkey,ch};
	kq[kq_in]=e;
	kq_in=n;
}

void kbd_event(u8 key,u8 lkey,bool down,bool repeat){
	u8 m=mod_bit(key);
	if(down) kbd_mods|=m; else kbd_mods&=~m;
	push(key,lkey,down?(repeat?KEV_REPEAT:0):KEV_UP,0);
}

void kbd_text(char c){ push(0,0,0,c); }

void kbd_push_key(u8 key){ push(key,key,KEV_REPEAT,0); push(key,key,KEV_UP,0); }

void kbd_flush(void){ kq_out=kq_in; }

bool kbd_get(kev_t* ev){
	if(kq_in==kq_out) return false;
	*ev=kq[kq_out];
	kq_out=(kq_out+1)&(KQ_SIZE-1);
	return true;
}

/* digits and letters */
static const u8 asc_tab[][2] = {
	{K_A,'a'},{K_B,'b'},{K_C,'c'},{K_D,'d'},{K_E,'e'},{K_F,'f'},
	{K_1,'1'},{K_2,'2'},{K_3,'3'},{K_4,'4'},{K_5,'5'},
	{K_6,'6'},{K_7,'7'},{K_8,'8'},{K_9,'9'},{K_0,'0'},
};

char kbd_ascii(u8 key,u8 mods){
	(void)mods;
	for(u8 i=0;i<sizeof(asc_tab)/2;i++) if(asc_tab[i][0]==key) return asc_tab[i][1];
	return 0;
}

s8 kbd_hex(u8 key){
	char c=kbd_ascii(key,0);
	if(c>='0' && c<='9') return c-'0';
	if(c>='a' && c<='f') return c-'a'+10;
	return -1;
}
