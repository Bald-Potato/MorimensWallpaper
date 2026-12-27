#define NOMINMAX
#include "library.h"
#include "desktop.h"
#include "preferences.h"
#include <shellapi.h>
#include <shlobj.h>
#include <wrl.h>
#include <WebView2.h>
#include <map>
#include <thread>
#include <functional>
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Callback;

constexpr UINT Tray=WM_APP+1, Complete=WM_APP+2, Progress=WM_APP+3, Command=WM_APP+4,
               Recheck=WM_APP+5, ViewError=WM_APP+6;
constexpr UINT Watch=1, Pointer=2;
constexpr auto appClass=L"MorimensWallpaper_Main";
HWND frame;
HICON icon;
UINT taskbar;
ComPtr<ICoreWebView2Environment> env;
vector<Item> items;
std::map<wstring,wstring> local;
wstring active,preview,busy,note,ini;
bool waiting=false,manualPause=false,previewPause=false,autoPause=true,mouse=true,fill=true,blocked=false;
bool panelReady=false,failed=false,quitting=false;
int fps=30,brightness=100;
bool pauseBattery=false,batteryBlocked=false,startLogin=false;
vector<displays::Screen> monitors;
wstring choice=L"primary";
RECT selectedBounds(){return displays::target(monitors,choice);}
bool offlineScreen(){auto bounds=selectedBounds();return IsRectEmpty(&bounds);}
POINT previous{-1,-1};
unsigned age=0;
bool loaded=false;
std::thread job;
vector<Item> updates;
wstring result,error;
Item downloading;
std::vector<wstring> commands;

struct View {
    HWND h{};
    ComPtr<ICoreWebView2Controller> ctl;
    ComPtr<ICoreWebView2> web;
    unsigned generation=0;
    void size(){
        RECT r{};
        if(ctl&&GetClientRect(h,&r)&&r.right&&r.bottom)ctl->put_Bounds(r);
    }
    void close(){
        ++generation;
        if(ctl)ctl->Close();
        web.Reset();ctl.Reset();
        if(h&&h!=frame&&IsWindow(h))DestroyWindow(h);
        h=nullptr;
    }
    void eval(const wstring& code){
        if(web)web->ExecuteScript(code.c_str(),nullptr);
    }
} panel,wall;

