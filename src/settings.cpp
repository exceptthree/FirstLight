#include "skin.hpp"
#include <dwmapi.h>
#include <windowsx.h>
namespace ui {
RECT bounds(HMONITOR monitor,UINT dpi,const RECT* suggestion=nullptr){
    MONITORINFO info{}; info.cbSize=sizeof(info); GetMonitorInfoW(monitor,&info);
    RECT frame{};
    const auto work=info.rcWork;
    int x=frame.right-frame.left,y=frame.bottom-frame.top;
    auto factor=std::min({dpi/96.,(work.right-work.left-x-24)/double(W),(work.bottom-work.top-y-24)/double(H)});
    int w=std::lround(W*factor)+x,h=std::lround(H*factor)+y;
    int l=suggestion?std::clamp(suggestion->left,work.left,work.right-w):(work.left+work.right-w)/2;
    int t=suggestion?std::clamp(suggestion->top,work.top,work.bottom-h):(work.top+work.bottom-h)/2;
    return {l,t,l+w,t+h};
}

LRESULT CALLBACK procedure(HWND hwnd,UINT message,WPARAM wp,LPARAM lp){
    auto* ptr=reinterpret_cast<Settings*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    if(message==WM_NCCREATE) {
        ptr=static_cast<Settings*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        ptr->hwnd=hwnd;
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(ptr));
    }
    if(!ptr) return DefWindowProcW(hwnd,message,wp,lp);
    auto& s=*ptr;
    auto x=[&]{return int(GET_X_LPARAM(lp)/s.scale);};
    auto y=[&]{return int(GET_Y_LPARAM(lp)/s.scale);};

