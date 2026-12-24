/*
 *  UzeTracker SDL - MIDI ports through RtMidi, or an MPU-401 on DOS
 *
 *  Input: one port or all of them; ports may come and go while running.
 *  Output: what the tracker plays, in the Uzebox channel layout (channels 1-3
 *  wave, channel 4 noise with the patch number as the note).
 */
#include "plat.h"
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#if defined(UZT_MIDI) || defined(__MSDOS__)
/* per channel state of the synth at the other end */
static int o_note[4], o_prog[4], o_expr[4];
static void out_reset(void){ for(int i=0;i<4;i++){ o_note[i]=o_prog[i]=-1; o_expr[i]=127; } }
static void send(int a,int b,int c=-1);
#endif

#ifdef UZT_MIDI
/* received bytes, whole messages at a time */
static std::mutex qm;
static std::deque<uint8_t> q;

void rtm_inject(const uint8_t* d,int n){
	{
		std::lock_guard<std::mutex> l(qm);
		if(q.size()>4096) return;
		q.insert(q.end(),d,d+n);
	}
	plat_wake();
}

int rtm_read(void){
	std::lock_guard<std::mutex> l(qm);
	if(q.empty()) return -1;
	const int b=q.front(); q.pop_front();
	return b;
}

#include "RtMidi.h"

static const char kClient[]="UzeTracker";
typedef std::vector<std::string> Names;

static std::unique_ptr<RtMidiIn> probe_in;       /* only lists ports */
static std::unique_ptr<RtMidiOut> probe_out;
static Names ports_in, ports_out;
static std::string want_in="ALL", want_out="NONE";

struct InPort { std::string name; std::unique_ptr<RtMidiIn> dev; };
static std::vector<InPort> ins;
static std::unique_ptr<RtMidiOut> out;           /* used by the audio thread: change under plat_lock() */
static std::string out_name;
static uint32_t last_poll;


static void on_error(RtMidiError::Type,const std::string&,void*){}

/* RtMidi's own choice of backend fails if the first one can't start (e.g. no
   ALSA sequencer, but JACK is running): take the first that works, rather one with ports */
static RtMidi::Api api_used=RtMidi::UNSPECIFIED;
template<class T> static std::unique_ptr<T> probe(void){
	std::vector<RtMidi::Api> apis;
	RtMidi::getCompiledApi(apis);
	std::unique_ptr<T> best;
	for(auto a:apis){
		if(api_used!=RtMidi::UNSPECIFIED && a!=api_used) continue;
		try{
			std::unique_ptr<T> m(new T(a,kClient));
			m->setErrorCallback(on_error);
			const bool ports=m->getPortCount()>0;
			if(!best || ports) best=std::move(m);
			if(ports) break;
		}catch(...){}
	}
	return best;
}

/* ALSA appends " client:port" numbers that change: leave them out of comparisons */
static std::string key(const std::string& s){
	size_t e=s.find_last_of(' ');
	if(e!=std::string::npos && s.find(':',e)!=std::string::npos
	   && s.find_first_not_of("0123456789:",e+1)==std::string::npos) return s.substr(0,e);
	return s;
}

static Names list_ports(RtMidi& m){
	Names r;
	try{
		const unsigned n=m.getPortCount();
		for(unsigned i=0;i<n;i++) r.push_back(m.getPortName(i));
	}catch(...){}
	return r;
}

static bool own(const std::string& s){ return s.find(kClient)!=std::string::npos; }
static bool through(const std::string& s){ return s.find("Midi Through")!=std::string::npos; }

static Names foreign(const Names& a){
	Names r;
	for(auto& s:a) if(!own(s)) r.push_back(s);
	return r;
}

static void on_midi(double,std::vector<unsigned char>* m,void*){
	if(m && !m->empty() && m->size()<=3) rtm_inject(m->data(),(int)m->size());
}