wstring flag(bool v){return v?L"true":L"false";}
wstring pref(LPCWSTR key){
    wchar_t s[128]{};
    GetPrivateProfileStringW(L"morimens",key,L"",s,128,ini.c_str());
    return s;
}
void save(LPCWSTR key,const wstring& val){
    WritePrivateProfileStringW(L"morimens",key,val.c_str(),ini.c_str());
}
Item* findItem(const wstring& key){
    for(auto& row:items)if(row.id==key)return &row;
    return nullptr;
}
wstring title(const wstring& id){
    auto item=findItem(id);
    return item?item->title:L"";
}
void readPrefs(){
    ini=(home/L"preferences.ini").wstring();
    items=parse(readFile(home/L"catalog.tsv",65536));
    if(items.empty())items=parse(resource(102));
    for(auto& v:items){
        auto path=v.path();
        if(GetFileAttributesW(path.c_str())==INVALID_FILE_ATTRIBUTES)continue;
        auto sha=digest(readFile(path));
        if(sha==v.sha||sha==pref((L"sha_"+v.id).c_str()))local[v.id]=sha;
    }
    mouse=pref(L"mouse")!=L"0";fill=pref(L"fill")!=L"0";autoPause=pref(L"auto")!=L"0";
    if(pref(L"fps")==L"60")fps=60;
    if(pref(L"fps")==L"15")fps=15;
    auto display=pref(L"display");
    if(display==L"span"||hashValid(display))choice=display;
    monitors=displays::enumerate();
    startLogin=preferences::startsAtLogin();
    pauseBattery=pref(L"battery")==L"1";
    int light=_wtoi(pref(L"brightness").c_str());
    if(light>=20&&light<=100)brightness=light;
    auto last=pref(L"active");
    if(findItem(last)&&local.count(last))active=last;
}
void showState(){
    if(!panelReady||!panel.web)return;
    wstring state;
    if(!preview.empty())state=(previewPause?L"预览暂停 · ":L"正在窗口预览 · ")+title(preview)+L"。关闭预览后返回原来的桌面状态。";
    else if(offlineScreen())state=L"所选显示器已断开。重新连接后将恢复，也可以选择其他屏幕。";
    else if(waiting)state=active.empty()?L"Wallpaper Engine 正在运行，可下载和预览。应用后会等它退出再接管桌面。":
        L"已为 Wallpaper Engine 让位。它退出后将自动应用"+title(active)+L"。";
    else if(active.empty())state=L"下载后可先预览，再应用到所选屏幕。已下载的壁纸可离线播放。";
    else if(failed)state=L"无法播放，请停用后重新应用或检查 WebView2 和显卡设置。";
    else if(!wall.h)state=L"正在等待桌面就绪…";
    else if(batteryBlocked)state=L"电池供电，已暂停 · "+title(active);
    else if(manualPause||blocked)state=(blocked?L"全屏暂停 · ":L"已暂停 · ")+title(active);
    else state=(loaded?L"正在播放 · ":L"正在加载 · ")+title(active);
    auto json=L"{\"status\":\""+state+L"\",\"note\":\""+note+L"\",\"active\":\""+active+
        L"\",\"busy\":\""+busy+L"\",\"wait\":"+flag(waiting||offlineScreen())+L",\"paused\":"+flag(preview.empty()?manualPause:previewPause)+L",\"preview\":"+flag(!preview.empty())+
        L",\"fps\":"+to_wstring(fps)+L",\"fill\":"+flag(fill)+L",\"mouse\":"+flag(mouse)+
        L",\"auto\":"+flag(autoPause)+L",\"battery\":"+flag(pauseBattery)+
        L",\"login\":"+flag(startLogin)+L",\"brightness\":"+to_wstring(brightness)+
        L",\"display\":\""+choice+L"\",\"monitors\":"+displays::options(monitors,choice)+
        L",\"items\":[";
    bool first=true;
    for(auto& v:items){
        bool exists=local.count(v.id)!=0;
        if(!first)json+=L",";
        first=false;
        json+=L"{\"id\":\""+v.id+L"\",\"title\":\""+v.title+L"\",\"ext\":\""+v.ext+
              L"\",\"bytes\":"+to_wstring(v.bytes)+L",\"local\":"+flag(exists)+
              L",\"update\":"+flag(exists&&local[v.id]!=v.sha)+L"}";
    }
    panel.web->PostWebMessageAsJson((json+L"]}").c_str());
}
void startJob(Item* item){
    if(!busy.empty())return;
    busy=item?item->id:L"sync";error.clear();updates.clear();result.clear();
    note=item?L"正在连接 GitHub…":L"正在检查壁纸清单…";
    if(item)downloading=*item;
    showState();
    job=std::thread([sync=!item]{
        try{
            if(sync)updates=refresh();
            else{
                install(downloading,[](int n){PostMessageW(frame,Progress,n,0);});
                result=downloading.sha;
            }
        }catch(const std::exception& e){
            string msg=e.what();
            error=msg=="integrity"?L"文件校验失败，请刷新清单后重试。":
                  msg=="disk"?L"写入失败，请检查本地磁盘空间与权限。":
                  L"无法连接 GitHub，请检查网络后重试。已下载的壁纸仍可使用。";
        }
        PostMessageW(frame,Complete,0,0);
    });
}
void enqueue(wstring cmd){
    commands.push_back(std::move(cmd));PostMessageW(frame,Command,0,0);
}
void webError(bool ui,unsigned gen){
    PostMessageW(frame,ViewError,ui,gen);
}
void createView(View& view,HWND parent,const wstring& id){
    view.h=parent;
    bool ui=id.empty();
    unsigned gen=++view.generation;
    auto ready=Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
      [ui,gen,id](HRESULT hr,ICoreWebView2Controller* ctl)->HRESULT{
        View& v=ui?panel:wall;
        if(v.generation!=gen||quitting){if(ctl)ctl->Close();return S_OK;}
        if(FAILED(hr)||!ctl||FAILED(ctl->get_CoreWebView2(&v.web))){webError(ui,gen);return S_OK;}
        v.ctl=ctl;v.size();ctl->put_IsVisible(TRUE);
        ComPtr<ICoreWebView2Settings> settings;
        v.web->get_Settings(&settings);
        settings->put_AreDevToolsEnabled(FALSE);
        settings->put_AreDefaultContextMenusEnabled(FALSE);
        settings->put_AreDefaultScriptDialogsEnabled(FALSE);
        settings->put_IsStatusBarEnabled(FALSE);
        settings->put_IsZoomControlEnabled(FALSE);
        settings->put_AreHostObjectsAllowed(FALSE);
        settings->put_IsWebMessageEnabled(ui);
        ComPtr<ICoreWebView2Settings3> s3;
        if(SUCCEEDED(settings.As(&s3)))s3->put_AreBrowserAcceleratorKeysEnabled(FALSE);
        EventRegistrationToken token{};
        v.web->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>(
            [](auto*,ICoreWebView2NewWindowRequestedEventArgs* a)->HRESULT{a->put_Handled(TRUE);return S_OK;}).Get(),&token);
        v.web->add_PermissionRequested(Callback<ICoreWebView2PermissionRequestedEventHandler>(
            [](auto*,ICoreWebView2PermissionRequestedEventArgs* a)->HRESULT{a->put_State(COREWEBVIEW2_PERMISSION_STATE_DENY);return S_OK;}).Get(),&token);
        ComPtr<ICoreWebView2_4> v4;
        if(SUCCEEDED(v.web.As(&v4)))v4->add_DownloadStarting(Callback<ICoreWebView2DownloadStartingEventHandler>(
            [](auto*,ICoreWebView2DownloadStartingEventArgs* a)->HRESULT{a->put_Cancel(TRUE);return S_OK;}).Get(),&token);
        wstring url=ui?L"about:blank":L"https://morimens.invalid/"+id+L".html?h="+local.at(id);
        v.web->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>(
            [url,firstPanelNavigation=ui](auto*,ICoreWebView2NavigationStartingEventArgs* a) mutable ->HRESULT{
                if(firstPanelNavigation){firstPanelNavigation=false;return S_OK;}
                LPWSTR uri=nullptr;a->get_Uri(&uri);
                if(!uri||url!=uri||url==L"about:blank")a->put_Cancel(TRUE);
                CoTaskMemFree(uri);return S_OK;
            }).Get(),&token);
        v.web->add_ProcessFailed(Callback<ICoreWebView2ProcessFailedEventHandler>(
            [ui,gen](auto*,ICoreWebView2ProcessFailedEventArgs* a)->HRESULT{
                COREWEBVIEW2_PROCESS_FAILED_KIND kind{};
                a->get_ProcessFailedKind(&kind);
                if(kind==COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED||
                   kind==COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED)webError(ui,gen);
                return S_OK;
            }).Get(),&token);
        if(ui){
            v.web->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>(
                [gen](auto*,ICoreWebView2WebMessageReceivedEventArgs* a)->HRESULT{
                    LPWSTR raw=nullptr;
                    if(SUCCEEDED(a->TryGetWebMessageAsString(&raw))&&raw&&gen==panel.generation)
                        enqueue(raw);
                    CoTaskMemFree(raw);return S_OK;
                }).Get(),&token);
            if(FAILED(v.web->NavigateToString(wide(resource(101)).c_str())))webError(true,gen);
        }else{
            ComPtr<ICoreWebView2_3> map;
            if(FAILED(v.web.As(&map))||FAILED(map->SetVirtualHostNameToFolderMapping(
                L"morimens.invalid",library.c_str(),COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_DENY))){
                webError(false,gen);return S_OK;
            }
            // Only the chosen self-contained document is allowed to make a web request.
            v.web->AddWebResourceRequestedFilter(L"*",COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
            v.web->add_WebResourceRequested(Callback<ICoreWebView2WebResourceRequestedEventHandler>(
                [url](auto*,ICoreWebView2WebResourceRequestedEventArgs* a)->HRESULT{
                    ComPtr<ICoreWebView2WebResourceRequest> req;a->get_Request(&req);
                    LPWSTR uri=nullptr;req->get_Uri(&uri);
                    if(!uri||url!=uri){
                        ComPtr<ICoreWebView2WebResourceResponse> deny;
                        env->CreateWebResourceResponse(nullptr,403,L"Forbidden",L"",&deny);
                        a->put_Response(deny.Get());
                    }
                    CoTaskMemFree(uri);return S_OK;
                }).Get(),&token);
            v.web->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>(
                [gen](auto*,ICoreWebView2NavigationCompletedEventArgs* a)->HRESULT{
                    BOOL ok=FALSE;a->get_IsSuccess(&ok);
                    if(!ok)webError(false,gen);
                    else if(gen==wall.generation)enqueue(L"settings");
                    return S_OK;
                }).Get(),&token);
            if(FAILED(v.web->Navigate(url.c_str())))webError(false,gen);
        }
        return S_OK;
    });
    if(FAILED(env->CreateCoreWebView2Controller(parent,ready.Get())))webError(ui,gen);
}

