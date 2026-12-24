# A standing shot for any moment: takes the light off the picture that came back (sunbeams, firelight, flames), and puts on the light of the moment wanted.
import numpy as np,cv2,os,sys
FD=30
def make(C,A0):
    hc,cam,fx,tl,P=C.hc,C.cam,C.fx,C.tl,C.P; W,H=C.W,C.H; F0=C.F0; RANGE={1:(339,555),2:(645,771),3:(861,969),4:(1059,1215),5:(1305,1416),6:(1500,1629),7:(1863,2202),8:(2283,2450)}      # standing still from, up to
    class Stand:
        def __init__(s,k):
            s.ED=.7; s.FAR=24.; s.k=k; s.lo,s.hi=RANGE[k]; q=tl.Q[tl.IDX[k]]; s.u=float(q[5]); s.b=C.bas(q); s.p=s.b[0]; import OpenEXR; o={}
            for p in OpenEXR.File(F0+f'z/{k}.exr',separate_channels=False).parts: o.update({a:v.pixels for a,v in p.channels.items()})
            z=np.clip(o['Mist.Z'].astype(np.float32),1e-4,1)**2*80; s.z=z if z.shape[1]==W else cv2.resize(z,(W,H),interpolation=cv2.INTER_NEAREST); s.zs=C.near(z) if z.shape[1]==W else z.astype(np.float32); s.fire=9<s.u<39
            if os.path.exists(F0+f'z/{k}f.exr'):      # the hut's own distance is sharp, but doesn't know the forest behind the window
                q={a:v.pixels for p in OpenEXR.File(F0+f'z/{k}f.exr',separate_channels=False).parts for a,v in p.channels.items()}; q=np.clip(q['Mist.Z'].astype(np.float32),1e-4,1)**2*80; s.zs=np.where(s.zs>30,q,s.zs).astype(np.float32)
            s.ray=float(hc.glare(s.u)); s.ex=float(hc.expo(s.u)); s.A=None; s._c={}
            if s.u>5.5:      # the same as comp4.shade, in two parts: what changes with the time and what doesn't
                V=hc.rays(s.b,1280,768); zz=np.minimum(s.zs,80.); X=hc.hutspace(s.p+V*zz[...,None]); inn=((np.abs(X[...,0])<2.62)&(X[...,1]>.08)&(X[...,1]<6.75)&(X[...,2]<2.6)&(X[...,2]>-.2)).astype(np.float32)
                if inn.max()>0:
                    d=zz-hc.chord(s.p,V,zz); T=np.exp(-d*P['k'])[...,None]; cs=np.clip(V@cam.SUN,0,1)[...,None]; sun=float(hc.hazy(s.u)); A=(np.array(P['amb'])*(1+.6*cs**2)+np.array(P['glow'])*(.10*cs**5+.30*cs**22)*sun)*(1-T); far=float(np.clip((-hc.hutspace(s.p)[1]-.4)/3.,0,1))*float(C.S((s.u-5.5)/3.)); s.A=C.big(A); s.w=hc.warm(s.p,V,zz,0.); s.far=1.9*far*cv2.GaussianBlur(inn,(0,0),.8)
        def near_(s,ph):      # distance with the moving leaves in front, as they hang at this moment
            if s.k<=6 and not hasattr(s,'zl'): s.zl=sorted(int(x[:4]) for x in os.listdir(F0+f'z/l{s.k}') if x.endswith('.exr') and '.t.' not in x and '.u.' not in x) if os.path.isdir(F0+f'z/l{s.k}') else []
            if s.k>6 or not s.zl: return s.zs
            q=min(s.zl,key=lambda v:min((ph-v)%120,(v-ph)%120)); f=F0+f'z/l{s.k}/{q:04d}.exr'
            if s.k>6 or not os.path.exists(f): return s.zs
            if q not in s._c:
                import OpenEXR; o={}
                for p in OpenEXR.File(f,separate_channels=False).parts: o.update({a:v.pixels for a,v in p.channels.items()})
                a=np.clip(o['RGBA'][...,3].astype(np.float32),0,1); z=np.clip(o['Mist.Z'].astype(np.float32),1e-4,1)**2*80; s._c[q]=np.where(a>.4,np.minimum(z,s.zs),s.zs).astype(np.float32)
            return s._c[q]
        def light(s,t,zs=None):      # what lies on top at moment t: added light, and how much brighter the fire makes things
            g=C.rays_(None,s.b,s.zs if zs is None else zs,t); add=np.array(P['glow'],np.float32)*(C.big(g)*P['ray']*s.ray)[...,None]; F=hc.flames(s.b,s.z,t,W,H) if s.fire else None
            if F is not None: add=add+F.astype(np.float32)
            return add.astype(np.float32),(C.big((hc.flick(t)*s.w+s.far).astype(np.float32))[...,None] if s.A is not None else None)
        def off(s,x,t,zs=None):      # the picture without its light
            a,k=s.light(t,zs); y=x/s.ex-a
            return y if k is None else np.where(y>s.A,(y+s.A*k)/(1+k),y)
        def on(s,c,t,zs=None):
            a,k=s.light(t,zs); y=c if k is None else c+np.maximum(c-s.A,0)*k
            return np.maximum((y+a)*s.ex,0).astype(np.float32)
        def leaf(s,ph):      # the moving leaves of one moment on their own, drawn here for the few moments the film didn't reach
            import OpenEXR; o={}
            for p in OpenEXR.File(F0+f'l{s.k}/{ph:04d}.exr',separate_channels=False).parts: o.update({a:v.pixels for a,v in p.channels.items()})
            c=np.minimum(o['RGBA'].astype(np.float32),14.); a=np.clip(c[...,3],0,1); z=np.clip(o['Mist.Z'].astype(np.float32),1e-4,1)**2*80
            # only what hangs close by: tiny leaves far off hardly move, and a few samples make specks of them. Their place is in the clean picture behind
            k=cv2.dilate(((a>.3)&(z<s.FAR)).astype(np.uint8),np.ones((5,5),np.uint8)); k=cv2.GaussianBlur(k.astype(np.float32),(0,0),1.); a=a*k; col=c[...,:3]*k[...,None]
            g=cv2.GaussianBlur(a,(0,0),s.ED); w=((g>.03)&(g<.97)).astype(np.float32); w=cv2.GaussianBlur(w,(0,0),1.); a=a*(1-w)+g*w; w=w[...,None]; col=col*(1-w)+cv2.GaussianBlur(col,(0,0),s.ED)*w      # rough outlines, smooth again
            return col,a[...,None].astype(np.float32),np.where(k>.5,z,80.).astype(np.float32)
        def bare(s):      # the stop without its moving leaves: from several real pictures, each where no leaf is in the way
            if 'bare' not in s._c:
                R=[n for n in range(s.lo,s.hi) if os.path.exists(F0+f'l{s.k}/{n%120:04d}.exr')]; best=None
                for n in R:
                    c=s.off(C.ground(n),n/30,s.near_(n%120)); a=cv2.dilate(s.leaf(n%120)[1],np.ones((5,5),np.uint8)); w=np.where(a<.004,1.,1e-5*(1-a)**4+1e-9).astype(np.float32)[...,None]; best=(c*w,w) if best is None else (best[0]+c*w,best[1]+w)
                s._c['bare']=best[0]/best[1]
            return s._c['bare']
        def base(s,ph):      # the moment without its light, with my own leaves
            l,a,z=s.leaf(ph); return s.bare()*(1-a)+l,a[...,0],np.minimum(s.zs,C.near(np.where(a[...,0]>.5,z,1e6).astype(np.float32)))
        def side(s,n):      # what is different at a moment the film does have: gone by the middle of the gap
            if n not in s._c: c,a,_=s.base(n%120); s._c[n]=(s.off(C.ground(n),n/30,s.near_(n%120))-c,cv2.GaussianBlur(cv2.dilate(a,np.ones((9,9),np.uint8)),(0,0),3.)[...,None])
            return s._c[n]
        def made(s,n,t=None):      # a moment the film has no picture of
            ph=n%120; c,a,zs=s.base(ph); A=s.hi-1; B=s.lo; p0=A%120; gap=(B-A)%120; k=(ph-p0)%120
            if 0<k<gap and os.path.exists(F0+f'l{s.k}/{p0:04d}.exr'):
                e=lambda x:x*x*(3-2*x); x=e(k/gap); (da,ma),(db,mb)=s.side(A),s.side(B); fa,fb=e(max(0.,1-k/5.)),e(max(0.,1-(gap-k)/5.)); c=c+da*((1-x)*(1-ma)+fa*ma)+db*(x*(1-mb)+fb*mb)      # behind the leaves slowly, on the leaves quickly: they move on
            return s.on(np.maximum(c,0),n/30 if t is None else t,zs)
        def at(s,n,src=None):      # picture n of the standing shot, also when the film had walked on by then (or wasn't there yet)
            if src is None and s.lo<=n<s.hi:
                x=C.ground(n); fd=0 if s.k==7 else min(FD,s.hi-s.lo-120); w=(n-s.hi+fd+1)/(fd+1) if fd>0 else 0
                if w<=0: return x
                w=w*w*(3-2*w); return x*(1-w)+s.at(n,n-120)*w      # over to the picture four seconds back, slowly: what small difference is left never jumps
            if s.k==8:      # nothing moves in the hut but the light: one clean picture without it, from six real ones
                if 'still' not in s._c: s._c['still']=sum(s.off(C.ground(v),v/30) for v in range(s.lo+8,s.hi,28))/len(range(s.lo+8,s.hi,28))
                return s.on(s._c['still'],n/30)
            if src is None:
                src=n
                if s.k==7: src=n+300 if n<s.lo else n-300      # the fire repeats every ten seconds
                while src>=s.hi: src-=120
                while src<s.lo: src+=120
                if src>=s.hi: return s.made(n)
            zs=s.near_(src%120); return s.on(s.off(C.ground(src),src/30,zs),n/30,zs)
    return Stand
if __name__=='__main__':      # how close is a picture made from another moment to the real one?      stand4.py <stop> <from> <to>
    a=sys.argv[1:]; A0=os.path.dirname(os.path.abspath(__file__))+'/'; sys.path.insert(0,A0); sys.argv=['x']; import final; C=final.C; St=make(C,A0); s=St(int(a[0])); n,m=int(a[1]),int(a[2]); r=C.grade(C.ground(m)); o=C.grade(C.ground(n)); y=C.grade(s.at(m,n)); d=lambda p,q:(lambda e:(round(float(e.mean()),2),round(float(np.percentile(e,99)),1),round(float(np.percentile(e,99.9)),1)))(np.abs(p-q).max(-1)*255)
    print('stop',a[0],'before',d(o,r),'after',d(y,r)); e=np.clip(.5+(y-r)*8,0,1); cv2.imwrite(A0+f'st{a[0]}.jpg',np.vstack([cv2.resize(v,(1280,768),interpolation=cv2.INTER_AREA) for v in(y,e)])*255)
