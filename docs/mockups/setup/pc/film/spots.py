# Where every page sits in the forest, and the camera moves between them. pose = (x,y,z, yaw, pitch)
import numpy as np, cam
def _uv(u): p,r,U,f=cam.basis0(u); return np.r_[p,-3+6*u,5.5]
P=dict(lib=np.array([-4.35,-7.1,1.38,-3,5.5]),set=np.array([.15,-6.1,1.45,3,5.5]),
       game=np.array([-4.3,-2.7,1.35,8,4.]),match=np.array([1.75,-5.4,.42,14,9.]),crew=np.array([-9.6,-7.0,1.35,-5,-2.]))
FIRE=np.array([-10.83,-2.98])
def basis(q):
    y,t=np.radians(q[3]),np.radians(q[4]); f=np.array([np.sin(y)*np.cos(t),np.cos(y)*np.cos(t),np.sin(t)]); r=np.array([np.cos(y),-np.sin(y),0]); return np.array(q[:3],float),r,np.cross(r,f),f
VIA=dict(lib_game=np.array([-.12,0,-.10,-4,2.]),lib_crew=np.array([0,-.25,0,-7,0]),match_set=np.array([-.1,.0,.25,0,-5]))
def move(k,u):   # position along a camera move, u 0..1 (already eased)
    a,b=k.split('_'); return P[a]+(P[b]-P[a])*u+VIA[k]*np.sin(np.pi*u)
POSTS=[(-5.65,-6.0,.27),(-7.05,-5.75,.24),(-8.25,-6.0,.27)]   # trees that pass close by on the way to the campfire
def dusk(k,u): return {'lib_crew':u}.get(k,0.)
