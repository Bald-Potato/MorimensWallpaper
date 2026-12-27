#pragma once
#include "profiles.h"
#include <cmath>

namespace playback {
inline constexpr int panRange=10000;
inline double aspect(const wstring& id){
    if(id==L"ramona")return 2048.0/945;
    if(id==L"tawi")return 2340.0/1080;
    return 0; // responsive HTML uses the full viewport
}
struct Space {double x,y;};
inline Space limits(int width,int height,double ratio,const Framing& f){
    double w=width,h=height;
    if(ratio>0){
        double scale=f.fill?std::max(w/ratio,h):std::min(w/ratio,h);
        w=scale*ratio;h=scale;
    }
    return {std::abs(w*f.zoom/100-width)/2,std::abs(h*f.zoom/100-height)/2};
}
inline int shift(int value,double limit,double delta){
    if(limit<.5)return 0;
    return std::clamp(int(std::round(value+panRange*delta/limit)),-panRange,panRange);
}
inline void drag(Framing& f,const Space& room,double dx,double dy){
    f.x=shift(f.x,room.x,dx);f.y=shift(f.y,room.y,dy);
}
inline void zoomAt(Framing& f,int width,int height,double ratio,int target,double x,double y){
    auto before=limits(width,height,ratio,f);
    target=std::clamp(target,50,300);
    if(f.zoom==target)return;
    double factor=double(target)/f.zoom;
    f.zoom=target;
    auto after=limits(width,height,ratio,f);
    // Maintain the image point under the cursor until an edge reaches the viewport.
    auto anchor=[&](int value,double oldRange,double newRange,double cursor){
        double desired=(oldRange*value/panRange-cursor)*factor+cursor;
        return shift(0,newRange,desired);
    };
    f.x=anchor(f.x,before.x,after.x,x-width/2.);
    f.y=anchor(f.y,before.y,after.y,y-height/2.);
}
inline RECT fitPreview(RECT area,RECT target){
    int width=area.right-area.left,height=area.bottom-area.top;
    int w=target.right-target.left,h=target.bottom-target.top;
    if(width<=0||height<=0||w<=0||h<=0)return area;
    double s=std::min(double(width)/w,double(height)/h);
    auto cw=long(std::round(s*w)),ch=long(std::round(s*h));
    long left=area.left+(width-cw)/2,top=area.top+(height-ch)/2;
    return {left,top,left+cw,top+ch};
}
}
