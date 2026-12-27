#pragma once
#include "library.h"
#include <map>

namespace playback {
struct Framing {
    int zoom=100, x=0, y=0;
    bool fill=true;
};
struct Profile {
    wstring active;
    bool mouse=true, autoPause=true, battery=false, paused=false;
    int fps=30, brightness=100;
    std::map<wstring,Framing> frames;
};
inline wstring section(const wstring& key){return L"display."+key;}
inline wstring read(const wstring& file,const wstring& key,const wstring& name){
    wchar_t buf[256]{};
    GetPrivateProfileStringW(section(key).c_str(),name.c_str(),L"",buf,256,file.c_str());
    return buf;
}
inline bool exists(const wstring& file,const wstring& key){
    return read(file,key,L"settings")!=L"";
}
inline Profile load(const wstring& file,const wstring& key){
    Profile p;
    p.active=read(file,key,L"active");
    std::wistringstream values(read(file,key,L"settings"));
    int rate,level;
    if(values>>rate>>level>>p.mouse>>p.autoPause>>p.battery){
        if(rate==15||rate==30||rate==60)p.fps=rate;
        p.brightness=std::clamp(level,20,100);
    }
    return p;
}
inline Framing& framing(const wstring& file,const wstring& key,Profile& p,const wstring& id){
    auto [it,fresh]=p.frames.try_emplace(id);
    if(fresh){
        std::wistringstream values(read(file,key,L"frame."+id));
        Framing f;
        if(values>>f.zoom>>f.x>>f.y>>f.fill){
            f.zoom=std::clamp(f.zoom,50,300);
            f.x=std::clamp(f.x,-10000,10000);f.y=std::clamp(f.y,-10000,10000);
            it->second=f;
        }
    }
    return it->second;
}
inline bool store(const wstring& file,const wstring& key,const Profile& p){
    auto set=[&](const wstring& name,const wstring& value){
        return WritePrivateProfileStringW(section(key).c_str(),name.c_str(),value.c_str(),file.c_str());
    };
    std::wostringstream settings;
    settings<<p.fps<<L' '<<p.brightness<<L' '<<p.mouse<<L' '<<p.autoPause<<L' '<<p.battery;
    bool ok=set(L"settings",settings.str())&&set(L"active",p.active);
    for(auto& [id,f]:p.frames){
        std::wostringstream value;
        value<<f.zoom<<L' '<<f.x<<L' '<<f.y<<L' '<<f.fill;
        ok=set(L"frame."+id,value.str())&&ok;
    }
    return ok;
}
inline bool independent(const wstring& mode){return mode!=L"primary"&&mode!=L"span";}
inline bool enabled(const wstring& mode,const wstring& key){
    return independent(mode)?independent(key):key==mode;
}
}
