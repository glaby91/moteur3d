"""NRU view bank v2: lossless per-observation chunks; optional layers stay in original archive."""
import hashlib,io,json,math,zipfile
from pathlib import Path
from collections import OrderedDict
import numpy as np
from asset import read_asset
from runtime import unit

def encode_view(rgba,depth):
    # Byte shuffle improves deflate locality, preserves every float32 bit.
    d=np.ascontiguousarray(depth,dtype='<f4')
    return np.ascontiguousarray(rgba).tobytes()+d.view(np.uint8).reshape(-1,4).T.copy().tobytes()

def decode_view(raw,h,w):
    n=h*w
    if len(raw)!=8*n:raise ValueError('view length')
    rgba=np.frombuffer(raw[:4*n],np.uint8).reshape(h,w,4)
    d=np.frombuffer(raw[4*n:],np.uint8).reshape(4,n).T.copy().view('<f4').reshape(h,w)
    d.setflags(write=False)
    return rgba,d

def convert(source,target):
    m,_=read_asset(source);e,a,h,w=m.depth.shape
    target=Path(target);target.parent.mkdir(parents=True,exist_ok=True)
    tmp=target.with_suffix('.tmp');hashes={}
    with zipfile.ZipFile(tmp,'w',compression=zipfile.ZIP_DEFLATED,compresslevel=3) as z:
        for j in range(e):
            for i in range(a):
                name=f'{j}-{i}.bin';raw=encode_view(m.rgba[j,i],m.depth[j,i])
                hashes[name]=hashlib.sha256(raw).hexdigest();z.writestr(name,raw)
        z.writestr('manifest.json',json.dumps(dict(version=2,shape=[e,a,h,w],hashes=hashes)))
    tmp.replace(target)

class Channel:
    def __init__(self,owner,index):self.owner=owner;self.index=index
    @property
    def shape(self):return self.owner.shape+((4,) if self.index==0 else ())
    def __getitem__(self,angle):return self.owner.library.view(self.owner,angle)[self.index]

class Map:
    def __init__(self,lib,key,meta):
        self.library=lib;self.key=key;self.shape=tuple(meta['shape']);self.hashes=meta['hashes']
        if meta['version']!=2 or len(self.shape)!=4 or min(self.shape)<=0:raise ValueError('manifest')
        self.rgba=Channel(self,0);self.depth=Channel(self,1)
    def select(self,direction):
        x,y,z=unit(direction);e,a=self.shape[:2]
        yaw=math.atan2(x,z)%math.tau;pitch=math.asin(max(-1.,min(1.,y)))
        return min(e-1,max(0,round((pitch/math.pi+.5)*(e-1)))),round(yaw/math.tau*a)%a

class ViewLibrary:
    def __init__(self,root,limit=256<<20):
        self.root=Path(root);self.limit=limit;self.cache=OrderedDict();self.maps={};self.bytes=0;self.loads=0;self.hits=0;self.decoded_bytes=0
    def __getitem__(self,key):
        if key not in self.maps:
            if len(key)!=64 or any(c not in '0123456789abcdef' for c in key):raise ValueError('asset key')
            with zipfile.ZipFile(self.root/(key+'.nrv')) as z:meta=json.loads(z.read('manifest.json'))
            self.maps[key]=Map(self,key,meta)
        return self.maps[key]
    def view(self,m,angle):
        key=(m.key,tuple(angle))
        if key in self.cache:
            self.cache.move_to_end(key);self.hits+=1;return self.cache[key]
        j,i=angle;name=f'{j}-{i}.bin'
        with zipfile.ZipFile(self.root/(m.key+'.nrv')) as z:raw=z.read(name)
        if hashlib.sha256(raw).hexdigest()!=m.hashes[name]:raise ValueError('checksum')
        p=decode_view(raw,*m.shape[2:]);cost=sum(a.nbytes for a in p)
        self.loads+=1;self.decoded_bytes+=cost
        if cost<=self.limit:
            while self.cache and self.bytes+cost>self.limit:
                _,v=self.cache.popitem(last=False);self.bytes-=sum(a.nbytes for a in v)
            self.cache[key]=p;self.bytes+=cost
        return p
