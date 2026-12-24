/*
 *  UzeTracker SDL - setup screen (ALT+M): MIDI ports, sound and window
 */
#include "tracker.h"
#include <stdio.h>

int cfg_wavrate=44100;
bool cfg_vsync_mixer, cfg_raw;

#if PLAT_ONE_SCREEN
#define NO_MIDI "NONE FOUND (needs P330 in BLASTER, or --mpu 330)"
#else
#define NO_MIDI "(not available in this version)"
#endif

static u8 sel;
enum { S_MIDIIN, S_MIDIOUT, S_MIXER, S_OUTPUT, S_WAV, S_SCALE, S_SCREEN, S_N };
#define S_LAST (PLAT_ONE_SCREEN?S_WAV:S_SCREEN)   /* DOS: no window to size */
#define SY(i) (PAT_Y0+1+(i)*2)
static const int wavrates[]={44100,48000,0};

static void change(s8 d){
	switch(sel){
		case S_MIDIIN:  plat_unlock(); rtm_step_in(d); plat_lock(); break;
		case S_MIDIOUT: plat_unlock(); rtm_step_out(d); plat_lock(); break;
		case S_MIXER:   cfg_vsync_mixer=!cfg_vsync_mixer; snd_set_mixer(cfg_vsync_mixer?SND_MIX_VSYNC:SND_MIX_INLINE); break;
		case S_OUTPUT:  cfg_raw=!cfg_raw; snd_set_raw(cfg_raw); break;
		case S_WAV: {
			u8 k=0; while(k<2 && wavrates[k]!=cfg_wavrate) k++;
			cfg_wavrate=wavrates[(k+3+d)%3];
			break;
		}
		case S_SCALE:   plat_step_scale(d); break;
		case S_SCREEN:  plat_set_fullscreen(!plat_is_fullscreen()); break;
	}
	redraw|=RD_PANEL|RD_SCREEN;
}

static void line(u8 i,const char* label,const char* val){
	char t[52];
	snprintf(t,sizeof(t)," %s",val);
	ui_puts(2,SY(i),label,0);
	ui_putsn(16,SY(i),t,60,i==sel?INV:0);
}

void setup_draw(void){
	char t[64];
	ui_clear_rows(7,PAT_VIS+1);
	ui_puts_P(1,7,PSTR("SETUP   UP/DOWN: select   LEFT/RIGHT or click: change"),0);
	ui_puts_P(57,7,PSTR("QUIT UZETRACKER"),INV);
	ui_puts_P(76,7,PSTR("EXIT"),INV);
	line(S_MIDIIN,"MIDI IN",rtm_available()?rtm_in_name():NO_MIDI);
	line(S_MIDIOUT,"MIDI OUT",rtm_available()?rtm_out_name():NO_MIDI);
	line(S_MIXER,"MIXER",cfg_vsync_mixer?"VSYNC (the kernel's default for games)":"INLINE (as UzeTracker on the Uzebox)");
	line(S_OUTPUT,"OUTPUT",cfg_raw?"RAW (stepped 15.7 kHz samples)":"SMOOTH (band-limited)");
	if(cfg_wavrate) snprintf(t,sizeof(t),"%d Hz 16 bit",cfg_wavrate);
	else strcpy(t,"15734 Hz 8 bit (the console's exact samples)");
	line(S_WAV,"WAV EXPORT",t);
	if(PLAT_ONE_SCREEN){
		if(rtm_available()) ui_puts_P(2,SY(S_LAST+2),PSTR("MIDI OUT channels: 1-3 wave, 4 noise with the patch number as the note"),0);
		return;
	}
	plat_scale_name(t,sizeof(t)); line(S_SCALE,"GUI SCALE",t);
	line(S_SCREEN,"SCREEN",plat_is_fullscreen()?"FULL SCREEN (F11)":"WINDOW (F11)");
	if(!rtm_available()) return;
	u8 y=SY(S_N);
	snprintf(t,sizeof(t),"MIDI inputs found: %d",rtm_in_count()); ui_puts(2,y,t,0);
	snprintf(t,sizeof(t),"MIDI outputs found: %d",rtm_out_count()); ui_puts(41,y,t,0);
	for(int i=0;i<4;i++){
		if(i<rtm_in_count())  ui_putsn(3,y+1+i,rtm_in_port(i),36,0);
		if(i<rtm_out_count()) ui_putsn(42,y+1+i,rtm_out_port(i),36,0);
	}
}

void setup_key(const kev_t* ev){
	switch(ev->key){
		case K_UP:   if(sel) sel--; break;
		case K_DOWN: if(sel<S_LAST) sel++; break;
		case K_LEFT: change(-1); break;
		case K_RIGHT: case K_ENTER: change(1); break;
		default: {
			/* the music keyboard still plays, to try the settings out */
			u8 n=piano_note(ev->key);
			if(n && n!=NOTE_OFF && !(ev->mods&(KM_SHIFT|KM_CTRL|KM_ALT)) && !(ev->flags&KEV_REPEAT)) key_note_on(ev->key,n);
			return;
		}
	}
	redraw|=RD_SCREEN;
}

void setup_mouse(u8 x,u8 y,u8 btn){
	if(y==7){
		if(x>=76) set_screen(SCREEN_PATTERN);
		else if(x>=57 && x<72) quit_request=true;
		return;
	}
	for(u8 i=0;i<=S_LAST;i++) if(y==SY(i)){ sel=i; if(x>=16) change(btn&MB_RIGHT?-1:1); redraw|=RD_SCREEN; }
}
