# where each screen sits, and the water there. pose = (x,y,z,yaw,pitch)
import numpy as np
LENS=26/36
P=dict(lib=np.array([0,0,1.25,0,5.]),game=np.array([80,0,1.55,0,-1.]),match=np.array([160,0,1.25,2,7.]),crew=np.array([239.65,0,1.25,1,-3.]),set=np.array([320,0,.9,0,14.]))
def basis(q):
    y,t=np.radians(q[3]),np.radians(q[4]); f=np.array([np.sin(y)*np.cos(t),np.cos(y)*np.cos(t),np.sin(t)]); r=np.array([np.cos(y),-np.sin(y),0]); return np.array(q[:3],float),r,np.cross(r,f),f
# sun energy, ambient strength, ambient colour, vent light
LIGHT=dict(lib=(5.,1.,(.12,.38,.46),0),game=(9.5,1.7,(.16,.34,.44),0),match=(2.6,.75,(.06,.22,.34),0),crew=(.12,.30,(.05,.16,.34),1),set=(4.5,1.3,(.07,.32,.50),0))
