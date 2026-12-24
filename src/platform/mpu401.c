/*
 *  UzeTracker SDL - MPU-401 MIDI port for DOS (UART mode)
 *
 *  The port is taken from the P setting of the BLASTER variable or from --mpu.
 *  It is not searched for: other cards, such as SCSI controllers, also use 330h
 *  and don't take kindly to being probed.
 *
 *  Input arrives by interrupt. A Sound Blaster 16 has one IRQ for its sound and
 *  its MIDI port, and the PC's interrupts are edge triggered: a MIDI byte that
 *  nobody reads keeps the line up and stops the sound as well. So our handler
 *  goes in front of SDL's, empties the MIDI port, and calls SDL's only when the
 *  card says that the sound part wants something.
 *
 *  This program is free software under the GNU GPL v3 or later.
 */
#include "mpu401.h"
#include <dos.h>
#include <dpmi.h>
#include <go32.h>
#include <pc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#define DATA        (mpu_port)
#define STATUS      (mpu_port+1)               /* read: bit 7 = no input, bit 6 = not ready for output */
#define ACK         0xfe
#define RING        1024

int mpu_port, mpu_irq=-1;
static bool given, off;                        /* set by --mpu or the settings */

/* All of these are static data, which SDL's start-up code locks in memory */
static volatile unsigned char ring[RING];
static volatile unsigned ring_in, ring_out;
static volatile bool listening;
static int  sb_mixer;                          /* mixer port of an SB16 sharing the IRQ, or 0 */
static bool is_open, hooked;
static int  vector, old_mask, send_errors;
static _go32_dpmi_seginfo old_handler, new_handler;
static struct { unsigned long off; unsigned short sel; } __attribute__((packed)) old_far;

/*---------------------------------------------------------------------------
 * Settings
 *-------------------------------------------------------------------------*/
bool mpu_option(const char* s){
	char* e;
	if(!strcmp(s,"off")){ given=off=true; mpu_port=0; return true; }
	long p=strtol(s,&e,16), i=-1;
	if(e==s || p<0x200 || p>0x3f8 || (p&1)) return false;
	if(*e==','){
		const char* t=e+1;
		i=strtol(t,&e,10);
		if(e==t || i<2 || i>15 || i==6 || i==8 || i==13 || i==14) return false;
		if(i==2) i=9;                           /* the AT wires IRQ 2 to IRQ 9 */
	}
	if(*e) return false;
	given=true; off=false; mpu_port=(int)p; mpu_irq=(int)i;
	return true;
}

void mpu_option_text(char* out,int n){
	if(!given) out[0]=0;
	else if(off) snprintf(out,n,"off");
	else if(mpu_irq<0) snprintf(out,n,"%x",mpu_port);
	else snprintf(out,n,"%x,%d",mpu_port,mpu_irq);
}

/* BLASTER=A220 I5 D1 H5 P330 T6 */
static void read_blaster(void){
	const char* s=getenv("BLASTER");
	int a=0, i=-1, p=0, t=0;
	while(s && *s){
		while(*s==' ') s++;
		char c=(char)toupper((unsigned char)*s);
		if(!c) break;
		s++;
		if(c=='A') a=(int)strtol(s,NULL,16);
		if(c=='P') p=(int)strtol(s,NULL,16);
		if(c=='I') i=(int)strtol(s,NULL,10);
		if(c=='T') t=(int)strtol(s,NULL,10);
		while(*s && *s!=' ') s++;
	}
	if(i==2) i=9;
	bool sb16 = t>=6 && a>=0x200 && a<=0x2f0 && i>=2 && i<=15;
	if(!given && p>=0x200 && p<=0x3f8 && !(p&1)){
		mpu_port=p;
		mpu_irq=sb16?i:-1;                      /* other cards don't say which IRQ it is */
	}
	sb_mixer = sb16 && mpu_irq==i ? a+4 : 0;
}

/*---------------------------------------------------------------------------
 * Input
 *-------------------------------------------------------------------------*/
/* with interrupts off */
static void drain(void){
	int guard=256;
	while(guard-- && !(inportb(STATUS)&0x80)){
		unsigned char b=inportb(DATA);
		unsigned n=(ring_in+1)%RING;
		if(listening && n!=ring_out){ ring[ring_in]=b; ring_in=n; }
	}
}

