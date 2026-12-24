/*
 *  UzeTracker SDL - disk operations
 *
 *   - songs:   *.uzt   (binary image of the song memory, same file as the console's)
 *   - patches: *.inc   (C source as used by Uzebox games, parsed and written)
 *   - export:  *.inc   (song in the kernel's MIDI music engine format)
 *   - export:  *.wav   (the song as the console plays it)
 *   - import:  *.mid
 */
#include "tracker.h"
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>

#define PATH_MAX_ 1024
#define NAME_MAX_ 40                /* file name entry */

char last_song_file[PATH_MAX_];
static char suggested[NAME_MAX_+1]; /* name offered when the song has no file yet */

static char cur_dir[PATH_MAX_];
static fs_entry* dir_e;             /* everything in the folder that the filter lets through */
static int dir_n, dir_sel;
static u8 filt;                     /* 0=UZT 1=INC 2=MID */
static u32 saved_hash;

#define DIR_Y0   (PAT_Y0+1)         /* the folder's path is above the list */
#define DIR_ROWS (PAT_VIS-1)
#define DIR_VIS  (2*DIR_ROWS)
#define DIR_COLW 39

u16 export_render(void);

/*---------------------------------------------------------------------------
 * Low level helpers
 *-------------------------------------------------------------------------*/
static bool disk_err(void){
	char m[SCR_W];
	snprintf(m,sizeof(m),"DISK ERROR: %s",fs_error());
	ui_status(m);
	return false;
}

/* text writer: builds the file in memory */
static char* w_buf;
static size_t w_len, w_cap;
static bool w_fail;

static void w_begin(void){ w_len=0; w_fail=false; }
static void w_putc(char c){
	if(w_len>=w_cap){
		size_t n=w_cap?w_cap*2:16384;
		char* b=realloc(w_buf,n);
		if(!b){ w_fail=true; return; }
		w_buf=b; w_cap=n;
	}
	w_buf[w_len++]=c;
}
static bool w_end(const char* path){ return !w_fail && fs_save(path,w_buf,w_len); }
static void w_puts(const char* s){ while(*s) w_putc(*s++); }
#define w_puts_P w_puts
static void w_dec(s16 v){
	char b[8];
	snprintf(b,sizeof(b),"%d",v);
	w_puts(b);
}
static void w_nl(void){ w_putc('\r'); w_putc('\n'); }

static bool ieq(const char* a,const char* b){
	while(*a && tolower((u8)*a)==tolower((u8)*b)){ a++; b++; }
	return tolower((u8)*a)==tolower((u8)*b);
}

static const char* ext_of(const char* path){
	const char* n=fs_basename(path), *d=strrchr(n,'.');
	return d && d!=n ? d+1 : "";
}

/* 0=UZT 1=INC 2=MID, -1 = none of ours */
static s8 file_kind(const char* path){
	const char* e=ext_of(path);
	return ieq(e,"uzt")?0 : ieq(e,"inc")||ieq(e,"h")?1 : ieq(e,"mid")||ieq(e,"midi")?2 : -1;
}

/* printable ASCII for the 128 glyph font */
static void printable(const char* s,char* out,int n){
	int k=0;
	for(;*s && k<n-1;s++){
		u8 c=*s;
		if((c&0xc0)==0x80) continue;              /* UTF-8 continuation */
		out[k++]= c>=0x80||c<32 ? '?' : c;
	}
	out[k]=0;
}

/* file name without folder and extension, as something that can be typed */
static void base_of(const char* path,char* out){
	char b[256];
	printable(fs_basename(path),b,sizeof(b));
	char* d=strrchr(b,'.'); if(d && d!=b) *d=0;
	int k=0;
	for(const char* s=b;*s && k<NAME_MAX_;s++) if(*s!='?') out[k++]=*s;
	out[k]=0;
}

