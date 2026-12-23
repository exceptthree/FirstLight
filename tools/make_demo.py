"""Original FirstLight sunrise and four-note chime. Requires Pillow, numpy and ffmpeg."""
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont
import numpy as np, wave, subprocess, sys, math
root=Path(__file__).resolve().parents[1]
b=root/'build'
b.mkdir(exist_ok=True)
out=root/'media'
out.mkdir(exist_ok=True)
w,h=1600,1000
fps,n=30,156
rng=np.random.default_rng(129)
yy,xx=np.mgrid[:h//2,:w//2].astype('float32')
x=xx/(w/2)-.5
y=yy/(h/2)
def c(r,g,b): return np.array([r,g,b],dtype='float32')
def smooth(t):
    t=np.clip(t,0.,1.)
    return t*t*(3.-2.*t)
def light(a,v):
    return a[...,None]*v
d=y-(.616+.8*x*x+.55*x**4)
space=c(3,6,19)+light(np.exp(-abs(d)*5),c(5,39,64))+light(np.maximum(0,1-x*x*4)*(1-y),c(4,10,18))
land=c(3,6,18)+light(np.exp(-abs(d)*13),c(6,14,26))
stars=[(rng.random(),rng.uniform(-.06,.77),rng.random()*.94+.06,rng.uniform(0,6)) for _ in range(770)]
def artwork(t):
    q=smooth(t/4.5)
    sx=-.18+.22*q
    dist=np.sqrt(((x-sx)*1.6)**2+(d+.007+q*.015)**2)
    rays=(1+.058*np.sin(np.arctan2(-d-.014,x-sx)*47+.37*t))*np.exp(-dist*8)
    glow=c(145,222,246)*(1-q)+c(249,180,122)*q
    sky=space+light(rays,glow*.58)+light(np.exp(-dist*33),glow*1.5)+light(np.exp(-dist*120),c(255,245,218))
    sky+=light(np.exp(-np.abs(d)*22)*(.3+.7*np.exp(-(x-sx)**2*7)),c(21,115,159))
    sky+=light(np.exp(-abs(d)*71),c(45,116,115))
    sky+=light(np.exp(-abs(d+.012)*53)*np.exp(-abs(x-sx)*14),glow*.6)
    edge=light(np.exp(-abs(d)*230),c(130,236,255)*.72)
    planet=land+light(np.exp(-dist*13),c(38,67,89))
    image=np.where(d[...,None]<0,sky,planet)+edge
    image+=light(np.exp(-abs(d+.012)*470-abs(x-sx)*9),c(230,200,147)*.65)
    image+=light(np.exp(-dist*91),c(245,223,185)*1.42)
    im=Image.fromarray(image.clip(0,255).astype('uint8')).resize((w,h),Image.Resampling.BICUBIC)
    dr=ImageDraw.Draw(im,'RGBA')
    for a,f,l,z in stars:
        a=(a+t*l*.002)%1; f=f-t*l*.002
        if f>.593+.8*(a-.5)**2: continue
        X,Y=a*w,f*h
        k=int(170*l**2*(.79+.21*math.cos(z+2*t)))
        dr.ellipse((X,Y,X+l*1.7,Y+l*1.7),fill=(195,235,255,k))
        if l>.985:
            dr.line((X-3,Y+1,X+4,Y+1),fill=(157,235,255,k//3))
            dr.line((X+1,Y-3,X+1,Y+4),fill=(157,235,255,k//3))
    # An open orbit around a rising point, with tracking that settles as the light travels.
    X=w/2;Y=.301*h
    fill=(209,251,255,238)
    R=35+4*q
    dr.arc((X-R,Y-R,X+R,Y+R), 201+16*q,339+16*q,fill,width=4)
    dr.line((X-47,Y+4,X+47,Y+4),fill,width=3)
    dr.line((X-28,Y+16,X+28,Y+16),fill,width=2)
    dr.line((X-11,Y+27,X+11,Y+27),fill,width=2)
    dr.ellipse((X-4,Y-13-4*q,X+4,Y-5-4*q),fill=(255,240,197,255))
    font=ImageFont.truetype('C:/Windows/Fonts/segoeuil.ttf',62)
    word='FIRSTLIGHT'
    step=23+8*q
    widths=[font.getlength(k) for k in word]
    x0=X-(sum(widths)+step*(len(word)-1))/2
    for i,k in enumerate(word):
        dr.text((x0,.4*h-q*5),k,font=font,fill=(247,252,255,229),anchor='lm')
        x0+=widths[i]+step
    return im
# The application icon is generated separately by tools/make_icon.cpp.
artwork(3.5).save(out/'FirstLight.jpg',quality=96,subsampling=0)
artwork(0).save(b/'poster.png')
rate=48000
ts=np.arange(round(rate*n/fps))/rate
s=np.zeros_like(ts)
for a,f,amp in [(0.12,146.832,.13),(.18,293.665,.14),(.66,440,.10),(1.31,554.365,.075),(2.14,659.255,.092),(2.2,220,.085),(2.93,880,.042)]:
    u=np.maximum(ts-a,0)
    s+=amp*((1-np.exp(-u*20))*np.exp(-u*.96))*(np.sin(2*math.pi*u*f)+.25*np.sin(2*math.pi*u*2.003*f))
s*=smooth((n/fps-ts)/.69)
with wave.open(str(b/'chime.wav'),'wb') as audio:
    audio.setparams((1,2,rate,0,'NONE','NONE'));audio.writeframes((s*32000).astype('<i2').tobytes())
ffmpeg=sys.argv[1] if len(sys.argv)>1 else 'ffmpeg'
p=subprocess.Popen([ffmpeg,'-v','error','-y','-f','rawvideo','-pixel_format','rgb24','-video_size',f'{w}x{h}','-framerate',str(fps),'-i','-','-i',str(b/'chime.wav'),'-c:v','libx264','-crf','15','-preset','fast','-pix_fmt','yuv420p','-threads','4','-c:a','aac','-b:a','160k','-movflags','+faststart',str(out/'FirstLight.mp4')],stdin=subprocess.PIPE)
for i in range(n):p.stdin.write(artwork(i/fps).tobytes())
p.stdin.close()
sys.exit(p.wait())
