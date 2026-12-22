import sys,json,subprocess,os,numpy as np
ROOT=os.path.dirname(os.path.dirname(os.path.abspath(__file__))); sys.path.insert(0,os.path.join(ROOT,'profile_fit'))
import profile_fit as pf, colour_stage
from hsm import HueSatMap
exe,plat,dev=sys.argv[1:4]; S=os.getcwd(); n=128
rng=np.random.default_rng(0); neutral=np.array([.5,1,.6])
def model(L,x,e):
    pp=np.clip((x@np.array(L["matrix_cam_wb_to_srgb"]).T)@pf.S2P.T,0,1)
    if "hue_sat_map" in L:
        hd,sd,_=L["hue_sat_map"]["dims"]; d=np.array(L["hue_sat_map"]["data"]).reshape(hd,sd,3); h=HueSatMap(hd,sd)
        pp=h.apply(pp,np.concatenate([d[:,1:,0].ravel(),np.log(d[:,1:,1]).ravel(),np.log(d[:,1:,2]).ravel()]))
        pp=np.clip(pp,0,1)
    pp=np.minimum(pp*2**max(e,0),1)*2**min(e,0)
    d=np.interp(np.clip(pp@pf.P2S.T,0,1),L["tone_curve"]["x"],L["tone_curve"]["y"])
    if "colour_stage" in L:
        s=L["colour_stage"]; q=np.r_[(np.array(s["chroma_matrix_cb_cr"])-np.eye(2)).ravel(),np.log(s["saturation"]["gain"])]; d=colour_stage.apply(d,q)
    return np.clip(d,0,1)
bad=0
for f in sys.argv[4:]:
    L=json.load(open(f))
    x=rng.random((n*n,3))**2; x[:2000]=x[:2000,:1]; x[2000:2100]=1; x=x*np.where(rng.random((n*n,1))<.2,1.4,1); x=np.minimum(x,1/neutral)
    np.c_[x*neutral,np.ones(n*n)].astype('f4').tofile(S+'/syn_in.f32')
    for e in (0,1.0,-1.5):
        out=subprocess.run([exe,plat,dev,'syn',f,L["cameras"][-1],S+'/syn_in.f32',S+'/syn_out.f32',str(n),str(e)],capture_output=True,text=True,cwd=S)
        if out.returncode: print(f,out.returncode,out.stdout[-300:],out.stderr[-300:]); bad=1; break
        g=np.fromfile(S+'/syn_out.f32','f4').reshape(-1,4)[:,:3]; d=np.abs(g-model(L,x,e))*255
        w=np.argsort(-d.max(1))[:4] if '-v' in os.environ.get('SYNV','') else []
        for k in w: print('   x',x[k].round(3),'gpu',g[k].round(3),'py',model(L,x[k:k+1],e)[0].round(3))
        print(os.path.basename(f),L["variant"],'exp',e,'8-bit diff mean %.3f p99.9 %.2f max %.2f'%(d.mean(),np.percentile(d,99.9),d.max()),'white->',g[2000:2002].round(3).tolist()[0])
