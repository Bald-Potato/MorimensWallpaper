#pragma once
#include "library.h"

namespace displays {
struct Screen {
    wstring key;
    RECT bounds;
    bool primary;
    int number;
};

inline wstring persistentKey(const MONITORINFOEXW& info){
    DISPLAY_DEVICEW d{sizeof(d)};
    // GDI display numbers can change when the user rearranges the desktop.
    wstring path=info.szDevice;
    if(EnumDisplayDevicesW(info.szDevice,0,&d,EDD_GET_DEVICE_INTERFACE_NAME)&&*d.DeviceID)
        path=d.DeviceID;
    return digest(string(reinterpret_cast<const char*>(path.data()),path.size()*sizeof(wchar_t)));
}
inline vector<Screen> enumerate(){
    vector<Screen> result;
    EnumDisplayMonitors(nullptr,nullptr,[](HMONITOR h,HDC,LPRECT,LPARAM ptr)->BOOL{
        MONITORINFOEXW info{};info.cbSize=sizeof(info);
        if(!GetMonitorInfoW(h,&info))return TRUE;
        auto& out=*reinterpret_cast<vector<Screen>*>(ptr);
        auto p=info.szDevice+lstrlenW(info.szDevice);
        while(p>info.szDevice&&p[-1]>=L'0'&&p[-1]<=L'9')--p;
        int number=*p?_wtoi(p):int(out.size()+1);
        out.push_back({persistentKey(info),info.rcMonitor,bool(info.dwFlags&MONITORINFOF_PRIMARY),number});
        return TRUE;
    },reinterpret_cast<LPARAM>(&result));
    std::sort(result.begin(),result.end(),[](auto& a,auto& b){return a.number<b.number;});
    return result;
}
inline RECT target(const vector<Screen>& list,const wstring& choice){
    RECT bounds{};
    for(auto& screen:list){
        if(choice==L"span")UnionRect(&bounds,&bounds,&screen.bounds);
        else if((choice==L"primary"&&screen.primary)||screen.key==choice)return screen.bounds;
    }
    // A disconnected screen should never silently replace a different desktop.
    return bounds;
}
inline bool covered(const vector<Screen>& list,const wstring& choice,const RECT& box){
    for(auto& s:list){
        if(choice!=L"span"&&choice!=s.key&&!(choice==L"primary"&&s.primary))continue;
        auto m=s.bounds;
        if(box.left<=m.left&&box.top<=m.top&&box.right>=m.right&&box.bottom>=m.bottom)return true;
    }
    return false;
}
inline wstring resolution(RECT r){
    return to_wstring(r.right-r.left)+L" × "+to_wstring(r.bottom-r.top);
}
inline wstring options(const vector<Screen>& list,const wstring& choice){
    wstring result=LR"([{"id":"primary","label":"跟随主显示器"})";
    for(auto& s:list){
        result+=LR"(,{"id":")"+s.key+LR"(","label":"显示器 )"+to_wstring(s.number)+
            (s.primary?L"（主屏）":L"  ")+resolution(s.bounds)+L"\"}";
    }
    if(list.size()>1||choice==L"span")
        result+=LR"(,{"id":"span","label":"跨屏铺展  )"+resolution(target(list,L"span"))+L"\"}";
    RECT selected=target(list,choice);
    if(hashValid(choice)&&IsRectEmpty(&selected))
        result+=LR"(,{"id":")"+choice+LR"(","label":"已选显示器未连接"})";
    return result+L"]";
}
inline void identify(const vector<Screen>& list, HWND owner){
    for(auto& s:list){
        auto b=s.bounds;
        auto badge=CreateWindowExW(WS_EX_NOACTIVATE|WS_EX_TOPMOST|WS_EX_TOOLWINDOW|WS_EX_TRANSPARENT,
            L"MorimensDisplayBadge",to_wstring(s.number).c_str(),WS_POPUP,
            b.left+(b.right-b.left)/2-88,b.top+(b.bottom-b.top)/2-62,176,124,
            owner,nullptr,GetModuleHandleW(nullptr),nullptr);
        if(badge){
            ShowWindow(badge,SW_SHOWNOACTIVATE);
            if(!SetTimer(badge,1,2000,nullptr))DestroyWindow(badge);
        }
    }
}
inline LRESULT CALLBACK badgeProc(HWND h,UINT m,WPARAM w,LPARAM l){
    if(m==WM_TIMER){DestroyWindow(h);return 0;}
    if(m==WM_NCHITTEST)return HTTRANSPARENT;
    if(m==WM_PAINT){
        PAINTSTRUCT ps{};
        auto dc=BeginPaint(h,&ps);
        RECT r{};GetClientRect(h,&r);
        SetDCBrushColor(dc,RGB(21,35,44));
        FillRect(dc,&r,(HBRUSH)GetStockObject(DC_BRUSH));
        SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(160,227,216));
        auto font=CreateFontW(-84,0,0,0,FW_SEMIBOLD,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
        auto previous=SelectObject(dc,font);
        wchar_t text[16]{};GetWindowTextW(h,text,16);
        DrawTextW(dc,text,-1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
        SelectObject(dc,previous);DeleteObject(font);EndPaint(h,&ps);return 0;
    }
    return DefWindowProcW(h,m,w,l);
}
}
