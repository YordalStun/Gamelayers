import numpy as np,cv2; import fx; o=np.frombuffer(fx._u('flame.xz'),np.uint8).reshape(2,-1).T.copy().view(np.float16).reshape(300,240,192).astype(np.float32)
def deep(i): i=int(i)%300; return np.maximum(o[i],.80*o[(i*1+137)%300][:,::-1])      # two flames, one behind the other
def colour(T): x=np.clip(T,0,3); b=np.clip((x-.10)/.80,0,1.6); return np.stack([b**1.05*3.4,b**1.9*1.55,b**3.4*.42],-1)
if __name__=='__main__':
    a=lambda x:np.clip(x*(2.51*x+.03)/(x*(2.43*x+.59)+.14),0,1)**(1/2.2); r=[np.hstack([a(colour(deep(i+k*3)[::-1])) for k in range(6)]) for i in(20,120)]; cv2.imwrite('fl.jpg',(np.vstack(r)[...,::-1]*255).astype(np.uint8),[1,92])