/* folder + name + ".ext"; a file with that name in other upper/lower case is meant too */
static void make_path(char* out,const char* base,const char* ext){
	char nm[NAME_MAX_+8]; int k=0;
	for(;*base && k<NAME_MAX_;base++) if(!strchr("/\\:*?\"<>|",*base)) nm[k++]=*base;
	nm[k++]='.'; strcpy(nm+k,ext);
	fs_join(out,PATH_MAX_,cur_dir,nm);
	fs_entry* e; int n=fs_list(cur_dir,&e);
	if(n<0) return;
	const char* hit=NULL;
	for(int i=0;i<n;i++) if(!e[i].dir && ieq(e[i].name,nm) && (!hit || !strcmp(e[i].name,nm))) hit=e[i].name;
	if(hit) fs_join(out,PATH_MAX_,cur_dir,hit);
	fs_free(e,n);
}

/*---------------------------------------------------------------------------
 * Directory
 *-------------------------------------------------------------------------*/
static int ent_cmp(const void* a,const void* b){
	const fs_entry* x=a, *y=b;
	if(x->dir!=y->dir) return x->dir?-1:1;
	const char* p=x->name, *q=y->name;
	while(*p && tolower((u8)*p)==tolower((u8)*q)){ p++; q++; }
	int d=tolower((u8)*p)-tolower((u8)*q);
	return d?d:strcmp(x->name,y->name);
}

static void dir_scan(void){
	fs_free(dir_e,dir_n); dir_e=NULL; dir_n=0; dir_sel=0;
	fs_entry* e; int n=fs_list(cur_dir,&e);
	if(n<0){ disk_err(); return; }
	int k=0;
	for(int i=0;i<n;i++){
		if(e[i].dir ? (e[i].name[0]!='.' || !strcmp(e[i].name,"..")) : file_kind(e[i].name)==filt) e[k++]=e[i];
		else free(e[i].name);
	}
	qsort(e,k,sizeof(*e),ent_cmp);
	dir_e=e; dir_n=k;
}

static void dir_select(const char* name){
	for(int i=0;i<dir_n;i++) if(!strcmp(dir_e[i].name,name)) dir_sel=i;
}

/* list the folder of a file just written, with that file selected */
static void dir_show(u8 kind,const char* path){
	filt=kind; dir_scan();
	dir_select(fs_basename(path));
}

bool diskop_set_dir(const char* dir){
	char p[PATH_MAX_];
	if(*dir) fs_abspath(dir,p,sizeof(p)); else p[0]=0;
	if(*dir && !fs_is_dir(p)) return false;
	strcpy(cur_dir,p);
	return true;
}
const char* diskop_dir(void){ return cur_dir; }

static void go_parent(void){
	char from[PATH_MAX_];
	strcpy(from,cur_dir);
	fs_parent(cur_dir);
	dir_scan();
	dir_select(fs_basename(from));
}

void diskop_enter(void){
	player_stop();
	rec_mode=0;
	int s=dir_sel; dir_scan();
	if(s<dir_n) dir_sel=s;
}

enum { A_LOAD, A_SAVE, A_SAVEP, A_EXPORT, A_WAV, A_NEW, A_SCAN, A_SONGS, A_PATCHES, A_MIDI, A_EXIT, A_PREV, A_NEXT, A_N };
static const u8 dk_btn[A_N][2] = {{24,4},{29,9},{39,12},{52,6},{59,3},{63,3},{67,4},{1,7},{8,9},{17,6},{76,4},{72,1},{74,1}};

/* move the selection by d names (a column or a page), staying in the list */
static void dir_move(int d){
	dir_sel+=d;
	if(dir_sel>=dir_n) dir_sel=dir_n-1;
	if(dir_sel<0) dir_sel=0;
}

