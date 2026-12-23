"""FIRSTLIGHT / Optical Systems
Motion typography, graphic transitions and the final 16:10 edit. All frames
are drawn locally from geometric primitives, the optical renders and type.
"""
from pathlib import Path
import cv2
import numpy as np
import math, cairo, sys, subprocess, time, os
from math import sin,cos,pi
from functools import lru_cache
from contextlib import contextmanager

ROOT=Path(__file__).resolve().parents[1]
T=ROOT/'build/opening'
T.mkdir(exist_ok=True,parents=True)
MEDIA=ROOT/'media'
FPS=30
OUT=MEDIA/'FirstLight-Optics.mp4'
W,H=(1280,800) if '--draft' in sys.argv else (2560,1600)
k=W/1600
black=(.048,.055,.056)
gray=(.30,.30,.29)
white=(1.,.999,.987)
orange=(1.,.465,.018)
cream=(.932,.925,.904)

tau=2*pi
def sat(x):return min(1,max(0,x))
def ramp(a,b,t):return sat((t-a)/(b-a))
def smooth(a,b,t):
    x=ramp(a,b,t)
    return x*x*(3-2*x)
def lift(a,b,t): return 1-(1-ramp(a,b,t))**4
def ease(a,b,t):
    x=ramp(a,b,t)
    return x*x*x*(10+x*(6*x-15))
def ink(col,al=1):
    ctx.set_source_rgba(*col,sat(al))
def rect(x,y,w,h,col=black,al=1):
    ctx.rectangle(x,y,w,h);ink(col,al);ctx.fill()
def stroke(pts,w=1,c=black,al=1,close=False):
    ctx.move_to(*pts[0])
    for p in pts[1:]:ctx.line_to(*p)
    if close:ctx.close_path()
    ctx.set_line_width(w);ink(c,al);ctx.stroke()
def arc(x,y,r,a,b,w,c=black,al=1):
    if r<=0 or b-a<.0001:return
    ctx.arc(x,y,r,a,b)
    ctx.set_line_width(w);ink(c,al);ctx.stroke()
def disc(x,y,r,c=black,al=1):
    if r<=0:return
    ctx.arc(x,y,r,0,tau);ink(c,al);ctx.fill()
def cross(x,y,r=5,col=black,al=1,w=1):
    stroke([(x-r,y),(x+r,y)],w,col,al)
    stroke([(x,y-r),(x,y+r)],w,col,al)
def star(x,y,r,c=orange,angle=0):
    ctx.save();ctx.translate(x,y);ctx.rotate(angle)
    ctx.move_to(0,-r)
    for i in range(4):
        ctx.curve_to(r*.112,-r*.206,r*.206,-r*.112,r,0)
        ctx.rotate(pi*.5)
    ctx.close_path();ink(c);ctx.fill()
    ctx.restore()
def polar(x,y,r,a):return x+r*cos(a),y+r*sin(a)
@contextmanager
def local(x=0,y=0,s=1,angle=0):
    ctx.save();ctx.translate(x,y);ctx.scale(max(s,.0001),max(s,.0001));ctx.rotate(angle)
    try: yield
    finally: ctx.restore()
@contextmanager
def clip(x,y,w,h):
    ctx.save();ctx.rectangle(x,y,max(w,0),max(h,0));ctx.clip()
    try: yield
    finally: ctx.restore()
@contextmanager
def opacity(q):
    if q>=.999:yield;return
    if q<=.001:
        with clip(0,0,0,0):yield
        return
    ctx.push_group()
    try:yield
    finally:ctx.pop_group_to_source();ctx.paint_with_alpha(q)