    switch(message){
    case WM_NCCALCSIZE:return 0;
    case WM_NCHITTEST:{
        POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        ScreenToClient(hwnd,&p);
        int px=int(p.x/s.scale),py=int(p.y/s.scale);
        return py<Top&&s.at(px,py)==None?HTCAPTION:HTCLIENT;
    }
    case WM_NCLBUTTONDBLCLK:return 0;
    case WM_CLOSE:
        if(s.job==Job::Enable||s.job==Job::Restore){
            s.say(L"请先完成或取消登录设置。");return 0;
        }
        DestroyWindow(hwnd);return 0;
    case WM_CREATE:
        DragAcceptFiles(hwnd,TRUE); PostMessageW(hwnd,Start,0,0); return 0;
    case Start: s.init();return 0;
    case WM_ACTIVATE:
        if(LOWORD(wp)!=WA_INACTIVE) s.refresh();
        return 0;
    case WM_SIZE:
        if(wp!=SIZE_MINIMIZED){s.scale=float(LOWORD(lp))/W;s.draw();}
        return 0;
    case WM_DPICHANGED:{
        auto hint=reinterpret_cast<RECT*>(lp);
        auto r=bounds(MonitorFromRect(hint,MONITOR_DEFAULTTONEAREST),HIWORD(wp),hint);
        SetWindowPos(hwnd,nullptr,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_NOZORDER|SWP_NOACTIVATE);return 0;
    }
    case WM_ERASEBKGND:return 1;
    case WM_PRINTCLIENT:{
        if(wp){Canvas canvas(s,reinterpret_cast<HDC>(wp));canvas.paint();}
        return 0;
    }
    case WM_PAINT:{
        PAINTSTRUCT ps{};
        HDC dc=BeginPaint(hwnd,&ps);
        RECT r{};GetClientRect(hwnd,&r);
        HDC tmp=CreateCompatibleDC(dc);
        HBITMAP bmp=CreateCompatibleBitmap(dc,r.right,r.bottom);
        auto last=SelectObject(tmp,bmp);
        {Canvas canvas(s,tmp);canvas.paint();}
        BitBlt(dc,0,0,r.right,r.bottom,tmp,0,0,SRCCOPY);
        SelectObject(tmp,last);DeleteObject(bmp);DeleteDC(tmp);
        EndPaint(hwnd,&ps);return 0;
    }
    case WM_TIMER: if(wp==Watch)s.poll();else if(wp==Info)s.onInfo();return 0;
    case WM_DROPFILES:{
        HDROP drop=reinterpret_cast<HDROP>(wp);
        wchar_t file[32768]{};
        auto n=DragQueryFileW(drop,0xffffffff,nullptr,0);
        auto len=DragQueryFileW(drop,0,file,32768);
        DragFinish(drop);
        if(s.busy())return 0;
        if(n!=1 || !len) s.say(L"请一次拖入一个本地视频文件。",Notice::Error);
        else s.prepare(file);
        return 0;
    }
    case WM_KEYDOWN:
        if((wp==' '||wp==VK_RETURN||wp==VK_F5)&&(lp&(1LL<<30)))return 0;
        s.key(wp);return 0;
    case WM_SETCURSOR:
        if(LOWORD(lp)==HTCLIENT){
            SetCursor(LoadCursorW(nullptr,s.hot!=None?IDC_HAND:IDC_ARROW));
            return TRUE;
        }
        break;
    case WM_MOUSEMOVE:{
        if(!s.tracking) {
            TRACKMOUSEEVENT ev{sizeof(ev),TME_LEAVE,hwnd,0};
            s.tracking=TrackMouseEvent(&ev)!=FALSE;
        }
        auto id=s.at(x(),y());
        if(id!=s.hot) {s.hot=id;s.draw();}
        if(slider(s.down)) s.drag(x());
        SetCursor(LoadCursorW(nullptr,id!=None?IDC_HAND:IDC_ARROW));return 0;
    }
    case WM_MOUSELEAVE:s.hot=None;s.tracking=false;s.draw();return 0;
    case WM_LBUTTONDOWN:{
        Id id=s.at(x(),y());
        if(s.help&&id==None&&!Box{266,109,524,428}.hit(x(),y())){s.showHelp(false);return 0;}
        if(id!=None){
            SetCapture(hwnd);
            s.keyMode=false;
            s.focus=s.down=id;
            if(slider(id)) s.drag(x());
            s.draw();
        }
        return 0;
    }
    case WM_LBUTTONUP:{
        Id id=s.down;
        s.down=None;
        if(GetCapture()==hwnd)ReleaseCapture();
        if((s.at(x(),y())==id || slider(id)) && id!=None) s.invoke(id);
        s.draw();return 0;
    }
    case WM_CAPTURECHANGED:
        if(slider(s.down)) s.save();
        s.down=None;s.draw();return 0;
    case WM_DESTROY:
        DragAcceptFiles(hwnd,FALSE);
        PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(hwnd,message,wp,lp);
}

int mainWindow(HINSTANCE instance,int show){
    wchar_t cls[96]{};
    unsigned long long key=14695981039346656037ULL;
    for(auto ch:fl::here()){key^=towlower(ch);key*=1099511628211ULL;}
    swprintf(cls,96,L"FirstLight.Settings.%llx",key);
    if(HWND other=FindWindowW(cls,nullptr)) {
        if(IsIconic(other))ShowWindow(other,SW_RESTORE);
        SetForegroundWindow(other);
        return 0;
    }
    Settings state;
    WNDCLASSEXW wc{};
    wc.cbSize=sizeof(wc);wc.hInstance=instance;
    wc.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(101));
    wc.hIconSm=wc.hIcon;
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    wc.lpszClassName=cls;
    wc.lpfnWndProc=procedure;
    if(!RegisterClassExW(&wc))return 1;
    RECT r=bounds(MonitorFromPoint({0,0},MONITOR_DEFAULTTOPRIMARY),GetDpiForSystem());
    HWND hwnd=CreateWindowExW(0,cls,L"FirstLight  ·  登录动画",Style,
        r.left,r.top,r.right-r.left,r.bottom-r.top,nullptr,nullptr,instance,&state);
    if(!hwnd)return 1;
    DWORD rounding=3;
    DwmSetWindowAttribute(hwnd,33,&rounding,sizeof(rounding));
    MARGINS margins{0,0,1,0};
    DwmExtendFrameIntoClientArea(hwnd,&margins);
    SetWindowPos(hwnd,nullptr,0,0,0,0,SWP_FRAMECHANGED|SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
    ShowWindow(hwnd,show);UpdateWindow(hwnd);
    MSG msg{};
    while(GetMessageW(&msg,nullptr,0,0)>0){
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return int(msg.wParam);
}
} // namespace

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR,int show){
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HRESULT initialized=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    using namespace Gdiplus;
    GdiplusStartupInput startup;
    ULONG_PTR token=0;
    if(GdiplusStartup(&token,&startup,nullptr)!=Ok)return 1;
    int status=ui::mainWindow(instance,show);
    GdiplusShutdown(token);
    if(SUCCEEDED(initialized))CoUninitialize();
    return status;
}
