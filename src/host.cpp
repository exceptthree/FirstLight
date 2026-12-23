#include "control.hpp"
#include <objbase.h>
#include <algorithm>
using namespace std;
using namespace fl;
namespace {
void clearEnrollment(){
    if(!restore())log(L"RESTORE_FAILED");
    mark(L"always",false);
    mark(L"trial-ok",false);
    mark(L"trial-compat-ok",false);
    mark(L"login-approved",false);
}
// A preview never starts Explorer. Development tests also record mock requests.
bool requestDesktop(bool live,bool recovery,bool compatibility=false){
#ifdef FIRSTLIGHT_RELEASE
    if(!live)return true;
    return startDesktop(true,recovery,compatibility);
#else
    return startDesktop(live,recovery,compatibility);
#endif
}
bool processEnded(HANDLE p){return WaitForSingleObject(p,0)!=WAIT_TIMEOUT;}
bool desktopStillInactive(){
    HDESK desk=GetThreadDesktop(GetCurrentThreadId());
    BOOL active=TRUE;DWORD bytes=0;
    return desk&&GetUserObjectInformationW(desk,UOI_IO,&active,sizeof(active),&bytes)&&!active;
}
Handle playerProcess(Channel& ch,const wstring& exe,const wstring& args){
    STARTUPINFOW si{sizeof(si)};PROCESS_INFORMATION pi{};
    auto cmd=quote(exe)+L" "+args;
    if(!CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,FALSE,
            CREATE_SUSPENDED|CREATE_DEFAULT_ERROR_MODE,nullptr,here().c_str(),&si,&pi))return {};
    Handle p(pi.hProcess),thread(pi.hThread);
    // Only our own newly-created process is ever assigned to this job.
    AllowSetForegroundWindow(pi.dwProcessId);
    if(!AssignProcessToJobObject(ch.job.h,p.h)||ResumeThread(thread.h)==DWORD(-1)){
        TerminateProcess(p.h,3);return {};
    }
    return p;
}
#ifndef FIRSTLIGHT_RELEASE
int fake(const wstring& token,const wstring& fault){
    Channel ch;if(!ch.connect(token))return 3;
    if(fault==L"exit")return 8;
    if(fault==L"stall"||fault==L"hostlost"){Sleep(7000);return 8;}
    if(fault==L"skip")return 2;
    if(fault==L"blocked"||fault==L"compat"||fault==L"compat-stall"||fault==L"compat-serial"){
        log(L"SIMULATED_INACTIVE_POSTER");ch.send(WaitingForDesktop);
        bool started=ch.got(CompatStarted,400);
        if(fault==L"blocked"||fault==L"compat-serial"||!started)return 8;
        if(fault==L"compat-stall"){Sleep(7000);return 8;}
        if(ch.got(Release))return 8;
        ResetEvent(ch[WaitingForDesktop]);
    }
    if(fault==L"compat-noposter"){Sleep(180);return 8;}
    Sleep(60);log(L"SIMULATED_FRAME");ch.send(FrameShown);
    if(fault==L"frozen"){Sleep(7000);return 8;}
    for(int i=0;i<25&&!ch.got(Release,30);++i)ch.send(Beat);
    if(!ch.got(Release))return 8;
    Sleep(150); // synthetic playback interval, common to both modes
    log(L"SIMULATED_END");ch.send(Ending);
    return ch.got(Visible,800)?0:8;
}
#endif
// The host has exclusive control of the normal launch path.
// Abnormal paths explicitly abandon the animation and hand back the desktop.
int run(const wstring& mode){
    const bool live=mode==L"--login";
#ifdef FIRSTLIGHT_RELEASE
    constexpr bool sim=false;
    constexpr bool windowed=false;
    const bool preview=!live;
    const auto proof=L"preview-ok";
    const auto guardianMode=live?L" login":L" preview";
#else
    const wstring fault=__argc==3?__wargv[2]:L"";
    const bool sim=mode==L"--simulate";
    const bool preview=!live&&!sim;
    const bool windowed=mode==L"--test";
    const auto proof=windowed?L"test-ok":L"preview-ok";
    const auto guardianMode=live?L" login":(sim?L" simulation":L" preview");
#endif
#if defined(FIRSTLIGHT_SESSION_TEST) && !defined(FIRSTLIGHT_RELEASE)
    // The isolated test build accepts only the windowed, simulated path.
    if(!windowed)return 3;
    constexpr bool exercisePolicy=true;
#else
    constexpr bool exercisePolicy=false;
#endif
    const bool verifyMode=live||exercisePolicy;
    if(live&&!enabled())return 3;
    Handle single(CreateMutexW(nullptr,TRUE,L"Local\\FirstLight.Playback.1"));
    if(!single||GetLastError()==ERROR_ALREADY_EXISTS){
        if(live){clearEnrollment();startDesktop(true,true);}
        return 3;
    }
    bool persistent=false,requested=false;
    if(live){
        setLogName(L"login.log");
        // A trial removes its enrollment BEFORE launching the renderer, even on success.
        persistent=flag(L"always");
        bool interrupted=flag(L"unclean");
        if(interrupted || (!persistent&&!restore()) || !mark(L"unclean",true)){
            // Preserve the interrupted session in login.log.previous and
            // require another one-time run before future permanent enrollment.
            beginLog();
            log(interrupted?L"RECOVERY_PREVIOUS_INTERRUPTION":L"RECOVERY_SETUP_FAILED");
            clearEnrollment();startDesktop(true,true);return 3;
        }
    }
    if(preview){
        setLogName(L"preview.log");
        // Cancelling a replay must not invalidate an active enrollment.
        // The existing proof still has to match the media and binaries.
        if(windowed||!enabled())mark(proof,false);
    }
    beginLog();auto t0=ms();
    auto cfg=load();
#ifdef FIRSTLIGHT_RELEASE
    log(L"HOST_STARTED "+mode);
    const bool serial=cfg.serial;
    const bool compat=live&&!serial&&cfg.compatible;
#else
    log(L"HOST_STARTED "+mode+L" "+fault);
    const bool serial=sim?(fault==L"serial"||fault==L"compat-serial"):cfg.serial;
    const bool compat=!serial&&((verifyMode&&cfg.compatible)||
                               (sim&&fault.rfind(L"compat",0)==0));
#endif
    const auto trial=compat?L"trial-compat-ok":L"trial-ok";
    if(verifyMode)log(wstring(L"POLICY_CONFIG ")+(cfg.compatible?L"compat":L"strict")+
                (serial?L" serial":L" parallel"));
    Channel ch;Handle guard,player;
    auto abandon=[&](wstring reason,int rc=3){
        log(L"ABORT "+reason);
        if(ch[Stop])ch.send(Stop);
        if(ch.job)TerminateJobObject(ch.job.h,3);
        if(live&&rc!=2)clearEnrollment();
        if(!live||(!requested&&!hasDesktop()))requestDesktop(live,true);
        if(live){
            for(int i=0;i<40&&!hasDesktop();i++){ if(ch[Beat])ch.send(Beat);Sleep(75);}
            if(!hasDesktop()){clearEnrollment();startDesktop(true,true);}
            mark(L"unclean",false);
        }
        if(ch[Done])ch.send(Done);
        if(guard)WaitForSingleObject(guard.h,600);
        log(rc==2?L"SKIPPED":L"RECOVERED_OR_BYPASSED");
        return rc;
    };

    if(live&&(hasDesktop()||GetSystemMetrics(SM_CMONITORS)!=1||GetSystemMetrics(SM_REMOTESESSION)))
        return abandon(L"existing desktop, remote session or multiple displays");
    GUID g{};wchar_t token[48]{};
    if(FAILED(CoCreateGuid(&g))||StringFromGUID2(g,token,48)!=39||!ch.connect(token,true))return abandon(L"IPC");
    guard=launch(here()+L"\\"+guardianName,L"--watch "+ch.tag+L" "+to_wstring(GetCurrentProcessId())+guardianMode);
    if(!guard||!ch.got(GuardReady,1250))return abandon(L"guardian unavailable");
    log(L"GUARDIAN_READY");
    if(verifyMode){
        if(!tested(L"login-approved",cfg))return abandon(L"login policy verification failed");
        if(!tested(L"preview-ok",cfg))return abandon(L"video, settings or binaries changed");
        log(compat?L"POLICY compat verified":L"POLICY strict verified");
    }
#ifdef FIRSTLIGHT_RELEASE
    auto args=L"--run "+ch.tag+guardianMode;
    player=playerProcess(ch,here()+L"\\"+playerName,args);
#else
    auto args=sim?L"--stub "+ch.tag+L" "+fault:
                 L"--run "+ch.tag+(windowed?L" test":live?L" login":L" preview");
    player=playerProcess(ch,here()+L"\\"+(sim?hostName:playerName),args);
#endif
    if(!player)return abandon(L"player could not start "+codeText(GetLastError()));
    log(L"PLAYER_STARTED");
#ifndef FIRSTLIGHT_RELEASE
    if(sim&&fault==L"hostlost"){ Sleep(75); ExitProcess(12); }
    if(sim&&fault==L"guardlost"){TerminateProcess(guard.h,3);WaitForSingleObject(guard.h,300);}
#endif
    bool shown=false,ready=false,trayObserved=false;
    long long requestAt=0,nextShellCheck=0,lostSince=0,hardStart=t0;
    DesktopSwitchWait switching;
    long long firstDeadline=t0+(sim?1800:verifyMode?3000:3950);
    for(;;){
        auto t=ms();
        if(processEnded(guard.h)||ch.got(Stop))return abandon(L"guard stopped");
        if(verifyMode&&requested&&!shown&&ch.got(CompatStarted)){
            if(t>=nextShellCheck){
                nextShellCheck=t+80;
                // Process creation alone is insufficient. Check that Explorer
                // has actually provided the shell window in this session.
                bool exists=exercisePolicy||hasDesktop();
                if(exists){
                    lostSince=0;
                    if(!switching.began){
                        if(!ch.send(ShellObserved))return abandon(L"shell signal failed");
                        log(L"SHELL_OBSERVED afterRequestMs="+to_wstring(t-requestAt));
                    }
                    if(!trayObserved&&(exercisePolicy||desktopReady())){
                        trayObserved=true;
                        log(L"TRAY_OBSERVED afterRequestMs="+to_wstring(t-requestAt));
                    }
                }else if(switching.began){
                    if(!lostSince)lostSince=t;
                    if(t-lostSince>1500)return abandon(L"shell lost while awaiting input");
                }
            }
            if(switching.began||ch.got(ShellObserved)){
                switching.update(t,ch.got(SessionLocked));
                firstDeadline=switching.until+450;
            }
        }
        if(!shown&&t>firstDeadline)return abandon(L"first frame timeout");
        if(live&&!requested&&hasDesktop())return abandon(L"desktop already appeared");
        if(!shown&&ch.got(FrameShown)){
            if(ch.got(Stop)||processEnded(player.h))return abandon(L"late or stale presentation");
            shown=true;
            if(switching.began)hardStart=t;
            log(L"FIRST_FRAME_PRESENTED elapsedMs="+to_wstring(t-t0));
            if(serial||requested)ch.send(Release);
        }
        // Explicitly opted-in parallel mode only. Keep the still in place
        // while Explorer starts. The animation clock stays stopped until a
        // fresh frame has passed the normal visible presentation checks.
        if(compat&&!shown&&!requested&&ch.got(WaitingForDesktop)&&
           (sim||exercisePolicy||desktopStillInactive())&&!ch.got(FrameShown)&&ch.got(WaitingForDesktop)){
            if(ch.got(Stop)||processEnded(player.h)||processEnded(guard.h))
                return abandon(L"interrupted while waiting for desktop");
            if(!requestDesktop(live,false,true))return abandon(L"compatibility handoff failed");
            requested=true;requestAt=ms();
            if(verifyMode)firstDeadline=min(t0+3800,requestAt+2800);
            if(!ch.send(CompatStarted))return abandon(L"compatibility acknowledgement failed");
        }
        if(shown&&!requested&&(!serial||ch.got(Ending))){
            if(ch.got(Stop)||processEnded(guard.h))return abandon(L"interrupted before handoff");
            if(!requestDesktop(live,false))return abandon(L"Explorer failed");
            requested=true;requestAt=ms();
            if(!serial)ch.send(Release);
        }
        if(shown&&requested&&!ready&&(!live||desktopReady())){
            ready=true;
            if(live)log(L"DESKTOP_READY");
#ifndef FIRSTLIGHT_RELEASE
            else log(L"MOCK_DESKTOP_READY");
#endif
            ch.send(Visible);
        }
        if(t-hardStart>51500&&(!switching.began||shown))return abandon(L"hard limit");
        if(WaitForSingleObject(player.h,!shown&&switching.began?35:12)==WAIT_OBJECT_0){
            DWORD rc=3;GetExitCodeProcess(player.h,&rc);
            if(rc==2)return abandon(L"skip",2);
            if(rc!=0||!shown||!requested||!ch.got(Ending))return abandon(L"unexpected player exit "+to_wstring(rc));
            if(!ready&&ms()-requestAt<5000){ch.send(Beat);Sleep(40);continue;}
            if(!ready)return abandon(L"desktop unresponsive");
            break;
        }
    }
    bool recorded=true;
    if(live){
        mark(L"unclean",false);
        if(!persistent)recorded=tested(trial,cfg,true);
    }
    if(preview)recorded=tested(proof,cfg,true);
    ch.send(Done);WaitForSingleObject(guard.h,700);
    if(!recorded){log(L"PLAYBACK_RECORD_FAILED");return 3;}
    log(L"FINISHED elapsedMs="+to_wstring(ms()-t0));return 0;
}
}
int WINAPI wWinMain(HINSTANCE,HINSTANCE,LPWSTR,int){
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX|SEM_NOOPENFILEERRORBOX);
#ifdef FIRSTLIGHT_RELEASE
    if(__argc!=2)return 3;
    wstring mode=__wargv[1];
    if(mode!=L"--preview"&&mode!=L"--login")return 3;
#else
    if(__argc==4&&wstring(__wargv[1])==L"--stub")return fake(__wargv[2],__wargv[3]);
    if(__argc<2)return 3;
    wstring mode=__wargv[1];
    if(mode!=L"--preview"&&mode!=L"--test"&&mode!=L"--login"&&mode!=L"--simulate")return 3;
    if(mode==L"--simulate"&&__argc!=3)return 3;
#endif
    try{return run(mode);}
    catch(...){if(mode==L"--login"){clearEnrollment();startDesktop(true,true);}return 3;}
}
