#define NOMINMAX
#include "../src/displays.h"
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