static void sync_in(const Names& all){
	auto wanted=[&](const std::string& s){
		if(own(s) || want_in=="NONE") return false;
		return want_in=="ALL" ? !through(s) : key(s)==key(want_in);
	};
	for(size_t i=0;i<ins.size();){
		bool there=false;
		for(auto& s:all) if(s==ins[i].name) there=true;
		if(there && wanted(ins[i].name)) i++; else ins.erase(ins.begin()+i);
	}
	for(size_t p=0;p<all.size();p++){
		if(!wanted(all[p])) continue;
		bool have=false;
		for(auto& x:ins) if(x.name==all[p]) have=true;
		if(have) continue;
		InPort x; x.name=all[p];                  /* stays listed if it fails, so it isn't retried */
		try{
			x.dev.reset(new RtMidiIn(api_used,kClient));
			x.dev->setErrorCallback(on_error);
			x.dev->setCallback(on_midi);
			x.dev->ignoreTypes(true,true,true);
			x.dev->openPort((unsigned)p,"in");
			if(!x.dev->isPortOpen()) x.dev.reset();
		}catch(...){ x.dev.reset(); }
		ins.push_back(std::move(x));
	}
}

static void send(int a,int b,int c){
	unsigned char m[3]={(unsigned char)a,(unsigned char)b,(unsigned char)c};
	try{ out->sendMessage(m,c<0?2:3); }catch(...){}
}

static void sync_out(const Names& all){
	int hit=-1;
	if(want_out!="NONE") for(size_t p=0;p<all.size();p++) if(hit<0 && !own(all[p]) && key(all[p])==key(want_out)) hit=(int)p;
	const std::string name=hit<0?"":all[(size_t)hit];
	if(name==out_name) return;
	std::unique_ptr<RtMidiOut> n;
	if(hit>=0){
		try{
			n.reset(new RtMidiOut(api_used,kClient));
			n->setErrorCallback(on_error);
			n->openPort((unsigned)hit,"out");
			if(!n->isPortOpen()) n.reset();
		}catch(...){ n.reset(); }
	}
	plat_lock();
	rtm_all_off();
	out.swap(n);
	out_name=name;
	out_reset();
	plat_unlock();
}

static void rescan(void){
	last_poll=plat_ticks();
	if(probe_in){ const Names a=list_ports(*probe_in); ports_in=foreign(a); sync_in(a); }
	if(probe_out){ const Names a=list_ports(*probe_out); ports_out=foreign(a); sync_out(a); }
}

bool rtm_available(void){ return true; }

void rtm_init(const char* in,const char* o){
	if(*in) want_in=in;
	if(*o) want_out=o;
	probe_in=probe<RtMidiIn>();
	if(probe_in && probe_in->getPortCount()>0) api_used=probe_in->getCurrentApi();
	probe_out=probe<RtMidiOut>();
	if(probe_out) api_used=probe_out->getCurrentApi();
	if(probe_in && probe_in->getCurrentApi()!=api_used) probe_in=probe<RtMidiIn>();
	out_reset();
	rescan();
}

void rtm_quit(void){
	ins.clear();
	plat_lock(); rtm_all_off(); out.reset(); out_name.clear(); plat_unlock();
	probe_in.reset(); probe_out.reset();
}

void rtm_poll(void){ if(plat_ticks()-last_poll>2000) rescan(); }

static std::string step(const Names& opts,const std::string& now,int dir){
	int i=0, n=(int)opts.size();
	for(int k=0;k<n;k++) if(key(opts[(size_t)k])==key(now)) i=k;
	return opts[(size_t)((i+dir+n)%n)];
}
void rtm_step_in(int dir){
	Names o={"ALL","NONE"}; o.insert(o.end(),ports_in.begin(),ports_in.end());
	want_in=step(o,want_in,dir); rescan();
}
void rtm_step_out(int dir){
	Names o={"NONE"}; o.insert(o.end(),ports_out.begin(),ports_out.end());
	want_out=step(o,want_out,dir); rescan();
}

const char* rtm_in_name(void){ return want_in.c_str(); }
const char* rtm_out_name(void){ return want_out.c_str(); }
int rtm_in_open(void){ int n=0; for(auto& x:ins) if(x.dev) n++; return n; }
bool rtm_out_open(void){ return out!=nullptr; }
int rtm_in_count(void){ return (int)ports_in.size(); }
const char* rtm_in_port(int i){ return ports_in[(size_t)i].c_str(); }
int rtm_out_count(void){ return (int)ports_out.size(); }
const char* rtm_out_port(int i){ return ports_out[(size_t)i].c_str(); }

