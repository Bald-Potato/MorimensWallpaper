#pragma once
#include "library.h"
#include <shobjidl.h>
#include <shlwapi.h>
#include <wrl.h>
#include <WebView2.h>
#include <map>

namespace imports {
using Microsoft::WRL::ComPtr;
inline string utf8(const wstring& value){
    int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,value.data(),int(value.size()),nullptr,0,nullptr,nullptr);
    string text(n,0);
    if(n)WideCharToMultiByte(CP_UTF8,0,value.data(),int(value.size()),text.data(),n,nullptr,nullptr);
    return text;
}
inline wstring escaped(const wstring& name){
    wstring s;
    for(auto c:name){
        if(c==L'"'||c==L'\\')s+=L'\\';
        s+=c<32?L' ':c;
    }
    return s;
}
inline wstring extension(const fs::path& path){
    auto ext=path.extension().wstring();
    if(!ext.empty())CharLowerBuffW(ext.data(),DWORD(ext.size()));
    return ext;
}
inline bool html(const fs::path& path){
    auto ext=extension(path);
    return ext==L".html"||ext==L".htm";
}
inline bool safePart(const wstring& name){
    return !name.empty()&&name.front()!=L'.'&&name.back()!=L' '&&name.back()!=L'.'&&
        name.find_first_of(L"\\/:*?\"<>|")==wstring::npos;
}
inline bool validEntry(const fs::path& path){
    auto s=path.wstring();
    return path.is_absolute()&&s.size()>=4&&s.size()<32000&&s[1]==L':'&&
        s.find_first_of(L"\r\n\t")==wstring::npos&&html(path);
}
inline bool regular(const fs::path& path){
    DWORD flags=GetFileAttributesW(path.c_str());
    return flags!=INVALID_FILE_ATTRIBUTES&&!(flags&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT));
}
inline Item makeItem(const fs::path& path,bool project){
    Item item{};
    item.source=path;
    item.project=project;
    auto normalized=path.wstring();
    CharLowerBuffW(normalized.data(),DWORD(normalized.size()));
    item.id=L"local-"+digest(utf8(normalized)).substr(0,40);
    item.title=(project?path.parent_path().filename():path.stem()).wstring();
    if(item.title.empty())item.title=path.stem().wstring();
    return item;
}
inline void load(vector<Item>& items){
    std::wistringstream lines(wide(readFile(home/L"imports.tsv",4*1024*1024)));
    wstring line;
    while(getline(lines,line)){
        if(line.size()<4||line[1]!=L'\t'||(line[0]!=L'0'&&line[0]!=L'1'))continue;
        fs::path path=line.substr(2);
        if(!validEntry(path))continue;
        auto item=makeItem(path,line[0]==L'1');
        if(std::none_of(items.begin(),items.end(),[&](const Item& x){return x.id==item.id;}))
            items.push_back(item);
    }
}
inline void saveList(const vector<Item>& items){
    string data;
    for(auto& item:items)if(item.imported())
        data+=(item.project?"1\t":"0\t")+utf8(item.source.wstring())+"\n";
    if(data.size()>4*1024*1024)throw std::runtime_error("too many bookmarks");
    saveAtomic(home/L"imports.tsv",data);
}
inline fs::path entryIn(const fs::path& folder){
    for(auto name:{L"index.html",L"index.htm"})if(regular(folder/name))return folder/name;
    fs::path only;
    for(auto& f:fs::directory_iterator(folder)){
        if(!html(f.path())||!regular(f.path()))continue;
        if(!only.empty())return {};
        only=f.path();
    }
    return only;
}
inline fs::path choose(HWND owner,bool project){
    ComPtr<IFileOpenDialog> dialog;
    if(FAILED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dialog))))
        throw std::runtime_error("dialog");
    DWORD options=0;dialog->GetOptions(&options);
    options|=FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST|FOS_DONTADDTORECENT;
    if(project)options|=FOS_PICKFOLDERS;
    else{
        options|=FOS_FILEMUSTEXIST;
        COMDLG_FILTERSPEC filter{L"HTML 壁纸",L"*.html;*.htm"};
        dialog->SetFileTypes(1,&filter);
    }
    dialog->SetOptions(options);
    dialog->SetTitle(project?L"选择壁纸项目目录（含 index.html 或唯一的 HTML 文件）":L"选择独立 HTML 壁纸");
    dialog->SetOkButtonLabel(L"导入");
    HRESULT hr=dialog->Show(owner);
    if(hr==HRESULT_FROM_WIN32(ERROR_CANCELLED))return {};
    ComPtr<IShellItem> result;
    PWSTR file=nullptr;
    if(FAILED(hr)||FAILED(dialog->GetResult(&result))||FAILED(result->GetDisplayName(SIGDN_FILESYSPATH,&file)))
        throw std::runtime_error("selection");
    fs::path path(file);CoTaskMemFree(file);
    if(project){
        if(path==path.root_path()||!path.is_absolute()||path.wstring()[1]!=L':'||
           (GetFileAttributesW(path.c_str())&FILE_ATTRIBUTE_REPARSE_POINT))
            throw std::runtime_error("folder");
        path=entryIn(path);
    }
    if(!validEntry(path)||!regular(path)||!fs::file_size(path))throw std::runtime_error("entry");
    return path;
}
// Local wallpapers have a separate origin per entry. No file:// access or native bridge.
inline wstring origin(const Item& item){return L"https://"+item.id+L".invalid/";}
inline const std::map<wstring,wstring> types={
    {L".html",L"text/html; charset=utf-8"},{L".htm",L"text/html; charset=utf-8"},
    {L".js",L"text/javascript"},{L".mjs",L"text/javascript"},{L".css",L"text/css"},
    {L".json",L"application/json"},{L".wasm",L"application/wasm"},{L".svg",L"image/svg+xml"},
    {L".jpg",L"image/jpeg"},{L".jpeg",L"image/jpeg"},{L".webp",L"image/webp"},{L".bmp",L"image/bmp"},
    {L".gif",L"image/gif"},{L".png",L"image/png"},{L".avif",L"image/avif"},{L".ico",L"image/x-icon"},
    {L".mp4",L"video/mp4"},{L".webm",L"video/webm"},{L".ogg",L"audio/ogg"},
    {L".mp3",L"audio/mpeg"},{L".wav",L"audio/wav"},{L".woff2",L"font/woff2"},{L".woff",L"font/woff"},
    {L".otf",L"font/otf"},{L".ttf",L"font/ttf"},{L".glsl",L"text/plain"},{L".frag",L"text/plain"},
    {L".vert",L"text/plain"},{L".bin",L"application/octet-stream"},{L".glb",L"model/gltf-binary"},
    {L".gltf",L"model/gltf+json"}
};
inline fs::path resolve(const Item& item,const wstring& url){
    auto base=origin(item);
    if(url.compare(0,base.size(),base)!=0)return {};
    auto raw=url.substr(base.size());
    raw=raw.substr(0,raw.find_first_of(L"?#"));
    if(raw==L"index.html")return regular(item.source)?item.source:fs::path{};
    if(!item.project||raw.size()>8192||raw.find(L"%00")!=wstring::npos)return {};
    if(FAILED(UrlUnescapeW(raw.data(),nullptr,nullptr,URL_UNESCAPE_INPLACE|URL_UNESCAPE_AS_UTF8)))return {};
    raw.resize(wcslen(raw.c_str()));
    auto path=item.source.parent_path();
    if(GetFileAttributesW(path.c_str())&FILE_ATTRIBUTE_REPARSE_POINT)return {};
    std::wistringstream parts(raw);wstring name;
    while(getline(parts,name,L'/')){
        if(!safePart(name))return {};
        path/=name;
        if(GetFileAttributesW(path.c_str())&FILE_ATTRIBUTE_REPARSE_POINT)return {};
    }
    if(!types.count(extension(path))||html(path)||!regular(path))return {};
    return path;
}
inline bool respond(ICoreWebView2Environment* environment,ICoreWebView2WebResourceRequestedEventArgs* args,
                    const Item& item,LPCWSTR url){
    try{
        auto file=resolve(item,url);
        if(file.empty())return false;
        ComPtr<IStream> stream;
        if(FAILED(SHCreateStreamOnFileEx(file.c_str(),STGM_READ|STGM_SHARE_DENY_NONE,0,FALSE,nullptr,&stream)))return false;
        wstring headers=L"Content-Type: "+types.at(extension(file))+L"\r\nCache-Control: no-store\r\n"
            L"Content-Security-Policy: default-src 'self' data: blob:; script-src 'self' 'unsafe-inline' blob: 'wasm-unsafe-eval'; "
            L"style-src 'self' 'unsafe-inline'; object-src 'none'; frame-src 'none'; base-uri 'self'; form-action 'none'; "
            L"connect-src 'self' data: blob:; worker-src 'none'\r\n";
        ComPtr<ICoreWebView2WebResourceResponse> response;
        if(FAILED(environment->CreateWebResourceResponse(stream.Get(),200,L"OK",headers.c_str(),&response)))return false;
        return SUCCEEDED(args->put_Response(response.Get()));
    }catch(...){return false;}
}
}
