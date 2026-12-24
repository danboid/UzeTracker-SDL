/*
 *  UzeTracker SDL - what the tracker core needs from the platform layer
 *
 *  Threading: the core is single threaded code, as on the console. The audio
 *  thread runs the sequencer (player_frame) once per 262 mixed samples, so one
 *  lock covers the core and the synth. The main thread holds it all the time
 *  except inside WaitVsync().
 */
#ifndef PLAT_H
#define PLAT_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- main_sdl.c ---- */
void     WaitVsync(int frames);            /* show the screen, sleep, collect input */
void     plat_wake(void);                  /* from any thread: end the current WaitVsync early */
uint32_t plat_ticks(void);                 /* ms */
#ifdef __MSDOS__
#define PLAT_ONE_SCREEN 1                  /* always 640x480 full screen */
#else
#define PLAT_ONE_SCREEN 0
#endif
void     plat_progress(int percent);        /* of the WAV export; -1 = not known yet */
void     plat_set_text_input(bool on);     /* route typed characters to kbd_get() */
bool     plat_is_fullscreen(void);
void     plat_set_fullscreen(bool on);
void     plat_step_scale(int dir);         /* next larger / smaller interface size that fits the display */
void     plat_scale_name(char* out,size_t n);
void     plat_lock(void);
void     plat_unlock(void);

/* ---- sound.cpp: Uzebox sound engine (from UzeSynth) ---- */
enum { SND_MIX_INLINE=0, SND_MIX_VSYNC=1 };
void snd_init(double rate);
void snd_set_raw(bool raw);                /* hold samples instead of band-limited resampling */
void snd_set_mixer(int m);
void snd_trigger(int ch,const uint8_t* stream,int len,int note,int vol); /* TriggerNote(), vol!=0 */
void snd_note_off(int ch);                 /* TriggerNote(), vol==0 */
void snd_ctrl(int ch,int ctrl,int val);    /* CC 7, 11, 92, 100; val already <<1 */
void snd_silence(void);
void snd_render(float* out,int n);         /* audio thread, takes the lock */

typedef struct {
	bool     looped;                       /* false: the song ended by itself (F00) */
	uint32_t loop_start, total;            /* in WAV frames */
	double   seconds;
	int      rate;
} wav_info;
/* rate 0 = the console's own 15734 Hz 8 bit samples; fade = play on into the loop and fade out */
bool snd_export_wav(const char* path,int rate,bool fade,wav_info* info);

/* ---- fs.c: files, UTF-8 paths ---- */
typedef struct { char* name; bool dir; } fs_entry;
int      fs_list(const char* dir,fs_entry** out);   /* number of entries or -1 */
void     fs_free(fs_entry* e,int n);
uint8_t* fs_load(const char* path,size_t* len,size_t max);  /* zero terminated, free() it */
bool     fs_save(const char* path,const void* data,size_t len);
bool     fs_exists(const char* path);
bool     fs_is_dir(const char* path);
void     fs_abspath(const char* in,char* out,size_t n);
void     fs_join(char* out,size_t n,const char* dir,const char* name);
void     fs_parent(char* dir);                      /* in place; "" = drive list on Windows */
const char* fs_basename(const char* path);
bool     fs_short_names(const char* dir);           /* only 8.3 names there (plain DOS) */
const char* fs_error(void);

/* ---- midi_rt.cpp: MIDI ports through RtMidi ---- */
bool        rtm_available(void);
void        rtm_init(const char* in,const char* out);  /* names, "ALL" or "NONE" */
void        rtm_quit(void);
void        rtm_poll(void);                /* main thread, unlocked: follow ports coming and going */
void        rtm_step_in(int dir);          /* choose the next / previous port */
void        rtm_step_out(int dir);
const char* rtm_in_name(void);
const char* rtm_out_name(void);
int         rtm_in_open(void);             /* number of open inputs */
bool        rtm_out_open(void);
int         rtm_in_count(void);            /* known ports, for the setup screen */
const char* rtm_in_port(int i);
int         rtm_out_count(void);
const char* rtm_out_port(int i);
int         rtm_read(void);                /* next received byte or -1 */
void        rtm_inject(const uint8_t* d,int n);
void        rtm_note(int ch,int note,int vel);
void        rtm_prog(int ch,int prog);
void        rtm_ctrl(int ch,int ctrl,int val);
void        rtm_all_off(void);

/* ---- patchload.cpp: .inc patch banks (UzeSynth's parser) ---- */
typedef void (*patch_cb)(int slot,int type,const char* name,const uint8_t* stream,int len);
/* returns the number of patches, 0 if there are none */
int patches_parse(const char* text,size_t len,int max,patch_cb cb);

#ifdef __cplusplus
}
#endif
#endif
