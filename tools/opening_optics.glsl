#version 430
// A layered precision optical cell. Units are normalized to the clear aperture.
uniform float time;
uniform vec2 resolution;
uniform vec2 jitter;
uniform float lens;
uniform float shutter;
out vec4 frag;
#define PI 3.14159265358979
#define TAU 6.28318530717959
float sat(float x){return clamp(x,0.,1.);}
float ramp(float a,float b,float x){return smoothstep(0.,1.,(x-a)/(b-a));}
mat2 rot(float a){return mat2(cos(a),sin(a),-sin(a),cos(a));}
float sq(float v){return v*v;}
float peak(float x){return exp(-x*x);}
float md(vec2 v){return min(max(v.x,v.y),0.)+length(max(v,vec2(0)));}
float bd(vec3 v){return min(max(v.x,max(v.y,v.z)),0.)+length(max(v,vec3(0)));}
float ring(vec2 p,vec2 c,vec2 b,float w){return md(abs(p-c)-b+w)-w;}
float spread,scan,spin,explode;
void item(inout vec2 h,float d,float id){if(d<h.x)h=vec2(d,id);}
vec2 scene(vec3 p){
    float r=length(p.xy);
    vec2 s=vec2(r,p.z), h=vec2(50.);
    float a=atan(p.y,p.x);
    float wave=.5+.5*sin(a*3.-spin*3.6);
    // Radial blades, each bevel catches the light separately.
    if (r>.796) {
        float phase=TAU/108.;
        float f=mod(a-spin*.33,phase)-.5*phase;
        float shift=explode*.113*wave;
        vec3 u=vec3(r*cos(f)-1.037-shift,r*sin(f),p.z+.22+spread*.45-explode*.110*sin(a*5.+spin));
        item(h,bd(abs(u)-vec3(.216,.019,.196)+.005)-.005,1.);
    } else h.x=.82-r;
    float base=-.163-.20*spread;
    item(h,ring(s,vec2(.845,base),vec2(.079,.079),.015),2.);
    item(h,ring(s,vec2(.900,base+.092),vec2(.012,.012),.004),4.);
    item(h,ring(s,vec2(.784,base+.051),vec2(.012,.043),.004),3.);
    float dial=.016+.045*spread;
    item(h,ring(s,vec2(.812,dial),vec2(.145,.060),.009),5.);
    item(h,ring(s,vec2(.815,dial-.042),vec2(.148,.009),.0024),3.);
    item(h,ring(s,vec2(.941,dial+.059),vec2(.004,.005),.002),2.);
    item(h,ring(s,vec2(.663,dial),vec2(.014,.050),.004),2.);
    item(h,ring(s,vec2(.807,dial+.059),vec2(.118,.003),.0016),6.);
    float hub=-.086+.015*spread;
    item(h,ring(s,vec2(.496,hub),vec2(.136,.117),.015),7.);
    item(h,ring(s,vec2(.56,hub+.109),vec2(.057,.018),.006),2.);
    item(h,ring(s,vec2(.44,hub+.103),vec2(.044,.022),.004),4.);
    item(h,ring(s,vec2(.37,hub+.081),vec2(.031,.053),.006),3.);
    // Crown and raised amber retainer.
    float crown=.137+.37*spread;
    item(h,ring(s,vec2(.548,crown),vec2(.061,.045),.009),8.);
    item(h,ring(s,vec2(.54,crown+.045),vec2(.045,.007),.003),4.);
    item(h,ring(s,vec2(.605,crown+.019),vec2(.008,.010),.002),2.);
    item(h,ring(s,vec2(.716,.113+.622*spread),vec2(.049,.013),.004),9.);
    item(h,ring(s,vec2(.667,.113+.622*spread),vec2(.004,.012),.003),4.);
    // Lens is the spherical cap cut from polished dark glass.
    float cz=.017+.114*spread;
    item(h,max(length(vec3(p.xy,p.z-cz+.514))-.616,abs(p.z-cz-.010)-.099),10.);
    item(h,ring(s,vec2(.334,cz-.014),vec2(.022,.044),.004),2.);
    return h;
}
vec3 normal(vec3 p){
    vec2 h=vec2(.00063,-.00063);
    return normalize(h.xyy*scene(p+h.xyy).x+h.yyx*scene(p+h.yyx).x+
                     h.yxy*scene(p+h.yxy).x+h.xxx*scene(p+h.xxx).x);
}
vec3 env(vec3 r){
    float az=atan(r.y,r.x);
    float v=sin(az*3.-.65)*.5+.5;
    float edge=smoothstep(.01,.06,r.z+.22*r.x);
    vec3 c=mix(vec3(.31,.30,.28),vec3(.86,.85,.81),edge)*(.52+.48*v);
    c+=vec3(.73,.74,.75)*peak((r.z-.47*r.y-.29)*7.);
    c+=vec3(.81,.80,.8)*peak((r.x-.44*r.y+.13)*10.)*(r.y>0. ?1.:.25);
    c+=vec3(.98,.89,.75)*peak((r.x-.75*r.z+.33)*18.);
    return c;
}
float ao(vec3 p,vec3 n){
    float occ=0.;
    for(int i=0;i<5;i++){
        float scale=.012*pow(2.32,float(i));
        float v=scene(p+n*scale).x;
        occ+=sat(1.-v/scale)*(.19+.02*i);
    }
    return clamp(1.-occ*.76,.27,1.);
}
float shadow(vec3 p,vec3 L){
    float sh=1., d=.015;
    for(int i=0;i<12;i++){
        float h=scene(p+L*d).x;
        sh=min(sh,h*4./d);
        d+=clamp(h,.008,.14);
        if(sh<.025||d>.67)break;
    }
    return sat(sh);
}
float lines(float phi,float count,float w){
    float x=abs(fract(phi*count+.5)-.5);
    return 1.-smoothstep(w,w+.04,x);
}
vec3 paint(vec3 p,vec3 n,vec3 rd, float id){
    vec3 l=normalize(vec3(-.34,.64,.87));
    vec3 ref=reflect(rd,n);
    float oc=ao(p,n), sh=shadow(p+n*.0018,l);
    float ndl=max(dot(n,l),0.);
    float fres=pow(1.-sat(dot(-rd,n)),3.);
    float spec=pow(sat(dot(ref,l)),23.);
    float r=length(p.xy);
    float a=atan(p.y,p.x);
    float u=(a+spin*.48)/TAU;
    vec3 ivory=vec3(.999,.976,.94);
    vec3 dark=vec3(.071,.078,.079);
    vec3 amber=vec3(1.03,.45,.035);
    vec3 chrome=env(ref);
    vec3 albedo=ivory;
    float metal=.09;
    if(id==1.){
        metal=.13;
        albedo=mix(ivory,vec3(.97,.905,.81),sat(-n.z+.15));
        float ix=floor(fract((a-spin*.33)/TAU)*108.);
        if(mod(ix,27.)==5.){albedo=amber;metal=.21;}
    }
    if(id==2.){albedo=vec3(.45,.44,.41);metal=.81;}
    if(id==3.){albedo=dark;metal=.18;}
    if(id==4.){albedo=amber;metal=.31;chrome*=vec3(1.,.60,.15);}
    if(id==5.){albedo=vec3(.94,.93,.90);metal=.22;}
    if(id==6.){
        float dots=lines(u,12.,.010)*step(abs(r-.738),.016);
        float marks=lines(u,180.,.065)*step(.866,r)+lines(u,36.,.035)*step(.821,r);
        float rail=1.-smoothstep(.0006,.0024,abs(r-.796));
        float wt=sat(dots+marks+rail);
        albedo=mix(ivory,dark,wt*.96);
        metal=.11;
        if(abs(fract(u*3.)-.5)<.025){albedo=amber;metal=.24;}
    }
    if(id==7.){metal=.41;albedo=vec3(.17,.17,.16);}
    if(id==8.){metal=.46;albedo=dark;}
    if(id==9.){
        float win=fract((a-spin*.96)*3./TAU);
        albedo=(win>.75&&win<.86)?amber:vec3(.97,.963,.945);metal=.40;
        if(win<.45 && win>.04 && abs(r-.71)<.027){
            albedo=mix(albedo,dark,.84*lines((a-spin*.96)/TAU,198.,.12));
        }
    }
    vec3 c=albedo*(.71+.19*n.z+.132*ndl+.044*n.y)*mix(.79,1.,sh);
    c=mix(c,chrome,metal+fres*.13)+spec*sh*.31;
    c*=.22+.78*oc;
    c+=vec3(.168,.088,.019)*peak((r-.56)*11.)*(.5+.5*cos(a+spin))*(1.-sat(n.z));
    if(id==10.){
        float rim=peak((r-.265)*38.);
        float spark=peak((r-.193)*126.)*.43;
        c=dark*(.79+.37*cos(r*30.))+.145*chrome*chrome +spec*.21;
        c+=vec3(.86,.36,.074)*(rim*.48+spark)*(.6+.4*sin(3.*a+spin*1.5));
        c+=vec3(.50,.64,.67)*peak((ref.x+.49*ref.y+.74)*11.)*.42;
        c+=vec3(.19,.31,.38)*peak((ref.y-.39*ref.x-.42)*20.)*.6;
        c+=vec3(.19,.18,.15)*fres;
        c+=vec3(1.,.5,.14)*scan*peak(r*14.);
    }
    return c;
}
void main(){
    float t=time+shutter;
    vec2 uv=(gl_FragCoord.xy-resolution*.5+jitter)/resolution.y;
    uv.y=-uv.y;
    float a=ramp(3.43,5.05,t), b=ramp(4.8,6.37,t);
    float close=ramp(5.32,6.36,t);
    explode=1.-ramp(4.69,6.12,t);
    spread=1.-close;
    spin=(t-3.6)*.48+a*.32+close*.32;
    scan=ramp(5.98,6.46,t);
    bool macro=t<4.8;
    float tilt=macro?1.02-.36*a:1.05*(1.-b);
    float roll=macro?-.68+.26*a:-.88*(1.-b)-.28;
    float scale=macro?.63+1.21*a:3.77+.22*b+2.62*ramp(6.01,6.56,t);
    vec2 off=macro?vec2(-.84+.81*a,-.63+.70*a):vec2(.27,.067)*(1.-b);
    float dist=macro?6.8:8.;
    vec3 ro=vec3(0.,0.,dist);
    vec3 rd=normalize(vec3(uv*scale+off,-dist));
    float focus=macro?dist+.09-.67*a:dist-.18;
    vec2 ran=fract(sin(vec2(dot(uv,vec2(127.1,311.7)),dot(uv,vec2(41.1,92.11)))+lens*14.97)*4561.574);
    vec2 aperture=vec2(cos(ran.y*TAU),sin(ran.y*TAU))*sqrt(ran.x)*(macro?.061:.028*(1.-close));
    ro.xy+=aperture;
    rd=normalize(rd*focus-vec3(aperture,0));
    ro.xy=rot(-roll)*ro.xy;rd.xy=rot(-roll)*rd.xy;
    ro.yz=rot(tilt)*ro.yz;rd.yz=rot(tilt)*rd.yz;
    float z0=-dot(ro,rd);
    float disc=z0*z0-dot(ro,ro)+3.35;
    float floorY=.276+.111*spread;
    float shade=peak((uv.y+floorY)*8.)*peak(uv.x*2.84)*.139*(1.-ramp(5.72,6.52,t));
    vec3 back=vec3(.923,.910,.89)+vec3(.051,.054,.055)*peak(uv.x*1.58+.42)*peak(uv.y*1.4-.26)-shade*vec3(.88,1.,1.12);
    vec3 c=back;
    if(disc>0.){
        float end=z0+sqrt(disc);
        float d=z0-sqrt(disc);
        for(int i=0;i<126;i++){
            vec3 p=ro+rd*d;
            vec2 h=scene(p);
            if(h.x<.00028){
                vec3 n=normal(p);
                c=paint(p,n,rd,h.y);
                c=mix(c,back, .25*ramp(.16,1.4,d-z0)*spread);
                break;
            }
            d+=h.x*.96;
            if(d>end)break;
        }
    }
    // Soft shoulder for the high-key enamel materials.
    vec3 high=max(c-.88,vec3(0.));
    c=min(c,vec3(.88))+.12*(1.-exp(-high/.14));
    frag=vec4(c,1.);
}