# Draw glyph outlines using the actual system font metrics, with tracking
# specified in design pixels. Bézier paths remain sharp through camera moves.
from fontTools.ttLib import TTFont
from fontTools.pens.cairoPen import CairoPen
fonts={'a':'arial.ttf','b':'arialbd.ttf','h':'ariblk.ttf','mono':'consola.ttf','mb':'consolab.ttf','cn':'msyh.ttc','g':'GOTHICB.TTF'}
@lru_cache(None)
def face(f):
    font=TTFont(Path(os.environ['WINDIR'])/'Fonts'/fonts[f],fontNumber=0)
    return font,font.getBestCmap(),font.getGlyphSet(),font['head'].unitsPerEm
@lru_cache(None)
def glyph(f,ch):
    tt,cmap,gs,upm=face(f)
    name=cmap[ord(ch)]
    rc=cairo.Context(cairo.RecordingSurface(cairo.CONTENT_COLOR_ALPHA,None))
    gs[name].draw(CairoPen(gs,rc))
    return rc.copy_path(),tt['hmtx'].metrics[name][0]/upm
def tw(t,size,f='b',sp=0):
    return sum(glyph(f,x)[1]*size for x in t)+max(len(t)-1,0)*sp
def label(x,y,t,size=18,f='b',sp=0,c=black,al=1,anchor='l',width=None):
    w=tw(t,size,f,sp)
    z=(width/w if width and w else 1.)
    x-=w*z*{'l':0,'m':.5,'r':1}[anchor]
    u=face(f)[3]
    ctx.save();ctx.translate(x,y);ctx.scale(z,1.)
    for ch in t:
        path,advance=glyph(f,ch)
        ctx.save();ctx.scale(size/u,-size/u);ctx.append_path(path);ctx.restore()
        ctx.translate(advance*size+sp,0)
    ink(c,al);ctx.fill();ctx.restore();return w*z
def symbol(x,y,scale=1,rot=0,shine=1):
    # Paired eclipse arcs and a refracted four-point star.
    with local(x,y,scale,rot):
        with local(0,0,1,-.52):
            with clip(-130,-120,260,112):arc(0,0,74,0,tau,36)
            with clip(-130,8,260,112):arc(0,0,74,0,tau,36)
            disc(0,0,31)
            with local(81,0,1,.52):
                disc(0,0,36,cream)
                star(0,0,35*shine,orange)

def paper():
    # Slowly moving, high-key Fresnel rings. Long gradients are dithered at export.
    y,x=np.mgrid[0:H+80,0:W+160].astype('float32')
    x=(x-W*.5-80)/H
    y=(y-H*.5-40)/H
    r=np.hypot(x,y*1.01)
    m=1.8*np.sin(x*4.6-y*5.8)+3.8*np.exp(-r*r*6.)-4.1*r*r
    for a,w,b in [(.32,.012,1.9),(.36,.018,2.7),(.388,.004,1.8),(.542,.045,4.2),(.63,.014,2.35),(.743,.057,2.)]:
        d=r-a
        m+=b*(np.exp(-((d-w*.28)/w)**2)-np.exp(-((d+w*.92)/w)**2))*(.64+.6*np.sin(2*np.arctan2(y,x)+a*14))
    rampx=np.exp(-((y+.26*x+.06)*5)**2)
    m+=rampx*.74
    return np.clip(np.round(np.stack([m+228.,m+233.,m+236.,m*0+255.],2)),0,255).astype('uint8')
ground=paper()
rng=np.random.default_rng(723)
grain=np.rint(rng.normal(0,.82,(H+132,W+170))).astype(np.int16)
cv2.setNumThreads(4)
def caption(t):
    for begin,end,text in [(.36,1.64,'系统已就绪'),(2.02,3.37,'访问已授权'),(6.94,9.38,'欢迎进入初光系统')]:
        if begin<=t<end:
            a=min(smooth(begin,begin+.12,t),smooth(end,end-.14,t))
            label(800,944+(1-a)*3,text,17,'cn',3.2,black,a*.92,'m')
