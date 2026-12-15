"""Offline acquisition reference: import calibrated angular RGBA/depth arrays.
External renderers or photographic reconstruction may provide the same arrays.
The test generator is analytic, not a photorealistic acquisition.
"""
import argparse,hashlib
from pathlib import Path
import numpy as np
from asset import write_asset
from runtime import basis

def synthetic(n=64,e=9,a=16,kind='tree'):
    rgba=np.zeros((e,a,n,n,4),np.uint8);depth=np.zeros((e,a,n,n),np.float32)
    X,Y=np.meshgrid((np.arange(n)+.5)*2/n-1,1-(np.arange(n)+.5)*2/n)
    # Analytic union of ellipsoids in object space, wholly inside unit sphere.
    parts=([((0,-.28,0),(.09,.62,.09),(100,68,34)),((0,.24,0),(.5,.53,.45),(47,133,66)),((.29,.34,.1),(.29,.28,.3),(67,157,72))]
        if kind=='tree' else [((0,0,0),(.65,.65,.65),(150,157,175))])
    for j in range(e):
        pitch=np.pi*(j/(e-1)-.5)
        for i in range(a):
            yaw=i*2*np.pi/a;d=np.array([np.sin(yaw)*np.cos(pitch),np.sin(pitch),np.cos(yaw)*np.cos(pitch)])
            # View basis points away from observer, so smaller depth is closer.
            right,up,z=basis(-d)
            P=X[...,None]*right+Y[...,None]*up
            best=np.full((n,n),np.inf)
            for center,rad,color in parts:
                Q=(P-np.array(center))/rad;D=z/np.array(rad)
                aa=D@D;bb=np.sum(Q*D,axis=-1);cc=np.sum(Q*Q,axis=-1)-1
                delta=bb*bb-aa*cc;t=(-bb-np.sqrt(np.maximum(delta,0)))/aa
                hit=(delta>=0)&(t<best)
                best[hit]=t[hit];rgba[j,i][hit]=(*color,255)
            hit=np.isfinite(best);depth[j,i][hit]=best[hit]
    return rgba,depth

def main():
    p=argparse.ArgumentParser();p.add_argument('source',type=Path);p.add_argument('output',type=Path);a=p.parse_args()
    with np.load(a.source,allow_pickle=False) as data:
        rgba=data['rgba'];depth=data['depth']
        optional={k:data[k] for k in data.files if k not in ('rgba','depth')}
        write_asset(a.output,rgba,depth,optional)
if __name__=='__main__':main()