void diskop_draw(void){
	char nm[PATH_MAX_];
	ui_clear_rows(7,PAT_VIS+1);
	ui_puts_P(1,7,PSTR("[SONGS][PATCHES][MIDI] LOAD SAVE SONG SAVE PATCHES EXPORT WAV NEW SCAN < > EXIT"),0);
	for(u8 i=0;i<A_N;i++) if(i!=A_SONGS+filt) ui_invert(dk_btn[i][0],7,dk_btn[i][1]);
	printable(cur_dir[0]?cur_dir:"DRIVES",nm,sizeof(nm));
	int l=(int)strlen(nm);
	ui_puts(1,PAT_Y0,l>78?nm+l-78:nm,0);          /* the end of a long path matters most */
	int first=(dir_sel/DIR_VIS)*DIR_VIS;
	for(int k=0;k<DIR_VIS && first+k<dir_n;k++){
		const fs_entry* e=&dir_e[first+k];
		char t[DIR_COLW+1];
		printable(e->name,nm,sizeof(nm));
		if(e->dir) snprintf(t,DIR_COLW-1,"[%.34s]",nm); else snprintf(t,DIR_COLW-1,"%.37s",nm);
		ui_putsn(1+(k/DIR_ROWS)*DIR_COLW,DIR_Y0+k%DIR_ROWS,t,DIR_COLW-2,first+k==dir_sel?INV:0);
	}
	bool files=false;
	for(int i=0;i<dir_n;i++) if(!dir_e[i].dir) files=true;
	if(!files && dir_n<DIR_ROWS) ui_puts_P(1,DIR_Y0+dir_n,PSTR("(no files)"),0);
}

/*---------------------------------------------------------------------------
 * Song files
 *-------------------------------------------------------------------------*/
#define SONG_HDR_BYTES 0x2200   /* header + orders + instruments */

/* the song exactly as it would be saved */
static u8* song_image(size_t* len){
	song_store_header();
	u8 np=pat_used_count();
	*len=SONG_HDR_BYTES+(size_t)np*PAT_SIZE;
	u8* b=malloc(*len);
	if(!b) return NULL;
	sr_read(A_HDR,b,SONG_HDR_BYTES);
	for(u8 p=0;p<np;p++) sr_read(pat_base(p),b+SONG_HDR_BYTES+(size_t)p*PAT_SIZE,PAT_SIZE);
	return b;
}

u32 song_hash(void){
	size_t n; u8* b=song_image(&n);
	u32 h=2166136261u;
	if(b) for(size_t i=0;i<n;i++) h=(h^b[i])*16777619u;
	free(b);
	return h;
}
bool song_modified(void){ return song_hash()!=saved_hash; }
void song_mark_saved(void){ saved_hash=song_hash(); }

bool save_song_file(const char* path){
	size_t n; char m[SCR_W];
	player_stop();
	u8* b=song_image(&n);
	bool ok = b && fs_save(path,b,n);
	free(b);
	if(!ok) return disk_err();
	if(path!=last_song_file) strcpy(last_song_file,path);
	song_mark_saved();
	u8 np=(u8)((n-SONG_HDR_BYTES)/PAT_SIZE);
	if(np>PAT_LO){
		snprintf(m,sizeof(m),"SONG SAVED: %d PATTERNS (A CONSOLE WITH 128K SPI RAM LOADS UP TO %d)",np,PAT_LO);
		ui_status(m);
	}else ui_status_P(PSTR("SONG SAVED"));
	return true;
}

bool load_song_file(const char* path){
	size_t n;
	u8* b=fs_load(path,&n,16u<<20);
	if(!b) return disk_err();
	if(n<SONG_HDR_BYTES || memcmp(b,"UZT1",4)){
		free(b);
		ui_status_P(PSTR("NOT A UZETRACKER SONG"));
		return false;
	}
	player_stop();
	u8 np=b[H_NUMPAT];
	size_t have=(n-SONG_HDR_BYTES)/PAT_SIZE;
	sr_write(A_HDR,b,SONG_HDR_BYTES);
	song_clear_patterns();
	for(u8 p=0;p<np && p<have && p<MAX_PATTERNS;p++) sr_write(pat_base(p),b+SONG_HDR_BYTES+(size_t)p*PAT_SIZE,PAT_SIZE);
	free(b);
	sr_wr(A_UNDO_PATNO,0xff);
	song_load_header();
	cur_pos=0; cur_row=0; cur_pat=order_get(0);
	strcpy(last_song_file,path);
	song_mark_saved();
	redraw=RD_ALL;
	ui_status_P(np>have?PSTR("SONG LOADED, BUT THE FILE IS INCOMPLETE"):PSTR("SONG LOADED"));
	return true;
}

