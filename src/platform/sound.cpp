/*
 *  UzeTracker SDL - sound output
 *
 *  Four UzeSynth voices (3 wave + 1 noise) are the console's four tracks. Every
 *  262 samples (one 60 Hz video frame) the sequencer runs and then the voices
 *  process their patches, as the kernel does. The sum is clipped to 8 bits like
 *  the kernel's mixer and resampled to the output rate (resampler from
 *  UzeSynth's UzeboxSynth.cpp).
 *
 *  This program is free software under the GNU GPL v3 or later.
 */
#include "plat.h"
#include "../engine/UzeboxVoice.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <math.h>    // ::lround (DJGPP has no std::lround)
#include <cstdio>
#include <cstring>
#include <vector>

/* from the tracker core (tracker.h defines the PC_ names as macros, so it can't be included) */
extern "C" {
extern uint8_t play_mode;
extern bool exporting, wav_render;
void player_start(uint8_t mode,uint8_t pos,uint8_t row);
void player_stop(void);
void player_frame(void);
bool wav_pos_enter(uint8_t pos,uint8_t row);
}
static const uint8_t PLAY_STOP=0, PLAY_SONG=1;

using uze::UzeboxVoice;

namespace {

const int kCh=4, kNoise=3;
const double kPi=3.14159265358979323846;

struct Engine {
	UzeboxVoice v[kCh];
	uze::PatchData patch[kCh];
	Engine(){ for(auto& p:patch) p.stream.reserve(256); }

	void setMixer(int m){
		for(auto& x:v) x.setMixer(m==SND_MIX_VSYNC?UzeboxVoice::Mixer::Vsync:UzeboxVoice::Mixer::Inline);
	}
	int8_t sample(){
		int mix=0;
		for(auto& x:v) mix+=x.renderSample(uze::kDefaultMasterVolume);
		return (int8_t)std::max(-128,std::min(127,mix));
	}
};

/* windowed sinc interpolation between the 15734 Hz samples */
struct Resampler {
	static const int kHalf=8, kTaps=16, kPhases=256;
	std::vector<float> tab;
	double ratio=1;                       /* native samples per output sample */

	void init(double rate){
		ratio=uze::kNativeSampleRate/rate;
		const double fc=std::min(1.0,1.0/ratio)*0.92;
		tab.assign((kPhases+1)*kTaps,0.f);
		for(int p=0;p<=kPhases;p++){
			const double f=(double)p/kPhases;
			double row[kTaps], sum=0;
			for(int j=0;j<kTaps;j++){
				const double d=f+(kHalf-1)-j, x=fc*d;
				const double sinc=std::fabs(x)<1e-9?1.0:std::sin(kPi*x)/(kPi*x);
				double w=0;
				if(std::fabs(d)<kHalf) w=0.42+0.5*std::cos(kPi*d/kHalf)+0.08*std::cos(2*kPi*d/kHalf);
				row[j]=fc*sinc*w; sum+=row[j];
			}
			for(int j=0;j<kTaps;j++) tab[p*kTaps+j]=(float)(row[j]/sum);
		}
	}
	/* at(j) returns native sample (position - kHalf + 1 + j) */
	template<class F> float interp(double frac,F at) const {
		const double ph=frac*kPhases;
		int p=std::min((int)ph,kPhases-1);
		const float a=(float)(ph-p), *r0=&tab[p*kTaps], *r1=r0+kTaps;
		float y=0;
		for(int j=0;j<kTaps;j++) y+=at(j)*(r0[j]+(r1[j]-r0[j])*a);
		return y;
	}
};

Engine live, *cur=&live;
Resampler rs;
int mixer=SND_MIX_INLINE;
bool raw=false;
std::atomic<bool> busy(false);            /* a WAV is being rendered: don't wait for the lock */

/* live output */
const int kRing=64;
float ring[kRing];
int64_t next_n=0, time_i=0;
double time_f=0;
int frame_left=0;

float next_live(){
	if(frame_left<=0){
		if(!exporting) player_frame();
		frame_left=uze::kSamplesPerFrame;
	}
	frame_left--;
	return live.sample()*(1.f/128);
}

/* WAV rendering */
struct Wav {
	std::vector<int8_t> d;
	std::vector<int32_t> seen;            /* sample at which each position/row was entered */
	bool fade=false, hit=false;
	size_t loop_start=0, hit_at=0;
} *wav=nullptr;

void le(std::vector<uint8_t>& o,uint32_t v,int n){ while(n--){ o.push_back((uint8_t)v); v>>=8; } }
void tag(std::vector<uint8_t>& o,const char* t){ o.insert(o.end(),t,t+4); }

} // namespace

void snd_init(double rate){ rs.init(rate); }
void snd_set_raw(bool r){ raw=r; }
void snd_set_mixer(int m){ mixer=m; live.setMixer(m); }

void snd_trigger(int ch,const uint8_t* s,int len,int note,int vol){
	uze::PatchData& p=cur->patch[ch];
	p.stream.assign(s,s+len);
	cur->v[ch].noteOn(&p,(uint8_t)note,(uint8_t)vol,ch==kNoise?UzeboxVoice::Channel::Noise:UzeboxVoice::Channel::Wave);
}
void snd_note_off(int ch){ cur->v[ch].noteOff(); }

