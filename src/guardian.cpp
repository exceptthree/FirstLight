#include "control.hpp"
using namespace std;
using namespace fl;
// No window, codecs or COM. Owns a handle to the private player job, never to Explorer.
int WINAPI wWinMain(HINSTANCE,HINSTANCE,LPWSTR,int){
    if(__argc!=5||wstring(__wargv[1])!=L"--watch")return 3;
    const wstring mode=__wargv[4];
    const bool live=mode==L"login";
#ifdef FIRSTLIGHT_RELEASE
    constexpr bool sim=false;
#else
    const bool sim=mode==L"simulation";
#endif
    if(!live&&!sim&&mode!=L"preview")return 3;
    if(live)setLogName(L"login.log");
    if(mode==L"preview")setLogName(L"preview.log");
    Channel ch;
    if(!ch.connect(__wargv[2],false,true))return 3;
    Handle parent(OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,FALSE,wcstoul(__wargv[3],nullptr,10)));
    wchar_t exe[32768]{};DWORD size=32768;
    if(!parent||!QueryFullProcessImageNameW(parent.h,0,exe,&size)||
        _wcsicmp(exe,(here()+L"\\"+hostName).c_str()))return 3;
    const long long t0=ms();
    long long last=t0,hardStart=t0;
    DesktopSwitchWait switching;
    bool started=false;
    ch.send(GuardReady);
    HANDLE ev[]={ch[Done],parent.h,ch[Beat]};
    wstring why;
    for(;;){
        DWORD which=WaitForMultipleObjects(3,ev,FALSE,50);
        if(which==WAIT_OBJECT_0||ch.got(Done))return 0;
        if(which==WAIT_OBJECT_0+1||which==WAIT_FAILED){why=L"HOST_LOST";break;}
        auto t=ms();
        if(which==WAIT_OBJECT_0+2)last=t;
        if(!started&&ch.got(FrameShown)){
            started=true;last=t;
            if(switching.began)hardStart=t;
        }
        if(!started&&!sim&&ch.got(CompatStarted)&&ch.got(ShellObserved)){
            if(!switching.began){
                last=t;
                log(L"GUARDIAN_WATCHING_DESKTOP_SWITCH");
            }
            switching.update(t,ch.got(SessionLocked));
            if(t>switching.until+1000){why=L"DESKTOP_SWITCH_DEADLINE";break;}
        } else if(!started&&t-t0>(sim?1000:4200)){why=L"FIRST_FRAME_DEADLINE";break;}
        if((started||switching.began)&&t-last>(sim?1200:3300)){why=L"NO_PROGRESS";break;}
        if(t-hardStart>(sim?4800:54000)&&(!switching.began||started)){why=L"HARD_DEADLINE";break;}
    }
    log(L"GUARDIAN_RECOVERY "+why);
    ch.send(Stop);
    TerminateJobObject(ch.job.h,3);
    if(live){
        if(!restore())log(L"RESTORE_FAILED");
        mark(L"always",false);
        mark(L"login-approved",false);
        mark(L"trial-ok",false);
        mark(L"trial-compat-ok",false);
    }
    if(!ch.got(Done,300)){
        if(live){
            startDesktop(true,true);
            for(int i=0;i<40&&!hasDesktop();++i)Sleep(100);
            if(!hasDesktop())startDesktop(true,true);
        }
#ifndef FIRSTLIGHT_RELEASE
        else startDesktop(false,true);
#endif
    }
    log(L"GUARDIAN_EXIT");
    return 3;
}
