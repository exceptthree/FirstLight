#include "../src/skin.hpp"
#include <filesystem>
#include <iostream>
using namespace ui;
namespace fs=std::filesystem;
void snapshot(Settings& s,float k,const wchar_t* name){
    s.scale=k;
    const int w=int(std::lround(W*k)),h=int(std::lround(H*k));
    HDC screen=GetDC(nullptr),dc=CreateCompatibleDC(screen);
    HBITMAP bmp=CreateCompatibleBitmap(screen,w,h);auto old=SelectObject(dc,bmp);
    {Canvas canvas(s,dc);canvas.paint();}
    SelectObject(dc,old);
    {
        const CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0x00,0x00,0xf8,0x1e,0xf3,0x2e}};
        Bitmap picture(bmp,nullptr);
        if(picture.Save(name,&png,nullptr)!=Ok)throw std::runtime_error("PNG save");
    }
    DeleteObject(bmp);DeleteDC(dc);ReleaseDC(nullptr,screen);
}
int main(){
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if(fs::path(fl::here()).parent_path().parent_path().parent_path().filename()!=L"build")return 1;
    GdiplusStartupInput in;ULONG_PTR token{};
    if(GdiplusStartup(&token,&in,nullptr)!=Ok)return 2;
    {
        Settings s;
        s.hwnd=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,1056,646,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        if(!s.hwnd)return 3;
        s.init();
        if(!s.ready)return 4;
        for(int t=0;s.request&&t<200;t++){Sleep(25);s.onInfo();}
        snapshot(s,1,L"ui.png");snapshot(s,1.5,L"ui-large.png");
        s.help=true;s.focus=GotIt;s.keyMode=true;snapshot(s,1,L"info.png");
        s.help=false;s.keyMode=false;s.interrupted=true;snapshot(s,1,L"interrupted.png");
        s.active=true;s.always=true;snapshot(s,1,L"active.png");
        s.active=s.always=s.interrupted=s.ready=false;
        s.image.reset();snapshot(s,1,L"empty.png");
        DestroyWindow(s.hwnd);
    }
    GdiplusShutdown(token);return 0;
}
