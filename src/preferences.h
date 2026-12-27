#pragma once
#include "library.h"

namespace preferences {
inline bool onBattery(){
    SYSTEM_POWER_STATUS power{};
    return GetSystemPowerStatus(&power)&&power.ACLineStatus==0;
}
constexpr auto runKey=L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr auto entry=L"MorimensWallpaper";
inline wstring startupCommand(){
    wchar_t path[32768]{};
    if(!GetModuleFileNameW(nullptr,path,32768))return {};
    return L"\""s+path+L"\" --login";
}
inline bool startsAtLogin(){
    auto cmd=startupCommand();
    if(cmd.empty())return false;
    wchar_t line[512]{};DWORD length=sizeof(line);
    return RegGetValueW(HKEY_CURRENT_USER,runKey,entry,RRF_RT_REG_SZ,nullptr,line,&length)==ERROR_SUCCESS&&
           (cmd==line||cmd.substr(0,cmd.size()-7)+L" --tray"==line);
}
// Changed only by the user's login checkbox. A moved executable must be enabled again.
inline bool setLogin(bool enable){
    auto cmd=startupCommand();
    if(enable&&(cmd.empty()||cmd.size()>=260))return false;
    HKEY key=nullptr;
    if(RegCreateKeyExW(HKEY_CURRENT_USER,runKey,0,nullptr,0,KEY_SET_VALUE,nullptr,&key,nullptr)!=ERROR_SUCCESS)
        return false;
    auto status=enable?RegSetValueExW(key,entry,0,REG_SZ,(const BYTE*)cmd.c_str(),DWORD((cmd.size()+1)*sizeof(wchar_t))):
                       RegDeleteValueW(key,entry);
    RegCloseKey(key);
    return status==ERROR_SUCCESS||(!enable&&status==ERROR_FILE_NOT_FOUND);
}
}
