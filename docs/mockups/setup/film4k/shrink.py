# makes the welcome's leaf layers smaller on disk (light packing, half floats); checks each one before it takes the old one's place
import OpenEXR,numpy as np,os,sys,glob,time; os.nice(19); a=b=0; W=0.
for f in sorted(glob.glob('lk/???.exr'))[:int(sys.argv[1]) if len(sys.argv)>1 else None]:
    if os.path.getsize(f)<30e6: continue
    E=OpenEXR.File(f,separate_channels=False); P=[]
    for p in E.parts: P.append((dict(p.header),{k:v.pixels for k,v in p.channels.items()}))
    N=[OpenEXR.Part({**{k:v for k,v in h.items() if k in('type','name','dataWindow','displayWindow')},'compression':OpenEXR.DWAA_COMPRESSION,'dwaCompressionLevel':25.,'type':OpenEXR.scanlineimage},{k:v.astype(np.float16) for k,v in c.items() if k.endswith('Combined') or 'Mist' in k}) for h,c in P]
    N=[n for n in N if n.channels]; OpenEXR.File(N).write(f+'.new'); R={}
    for p in OpenEXR.File(f+'.new',separate_channels=False).parts: R.update({k:v.pixels for k,v in p.channels.items()})
    O={k:v for _,c in P for k,v in c.items()}; e=max(float(np.abs(np.minimum(R[k].astype(np.float32),4)-np.minimum(O[k].astype(np.float32),4)).mean()) for k in R); W=max(W,e)
    if e>.004 or not any(k.endswith('Combined') for k in R): print('kept the old one',f,e); os.remove(f+'.new'); continue
    a+=os.path.getsize(f); b+=os.path.getsize(f+'.new'); os.replace(f+'.new',f)
    if len(sys.argv)>1: print(f,{k:v.shape for k,v in R.items()},'difference',e,'MB',a/1e6,b/1e6)
print('SHRUNK',round(a/1e9,1),'GB to',round(b/1e9,1),'GB, biggest average difference',W)
