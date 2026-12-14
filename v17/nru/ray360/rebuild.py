"""Read NR15 without re-tracing. Export local OBJ proxies or mark source fallback."""
import argparse, json, math, struct, subprocess, tempfile
from pathlib import Path
import numpy as np

def load(path,tmp):
    subprocess.run(['zstd','-qdf',path,'-o',tmp],check=True)
    with tmp.open('rb') as f:
        magic,w,h,s=struct.unpack('<4sIII',f.read(16))
    if magic!=b'NR15' or w!=2*h or tmp.stat().st_size!=16+w*h*8: raise ValueError(path)
    return np.memmap(tmp,dtype='f4,3i1,u1',mode='r',offset=16,shape=(h,w))

def proxy(data,origin,columns):
    h,w=data.shape
    cols=min(w,columns)
    rows=cols//2
    y,x=np.mgrid[:rows,:cols]
    i,j=((y+.5)*h/rows).astype(int),((x+.5)*w/cols).astype(int)
    a=data[i,j]
    u,v=((j+.5)/w-.5)*math.tau,(.5-(i+.5)/h)*math.pi
    r=a['f0']
    valid=(a['f2']>=128)&np.isfinite(r)&(r>0)
    pts=np.stack((r*np.cos(v)*np.sin(u),r*np.sin(v),r*np.cos(v)*np.cos(u)),axis=-1)+origin
    labels=np.arange(cols*rows).reshape(rows,cols)
    b=np.roll(labels,-1,axis=1)
    # Right then down points inward. Reverse for exterior triangles.
    t=np.concatenate([np.stack(q,axis=-1).reshape(-1,3) for q in
        [(labels[:-1],labels[1:],b[:-1]),(b[:-1],labels[1:],b[1:])]])
    t=t[valid.ravel()[t].all(axis=1)]
    radius=r.ravel()[t]
    t=t[np.ptp(radius,axis=1)<.25*radius.max(axis=1)]
    used,idx=np.unique(t,return_inverse=True)
    return pts.reshape(-1,3)[used],idx.reshape(-1,3)+1

def main():
    p=argparse.ArgumentParser()
    p.add_argument('bank',type=Path)
    p.add_argument('out',type=Path)
    p.add_argument('--columns',type=int,default=32)
    a=p.parse_args()
    if not 8<=a.columns<=1024: raise ValueError('columns')
    a.out.mkdir(exist_ok=True,parents=True)
    manifest=json.loads((a.bank/'index.json').read_text(encoding='utf8'))
    with tempfile.TemporaryDirectory() as folder:
        for index,(name,m) in enumerate(manifest['patterns'].items()):
            path=(a.bank/m['file']).resolve()
            if path.parent!=a.bank.resolve(): raise ValueError(path)
            data=load(path,Path(folder)/'tmp.raw')
            m['covered']=int(np.count_nonzero(data['f2']))
            v,t=proxy(data,m['origin'],a.columns)
            del data
            if len(t)==0 or len(t)>=m['faces']:
                m['mode']='source'
                continue
            m.update(mode='candidate',triangles=len(t),obj=f'{index}.obj')
            with (a.out/m['obj']).open('w') as f:
                np.savetxt(f,v,fmt='v %.9g %.9g %.9g')
                np.savetxt(f,t,fmt='f %d %d %d')
    (a.out/'proxies.json').write_text(json.dumps(manifest),encoding='utf8')
    items=list(manifest['patterns'].values())
    print('empty',sum(not m['covered'] for m in items),'candidates',sum('obj' in m for m in items),
          'faces',sum(m['faces'] for m in items),'after',sum(m.get('triangles',m['faces']) for m in items))

if __name__=='__main__': main()
