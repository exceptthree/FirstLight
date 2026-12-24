#pragma once
#include <windows.h>
#include <string>
#include <vector>
namespace fl {
struct Config {
    std::wstring video;
    int volume=25;
    int fade=500;
    bool fill=true;
    bool hardware=true;
    bool serial=false;
    bool compatible=false;
};
std::wstring here();
std::wstring data();
std::wstring quote(const std::wstring& s);
std::wstring full(const std::wstring& s);
// The portable release ships Optics. Developer probes use the smaller generated clip.
#ifdef FIRSTLIGHT_RELEASE
inline constexpr wchar_t builtinFile[]=L"FirstLight-Optics.mp4";
inline constexpr wchar_t builtinTitle[]=L"FirstLight   /   Optical Systems";
#else
inline constexpr wchar_t builtinFile[]=L"FirstLight.mp4";
inline constexpr wchar_t builtinTitle[]=L"FirstLight   /   Sunrise";
#endif
inline std::wstring builtinVideo(){return full(here()+L"\\..\\media\\"+builtinFile);}
Config load();
bool save(const Config& c);
bool enabled();
bool still(const std::wstring& path,int& w,int& h,std::vector<unsigned char>& pixels);
bool cache(const std::wstring& path,int w,int h,const std::vector<unsigned char>& pixels);
bool local(const std::wstring& path);
void log(const std::wstring& line);
void beginLog();
void setLogName(const std::wstring& name);
long long nowUs();
struct Handle {
    HANDLE h=nullptr;
    Handle()=default;
    explicit Handle(HANDLE v):h(v){}
    ~Handle(){reset();}
    void reset(HANDLE v=nullptr){if(*this) CloseHandle(h);h=v;}
    explicit operator bool() const {return h && h!=INVALID_HANDLE_VALUE;}
    Handle(Handle&& o) noexcept:h(o.h){o.h=nullptr;}
    Handle& operator=(Handle&& o) noexcept { if(this!=&o){reset(o.h);o.h=nullptr;} return *this;}
    Handle(const Handle&)=delete;
    Handle& operator=(const Handle&)=delete;
};
Handle launch(std::wstring exe,std::wstring args, DWORD* pid=nullptr);
std::wstring id(HANDLE h);
std::wstring timestamp();
std::wstring codeText(DWORD err);
inline const std::wstring hostName=L"FirstLight.Host.exe";
inline const std::wstring playerName=L"FirstLight.Player.exe";
inline const std::wstring guardianName=L"FirstLight.Guardian.exe";
inline const std::wstring recoveryName=L"FirstLight.Recovery.exe";
}
namespace fl {
bool tested(const wchar_t* name,const Config& c,bool write=false);
}
