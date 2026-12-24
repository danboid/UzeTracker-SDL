/*
 *  UzeTracker SDL - reads Uzebox patch banks with UzeSynth's parser, which also
 *  understands #defines, constant expressions and the layouts games use
 */
#include "plat.h"
#include "../engine/PatchParser.hpp"

int patches_parse(const char* text,size_t len,int max,patch_cb cb)
{
	try{
		const uze::PatchBank bank=uze::parsePatchFile(std::string(text,len));
		bool any=false;
		for(size_t n=0;n<bank.table.size() && (int)n<max;n++){
			const int i=bank.table[n];
			if(i<0) continue;
			const uze::Patch& p=bank.patches[(size_t)i];
			std::string name=p.comment.empty()?p.name:p.comment;
			if(name.compare(0,5,"INST:")==0) name.erase(0,5);
			name.erase(0,name.find_first_not_of(" \t"));
			cb((int)n,(int)p.data.type,name.c_str(),p.data.stream.data(),(int)p.data.stream.size());
			any=true;
		}
		return any?(int)bank.table.size():0;
	}catch(...){ return 0; }
}