void snd_ctrl(int ch,int ctrl,int val){
	UzeboxVoice& v=cur->v[ch];
	switch(ctrl){
		case 7:   v.setTrackVolume((uint8_t)val); break;
		case 11:  v.setExpression((uint8_t)val); break;
		case 92:  v.setTremoloLevel((uint8_t)val); break;
		case 100: v.setTremoloRate((uint8_t)val); break;
	}
}
void snd_silence(void){ for(auto& v:cur->v) v.kill(); }

void snd_render(float* out,int n){
	if(busy){ std::memset(out,0,n*sizeof(float)); return; }
	plat_lock();
	for(int i=0;i<n;i++){
		while(next_n<=time_i+Resampler::kHalf){ ring[next_n&(kRing-1)]=next_live(); next_n++; }
		if(raw) out[i]=ring[time_i&(kRing-1)];
		else{
			const int64_t first=time_i-Resampler::kHalf+1;
			out[i]=rs.interp(time_f,[&](int j){ return ring[(first+j)&(kRing-1)]; });
		}
		time_f+=rs.ratio;
		const int w=(int)time_f;
		time_i+=w; time_f-=w;
	}
	plat_unlock();
}

/* the sequencer enters a song position: seen before = the song loops.
   Returns true to stop there. */
bool wav_pos_enter(uint8_t pos,uint8_t row){
	if(!wav || wav->hit) return false;
	int32_t& s=wav->seen[pos*64+row];
	if(s>=0){
		wav->hit=true; wav->loop_start=(size_t)s; wav->hit_at=wav->d.size();
		return !wav->fade;
	}
	s=(int32_t)wav->d.size();
	return false;
}

bool snd_export_wav(const char* path,int rate,bool fade,wav_info* info){
	const double kFade=8.0;                   /* seconds */
	const size_t kMax=(size_t)(uze::kNativeSampleRate*60*120);
	Wav w;
	bool ok=false;
	try{
		w.seen.assign(256*64,-1);
		w.fade=fade;
		Engine* eng=new Engine;
		eng->setMixer(mixer);

		busy=true; wav=&w; cur=eng; wav_render=true;
		player_start(PLAY_SONG,0,0);
		const size_t tail=(size_t)(kFade*uze::kNativeSampleRate);
		unsigned frames=0;
		while(w.d.size()<kMax){
			player_frame();
			if(play_mode==PLAY_STOP) break;                       /* F00 */
			if(w.hit && (!fade || w.d.size()>=w.hit_at+tail)) break;
			if((++frames&63)==0) plat_progress(-1);
			for(int i=0;i<uze::kSamplesPerFrame;i++) w.d.push_back(eng->sample());
		}
		player_stop();
		wav_render=false; cur=&live; wav=nullptr; busy=false;
		delete eng;

		const double srate=rate?rate:uze::kNativeSampleRate, ratio=uze::kNativeSampleRate/srate;
		const size_t nat=w.d.size(), total=rate?(size_t)(nat/ratio):nat;
		const int bytes=rate?2:1, hz=rate?rate:15734;
		const bool looped=w.hit, points=looped && !fade && total>0;
		const uint32_t ls=(uint32_t)(w.loop_start/ratio);
		const uint32_t dlen=(uint32_t)(total*bytes), pad=dlen&1;

		std::vector<uint8_t> o;
		o.reserve(dlen+128);
		tag(o,"RIFF"); le(o,4+24+8+dlen+pad+(points?68:0),4); tag(o,"WAVE");
		tag(o,"fmt "); le(o,16,4); le(o,1,2); le(o,1,2); le(o,hz,4); le(o,hz*bytes,4); le(o,bytes,2); le(o,bytes*8,2);
		tag(o,"data"); le(o,dlen,4);

		Resampler r; if(rate) r.init(rate);
		for(size_t i=0;i<total;i++){
			if((i&16383)==0) plat_progress((int)(i*100.0/total));
			const double t=i*ratio;
			const int64_t ti=(int64_t)t;
			double y;
			if(!rate || raw) y=w.d[rate?std::min((size_t)ti,nat-1):i];
			else y=r.interp(t-ti,[&](int j)->float{
				const int64_t k=ti-Resampler::kHalf+1+j;
				return k>=0 && k<(int64_t)nat ? w.d[(size_t)k] : 0.f;
			});
			if(looped && fade && t>w.hit_at) y*=std::max(0.0,1.0-(t-w.hit_at)/tail);
			if(rate) le(o,(uint16_t)(int16_t)std::max(-32768L,std::min(32767L,::lround(y*256))),2);
			else o.push_back((uint8_t)(::lround(y)+128));
		}
		if(pad) o.push_back(0);
		if(points){
			/* sampler loop points, so that players that know them repeat it seamlessly */
			tag(o,"smpl"); le(o,60,4);
			le(o,0,4); le(o,0,4); le(o,1000000000/hz,4); le(o,60,4); le(o,0,4); le(o,0,4); le(o,0,4);
			le(o,1,4); le(o,0,4);
			le(o,0,4); le(o,0,4); le(o,std::min(ls,(uint32_t)total-1),4); le(o,(uint32_t)total-1,4); le(o,0,4); le(o,0,4);
		}
		ok=fs_save(path,o.data(),o.size());
		if(info){
			info->looped=looped; info->loop_start=ls; info->total=(uint32_t)total;
			info->seconds=total/srate; info->rate=hz;
		}
	}catch(...){
		wav_render=false; cur=&live; wav=nullptr; busy=false; play_mode=PLAY_STOP;
	}
	return ok;
}
