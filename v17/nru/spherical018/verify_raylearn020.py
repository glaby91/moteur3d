"""Verify the actual EXR header and decoded floating point passes, not just file magic."""
import argparse,hashlib,json,math
from pathlib import Path
import OpenEXR
import numpy as np

def verify(root,count):
    m=json.loads((root/'manifest.json').read_text())
    assert len(m['views'])==count
    assert len({(v['elevation'],v['azimuth']) for v in m['views']})==count
    groups=('Combined','Depth','Normal','DiffCol','DiffDir','DiffInd','GlossCol','GlossDir','GlossInd','TransCol','TransDir','TransInd','Emit','Env','AO')
    observed=set();visible=0
    for v in m['views']:
        p=root/v['file']
        with p.open('rb') as f:assert hashlib.file_digest(f,'sha256').hexdigest()==v['sha256']
        assert p.stat().st_size==v['bytes']
        with OpenEXR.File(str(p),separate_channels=True) as f:
            channels={}
            for i,part in enumerate(f.parts):
                part_channels=f.channels(i)
                print('EXR_PART',p.name,i,sorted(part_channels),flush=True)
                for name,ch in part_channels.items():
                    if name in channels:raise ValueError('Duplicate EXR channel '+name)
                    channels[name]=ch
            names=set(channels)
            assert all(any(g in name.split('.') for name in names) for g in groups), (p,sorted(names))
            assert all(ch.pixels.dtype==np.float32 for ch in channels.values()),p
            assert all(ch.pixels.shape==(m['resolution'],m['resolution']) for ch in channels.values()),p
            # Infinite depth is legitimate only outside the visible surface.
            assert all(np.isfinite(ch.pixels).all() for name,ch in channels.items() if 'Depth' not in name.split('.')),p
            alpha=next(ch.pixels for name,ch in channels.items() if name.endswith('Combined.A'))
            assert np.min(alpha)>=-1e-5 and np.max(alpha)<=1.00001
            depth=next(ch.pixels for name,ch in channels.items() if 'Depth' in name.split('.'))
            mask=alpha>.5
            assert np.isfinite(depth[mask]).all(),p
            visible+=int(np.count_nonzero(alpha>.01))
            observed.update(names)
    assert visible>0,'empty acquisition'
    print(json.dumps(dict(verified_views=count,channels=sorted(observed),visible_pixels=visible,float32=True),indent=2))
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('root',type=Path);p.add_argument('count',type=int);a=p.parse_args();verify(a.root,a.count)