/*---------------------------------------------------------------------------
 * Patch banks
 *-------------------------------------------------------------------------*/
static void w_patchname(u8 i){
	w_puts_P(PSTR("patch"));
	if(i<10) w_putc('0');
	w_dec(i);
}

static bool save_patches_file(const char* path){
	u8 n=inst_used_count();
	if(n==0) n=1;
	w_begin();
	w_puts_P(PSTR("// UzeTracker " VERSION_STR " patches\r\n\r\n"));
	for(u8 i=0;i<n;i++){
		u32 a=inst_addr(i);
		char nm[INST_NAMELEN+1];
		sr_read(a+INST_NAME,nm,INST_NAMELEN); nm[INST_NAMELEN]=0;
		u8 len=sr_rd(a+INST_LEN);
		if(nm[0]){ w_puts_P(PSTR("//")); w_puts(nm); w_nl(); }
		w_puts_P(PSTR("const char ")); w_patchname(i); w_puts_P(PSTR("[] PROGMEM ={")); w_nl();
		if(len<2) len=2;
		u8 k=0;
		while(k+2<len){
			u8 c[3]; sr_read(a+INST_STREAM+k,c,3);
			w_dec(c[0]); w_putc(',');
			if(c[1]<NUM_PC) w_puts_P(pc_names[c[1]]); else w_dec(c[1]);
			w_putc(','); w_dec(pc_signed(c[1])?(s16)(s8)c[2]:c[2]); w_putc(','); w_nl();
			k+=3;
		}
		w_puts_P(PSTR("0,PATCH_END")); w_nl();
		w_puts_P(PSTR("};")); w_nl(); w_nl();
	}
	w_puts_P(PSTR("const struct PatchStruct patches[] PROGMEM = {")); w_nl();
	for(u8 i=0;i<n;i++){
		u8 t=sr_rd(inst_addr(i)+INST_TYPE);
		w_putc('{'); w_dec(t>1?0:t); w_puts_P(PSTR(",0,")); w_patchname(i); w_puts_P(PSTR(",0,0}"));
		if(i<n-1) w_putc(',');
		w_nl();
	}
	w_puts_P(PSTR("};")); w_nl();
	if(!w_end(path)) return disk_err();
	ui_status_P(PSTR("PATCHES SAVED"));
	return true;
}

static bool cb_first;
static void patch_loaded(int slot,int type,const char* name,const u8* stream,int len){
	if(cb_first){ cb_first=false; for(u8 i=0;i<MAX_INST;i++) inst_default(i); }
	u32 a=inst_addr((u8)slot);
	char nm[INST_NAMELEN+1];
	memset(nm,0,sizeof(nm));
	printable(name,nm,sizeof(nm));
	sr_write(a+INST_NAME,nm,INST_NAMELEN);
	sr_wr(a+INST_TYPE,(u8)type);
	/* whole commands up to PATCH_END, then <0,PATCH_END> */
	int c=0;
	while(c<(INST_MAXSTREAM-2)/3 && c*3+2<len && stream[c*3+1]!=PATCH_END) c++;
	if(c) sr_write(a+INST_STREAM,stream,(u16)(c*3));
	inst_set_len(a,(u8)c);
}

static bool load_patches_text(const char* text,size_t len){
	char m[SCR_W];
	cb_first=true;
	int n=patches_parse(text,len,MAX_INST,patch_loaded);
	if(n==0 || cb_first){ ui_status_P(PSTR("NO PATCHES FOUND")); return false; }
	if(n>MAX_INST) snprintf(m,sizeof(m),"LOADED THE FIRST %d OF %d PATCHES",MAX_INST,n);
	else snprintf(m,sizeof(m),"LOADED %02d PATCHES",n);
	ui_status(m);
	select_inst(0);
	return true;
}

