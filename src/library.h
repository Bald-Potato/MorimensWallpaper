#pragma once
#include <windows.h>
#include <wininet.h>
#include <bcrypt.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include <algorithm>
#include <sstream>
#include <memory>
#include <stdexcept>
#include <atomic>
namespace fs=std::filesystem;
using namespace std::string_literals;
using std::string;
using std::wstring;
using std::vector;
using std::to_wstring;

inline const wstring base=L"https://raw.githubusercontent.com/Bald-Potato/MorimensWallpaper/main/";
inline fs::path home, library;
inline std::atomic<bool> cancelTask{false};

inline wstring wide(const string& s){
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),int(s.size()),nullptr,0);
    wstring out(n,0);
    if(n) MultiByteToWideChar(CP_UTF8,0,s.data(),int(s.size()),out.data(),n);
    return out;
}
inline wstring encode(const wstring& s){
    char buf[600];
    int n=WideCharToMultiByte(CP_UTF8,0,s.data(),int(s.size()),buf,sizeof(buf),nullptr,nullptr);
    const wchar_t* hex=L"0123456789ABCDEF";
    wstring out;
    for(int i=0;i<n;++i){
        BYTE b=buf[i];
        out+=L'%'; out+=hex[b>>4]; out+=hex[b&15];
    }
    return out;
}
inline string resource(int id){
    auto r=FindResourceW(nullptr,MAKEINTRESOURCEW(id),RT_RCDATA);
    auto p=LockResource(LoadResource(nullptr,r));
    return string((const char*)p,SizeofResource(nullptr,r));
}
inline wstring digest(const string& data){
    BYTE sum[32];
    if(BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,(PUCHAR)data.data(),ULONG(data.size()),sum,sizeof(sum))!=0)
        throw std::runtime_error("hash");
    const wchar_t* hex=L"0123456789abcdef";
    wstring result;
    for(BYTE b:sum){ result+=hex[b>>4]; result+=hex[b&15]; }
    return result;
}
struct Item {
    wstring id,title,ext,sha;
    unsigned bytes=0;
    fs::path source;
    bool project=false;
    bool imported()const {return !source.empty();}
    fs::path path()const {return library/(id+L".html");}
    wstring url()const {return base+L"wallpapers/"+encode(title)+L".html";}
};
inline bool hashValid(const wstring& s){
    return s.size()==64 && s.find_first_not_of(L"0123456789abcdef")==wstring::npos;
}
// Only validated names and numbers can reach URLs, native paths and the UI.
inline vector<Item> parse(const string& data){
    vector<Item> rows;
    if(data.empty()||data.size()>65536) return {};
    std::wistringstream in(wide(data));
    wstring line;
    while(getline(in,line)){
        if(line.empty())continue;
        std::wistringstream fields(line);
        Item v{};
        wstring extra;
        if(!(fields>>v.id>>v.title>>v.ext>>v.bytes>>v.sha)||fields>>extra||
           v.id.size()>32||v.id.find_first_not_of(L"abcdefghijklmnopqrstuvwxyz0123456789_-")!=wstring::npos||
           v.id.front()<L'a'||v.id.front()>L'z'||v.title.size()>48||
           (v.ext!=L"png"&&v.ext!=L"jpg")||!v.bytes||v.bytes>64*1024*1024||!hashValid(v.sha)||
           rows.size()>=100)return {};
        for(wchar_t c:v.title)
            if(!(c>=0x4e00&&c<=0x9fff)&&!(c>=L'a'&&c<=L'z')&&!(c>=L'A'&&c<=L'Z')&&
               !(c>=L'0'&&c<=L'9')&&c!=L'-'&&c!=L'_')return {};
        for(auto& prev:rows)if(prev.id==v.id||prev.title==v.title)return {};
        rows.push_back(v);
    }
    return rows;
}
inline string readFile(const fs::path& path,size_t limit=64*1024*1024){
    std::ifstream f(path,std::ios::binary|std::ios::ate);
    auto len=f.tellg();
    if(!f||len<=0||size_t(len)>limit)return {};
    string data(size_t(len),0);
    f.seekg(0);
    if(!f.read(data.data(),len))return {};
    return data;
}
inline void saveAtomic(const fs::path& path,const string& data){
    auto tmp=path;tmp+=L".part";
    std::ofstream out(tmp,std::ios::binary|std::ios::trunc);
    out.write(data.data(),data.size());
    out.close();
    if(!out||!MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){
        DeleteFileW(tmp.c_str());
        throw std::runtime_error("disk");
    }
}
using Internet=std::unique_ptr<void,decltype(&InternetCloseHandle)>;
template<typename F>
string download(const wstring& url,unsigned limit,F progress){
    Internet session(InternetOpenW(L"MorimensWallpaper/1.3",INTERNET_OPEN_TYPE_PRECONFIG,
                                  nullptr,nullptr,0),InternetCloseHandle);
    if(!session)throw std::runtime_error("network");
    DWORD timeout=15000;
    for(DWORD opt:{INTERNET_OPTION_CONNECT_TIMEOUT,INTERNET_OPTION_RECEIVE_TIMEOUT,INTERNET_OPTION_SEND_TIMEOUT})
        InternetSetOptionW(session.get(),opt,&timeout,sizeof timeout);
    DWORD flags=INTERNET_FLAG_RELOAD|INTERNET_FLAG_NO_CACHE_WRITE|INTERNET_FLAG_NO_COOKIES|
                INTERNET_FLAG_NO_UI|INTERNET_FLAG_NO_AUTH|INTERNET_FLAG_SECURE|INTERNET_FLAG_NO_AUTO_REDIRECT;
    Internet file(InternetOpenUrlW(session.get(),url.c_str(),nullptr,0,flags,0),InternetCloseHandle);
    DWORD status=0,n=sizeof(status);
    if(!file||!HttpQueryInfoW(file.get(),HTTP_QUERY_STATUS_CODE|HTTP_QUERY_FLAG_NUMBER,&status,&n,nullptr)
       ||status!=200)throw std::runtime_error("network");
    string data;
    char buf[32768];
    int last=-1;
    for(;;){
        DWORD count=0;
        if(cancelTask||!InternetReadFile(file.get(),buf,sizeof buf,&count))throw std::runtime_error("network");
        if(!count)break;
        if(data.size()+count>limit)throw std::runtime_error("integrity");
        data.append(buf,count);
        int percent=int(data.size()*100/limit);
        if(percent!=last)progress(last=percent);
    }
    return data;
}
inline vector<Item> refresh(){
    auto data=download(base+L"catalog.tsv",65536,[](int){});
    auto items=parse(data);
    if(items.empty())throw std::runtime_error("integrity");
    saveAtomic(home/L"catalog.tsv",data);
    return items;
}
template<typename F>
void install(const Item& item,F progress){
    auto data=download(item.url(),item.bytes,progress);
    if(data.size()!=item.bytes||digest(data)!=item.sha)throw std::runtime_error("integrity");
    if(!cancelTask)saveAtomic(item.path(),data);
}