#elif defined(__MSDOS__)
/*---------------------------------------------------------------------------
 * DOS: one MPU-401 port
 *-------------------------------------------------------------------------*/
#include "mpu401.h"
#include <cstdio>

static bool there, in_on=true, out_on;
static char port_name[40];

void rtm_inject(const uint8_t*,int){}
int  rtm_read(void){ return in_on?mpu_read():-1; }
bool rtm_available(void){ return there; }
void rtm_init(const char* in,const char* o){
	there=mpu_open();
	in_on=std::strcmp(in,"NONE")!=0;             /* in unless switched off, out only if switched on */
	out_on=*o && std::strcmp(o,"NONE")!=0;
	if(mpu_irq>=0) std::snprintf(port_name,sizeof(port_name),"MPU-401 at %Xh, IRQ %d",mpu_port,mpu_irq);
	else std::snprintf(port_name,sizeof(port_name),"MPU-401 at %Xh",mpu_port);
	out_reset();
	mpu_input(there && in_on);
}
void rtm_quit(void){ rtm_all_off(); mpu_close(); there=false; }
void rtm_poll(void){ if(there) mpu_poll(); }
void rtm_step_in(int){ in_on=!in_on; mpu_input(there && in_on); }
void rtm_step_out(int){ rtm_all_off(); out_on=!out_on; out_reset(); }
const char* rtm_in_name(void){ return in_on?port_name:"NONE"; }
const char* rtm_out_name(void){ return out_on?port_name:"NONE"; }
int  rtm_in_open(void){ return there && in_on; }
bool rtm_out_open(void){ return there && out_on; }
int  rtm_in_count(void){ return there; }
const char* rtm_in_port(int){ return port_name; }
int  rtm_out_count(void){ return there; }
const char* rtm_out_port(int){ return port_name; }
static void send(int a,int b,int c){
	const uint8_t m[3]={(uint8_t)a,(uint8_t)b,(uint8_t)c};
	mpu_send(m,c<0?2:3);
}

#else /* built without MIDI */

void rtm_inject(const uint8_t*,int){}
int rtm_read(void){ return -1; }

bool rtm_available(void){ return false; }
void rtm_init(const char*,const char*){}
void rtm_quit(void){}
void rtm_poll(void){}
void rtm_step_in(int){}
void rtm_step_out(int){}
const char* rtm_in_name(void){ return "NONE"; }
const char* rtm_out_name(void){ return "NONE"; }
int rtm_in_open(void){ return 0; }
bool rtm_out_open(void){ return false; }
int rtm_in_count(void){ return 0; }
const char* rtm_in_port(int){ return ""; }
int rtm_out_count(void){ return 0; }
const char* rtm_out_port(int){ return ""; }
void rtm_note(int,int,int){}
void rtm_prog(int,int){}
void rtm_ctrl(int,int,int){}
void rtm_all_off(void){}
#endif

#if defined(UZT_MIDI) || defined(__MSDOS__)
/*---------------------------------------------------------------------------
 * Output, for all systems
 *-------------------------------------------------------------------------*/
void rtm_note(int ch,int note,int vel){
	if(!rtm_out_open()) return;
	if(o_note[ch]>=0) send(0x80|ch,o_note[ch],0);
	o_note[ch]=-1;
	if(!vel) return;
	/* the kernel resets the expression with every note */
	if(o_expr[ch]!=127){ send(0xb0|ch,11,127); o_expr[ch]=127; }
	send(0x90|ch,note&127,vel&127);
	o_note[ch]=note&127;
}
void rtm_prog(int ch,int prog){
	if(!rtm_out_open() || o_prog[ch]==prog) return;
	send(0xc0|ch,prog&127);
	o_prog[ch]=prog;
}
void rtm_ctrl(int ch,int ctrl,int val){
	if(!rtm_out_open()) return;
	send(0xb0|ch,ctrl&127,val&127);
	if(ctrl==11) o_expr[ch]=val;
}
void rtm_all_off(void){
	if(!rtm_out_open()) return;
	for(int i=0;i<4;i++){
		if(o_note[i]>=0) send(0x80|i,o_note[i],0);
		o_note[i]=-1;
		send(0xb0|i,7,127);
	}
}
#endif