bool load_patches_file(const char* path){
	size_t n;
	u8* b=fs_load(path,&n,4u<<20);
	if(!b) return disk_err();
	bool ok=load_patches_text((const char*)b,n);
	free(b);
	return ok;
}

/*---------------------------------------------------------------------------
 * MIDI file import (.MID, format 0 or 1)
 *
 * Pass 1 finds which MIDI channels play notes, pass 2 writes the notes into
 * patterns. Quantisation: 4 rows per quarter note,
 * speed 6, so the tracker tempo equals the MIDI BPM. The song can hold
 * 255 patterns x 64 rows (4080 beats); later notes are dropped.
 *
 * Channel mapping: if only MIDI channels 1-4 play notes the file is taken as a
 * Uzebox-style file (channel n -> tracker channel n, channel 4 = noise with
 * the note number selecting the patch, as in the kernel). Otherwise the
 * first three melodic channels go to the wave channels and GM drums
 * (channel 10) to the noise channel. Program change selects the patch,
 * velocity < 127 becomes Cxx, note-off becomes OFF, tempo changes Fxx.
 *-------------------------------------------------------------------------*/
static const u8* r_buf;
static size_t r_pos, r_len;
static s16 r_getc(void){ return r_pos<r_len ? r_buf[r_pos++] : -1; }

static u32 m_left;   /* bytes left in the current chunk; 0 at the end of the file */
static u8 mb(void){ if(r_pos>=r_len){ m_left=0; return 0; } if(m_left) m_left--; return (u8)r_getc(); }
static u32 mbe(u8 n){ u32 v=0; while(n--) v=(v<<8)|(u8)r_getc(); return v; }
static u32 mvar(void){ u32 v=0; u8 c,n=4; do{ c=mb(); v=(v<<7)|(c&0x7f); }while((c&0x80) && --n); return v; }
static void mskip(u32 n){ while(n-- && m_left) mb(); }
static u16 m_div;
/* tick -> row (4 rows per quarter note), 0xffff when past the last pattern */
static u16 m_row(u32 tick){
	uint64_t r=((uint64_t)tick*4+m_div/2)/m_div;
	return r<MAX_PATTERNS*PAT_ROWS ? (u16)r : 0xffff;
}

