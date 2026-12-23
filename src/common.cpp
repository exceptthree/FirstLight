#include "common.hpp"
#include <algorithm>
#include <bcrypt.h>
#include <sddl.h>
#include <shlobj.h>
#include <cstring>
#include <sstream>
#include <iomanip>
namespace fl {
using namespace std;
wstring full(const wstring& s) {
    wchar_t buf[32768];
    DWORD n=GetFullPathNameW(s.c_str(),32768,buf,nullptr);
    return (n && n<32768)?wstring(buf):s;
}
wstring here(){
    wchar_t file[32768]{};
    GetModuleFileNameW(nullptr,file,32768);
    wstring result(file);
    const auto at=result.find_last_of(L'\\');
    auto dir=result.substr(0,at);
#ifdef FIRSTLIGHT_RELEASE
    // The public app lives beside runtime/. Helpers still share a single
    // runtime base, including when launched directly for emergency recovery.
    if(_wcsicmp(result.c_str()+at+1,L"FirstLight.exe")==0){
        if(GetFileAttributesW((dir+L"\\runtime").c_str())!=INVALID_FILE_ATTRIBUTES)
            return dir+L"\\runtime";
        if(GetFileAttributesW((dir+L"\\bin\\FirstLight.Host.exe").c_str())!=INVALID_FILE_ATTRIBUTES)
            return dir+L"\\bin";
    }
#endif
    return dir;
}
static wstring userId(){
    Handle token; alignas(void*) BYTE info[2048]{}; DWORD bytes=0;
    if(OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token.h) &&
       GetTokenInformation(token.h,TokenUser,info,sizeof(info),&bytes)){
        LPWSTR s=nullptr;
        if(ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(info)->User.Sid,&s)){
            wstring value(s); LocalFree(s); return value;
        }
    }
    return L"unavailable";
}
wstring data(){
    static const wstring dir=[]{
        auto parent=full(here()+L"\\..\\userdata");
        CreateDirectoryW(parent.c_str(),nullptr);
        auto path=parent+L"\\"+userId();
        CreateDirectoryW(path.c_str(),nullptr);
        return path;
    }(); return dir;
}
wstring quote(const wstring& s){
    wstring out=L"\""; unsigned n=0;
    for(auto c:s){
        if(c==L'\\'){++n;continue;}
        out.append(c==L'"'?n*2+1:n,L'\\'); out+=c; n=0;
    }
    out.append(n*2,L'\\'); return out+L"\"";
}
wstring id(HANDLE h){return to_wstring(reinterpret_cast<UINT_PTR>(h));}
Handle launch(wstring exe,wstring args,DWORD* pid){
    STARTUPINFOW si{sizeof(si)}; PROCESS_INFORMATION pi{};
    wstring cmd=quote(exe)+L" "+args;
    if(!CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,FALSE,CREATE_DEFAULT_ERROR_MODE,
                       nullptr,here().c_str(),&si,&pi))return {};
    if(pid)*pid=pi.dwProcessId;
    CloseHandle(pi.hThread);
    return Handle(pi.hProcess);
}
long long nowUs(){
    static LONGLONG freq=[](){ LARGE_INTEGER q{};QueryPerformanceFrequency(&q);return q.QuadPart; }();
    LARGE_INTEGER t{}; QueryPerformanceCounter(&t);
    return t.QuadPart/freq*1000000+t.QuadPart%freq*1000000/freq;
}
wstring timestamp(){
    SYSTEMTIME t{};GetLocalTime(&t);wchar_t buf[64];
    swprintf(buf,64,L"%04d-%02d-%02d %02d:%02d:%02d.%03d",t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,t.wMilliseconds);
    return buf;
}
wstring codeText(DWORD err){
    wchar_t buf[1024]{};
    FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM|FORMAT_MESSAGE_IGNORE_INSERTS,nullptr,err,0,buf,1024,nullptr);
    return to_wstring(err)+L" "+buf;
}
static wstring logName=L"latest.log";
void setLogName(const wstring& name){logName=name;}
void beginLog(){
    auto rotate=[](const wstring& name){
        auto path=data()+L"\\"+name;
        MoveFileExW(path.c_str(),(path+L".previous").c_str(),MOVEFILE_REPLACE_EXISTING);
    };
    rotate(logName);
    if(logName==L"login.log"||logName==L"preview.log")rotate(L"latest.log");
}
void log(const wstring& line){
    wstring s=timestamp()+L"  "+to_wstring(nowUs())+L" us  ["+to_wstring(GetCurrentProcessId())+L"] "+line+L"\r\n";
    string text(s.size()*4,0);
    int n=WideCharToMultiByte(CP_UTF8,0,s.data(),int(s.size()),text.data(),int(text.size()),nullptr,nullptr);
    auto append=[&](const wstring& name){
        Handle file(CreateFileW((data()+L"\\"+name).c_str(),FILE_APPEND_DATA,
             FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_ALWAYS,0,nullptr));
        DWORD done{};if(file)WriteFile(file.h,text.data(),n,&done,nullptr);
    };
    append(logName);
    // Keep real login diagnostics even after subsequent tests and previews.
    if(logName==L"login.log"||logName==L"preview.log")append(L"latest.log");
}
bool local(const wstring& s){
    if(s.size()<4 || !iswalpha(s[0]) || s[1]!=L':' || s[2]!=L'\\' || s.find_first_of(L":\"\r\n",2)!=wstring::npos)return false;
    return GetDriveTypeW(s.substr(0,3).c_str())==DRIVE_FIXED;
}
Config load(){
    Config c;
    auto ini=data()+L"\\FirstLight.ini";
    auto number=[&](LPCWSTR k,int def,int max){return clamp(int(GetPrivateProfileIntW(L"Playback",k,def,ini.c_str())),0,max);};
    wchar_t path[32768]{};
    GetPrivateProfileStringW(L"Playback",L"Video",L"",path,32768,ini.c_str());
    c.video=*path?full(path):builtinVideo();
    c.volume=number(L"Volume",25,100); c.fade=number(L"Fade",500,1500);
    c.serial=number(L"Serial",0,1); c.fill=number(L"Fill",1,1); c.hardware=number(L"Hardware",1,1);
#ifdef FIRSTLIGHT_RELEASE
    c.compatible=number(L"Compatible",1,1)!=0;
#else
    c.compatible=number(L"Compatible",0,1)!=0;
#endif
    return c;
}
static bool atomicWrite(const wstring& path,const void* head,DWORD bytes,const void* tail=nullptr,DWORD size=0){
    auto tmp=path+L"."+to_wstring(GetCurrentProcessId())+L".tmp";
    Handle f(CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr));
    if(!f)return false;
    DWORD done=0;
    bool ok=WriteFile(f.h,head,bytes,&done,nullptr)&&done==bytes&&
        (!size||(WriteFile(f.h,tail,size,&done,nullptr)&&done==size))&&FlushFileBuffers(f.h);
    f.reset();
    if(ok&&MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))return true;
    DeleteFileW(tmp.c_str());return false;
}
bool save(const Config& cfg){
    if(!local(cfg.video))return false;
    wostringstream s;s<<L"\ufeff[Playback]\r\nVideo="<<full(cfg.video)<<L"\r\nVolume="<<cfg.volume
      <<L"\r\nFade="<<cfg.fade<<L"\r\nFill="<<cfg.fill<<L"\r\nHardware="<<cfg.hardware<<L"\r\nSerial="<<cfg.serial
      <<L"\r\nCompatible="<<cfg.compatible<<L"\r\n";
    auto str=s.str();return atomicWrite(data()+L"\\FirstLight.ini",str.data(),DWORD(str.size()*2));
}
// Cache identity includes the canonical pathname, volume/file index, write time and length.
// Reject replaced files even if the filename and media duration remain the same.
struct Stamp { DWORD vol,ih,il,sh,sl,th,tl; };
struct Header { DWORD magic,w,h; Stamp stamp; unsigned char sha[32]; };
static bool identity(const wstring& path,Stamp& s) {
    if(!local(path))return false;
    Handle f(CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr));
    BY_HANDLE_FILE_INFORMATION i{};
    if(!f||!GetFileInformationByHandle(f.h,&i)||(i.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY))return false;
    s={i.dwVolumeSerialNumber,i.nFileIndexHigh,i.nFileIndexLow,i.nFileSizeHigh,i.nFileSizeLow,i.ftLastWriteTime.dwHighDateTime,i.ftLastWriteTime.dwLowDateTime};
    return i.nFileSizeHigh||i.nFileSizeLow;
}
static bool hash(const void* bytes,size_t n,unsigned char* result){
    BCRYPT_ALG_HANDLE alg{};
    if(BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0)return false;
    auto hr=BCryptHash(alg,nullptr,0,(PUCHAR)bytes,ULONG(n),result,32);
    BCryptCloseAlgorithmProvider(alg,0);return hr>=0;
}
static wstring cacheName(const wstring& path){
    wstring canonical=full(path); CharLowerBuffW(canonical.data(),DWORD(canonical.size())); unsigned char key[32]{};
    if(!hash(canonical.data(),canonical.size()*2,key))return L"";
    wostringstream s;s<<data()<<L"\\frame-"<<hex<<setfill(L'0');
    for(int i=0;i<12;++i)s<<setw(2)<<unsigned(key[i]);
    return s.str()+L".bgra";
}
static bool dimensions(unsigned w,unsigned h){return w>0&&h>0&&w<=8192&&h<=8192&&w*h<=16777216;}
bool cache(const wstring& path,int w,int h,const vector<unsigned char>& pixels){
    Header hdr{0x334c4642,unsigned(w),unsigned(h)}; auto name=cacheName(path);
    if(name.empty()||!dimensions(w,h)||pixels.size()!=size_t(w)*h*4||!identity(path,hdr.stamp)||!hash(pixels.data(),pixels.size(),hdr.sha))return false;
    return atomicWrite(name,&hdr,sizeof hdr,pixels.data(),DWORD(pixels.size()));
}
bool still(const wstring& path,int& w,int& h,vector<unsigned char>& pixels){
    Stamp s{};Header hdr{}; DWORD n{}; LARGE_INTEGER size{};
    if(!identity(path,s))return false;
    Handle f(CreateFileW(cacheName(path).c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN,nullptr));
    if(!f||!ReadFile(f.h,&hdr,sizeof hdr,&n,nullptr)||n!=sizeof hdr||hdr.magic!=0x334c4642||
       memcmp(&hdr.stamp,&s,sizeof s)||!dimensions(hdr.w,hdr.h)||!GetFileSizeEx(f.h,&size)||
       size.QuadPart!=LONGLONG(sizeof hdr+hdr.w*hdr.h*4))return false;
    vector<unsigned char> image(hdr.w*hdr.h*4); unsigned char sha[32];
    if(!ReadFile(f.h,image.data(),DWORD(image.size()),&n,nullptr)||n!=image.size()||
       !hash(image.data(),image.size(),sha)||memcmp(sha,hdr.sha,32))return false;
    w=int(hdr.w);h=int(hdr.h);pixels.swap(image);return true;
}
} // namespace fl

