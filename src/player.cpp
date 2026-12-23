#include "control.hpp"
#include "media.hpp"
#include "renderer.hpp"
#include "fade.hpp"
#include <mfapi.h>
#include <objbase.h>
#include <deque>
#include <mutex>
#include <thread>
#include <future>
#include <atomic>
#include <condition_variable>
#include <algorithm>
#include <mmsystem.h>
#include <dwmapi.h>
#include <wtsapi32.h>
using namespace std;
using namespace fl;
namespace {
bool skip=false;
struct DisplayNotice {
    unsigned sequence=0;
    int width=0,height=0,bits=0;
} displayNotice;
enum class LockState { Unknown, Locked, Unlocked };
LockState sessionLock(){
    LPWSTR buffer=nullptr;
    DWORD bytes=0;
    // Query only this process's session. Never request a desktop switch,
    // change authentication settings, or log any of the account fields.
    if(!WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE,WTS_CURRENT_SESSION,
                                   WTSSessionInfoEx,&buffer,&bytes))return LockState::Unknown;
    auto* info=reinterpret_cast<WTSINFOEXW*>(buffer);
    LockState state=LockState::Unknown;
    if(info&&bytes>=sizeof(WTSINFOEXW)&&info->Level==1){
        auto flags=info->Data.WTSInfoExLevel1.SessionFlags;
        if(flags==WTS_SESSIONSTATE_LOCK)state=LockState::Locked;
        if(flags==WTS_SESSIONSTATE_UNLOCK)state=LockState::Unlocked;
    }
    WTSFreeMemory(buffer);
    return state;
}
struct Runtime {
    bool com=SUCCEEDED(CoInitializeEx(nullptr,COINIT_MULTITHREADED));
    bool mf=com&&SUCCEEDED(MFStartup(MF_VERSION));
    ~Runtime(){if(mf)MFShutdown();if(com)CoUninitialize();}
};
struct VideoQueue {
    mutex m; condition_variable wake; deque<Frame> frames;
    bool stop=false,eos=false; wstring failure; long long duration=0;
    thread worker;
    size_t limit=3;
    Frame spare;
    void recycle(Frame& f){
        lock_guard l(m);
        if(spare.bgra.empty())spare=move(f);
    }
    void start(Config cfg,size_t bytes){
        // Up to 100 ms of 60 Hz video, bounded by a 96 MiB queue budget.
        limit=clamp<size_t>((96u*1024*1024)/max<size_t>(1,bytes),1,6);
        worker=thread([this,cfg]{
            HRESULT hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
            wstring error;
            try{
                Decoder d;
                if(FAILED(hr)||!d.open(cfg.video,cfg.hardware))error=L"open "+d.error();
                else {
                    bool first=true;
                    for(;;){
                        Frame next;
                        {
                            unique_lock l(m);
                            wake.wait(l,[&]{return stop||frames.size()<limit;});
                            if(stop)break;
                            next=move(spare);
                        }
                        if(!d.read(next)){error=d.error();break;}
                        if(first){log(L"DECODE_READY "+d.backend()+L" durationUs="+to_wstring(d.durationUs()));first=false;}
                        lock_guard l(m);
                        duration=d.durationUs();
                        frames.push_back(move(next));
                        if(!buffered&&frames.size()==limit){
                            buffered=true;
                            log(L"VIDEO_BUFFERED count="+to_wstring(limit));
                        }
                    }
                }
            } catch(...){error=L"decoder exception";}
            { lock_guard l(m);failure=error;eos=true; }
            if(SUCCEEDED(hr))CoUninitialize();
        });
    }
    bool buffered=false;
    ~VideoQueue(){
        {lock_guard l(m);stop=true;}
        wake.notify_all();if(worker.joinable())worker.join();
    }
};
LRESULT CALLBACK wndProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp){
    switch(msg){
    case WM_SYSKEYDOWN:if(wp==VK_F4){skip=true;return 0;}break;
    case WM_KEYDOWN:if(wp==VK_ESCAPE||wp==VK_SPACE){skip=true;return 0;}break;
    case WM_LBUTTONDOWN:case WM_CLOSE:skip=true;return 0;
    case WM_ERASEBKGND:return 1;
    case WM_DISPLAYCHANGE:
        // Both the poster and video window receive this broadcast during
        // some unlocks. Coalesce here and inspect the real geometry later.
        displayNotice={displayNotice.sequence+1,LOWORD(lp),HIWORD(lp),int(wp)};
        return 0;
    case WM_SETCURSOR:if(LOWORD(lp)==HTCLIENT){SetCursor(nullptr);return TRUE;}break;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
struct Window {
    HWND h=nullptr;
    void close(){if(h){DestroyWindow(h);h=nullptr;}}
    ~Window(){close();}
    bool create(bool small,const Frame& poster,bool stillOnly=false){
        WNDCLASSW wc{};wc.hInstance=GetModuleHandleW(nullptr);wc.lpfnWndProc=wndProc;
        wc.lpszClassName=L"FirstLight.Presentation";wc.hIcon=LoadIconW(wc.hInstance,MAKEINTRESOURCEW(101));
        if(!RegisterClassW(&wc)&&GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)return false;
        int sw=GetSystemMetrics(SM_CXSCREEN),sh=GetSystemMetrics(SM_CYSCREEN),w=sw,hgt=sh;
        if(small){
            double k=min(min(sw*.45/poster.width,sh*.50/poster.height),900./poster.width);
            w=max(80,int(poster.width*k));hgt=max(80,int(poster.height*k));
        }
        DWORD style=WS_EX_TOPMOST|WS_EX_TOOLWINDOW;
        if(stillOnly)style|=WS_EX_LAYERED|WS_EX_NOACTIVATE;
        h=CreateWindowExW(style,wc.lpszClassName,L"FirstLight · 播放（单击跳过）",WS_POPUP,
            (sw-w)/2,(sh-hgt)/2,w,hgt,nullptr,nullptr,wc.hInstance,nullptr);
        BOOL disabled=TRUE;
        if(h)DwmSetWindowAttribute(h,DWMWA_TRANSITIONS_FORCEDISABLED,&disabled,sizeof(disabled));
        return h!=nullptr;
    }
};
bool pump(Channel& ch,const wchar_t* stage,DWORD interval=0){
    if(interval)MsgWaitForMultipleObjects(0,nullptr,FALSE,interval,QS_ALLINPUT);
    MSG m{};
    for(int i=0;i<60&&PeekMessageW(&m,nullptr,0,0,PM_REMOVE);++i){
        if(m.message==WM_QUIT){
            log(wstring(L"PLAYER_CANCEL stage=")+stage+L" reason=WM_QUIT code="+to_wstring(m.wParam));
            return false;
        }
        TranslateMessage(&m);DispatchMessageW(&m);
    }
    if(!skip&&!ch.got(Stop))return true;
    log(wstring(L"PLAYER_CANCEL stage=")+stage+(skip?L" reason=user skip":L" reason=host stop"));
    return false;
}

// Screen dimensions in a queued WM_DISPLAYCHANGE can already be stale.
// Check the current monitor and window on the rendering thread.
bool reconcileDisplay(HWND hwnd,Renderer& render,bool small,bool live,unsigned& seen,const wchar_t* stage){
    const auto snapshot=displayNotice;
    if(live&&(GetSystemMetrics(SM_CMONITORS)!=1||GetSystemMetrics(SM_REMOTESESSION))){
        log(wstring(L"DISPLAY_UNSUPPORTED stage=")+stage);return false;
    }
    if(!small){
        MONITORINFO monitor{sizeof(monitor)};
        RECT current{};
        if(!GetMonitorInfoW(MonitorFromPoint({0,0},MONITOR_DEFAULTTOPRIMARY),&monitor)
            ||!GetWindowRect(hwnd,&current)){
            log(wstring(L"DISPLAY_QUERY_FAILED stage=")+stage);return false;
        }
        const auto& m=monitor.rcMonitor;
        if(!EqualRect(&current,&m)&&!SetWindowPos(hwnd,nullptr,m.left,m.top,m.right-m.left,m.bottom-m.top,
                SWP_NOACTIVATE|SWP_NOZORDER)){
            log(wstring(L"DISPLAY_REFIT_FAILED stage=")+stage);return false;
        }
    }
    bool resized=false;
    if(!render.syncSize(resized)){
        log(wstring(L"DISPLAY_RESIZE_FAILED stage=")+stage+L" "+render.error());return false;
    }
    if(snapshot.sequence!=seen||resized){
        log(wstring(L"DISPLAY_RECHECK stage=")+stage+L" sequence="+to_wstring(snapshot.sequence)+
            L" reported="+to_wstring(snapshot.width)+L"x"+to_wstring(snapshot.height)+L"x"+to_wstring(snapshot.bits)+
            (resized?L" resized ":L" unchanged ")+render.stats());
    }
    seen=snapshot.sequence;
    return true;
}
int prepare(wstring input){
    setLogName(L"prepare.log");beginLog();
    if(!local(input))return 3;
    Handle source(CreateFileW(input.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr));
    if(!source){log(L"source unavailable");return 3;}
    Runtime run;if(!run.mf)return 3;
    Decoder d; Frame f;
    if(!d.open(input,false)||!d.read(f)){log(L"prepare failed "+d.error());return 3;}
    if(!cache(input,f.width,f.height,f.bgra)){log(L"cache write failed");return 3;}
    log(L"CACHE_READY "+to_wstring(f.width)+L"x"+to_wstring(f.height));return 0;
}
int play(Channel& ch,const wstring& mode){
    const auto started=ms();
#ifdef FIRSTLIGHT_SESSION_TEST
    // Only exercise the login wait logic inside the muted test window.
    if(mode!=L"test")return 3;
    const bool live=true;
#else
    const bool live=mode==L"login";
#endif
    Config cfg=load();
    Frame shown;
    if(!local(cfg.video))return 3;
    Handle source(CreateFileW(cfg.video.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr));
    if(!source||!still(cfg.video,shown.width,shown.height,shown.bgra)){
        log(L"CACHE_INVALID_OR_MISSING");return 3;
    }
    log(L"CACHE_READY "+to_wstring(shown.width)+L"x"+to_wstring(shown.height));
    const bool small=mode==L"test";
    if(mode==L"login"&&GetSystemMetrics(SM_CMONITORS)!=1){log(L"DISPLAY_UNSUPPORTED stage=start");return 3;}
    Window window,poster;
    // Only a plain static poster is needed while Windows is locked.
    if(poster.create(small,shown,true)&&showPoster(poster.h,shown,cfg.fill))
        log(L"POSTER_QUEUED "+displayState(poster.h));
    else {poster.close();log(L"POSTER_UNAVAILABLE input="+inputDesktopState());}
    if(!pump(ch,L"poster"))return skip?2:3;
    // Warm only independent resources. The HWND, swap chain, DXGI proof
    // and A/V clock must remain on the interactive side of the switch.
    Renderer render;
    auto device=async(launch::async,[&render,hw=cfg.hardware]{
        const auto then=ms();
        bool ok=false;
        try{ok=render.warmDevice(hw);}catch(...){}
        log(wstring(ok?L"DEVICE_WARM":L"DEVICE_RETRY")+L" setupMs="+to_wstring(ms()-then));
        return ok;
    });
    log(L"MEDIA_PREWARM");
    Runtime runtime;if(!runtime.mf){log(L"MEDIA_INIT_FAILED");return 3;}
    VideoQueue q; q.start(cfg,shown.bgra.size());
    Sound audio;
#if defined(FIRSTLIGHT_SESSION_TEST) && defined(FIRSTLIGHT_AUDIO_SILENT_TEST)
    const bool withAudio=true;
#else
    const bool withAudio=!small;
#endif
    if(withAudio)audio.prepare(cfg.video,cfg.volume);
    auto buildSurface=[&]{
        if(!window.create(small,shown)){
            log(L"CREATE_WINDOW_FAILED "+codeText(GetLastError()));return false;
        }
        device.get(); // transfer exclusive use of the device to this thread
        if(!render.init(window.h,cfg.hardware,cfg.fill)){log(L"RENDER_ERROR "+render.error());return false;}
        log(L"RENDER_READY "+render.stats());
        return true;
    };
    bool deferred=live&&cfg.compatible&&!cfg.serial&&poster.h&&inputDesktopState()==L"inactive";
    if(deferred)log(L"RENDER_DEFERRED until user desktop");
    else if(!buildSurface())return 3;
    // Keep the poster while Windows finishes the desktop transition. The
    // timer includes device creation and is shared with frame verification.
    auto firstDeadline=started+(live?2720:3650);
    long long inactiveSince=0,nextBeat=0,nextLockCheck=0,nextReport=0;
    DesktopSwitchWait switching;
    LockState lockState=LockState::Unknown;
    bool waiting=false,early=false;
    wstring previous;
    for(;;){
        if(!pump(ch,L"desktop-wait"))return skip?2:3;
        auto now=ms();
        if(!early&&live&&ch.got(CompatStarted)){
            early=true;
            firstDeadline=min(started+3600,now+2600);
            log(L"COMPAT_WAITING_FOR_INPUT");
        }
        auto input=inputDesktopState();
        if(early&&ch.got(ShellObserved)){
            if(!switching.began){
                log(L"WAITING_FOR_DESKTOP_SWITCH playerMs="+to_wstring(now-started));
                nextLockCheck=now+1000;nextReport=now+5000;
            }
            if(now>=nextBeat){
                ch.send(Beat);nextBeat=now+200;
            }
            if(input==L"inactive"&&now>=nextLockCheck){
                nextLockCheck=now+1000;
                auto state=sessionLock();
                if(state!=lockState){
                    log(state==LockState::Locked?L"SESSION locked":
                        state==LockState::Unlocked?L"SESSION unlocked":L"SESSION unknown");
                    lockState=state;
                    if(state==LockState::Locked)ch.send(SessionLocked);
                    else ResetEvent(ch[SessionLocked]);
                }
            }
            switching.update(now,input==L"inactive"&&lockState==LockState::Locked);
            firstDeadline=switching.until;
            if(now>=nextReport){
                log(L"DESKTOP_SWITCH_PENDING input="+input+L" elapsedMs="+to_wstring(now-switching.began));
                nextReport=now+15000;
            }
        }
        if(previous!=input){
            log(L"INPUT_STATE input="+input+L" playerMs="+to_wstring(now-started));
            previous=input;
        }
        if(now>=firstDeadline){
            log(L"FRAME_UNVERIFIED desktop wait expired input="+input);return 3;
        }
        if(input==L"default")break;
        if(live&&!cfg.serial&&input==L"inactive"&&poster.h&&IsWindowVisible(poster.h)&&!IsIconic(poster.h)){
            if(!inactiveSince)inactiveSince=now;
            if(!waiting&&!early&&now-inactiveSince>=450){
                waiting=ch.send(WaitingForDesktop);
                if(waiting)log(L"POSTER_WAITING_FOR_DESKTOP");
            }
        }else{
            inactiveSince=0;
            if(waiting){ResetEvent(ch[WaitingForDesktop]);waiting=false;}
        }
        if(!pump(ch,L"desktop-wait",lockState==LockState::Locked?80:20))return skip?2:3;
    }
    const auto activeAt=nowUs();
    if(waiting)ResetEvent(ch[WaitingForDesktop]);
    if(switching.began){
        ResetEvent(ch[SessionLocked]);
        ch.send(Beat);
        // Only the inactive phase can be long. Once visible, never leave
        // a stalled poster blocking the user's desktop for that duration.
        firstDeadline=min(firstDeadline,ms()+1800);
        log(L"DESKTOP_INPUT_ACTIVE waitMs="+to_wstring(ms()-switching.began));
    }
    if(deferred&&!buildSurface())return 3;
    unsigned seen=0;
    if(!pump(ch,L"surface"))return skip?2:3;
    if(!reconcileDisplay(window.h,render,small,live,seen,L"surface"))return 3;
    // A hidden prefill is optional. Some drivers report OCCLUDED even
    // after input switches. Only a later visible present can be verified.
    auto result=render.prefill(shown);
    if(result==Submission::Failed){log(L"PREFILL_FAILED "+render.error());return 3;}
    if(result==Submission::Occluded)log(L"PREFILL_DEFERRED DXGI_STATUS_OCCLUDED "+displayState(window.h));
    else log(L"FRAME_PREFILLED hidden "+displayState(window.h));
#ifdef FIRSTLIGHT_SESSION_TEST
    // Only our private window receives this message. No display modes are set.
    PostMessageW(window.h,WM_DISPLAYCHANGE,32,MAKELPARAM(1920,1080));
#endif
    if(!pump(ch,L"prefill"))return skip?2:3;
    if(displayNotice.sequence!=seen&&!reconcileDisplay(window.h,render,small,live,seen,L"prefill"))return 3;
    log(L"SHOW_BEGIN "+displayState(window.h));
    if(!SetWindowPos(window.h,HWND_TOPMOST,0,0,0,0,
            SWP_SHOWWINDOW|SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOSIZE)){
        log(L"SHOW_FAILED "+codeText(GetLastError()));return 3;
    }
    // The opaque poster remains directly behind the active surface until
    // that surface has a confirmed frame, including on an occluded prefill.
    // Avoid a synchronous activation request during unlock. Keyboard
    // activation is best effort, and never evidence of a presented frame.
    if(!small&&!live)SetForegroundWindow(window.h);
    log(L"WINDOW_SHOWN "+displayState(window.h));
#ifdef FIRSTLIGHT_SESSION_TEST
    PostMessageW(window.h,WM_DISPLAYCHANGE,32,MAKELPARAM(2560,1600));
#endif
    if(!pump(ch,L"show"))return skip?2:3;
    // Recheck any notification delivered during confirmation. A new pass
    // requires a fresh present ID and uses the original absolute deadline.
    for(;;){
        if(!reconcileDisplay(window.h,render,small,live,seen,L"show"))return 3;
        if(ms()>=firstDeadline){log(L"FRAME_UNVERIFIED no remaining presentation budget");return 3;}
        bool verified=render.confirmFirst(shown,int(firstDeadline-ms()));
        if(!pump(ch,L"confirm"))return skip?2:3;
        if(displayNotice.sequence!=seen&&ms()<firstDeadline){
            log(L"FRAME_RECHECK display changed during verification");
            continue;
        }
        if(!verified||displayNotice.sequence!=seen||ms()>=firstDeadline){
            log(L"FRAME_UNVERIFIED "+render.error()+L" "+render.stats());return 3;
        }
        break;
    }
    const auto confirmedAt=nowUs();
    log(L"DXGI_CONFIRMED "+render.stats());
    poster.close();
    if(!ch.send(FrameShown)||!ch.got(Release,800)||ch.got(Stop)){
        log(L"HOST_RELEASE_FAILED");return 3;
    }
    ch.send(Beat);
    // With an ordinary slow sign-in both queues are already primed. If
    // activation was immediate, keep the verified image up and pump events.
    const auto prepareUntil=ms()+4000;
    if(withAudio&&audio.done()&&!audio.ok()){
        log(L"AUDIO_RETRY_AFTER_UNLOCK");
        audio.prepare(cfg.video,cfg.volume);
    }
    for(;;){
        size_t queued=0;bool eos=false;wstring failure;
        {
            lock_guard l(q.m);
            queued=q.frames.size();eos=q.eos;failure=q.failure;
        }
        if(!failure.empty()){log(L"MEDIA_ERROR "+failure);return 3;}
        if(eos&&!queued){log(L"MEDIA_EMPTY");return 3;}
        if((queued>=min<size_t>(3,q.limit)||eos)&&audio.ready()){
            log(L"AV_PRIMED frames="+to_wstring(queued)+L" afterConfirmUs="+to_wstring(nowUs()-confirmedAt));
            break;
        }
        if(ms()>=prepareUntil){log(L"MEDIA_PRIME_TIMEOUT");return 3;}
        ch.send(Beat);
        if(!pump(ch,L"priming",4))return skip?2:3;
    }
    if(displayNotice.sequence!=seen){
        if(!reconcileDisplay(window.h,render,small,live,seen,L"priming")||
           !render.confirmFirst(shown,650))return skip?2:3;
    }
    // The cached poster already presented and verified is video sample 0.
    // Consume its decoder equivalent once, without another blocking vsync.
    {
        lock_guard l(q.m);
        const auto& first=q.frames.front();
        if(first.width!=shown.width||first.height!=shown.height||first.timeUs!=0){
            log(L"DECODE_DIMENSION_MISMATCH");return 3;
        }
        q.spare=move(q.frames.front());q.frames.pop_front();
    }
    q.wake.notify_one();
    const long long start=nowUs();
    log(L"PLAYBACK_STARTED afterConfirmUs="+to_wstring(start-confirmedAt)+
        L" afterActiveUs="+to_wstring(start-activeAt));
    audio.start(start);
    long long last=ms(),deadline=last+45000,beat=0,duration=0;
    int delivered=1,discard=0;
    bool videoComplete=false;
    while(ms()<deadline){
        if(!pump(ch,L"playback",1))return skip?2:3;
        if(displayNotice.sequence!=seen&&!reconcileDisplay(window.h,render,small,live,seen,L"playback"))return 3;
        const auto elapsed=nowUs()-start;
        Frame current;bool ended=false;wstring failure;
        {
            lock_guard l(q.m);
            duration=q.duration;failure=q.failure;
            while(!q.frames.empty()&&q.frames.front().timeUs<=elapsed+1200){
                if(!current.bgra.empty())++discard;
                current=move(q.frames.front());q.frames.pop_front();
                if(delivered==1)break; // always show the very first movement
            }
            ended=q.eos&&q.frames.empty();
        }
        if(!failure.empty()){log(L"MEDIA_ERROR "+failure);return 3;}
        if(!current.bgra.empty()){
            q.wake.notify_one();
            if(!render.present(current)){log(L"PRESENT_FAILED "+render.error());return 3;}
            q.recycle(shown);
            shown=move(current);last=ms();++delivered;
            if(delivered==2){
                const auto movedAt=nowUs();
                log(L"FIRST_MOTION_SUBMITTED ptsUs="+to_wstring(shown.timeUs)+
                    L" afterConfirmUs="+to_wstring(movedAt-confirmedAt)+
                    L" afterActiveUs="+to_wstring(movedAt-activeAt));
            }
        }else if(ended){
            if(duration<=0||elapsed>=min(duration,shown.timeUs+500000)){
                videoComplete=true;break;
            }
        }
        if(ms()-last>2450){log(L"DECODE_STALLED");return 3;}
        if(ms()-beat>=100){ch.send(Beat);beat=ms();}
    }
    if(!videoComplete){log(L"PLAYBACK_TIMEOUT");return 3;}
    log(L"PLAYBACK_END displayed="+to_wstring(delivered)+L" dropped="+to_wstring(discard)+
        L" elapsedUs="+to_wstring(nowUs()-start)+L" lastPtsUs="+to_wstring(shown.timeUs));
    // A ready taskbar only means there is a desktop behind us. Leave the
    // final image opaque until the last PCM sample has left the client.
    ch.send(Beat);
    if(!render.confirmLast(shown,700)){
        log(L"FINAL_FRAME_UNVERIFIED "+render.error());return skip?2:3;
    }
    log(L"FINAL_FRAME_CONFIRMED "+render.stats());
    const auto audioUntil=min(deadline+2000,max(ms()+2000,start/1000+duration/1000+2000));
    while(!audio.done()&&ms()<audioUntil){
        if(!pump(ch,L"audio-drain",5))return skip?2:3;
        ch.send(Beat);
    }
    if(!audio.done()||!audio.ok()){
        log(audio.done()?L"AUDIO_INCOMPLETE":L"AUDIO_DRAIN_TIMEOUT");
        return 3;
    }
    log(L"AV_COMPLETE elapsedUs="+to_wstring(nowUs()-start));
    if(!ch.send(Ending))return 3;
    long long until=ms()+1750;
    while(!ch.got(Visible)&&ms()<until){
        if(!pump(ch,L"ending",20))return skip?2:3;
        ch.send(Beat);
    }
    if(!ch.got(Visible)){log(L"DESKTOP_NOT_READY");return 3;}
    ch.send(Beat);
    log(L"DESKTOP_REVEAL fadeMs="+to_wstring(cfg.fade));
    if(cfg.fade>0&&!fadeOut(window.h,shown,cfg.fill,cfg.fade))log(L"FADE_UNAVAILABLE");
    ShowWindow(window.h,SW_HIDE);
    audio.stop();
    return 0;
}
}
int WINAPI wWinMain(HINSTANCE,HINSTANCE,LPWSTR,int){
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX|SEM_NOOPENFILEERRORBOX);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    try{
        if(__argc==3&&wstring(__wargv[1])==L"--prepare")return prepare(full(__wargv[2]));
        if(__argc!=4||wstring(__wargv[1])!=L"--run")return 3;
#ifdef FIRSTLIGHT_RELEASE
        if(wstring(__wargv[3])!=L"login" && wstring(__wargv[3])!=L"preview")return 3;
#endif
        setLogName(wstring(__wargv[3])==L"login"?L"login.log":L"preview.log");
        Channel ch;if(!ch.connect(__wargv[2]))return 3;
        timeBeginPeriod(1);
        int rc=play(ch,__wargv[3]);
        timeEndPeriod(1);log(L"PLAYER_EXIT code="+to_wstring(rc));return rc;
    }catch(...){log(L"PLAYER_EXCEPTION");return 3;}
}
