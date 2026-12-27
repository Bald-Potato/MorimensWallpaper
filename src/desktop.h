#pragma once
#include <windows.h>
#include <tlhelp32.h>
#include "displays.h"

namespace desktop {
struct Layer { HWND parent=nullptr, below=nullptr; };
inline bool isClass(HWND h,LPCWSTR name){
    wchar_t cls[128]{};
    return h&&GetClassNameW(h,cls,128)&&!lstrcmpiW(cls,name);
}
inline bool hasEngine(HWND root){
    bool found=false;
    if(root)EnumChildWindows(root,[](HWND w,LPARAM p)->BOOL{
        wchar_t cls[128]{};
        GetClassNameW(w,cls,128);
        if(!wcsncmp(cls,L"WPE",3)&&wcsstr(cls,L"Wallpaper")){
            *reinterpret_cast<bool*>(p)=true;
            return FALSE;
        }
        return TRUE;
    },reinterpret_cast<LPARAM>(&found));
    return found;
}
inline bool engineRunning(){
    if(hasEngine(FindWindowW(L"Progman",nullptr)))return true;
    DWORD current=0;ProcessIdToSessionId(GetCurrentProcessId(),&current);
    HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(snapshot==INVALID_HANDLE_VALUE)return true; // do not cover another player when uncertain
    PROCESSENTRY32W e{sizeof(e)};
    bool active=false;
    for(BOOL ok=Process32FirstW(snapshot,&e);ok;ok=Process32NextW(snapshot,&e)){
        DWORD session;
        if((!lstrcmpiW(e.szExeFile,L"wallpaper32.exe")||!lstrcmpiW(e.szExeFile,L"wallpaper64.exe"))&&
           ProcessIdToSessionId(e.th32ProcessID,&session)&&session==current){active=true;break;}
    }
    CloseHandle(snapshot);
    return active;
}
inline Layer locate(){
    auto prog=FindWindowW(L"Progman",nullptr);
    if(!prog)return {};
    // Raised desktop on recent Windows 11: both desktop icons and WorkerW are children.
    auto icons=FindWindowExW(prog,nullptr,L"SHELLDLL_DefView",nullptr);
    if(icons&&FindWindowExW(prog,nullptr,L"WorkerW",nullptr))return {prog,icons};
    Layer result{};
    EnumWindows([](HWND w,LPARAM p)->BOOL{
        if(!FindWindowExW(w,nullptr,L"SHELLDLL_DefView",nullptr))return TRUE;
        auto host=FindWindowExW(nullptr,w,L"WorkerW",nullptr);
        if(!host||!IsWindowVisible(host))return TRUE;
        reinterpret_cast<Layer*>(p)->parent=host;
        return FALSE;
    },reinterpret_cast<LPARAM>(&result));
    return result;
}
inline Layer prepare(){
    auto layer=locate();
    if(layer.parent)return layer;
    auto prog=FindWindowW(L"Progman",nullptr);
    DWORD_PTR out;
    if(prog)SendMessageTimeoutW(prog,0x052C,0xD,1,SMTO_ABORTIFHUNG,1000,&out);
    return locate();
}
inline RECT screen(){
    MONITORINFO m{sizeof(m)};
    GetMonitorInfoW(MonitorFromPoint({0,0},MONITOR_DEFAULTTOPRIMARY),&m);
    return m.rcMonitor;
}
inline bool fullScreen(const vector<displays::Screen>& list,const wstring& choice){
    HWND h=GetForegroundWindow();
    if(!h||IsIconic(h)||h==GetShellWindow()||isClass(h,L"WorkerW")||
       isClass(h,L"Progman")||isClass(h,L"Shell_TrayWnd"))return false;
    RECT box{};
    if(!GetWindowRect(h,&box))return false;
    return displays::covered(list,choice,box);
}
inline HWND attach(Layer layer,RECT s){
    if(!layer.parent||hasEngine(layer.parent))return nullptr;
    if(IsRectEmpty(&s))return nullptr;
    POINT pt{s.left,s.top};ScreenToClient(layer.parent,&pt);
    DWORD ex=WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW|WS_EX_TRANSPARENT;
    if(layer.below)ex|=WS_EX_LAYERED;
    HWND h=CreateWindowExW(ex,L"MorimensSurface",L"",WS_CHILD|WS_CLIPCHILDREN|WS_CLIPSIBLINGS,
        pt.x,pt.y,s.right-s.left,s.bottom-s.top,layer.parent,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!h)return nullptr;
    if(layer.below&&!SetLayeredWindowAttributes(h,0,255,LWA_ALPHA)){DestroyWindow(h);return nullptr;}
    if(!SetWindowPos(h,layer.below?layer.below:HWND_TOP,0,0,0,0,
       SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOSIZE|SWP_SHOWWINDOW)){
        DestroyWindow(h);return nullptr;
    }
    return h;
}
}
