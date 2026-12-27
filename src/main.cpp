#define NOMINMAX
#include "library.h"
#include "desktop.h"
#include "viewport.h"
#include "recovery.h"
#include <windowsx.h>
#include "imports.h"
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
               Recheck=WM_APP+5, ViewError=WM_APP+6, BrowserLost=WM_APP+7;
constexpr UINT Watch=1, Pointer=2;
constexpr auto appClass=L"MorimensWallpaper_Main";
HWND frame;
HICON icon;
UINT taskbar;
ComPtr<ICoreWebView2Environment> env;
vector<Item> items;
std::map<wstring,wstring> local;
wstring preview,busy,note,ini;
bool waiting=false,panelReady=false,quitting=false,startLogin=false;
constexpr UINT Persist=3, Retry=4;
Recovery recovery;
wstring reopenPreview;
bool silent=false,checkAtStart=false,closeToTray=true;
bool rendererPending=false,rendererFailed=false,trayReady=false;
void ensureRenderer();
vector<displays::Screen> monitors;
wstring choice=L"primary";
RECT selectedBounds(){return displays::target(monitors,choice);}
bool offlineScreen(){auto bounds=selectedBounds();return IsRectEmpty(&bounds);}
std::thread job;
vector<Item> updates;
wstring result,error;
Item downloading;
std::vector<wstring> commands;