def printmarks(t):
    sect=0 if t<1.7 else 1 if t<3.57 else 2 if t<6.55 else 3
    label(67,85,'FIRSTLIGHT',33,'h',-.98,width=207)
    rect(280,78,7.4,7.4,orange)
    label(69,105,'OPTICAL SYSTEMS',14.5,'b',0,width=205)
    # Static registration marks and a clock-like print index.
    cross(1522,76,7,black,.83,1.25)
    if 1.74<t<3.6 or 6.59<t<7.19:rect(1519,73,6,6,orange)
    label(69,941,f'0{sect+1}',16,'mb',.0)
    for j in range(4):
        rect(101+j*22,934,18,3,orange if j==sect else black,1 if j<=sect else .20)
    run=1. if t>8.82 else .78+.22*cos(t*8)
    label(1490,941,'LOCAL SESSION',13,'b',.95,black,1,'r')
    rect(1502,934,27*run,6)
    caption(t)
def opening(t):
    a=ease(.14,.73,t)
    b=ease(1.51,1.98,t)
    x=800-173*a*(1-b)
    y=477+23*b
    s=(1.-.18*a)-.36*b
    with opacity(1.-smooth(1.72,1.90,t)):
        symbol(x,y-8*s,s,-.34*(1.-smooth(0,.7,t))+b*2.1,1+.21*sin(5.9*t))
        text_alpha=1.-smooth(1.49,1.69,t)
        label(x,y+119*s,'F I R S T L I G H T',14.3*s,'h',0,black,text_alpha,'m',200*s)
    if t>.49 and b<1:
        with opacity(1.-smooth(1.47,1.63,t)):
            slide=lift(.49,.77,t)
            length=93*slide
            stroke([(760,500-length*.5),(760,500+length*.5)],1.25,black,.82)
            if slide>.15:
                label(810,485,'01   /   INITIALIZATION',13,'mono',.8,gray,slide)
            main='SYSTEM ONLINE'
            n=int(len(main)*ramp(.52,.98,t))
            lab=main[:n]
            rw=label(808,524,lab,30,'b',-.5)
            if t<1.06 or 1.2<t<1.48:rect(813+rw,501,3,24,orange)
            for i in range(12):
                rect(810+18.8*i,548,14.,2.5,orange if i==11 else black,.90 if t>.51+.050*i else .15)
def authorization(t):
    a=lift(1.60,2.32,t)
    b=ease(3.02,3.57,t)
    rot=t*.43-1.32*(1.-a)+b*2.86
    y=500
    radius=290+446*(1-a)-b*238
    with opacity(min(smooth(1.58,1.84,t),1-smooth(3.31,3.59,t))):
        arc(800,y,radius,rot+.3,rot+4.8,1.9)
        arc(800,y,radius,rot+4.99,rot+6.45,1.9)
        arc(800,y,radius-17,-rot,-rot+5.51,7,white)
        disc(*polar(800,y,radius,rot+4.8),6)
        disc(*polar(800,y,radius,rot+.30),4)
        for i in range(128):
            if i%32<3 or i%32>29:continue
            u=tau*i/128.-rot*.25
            p0=polar(800,y,radius-29,u)
            p1=polar(800,y,radius-(42 if i%4==0 else 34),u)
            stroke([p0,p1],1.6 if i%4==0 else 1,black,.57 if i%4==0 else .31)
        r2=radius*.685
        for i in (0,1):
            u=(t-2.65)*.6+pi*.5+pi*i+.6*(1-a)+b*2.2
            disc(*polar(800,y,r2,u),7.5,orange)
            arc(800,y,r2,u+.18,u+.94,1.25,black,.89)
            arc(800,y,r2,u+2.20,u+2.96,1.25,black,.89)
        for i in (0,1):
            x=800+(1-2*i)*(radius+28)
            stroke([(x,y),(x+(1-2*i)*49,y)],1.1,black,.72)
            cross(x+(1-2*i)*68,y,4)
    with opacity(smooth(1.87,2.06,t)*(1-smooth(3.05,3.235,t))):
        z=lift(1.81,2.27,t)
        star(800,y-69,21*z,orange,z*1.57)
        word='ACCESS GRANTED'
        with clip(800-222*z,463,444*z,77):
            label(800,y+13,word,32,'b',1.7+(1-z)*9,anchor='m')
        label(800,y+54,'02   /   LOCAL USER',13,'mono',1.8,gray,z,'m')
