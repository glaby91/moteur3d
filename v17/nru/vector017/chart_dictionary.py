"""Exact binary chart dictionary with deduplicated and lazily loaded families."""
import hashlib,json,struct,zipfile
from functools import lru_cache

HEADER=struct.Struct('<12dII')
POINT=struct.Struct('<2d')

def encode_charts(charts):
    out=bytearray(struct.pack('<I',len(charts)))
    for o,u,v,outline,normal,merged in charts:
        out.extend(HEADER.pack(*o,*u,*v,*normal,merged,len(outline)))
        for x,y in outline:out.extend(POINT.pack(x,y))
    return bytes(out)

def decode_charts(raw):
    count,=struct.unpack_from('<I',raw);offset=4;out=[]
    for _ in range(count):
        fields=HEADER.unpack_from(raw,offset);offset+=HEADER.size
        o,u,v,n=fields[:3],fields[3:6],fields[6:9],fields[9:12]
        merged,num=fields[12:]
        outline=[]
        for _ in range(num):
            outline.append(POINT.unpack_from(raw,offset));offset+=POINT.size
        out.append((o,u,v,outline,n,merged))
    if offset!=len(raw):raise ValueError('invalid chart dictionary record length')
    return out

def save(path,signature,families,bounds):
    tmp=path.with_suffix('.tmp');index={};seen=set()
    with zipfile.ZipFile(tmp,'w',compression=zipfile.ZIP_DEFLATED,compresslevel=5,allowZip64=True) as archive:
        for key,charts in families.items():
            raw=encode_charts(charts);digest=hashlib.sha256(raw).hexdigest();index[key]=digest
            if digest not in seen:
                archive.writestr('charts/'+digest,raw);seen.add(digest)
        archive.writestr('index.json',json.dumps(dict(version=1,signature=signature,families=index,bounds=bounds),separators=(',',':')))
    tmp.replace(path)

class Dictionary:
    def __init__(self,path,signature):
        self.archive=zipfile.ZipFile(path,'r')
        try:
            index=json.loads(self.archive.read('index.json'))
            if index['version']!=1 or index['signature']!=signature:raise ValueError('stale or unsupported dictionary')
            self.index=index['families'];self.bounds=index['bounds']
        except Exception:
            self.archive.close();raise
        self.loaded=0
    def __len__(self):return len(self.index)
    @lru_cache(maxsize=256)
    def _read(self,digest):
        raw=self.archive.read('charts/'+digest)
        if hashlib.sha256(raw).hexdigest()!=digest:raise ValueError('chart digest mismatch')
        self.loaded+=1
        return decode_charts(raw)
    def __getitem__(self,key):return self._read(self.index[key])
    def close(self):
        self._read.cache_clear()
        self.archive.close()

if __name__=='__main__':
    from random import Random
    from tempfile import TemporaryDirectory
    from pathlib import Path
    rng=Random(170272)
    with TemporaryDirectory() as d:
        path=Path(d)/'dict.zip';families={}
        for i in range(1000):
            p=lambda n:tuple(rng.uniform(-1e4,1e4) for _ in range(n))
            families[str(i)]=[(p(3),p(3),p(3),[p(2) for _ in range(3+i%5)],p(3),i+1)]
        families['duplicate']=families['0']
        save(path,'test',families,{})
        store=Dictionary(path,'test')
        assert store.loaded==0 and len(store)==1001
        for key,value in families.items():assert store[key]==value
        assert store.index['0']==store.index['duplicate']
        store.close()
        try:Dictionary(path,'wrong')
        except ValueError:pass
        else:raise AssertionError('stale signature accepted')
    print('1000 exact binary dictionary round trips + deduplication + stale rejection')
