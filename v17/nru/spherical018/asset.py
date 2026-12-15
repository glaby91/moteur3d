"""Immutable NRU018 asset archive: one logical angular map, independent channels."""
import hashlib,json,zipfile,io
from pathlib import Path
from collections import OrderedDict
import numpy as np
from runtime import AngularMap

def write_asset(path,rgba,depth,optional=None):
    rgba=np.asarray(rgba,dtype=np.uint8);depth=np.asarray(depth,dtype='<f4')
    AngularMap(rgba,depth)
    layers={'albedo':rgba[...,:3],'coverage':rgba[...,3],'depth':depth}
    for key,value in (optional or {}).items():
        if key in layers or not key.isidentifier():raise ValueError('invalid optional layer')
        a=np.asarray(value)
        if a.dtype.kind not in 'fui' or a.shape[:4]!=depth.shape or not np.isfinite(a).all():raise ValueError('invalid layer')
        layers[key]=a
    path=Path(path);path.parent.mkdir(parents=True,exist_ok=True)
    tmp=path.with_suffix('.tmp');meta={}
    with zipfile.ZipFile(tmp,'w',compression=zipfile.ZIP_DEFLATED,compresslevel=3) as z:
        for key,a in layers.items():
            f=io.BytesIO();np.save(f,a,allow_pickle=False);raw=f.getvalue()
            meta[key]=dict(shape=list(a.shape),dtype=a.dtype.str,sha256=hashlib.sha256(raw).hexdigest())
            z.writestr(key+'.npy',raw)
        z.writestr('manifest.json',json.dumps(dict(version=1,layout='elevation-azimuth-orthographic',layers=meta),sort_keys=True))
    tmp.replace(path)

def read_asset(path,optional=()):
    with zipfile.ZipFile(path) as z:
        m=json.loads(z.read('manifest.json'))
        if m['version']!=1 or m['layout']!='elevation-azimuth-orthographic':raise ValueError('format')
        def read(k):
            raw=z.read(k+'.npy');d=m['layers'][k]
            if hashlib.sha256(raw).hexdigest()!=d['sha256']:raise ValueError('checksum')
            a=np.load(io.BytesIO(raw),allow_pickle=False)
            if list(a.shape)!=d['shape'] or a.dtype.str!=d['dtype']:raise ValueError('descriptor')
            return a
        rgb,alpha,depth=read('albedo'),read('coverage'),read('depth')
        rgba=np.concatenate((rgb,alpha[...,None]),axis=-1)
        return AngularMap(rgba,depth),{k:read(k) for k in optional}

class Library:
    """Load asset payload only after surviving object visibility filtering."""
    def __init__(self,root,limit=256<<20):
        self.root=Path(root);self.limit=limit;self.cache=OrderedDict();self.bytes=0;self.loads=0
    def __getitem__(self,key):
        if key in self.cache:
            self.cache.move_to_end(key);return self.cache[key]
        if len(key)!=64 or any(c not in '0123456789abcdef' for c in key):raise ValueError('asset key')
        m,_=read_asset(self.root/(key+'.nru'));self.loads+=1
        cost=m.rgba.nbytes+m.depth.nbytes
        if cost<=self.limit:
            while self.cache and self.bytes+cost>self.limit:
                _,v=self.cache.popitem(last=False);self.bytes-=v.rgba.nbytes+v.depth.nbytes
            self.cache[key]=m;self.bytes+=cost
        return m
