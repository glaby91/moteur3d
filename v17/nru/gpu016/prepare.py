"""Pack NR15 samples and an independent triangle reference for offline A/B viewing."""
import argparse, json, sys, tempfile
from pathlib import Path
import numpy as np
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'ray360'))
from scene import scene,triangles
from rebuild import load

def prepare(bank,source,target,cols):
    index=json.loads((bank/'index.json').read_text(encoding='utf8'))
    name,entry=next(iter(index['patterns'].items()))
    if len(index['patterns'])!=1: raise ValueError('select a single geometry bank')
    meshes,_=scene(source)
    raw=np.array([t for key in entry.get('members',[name]) for t in triangles(meshes[key])])
    ref=raw-np.array(entry['origin'])
    n=np.cross(ref[:,1]-ref[:,0],ref[:,2]-ref[:,0])
    n/=np.linalg.norm(n,axis=1)[:,None]
    n[(n*ref[:,0]).sum(1)<0]*=-1
    vertices=np.concatenate((ref,np.repeat(n[:,None],3,1)),axis=2).astype('f4')
    path=(bank/entry['file']).resolve()
    if path.parent!=bank.resolve(): raise ValueError(path)
    with tempfile.TemporaryDirectory() as tmp:
        data=load(path,Path(tmp)/'bank.raw')
        w=data.shape[1]
        if w%cols or cols<32 or cols%2: raise ValueError('invalid grid')
        step=w//cols
        samples=data[step//2::step,step//2::step].copy().view('<u4').reshape(cols//2,cols,2)
        del data
    np.savez_compressed(target,samples=samples,reference=vertices,width=w,
                        grid=cols,name=name,spp=index['samples'])

if __name__=='__main__':
    p=argparse.ArgumentParser()
    for arg in ('bank','scene','target'): p.add_argument(arg,type=Path)
    p.add_argument('--cols',type=int,default=1024)
    a=p.parse_args()
    prepare(a.bank,a.scene,a.target,a.cols)
