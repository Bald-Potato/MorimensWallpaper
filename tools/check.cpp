#define NOMINMAX
#include "../src/displays.h"
#include "../src/imports.h"
#include "../src/viewport.h"
#include "../src/recovery.h"
#include <iostream>
#include <cassert>
int main(int argc,char**){
    try{
        home=fs::absolute("build/check");library=home/L"library";
        fs::create_directories(library);
        assert(parse("../bad\tA\tpng\t1\t"+string(64,'a')).empty());
        vector<displays::Screen> pair={
            {L"left",{-1920,-170,0,910},false,2},
            {L"right",{0,0,1920,1080},true,1}};
        auto primary=displays::target(pair,L"primary");
        assert(primary.left==0&&primary.bottom==1080);
        auto left=displays::target(pair,L"left");
        assert(left.left==-1920&&left.top==-170);
        auto span=displays::target(pair,L"span");
        assert(span.left==-1920&&span.top==-170&&span.right==1920&&span.bottom==1080);
        auto missing=displays::target(pair,L"unplugged");
        assert(IsRectEmpty(&missing));
        assert(!displays::covered(pair,L"primary",left));
        assert(displays::covered(pair,L"span",left));
        assert(displays::covered(pair,L"left",left));
        pair[0].primary=true;pair[1].primary=false;
        assert(displays::target(pair,L"primary").left==-1920);
        assert(displays::target(pair,L"right").left==0);
        std::cout<<"display placement and fullscreen checks OK"<<std::endl;
        {
            using namespace playback;
            assert(enabled(L"left",L"right")&&enabled(L"left",L"left"));
            assert(!enabled(L"left",L"span")&&!enabled(L"span",L"left"));
            assert(enabled(L"primary",L"primary")&&!enabled(L"primary",L"left"));
            Framing f;
            auto limits16=limits(1920,1080,aspect(L"ramona"),f);
            assert(limits16.x>210&&limits16.y<.1);
            drag(f,limits16,2000,1000);
            assert(f.x==panRange&&f.y==0);
            f={};zoomAt(f,1920,1080,aspect(L"tawi"),150,1200,690);
            assert(f.zoom==150&&f.x<0&&f.y<0);
            auto room=limits(1920,1080,aspect(L"tawi"),f);
            assert(std::abs(room.x*f.x/panRange+120)<.1);
            assert(std::abs(room.y*f.y/panRange+75)<.1);
            auto portrait=fitPreview({0,0,1200,800},{0,0,1080,1920});
            assert(portrait.left==375&&portrait.right==825&&portrait.bottom==800);
            auto wide=fitPreview({0,0,1200,800},{-3440,0,0,1440});
            assert(wide.right==1200&&wide.bottom-wide.top==502);
            f={};assert(limits(3440,1440,aspect(L"tawi"),f).y>70);
            assert(limits(1080,1920,aspect(L"tawi"),f).x>1500);
            auto file=(home/L"display-test.ini").wstring();
            Profile a,b;
            a.active=L"ramona";a.fps=15;a.mouse=false;a.frames[a.active]=f;
            b.active=L"tawi";b.fps=60;b.brightness=64;b.frames[b.active]={135,-3777,2800,false};
            b.frames[L"ramona"]={225,200,99,true};
            assert(store(file,L"left",a)&&store(file,L"right",b));
            auto x=load(file,L"left"),y=load(file,L"right");
            assert(x.active==L"ramona"&&x.fps==15&&!x.mouse&&x.brightness==100);
            assert(y.active==L"tawi"&&y.fps==60&&y.mouse&&y.brightness==64);
            assert(framing(file,L"left",x,L"ramona").zoom==100);
            assert(framing(file,L"right",y,L"ramona").zoom==225);
            auto crop=framing(file,L"right",y,L"tawi");
            assert(!crop.fill&&crop.zoom==135&&crop.x==-3777&&crop.y==2800);
            std::cout<<"screen profiles, per-wallpaper framing, anchored zoom, drag, portrait and ultrawide OK"<<std::endl;
        }
        {
            Recovery r;
            assert(r.nextDelay(100)==500&&r.nextDelay(1000)==1300);
            assert(r.nextDelay(3300)==2500&&r.nextDelay(6000)==0);
            assert(r.nextDelay(67000)==500);
            std::cout<<"bounded WebView2 recovery OK"<<std::endl;
        }
        auto folder=home/L"offline project";
        fs::create_directories(folder/L"assets");
        saveAtomic(folder/L"index.html","<!doctype html><body>test</body>");
        saveAtomic(folder/L"assets/样 例.css","body{color:green}");
        assert(imports::entryIn(folder)==folder/L"index.html");
        auto item=imports::makeItem(folder/L"index.html",true);
        auto origin=imports::origin(item);
        auto css=origin+L"assets/%E6%A0%B7%20%E4%BE%8B.css?v=2";
        assert(imports::resolve(item,css)==folder/L"assets/样 例.css");
        assert(imports::resolve(item,L"https://example.org/x").empty());
        assert(imports::resolve(item,origin+L"%2e%2e/index.html").empty());
        item.project=false;
        assert(imports::resolve(item,css).empty());
        assert(imports::resolve(item,origin+L"index.html")==item.source);
        imports::saveList({item});
        vector<Item> bookmarks;
        imports::load(bookmarks);
        assert(bookmarks.size()==1&&bookmarks[0].source==item.source);
        imports::saveList({});
        assert(imports::regular(item.source));
        std::cout<<"local file, project and persistence checks OK"<<std::endl;
        auto sample=readFile("catalog.tsv");
        assert(parse(sample+sample).empty());
        auto rows=parse(sample);
        assert(!rows.empty());
        if(argc>1)rows=refresh();
        for(auto& row:rows){
            if(argc>1)install(row,[](int){});
            auto path=argc>1?row.path():fs::path("wallpapers")/(row.title+L".html");
            auto data=readFile(path);
            if(data.size()!=row.bytes||digest(data)!=row.sha)throw std::runtime_error("hash mismatch");
            std::wcout<<row.id<<L" "<<row.bytes<<L" OK"<<std::endl;
        }
    }catch(const std::exception& e){std::cout<<e.what()<<" "<<GetLastError()<<std::endl;return 1;}
}
