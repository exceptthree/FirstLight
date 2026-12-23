#include "../src/firstlight_mark.hpp"
#include <fstream>
#include <vector>
#include <cstdint>
using namespace Gdiplus;
int main(){
    GdiplusStartupInput input;ULONG_PTR token{};
    if(GdiplusStartup(&token,&input,nullptr)!=Ok)return 1;
    std::vector<std::vector<char>> images;
    constexpr unsigned sizes[]={16,20,24,32,40,48,64,96,128,256};
    const CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0x00,0x00,0xf8,0x1e,0xf3,0x2e}};
    for(int sz:sizes){
        Bitmap b(sz,sz,PixelFormat32bppARGB);Graphics g(&b);
        g.SetSmoothingMode(SmoothingModeAntiAlias);g.ScaleTransform(sz/256.f,sz/256.f);
        GraphicsPath p;
        p.AddArc(4,4,86,86,180,90);p.AddArc(166,4,86,86,270,90);
        p.AddArc(166,166,86,86,0,90);p.AddArc(4,166,86,86,90,90);p.CloseFigure();
        SolidBrush ink(Color(0xff151613));g.FillPath(&ink,&p);
        g.SetPixelOffsetMode(PixelOffsetModeHalf);
        ui::mark(g,128,126,sz<32?206:190,0xfffaf9f6,0xffff7a22);
        IStream* mem=nullptr;
        if(FAILED(CreateStreamOnHGlobal(NULL,TRUE,&mem))||b.Save(mem,&png,nullptr)!=Ok)return 2;
        STATSTG st{};mem->Stat(&st,STATFLAG_NONAME);
        std::vector<char> bytes(st.cbSize.LowPart);
        mem->Seek({},STREAM_SEEK_SET,nullptr);ULONG n=0;mem->Read(bytes.data(),bytes.size(),&n);
        if(n!=bytes.size())return 3;
        images.push_back(std::move(bytes));mem->Release();
    }
    std::ofstream out("src/firstlight.ico",std::ios::binary);
    auto write=[&](uint32_t v,int n=2){out.write(reinterpret_cast<char*>(&v),n);};
    write(0);write(1);write(images.size());
    int offset=6+16*images.size();
    for(unsigned i=0;i<images.size();++i){
        write(sizes[i],1);write(sizes[i],1);write(0);write(1);write(32);
        write(images[i].size(),4);write(offset,4);offset+=images[i].size();
    }
    for(const auto& bytes:images)out.write(bytes.data(),bytes.size());
    GdiplusShutdown(token);return out?0:4;
}