bool load_midi_file(const char* path){
	u8 map[16], prog[16], last[NUM_CH];
	u16 used=0, maxrow=0;
	bool trunc=false;
	cell_t c;

	size_t len;
	u8* data=fs_load(path,&len,16u<<20);
	if(!data) return disk_err();
	memset(map,0xff,16);
	for(u8 pass=0;pass<2;pass++){
		r_buf=data; r_len=len; r_pos=0;
		memset(prog,0,16); memset(last,0,NUM_CH);
		u32 id=mbe(4), hl=mbe(4);
		u16 fmt=mbe(2); (void)fmt; mbe(2); m_div=mbe(2);
		if(id!=0x4d546864UL || hl<6 || (m_div&0x8000) || m_div==0){
			free(data);
			ui_status_P(PSTR("NOT A MIDI FILE"));
			return false;
		}
		m_left=hl; mskip(hl-6);
		for(;;){
			if(r_pos>=r_len) break;
			id=mbe(4); m_left=mbe(4);
			if(id!=0x4d54726bUL){ mskip(m_left); continue; }
			u32 tick=0; u8 st=0;
			while(m_left){
				tick+=mvar();
				u8 b=mb(), d1=b;
				if(b&0x80){ st=b; if(st<0xf0) d1=mb(); }
				if(st>=0xf0){
					u8 type = st==0xff ? mb() : 0;
					u32 l=mvar();
					if(st==0xff && type==0x51 && l==3 && pass){
						u32 us=0; for(u8 i=0;i<3;i++) us=(us<<8)|mb();
						if(!us) continue;
						u32 bpm=(60000000UL+us/2)/us;
						u8 t= bpm<32?32 : bpm>255?255 : bpm;
						if(tick==0) song_tempo=t;
						else{
							u16 row=m_row(tick);
							if(row!=0xffff){
								cell_get(row>>6,row&63,0,&c);
								if(!c.cmd && !c.param){ c.cmd=0xF; c.param=t; cell_put(row>>6,row&63,0,&c); }
							}
						}
					}else mskip(l);
					st=0;   /* no running status after meta/sysex */
					continue;
				}
				u8 t=st&0xf0, ch=st&15;
				u8 d2 = (t==0xc0||t==0xd0) ? 0 : mb();
				if(t==0xc0){ prog[ch]=d1&(MAX_INST-1); continue; }
				bool on = t==0x90 && d2;
				if(!pass){ if(on) used|=1<<ch; continue; }
				u8 tc=map[ch];
				if(tc>=NUM_CH || (t!=0x80 && t!=0x90)) continue;
				u16 row=m_row(tick);
				if(row==0xffff){ trunc=true; continue; }
				cell_get(row>>6,row&63,tc,&c);
				if(on){
					if(c.note && c.note!=NOTE_OFF) continue;   /* one note per cell */
					c.note=d1<12?d1+12:d1;
					c.inst=(tc==NOISE_CH ? d1&(MAX_INST-1) : prog[ch])+1;
					if(d2<127 && !c.cmd){ c.cmd=0xC; c.param=d2>>1; }
					last[tc]=d1;
				}else{
					if(c.note || last[tc]!=d1) continue;        /* only the sounding note */
					c.note=NOTE_OFF; last[tc]=0;
				}
				cell_put(row>>6,row&63,tc,&c);
				if(row>maxrow) maxrow=row;
			}
		}
		if(!pass){
			if(!used){ free(data); ui_status_P(PSTR("NO NOTES IN FILE")); return false; }
			player_stop();
			song_new();
			if(!(used&0xfff0)){ for(u8 i=0;i<NUM_CH;i++) map[i]=i; }
			else{
				u8 k=0;
				for(u8 i=0;i<16;i++) if(used&(1<<i)){ if(i==9) map[9]=NOISE_CH; else if(k<3) map[i]=k++; }
			}
		}
	}
	song_len=(maxrow>>6)+1;
	for(u8 i=0;i<song_len;i++) order_set(i,i);
	free(data);
	char base[NAME_MAX_+1];
	base_of(path,base);
	strncpy(song_name,base,SONG_NAMELEN); song_name[SONG_NAMELEN]=0;
	last_song_file[0]=0;               /* a new song: don't let CTRL+S overwrite the last one */
	strcpy(suggested,base);
	cur_pos=cur_row=cur_pat=0;
	ui_status_P(trunc?PSTR("CUT: OUT OF PATTERNS"):PSTR("MIDI IMPORTED"));
	return true;
}

/*---------------------------------------------------------------------------
 * Song export: .inc for the kernel's MIDI music engine, or .wav
 *-------------------------------------------------------------------------*/
bool export_song_file(const char* path){
	player_stop();
	u16 len=export_render();
	if(len==0){ ui_status_P(PSTR("SONG TOO LONG")); return false; }

	/* a C identifier from the file name */
	char ident[NAME_MAX_+1];
	base_of(path,ident);
	for(char* s=ident;*s;s++) *s = isalnum((u8)*s) ? (char)tolower((u8)*s) : '_';

	w_begin();
	w_puts_P(PSTR("// UzeTracker " VERSION_STR " song (MIDI engine): "));
	w_puts(song_name);
	w_nl();
	w_puts_P(PSTR("const char song_")); w_puts(ident);
	w_puts_P(PSTR("[] PROGMEM ={\r\n"));
	for(u16 i=0;i<len;i++){
		w_dec(sr_rd(A_SCRATCH+i));
		if(i<len-1) w_putc(',');
		if((i&15)==15) w_nl();
	}
	w_nl();
	w_puts_P(PSTR("};\r\n"));
	if(!w_end(path)) return disk_err();
	char m[SCR_W];
	snprintf(m,sizeof(m),"EXPORTED %u BYTES",len);
	ui_status(m);
	return true;
}

