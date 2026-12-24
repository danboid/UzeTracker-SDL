/*
 *  UzeTracker SDL - files and folders with UTF-8 paths
 */
#include "plat.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#ifdef _WIN32
	#ifndef UNICODE
		#define UNICODE
	#endif
	#define WIN32_LEAN_AND_MEAN
	#include <windows.h>
	#define ISSEP(c) ((c)=='/'||(c)=='\\')
	#define SEP '\\'
#else
	#include <dirent.h>
	#include <sys/stat.h>
	#include <unistd.h>
	#ifdef __MSDOS__
		#include <dir.h>
		#include <dos.h>
		#include <dpmi.h>
		#include <fcntl.h>
		#include <io.h>
		#define ISSEP(c) ((c)=='/'||(c)=='\\')
	#else
		#define ISSEP(c) ((c)=='/')
	#endif
	#define SEP '/'
#endif
#if defined(_WIN32) || defined(__MSDOS__)
	#define DRIVES 1            /* paths start with a drive, "" is the list of them */
#else
	#define DRIVES 0
#endif

static char err[128]="unknown error";
const char* fs_error(void){ return err; }
static void set_err(void){ snprintf(err,sizeof(err),"%s",errno?strerror(errno):"unknown error"); }

#ifdef _WIN32
static wchar_t* wide(const char* s,wchar_t* w,int n){
	if(!MultiByteToWideChar(CP_UTF8,0,s,-1,w,n)) w[0]=0;
	return w;
}
static char* utf8(const wchar_t* w,char* s,int n){
	if(!WideCharToMultiByte(CP_UTF8,0,w,-1,s,n,NULL,NULL)) s[0]=0;
	return s;
}
static FILE* open_file(const char* path,const char* mode){
	wchar_t w[1100], m[8];
	return _wfopen(wide(path,w,1100),wide(mode,m,8));
}
static bool replace_file(const char* from,const char* to){
	wchar_t a[1100], b[1100];
	return MoveFileExW(wide(from,a,1100),wide(to,b,1100),MOVEFILE_REPLACE_EXISTING);
}
static void delete_file(const char* p){ wchar_t w[1100]; DeleteFileW(wide(p,w,1100)); }
static DWORD attrs(const char* p){ wchar_t w[1100]; return GetFileAttributesW(wide(p,w,1100)); }
bool fs_exists(const char* p){ return attrs(p)!=INVALID_FILE_ATTRIBUTES; }
bool fs_is_dir(const char* p){ DWORD a=attrs(p); return a!=INVALID_FILE_ATTRIBUTES && (a&FILE_ATTRIBUTE_DIRECTORY); }
static bool plain_target(const char* p){ (void)p; return true; }
bool fs_short_names(const char* dir){ (void)dir; return false; }
#else
static FILE* open_file(const char* path,const char* mode){ return fopen(path,mode); }
static bool replace_file(const char* from,const char* to){ return rename(from,to)==0; }
static void delete_file(const char* p){ unlink(p); }
#ifdef __MSDOS__
bool fs_short_names(const char* dir){ return !_use_lfn(dir); }
static bool drive_exists(int n){            /* 0 = A; doesn't touch the disk */
	__dpmi_regs r;
	memset(&r,0,sizeof(r));
	if(n<2){
		__dpmi_int(0x11,&r);                 /* BIOS equipment list */
		return (r.x.ax&1) && n<=((r.x.ax>>6)&3);
	}
	r.x.ax=0x4409; r.h.bl=(unsigned char)(n+1);
	__dpmi_int(0x21,&r);
	return !(r.x.flags&1);
}
#else
bool fs_short_names(const char* dir){ (void)dir; return false; }
#endif
#ifdef __MSDOS__
/* DJGPP's stat() can take a tenth of a second per file: ask DOS for the attributes */
static int attrs(const char* p){
	size_t l=strlen(p);
	if(l && l<=3 && p[1]==':') return FA_DIREC;     /* c: or c:/ */
	if(l==1 && ISSEP(p[0])) return FA_DIREC;
	return _chmod(p,0);
}
bool fs_exists(const char* p){ return attrs(p)!=-1; }
bool fs_is_dir(const char* p){ int a=attrs(p); return a!=-1 && (a&FA_DIREC); }
static bool plain_target(const char* p){ int a=attrs(p); return a==-1 || !(a&(FA_RDONLY|FA_DIREC)); }
#else
bool fs_exists(const char* p){ struct stat s; return stat(p,&s)==0; }
bool fs_is_dir(const char* p){ struct stat s; return stat(p,&s)==0 && S_ISDIR(s.st_mode); }
/* new, or a regular file with one name: safe to replace by renaming */
static bool plain_target(const char* p){
	struct stat s;
	if(lstat(p,&s)) return true;
	return S_ISREG(s.st_mode) && s.st_nlink==1;
}
#endif
#endif

