"""Generate one radial bank per shared local geometry, retaining instance metadata."""
import argparse, hashlib, json, math, os, subprocess, tempfile
from pathlib import Path

def triangles(m):
    if m['type']=='box':
        x,y,z=[s*.5 for s in m['size']]
        v=[(a,b,c) for a in (-x,x) for b in (-y,y) for c in (-z,z)]
        for a,b,c,d in [(0,1,3,2),(4,5,7,6),(0,1,5,4),(2,3,7,6),(0,2,6,4),(1,3,7,5)]:
            yield v[a],v[b],v[c]
            yield v[a],v[d],v[c]
    elif m['type']=='uv_sphere':
        n,h=m['segments'],m['rings']
        def point(i,j):
            a,b=i*math.tau/n,math.pi*(j/h-.5)
            return (.5*math.sin(a)*math.cos(b),.5*math.sin(b),.5*math.cos(a)*math.cos(b))
        for i in range(n):
            for j in range(h):
                a,b,c,d=point(i,j),point(i+1,j),point(i+1,j+1),point(i,j+1)
                if j: yield a,b,c
                if j<h-1: yield a,c,d
    elif m['type']=='triangle_mesh':
        for a,b,c in m['faces']:
            yield tuple(m['vertices'][i] for i in (a,b,c))
    else:
        raise ValueError(m['type'])

def scene(path):
    def read(rel):
        p=(path.parent/rel).resolve()
        if path.parent.resolve() not in p.parents: raise ValueError(rel)
        return json.loads(p.read_text(encoding='utf-8-sig'))
    doc=read(path.name)
    def rows(k,n):
        for p in dict.fromkeys(p for s in doc['sectors'] for p in s.get(k,[])):
            yield from read(p)[n]
    return {m['id']:m for m in rows('geometry','meshes')},list(rows('instances','instances'))

def main():
    p=argparse.ArgumentParser()
    p.add_argument('scene',type=Path)
    p.add_argument('out',type=Path)
    p.add_argument('--exe',type=Path,default=Path('bake'))
    p.add_argument('--width',type=int,default=16384)
    p.add_argument('--grid',type=int,default=8)
    p.add_argument('--only')
    p.add_argument('--outer-orb',action='store_true')
    a=p.parse_args()
    meshes,objects=scene(a.scene)
    ids=sorted({o['geometry'] for o in objects})
    if a.only: ids=[a.only]
    if a.outer_orb:
        parts=[m for m in ids if m.startswith('v650_zorb_facet_') and m.endswith('_out')]
        if len(parts)!=310: raise ValueError('expected Z-ORB V17.650')
        ids=['Z-ORB-out']
    a.out.mkdir(parents=True,exist_ok=True)
    records={}
    with tempfile.TemporaryDirectory(dir=a.out) as tmp:
        tri=Path(tmp)/'mesh.tri'
        raw=Path(tmp)/'bank.nr15'
        for index,key in enumerate(ids):
            faces=[t for name in (parts if a.outer_orb else [key]) for t in triangles(meshes[name])]
            axes=list(zip(*(v for t in faces for v in t)))
            origin=[(max(v)+min(v))/2 for v in axes]
            # Move the eye off flat faces, including oblique planar panels.
            extent=max(max(v)-min(v) for v in axes)
            if a.outer_orb: origin=[0,4.8,0]
            else:
                origin=[x+extent*s for x,s in zip(origin,(.02317,.03179,.04159))]
            with tri.open('w') as f:
                for t in faces:
                    print(*(x-origin[i] for v in t for i,x in enumerate(v)),file=f)
            cache=hashlib.sha256(b'NR15.1'+str((a.width,a.grid)).encode()+tri.read_bytes()).hexdigest()
            target=a.out/(cache+'.nr15.zst')
            if not target.exists():
                subprocess.run([a.exe.resolve(),tri,raw,str(a.width),str(a.grid)],check=True,stdout=subprocess.DEVNULL)
                subprocess.run(['zstd','-q','-f','-3',raw,'-o',str(raw)+'.zst'],check=True)
                os.replace(str(raw)+'.zst',target)
            records[key]=dict(file=target.name,origin=origin,faces=len(faces))
            if index%100==0: print(index+1,len(ids),key,flush=True)
        if a.outer_orb: records[key]['members']=parts
    manifest=dict(width=a.width,samples=a.grid**2,patterns=records,
                  instances=[o for o in objects if o['geometry'] in (parts if a.outer_orb else records)])
    (a.out/'index.json').write_text(json.dumps(manifest,ensure_ascii=False),encoding='utf-8')
    print(len(records),'geometries',len(manifest['instances']),'instances')

if __name__=='__main__': main()