bool export_wav_file(const char* path,bool fade){
	wav_info w; char m[128], nm[31];
	ui_status_P(PSTR("RENDERING WAV..."));
	WaitVsync(1);
	player_stop();
	if(!snd_export_wav(path,cfg_wavrate,fade,&w)) return disk_err();
	printable(fs_basename(path),nm,sizeof(nm));
	int s=(int)(w.seconds+0.5);
	snprintf(m,sizeof(m),"WROTE %s  %d:%02d  %s",nm,s/60,s%60,!w.looped?"":fade?"FADED OUT":"ENDS AT THE LOOP POINT");
	ui_status(m);
	return true;
}

/*---------------------------------------------------------------------------
 * UI
 *-------------------------------------------------------------------------*/
/* characters that 8.3 names can't have */
static void dos_name(char* s){ for(;*s;s++) if(strchr(" +,;=[].",*s)) *s='_'; }

static bool ask_path(const char* prompt,const char* ext,char* path){
	char base[NAME_MAX_+1];
	if(!cur_dir[0]){ ui_status_P(PSTR("CHOOSE A FOLDER FIRST")); return false; }
	if(last_song_file[0]) base_of(last_song_file,base);
	else strcpy(base,suggested[0]?suggested:strcmp(song_name,"untitled")?song_name:"");
	ui_status_P(prompt);
	bool dos=fs_short_names(cur_dir);
	if(dos){ base[8]=0; dos_name(base); }
	if(!text_input((u8)strlen(prompt)+2,STAT_Y,base,dos?8:NAME_MAX_) || !base[0]) return false;
	if(dos) dos_name(base);
	make_path(path,base,ext);
	if(fs_basename(path)[0]=='.') return false;       /* nothing usable was typed */
	if(fs_exists(path) && strcmp(path,last_song_file) && !ask_yes_no_P(PSTR("REPLACE THE EXISTING FILE?"))) return false;
	return true;
}

static bool ask_discard(const char* q){
	return ask_yes_no_P(song_modified()?PSTR("SONG NOT SAVED. LOSE THE CHANGES?"):q);
}

void open_any(const char* p,bool ask){
	char path[PATH_MAX_], dir[PATH_MAX_];
	if(strlen(p)>=PATH_MAX_) return;
	fs_abspath(p,path,sizeof(path));
	if(fs_is_dir(path)){ diskop_set_dir(path); if(screen==SCREEN_DISK){ dir_scan(); redraw|=RD_ALL; } return; }
	s8 k=file_kind(path);
	if(k<0){ ui_status_P(PSTR("NOT A .UZT, .INC OR .MID FILE")); return; }
	strcpy(dir,path); fs_parent(dir);
	if(k==0 && (!ask || ask_discard(PSTR("LOAD SONG?")))) load_song_file(path);
	if(k==1 && (!ask || ask_yes_no_P(PSTR("LOAD PATCHES?")))) load_patches_file(path);
	if(k==2 && (!ask || ask_discard(PSTR("IMPORT MIDI?")))) load_midi_file(path);
	redraw|=RD_ALL;
	if(strcmp(dir,cur_dir) && diskop_set_dir(dir) && screen==SCREEN_DISK) dir_show(k,path);
}