uint8_t* fs_load(const char* path,size_t* len,size_t max){
	errno=0;
	if(fs_is_dir(path)){ snprintf(err,sizeof(err),"that is a folder"); return NULL; }
	FILE* f=open_file(path,"rb");
	if(!f){ set_err(); return NULL; }
	uint8_t* b=NULL; size_t n=0, cap=0;
	for(;;){
		if(n+1>=cap){
			cap=cap?cap*2:65536;
			uint8_t* t=realloc(b,cap);
			if(!t){ free(b); fclose(f); snprintf(err,sizeof(err),"out of memory"); return NULL; }
			b=t;
		}
		size_t k=fread(b+n,1,cap-1-n,f);
		if(!k) break;
		n+=k;
		if(n>max){ free(b); fclose(f); snprintf(err,sizeof(err),"file too big"); return NULL; }
	}
	bool bad=ferror(f);
	if(bad) set_err();
	fclose(f);
	if(bad){ free(b); return NULL; }
	b[n]=0;
	*len=n;
	return b;
}

static bool write_file(const char* path,const void* data,size_t len){
	errno=0;
	FILE* f=open_file(path,"wb");
	if(!f){ set_err(); return false; }
	bool ok=fwrite(data,1,len,f)==len;
	if(!ok) set_err();
	if(fclose(f) && ok){ set_err(); ok=false; }
	return ok;
}

/* write a new file, then swap it in: a full disk doesn't cost the old version */
bool fs_save(const char* path,const void* data,size_t len){
	char tmp[1100];
	if(snprintf(tmp,sizeof(tmp)-8,"%s",path)>=(int)sizeof(tmp)-8){ snprintf(err,sizeof(err),"path too long"); return false; }
#ifdef __MSDOS__
	/* 8.3 names: SONG.UZT.tmp would be SONG.UZT itself, so replace the extension */
	{ char* d=strrchr(tmp,'.'); if(d && d>fs_basename(tmp)) *d=0; strcat(tmp,".$$$"); }
#else
	strcat(tmp,".tmp");
#endif
	if(plain_target(path) && !fs_exists(tmp)){
#if !DRIVES
		struct stat s; bool had=stat(path,&s)==0;
		if(had && access(path,W_OK)){ set_err(); return false; }
#endif
		if(write_file(tmp,data,len)){
#if !DRIVES
			if(had) chmod(tmp,s.st_mode&07777);
#endif
			if(replace_file(tmp,path)) return true;
		}
		delete_file(tmp);
	}
	return write_file(path,data,len);
}

/*---------------------------------------------------------------------------
 * Paths
 *-------------------------------------------------------------------------*/
const char* fs_basename(const char* p){
	const char* b=p;
	for(;*p;p++) if(ISSEP(*p) && p[1]) b=p+1;
	return b;
}

void fs_join(char* out,size_t n,const char* dir,const char* name){
	size_t l=strlen(dir);
	if(!l || ISSEP(dir[l-1])) snprintf(out,n,"%s%s",dir,name);
	else snprintf(out,n,"%s%c%s",dir,SEP,name);
}

void fs_parent(char* d){
	size_t l=strlen(d);
	if(DRIVES && l<=3){ d[0]=0; return; }   /* C:\ -> list of drives */
	while(l>1 && ISSEP(d[l-1])) l--;
	while(l>1 && !ISSEP(d[l-1])) l--;
	while(l>1 && ISSEP(d[l-1])) l--;
	if(DRIVES && l==2 && d[1]==':') l=3;
	d[l]=0;
}

