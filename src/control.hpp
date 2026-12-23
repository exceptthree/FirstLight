#pragma once
#include "common.hpp"
#include <array>
namespace fl {
using std::wstring;
inline const wchar_t* userKey=L"Software\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon";
inline wstring loginCommand(){return quote(here()+L"\\"+hostName)+L" --login";}
inline wstring settingPath(const wchar_t* name){return data()+L"\\"+name;}
inline bool flag(const wchar_t* name){return GetFileAttributesW(settingPath(name).c_str())!=INVALID_FILE_ATTRIBUTES;}
inline bool mark(const wchar_t* name,bool on){
    auto path=settingPath(name);
    if(!on)return DeleteFileW(path.c_str())||GetLastError()==ERROR_FILE_NOT_FOUND;
    Handle f(CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,0,nullptr));return bool(f);
}
inline bool restore(){
    if(!enabled())return true;
    return RegDeleteKeyValueW(HKEY_CURRENT_USER,userKey,L"Shell")==ERROR_SUCCESS&&!enabled();
}
inline bool hasDesktop(){
    HWND h=GetShellWindow(); DWORD pid=0,sid=~0u,ours=0;
    if(!h||!GetWindowThreadProcessId(h,&pid)||!ProcessIdToSessionId(pid,&sid)||
       !ProcessIdToSessionId(GetCurrentProcessId(),&ours)||sid!=ours)return false;
    return IsWindow(h)&&!IsHungAppWindow(h);
}
inline bool desktopReady(){
    if(!hasDesktop())return false;
    HWND tray=FindWindowW(L"Shell_TrayWnd",nullptr);
    DWORD shellPid=0,trayPid=0;
    return tray && !IsHungAppWindow(tray) &&
        GetWindowThreadProcessId(GetShellWindow(),&shellPid) &&
        GetWindowThreadProcessId(tray,&trayPid) && shellPid==trayPid;
}
inline bool startDesktop(bool live,bool recovery,bool compatibility=false){
#ifdef FIRSTLIGHT_RELEASE
    if(!live)return true;
#else
    if(!live){log(recovery?L"MOCK_RECOVERY":compatibility?L"MOCK_COMPAT_EXPLORER_REQUEST":L"MOCK_EXPLORER_REQUEST");return true;}
#endif
    if(hasDesktop()){log(L"EXPLORER_ALREADY_RUNNING");return true;}
    wchar_t os[MAX_PATH]{};if(!GetWindowsDirectoryW(os,MAX_PATH))return false;
    log(recovery?L"RECOVERY_EXPLORER_REQUEST":compatibility?L"COMPAT_EXPLORER_REQUEST":L"EXPLORER_REQUEST");
    Handle process=launch(wstring(os)+L"\\explorer.exe",L"");
    if(!process)log(L"EXPLORER_CREATE_ERROR "+codeText(GetLastError()));
    return bool(process);
}
// WaitingForDesktop means only that an opaque still is staged on our
// inactive desktop. It is never a substitute for FrameShown.
enum Signal {GuardReady, FrameShown, Release, Beat, Stop, Done, Ending, Visible,
             WaitingForDesktop, CompatStarted, ShellObserved, SessionLocked, Count};
// Once the interactive shell has a window, FirstLight is no longer holding
// back Explorer. Keep a separate bounded budget for Windows to switch input.
// A reported lock can extend it, but never beyond the absolute limit.
struct DesktopSwitchWait {
    static constexpr long long transitionMs=20000, lockedMaxMs=300000;
    long long began=0,until=0;
    void update(long long now,bool locked){
        if(!began){began=now;until=now+transitionMs;}
        if(locked&&now<until){
            auto next=now+transitionMs;
            until=next<began+lockedMaxMs?next:began+lockedMaxMs;
        }
    }
};
struct Channel {
    std::array<Handle,Count> signals;
    Handle job;
    wstring tag;
    bool connect(const wstring& token,bool create=false,bool guard=false){
        if(token.size()!=38 || token[0]!=L'{' || token[37]!=L'}')return false;
        tag=token;
        const wstring prefix=L"Local\\FirstLight."+token;
        for(int i=0;i<Count;++i){
            const wstring name=prefix+L"."+std::to_wstring(i);
            signals[i].reset(create?CreateEventW(nullptr,i!=Beat,FALSE,name.c_str()):
                OpenEventW(SYNCHRONIZE|EVENT_MODIFY_STATE,FALSE,name.c_str()));
            if(!signals[i]||(create&&GetLastError()==ERROR_ALREADY_EXISTS))return false;
        }
        if(create){
            job.reset(CreateJobObjectW(nullptr,prefix.c_str()));
            if(!job||GetLastError()==ERROR_ALREADY_EXISTS)return false;
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
            info.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            return SetInformationJobObject(job.h,JobObjectExtendedLimitInformation,&info,sizeof(info));
        }
        if(guard)job.reset(OpenJobObjectW(JOB_OBJECT_TERMINATE,FALSE,prefix.c_str()));
        return !guard || bool(job);
    }
    HANDLE operator[](Signal i)const{return signals[i].h;}
    bool got(Signal i,DWORD wait=0)const{return WaitForSingleObject((*this)[i],wait)==WAIT_OBJECT_0;}
    bool send(Signal i)const{return SetEvent((*this)[i]);}
};
inline long long ms(){return nowUs()/1000;}
inline bool fileHere(const wstring& s){auto a=GetFileAttributesW(s.c_str());return a!=INVALID_FILE_ATTRIBUTES&&!(a&FILE_ATTRIBUTE_DIRECTORY);}
inline bool ownRun(const wstring& name){
    const auto path=here()+L"\\"+name;
    return local(path)&&fileHere(path);
}
}