namespace fl {
bool enabled(){
    wchar_t path[32768]{};DWORD bytes=sizeof path;
    auto match=quote(here()+L"\\"+hostName)+L" --login";
    return RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon",
                        L"Shell",RRF_RT_REG_SZ,nullptr,path,&bytes)==ERROR_SUCCESS && _wcsicmp(match.c_str(),path)==0;
}
}

namespace fl {
// A successful playback test only applies to this clip, these binaries and
// presentation settings. Sliders that do not affect frame validation are excluded.
static wstring testIdentity(const Config& c){
    wstring record=L"FirstLight.2\n"+full(c.video)+L"\n"+to_wstring(c.hardware)+
        to_wstring(c.fill)+to_wstring(c.serial)+L"\n";
    const wstring base=here()+L"\\";
    for(const auto& file:vector<wstring>{c.video,base+hostName,base+guardianName,base+playerName,base+recoveryName}){
        Stamp stamp{};
        if(!identity(file,stamp))return L"";
        record+=to_wstring(stamp.vol)+L"/"+to_wstring(stamp.ih)+L"/"+to_wstring(stamp.il)+L"/"+
                to_wstring(stamp.sh)+L"/"+to_wstring(stamp.sl)+L"/"+to_wstring(stamp.th)+L"/"+to_wstring(stamp.tl)+L"\n";
    }
    CharLowerBuffW(record.data(),DWORD(record.size()));
    record+=to_wstring(GetSystemMetrics(SM_CXSCREEN))+L"x"+to_wstring(GetSystemMetrics(SM_CYSCREEN));
    return record;
}
bool tested(const wchar_t* name,const Config& c,bool write){
    const auto path=data()+L"\\"+name;
    auto value=testIdentity(c);
    const bool approval=wcscmp(name,L"login-approved")==0;
    auto reject=[&](const wstring& why){
        if(approval)log(L"POLICY_CHECK_FAILED "+why);
        return false;
    };
    if(value.empty())return reject(L"file identity unavailable");
    // The full-screen preview tests the renderer, irrespective of login
    // policy. Only the separate approval is bound to the explicit choice.
    value+=L"\n"+wstring(name);
    if(approval){
        if(c.serial&&c.compatible)return reject(L"serial and compatibility conflict");
        value+=c.compatible?L"\ncompat":L"\nstrict";
    }
    unsigned char token[32]{},saved[32]{};
    if(!hash(value.data(),value.size()*2,token))return reject(L"identity unavailable");
    if(write)return atomicWrite(path,token,32)||reject(L"write failed");
    Handle f(CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr));
    if(!f)return reject(L"open error="+to_wstring(GetLastError()));
    LARGE_INTEGER size{};
    if(!GetFileSizeEx(f.h,&size)||size.QuadPart!=32)return reject(L"invalid size");
    DWORD n=0;
    if(!ReadFile(f.h,saved,32,&n,nullptr)||n!=32)return reject(L"read error="+to_wstring(GetLastError()));
    return memcmp(token,saved,32)==0||reject(L"mode, display, media or binaries changed");
}
}