HWND previewWindow=nullptr,gestureLayer=nullptr;
bool editPreview=true;
RECT previewBounds(HWND h);
void layoutPreview();
void paintToolbar();
void closePreview();
struct View {
    HWND h{};
    wstring key,id;
    POINT previous{-1,-1};
    bool failed=false,blocked=false,batteryBlocked=false,loaded=false,navigated=false;
    unsigned age=0;
    RECT bounds{};
    ComPtr<ICoreWebView2Controller> ctl;
    ComPtr<ICoreWebView2> web;
    unsigned generation=0;
    void size(){
        RECT r{};
        if(ctl&&GetClientRect(h,&r)&&r.right&&r.bottom){
            if(h==previewWindow)r=previewBounds(h);
            ctl->put_Bounds(r);
        }
    }
    void close(){
        ++generation;
        if(ctl)ctl->Close();
        web.Reset();ctl.Reset();
        if(h&&h!=frame&&IsWindow(h))DestroyWindow(h);
        h=nullptr;id.clear();previous={-1,-1};
        loaded=navigated=blocked=batteryBlocked=false;age=0;
    }
    void eval(const wstring& code){
        if(web)web->ExecuteScript(code.c_str(),nullptr);
    }
} panel,previewView;
// Node addresses stay valid for pending WebView2 callbacks even after hot unplug.
struct Output {
    playback::Profile prefs;
    View view;
    bool dirty=false;
};
std::map<wstring,Output> outputs;
bool previewPaused=false;
Output& selected(){return outputs.at(choice);}
bool enabled(const wstring& key){return playback::enabled(choice,key);}
playback::Framing& crop(const wstring& key,const wstring& id){
    return playback::framing(ini,key,outputs.at(key).prefs,id);
}
void persist(){
    if(frame)KillTimer(frame,Persist);
    for(auto& [key,out]:outputs)if(out.dirty){
        if(playback::store(ini,key,out.prefs))out.dirty=false;
        else note=L"设置无法保存，请检查本地文件夹的写入权限。";
    }
}
void changed(const wstring& key,bool immediate=true){
    outputs.at(key).dirty=true;
    if(immediate)persist();
    else SetTimer(frame,Persist,280,nullptr);
}
void loadOutput(const wstring& key){
    auto [it,added]=outputs.try_emplace(key);
    if(!added)return;
    auto& o=it->second;o.view.key=key;
    o.prefs=playback::load(ini,key);
    if(!local.count(o.prefs.active))o.prefs.active.clear();
}
void discover(){
    monitors=displays::enumerate();
    for(auto& screen:monitors)loadOutput(screen.key);
}
bool assigned(const wstring& id){
    for(auto& [key,out]:outputs)
        if(enabled(key)&&out.prefs.active==id)return true;
    return false;
}
bool anyActive(){
    for(auto& [key,out]:outputs)
        if(enabled(key)&&!out.prefs.active.empty())return true;
    return false;
}
void clearAssignments(const wstring& id){
    for(auto& [key,out]:outputs)if(out.prefs.active==id){
        out.view.close();out.prefs.active.clear();out.dirty=true;
    }
    persist();
}
wstring editingId(){return preview.empty()?selected().prefs.active:preview;}
bool isPaused(View& view){
    if(&view==&previewView)return previewPaused;
    return outputs.at(view.key).prefs.paused||view.blocked;
}
void configure(View&);
void showState();
void updatePointerTimer();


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
    auto display=pref(L"display");
    if(display==L"span"||hashValid(display))choice=display;
    startLogin=preferences::startsAtLogin();
    silent=pref(L"silent")==L"1";
    checkAtStart=pref(L"checkAtStart")==L"1";
    closeToTray=pref(L"closeToTray")!=L"0";
    imports::load(items);
    for(auto& item:items)if(item.imported())local[item.id]=L"bookmark";
    loadOutput(L"primary");loadOutput(L"span");loadOutput(choice);discover();
    // Import the single 1.2 target once, leaving unassigned monitors untouched.
    if(!playback::exists(ini,choice)&&pref(L"profiles")!=L"1"){
        if(playback::independent(choice))save(L"splitUsed",L"1");
        auto& p=selected().prefs;
        auto last=pref(L"active");
        if(findItem(last)&&local.count(last))p.active=last;
        p.mouse=pref(L"mouse")!=L"0";p.autoPause=pref(L"auto")!=L"0";
        p.battery=pref(L"battery")==L"1";
        int rate=_wtoi(pref(L"fps").c_str()),light=_wtoi(pref(L"brightness").c_str());
        if(rate==60||rate==15)p.fps=rate;
        if(light>=20&&light<=100)p.brightness=light;
        crop(choice,p.active).fill=pref(L"fill")!=L"0";
        changed(choice);
        if(!selected().dirty)save(L"profiles",L"1");
    }
}
void switchOutput(const wstring& key){
    if(choice==key)return;
    persist();
    auto& old=selected().prefs;
    // First transition into split mode keeps the current primary assignment.
    if(!playback::independent(choice)&&playback::independent(key)&&pref(L"splitUsed")!=L"1"){
        for(auto& monitor:monitors)if(monitor.primary&&!playback::exists(ini,monitor.key)){
            crop(choice,old.active);
            outputs.at(monitor.key).prefs=old;
            changed(monitor.key);
        }
    }
    if(!playback::independent(key)&&!playback::exists(ini,key)){
        crop(choice,old.active);
        outputs.at(key).prefs=old;
        changed(key);
    }
    if(playback::independent(key))save(L"splitUsed",L"1");
    closePreview();
    choice=key;save(L"display",key);note.clear();
}
wstring label(const wstring& key){
    if(key==L"primary")return L"主屏";
    if(key==L"span")return L"跨屏";
    for(auto& s:monitors)if(s.key==key)return L"显示器 "+to_wstring(s.number);
    return L"已断开的显示器";
}
wstring targetsJson(){
    wstring result=L"[";
    for(auto& screen:monitors){
        auto& out=outputs.at(screen.key);
        auto& p=out.prefs;auto& v=out.view;
        if(result.size()>1)result+=L",";
        result+=LR"({"id":")"+screen.key+LR"(","number":)"+to_wstring(screen.number)+
            LR"(,"primary":)"+flag(screen.primary)+LR"(,"size":")"+displays::resolution(screen.bounds)+
            LR"(","title":")"+imports::escaped(title(p.active))+LR"(","paused":)"+flag(p.paused||v.blocked)+
            LR"(,"failed":)"+flag(v.failed)+L"}";
    }
    return result+L"]";
}
void showState(){
    if(!panelReady||!panel.web)return;
    auto& p=selected().prefs;auto& v=selected().view;
    auto& settings=crop(choice,editingId());
    auto active=p.active;
    wstring state;
    if(!preview.empty())state=(previewPaused?L"预览暂停 · ":L"窗口预览 · ")+title(preview)+L"（"+label(choice)+L"）";
    else if(offlineScreen())state=L"显示器已断开，重连后自动恢复。其他显示器不受影响。";
    else if(waiting)state=L"已为 Wallpaper Engine 让位。退出它后自动恢复播放，当前仍可预览和调整。";
    else if(active.empty())state=L"选择一张壁纸，点击应用按钮即可在"+label(choice)+L"上播放。";
    else if(v.failed)state=L"加载失败，请检查壁纸文件，或重新应用。";
    else if(!v.h)state=L"正在等待桌面就绪…";
    else if(v.batteryBlocked)state=L"电池供电，已暂停 · "+title(active);
    else if(p.paused||v.blocked)state=(v.blocked?L"全屏暂停 · ":L"已暂停 · ")+title(active);
    else state=(v.loaded?L"正在播放 · ":L"正在加载 · ")+title(active);
    auto bounds=selectedBounds();
    auto json=L"{\"status\":\""+imports::escaped(state)+L"\",\"note\":\""+imports::escaped(note)+L"\",\"active\":\""+active+
        L"\",\"busy\":\""+busy+L"\",\"wait\":"+flag(waiting||offlineScreen())+L",\"paused\":"+flag(preview.empty()?p.paused:previewPaused)+L",\"preview\":"+flag(!preview.empty())+
        L",\"fps\":"+to_wstring(p.fps)+L",\"fill\":"+flag(settings.fill)+L",\"mouse\":"+flag(p.mouse)+
        L",\"auto\":"+flag(p.autoPause)+L",\"battery\":"+flag(p.battery)+
        L",\"edit\":\""+editingId()+L"\",\"width\":"+to_wstring(bounds.right-bounds.left)+L",\"height\":"+to_wstring(bounds.bottom-bounds.top)+
        L",\"zoom\":"+to_wstring(settings.zoom)+L",\"x\":"+to_wstring(settings.x)+L",\"y\":"+to_wstring(settings.y)+
        L",\"screens\":"+targetsJson()+
        L",\"silent\":"+flag(silent)+L",\"checkAtStart\":"+flag(checkAtStart)+
        L",\"closeToTray\":"+flag(closeToTray)+L",\"login\":"+flag(startLogin)+L",\"brightness\":"+to_wstring(p.brightness)+
        L",\"display\":\""+choice+L"\""+
        L",\"items\":[";
    bool first=true;
    for(auto& v:items){
        bool exists=local.count(v.id)!=0;
        if(!first)json+=L",";
        first=false;
        json+=L"{\"id\":\""+v.id+L"\",\"title\":\""+imports::escaped(v.title)+L"\",\"ext\":\""+v.ext+
              L"\",\"imported\":"+flag(v.imported())+L",\"project\":"+flag(v.project)+
              L",\"bytes\":"+to_wstring(v.bytes)+L",\"local\":"+flag(exists)+
              L",\"update\":"+flag(!v.imported()&&exists&&local[v.id]!=v.sha)+L",\"used\":"+flag(assigned(v.id))+L"}";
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
void webError(View* owner,unsigned gen){
    PostMessageW(frame,ViewError,reinterpret_cast<WPARAM>(owner),gen);
}
void createView(View& view,HWND parent,const wstring& id){
    view.h=parent;view.id=id;view.failed=false;
    bool ui=id.empty();
    Item doc{};
    if(!ui)doc=*findItem(id);
    unsigned gen=++view.generation;
    auto ready=Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
      [ui,gen,id,doc,owner=&view](HRESULT hr,ICoreWebView2Controller* ctl)->HRESULT{
        View& v=*owner;
        if(v.generation!=gen||quitting){if(ctl)ctl->Close();return S_OK;}
        if(FAILED(hr)||!ctl||FAILED(ctl->get_CoreWebView2(&v.web))){webError(owner,gen);return S_OK;}
        v.ctl=ctl;v.size();ctl->put_IsVisible(TRUE);
        if(owner==&previewView)layoutPreview();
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
        wstring url=ui?L"about:blank":doc.imported()?imports::origin(doc)+L"index.html":
                    L"https://morimens.invalid/"+id+L".html?h="+local.at(id);
        v.web->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>(
            [url,firstPanelNavigation=ui](auto*,ICoreWebView2NavigationStartingEventArgs* a) mutable ->HRESULT{
                if(firstPanelNavigation){firstPanelNavigation=false;return S_OK;}
                LPWSTR uri=nullptr;a->get_Uri(&uri);
                if(!uri||url!=uri||url==L"about:blank")a->put_Cancel(TRUE);
                CoTaskMemFree(uri);return S_OK;
            }).Get(),&token);
        v.web->add_ProcessFailed(Callback<ICoreWebView2ProcessFailedEventHandler>(
            [owner,gen](auto*,ICoreWebView2ProcessFailedEventArgs* a)->HRESULT{
                COREWEBVIEW2_PROCESS_FAILED_KIND kind{};
                a->get_ProcessFailedKind(&kind);
                if(kind==COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED)
                    PostMessageW(frame,BrowserLost,reinterpret_cast<WPARAM>(owner),gen);
                else if(kind==COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED)webError(owner,gen);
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
            if(FAILED(v.web->NavigateToString(wide(resource(101)).c_str())))webError(owner,gen);
        }else{
            ComPtr<ICoreWebView2_3> map;
            if(!doc.imported()&&(FAILED(v.web.As(&map))||FAILED(map->SetVirtualHostNameToFolderMapping(
                L"morimens.invalid",library.c_str(),COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_DENY)))){
                webError(owner,gen);return S_OK;
            }
            if(FAILED(v.web->AddWebResourceRequestedFilter(L"*",COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL))){
                webError(owner,gen);return S_OK;
            }
            if(FAILED(v.web->add_WebResourceRequested(Callback<ICoreWebView2WebResourceRequestedEventHandler>(
                [url,doc](auto*,ICoreWebView2WebResourceRequestedEventArgs* a)->HRESULT{
                    ComPtr<ICoreWebView2WebResourceRequest> req;a->get_Request(&req);
                    LPWSTR uri=nullptr;req->get_Uri(&uri);
                    bool ok=uri&&(doc.imported()?imports::respond(env.Get(),a,doc,uri):url==uri);
                    if(!ok){
                        ComPtr<ICoreWebView2WebResourceResponse> deny;
                        env->CreateWebResourceResponse(nullptr,403,L"Forbidden",L"",&deny);
                        a->put_Response(deny.Get());
                    }
                    CoTaskMemFree(uri);return S_OK;
                }).Get(),&token))){webError(owner,gen);return S_OK;}
            v.web->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>(
                [gen,doc,owner](auto*,ICoreWebView2NavigationCompletedEventArgs* a)->HRESULT{
                    BOOL ok=FALSE;a->get_IsSuccess(&ok);
                    if(!ok)webError(owner,gen);
                    else if(gen==owner->generation){
                        owner->loaded=doc.imported();owner->navigated=true;
                        owner->eval(wide(resource(104)));
                        configure(*owner);showState();
                    }
                    return S_OK;
                }).Get(),&token);
            if(doc.imported()){
                auto ready=Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>(
                    [gen,url,owner](HRESULT hr,LPCWSTR)->HRESULT{
                        if(gen!=owner->generation||!owner->web)return S_OK;
                        if(FAILED(hr)||FAILED(owner->web->Navigate(url.c_str())))webError(owner,gen);
                        return S_OK;
                    });
                if(FAILED(v.web->AddScriptToExecuteOnDocumentCreated(wide(resource(103)).c_str(),ready.Get())))
                    webError(owner,gen);
            }else if(FAILED(v.web->Navigate(url.c_str())))webError(owner,gen);
        }
        return S_OK;
    });
    if(FAILED(env->CreateCoreWebView2Controller(parent,ready.Get())))webError(&view,gen);
}

void applyCrop(View& view){
    if(!view.navigated||!view.web)return;
    auto* item=findItem(view.id);if(!item)return;
    auto& f=crop(view.key,view.id);
    view.eval(L"window.morimensFrame?.("+to_wstring(f.zoom)+L","+to_wstring(f.x)+L","+
        to_wstring(f.y)+L","+flag(!item->imported()&&playback::aspect(view.id)>0)+L")");
}
void framingChanged(){
    changed(choice,false);
    if(editingId()==selected().prefs.active)applyCrop(selected().view);
    applyCrop(previewView);
    paintToolbar();
    // A drag can deliver hundreds of events. Keep the gallery out of this hot path.
    if(panelReady&&panel.web){
        auto& f=crop(choice,editingId());
        auto delta=L"{\"crop\":true,\"zoom\":"+to_wstring(f.zoom)+L",\"x\":"+to_wstring(f.x)+
                   L",\"y\":"+to_wstring(f.y)+L"}";
        panel.web->PostWebMessageAsJson(delta.c_str());
    }
}
void resetFraming(){
    auto& f=crop(choice,editingId());
    f.zoom=100;f.x=f.y=0;
    framingChanged();
}
void updatePointerTimer(){
    auto accepts=[](View& v){
        return v.navigated&&outputs.at(v.key).prefs.mouse&&!isPaused(v);
    };
    bool enabled=!editPreview&&accepts(previewView);
    for(auto& [key,out]:outputs)enabled|=accepts(out.view);
    if(enabled)SetTimer(frame,Pointer,33,nullptr);else KillTimer(frame,Pointer);
}
void configure(View& view){
    if(!view.web||!view.navigated)return;
    auto current=findItem(view.id);if(!current)return;
    auto& p=outputs.at(view.key).prefs;
    auto& f=crop(view.key,view.id);
    if(current->imported()){
        view.eval(L"window.morimensConfigure?.("+flag(isPaused(view))+L","+to_wstring(p.fps)+L","+to_wstring(p.brightness)+L")");
    }else view.eval(L"document.querySelectorAll('canvas,#still').forEach(c=>c.style.filter='"+
        (p.brightness==100?L"none"s:L"brightness("+to_wstring(p.brightness)+L"%)")+L"')");
    auto code=L"(()=>{const l=window.wallpaperPropertyListener;if(!l)return;"s+
        L"l.applyGeneralProperties?.({fps:"+to_wstring(p.fps)+L"});"+
        L"l.applyUserProperties?.({mouselight:{value:"+flag(p.mouse)+L"},cursor:{value:"+
        (p.mouse?L"100":L"0")+L"},fill:{value:"+flag(f.fill)+L"},fit:{value:'"+
        (f.fill?L"cover":L"contain")+L"'}});l.setPaused?.("+flag(isPaused(view))+L")})()";
    view.eval(code);
    applyCrop(view);view.previous={-1,-1};
    updatePointerTimer();
}
void routePointer(View& view,POINT pt){
    if(!view.navigated||!outputs.at(view.key).prefs.mouse||isPaused(view))return;
    ScreenToClient(view.h,&pt);
    RECT r{};GetClientRect(view.h,&r);
    if(&view==&previewView)r=previewBounds(view.h);
    if(!PtInRect(&r,pt))pt={-1,-1};
    else {pt.x-=r.left;pt.y-=r.top;}
    if(view.previous.x==pt.x&&view.previous.y==pt.y)return;
    view.previous=pt;
    if(pt.x<0){view.eval(L"document.documentElement.dispatchEvent(new MouseEvent('mouseleave',{bubbles:true}))");return;}
    auto current=findItem(view.id);
    auto target=current&&current->imported()?L"(document.elementFromPoint(x,y)||window)":L"document.querySelector('canvas')";
    view.eval(L"(()=>{const x="+to_wstring(pt.x)+L"/devicePixelRatio,y="+to_wstring(pt.y)+L"/devicePixelRatio;"+
        target+L"?.dispatchEvent(new MouseEvent('mousemove',{bubbles:true,clientX:x,clientY:y}))})()");
}
void pointer(){
    POINT pt{};if(!GetCursorPos(&pt))return;
    for(auto& [key,out]:outputs)routePointer(out.view,pt);
    if(!editPreview)routePointer(previewView,pt);
}
void pollReady(View& v){
    if(!v.web||v.loaded||isPaused(v)||!v.navigated)return;
    auto gen=v.generation;
    if(++v.age>=30){webError(&v,gen);return;}
    v.web->ExecuteScript(L"window.morimensError?'error':(window.morimensReady??(document.querySelector('canvas')?.width>300))",
        Callback<ICoreWebView2ExecuteScriptCompletedHandler>([gen,owner=&v](HRESULT,LPCWSTR json)->HRESULT{
            if(gen==owner->generation&&json){
                if(!wcscmp(json,L"true")){owner->loaded=true;showState();}
                else if(!wcscmp(json,L"\"error\""))webError(owner,gen);
            }
            return S_OK;
        }).Get());
}
void reconcile(){
    if(quitting)return;
    if(!env){
        if(!rendererPending&&!rendererFailed&&anyActive()&&!desktop::engineRunning())ensureRenderer();
        return;
    }
    bool old=waiting;
    waiting=desktop::engineRunning();
    bool redraw=old!=waiting;
    desktop::Layer layer{};
    if(!waiting&&anyActive())layer=desktop::locate();
    // Tear down obsolete surfaces first: there must be no overlap when switching modes.
    for(auto& [key,out]:outputs){
        auto& v=out.view;
        if(!v.h)continue;
        auto rect=displays::target(monitors,key);
        if(waiting||!enabled(key)||v.id!=out.prefs.active||!EqualRect(&rect,&v.bounds)||
            !IsWindow(v.h)||GetParent(v.h)!=layer.parent){
            v.close();redraw=true;
        }
    }
    if(!waiting)for(auto& [key,out]:outputs){
        auto& v=out.view;auto& p=out.prefs;
        if(!enabled(key)||p.active.empty()||v.failed)continue;
        auto area=displays::target(monitors,key);
        if(IsRectEmpty(&area))continue;
        if(!v.h){
            auto row=findItem(p.active);
            if(!row||(row->imported()&&!imports::regular(row->source))){
                v.failed=true;note=label(key)+L"找不到壁纸。恢复源文件后可重载。";redraw=true;continue;
            }
            if(!layer.parent)layer=desktop::prepare();
            auto h=desktop::attach(layer,area);
            if(!h)continue;
            v.bounds=area;createView(v,h,p.active);redraw=true;
        }
        bool saving=p.battery&&preferences::onBattery();
        bool next=saving||(p.autoPause&&desktop::fullScreen(monitors,key));
        if(next!=v.blocked||saving!=v.batteryBlocked){
            v.batteryBlocked=saving;v.blocked=next;configure(v);redraw=true;
        }
        pollReady(v);
    }
    pollReady(previewView);
    if(redraw){updatePointerTimer();showState();}
}


void present(){
    if(!panel.h&&env)createView(panel,frame,L"");
    ShowWindow(frame,IsIconic(frame)?SW_RESTORE:SW_SHOW);
    if(!IsWindowVisible(frame))ShowWindow(frame,SW_SHOW);
    SetForegroundWindow(frame);
    if(!env)ensureRenderer();
}
void tray(DWORD mode){
    NOTIFYICONDATAW ni{sizeof(ni)};
    ni.hWnd=frame;ni.uID=1;ni.uFlags=NIF_ICON|NIF_TIP|NIF_MESSAGE;
    ni.hIcon=icon;ni.uCallbackMessage=Tray;
    wcscpy_s(ni.szTip,L"MorimensWallpaper");
    trayReady=Shell_NotifyIconW(mode,&ni)&&mode!=NIM_DELETE;
}
void exitApp(){
    quitting=true;
    cancelTask=true;
    KillTimer(frame,Watch);
    tray(NIM_DELETE);persist();closePreview();
    KillTimer(frame,Pointer);
    for(auto& [key,out]:outputs)out.view.close();
    panel.close();
    env.Reset();
    DestroyWindow(frame);
}
int units(HWND h,int px){return MulDiv(px,GetDpiForWindow(h),96);}
RECT barBounds(HWND h){
    RECT r{};GetClientRect(h,&r);r.top=std::max(0L,r.bottom-units(h,52));return r;
}
RECT previewBounds(HWND h){
    RECT area{};GetClientRect(h,&area);area.bottom=barBounds(h).top;
    return playback::fitPreview(area,selectedBounds());
}
void paintToolbar(){
    if(!previewWindow)return;
    auto r=barBounds(previewWindow);InvalidateRect(previewWindow,&r,FALSE);
}
void layoutPreview(){
    if(!previewWindow)return;
    auto r=previewBounds(previewWindow);
    previewView.size();
    if(gestureLayer)SetWindowPos(gestureLayer,HWND_TOP,r.left,r.top,r.right-r.left,r.bottom-r.top,
        SWP_NOACTIVATE|(editPreview?SWP_SHOWWINDOW:SWP_HIDEWINDOW));
    InvalidateRect(previewWindow,nullptr,TRUE);
}
RECT actionRect(HWND h,int n){
    auto r=barBounds(h);
    r.right-=units(h,12+n*90);r.left=r.right-units(h,80);
    r.top+=units(h,9);r.bottom-=units(h,9);return r;
}
void drawPreviewBar(HWND h){
    PAINTSTRUCT ps{};auto dc=BeginPaint(h,&ps);auto r=barBounds(h);
    auto brush=(HBRUSH)GetStockObject(DC_BRUSH);
    SetDCBrushColor(dc,RGB(24,34,42));FillRect(dc,&r,brush);
    auto font=CreateFontW(-units(h,14),0,0,0,FW_MEDIUM,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Microsoft YaHei UI");
    auto old=SelectObject(dc,font);auto pen=SelectObject(dc,GetStockObject(NULL_PEN));
    auto prevBrush=SelectObject(dc,brush);SetBkMode(dc,TRANSPARENT);
    for(int i=0;i<3;i++){
        auto b=actionRect(h,i);
        SetDCBrushColor(dc,i?RGB(45,60,70):RGB(160,227,216));
        RoundRect(dc,b.left,b.top,b.right,b.bottom,units(h,12),units(h,12));
        SetTextColor(dc,i?RGB(231,241,244):RGB(15,42,41));
        auto label=i==0?L"完成":i==1?L"重置":editPreview?L"交互":L"调整构图";
        DrawTextW(dc,label,-1,&b,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    }
    auto& f=crop(choice,editingId());
    auto text=to_wstring(f.zoom)+(editPreview?L"%    拖动平移  ·  滚轮缩放":L"%    壁纸交互模式");
    r.left+=units(h,15);r.right=actionRect(h,2).left-units(h,8);
    SetTextColor(dc,RGB(216,232,235));DrawTextW(dc,text.c_str(),-1,&r,DT_LEFT|DT_END_ELLIPSIS|DT_VCENTER|DT_SINGLELINE);
    SelectObject(dc,old);SelectObject(dc,pen);SelectObject(dc,prevBrush);DeleteObject(font);EndPaint(h,&ps);
}
void toolbarClick(HWND h,int x,int y){
    for(int i=0;i<3;i++){
        auto b=actionRect(h,i);
        if(!PtInRect(&b,{x,y}))continue;
        if(i==0)enqueue(L"endpreview");
        else if(i==1)resetFraming();
        else{
            editPreview=!editPreview;
            if(editPreview)SetFocus(h);
            layoutPreview();updatePointerTimer();
        }
        return;
    }
}
// This native input layer stays outside the page and does not grant HTML a bridge.
LRESULT CALLBACK previewGesture(HWND h,UINT m,WPARAM w,LPARAM l){
    static POINT start{};
    static playback::Framing initial{};
    static int wheel=0;
    if(m==WM_CREATE)wheel=0;
    if(m==WM_SETCURSOR){SetCursor(LoadCursorW(nullptr,IDC_SIZEALL));return TRUE;}
    if(!previewWindow||preview.empty())return DefWindowProcW(h,m,w,l);
    if(m==WM_LBUTTONDOWN||m==WM_MOUSEMOVE||m==WM_LBUTTONUP||m==WM_MOUSEWHEEL){
        auto r=previewBounds(previewWindow);int width=r.right-r.left,height=r.bottom-r.top;
        if(!editPreview||width<=0||height<=0)return 0;
        auto& f=crop(choice,preview);double ratio=playback::aspect(preview);
        POINT pt{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
        if(m==WM_MOUSEWHEEL){
            ScreenToClient(previewWindow,&pt);if(!PtInRect(&r,pt))return 0;
            wheel+=GET_WHEEL_DELTA_WPARAM(w);
            int steps=wheel/WHEEL_DELTA;wheel%=WHEEL_DELTA;
            if(steps){
                if(GetCapture()==gestureLayer)ReleaseCapture();
                int unit=(GET_KEYSTATE_WPARAM(w)&MK_CONTROL)?1:5;
                playback::zoomAt(f,width,height,ratio,f.zoom+steps*unit,pt.x-r.left,pt.y-r.top);
                framingChanged();
            }
        }else if(m==WM_LBUTTONDOWN){
            SetForegroundWindow(previewWindow);SetFocus(previewWindow);
            start=pt;initial=f;SetCapture(h);
        }else if(GetCapture()==h){
            f=initial;
            playback::drag(f,playback::limits(width,height,ratio,f),pt.x-start.x,pt.y-start.y);
            framingChanged();
            if(m==WM_LBUTTONUP){ReleaseCapture();persist();}
        }
        return 0;
    }
    if(m==WM_RBUTTONUP){resetFraming();return 0;}
    return DefWindowProcW(h,m,w,l);
}
void closePreview(){
    HWND h=previewWindow;
    if(gestureLayer&&GetCapture()==gestureLayer)ReleaseCapture();
    previewWindow=gestureLayer=nullptr;
    previewView.close();
    if(h&&IsWindow(h))DestroyWindow(h);
    preview.clear();previewPaused=false;updatePointerTimer();
}
void openPreview(const wstring& id){
    // The caller can pass the current preview string itself.
    wstring copy=id;closePreview();preview=copy;editPreview=true;
    auto bounds=selectedBounds();
    if(IsRectEmpty(&bounds))bounds=desktop::screen();
    RECT work{};SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
    auto box=playback::fitPreview({0,0,(work.right-work.left)*7/10,(work.bottom-work.top)*7/10},bounds);
    int width=std::max<int>(units(frame,530),box.right-box.left);
    int height=std::max<int>(units(frame,230),box.bottom-box.top)+units(frame,52);
    DWORD style=WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN;
    RECT window{0,0,width,height};AdjustWindowRectExForDpi(&window,style,FALSE,0,GetDpiForWindow(frame));
    auto caption=title(preview)+L"  ·  "+label(choice)+L"  ·  "+displays::resolution(bounds);
    previewWindow=CreateWindowExW(0,L"MorimensSurface",caption.c_str(),style,CW_USEDEFAULT,CW_USEDEFAULT,
        window.right-window.left,window.bottom-window.top,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(previewWindow){
        gestureLayer=CreateWindowExW(WS_EX_LAYERED,L"MorimensGesture",L"",WS_CHILD|WS_VISIBLE,0,0,1,1,
            previewWindow,nullptr,GetModuleHandleW(nullptr),nullptr);
        if(!gestureLayer||!SetLayeredWindowAttributes(gestureLayer,0,1,LWA_ALPHA))editPreview=false;
        previewView.key=choice;
        ShowWindow(previewWindow,SW_SHOW);createView(previewView,previewWindow,preview);layoutPreview();
    }else{preview.clear();note=L"无法创建预览窗口。";}
    showState();
}
void reloadItem(const wstring& id){
    for(auto& [key,out]:outputs)if(out.prefs.active==id){out.view.close();out.view.failed=false;}
    if(preview==id)openPreview(id);
    reconcile();showState();
}

void jobDone(){
    if(!job.joinable())return;
    job.join();busy.clear();
    if(!error.empty())note=error;
    else if(!updates.empty()){
        auto remoteCount=updates.size();
        for(auto& row:items)
            if(local.count(row.id)&&std::none_of(updates.begin(),updates.end(),
                [&](const Item& fresh){return fresh.id==row.id;}))updates.push_back(row);
        items=updates;
        note=L"已同步 GitHub 清单，共 "+to_wstring(remoteCount)+L" 款壁纸。";
    }else{
        auto id=downloading.id;
        local[id]=result;save((L"sha_"+id).c_str(),result);
        note=downloading.title+L"已下载并校验。";
        reloadItem(id);
    }
    showState();
}
void addLocal(const fs::path& file,bool project){
    auto row=imports::makeItem(file,project);
    auto next=items;
    auto existing=std::find_if(next.begin(),next.end(),[&](auto& x){return x.id==row.id;});
    if(existing==next.end())next.push_back(row);
    else *existing=row;
    imports::saveList(next);
    items.swap(next);local[row.id]=L"bookmark";
    note=L"已导入 "+row.title+L"。请保留原文件和资源路径。";
    reloadItem(row.id);
}
void forgetLocal(const wstring& id){
    auto next=items;
    next.erase(std::remove_if(next.begin(),next.end(),[&](auto& v){return v.imported()&&v.id==id;}),next.end());
    imports::saveList(next);
    if(preview==id)closePreview();
    clearAssignments(id);
    local.erase(id);items.swap(next);note=L"已移除本地记录，原文件已保留。";
}
void handle(const wstring& command){
    auto split=command.find(L' ');
    auto cmd=command.substr(0,split),arg=split==wstring::npos?L"":command.substr(split+1);
    auto v=findItem(arg);
    auto& out=selected();
    auto& p=out.prefs;auto& active=p.active;
    if(cmd==L"ready"){
        panelReady=true;SetWindowTextW(frame,L"MorimensWallpaper");showState();return;
    }
    if(cmd==L"quit"){exitApp();return;}
    if(cmd==L"repo"){ShellExecuteW(frame,L"open",L"https://github.com/Bald-Potato/MorimensWallpaper",nullptr,nullptr,SW_SHOW);return;}
    if(cmd==L"folder"){ShellExecuteW(frame,L"open",library.c_str(),nullptr,nullptr,SW_SHOW);return;}
    if(cmd==L"sync"){startJob(nullptr);return;}
    if(cmd==L"import"&&busy.empty()){
        if(arg!=L"file"&&arg!=L"folder")return;
        bool project=arg==L"folder";
        try{
            auto file=imports::choose(frame,project);
            if(!file.empty())addLocal(file,project);
        }catch(...){note=project?L"导入失败，请选择包含 index.html 或唯一 HTML 入口的本地壁纸目录。":
            L"导入失败，请选择可读的本地 HTML 或 HTM 文件。";}
        showState();return;
    }
    if(cmd==L"get"&&v&&!v->imported()){startJob(v);return;}
    if(cmd==L"reload"&&v&&v->imported()&&active==arg){
        note.clear();reloadItem(arg);return;
    }
    if(cmd==L"remove"&&v&&v->imported()&&!assigned(arg)&&busy.empty()){
        if(MessageBoxW(frame,L"从壁纸列表移除此作品？原文件和资源会保留。",L"Morimens",
            MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)==IDYES){
            try{forgetLocal(arg);}catch(...){note=L"无法更新本地列表。";}
        }
        showState();return;
    }
    if(cmd==L"remove"&&v&&!v->imported()&&!assigned(arg)&&busy.empty()){
        if(MessageBoxW(frame,(L"移除本地的"+v->title+L"？可以随时重新下载。").c_str(),
            L"Morimens",MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)==IDYES){
            if(preview==arg)closePreview();
            if(DeleteFileW(v->path().c_str())||GetLastError()==ERROR_FILE_NOT_FOUND){
                clearAssignments(arg);local.erase(arg);save((L"sha_"+arg).c_str(),L"");note=L"已移除本地壁纸。";
            }else note=L"文件被占用，请稍后重试。";
        }
    }
    if(cmd==L"preview"||cmd==L"use"){
        if(!v||!local.count(arg))return;
        if(v->imported()&&!(cmd==L"use"&&active==arg)&&!imports::regular(v->source)){
            note=L"找不到原文件，请移除记录并重新导入。";showState();return;
        }
        if(!v->imported()&&!(cmd==L"use"&&active==arg)&&digest(readFile(v->path()))!=local[arg]){
            local.erase(arg);
            clearAssignments(arg);closePreview();
            note=L"本地文件缺失或已改变，请重新下载。";showState();return;
        }
        note.clear();
        if(cmd==L"preview"){openPreview(arg);return;}
        closePreview();
        bool empty=active.empty();
        active=active==arg?L"":arg;
        if(empty&&!active.empty()&&!p.frames.count(active)&&
           playback::read(ini,choice,L"frame."+active).empty()&&p.frames.count(L""))
            p.frames[active]=p.frames[L""];
        p.paused=false;out.view.failed=false;changed(choice);
        reconcile();showState();return;
    }
    if(cmd==L"endpreview"){closePreview();present();showState();return;}
    if(cmd==L"pause"){
        if(preview.empty())p.paused=!p.paused;
        else previewPaused=!previewPaused;
    }
    if(cmd==L"pauseAll"){
        bool stop=false;
        for(auto& [key,o]:outputs)if(enabled(key)&&!o.prefs.active.empty()&&!o.prefs.paused)stop=true;
        for(auto& [key,o]:outputs)if(enabled(key)&&!o.prefs.active.empty()){
            o.prefs.paused=stop;configure(o.view);
        }
        showState();return;
    }
    if(cmd==L"identify"){displays::identify(monitors,frame);return;}
    if(cmd==L"display"){
        bool valid=arg==L"primary"||arg==L"span";
        for(auto& screen:monitors)if(screen.key==arg)valid=true;
        if(valid)switchOutput(arg);
        reconcile();showState();return;
    }
    if(cmd==L"crop"){
        int z,x,y;
        std::wistringstream fields(arg);
        if(fields>>z>>x>>y){
            auto& f=crop(choice,editingId());
            f.zoom=std::clamp(z,50,300);
            f.x=std::clamp(x,-10000,10000);f.y=std::clamp(y,-10000,10000);
            framingChanged();
        }
        return;
    }
    if(cmd==L"reset"){resetFraming();return;}
    if(cmd==L"battery")p.battery=!p.battery;
    if(cmd==L"silent"){
        silent=!silent;save(L"silent",silent?L"1":L"0");
        note=silent?L"下次启动只显示托盘图标。再次双击程序可打开主窗口。":L"下次启动将显示主窗口。";
    }
    if(cmd==L"checkAtStart"){
        checkAtStart=!checkAtStart;save(L"checkAtStart",checkAtStart?L"1":L"0");
        note=checkAtStart?L"启动时只检查清单，壁纸仍按需下载。":L"已关闭启动检查。";
    }
    if(cmd==L"closeToTray"){
        closeToTray=!closeToTray;save(L"closeToTray",closeToTray?L"1":L"0");
        note=closeToTray?L"关闭窗口后可从托盘重新打开。":L"关闭窗口将结束播放并退出程序。";
    }
    if(cmd==L"login"){
        bool enabled=preferences::setLogin(!startLogin);
        startLogin=preferences::startsAtLogin();
        note=enabled?(startLogin?L"登录时将从当前路径启动。移动程序后请重新开启。":L"已关闭登录启动。"):
            L"无法修改登录启动项，请检查程序路径长度和系统权限。";
    }
    if(cmd==L"light"){
        int value=_wtoi(arg.c_str());
        if(value>=20&&value<=100)p.brightness=value;
    }
    if(cmd==L"fit"){
        auto& f=crop(choice,editingId());
        f.fill=!f.fill;f.x=f.y=0;
    }
    if(cmd==L"auto")p.autoPause=!p.autoPause;
    if(cmd==L"mouse")p.mouse=!p.mouse;
    if(cmd==L"fps"&&(arg==L"15"||arg==L"30"||arg==L"60"))p.fps=_wtoi(arg.c_str());
    if(cmd==L"light"||cmd==L"fit"||cmd==L"auto"||cmd==L"mouse"||cmd==L"fps"||cmd==L"battery"){
        changed(choice,cmd!=L"light");
        reconcile();
    }
    configure(out.view);configure(previewView);showState();
}
LRESULT CALLBACK surfaceProc(HWND h,UINT m,WPARAM w,LPARAM l){
    if(h==previewWindow){
        if(m==WM_CLOSE){enqueue(L"endpreview");return 0;}
        if(m==WM_SIZE){layoutPreview();return 0;}
        if(m==WM_MOVE&&previewView.ctl)previewView.ctl->NotifyParentWindowPositionChanged();
        if(m==WM_PAINT){drawPreviewBar(h);return 0;}
        if(m==WM_LBUTTONUP){toolbarClick(h,GET_X_LPARAM(l),GET_Y_LPARAM(l));return 0;}
        if(m==WM_MOUSEWHEEL&&editPreview)return previewGesture(h,m,w,l);
        if(m==WM_GETMINMAXINFO){((MINMAXINFO*)l)->ptMinTrackSize={units(h,490),units(h,300)};return 0;}
        if(m==WM_DPICHANGED){
            RECT* r=(RECT*)l;
            SetWindowPos(h,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER|SWP_NOACTIVATE);
            layoutPreview();return 0;
        }
    }
    if(m==WM_NCHITTEST&&(GetWindowLongW(h,GWL_STYLE)&WS_CHILD))return HTTRANSPARENT;
    if(m==WM_SIZE)for(auto& [key,o]:outputs)if(o.view.h==h)o.view.size();
    return DefWindowProcW(h,m,w,l);
}
void recoverBrowser(){
    if(quitting||recovery.pending||rendererPending)return;
    // Close controllers outside WebView callbacks. Each close invalidates the
    // generation attached to any further errors from the same browser.
    recovery.pending=true;
    persist();
    if(!preview.empty())reopenPreview=preview;
    panelReady=false;
    closePreview();
    for(auto& [key,out]:outputs)out.view.close();
    KillTimer(frame,Pointer);
    panel.close();env.Reset();
    auto delay=recovery.nextDelay(GetTickCount64());
    if(delay&&SetTimer(frame,Retry,delay,nullptr)){
        SetWindowTextW(frame,L"MorimensWallpaper · 正在恢复 WebView2…");
        return;
    }
    if(IsWindowVisible(frame)){
        MessageBoxW(frame,L"WebView2 多次启动失败，已停止重试。请检查 WebView2 Runtime 和可能影响它的游戏叠加层。已保存的壁纸设置会保留。",L"Morimens",MB_ICONERROR);
    }
    exitApp();
}
LRESULT CALLBACK mainProc(HWND h,UINT m,WPARAM w,LPARAM l){
    if(m==taskbar&&taskbar){tray(NIM_ADD);if(!trayReady&&!IsWindowVisible(frame))present();PostMessageW(frame,Recheck,0,0);return 0;}
    switch(m){
    case WM_TIMER:
        if(w==Watch)reconcile();else if(w==Pointer)pointer();else if(w==Persist)persist();
        else if(w==Retry&&recovery.pending){
            KillTimer(frame,Retry);recovery.pending=false;ensureRenderer();
        }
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
        discover();
        for(auto& [key,out]:outputs)out.view.failed=false;
        if(previewWindow)layoutPreview();
        reconcile();showState();return 0;
    case WM_GETMINMAXINFO:{
        auto mi=(MINMAXINFO*)l;
        mi->ptMinTrackSize={520,430};return 0;
    }
    case WM_CLOSE:
        if(!closeToTray||!trayReady)exitApp();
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
    case BrowserLost:case ViewError:{
        auto owner=reinterpret_cast<View*>(w);
        if(owner==&panel&&l==panel.generation){
            recoverBrowser();
        }else if(owner==&previewView&&l==previewView.generation){
            if(m==BrowserLost){recoverBrowser();return 0;}
            closePreview();note=L"预览加载失败，请检查源文件和 WebView2。";present();showState();
        }else for(auto& [key,out]:outputs){
            if(owner!=&out.view||l!=owner->generation)continue;
            if(m==BrowserLost){recoverBrowser();return 0;}
            owner->close();owner->failed=true;
            note=label(key)+L"加载失败，请检查壁纸文件或重新应用。";
            updatePointerTimer();showState();break;
        }
        return 0;
    }
    case Tray:
        if(l==WM_LBUTTONUP){present();return 0;}
        if(l==WM_RBUTTONUP){
            HMENU menu=CreatePopupMenu();
            AppendMenuW(menu,MF_STRING,1,L"打开 Morimens");
            bool playing=false;
            for(auto& [key,out]:outputs)if(enabled(key)&&!out.prefs.active.empty()&&!out.prefs.paused)playing=true;
            AppendMenuW(menu,MF_STRING|(!anyActive()?MF_GRAYED:0),2,playing?L"暂停所有屏幕":L"继续所有屏幕");
            AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
            AppendMenuW(menu,MF_STRING,3,L"退出 Morimens");
            POINT pt;GetCursorPos(&pt);SetForegroundWindow(h);
            auto choice=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,pt.x,pt.y,0,h,nullptr);
            DestroyMenu(menu);
            if(choice==1)present();
            if(choice==2)enqueue(L"pauseAll");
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
void ensureRenderer(){
    if(env||rendererPending||recovery.pending||quitting)return;
    rendererPending=true;
    auto hr=CreateCoreWebView2EnvironmentWithOptions(nullptr,(home/L"WebView2").c_str(),nullptr,
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
          [](HRESULT hr,ICoreWebView2Environment* e)->HRESULT{
            rendererPending=false;
            if(quitting)return S_OK;
            if(FAILED(hr)||!e){
                rendererFailed=true;
                if(recovery.attempts)recoverBrowser();
                else if(IsWindowVisible(frame))missingRuntime();
                return S_OK;
            }
            rendererFailed=false;
            env=e;
            if(IsWindowVisible(frame))createView(panel,frame,L"");
            reconcile();
            if(!reopenPreview.empty()){
                wstring id;id.swap(reopenPreview);
                if(findItem(id)&&local.count(id))openPreview(id);
            }
            return S_OK;
        }).Get());
    if(FAILED(hr)){
        rendererPending=false;rendererFailed=true;
        if(recovery.attempts)recoverBrowser();
        else if(IsWindowVisible(frame))missingRuntime();
    }
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR args,int){
    auto lock=CreateMutexW(nullptr,FALSE,L"Local\\MorimensWallpaper.BaldPotato");
    if(!lock||GetLastError()==ERROR_ALREADY_EXISTS){
        auto h=FindWindowW(appClass,nullptr);
        if(h&&wcscmp(args,L"--login")&&wcscmp(args,L"--tray"))PostMessageW(h,Tray,0,WM_LBUTTONUP);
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
    wc.lpfnWndProc=previewGesture;wc.lpszClassName=L"MorimensGesture";
    RegisterClassExW(&wc);
    wc.lpfnWndProc=surfaceProc;wc.lpszClassName=L"MorimensSurface";
    RegisterClassExW(&wc);
    RECT work{};SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
    int w=std::min<int>(MulDiv(958,GetDpiForSystem(),96),work.right-work.left);
    int h=std::min<int>(MulDiv(836,GetDpiForSystem(),96),work.bottom-work.top);
    frame=CreateWindowExW(0,appClass,L"MorimensWallpaper",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
        (work.left+work.right-w)/2,(work.top+work.bottom-h)/2,w,h,nullptr,nullptr,instance,nullptr);
    if(!frame)return 1;
    taskbar=RegisterWindowMessageW(L"TaskbarCreated");
    tray(NIM_ADD);
    SetTimer(frame,Watch,1200,nullptr);
    if(!trayReady||!silent||!wcscmp(args,L"--show"))present();
    else reconcile();
    if(checkAtStart&&!quitting)startJob(nullptr);
    MSG msg{};
    while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}
    CoUninitialize();
    if(job.joinable()){job.detach();ExitProcess(0);}
    CloseHandle(lock);
    return 0;
}
