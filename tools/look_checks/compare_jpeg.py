import os,sys,numpy as np; sys.path.insert(0,os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),'profile_fit')); import profile_fit as pf
from PIL import Image,ImageOps
n=int(sys.argv[1]); rows=[]
for i in range(n):
    I=[Image.open(f'out/{i}{k}').convert('RGB') for k in ('l_camera.png','b_render.png','l_render.png')]
    if I[0].size[0]*I[1].size[1]*1.0/(I[0].size[1]*I[1].size[0])>1.04 or I[0].size[0]*I[1].size[1]/(I[0].size[1]*I[1].size[0])<0.96: I[0]=ImageOps.fit(I[0],I[1].size)
    s=(400,int(400*I[1].size[1]/I[1].size[0])); I=[x.resize(s,Image.BOX) for x in I]; a=[np.asarray(x.resize((100,s[1]//4),Image.BOX),float)/255 for x in I]
    d=[pf.delta_e76(pf.srgb_decode(a[0].reshape(-1,3)),pf.srgb_decode(b.reshape(-1,3))) for b in a[1:]]
    print(i,'dE to camera JPEG: built-in %.2f  look %.2f'%(d[0].mean(),d[1].mean()))
    W=Image.new('RGB',(1200,s[1])); [W.paste(x,(400*j,0)) for j,x in enumerate(I)]; rows.append(W)
H=Image.new('RGB',(1200,sum(r.size[1] for r in rows))); y=0
for r in rows: H.paste(r,(0,y)); y+=r.size[1]
H.save(sys.argv[2])
