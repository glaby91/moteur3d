"""Streaming RayLearn EXR -> legacy NPM ViewBank derivative. Immutable HDR source retained.
No source mesh, no fabricated angular samples. Full angular grid required.
Combined is baked studio radiance, not albedo. First-hit depth/coverage approximation.
"""
import argparse,hashlib,json,math,zipfile
from pathlib import Path
import numpy as np
import OpenEXR
from viewbank import encode_view,decode_view,ViewLibrary

def convert_pixels(rgb,alpha,z,radius,distance,flip=True):
    if not math.isfinite(radius) or radius<=0:raise ValueError('radius')
    if not np.isfinite(rgb).all() or not np.isfinite(alpha).all():raise ValueError('nonfinite color')
    alpha=np.clip(alpha,0,1)
    # EXR Combined is associated alpha. Runtime uses straight alpha and display RGB.
    linear=np.divide(rgb,alpha[...,None],out=np.zeros_like(rgb),where=alpha[...,None]>1e-8)
    linear=np.clip(linear,0,1)
    srgb=np.where(linear<=.0031308,12.92*linear,1.055*np.power(linear,1/2.4)-.055)
    a=np.rint(alpha*255).astype(np.uint8)
    d=(z-distance)/radius
    valid=np.isfinite(d)&(np.abs(d)<=1.0001)
    # Z pass is not antialiased; partial coverage without valid first-hit depth
    # cannot be safely placed. Report discarded edge samples explicitly.
    if np.any((a==255)&~valid):raise ValueError('opaque surface has invalid depth')
    dropped=int(np.count_nonzero((a>0)&~valid))
    a=np.where(valid,a,0).astype(np.uint8)
    depth=np.where(a>0,np.clip(d,-1,1),0).astype('<f4')
    rgba=np.concatenate((np.rint(srgb*255).astype(np.uint8),a[...,None]),axis=-1)
    rgba[a==0]=0
    return (rgba[:,::-1].copy(),depth[:,::-1].copy(),dropped) if flip else (rgba,depth,dropped)

def read_view(path,meta,v):
    with path.open('rb') as f:
        if hashlib.file_digest(f,'sha256').hexdigest()!=v['sha256']:raise ValueError('master checksum')
    with OpenEXR.File(str(path),separate_channels=True) as f:
        channels={}
        for i in range(len(f.parts)):
            for name,ch in f.channels(i).items():
                if name in channels:raise ValueError('duplicate channel')
                channels[name]=ch.pixels
        def get(suffix):
            matches=[a for name,a in channels.items() if name.endswith('.'+suffix)]
            if len(matches)!=1:raise ValueError('missing/ambiguous '+suffix)
            a=matches[0]
            if a.dtype!=np.float32 or a.shape!=(meta['resolution'],)*2:raise ValueError('invalid channel')
            return a
        rgb=np.stack([get('Combined.'+c) for c in 'RGB'],axis=-1)
        return convert_pixels(rgb,get('Combined.A'),get('Depth.Z'),meta['radius'],meta['camera_distance'],v['flip_x'])

def pack(root,target):
    root=Path(root);target=Path(target);meta=json.loads((root/'manifest.json').read_text())
    e,a,n=(meta[k] for k in ('elevations','azimuths','resolution'))
    if target.exists():raise FileExistsError(target)
    views={(v['elevation'],v['azimuth']):v for v in meta['views']}
    if len(views)!=len(meta['views']) or set(views)!={(j,i) for j in range(e) for i in range(a)}:raise ValueError('incomplete angular grid')
    target.parent.mkdir(parents=True,exist_ok=True)
    tmp=target.with_suffix('.partial');hashes={};dropped=0;visible=0
    try:
        with zipfile.ZipFile(tmp,'w',compression=zipfile.ZIP_DEFLATED,compresslevel=3,allowZip64=True) as z:
            for j,i in sorted(views):
                v=views[j,i];path=(root/v['file']).resolve()
                if not path.is_relative_to(root.resolve()):raise ValueError('unsafe path')
                rgba,depth,lost=read_view(path,meta,v);dropped+=lost;visible+=int(np.count_nonzero(rgba[...,3]))
                raw=encode_view(rgba,depth);name=f'{j}-{i}.bin';hashes[name]=hashlib.sha256(raw).hexdigest();z.writestr(name,raw)
                rr,dd=decode_view(raw,n,n)
                assert np.array_equal(rr,rgba) and np.array_equal(dd,depth)
            assert visible>0
            info=dict(version=2,shape=[e,a,n,n],hashes=hashes,source='RayLearn Combined display derivative',master_manifest_sha256=hashlib.sha256((root/'manifest.json').read_bytes()).hexdigest(),edge_samples_discarded=dropped,visible_samples=visible,asset=meta['asset'],radius=meta['radius'])
            z.writestr('manifest.json',json.dumps(info))
        tmp.replace(target)
    finally:
        if tmp.exists():tmp.unlink()
    print('PACK020',json.dumps({k:v for k,v in info.items() if k!='hashes'}),flush=True)
    return info

if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('master',type=Path);p.add_argument('target',type=Path);a=p.parse_args();pack(a.master,a.target)