void resetWall(){
    KillTimer(frame,Pointer);
    wall.close();loaded=false;age=0;previous={-1,-1};blocked=batteryBlocked=false;
}
bool paused(){return preview.empty()?(manualPause||blocked):previewPause;}
void configure(){
    if(!wall.web)return;
    wall.eval(L"document.querySelectorAll('canvas,#still').forEach(c=>c.style.filter='"+
        (brightness==100?L"none"s:L"brightness("+to_wstring(brightness)+L"%)")+L"')");
    auto code=L"(()=>{const l=window.wallpaperPropertyListener;if(!l)return;"s+
        L"l.applyGeneralProperties?.({fps:"+to_wstring(fps)+L"});"+
        L"l.applyUserProperties?.({mouselight:{value:"+flag(mouse)+L"},cursor:{value:"+
        (mouse?L"100":L"0")+L"},fill:{value:"+flag(fill)+L"},fit:{value:'"+
        (fill?L"cover":L"contain")+L"'}});l.setPaused?.("+flag(paused())+L")})()";
    wall.eval(code);
    previous={-1,-1};
    if(mouse&&!paused())SetTimer(frame,Pointer,33,nullptr);
    else KillTimer(frame,Pointer);
}
void pointer(){
    if(!wall.web||!mouse||paused())return;
    POINT pt;GetCursorPos(&pt);ScreenToClient(wall.h,&pt);
    RECT r{};GetClientRect(wall.h,&r);
    if(!PtInRect(&r,pt))pt={-1,-1};
    if(previous.x==pt.x&&previous.y==pt.y)return;
    previous=pt;
    if(pt.x<0){wall.eval(L"document.documentElement.dispatchEvent(new MouseEvent('mouseleave',{bubbles:true}))");return;}
    wall.eval(L"document.querySelector('canvas')?.dispatchEvent(new MouseEvent('mousemove',{bubbles:true,clientX:"+
        to_wstring(pt.x)+L"/devicePixelRatio,clientY:"+to_wstring(pt.y)+L"/devicePixelRatio}))");
}
void reconcile(){
    if(!env||quitting)return;
    bool old=waiting;
    waiting=desktop::engineRunning();
    if(preview.empty()){
        if(waiting||active.empty()||offlineScreen()){
            if(wall.h)resetWall();
        }else if(!failed){
            if(wall.h&&(!IsWindow(wall.h)||GetParent(wall.h)!=desktop::locate().parent))resetWall();
            if(!wall.h){
                auto h=desktop::attach(desktop::prepare(),selectedBounds());
                if(h)createView(wall,h,active);
                showState();
            }
            bool saving=pauseBattery&&preferences::onBattery();
            bool next=saving||(autoPause&&desktop::fullScreen(monitors,choice));
            if(next!=blocked||saving!=batteryBlocked){
                batteryBlocked=saving;blocked=next;configure();showState();
            }
        }
    }
    if(old!=waiting)showState();
    if(wall.web&&!loaded&&!paused()){
        auto gen=wall.generation;
        if(++age>=30){webError(false,gen);return;}
        wall.web->ExecuteScript(L"window.morimensError?'error':(window.morimensReady??(document.querySelector('canvas')?.width>300))",
            Callback<ICoreWebView2ExecuteScriptCompletedHandler>([gen](HRESULT,LPCWSTR json)->HRESULT{
                if(gen==wall.generation&&json){
                    if(!wcscmp(json,L"true")){loaded=true;showState();}
                    else if(!wcscmp(json,L"\"error\""))webError(false,gen);
                }
                return S_OK;
            }).Get());
    }
}


