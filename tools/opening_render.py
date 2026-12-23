"""Render the optical cell directly on an offscreen GL 4.3 surface. No system display changes."""
from pathlib import Path
import moderngl as gl
import numpy as np
import cv2,math,sys,time
base=Path(__file__).resolve().parents[1]
tmp=base/'build/opening'
tmp.mkdir(parents=True,exist_ok=True)
class Renderer:
    def __init__(self,w,h):
        self.w,self.h=w,h
        ctx=self.ctx=gl.create_standalone_context(require=430)
        p=self.shader=ctx.program(vertex_shader="""#version 430
        void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(p*2.-1.,0.,1.);}""",
        fragment_shader=(base/'tools/opening_optics.glsl').read_text(encoding='utf-8'))
        self.mesh=ctx.vertex_array(p,[])
        self.fbo=ctx.simple_framebuffer((w,h),components=4,dtype='f2')
        self.fbo.use()
        ctx.enable(gl.BLEND)
        ctx.blend_func=gl.ONE,gl.ONE
        p['resolution'].value=(w,h)
    def render(self,t,n):
        self.fbo.clear()
        p=self.shader
        for k in range(n):
            j=(k+.5)/n-.5
            p['jitter'].value=(j,((k+.5)*.61803398)%1.-.5)
            p['lens'].value=(k+.5)/n
            p['time'].value=t
            dt=max(0.,(t//4.8)*4.8)
            p['shutter'].value=max(dt-t,min(4.8+dt-.0001-t,.013*j))
            self.mesh.render(vertices=3)
        frame=np.frombuffer(self.fbo.read(components=3,dtype='f4'),np.float32).reshape(self.h,self.w,3)
        return cv2.convertScaleAbs(frame,alpha=255./n)
if __name__=='__main__':
    hero='--hero' in sys.argv
    w=2560 if hero else 960
    r=Renderer(w,5*w//8)
    print(r.ctx.info['GL_RENDERER'],flush=True)
    t=time.time()
    for f in (range(105,199) if hero else [108,131,144,161,174,188,196]):
        fp=tmp/f'{"shot" if hero else "draft"}{f}.png'
        img=r.render(f/30, (36 if f<144 else 16) if hero else 4)
        cv2.imwrite(str(fp),img[:,:,::-1],[cv2.IMWRITE_PNG_COMPRESSION,1])
        print(f,round(time.time()-t,2),flush=True)
