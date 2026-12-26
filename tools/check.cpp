#include "../src/library.h"
#include <iostream>
#include <cassert>
int main(int argc,char**){
    try{
        home=fs::absolute("build/check");library=home/L"library";
        fs::create_directories(library);
        assert(parse("../bad\tA\tpng\t1\t"+string(64,'a')).empty());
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
