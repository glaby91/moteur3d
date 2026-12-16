"""NPM Hybrid: compressed observations resident in RAM; bounded decoded window.
CPU reference. A page lease is valid until the next cache miss/eviction.
The returned NumPy arrays own immutable bytes, so existing CPU readers remain safe.
No disk reads after preload. GPU resource residency is a separate implementation.
"""
import io,json,zipfile,hashlib
from pathlib import Path
from collections import OrderedDict
from viewbank import Map,decode_view

class HybridLibrary:
    def __init__(self,root,limit=128<<20,compressed_limit=512<<20):
        self.limit=limit;self.cache=OrderedDict();self.maps={};self.archives={}
        self.bytes=0;self.loads=0;self.hits=0;self.evictions=0;self.decoded_bytes=0
        self.compressed_bytes=0;self.disk_reads=0
        for p in sorted(Path(root).glob('*.nrv')):
            size=p.stat().st_size
            if self.compressed_bytes+size>compressed_limit:raise MemoryError('compressed NPM budget')
            data=p.read_bytes();self.disk_reads+=1
            if self.compressed_bytes+len(data)>compressed_limit:raise MemoryError('compressed NPM budget')
            # Keep archive and directory resident; no reopen from disk.
            z=zipfile.ZipFile(io.BytesIO(data));meta=json.loads(z.read('manifest.json'))
            self.archives[p.stem]=z;self.maps[p.stem]=Map(self,p.stem,meta)
            self.compressed_bytes+=len(data)
    def __getitem__(self,key):return self.maps[key]
    def view(self,m,angle):
        key=(m.key,tuple(angle))
        if key in self.cache:
            self.cache.move_to_end(key);self.hits+=1;return self.cache[key]
        j,i=angle;name=f'{j}-{i}.bin'
        raw=self.archives[m.key].read(name)
        if hashlib.sha256(raw).hexdigest()!=m.hashes[name]:raise ValueError('checksum')
        p=decode_view(raw,*m.shape[2:]);cost=sum(a.nbytes for a in p)
        self.loads+=1;self.decoded_bytes+=cost
        if cost<=self.limit:
            while self.cache and self.bytes+cost>self.limit:
                _,v=self.cache.popitem(last=False);self.bytes-=sum(a.nbytes for a in v);self.evictions+=1
            self.cache[key]=p;self.bytes+=cost
        return p
    def close(self):
        for z in self.archives.values():z.close()
        self.archives.clear();self.maps.clear();self.cache.clear();self.bytes=0;self.compressed_bytes=0