void fs_abspath(const char* in,char* out,size_t n){
#ifdef _WIN32
	wchar_t w[1100], f[1100];
	DWORD r=GetFullPathNameW(wide(in,w,1100),1100,f,NULL);
	if(r==0 || r>=1100) snprintf(out,n,"%s",in);
	else utf8(f,out,(int)n);
#elif defined(__MSDOS__)
	char f[FILENAME_MAX+1];
	_fixpath(in,f);                        /* c:/dir/name */
	snprintf(out,n,"%s",f);
#else
	char* r=realpath(in,NULL);
	if(r && strlen(r)<n) strcpy(out,r);
	else if(in[0]=='/') snprintf(out,n,"%s",in);
	else{
		char c[1024];
		if(!getcwd(c,sizeof(c))) strcpy(c,"/");
		fs_join(out,n,c,in);
	}
	free(r);
#endif
}

/*---------------------------------------------------------------------------
 * Folder listing
 *-------------------------------------------------------------------------*/
static bool add(fs_entry** e,int* n,int* cap,const char* name,bool dir){
	if(*n>=*cap){
		int c=*cap?*cap*2:64;
		fs_entry* t=realloc(*e,c*sizeof(**e));
		if(!t) return false;
		*e=t; *cap=c;
	}
	char* s=malloc(strlen(name)+1);
	if(!s) return false;
	strcpy(s,name);
	(*e)[*n].name=s; (*e)[*n].dir=dir; (*n)++;
	return true;
}

int fs_list(const char* dir,fs_entry** out){
	int n=0, cap=0;
	*out=NULL;
	errno=0;
#ifdef _WIN32
	if(!dir[0]){
		DWORD m=GetLogicalDrives();
		for(int i=0;i<26;i++) if(m&(1u<<i)){ char d[4]={(char)('A'+i),':','\\',0}; add(out,&n,&cap,d,true); }
		return n;
	}
	char pat[1100]; wchar_t w[1100]; WIN32_FIND_DATAW f;
	fs_join(pat,sizeof(pat),dir,"*");
	HANDLE h=FindFirstFileW(wide(pat,w,1100),&f);
	if(h==INVALID_HANDLE_VALUE){ snprintf(err,sizeof(err),"can't read this folder"); return -1; }
	add(out,&n,&cap,"..",true);
	do{
		char nm[1024]; utf8(f.cFileName,nm,sizeof(nm));
		if(!strcmp(nm,".") || !strcmp(nm,"..")) continue;
		if(f.dwFileAttributes&(FILE_ATTRIBUTE_HIDDEN|FILE_ATTRIBUTE_SYSTEM)) continue;
		if(!add(out,&n,&cap,nm,(f.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)!=0)) break;
	}while(FindNextFileW(h,&f));
	FindClose(h);
#else
#ifdef __MSDOS__
	if(!dir[0]){
		for(int i=0;i<26;i++) if(drive_exists(i)){ char p[4]={(char)('a'+i),':','/',0}; add(out,&n,&cap,p,true); }
		return n;
	}
	char pat[1400]; struct ffblk f;
	fs_join(pat,sizeof(pat),dir,"*.*");
	add(out,&n,&cap,"..",true);              /* from c:/ it leads to the list of drives */
	errno=0;
	int e=findfirst(pat,&f,FA_DIREC|FA_RDONLY|FA_ARCH);
	if(e && errno!=ENMFILE && errno!=ENOENT && errno){ set_err(); fs_free(*out,n); *out=NULL; return -1; }
	for(;!e;e=findnext(&f)){
		if(!strcmp(f.ff_name,".") || !strcmp(f.ff_name,"..")) continue;
		if(!add(out,&n,&cap,f.ff_name,(f.ff_attrib&FA_DIREC)!=0)) break;
	}
	return n;
#else
	DIR* d=opendir(dir);
	if(!d){ set_err(); return -1; }
	if(strcmp(dir,"/")) add(out,&n,&cap,"..",true);
	struct dirent* de;
	while((de=readdir(d))){
		char p[1400];
		if(!strcmp(de->d_name,".") || !strcmp(de->d_name,"..")) continue;
		fs_join(p,sizeof(p),dir,de->d_name);
		if(!add(out,&n,&cap,de->d_name,fs_is_dir(p))) break;
	}
	closedir(d);
#endif
#endif
	return n;
}

void fs_free(fs_entry* e,int n){
	for(int i=0;i<n;i++) free(e[i].name);
	free(e);
}