static void irq_handler(void){
	bool passed=false;
	if(!sb_mixer) drain();
	else{
		int index=inportb(sb_mixer), guard=8;
		do{
			drain();
			outportb(sb_mixer,0x82);             /* who raised it: 1, 2 = sound, 4 = MIDI */
			if(inportb(sb_mixer+1)&3){
				/* SDL's handler. It acknowledges the interrupt and goes on to the
				   BIOS, which may switch interrupts on, so mask ours until it is
				   back: the PIC remembers if another one comes in */
				int pic=mpu_irq>7?0xa1:0x21, bit=1<<(mpu_irq&7), m=inportb(pic);
				outportb(pic,m|bit);
				__asm__ __volatile__("pushfl; lcall *%0" : : "m"(old_far) : "eax","ecx","edx","memory","cc");
				disable();
				outportb(pic,m);
				passed=true;
			}
			outportb(sb_mixer,0x82);
		}while(--guard && ((inportb(sb_mixer+1)&3) || !(inportb(STATUS)&0x80)));
		outportb(sb_mixer,index);
	}
	if(!passed){
		if(mpu_irq>7) outportb(0xa0,0x20);
		outportb(0x20,0x20);
	}
}

static bool hook(void){
	vector=mpu_irq>7?0x70+mpu_irq-8:8+mpu_irq;
	_go32_dpmi_get_protected_mode_interrupt_vector(vector,&old_handler);
	old_far.off=old_handler.pm_offset; old_far.sel=old_handler.pm_selector;
	new_handler.pm_selector=_go32_my_cs();
	new_handler.pm_offset=(unsigned long)irq_handler;
	if(_go32_dpmi_allocate_iret_wrapper(&new_handler)) return false;
	disable();
	old_mask=inportb(0x21)|(inportb(0xa1)<<8);
	_go32_dpmi_set_protected_mode_interrupt_vector(vector,&new_handler);
	if(mpu_irq>7) outportb(0xa1,(old_mask>>8)&~(1<<(mpu_irq-8)));
	outportb(0x21,(old_mask&0xff)&~(mpu_irq>7?4:1<<mpu_irq));
	enable();
	return true;
}

static void unhook(void){
	disable();
	if((old_mask>>mpu_irq)&1){                 /* it was off before */
		if(mpu_irq>7) outportb(0xa1,inportb(0xa1)|(1<<(mpu_irq-8)));
		else outportb(0x21,inportb(0x21)|(1<<mpu_irq));
	}
	_go32_dpmi_set_protected_mode_interrupt_vector(vector,&old_handler);
	enable();
	_go32_dpmi_free_iret_wrapper(&new_handler);
}

void mpu_poll(void){
	if(!is_open) return;
	disable(); drain(); enable();
}

int mpu_read(void){
	if(ring_out==ring_in) mpu_poll();
	if(ring_out==ring_in) return -1;
	int b=ring[ring_out];
	ring_out=(ring_out+1)%RING;
	return b;
}

void mpu_input(bool on){
	listening=on;
	if(!on) ring_out=ring_in;
}

/*---------------------------------------------------------------------------
 * Output and set-up
 *-------------------------------------------------------------------------*/
/* a port access takes about a microsecond, a MIDI byte 320 */
static bool put(int port,int b){
	int t=20000;
	while((inportb(STATUS)&0x40) && --t);
	if(!t) return false;
	outportb(port,b);
	return true;
}

bool mpu_send(const uint8_t* d,int n){
	if(!is_open) return false;
	while(n--) if(!put(DATA,*d++)){
		if(++send_errors>=3) is_open=false;     /* unplugged or never there: don't stall the music */
		return false;
	}
	send_errors=0;
	return true;
}

static bool command(int c){
	mpu_poll(); ring_out=ring_in;
	if(!put(STATUS,c)) return false;
	for(int t=0;t<50000;t++){
		int b=mpu_read();
		if(b==ACK) return true;
	}
	return false;
}

bool mpu_open(void){
	read_blaster();
	if(!mpu_port || is_open) return is_open;
	if(inportb(STATUS)==0xff && inportb(DATA)==0xff && inportb(STATUS)==0xff) return false;   /* nothing there */
	if(mpu_irq>=0){ hooked=hook(); if(!hooked) mpu_irq=-1; }
	is_open=true; listening=true; send_errors=0;
	/* a port left in UART mode takes the first reset without an answer */
	bool ok=command(0xff) || command(0xff);
	if(ok) command(0x3f);                      /* not every clone answers this one */
	mpu_input(false);
	if(!ok) mpu_close();
	return ok;
}

void mpu_close(void){
	if(is_open){ listening=false; put(STATUS,0xff); for(int t=0;t<2000;t++) inportb(STATUS); mpu_poll(); }
	is_open=false;
	if(hooked){ unhook(); hooked=false; }
}