void present(){
    if(!panel.h&&env)createView(panel,frame,L"");
    ShowWindow(frame,IsIconic(frame)?SW_RESTORE:SW_SHOW);
    if(!IsWindowVisible(frame))ShowWindow(frame,SW_SHOW);
    SetForegroundWindow(frame);
}
void tray(DWORD mode){
    NOTIFYICONDATAW ni{sizeof(ni)};
    ni.hWnd=frame;ni.uID=1;ni.uFlags=NIF_ICON|NIF_TIP|NIF_MESSAGE;
    ni.hIcon=icon;ni.uCallbackMessage=Tray;
    wcscpy_s(ni.szTip,L"MorimensWallpaper");
    Shell_NotifyIconW(mode,&ni);
}
void exitApp(){
    quitting=true;
    cancelTask=true;
    KillTimer(frame,Watch);
    tray(NIM_DELETE);resetWall();panel.close();
    env.Reset();
    DestroyWindow(frame);
}
void reconcilePreview(const wstring& id){
    resetWall();preview=id;previewPause=false;
    if(!id.empty()){
        auto bounds=desktop::screen();
        int w=std::min(1080L,(bounds.right-bounds.left)*3/4);
        auto h=CreateWindowExW(0,L"MorimensSurface",(title(id)+L" · 窗口预览").c_str(),
             WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,CW_USEDEFAULT,CW_USEDEFAULT,w,w*9/16+40,
             nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        if(h){
            ShowWindow(h,SW_SHOW);createView(wall,h,id);
        }else preview.clear();
    }
    reconcile();showState();
}
void jobDone(){
    if(!job.joinable())return;
    job.join();busy.clear();
    if(!error.empty())note=error;
    else if(!updates.empty()){
        for(auto& row:items)
            if(local.count(row.id)&&std::none_of(updates.begin(),updates.end(),
                [&](const Item& fresh){return fresh.id==row.id;}))updates.push_back(row);
        items=updates;
        note=L"已同步 GitHub 清单，共 "+to_wstring(items.size())+L" 款壁纸。";
    }else{
        auto id=downloading.id;
        local[id]=result;save((L"sha_"+id).c_str(),result);
        note=downloading.title+L"已下载并校验。";
        if(preview==id||active==id){
            failed=false;reconcilePreview(preview);
        }
    }
    showState();
}
void handle(const wstring& command){
    auto split=command.find(L' ');
    auto cmd=command.substr(0,split),arg=split==wstring::npos?L"":command.substr(split+1);
    auto v=findItem(arg);
    if(cmd==L"ready"){panelReady=true;showState();return;}
    if(cmd==L"quit"){exitApp();return;}
    if(cmd==L"repo"){ShellExecuteW(frame,L"open",L"https://github.com/Bald-Potato/MorimensWallpaper",nullptr,nullptr,SW_SHOW);return;}
    if(cmd==L"folder"){ShellExecuteW(frame,L"open",library.c_str(),nullptr,nullptr,SW_SHOW);return;}
    if(cmd==L"sync"){startJob(nullptr);return;}
    if(cmd==L"get"&&v){startJob(v);return;}
    if(cmd==L"remove"&&v&&v->id!=active&&busy.empty()){
        if(MessageBoxW(frame,(L"移除本地的"+v->title+L"？可以随时重新下载。").c_str(),
            L"Morimens",MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)==IDYES){
            if(preview==arg)reconcilePreview(L"");
            if(DeleteFileW(v->path().c_str())||GetLastError()==ERROR_FILE_NOT_FOUND){
                local.erase(arg);save((L"sha_"+arg).c_str(),L"");note=L"已移除本地壁纸。";
            }else note=L"文件被占用，请稍后重试。";
        }
    }
    if(cmd==L"preview"||cmd==L"use"){
        if(!v||!local.count(arg))return;
        if(!(cmd==L"use"&&active==arg)&&digest(readFile(v->path()))!=local[arg]){
            local.erase(arg);
            if(active==arg){active.clear();save(L"active",L"");}
            note=L"本地文件缺失或已改变，请重新下载。";reconcilePreview(L"");return;
        }
        note.clear();failed=false;
        if(cmd==L"preview"){reconcilePreview(arg);return;}
        active=active==arg?L"":arg;
        save(L"active",active);manualPause=false;
        reconcilePreview(L"");return;
    }
    if(cmd==L"endpreview"){reconcilePreview(L"");present();return;}
    if(cmd==L"pause"){
        if(preview.empty())manualPause=!manualPause;
        else previewPause=!previewPause;
    }
    if(cmd==L"identify"){displays::identify(monitors,frame);return;}
    if(cmd==L"display"){
        bool valid=arg==L"primary"||arg==L"span";
        for(auto& screen:monitors)if(screen.key==arg)valid=true;
        if(valid&&choice!=arg){
            choice=arg;save(L"display",choice);failed=false;
            if(preview.empty())resetWall();
            note.clear();
        }
    }
    if(cmd==L"battery"){pauseBattery=!pauseBattery;save(L"battery",pauseBattery?L"1":L"0");}
    if(cmd==L"login"){
        bool enabled=preferences::setLogin(!startLogin);
        startLogin=preferences::startsAtLogin();
        note=enabled?(startLogin?L"登录时将从当前路径启动。移动程序后请重新开启。":L"已关闭登录启动。"):
            L"无法修改登录启动项，请检查程序路径长度和系统权限。";
    }
    if(cmd==L"light"){
        int value=_wtoi(arg.c_str());
        if(value>=20&&value<=100){brightness=value;save(L"brightness",arg);}
    }
    if(cmd==L"fit"){fill=!fill;save(L"fill",fill?L"1":L"0");}
    if(cmd==L"auto"){autoPause=!autoPause;save(L"auto",autoPause?L"1":L"0");}
    if(cmd==L"mouse"){mouse=!mouse;save(L"mouse",mouse?L"1":L"0");}
    if(cmd==L"fps"&&(arg==L"15"||arg==L"30"||arg==L"60")){fps=_wtoi(arg.c_str());save(L"fps",arg);}
    if(cmd!=L"settings")reconcile();
    configure();showState();
}
LRESULT CALLBACK surfaceProc(HWND h,UINT m,WPARAM w,LPARAM l){
    if(m==WM_CLOSE&&h==wall.h&&!preview.empty()){enqueue(L"endpreview");return 0;}
    if(m==WM_SIZE&&h==wall.h)wall.size();
    if(m==WM_NCHITTEST&&(GetWindowLongW(h,GWL_STYLE)&WS_CHILD))return HTTRANSPARENT;
    if(m==WM_DPICHANGED&&h==wall.h){
        if(preview.empty())PostMessageW(frame,Recheck,0,0);
        else if(wall.ctl)wall.ctl->NotifyParentWindowPositionChanged();
    }
    return DefWindowProcW(h,m,w,l);
}
LRESULT CALLBACK mainProc(HWND h,UINT m,WPARAM w,LPARAM l){
    if(m==taskbar&&taskbar){tray(NIM_ADD);PostMessageW(frame,Recheck,0,0);return 0;}
    switch(m){
    case WM_TIMER:
        if(w==Watch)reconcile();else if(w==Pointer)pointer();
        return 0;
    case WM_SIZE:if(w!=SIZE_MINIMIZED)panel.size();return 0;
    case WM_DPICHANGED:{
        auto r=(RECT*)l;
        SetWindowPos(h,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER|SWP_NOACTIVATE);
        if(panel.ctl)panel.ctl->NotifyParentWindowPositionChanged();
        return 0;
    }
    case WM_POWERBROADCAST:
        if(w==PBT_APMPOWERSTATUSCHANGE||w==PBT_APMRESUMEAUTOMATIC)reconcile();
        return TRUE;
    case WM_DISPLAYCHANGE:case Recheck:
        monitors=displays::enumerate();
        if(preview.empty()){resetWall();failed=false;reconcile();}
        showState();return 0;
    case WM_GETMINMAXINFO:{
        auto mi=(MINMAXINFO*)l;
        mi->ptMinTrackSize={520,430};return 0;
    }
    case WM_CLOSE:
        if(active.empty()&&preview.empty()&&busy.empty())exitApp();
        else{ShowWindow(h,SW_HIDE);panelReady=false;panel.close();}
        return 0;
    case WM_ENDSESSION:if(w)exitApp();return 0;
    case WM_DESTROY:PostQuitMessage(0);return 0;
    case Command:
        if(!commands.empty()){
            auto cmd=commands.front();commands.erase(commands.begin());handle(cmd);
        }
        return 0;
    case Progress:
        if(!busy.empty()){note=L"正在下载"+downloading.title+L" · "+to_wstring(w)+L"%";showState();}
        return 0;
    case Complete:jobDone();return 0;
    case ViewError:
        if(w&&l==panel.generation){
            MessageBoxW(h,L"无法打开主界面，请修复 Microsoft Edge WebView2 Runtime。",L"Morimens",MB_ICONERROR);
            exitApp();
        }else if(!w&&l==wall.generation){
            bool wasPreview=!preview.empty();preview.clear();resetWall();
            failed=!wasPreview;note=L"画面加载失败，请检查显卡和 WebView2。";
            present();showState();
        }
        return 0;
    case Tray:
        if(l==WM_LBUTTONUP){present();return 0;}
        if(l==WM_RBUTTONUP){
            HMENU menu=CreatePopupMenu();
            AppendMenuW(menu,MF_STRING,1,L"打开 Morimens");
            AppendMenuW(menu,MF_STRING|((preview.empty()&&(active.empty()||waiting))?MF_GRAYED:0),2,(preview.empty()?manualPause:previewPause)?L"继续播放":L"暂停播放");
            AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
            AppendMenuW(menu,MF_STRING,3,L"退出 Morimens");
            POINT pt;GetCursorPos(&pt);SetForegroundWindow(h);
            auto choice=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,pt.x,pt.y,0,h,nullptr);
            DestroyMenu(menu);
            if(choice==1)present();
            if(choice==2)enqueue(L"pause");
            if(choice==3)enqueue(L"quit");
        }
        return 0;
    }
    return DefWindowProcW(h,m,w,l);
}
void missingRuntime(){
    if(MessageBoxW(frame,L"Morimens 需要 Microsoft Edge WebView2 Runtime。是否打开微软官网下载页？",
        L"Morimens",MB_YESNO|MB_ICONINFORMATION)==IDYES)
        ShellExecuteW(nullptr,L"open",L"https://developer.microsoft.com/microsoft-edge/webview2/",nullptr,nullptr,SW_SHOW);
    exitApp();
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR args,int){
    auto lock=CreateMutexW(nullptr,FALSE,L"Local\\MorimensWallpaper.BaldPotato");
    if(!lock||GetLastError()==ERROR_ALREADY_EXISTS){
        auto h=FindWindowW(appClass,nullptr);
        if(h)PostMessageW(h,Tray,0,WM_LBUTTONUP);
        return 0;
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 1;
    PWSTR dir=nullptr;
    if(FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData,0,nullptr,&dir)))return 1;
    home=fs::path(dir)/L"MorimensWallpaper";CoTaskMemFree(dir);
    library=home/L"library";
    try{fs::create_directories(library);readPrefs();}
    catch(...){MessageBoxW(nullptr,L"无法访问本地壁纸目录。",L"Morimens",MB_ICONERROR);return 1;}
    icon=LoadIconW(instance,MAKEINTRESOURCEW(1));
    WNDCLASSEXW wc{sizeof(wc)};
    wc.hInstance=instance;wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    wc.hIcon=icon;wc.lpszClassName=appClass;wc.lpfnWndProc=mainProc;
    wc.hbrBackground=(HBRUSH)GetStockObject(BLACK_BRUSH);
    RegisterClassExW(&wc);
    wc.lpfnWndProc=displays::badgeProc;wc.lpszClassName=L"MorimensDisplayBadge";
    RegisterClassExW(&wc);
    wc.lpfnWndProc=surfaceProc;wc.lpszClassName=L"MorimensSurface";
    RegisterClassExW(&wc);
    RECT work{};SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
    int w=std::min<int>(MulDiv(900,GetDpiForSystem(),96),work.right-work.left);
    int h=std::min<int>(MulDiv(714,GetDpiForSystem(),96),work.bottom-work.top);
    frame=CreateWindowExW(0,appClass,L"MorimensWallpaper",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
        (work.left+work.right-w)/2,(work.top+work.bottom-h)/2,w,h,nullptr,nullptr,instance,nullptr);
    if(!frame)return 1;
    taskbar=RegisterWindowMessageW(L"TaskbarCreated");
    tray(NIM_ADD);
    if(active.empty()||wcscmp(args,L"--tray"))present();
    auto hr=CreateCoreWebView2EnvironmentWithOptions(nullptr,(home/L"WebView2").c_str(),nullptr,
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
          [](HRESULT hr,ICoreWebView2Environment* e)->HRESULT{
            if(quitting)return S_OK;
            if(FAILED(hr)||!e){missingRuntime();return S_OK;}
            env=e;if(IsWindowVisible(frame))createView(panel,frame,L"");
            reconcile();SetTimer(frame,Watch,1200,nullptr);
            return S_OK;
        }).Get());
    if(FAILED(hr))missingRuntime();
    MSG msg{};
    while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}
    CoUninitialize();
    if(job.joinable()){job.detach();ExitProcess(0);}
    CloseHandle(lock);
    return 0;
}
