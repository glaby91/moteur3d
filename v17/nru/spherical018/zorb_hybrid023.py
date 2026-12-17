"""NRU023: full legacy scene with strictly matched optical replacement.
Only exact placement identity and measured angle; all other views retain legacy data.
No geometry in rendering. Diagnostic studio illumination, not scene-context reflections.
"""
import argparse,json,math,time
from pathlib import Path
import numpy as np
from asset import Library
from runtime import Instance,Session
from pack_raylearn020 import read_view

class Channel:
    def __init__(self,owner,name):
        self.owner=owner;self.name=name;self.shape=getattr(owner.old,name).shape
    def __getitem__(self,key):
        if key in self.owner.views:
            self.owner.hits+=1
            return self.owner.views[key][0 if self.name=='rgba' else 1]
        return getattr(self.owner.old,self.name)[key]
class Overlay:
    def __init__(self,old,views):
        self.old=old;self.views=views;self.hits=0
        self.rgba=Channel(self,'rgba');self.depth=Channel(self,'depth')
    def select(self,d):return self.old.select(d)
class Maps:
    def __init__(self,lib,overlays):self.lib=lib;self.overlays=overlays
    def __getitem__(self,k):return self.overlays[k] if k in self.overlays else self.lib[k]

def main():
    p=argparse.ArgumentParser()
    p.add_argument('library',type=Path);p.add_argument('catalogue',type=Path)
    p.add_argument('masters',type=Path);p.add_argument('out',type=Path)
    a=p.parse_args();a.out.mkdir(parents=True,exist_ok=True)
    m=json.loads((a.library/'scene.json').read_text())
    placements=json.loads((a.catalogue/'placements.json').read_text())
    lib=Library(a.library/'assets');objs=[Instance(**x) for x in m['instances']]
    modified=list(objs);overlays={};matches=[]
    for root in sorted(a.masters.iterdir()):
        if not (root/'manifest.json').exists():continue
        master=json.loads((root/'manifest.json').read_text())
        for pos in placements:
            if pos['asset']!=master['asset'] or not pos['parent'].startswith('v650_zorb_'):continue
            hits=[i for i,o in enumerate(objs) if np.allclose(o.center,pos['center'],rtol=0,atol=1e-6) and abs(o.radius-master['radius'])<1e-6 and abs(o.yaw-pos['yaw'])<1e-6]
            if len(hits)!=1:continue
            idx=hits[0];o=objs[idx]
            if o.box_half is not None:continue
            key='optical-'+str(idx)
            if key not in overlays:
                old=lib[o.asset];overlays[key]=Overlay(old,{})
                modified[idx]=Instance(key,o.center,o.radius,o.yaw,o.box_half)
            overlay=overlays[key];e,az=overlay.old.rgba.shape[:2]
            for v in master['views']:
                jf=v['elevation']*(e-1)/(master['elevations']-1);af=v['azimuth']*az/master['azimuths']
                if abs(jf-round(jf))>1e-8 or abs(af-round(af))>1e-8:continue
                k=(round(jf),round(af)%az)
                rgba,d,lost=read_view(root/v['file'],master,v)
                overlay.views[k]=(rgba,d)
            matches.append(dict(parent=pos['parent'],index=idx,asset=master['asset'],angles=len(overlay.views)))
    assert overlays and any(o.views for o in overlays.values()),'no safe exact match'
    # Close exterior camera aimed at actual ZORB group. Do not frame all dispersed assets.
    points=np.array([p['center'] for p in placements if p['parent'].startswith('v650_zorb_facet_')])
    center=(points.min(axis=0)+points.max(axis=0))/2
    eye=center+np.array([0.,-2.,22.])
    kw=dict(eye=eye,target=center,hfov=65)
    size=(1920,1080)
    t=time.perf_counter();before,s0=Session(lib).render(size,objs,**kw);t0=time.perf_counter()-t
    t=time.perf_counter();after,s1=Session(Maps(lib,overlays)).render(size,modified,**kw);t1=time.perf_counter()-t
    before.save(a.out/'zorb-before.png');after.save(a.out/'zorb-after.png')
    b=np.asarray(before);c=np.asarray(after)
    changed=int(np.count_nonzero(np.any(b!=c,axis=2)))
    report=dict(scope='full NRU019 scene with exact matching measured ZORB views; studio radiance only',matches=matches,view_reads=sum(o.hits for o in overlays.values()),changed_pixels=changed,baseline_seconds=t0,hybrid_seconds=t1,eye=eye.tolist(),target=center.tolist(),baseline_stats=s0,hybrid_stats=s1)
    (a.out/'report.json').write_text(json.dumps(report,indent=2));print(json.dumps(report),flush=True)
if __name__=='__main__':main()