def core(t):
    if t<4.8:
        q=lift(3.58,3.97,t)
        w=1.-smooth(4.55,4.78,t)
        with opacity(w):
            with clip(616,415,371*q,180):
                rect(618,477,364,49)
                label(790,510,'CALIBRATING',24,'b',1.7,white,1,'m')
                rect(618,477,8,49,orange)
                for j in range(3):
                    rect(910+9*j,505,5,5,white,1. if t*8%3>=j else .25)
            for i in [-1,1]:
                x=800+i*(207+13*q)
                cross(x,502,6,black,1.,1.5)
                stroke([(x+i*21,502),(x+i*(21+141*q),502)],1.1)
    else:
        q=lift(4.80,5.17,t)
        with opacity(q*(1.-smooth(5.81,6.08,t))):
            x=1144+55*(1-q)
            y=329
            p=947+31*(t-4.8),435-58*(t-4.8)
            disc(*p,6,orange);arc(*p,12,0,tau,1.05)
            stroke([p,(x-18,y+39),(x+264,y+39)],1.15)
            with clip(x-7,y-65,285*q,132):
                label(x,y-4,'FIG.  01     /     LENS ASSEMBLY',13,'mono',.5)
                label(x-1,y+28,'OPTICAL CORE',29,'h',-.3)
                rect(x,y+52,31,5,orange)
                label(x+42,y+59,'FL–01',13,'mb',1.3)
        rot=(t-4.8)*.52
        u=smooth(5.93,6.12,t)*(1.-smooth(6.29,6.57,t))
        with opacity(u):
            rad=406-212*ease(6.0,6.55,t)
            for i in range(4):
                a=rot+i*pi*.5
                arc(800,500,rad,a,a+.68,1)
                disc(*polar(800,500,rad,a),3.3,orange)
def welcome(t):
    a=lift(6.43,7.02,t)
    b=lift(6.67,7.2,t)
    q=ease(6.55,7.08,t)
    with opacity(smooth(6.41,6.63,t)):
        y=500-102*q
        symbol(800,y,.81+.2*(1.-a),-1.42*(1.-a),1+.18*sin((t-6.6)*3)*math.exp(-max(0,t-6.6)))
    with opacity(smooth(6.78,7.05,t)):
        y=549+102*(1-q)+12*(1-b)
        with clip(563,y-69,485*b,87):
            label(800,y,'WELCOME TO',53,'b',-.84,anchor='m',width=379)
        y+=15
        z=lift(6.82,7.31,t)
        with clip(595,y,410*z,88):
            rect(595,y,410,79)
            label(800,y+60,'FIRSTLIGHT',57,'h',-.74,white,1,'m',377)
        if .01<z<1.:rect(595+410*z,y,6,79,orange)
        with opacity(lift(7.15,7.68,t)):
            label(800,678,'SESSION   ACTIVE',15,'mono',3.1,anchor='m')
            for i in (-1,1):rect(796+123*i,670,8,8,orange)
    # The final card rests on screen through the player's handoff.
