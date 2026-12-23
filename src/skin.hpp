#pragma once
#include "settings_state.hpp"
#include "firstlight_mark.hpp"

namespace ui {
constexpr ARGB paper=0xfffaf9f6, black=0xff141513, dim=0xff60615e, faint=0xff858680,
               stroke=0xffd4d4ce, muted=0xffe9e8e2, white=0xffffffff, accent=0xffff7a22,
               amber=0xffba4800, warning=0xffad3c15;
struct Canvas {
    Settings& s;
    Graphics g;
    Canvas(Settings& st,HDC dc):s(st),g(dc){
        g.SetPageUnit(UnitPixel);g.ScaleTransform(s.scale,s.scale);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
    }
    void box(Box b,ARGB c){
        if(!b.w||!b.h)return;
        SolidBrush fill{Color(c)};
        const auto save=g.GetSmoothingMode();g.SetSmoothingMode(SmoothingModeNone);
        g.FillRectangle(&fill,b.x,b.y,b.w,b.h);g.SetSmoothingMode(save);
    }
    void outline(Box b,ARGB c,int z=1){
        box({b.x,b.y,b.w,z},c);box({b.x,b.y+b.h-z,b.w,z},c);
        box({b.x,b.y,z,b.h},c);box({b.x+b.w-z,b.y,z,b.h},c);
    }
    void line(float x,float y,float x2,float y2,ARGB color,float width=1.5f){
        Pen p(Color(color),width);g.DrawLine(&p,x,y,x2,y2);
    }
    void dot(int x,int y,int r,ARGB color){
        SolidBrush b{Color(color)};g.FillEllipse(&b,x-r,y-r,2*r,2*r);
    }
    void ring(int x,int y,int r,ARGB color,float w=1.5f){
        Pen p(Color(color),w);g.DrawEllipse(&p,x-r,y-r,2*r,2*r);
    }
    void poly(std::initializer_list<Point> list,ARGB c){
        SolidBrush b{Color(c)};g.FillPolygon(&b,list.begin(),int(list.size()));
    }
    void text(const wstring& t,Box a,float px,ARGB c=black,bool bold=false,int align=0,
              const wchar_t* family=L"Microsoft YaHei UI"){
        Font f(family,px,bold?FontStyleBold:FontStyleRegular,UnitPixel);
        SolidBrush ink{Color(c)};
        StringFormat fmt(StringFormat::GenericTypographic());
        fmt.SetFormatFlags(StringFormatFlagsNoWrap);
        fmt.SetAlignment(align==1?StringAlignmentCenter:align==2?StringAlignmentFar:StringAlignmentNear);
        fmt.SetLineAlignment(StringAlignmentCenter);fmt.SetTrimming(StringTrimmingEllipsisCharacter);
        g.DrawString(t.c_str(),int(t.size()),&f,RectF(float(a.x),float(a.y),float(a.w),float(a.h)),&fmt,&ink);
    }
    void latin(const wstring& t,Box a,float px,ARGB c=black,bool bold=false,int align=0){
        text(t,a,px,c,bold,align,L"Arial");
    }
    void mono(const wstring& t,Box a,float px,ARGB c=dim,bool bold=false,int align=0){
        text(t,a,px,c,bold,align,L"Consolas");
    }
    bool hover(Id i)const{return s.hot==i&&s.allowed(i);}
    bool pressed(Id i)const{return s.down==i&&hover(i);}
    void arrow(int x,int y,ARGB c,int radius=6){
        line(x-10,y,x+8,y,c,1.8f);line(x+8,y,x+8-radius,y-radius,c,1.8f);
        line(x+8,y,x+8-radius,y+radius,c,1.8f);
    }
    void header(){
        mark(g,56,36,40,black,accent);
        latin(L"FirstLight",{89,16,141,40},27,black,true);
        box({233,26,1,22},stroke);
        text(L"登录动画",{253,18,130,38},15,dim);
        if(hover(Help))box(area[Help],muted);
        ring(841,37,8,dim);
        latin(L"?",{834,26,14,22},12,dim,true,1);
        text(L"帮助",{859,18,44,38},14,dim);
        box({919,27,1,20},stroke);
        if(hover(Minimize))box(area[Minimize],muted);
        if(hover(Close))box(area[Close],0xffc63b2b);
        line(954,37,967,37,black,1.4f);
        const auto c=hover(Close)?white:black;
        line(1016,31,1028,43,c,1.5f);line(1016,43,1028,31,c,1.5f);
        box({0,Top,W,1},stroke);
    }
    void framing(Box b){
        ARGB c=hover(Picture)?accent:black;
        for(int i:{0,1})for(int j:{0,1}){
            int x=i?b.x+b.w-2:b.x,y=j?b.y+b.h-2:b.y;
            box({x-(i?12:0),y,14,2},c);
            box({x,y-(j?12:0),2,14},c);
        }
    }
    void cover(){
        const auto b=area[Picture];
        box(b,s.image?0xff151515:0xffedece6);
        if(s.image){
            // Resize once per artwork, display scale or fitting change.
            // Dragging the sliders only blits an already-sized bitmap.
            const int tw=std::lround(b.w*s.scale),th=std::lround(b.h*s.scale);
            if(!s.thumbnail||s.thumbWidth!=tw||s.thumbHeight!=th||s.thumbFill!=s.cfg.fill){
                auto w0=static_cast<int>(s.image->GetWidth()),h0=static_cast<int>(s.image->GetHeight());
                auto kx=float(tw)/w0,ky=float(th)/h0;
                auto k=s.cfg.fill?std::max(kx,ky):std::min(kx,ky);
                int w=int(std::round(w0*k)),h=int(std::round(h0*k));
                auto paint=std::make_unique<Bitmap>(tw,th,PixelFormat32bppPARGB);
                Graphics target(paint.get());
                target.Clear(black);
                target.SetInterpolationMode(InterpolationModeHighQualityBicubic);
                target.SetPixelOffsetMode(PixelOffsetModeHalf);
                ImageAttributes attrs;attrs.SetWrapMode(WrapModeTileFlipXY);
                if(target.DrawImage(s.image.get(),Rect((tw-w)/2,(th-h)/2,w,h),0,0,w0,h0,UnitPixel,&attrs)==Ok){
                    s.thumbnail=std::move(paint);
                    s.thumbWidth=tw;s.thumbHeight=th;s.thumbFill=s.cfg.fill;
                }
            }
            if(s.thumbnail){
                auto state=g.Save();
                g.ResetTransform();
                g.DrawImage(s.thumbnail.get(),int(std::lround(b.x*s.scale)),int(std::lround(b.y*s.scale)),0,0,tw,th,UnitPixel);
                g.Restore(state);
            }
        }else{
            for(int x=b.x+14;x<b.x+b.w;x+=18)
                for(int y=b.y+12;y<b.y+b.h;y+=18)box({x,y,1,1},0xffd2d1ca);
            mark(g,348,265,82,black,accent);
            text(s.busy()?L"正在载入动画…":L"拖入本地视频，或点击「更换视频」",{46,312,604,40},15,dim,false,1);
        }
        framing(b);
        if(s.ready){
            const bool hi=hover(Picture);
            const ARGB ink=hi?black:white;
            box({60,430,147,42},pressed(Picture)?0xffe46c16:hi?accent:0xf5141513);
            poly({{78,444},{78,458},{89,451}},ink);
            text(L"全屏预览",{100,430,74,42},14,ink,true);
            mono(L"F5",{166,430,31,42},12,hi?black:0xffcfcec9,false,1);
        }
    }
    void file(){
        // A folded file with two perforations distinguishes the source from the play control.
        box({36,521,42,46},0xffedede7);
        line(47,533,59,533,black);line(59,533,66,540,black);
        line(66,540,66,555,black);line(66,555,47,555,black);line(47,556,47,532,black);
        poly({{58,532},{58,541},{67,541}},accent);
        poly({{53,541},{53,550},{60,545}},black);
        auto name=s.cfg.video.substr(s.cfg.video.find_last_of(L"\\/")+1);
        if(s.preset())name=L"FirstLight   /   Sunrise";
        if(!s.ready)name=L"选择动画视频";
        text(name,{94,516,423,30},s.preset()&&s.ready?17.f:16.f,black,true,0,
            s.preset()&&s.ready?L"Arial":L"Microsoft YaHei UI");
        wstring details;
        if(s.ready){
            details=to_wstring(s.width)+L" × "+to_wstring(s.height);
            if(s.fps>0)details+=L"  /  "+to_wstring(int(std::round(s.fps)))+L" FPS";
            if(s.duration>0){
                int secs=int((s.duration+500000)/1000000);
                auto pad=[](int v){return (v<10?L"0":L"")+to_wstring(v);};
                details+=L"  /  "+pad(secs/60)+L":"+pad(secs%60);
            }
            mono(details,{94,547,s.preset()?380:273,24},14,dim);
        }else text(L"推荐使用 H.264 MP4",{94,547,265,24},13,dim);
        if(!s.preset()&&fl::fileHere(builtin())){
            text(L"恢复内置动画",area[Builtin],13,!s.allowed(Builtin)?faint:hover(Builtin)?amber:dim,false,1);
        }
        auto en=s.allowed(Choose);ARGB fg=!en?faint:hover(Choose)?white:black;
        if(hover(Choose))box(area[Choose],pressed(Choose)?dim:black);
        else outline(area[Choose],en?0xff878881:stroke);
        int x=550,y=543;
        line(x,y-7,x+7,y-7,fg);line(x+7,y-7,x+10,y-4,fg);
        line(x+10,y-4,x+18,y-4,fg);line(x+18,y-4,x+18,y+7,fg);
        line(x+18,y+7,x,y+7,fg);line(x,y+7,x,y-7,fg);
        line(x,y-1,x+18,y-1,fg,1.f);
        text(L"更换视频",{579,521,74,44},14,fg,true);
    }
    void sliderControl(Id id,int pos,int max){
        int y=area[id].y+16;
        int thumb=706+MulDiv(pos,308,max);
        box({706,y-2,308,4},0xffdedfd8);
        if(thumb>706)box({706,y-2,thumb-706,4},black);
        if(hover(id)||s.down==id)box({thumb-10,y-13,20,26},0x28ff7a22);
        box({thumb-5,y-9,10,18},pressed(id)?black:accent);
    }
    void optionIcon(int style,int y){
        int x=711;
        Pen pen(Color(black),1.55f);
        if(style==0){
            Point speaker[]={{x-9,y-3},{x-5,y-3},{x,y-7},{x,y+7},{x-5,y+3},{x-9,y+3},{x-9,y-3}};
            g.DrawLines(&pen,speaker,7);
            if(s.cfg.volume>0){
                g.DrawArc(&pen,x-4,y-6,10,12,-45,90);g.DrawArc(&pen,x-7,y-10,17,20,-45,90);
            }else{line(x+4,y-3,x+10,y+3,black);line(x+4,y+3,x+10,y-3,black);}
        }else if(style==1){
            ring(x,y,8,black);SolidBrush ink{Color(black)};g.FillPie(&ink,x-8,y-8,16,16,90,180);
        }else{
            for(int i:{-1,1})for(int j:{-1,1}){
                line(x+9*i,y+7*j,x+3*i,y+7*j,black);
                line(x+9*i,y+7*j,x+9*i,y+1*j,black);
            }
        }
    }
    void options(){
        text(L"播放设置",{700,99,196,40},22,black,true);
        const auto c=hover(Reset)?amber:dim;
        Pen reset(Color(c),1.45f);
        g.DrawArc(&reset,963,114,13,13,211,292);
        line(963,112,963,118,c);line(963,118,969,118,c);
        text(L"重置",{980,100,39,40},13,c,false,2);
        box({700,146,320,2},black);
        optionIcon(0,177);
        text(L"音量",{733,161,156,32},15);
        mono(to_wstring(s.cfg.volume)+L" %",{902,161,118,32},17,black,true,2);
        sliderControl(Volume,s.cfg.volume,100);
        optionIcon(1,239);
        text(L"淡出时长",{733,223,156,32},15);
        wchar_t fade[48];swprintf(fade,48,s.cfg.fade%100?L"%.2f s":L"%.1f s",s.cfg.fade/1000.);
        mono(fade,{901,223,119,32},17,black,true,2);
        sliderControl(Fade,s.cfg.fade,1500);
        optionIcon(2,302);
        text(L"画面适配",{733,286,226,32},15);
        if(s.active)text(L"已锁定",{920,286,99,32},12,dim,false,2);
        outline({700,326,320,40},0xffc6c7bf);
        for(auto id:{Fill,Fit}){
            auto b=area[id];bool sel=s.cfg.fill==(id==Fill);
            if(sel)box(b,s.active?dim:black);
            else if(hover(id))box({b.x+1,b.y+1,b.w-2,b.h-2},muted);
            text(id==Fill?L"填满屏幕":L"完整显示",b,14,sel?white:s.active?faint:dim,sel,1);
        }
    }
    void login(){
        text(L"登录播放",{700,395,145,39},22,black,true);
        wstring state=s.always?L"每次登录":s.active?L"下次登录":L"未启用";
        dot(s.active?938:950,416,4,s.active?accent:0xffa2a39d);
        text(state,{954,397,66,38},14,s.active?black:dim,s.active,2);
        box({700,443,320,1},stroke);
        wstring first,second,label;
        if(s.active){
            first=s.always?L"登录 Windows 后将自动播放这段动画。":L"下次登录时将自动播放一次。";
            second=L"如需更换视频或画面适配，请先停用。";
            label=L"恢复默认登录";
        }else if(!s.ready){
            first=L"选择一段本地视频后，即可预览并启用。";
            label=L"启用登录播放";
        }else if(s.interrupted){
            first=L"上次登录中断，已恢复 Windows 默认桌面。";
            second=s.verified?L"请先在下次登录时播放一次。":L"完整预览后，可重新启用一次。";
            label=s.verified?L"启用一次":L"预览并启用一次";
        }else if(s.trial){
            first=L"上次登录时已完整播放。";
            second=L"现在可以开启每次登录播放。";
            label=s.verified?L"开启每次登录播放":L"预览并开启每次播放";
        }else{
            first=s.verified?L"完整预览已通过，可在下次登录时播放。":L"完整预览后，可在下次登录时播放一次。";
            second=L"成功播放后，可设为每次登录播放。";
            label=s.verified?L"启用一次":L"预览并启用一次";
        }
        text(first,{700,453,322,23},13.5f,dim);text(second,{700,476,322,23},13.5f,dim);
        auto b=area[Login];
        bool ok=s.allowed(Login);
        ARGB fg=ok?black:faint;
        if(s.active){
            if(hover(Login)){box(b,black);fg=white;}else outline(b,black);
        }else box(b,!ok?muted:pressed(Login)?0xffe16512:hover(Login)?0xffff8f3b:accent);
        text(label,{720,516,241,52},16,fg,true);
        if(s.active){
            Pen p(Color(fg),1.8f);g.DrawArc(&p,981,534,16,16,210,292);
            line(981,533,981,540,fg);line(981,540,988,540,fg);
        }else arrow(990,542,fg);
    }
    void footer(){
        box({0,Foot,W,H-Foot},0xfff1f1ec);box({0,Foot,W,1},stroke);
        const auto c=s.notice==Notice::Error?warning:dim;
        if(s.notice==Notice::Good){
            line(36,622,41,627,black,2);line(41,627,50,617,black,2);
        }else if(s.notice==Notice::Busy){
            ring(43,623,6,dim);dot(43,623,2,accent);
        }else if(s.notice==Notice::Error){
            ring(43,623,7,c);text(L"!",{36,613,14,20},12,c,true,1);
        }else{
            box({36,617,13,12},0xff747571);box({39,616,7,5},0xfff1f1ec);
            box({39,624,7,5},0xfff1f1ec);box({40,625,5,1},0xff747571);
        }
        const auto note=s.message.empty()?L"设置自动保存到本机":s.message;
        text(note,{60,Foot,715,H-Foot},13,c);
        mono(L"FL  /  1.0.1",{802,Foot,136,H-Foot},13,dim,true,2);
        for(int i=0;i<8;++i){
            int x=954+i*8;
            poly({{x,629},{x+5,617},{x+9,617},{x+4,629}},i==7?accent:0xffbcbdb5);
        }
    }
    void dialog(){
        box({0,Top,W,H-Top},0x65151514);
        const Box b{266,109,524,428};
        box({271,115,b.w,b.h},0x24000000);box(b,paper);outline(b,black);
        box({301,145,6,23},accent);
        text(L"使用帮助",{319,138,400,37},22,black,true);
        auto item=[&](int y,const wchar_t* num,const wchar_t* title,const wchar_t* a,const wchar_t* bb){
            mono(num,{301,y,42,24},16,amber,true);
            text(title,{338,y,409,24},15,black,true);
            text(a,{338,y+26,430,22},13,dim);
            text(bb,{338,y+47,430,22},13,dim);
        };
        item(194,L"01",L"选择与预览",L"拖入本地视频或按 Ctrl + O 选择，建议使用 H.264 MP4。",
             L"按 F5 全屏预览。单击或按 Esc 可跳过，启用前需完整预览。");
        item(279,L"02",L"在登录后播放",L"首次只启用一次，播放成功后可开启每次登录播放。",
             L"仅支持本机单屏。启用期间请勿移动或删除程序及视频。");
        item(364,L"03",L"恢复 Windows 默认桌面",L"请先恢复默认登录，再移动或删除应用。若登录后遇到黑屏，",
             L"按 Ctrl + Shift + Esc，运行 FirstLight.Recovery.exe。");
        for(auto i:{GotIt,Locate}){
            auto bg=i==GotIt?(hover(i)?accent:black):hover(i)?muted:paper;
            box(area[i],bg);if(i==Locate)outline(area[i],stroke);
            text(i==GotIt?L"知道了":L"打开恢复工具目录",area[i],14,bg==black?white:black,true,1);
        }
    }
    void paint(){
        g.Clear(paper);header();cover();file();options();login();footer();
        if(s.help)dialog();
        if(s.keyMode&&s.allowed(s.focus)){
            auto a=area[s.focus];outline({a.x-4,a.y-4,a.w+8,a.h+8},amber,2);
        }
    }
};
} // namespace ui
