# living-coral skin patterns that repeat: winding ridges (brain coral) and packed cups (star coral), grown the way they form in nature
import numpy as np,cv2
def grow(n,lam,g2,seed,steps=260):
    r=np.random.default_rng(seed); u=r.normal(size=(n,n))*.1; k=np.fft.fftfreq(n)*n; K=np.hypot(*np.meshgrid(k,k)); k0=n/lam; L=.35-((K/k0)**2-1)**2; dt=.35
    for _ in range(steps): U=np.fft.fft2(u); u=np.fft.ifft2((U+dt*np.fft.fft2(g2*u*u-u**3))/(1-dt*L)).real
    u-=u.min(); return (u/u.max()).astype(np.float32)
for nm,l,g,s in(('laby',34,0.,1),('cups',26,.9,2)): cv2.imwrite(f'assets/tex/{nm}.png',(grow(1024,l,g,s)*65535).astype(np.uint16))
a=[cv2.imread(f'assets/tex/{n}.png',-1) for n in('laby','cups')]; cv2.imwrite('t/pat.png',(np.hstack(a)[:512]/256).astype(np.uint8))
