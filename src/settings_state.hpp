#pragma once
#include "control.hpp"
#include "clipinfo.hpp"
#include <objidl.h>
#include <gdiplus.h>
#include <commdlg.h>
#include <shellapi.h>
#include <algorithm>
#include <cmath>
#include <atomic>
#include <memory>
#include <thread>

namespace ui {
using namespace Gdiplus;
using std::wstring;
using std::to_wstring;
constexpr int W=1056,H=646, Top=74, Foot=600;
constexpr UINT Start=WM_APP+1;
constexpr UINT_PTR Watch=15, Info=16;
constexpr DWORD Style=WS_POPUP|WS_MINIMIZEBOX|WS_SYSMENU|WS_CAPTION;

struct Box {
    int x,y,w,h;
    bool hit(int px,int py)const{return px>=x&&py>=y&&px<x+w&&py<y+h;}
};
enum Id { None, Picture, Choose, Builtin, Volume, Fade, Fill, Fit, Reset, Login,
          Help, Minimize, Close, GotIt, Locate, Count };
constexpr Box area[Count]={
    {},{36,106,624,390},{530,521,130,44},{364,550,113,26},
    {700,188,320,32},{700,250,320,32},{700,326,160,40},{860,326,160,40},
    {948,103,72,34},{700,516,320,52},
    {818,16,88,42},{930,0,60,74},{990,0,66,74},
    {629,460,126,42},{301,460,168,42}
};
enum class Job { Idle, Prepare, Preview, Enable, Restore };
enum class Notice { Normal, Busy, Error, Good };
inline bool slider(Id id){return id==Volume||id==Fade;}
inline bool same(const wstring& a,const wstring& b){return !_wcsicmp(a.c_str(),b.c_str());}
inline wstring builtin(){return fl::builtinVideo();}
struct ReadInfo {
    std::atomic<bool> ready{false};
    fl::ClipInfo result;
};

struct Settings {
    HWND hwnd{};
    float scale=1;
    bool active=false,always=false,trial=false,interrupted=false,verified=false;
    bool keyMode=false,tracking=false,help=false,continueEnable=false,ready=false;
    Id hot=None,down=None,focus=Picture;
    fl::Config cfg;
    fl::Handle child;
    Job job=Job::Idle;
    ULONGLONG started{};
    wstring pending,message;
    Notice notice=Notice::Normal;
    int width=0,height=0;
    double fps=0;
    long long duration=0;
    std::vector<unsigned char> pixels;
    std::unique_ptr<Bitmap> image,thumbnail;
    bool thumbFill=false;
    int thumbWidth=0,thumbHeight=0;
    std::shared_ptr<ReadInfo> request;
    bool busy()const{return job!=Job::Idle;}
    bool preset()const{return same(cfg.video,builtin());}
    void draw(){InvalidateRect(hwnd,nullptr,FALSE);}
    void say(wstring txt,Notice n=Notice::Normal){message=std::move(txt);notice=n;draw();}
    void refresh(){
        active=fl::enabled();always=active&&fl::flag(L"always");
        interrupted=fl::flag(L"unclean");
        trial=!interrupted&&ready&&fl::tested(cfg.compatible?L"trial-compat-ok":L"trial-ok",cfg);
        verified=ready&&fl::tested(L"preview-ok",cfg);
        draw();
    }
    bool allowed(Id id)const{
        if(id==None)return false;
        if(help)return id==GotIt||id==Locate||id==Close||id==Minimize;
        if(id==Minimize||id==Close||id==Help)return true;
        if(busy())return false;
        switch(id){
        case Choose:return !active;
        case Builtin:return !active&&!preset()&&fl::fileHere(builtin());
        case Picture:return ready;
        case Login:return active||ready;
        case Fill:case Fit:return !active;
        case Volume:case Fade:case Reset:return true;
        default:return false;
        }
    }
    Id at(int x,int y)const{
        for(int i=1;i<Count;i++)if(area[i].hit(x,y)&&allowed(Id(i)))return Id(i);
        return None;
    }
    void loadArt(std::vector<unsigned char> bgra,int w,int h){
        if(w<1||h<1||bgra.size()!=size_t(w)*h*4)return;
        auto bmp=std::make_unique<Bitmap>(w,h,w*4,PixelFormat32bppRGB,bgra.data());
        if(bmp->GetLastStatus()!=Ok)return;
        thumbnail.reset();image=std::move(bmp);pixels=std::move(bgra);
    }
    void metadata(){
        KillTimer(hwnd,Info);
        request.reset();
        bool supplied=false;
        if(preset()){
            auto name=builtin();name.replace(name.size()-3,3,L"jpg");
            auto bmp=std::make_unique<Bitmap>(name.c_str());
            if(bmp->GetLastStatus()==Ok){
                thumbnail.reset();image=std::move(bmp);pixels.clear();supplied=true;
            }
        }
        auto r=std::make_shared<ReadInfo>();
        try{
            std::thread([r,file=cfg.video,supplied]{
                try{r->result=fl::inspectClip(file,!supplied);}catch(...){}
                r->ready=true;
            }).detach();
            request=r;SetTimer(hwnd,Info,90,nullptr);
        }catch(...){}
    }
    void onInfo(){
        if(!request||!request->ready)return;
        KillTimer(hwnd,Info);
        auto& meta=request->result;
        duration=meta.durationUs;fps=meta.fps;
        if(!meta.bgra.empty())loadArt(std::move(meta.bgra),meta.width,meta.height);
        request.reset();draw();
    }
    bool loadMedia(const wstring& file,bool save){
        int w=0,h=0;std::vector<unsigned char> bgra;
        if(!fl::still(file,w,h,bgra))return false;
        if(save){
            if(fl::enabled())return false;
            auto next=cfg;next.video=file;
            if(!fl::save(next))return false;
            cfg=std::move(next);
        }
        thumbnail.reset();image.reset();pixels.clear();duration=0;fps=0;width=w;height=h;
        loadArt(std::move(bgra),w,h);
        ready=true;metadata();refresh();return true;
    }
    void begin(Job type,const wstring& exe,const wstring& args,const wstring& text){
        if(busy())return;
        child=fl::launch(fl::here()+L"\\"+exe,args);
        if(!child){say(L"无法启动组件，请重新解压完整的 FirstLight 文件夹。",Notice::Error);return;}
        AllowSetForegroundWindow(GetProcessId(child.h));
        started=GetTickCount64();job=type;hot=None;
        say(text,Notice::Busy);SetTimer(hwnd,Watch,110,nullptr);
    }
    void prepare(const wstring& path){
        if(busy()||help)return;
        if(active||fl::enabled()){say(L"请先停用登录播放，再更换动画。");return;}
        if(!fl::local(path)||!fl::fileHere(path)){
            say(L"请选择已保存在本地固定磁盘的视频。",Notice::Error);return;
        }
        pending=path;
        begin(Job::Prepare,fl::playerName,L"--prepare "+fl::quote(path),L"正在载入动画…");
    }
    void save(){
        if(!fl::save(cfg)){
            cfg=fl::load();say(L"设置保存失败，请将软件移到可写目录。",Notice::Error);
        }else say(L"设置已保存",Notice::Good);
        refresh();
    }
    void init(){
        cfg=fl::load();refresh();
        if(!active){
            // New selections use the compatibility policy validated on Win11.
            cfg.compatible=true;cfg.serial=false;cfg.hardware=true;
        }
        if(!loadMedia(cfg.video,false)){
            if(active)say(L"视频已变更，请先停用登录播放并重新选择。",Notice::Error);
            else prepare(cfg.video);
        }else if(active&&!fl::tested(L"login-approved",cfg))
            say(L"检测到配置已变更，请停用后重新启用登录播放。",Notice::Error);
    }
    void preview(bool enable=false){
        if(!ready||busy())return;
        continueEnable=enable;
        begin(Job::Preview,fl::hostName,L"--preview",L"正在全屏预览，按 Esc 跳过…");
    }
    void enroll(){
        refresh();
        if(active||busy()||!ready)return;
        // Do not change a currently enrolled policy. Persist all choices
        // before the recovery process performs its own fresh read-back.
        if(!fl::save(cfg)){say(L"无法保存设置，登录方式未改变。",Notice::Error);return;}
        if(!verified){preview(true);return;}
        begin(Job::Enable,fl::recoveryName,L"--enable-compat",L"请确认登录播放设置…");
    }
    void poll(){
        if(!child)return;
        if(WaitForSingleObject(child.h,0)==WAIT_TIMEOUT){
            if(job!=Job::Prepare||GetTickCount64()-started<30000)return;
            TerminateProcess(child.h,3);
        }
        DWORD rc=3;GetExitCodeProcess(child.h,&rc);
        child.reset();KillTimer(hwnd,Watch);
        Job kind=job;job=Job::Idle;refresh();
        if(kind==Job::Prepare){
            if(rc==0&&loadMedia(pending,true))say(L"动画已载入",Notice::Good);
            else say(ready?L"无法载入该视频，已保留原动画。建议使用 H.264 MP4。":
                L"未找到可用的动画，请选择本地 H.264 MP4 视频。",Notice::Error);
            pending.clear();
        }else if(kind==Job::Preview){
            bool enrollNext=continueEnable;continueEnable=false;
            if(rc==2)say(L"已跳过预览，登录设置未改变。");
            else if(rc!=0||!verified)say(L"预览未完成，请检查视频和音频设备后重试。",Notice::Error);
            else if(enrollNext)enroll();
            else say(L"全屏预览已完成",Notice::Good);
        }else if(rc==2)say(L"操作已取消");
        else if(rc!=0)say(L"登录设置未改变，请检查系统提示。",Notice::Error);
        else if(kind==Job::Restore)say(!active?L"已恢复 Windows 默认登录。":L"登录播放仍已启用。",active?Notice::Error:Notice::Good);
        else if(!active||!fl::tested(L"login-approved",cfg))say(L"登录设置未通过验证，请检查当前状态。",Notice::Error);
        else say(always?L"已开启每次登录播放。":L"已安排下次登录播放一次。",Notice::Good);
    }
    void pick(){
        wchar_t path[32768]{};
        OPENFILENAMEW of{sizeof(of)};of.hwndOwner=hwnd;
        of.lpstrFile=path;of.nMaxFile=32768;
        of.lpstrFilter=L"视频文件\0*.mp4;*.mov;*.m4v;*.wmv;*.avi;*.mkv\0所有文件\0*.*\0\0";
        of.lpstrTitle=L"选择登录动画";
        of.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|OFN_EXPLORER;
        if(GetOpenFileNameW(&of))prepare(path);
    }
    void showHelp(bool on){
        help=on;hot=None;focus=on?GotIt:Help;draw();
    }
    void invoke(Id id){
        if(!allowed(id))return;
        switch(id){
        case Help:showHelp(true);break;
        case GotIt:showHelp(false);break;
        case Locate:ShellExecuteW(hwnd,L"open",fl::here().c_str(),nullptr,nullptr,SW_SHOWNORMAL);break;
        case Close:PostMessageW(hwnd,WM_CLOSE,0,0);break;
        case Minimize:ShowWindow(hwnd,SW_MINIMIZE);break;
        case Picture:preview();break;
        case Choose:pick();break;
        case Builtin:prepare(builtin());break;
        case Volume:case Fade:save();break;
        case Fill:case Fit:cfg.fill=id==Fill;save();break;
        case Reset:
            cfg.volume=25;cfg.fade=500;if(!active)cfg.fill=true;save();break;
        case Login:
            if(active)begin(Job::Restore,fl::recoveryName,L"--restore",L"正在恢复 Windows 默认登录…");
            else enroll();
            break;
        default:break;
        }
    }
    void drag(int x){
        double v=std::clamp((x-706)/308.,0.,1.);
        if(down==Volume)cfg.volume=int(std::lround(v*100));
        if(down==Fade)cfg.fade=int(std::lround(v*30))*50;
        draw();
    }
    void key(WPARAM vk){
        keyMode=true;
        int dir=(vk==VK_LEFT||vk==VK_DOWN)?-1:1;
        if(vk==VK_TAB){
            int inc=GetKeyState(VK_SHIFT)<0?-1:1;
            do{focus=Id((int(focus)+Count+inc)%Count);}while(!allowed(focus));
        }else if(vk==VK_ESCAPE){
            if(help)showHelp(false);else PostMessageW(hwnd,WM_CLOSE,0,0);
        }else if(vk==VK_F1)showHelp(!help);
        else if(GetKeyState(VK_CONTROL)<0&&vk=='O')invoke(Choose);
        else if(vk==VK_F5)invoke(Picture);
        else if(vk==VK_RETURN||vk==VK_SPACE)invoke(focus);
        else if(allowed(focus)&&(vk==VK_LEFT||vk==VK_RIGHT||vk==VK_DOWN||vk==VK_UP)){
            if(focus==Volume){cfg.volume=std::clamp(cfg.volume+dir*5,0,100);save();}
            else if(focus==Fade){cfg.fade=std::clamp(cfg.fade+dir*50,0,1500);save();}
            else if(focus==Fill||focus==Fit)invoke(focus=(dir<0?Fill:Fit));
        }
        draw();
    }
};
} // namespace ui