def frame(i):
    global ctx
    t=i/FPS
    ox=round(80+k*34*sin(.66*t-.3));oy=round(40+k*18*cos(.84*t))
    paperbg=ground[oy:oy+H,ox:ox+W]
    if 105<=i<=198:
        mat=cv2.imread(str(T/f'shot{i}.png'))
        if mat is None:raise FileNotFoundError(f'Run opening_render.py --hero first (frame {i})')
        if W!=2560:mat=cv2.resize(mat,(W,H),interpolation=cv2.INTER_AREA)
        # Optical diffusion and rolloff, used most strongly on the macro cut.
        macro=t<4.8
        if macro:mat=cv2.GaussianBlur(mat,(0,0),k*.72)
        bloom=cv2.GaussianBlur(cv2.resize(mat,(W//8,H//8)),(0,0),2.55)
        intensity=.187 if macro else .093
        mat=cv2.addWeighted(mat,1-intensity,cv2.resize(bloom,(W,H)),intensity,0)
        q=smooth(3.5,3.6,t)*(1-smooth(6.32,6.59,t))
        mat=cv2.cvtColor(mat,cv2.COLOR_BGR2BGRA)
        data=cv2.addWeighted(mat,q*(.73 if macro else .98),paperbg,1-q*(.73 if macro else .98),0)
    else:data=paperbg.copy()
    img=cairo.ImageSurface.create_for_data(data,cairo.FORMAT_RGB24,W,H)
    ctx=cairo.Context(img);ctx.scale(k,k)
    if t<1.98:opening(t)
    if 1.58<t<3.6:authorization(t)
    if 3.58<=t<6.57:core(t)
    if 6.20<=t<6.68:
        prog=smooth(6.20,6.54,t)
        grad=cairo.RadialGradient(800,500,0,800,500,28+780*prog**2)
        bright=smooth(6.2,6.45,t)*(1-smooth(6.49,6.67,t))
        for at,r,g,b,a in [(0,1,1,.985,1.),(.23,1,.982,.85,.92),(.52,1,.78,.49,.4),(1.,1,.8,.6,0)]:
            grad.add_color_stop_rgba(at,r,g,b,a*bright)
        ctx.set_source(grad);ctx.paint()
    if t>6.41:welcome(t)
    if 3.57<t<4.8:
        # Pool of light beneath the graphic on the detailed close-up.
        for x,y in [(100,76),(1480,943),(65,944),(1517,74)]:
            g=cairo.RadialGradient(x,y,87,x,y,392)
            g.add_color_stop_rgba(0,*cream,.88);g.add_color_stop_rgba(1,*cream,0.)
            ctx.set_source(g);ctx.paint()
    printmarks(t)
    img.flush()
    a=b=0  # fixed film texture avoids wasting decoder bandwidth on noise
    g=cv2.cvtColor(grain[b:b+H,a:a+W].astype(np.float32),cv2.COLOR_GRAY2BGR)
    return cv2.add(cv2.cvtColor(data,cv2.COLOR_BGRA2BGR),g,dtype=cv2.CV_8U)
if __name__=='__main__':
    if '--encode' not in sys.argv:
        for i in [0,30,53,77,100,116,143,151,174,190,198,231]:
            img=frame(i)
            cv2.imwrite(str(T/f'type{i}.png'),img)
    else:
        import imageio_ffmpeg
        tmpmp4=T/'Optics-output.mp4'
        cmd=[imageio_ffmpeg.get_ffmpeg_exe(),'-loglevel','error','-y','-f','rawvideo','-pix_fmt','bgr24','-s',f'{W}x{H}','-r',str(FPS),'-i','-',
             '-i',str(T/'opening.wav'),'-map','0:v','-map','1:a','-c:v','libx264','-preset','fast','-threads','8','-crf','17',
             '-g','60','-maxrate','30M','-bufsize','30M','-pix_fmt','yuv420p','-vf','scale=out_color_matrix=bt709:out_range=tv','-colorspace','bt709','-color_primaries','bt709',
             '-color_trc','bt709','-c:a','aac','-b:a','256k','-ar','48000','-movflags','+faststart','-metadata','title=FIRSTLIGHT / Optical Systems',str(tmpmp4)]
        with subprocess.Popen(cmd,stdin=subprocess.PIPE) as enc:
            begin=time.time()
            for i in range(288):
                img=frame(i)
                enc.stdin.write(img)
                if i%30==0:print(i,round(time.time()-begin,1),flush=True)
            enc.stdin.close()
            if enc.wait():raise RuntimeError('Encoding failed')
        tmpmp4.replace(OUT)
        print(OUT,flush=True)
