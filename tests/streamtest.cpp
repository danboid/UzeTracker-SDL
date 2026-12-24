// streamtest song.uzt song.inc song.wav [reference.inc]
// Plays song.inc like the kernel's MIDI song player (uzeboxSoundEngine.c) with
// the patches of song.uzt and compares every sample with song.wav (native rate).
// The four CC7=127 at the start are skipped: the kernel makes 254 of them, while
// the tracker (on the console too) starts its channels at 255.
#include "../src/engine/UzeboxVoice.hpp"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
typedef std::vector<uint8_t> Bytes;

static Bytes load(const char* p){
	Bytes b; FILE* f=fopen(p,"rb"); int c;
	if(!f){ printf("can't open %s\n",p); exit(1); }
	while((c=fgetc(f))!=EOF) b.push_back((uint8_t)c);
	fclose(f); return b;
}
static Bytes numbers(const char* p){
	Bytes t=load(p), out; std::string s(t.begin(),t.end());
	const char* c=s.c_str()+s.find("={")+2;
	while(*c && *c!='}'){
		if(*c>='0'&&*c<='9'){ char* e; out.push_back((uint8_t)strtol(c,&e,0)); c=e; } else c++;
	}
	return out;
}

int main(int argc,char** argv){
	if(argc<4) return 2;
	const Bytes uzt=load(argv[1]), s=numbers(argv[2]), wav=load(argv[3]);
	if(argc>4){
		if(numbers(argv[4])!=s){ printf("stream differs from the console's export\n"); return 1; }
		printf("stream equals the console's export (%d bytes)\n",(int)s.size());
	}
	uze::PatchData patch[64];
	for(int i=0;i<64;i++){
		const uint8_t* a=&uzt[0x200+i*128];
		int len=a[1]>64?62:a[1];
		patch[i].stream.assign(a+32,a+32+len);
		patch[i].stream[(size_t)len-2]=0; patch[i].stream[(size_t)len-1]=0xff;
	}
	uze::UzeboxVoice v[4];
	for(auto& x:v) x.setMixer(uze::UzeboxVoice::Mixer::Inline);
	size_t p=0, n=44; int prog[4]={0,0,0,0}, status=0, start=0; bool end=false;
	auto var=[&]{ int d=0; uint8_t b; do{ b=s[p++]; d=(d<<7)|(b&127); }while(b&128); return d; };
	int delta=var();
	while(!end){
		while(delta==0 && !end){
			int b=s[p];
			if(b==0xff){
				int type=s[p+1]; p+=2;
				if(type==0x2f){ end=true; break; }
				int len=s[p++]; if(s[p]=='E') end=true;
				p+=(size_t)len;
				if(end) break;
			}else{
				if(b&0x80){ status=b; p++; }
				int ch=status&15, d1=s[p++];
				if((status&0xf0)==0xc0) prog[ch]=d1;
				else{
					int d2=s[p++];
					if((status&0xf0)==0x90){
						if(d2) v[ch].noteOn(&patch[ch==3?d1:prog[ch]],(uint8_t)d1,(uint8_t)(d2<<1),ch==3?uze::UzeboxVoice::Channel::Noise:uze::UzeboxVoice::Channel::Wave);
						else v[ch].noteOff();
					}else if(d1==7){ if(start<4) start++; else v[ch].setTrackVolume((uint8_t)(d2<<1)); }
					else if(d1==11) v[ch].setExpression((uint8_t)(d2<<1));
					else if(d1==92) v[ch].setTremoloLevel((uint8_t)(d2<<1));
					else if(d1==100) v[ch].setTremoloRate((uint8_t)(d2<<1));
				}
			}
			delta=var();
		}
		if(end) break;
		for(int i=0;i<262;i++,n++){
			int m=0; for(auto& x:v) m+=x.renderSample(uze::kDefaultMasterVolume);
			m=m>127?127:m<-128?-128:m;
			if(n>=wav.size() || wav[n]!=m+128){
				printf("sample %d (%.2f s) differs: stream %d, wav %d\n",(int)n-44,(n-44)/uze::kNativeSampleRate,m,n<wav.size()?wav[n]-128:-999);
				return 1;
			}
		}
		delta--;
	}
	size_t dlen=wav[40]|(wav[41]<<8)|(wav[42]<<16)|((size_t)wav[43]<<24);
	if(n-44!=dlen){ printf("length differs: stream %d, wav %d\n",(int)(n-44),(int)dlen); return 1; }
	printf("%d samples identical (%.1f s)\n",(int)dlen,dlen/uze::kNativeSampleRate);
	return 0;
}
