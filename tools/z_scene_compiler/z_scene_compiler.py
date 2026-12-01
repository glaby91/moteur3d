"""Z Scene Compiler 001: conservative profile packager, schema 1.
Existing LT beta is an explicit input, not a generic simplifier. Requires numpy.
"""
import argparse, collections, hashlib, json, os, pathlib, shutil, tempfile, zipfile
import numpy as np

KINDS=('geometry','instances','materials','pbr','lighting','cameras','environment')
PROFILES=('master','dx11','vulkan','lt')

def read(p):
    return json.loads(p.read_text(encoding='utf-8-sig'))
def write(p,x):
    p.write_text(json.dumps(x,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
def digest(p):
    h=hashlib.sha256()
    with p.open('rb') as f:
        for b in iter(lambda:f.read(1048576),b''):h.update(b)
    return h.hexdigest()
def refs(root,m,kind):
    for sec in m['sectors']:
        for ref in sec.get(kind,[]):
            p=(root/ref).resolve()
            if not p.is_relative_to(root.resolve()) or not p.is_file():raise ValueError('Invalid resource: '+ref)
            yield p

def inventory(root):
    m=read(root/'scene.json')
    if m['format']!='m3d-scene-v16':raise ValueError('Unsupported scene format')
    for kind in KINDS:list(refs(root,m,kind))
    def items(kind,key):
        return [x for p in refs(root,m,kind) for x in read(p)[key]]
    def unique(seq):
        d={}
        for x in seq:
            if not x['id'] or x['id'] in d:raise ValueError('Duplicate ID '+x['id'])
            d[x['id']]=x
        return d
    meshes=unique(items('geometry','meshes')); instances=unique(items('instances','instances')); materials=unique(items('materials','materials'))
    cache={}; counts=collections.Counter(); total=0; degenerate=0
    for i in instances.values():
        md=meshes[i['geometry']]; typ=md['type']; size=np.asarray(i.get('size',[1,1,1]),dtype=np.float32);pos=np.asarray(i.get('position',[0,0,0]),dtype=np.float32)
        if size.shape!=(3,) or pos.shape!=(3,) or not np.isfinite(size).all() or not np.isfinite(pos).all() or (size<=0).any() or i['material'] not in materials:raise ValueError('Invalid object '+i['id'])
        if typ=='box':n=12
        elif typ=='uv_sphere':n=168
        elif typ=='foliage_canopy':n=324
        elif typ=='triangle_mesh':
            k=md['id']
            if k not in cache:
                v=np.asarray(md['vertices'],np.float32);f=np.asarray(md['faces'],np.int64)
                if v.ndim!=2 or v.shape[1]!=3 or f.ndim!=2 or f.shape[1]!=3 or not len(v) or not len(f) or len(v)>200000 or len(f)>80000 or f.min()<0 or f.max()>=len(v) or not np.isfinite(v).all():raise ValueError('Invalid mesh '+k)
                if md.get('uv') and (np.asarray(md['uv']).shape!=(len(v),2) or not np.isfinite(md['uv']).all()):raise ValueError('Invalid UV '+k)
                cache[k]=(v,f)
            v,f=cache[k];v=v*size;a=np.float32(i.get('rotationY',0))*np.float32(np.pi)/np.float32(180);c,s=np.cos(a),np.sin(a)
            v=np.stack((pos[0]+v[:,0]*c+v[:,2]*s,pos[1]+v[:,1],pos[2]-v[:,0]*s+v[:,2]*c),axis=1);t=v[f]
            good=np.linalg.norm(np.cross(t[:,1]-t[:,0],t[:,2]-t[:,0]),axis=1)>=1e-8
            n=int(good.sum());degenerate+=len(f)-n
        else:raise ValueError('Unsupported primitive '+typ)
        counts[typ]+=n;total+=n
    # Upper bound for budget: count all mesh faces including degenerate input, as native float math may differ.
    return dict(revision=m['revision'],objects=len(instances),triangles=total,triangleUpperBound=total+degenerate,degenerate=degenerate,byType=dict(counts),meshDefinitions=len(meshes)),m,instances

def compile_set(master,lt,out,budgets):
    master=master.resolve();lt=lt.resolve();out=out.resolve()
    if out.exists() or out.is_relative_to(master) or out.is_relative_to(lt):raise ValueError('Output must be a new independent directory')
    a,ma,ia=inventory(master);b,mb,ib=inventory(lt)
    if a['revision']!='V17.634' or b['revision']!='V17.636':raise ValueError('001 expects V17.634 MASTER and V17.636 LT beta')
    if not set(ia)<=set(ib):raise ValueError('Lost source object IDs')
    for k,x in ia.items():
        y=ib[k]
        for field in ('material','parent','position','size'):
            if x.get(field)!=y.get(field):raise ValueError('Changed object field '+k+' '+field)
    for kind in ('materials','pbr','lighting','cameras','environment'):
        aa={p.relative_to(master).as_posix():digest(p) for p in refs(master,ma,kind)};bb={p.relative_to(lt).as_posix():digest(p) for p in refs(lt,mb,kind)}
        if aa!=bb:raise ValueError('Changed shared resource '+kind)
    for profile in PROFILES[1:]:
        n=(b if profile=='lt' else a)['triangleUpperBound']
        if n>budgets[profile]:raise ValueError(f'INFEASIBLE: {profile} requires {n}, budget {budgets[profile]} (no simplifier yet)')
    out.parent.mkdir(parents=True,exist_ok=True);tmp=pathlib.Path(tempfile.mkdtemp(prefix='.zscene-',dir=out.parent))
    try:
        entries={}
        for profile in PROFILES:
            src=lt if profile=='lt' else master;stats=b if profile=='lt' else a;dst=tmp/profile
            shutil.copytree(src,dst,ignore=shutil.ignore_patterns('precomputed','*.m3dgi'))
            meta=dict(schema=1,profile=profile,sourceRevision=a['revision'],sourceManifestSHA256=digest(master/'scene.json'),geometryRevision=stats['revision'],maxTriangles=budgets.get(profile),inventory=stats,stage='beta',optimizer='preexisting-remesh' if profile=='lt' else 'identity')
            write(dst/'Z_SCENE_PROFILE.json',meta)
            entries[profile]=dict(path=profile+'/scene.json',**meta)
        write(tmp/'Z_SCENE_SET.json',dict(schema=1,profiles=entries))
        os.replace(tmp,out)
    except BaseException:
        shutil.rmtree(tmp,ignore_errors=True);raise
    return entries

def main():
    p=argparse.ArgumentParser();p.add_argument('--master',type=pathlib.Path,required=True);p.add_argument('--lt-beta',type=pathlib.Path,required=True);p.add_argument('--out',type=pathlib.Path,required=True)
    for k in PROFILES[1:]:p.add_argument('--max-'+k,type=int,default=2000000)
    a=p.parse_args();budgets={k:getattr(a,'max_'+k) for k in PROFILES[1:]}
    if min(budgets.values())<1:raise ValueError('Budgets must be positive')
    print(json.dumps(compile_set(a.master,a.lt_beta,a.out,budgets),indent=2))
if __name__=='__main__':main()
