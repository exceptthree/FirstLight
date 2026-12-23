#include "control.hpp"
#include <algorithm>
#include <shellapi.h>

using namespace fl;
using namespace std;
namespace {
constexpr wchar_t title[]=L"FirstLight · 登录动画";
int warn(const wstring& text){
    MessageBoxW(nullptr,text.c_str(),title,MB_OK|MB_ICONWARNING|MB_SETFOREGROUND);return 3;
}
void info(const wstring& text){
    MessageBoxW(nullptr,text.c_str(),title,MB_OK|MB_ICONINFORMATION|MB_SETFOREGROUND);
}
bool consent(const wstring& message){
    return MessageBoxW(nullptr,message.c_str(),title,MB_YESNO|MB_DEFBUTTON2|MB_ICONWARNING|MB_SETFOREGROUND)==IDYES;
}
bool shellUnset(){
    DWORD bytes=0;
    auto status=RegGetValueW(HKEY_CURRENT_USER,userKey,L"Shell",RRF_RT_ANY,nullptr,nullptr,&bytes);
    return status==ERROR_FILE_NOT_FOUND||status==ERROR_PATH_NOT_FOUND;
}
bool stockDesktop(){
    wchar_t shell[512]{};DWORD bytes=sizeof(shell);
    if(RegGetValueW(HKEY_LOCAL_MACHINE,userKey,L"Shell",RRF_RT_REG_SZ|RRF_RT_REG_EXPAND_SZ,nullptr,shell,&bytes)!=ERROR_SUCCESS)
        return false;
    return _wcsicmp(shell,L"explorer.exe")==0;
}
int disarm(){
    bool was=enabled();
    if(!was&&!shellUnset())return warn(L"此账户已有其他桌面启动设置，FirstLight 未做更改。");
    if(!restore())return warn(L"无法恢复默认登录。请先保留程序文件，按使用说明中的恢复步骤操作。");
    mark(L"always",false);mark(L"unclean",false);mark(L"trial-ok",false);
    mark(L"trial-compat-ok",false);mark(L"compat-allowed",false);mark(L"login-approved",false);
    if(!hasDesktop()&&stockDesktop()&&!startDesktop(true,true))
        return warn(L"登录动画已关闭。如桌面没有出现，请在任务管理器中运行 explorer.exe。");
    info(was?L"已恢复默认登录。下次登录将直接进入 Windows 桌面。":L"当前账户未启用登录动画。");
    return 0;
}
bool canRepeat(const Config& cfg){
    return !flag(L"unclean")&&tested(cfg.compatible?L"trial-compat-ok":L"trial-ok",cfg);
}
int arm(bool compat){
    setLogName(L"enrollment.log");beginLog();
    log(compat?L"SELECTED compat":L"SELECTED strict");
    if(enabled()){info(L"当前账户已启用登录动画。");return 0;}
    if(!shellUnset()||!stockDesktop())return warn(L"无法确认 Windows 默认桌面设置。为避免覆盖现有设置，已取消。");
    if(GetSystemMetrics(SM_CMONITORS)!=1||GetSystemMetrics(SM_REMOTESESSION)||!hasDesktop())
        return warn(L"请在本机使用单个显示器，待 Windows 桌面加载完毕后再启用。");
    if(!ownRun(hostName)||!ownRun(guardianName)||!ownRun(recoveryName)||!ownRun(playerName))
        return warn(L"缺少组件或程序没有放在本地固定磁盘上。");
    auto cfg=load();
    if(cfg.compatible!=compat||(compat&&cfg.serial)){
        log(L"ENROLLMENT_REJECTED saved mode mismatch");
        return warn(L"登录设置已变化，请重新打开 FirstLight。");
    }
    int w=0,h=0;vector<unsigned char> image;
    if(!still(cfg.video,w,h,image))return warn(L"无法读取动画首帧。请重新选择视频。");
    if(!tested(L"preview-ok",cfg))return warn(L"请先完整预览当前动画，确认画面和声音正常。");
    const bool permanent=canRepeat(cfg);
    const auto command=loginCommand();
    if(command.size()>250)return warn(L"程序路径过长。请将整个 FirstLight 文件夹移动到较短的本地路径后重试。");
    const wstring message=wstring(permanent?
        L"为当前账户开启每次登录播放？\n\n上次登录已播放完成。可随时选择“恢复默认登录”关闭。":
        L"下次登录时启用一次？\n\n本次只播放一次。成功后可回到 FirstLight 开启每次登录播放。")+
        L"\n\nFirstLight 将更改当前账户的桌面启动入口，不更改密码或身份验证方式。"+
        (compat?L"必要时会先启动资源管理器，可能短暂看到桌面。":L"若无法显示动画，将尝试恢复桌面。")+
        L"启用期间请勿移动或删除程序。"
        L"\n\n如遇黑屏，请按 Ctrl + Shift + Esc，在任务管理器中运行以下恢复工具。\n"+
        quote(here()+L"\\"+recoveryName);
    if(!consent(message)){log(L"CANCELLED");return 2;}
    if(!shellUnset()||!stockDesktop()||!tested(L"preview-ok",cfg)||
       permanent!=canRepeat(cfg)||GetSystemMetrics(SM_CMONITORS)!=1||
       GetSystemMetrics(SM_REMOTESESSION)||!hasDesktop())
        return warn(L"桌面环境或播放设置已变化，请重新检查后再启用。");
    if(!tested(L"login-approved",cfg,true)||!tested(L"login-approved",load())){
        mark(L"login-approved",false);
        return warn(L"无法核验当前播放设置。请重新打开 FirstLight 后再试。");
    }
    log(compat?L"READBACK compat verified":L"READBACK strict verified");
    // An interrupted session invalidates both trial modes. Clear their
    // records before retiring the interruption marker, never on cancel.
    if((flag(L"unclean")&&(!mark(L"trial-ok",false)||!mark(L"trial-compat-ok",false)))||
       !mark(L"unclean",false)||!mark(L"always",permanent)){
        mark(L"login-approved",false);
        return warn(L"无法保存登录设置。请确认 FirstLight 文件夹可写。");
    }
    // Existing values are never adopted, edited or overwritten.
    if(!shellUnset()||RegSetKeyValueW(HKEY_CURRENT_USER,userKey,L"Shell",REG_SZ,command.c_str(),
          DWORD((command.size()+1)*sizeof(wchar_t)))!=ERROR_SUCCESS||!enabled()){
        mark(L"always",false);mark(L"login-approved",false);
        return warn(L"未能确认登录设置。请先选择“恢复默认登录”。");
    }
    log(wstring(L"ARMED ")+(compat?L"compat":L"strict")+(permanent?L" persistent":L" once"));
    info(permanent?L"已开启每次登录播放。":L"已启用一次，下次登录时播放。");
    return 0;
}
}
int WINAPI wWinMain(HINSTANCE,HINSTANCE,LPWSTR,int){
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if(__argc>2)return 3;
    const wstring arg=__argc>1?__wargv[1]:L"--restore";
    if(arg==L"--status")return enabled()?1:shellUnset()?0:3;
    if(arg==L"--restore")return disarm();
    if(arg==L"--enable"||arg==L"--enable-compat")return arm(arg==L"--enable-compat");
    return 3;
}