static void do_action(u8 a){
	char fn[PATH_MAX_];
	switch(a){
		case A_LOAD:
			if(dir_sel>=dir_n) return;
			if(dir_e[dir_sel].dir){
				if(!strcmp(dir_e[dir_sel].name,"..")){ go_parent(); break; }
				fs_join(fn,sizeof(fn),cur_dir,dir_e[dir_sel].name);
				if(diskop_set_dir(fn)) dir_scan(); else disk_err();
				break;
			}
			fs_join(fn,sizeof(fn),cur_dir,dir_e[dir_sel].name);
			open_any(fn,true);
			break;
		case A_SAVE:   if(ask_path(PSTR("SAVE SONG AS:"),"uzt",fn) && save_song_file(fn)) dir_show(0,fn); break;
		case A_SAVEP:  if(ask_path(PSTR("SAVE PATCHES AS:"),"inc",fn) && save_patches_file(fn)) dir_show(1,fn); break;
		case A_EXPORT: if(ask_path(PSTR("EXPORT SONG AS:"),"inc",fn) && export_song_file(fn)) dir_show(1,fn); break;
		case A_WAV:
			if(ask_path(PSTR("EXPORT WAV AS:"),"wav",fn)){
				bool fade=ask_yes_no_P(PSTR("PLAY INTO THE LOOP AND FADE OUT? (NO: END AT THE LOOP POINT)"));
				if(!quit_request) export_wav_file(fn,fade);
			}
			break;
		case A_NEW:
			if(ask_discard(PSTR("NEW SONG?"))){
				player_stop();
				song_new(); cur_pos=cur_row=0; cur_pat=0; last_song_file[0]=0; suggested[0]=0;
				song_mark_saved();
				ui_status_P(PSTR("NEW SONG"));
			}
			break;
		case A_SCAN: ui_status_P(PSTR("")); dir_scan(); break;
	}
	redraw|=RD_ALL;
}

void diskop_key(const kev_t* ev){
	if(ev->mods&(KM_LCTRL|KM_LALT)) return;
	switch(ev->lkey){
		case K_UP:    dir_move(-1); break;
		case K_DOWN:  dir_move(1); break;
		case K_LEFT:  dir_move(-DIR_ROWS); break;
		case K_RIGHT: dir_move(DIR_ROWS); break;
		case K_PGUP:  dir_move(-DIR_VIS); break;
		case K_PGDN:  dir_move(DIR_VIS); break;
		case K_HOME:  dir_sel=0; break;
		case K_END:   dir_move(dir_n); break;
		case K_TAB:   filt=(filt+1)%3; dir_scan(); break;
		case K_BKSP:  go_parent(); break;
		case K_ENTER: case K_KPENTER: case K_L: do_action(A_LOAD); break;
		case K_S: do_action(A_SAVE); break;
		case K_P: do_action(A_SAVEP); break;
		case K_X: do_action(A_EXPORT); break;
		case K_W: do_action(A_WAV); break;
		case K_N: do_action(A_NEW); break;
		case K_R: do_action(A_SCAN); break;
		default: return;
	}
	redraw|=RD_SCREEN;
}

void diskop_mouse(u8 x,u8 y,u8 btn){
	(void)btn;
	redraw|=RD_SCREEN;
	if(y==7){
		for(u8 i=0;i<A_N;i++){
			if(x<dk_btn[i][0] || x>=dk_btn[i][0]+dk_btn[i][1]) continue;
			if(i==A_EXIT) set_screen(SCREEN_PATTERN);
			else if(i>=A_PREV) dir_move(i==A_PREV?-DIR_VIS:DIR_VIS);
			else if(i>=A_SONGS){ filt=i-A_SONGS; dir_scan(); }
			else do_action(i);
			return;
		}
		return;
	}
	if(y<DIR_Y0 || y>=DIR_Y0+DIR_ROWS || x<1 || x>1+2*DIR_COLW-1) return;
	int i=(dir_sel/DIR_VIS)*DIR_VIS + ((x-1)/DIR_COLW)*DIR_ROWS + (y-DIR_Y0);
	if(i>=dir_n) return;
	if(i==dir_sel) do_action(A_LOAD);
	else dir_sel=i;
}

/* at start-up: PATCHES.INC from the start folder, or else the built-in copy */
#include "../platform/default_patches.h"
void diskop_autoload(void){
	char p[PATH_MAX_];
	make_path(p,"PATCHES","INC");
	if(cur_dir[0] && fs_exists(p) && load_patches_file(p)) return;
	load_patches_text(default_patches,sizeof(default_patches)-1);
}
