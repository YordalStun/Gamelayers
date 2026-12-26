# Camera path shared by the renderer and the light-shaft pass. u: 0 = where the leaf falls, 1 = Settings view
import numpy as np
A=np.array([-4.35,-7.1,1.38]); B=np.array([.15,-6.1,1.45])
def basis(u):
    if np.ndim(u): import spots; return spots.basis(u)
    return basis0(u)
def basis0(u):
    p=A+(B-A)*u; p=p+np.array([0,-.25,.0])*np.sin(np.pi*u)
    yaw=np.radians(-3+6*u); pitch=np.radians(5.5)
    f=np.array([np.sin(yaw)*np.cos(pitch),np.cos(yaw)*np.cos(pitch),np.sin(pitch)]); r=np.array([np.cos(yaw),-np.sin(yaw),0]); return p,r,np.cross(r,f),f
LENS=26/36  # focal / sensor width
SUN=np.array([.30,1.0,.72]); SUN/=np.linalg.norm(SUN)
