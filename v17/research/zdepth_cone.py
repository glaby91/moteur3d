"""Direct camera-space occlusion cone; synthetic test, not engine proof."""
import numpy as np
import time
from zdepth_lab import N,B,W,signs,inside,projected_quad,eps
rng=np.random.default_rng(14025)
counts=np.zeros(3,dtype=np.int64);seconds=np.zeros(3);total=0
for trial in range(N):
    kind=trial%4
    centers=rng.uniform([-12,-8,2],[12,8,35],(B,3))
    radii=rng.uniform(.08,1.8,(B,3))
    if kind==3:centers[:12,2]=rng.uniform(.01,2,12)
    good=centers[:,2]-radii[:,2]>.08
    centers=centers[good];radii=radii[good];total+=len(centers)
    corners=centers[:,None,:]+signs[None,:,:]*radii[:,None,:]
    proj=corners[:,:,:2]/corners[:,:,2,None]
    znear=centers[:,2]-radii[:,2]
    quads=[]
    for w in range(W):
        c=rng.uniform([-5,-3,1],[5,3,14]);half=rng.uniform([.8,.8],[5,4])*(.45 if kind==1 else 1)
        angle=rng.uniform(-1.1,1.1) if kind==2 or kind==3 else rng.uniform(-.3,.3)
        quad=projected_quad(c,half,angle)
        if quad is not None:quads.append(quad)
    t=time.perf_counter();ref=np.zeros(len(centers),bool)
    for q,z,n,d in quads:
        ref|=inside(proj,q).all(axis=1)&(z+eps<znear)
    seconds[0]+=time.perf_counter()-t
    t=time.perf_counter();fast=np.zeros(len(centers),bool)
    for q,z,n,d in quads:
        e=np.roll(q,-1,axis=0)-q
        a,b=-e[:,1],e[:,0]
        p=np.stack((a,b,-a*q[:,0]-b*q[:,1]-eps),axis=1)
        support=centers@p.T-radii@np.abs(p).T
        fast|=(support>0).all(axis=1)&(z+eps<znear)
    seconds[1]+=time.perf_counter()-t
    assert np.array_equal(ref,fast)
    s=np.array(np.meshgrid([-1.,0.,1.],[-1.,0.,1.],[-1.,0.,1.])).reshape(3,-1).T
    sample=centers[:,None,:]+s[None,:,:]*radii[:,None,:]
    xy=sample[:,:,:2]/sample[:,:,2,None]
    cover=np.zeros(sample.shape[:2],bool)
    t=time.perf_counter()
    for q,z,n,d in quads:
        with np.errstate(divide='ignore',invalid='ignore'):
            rayz=d/(xy@n[:2]+n[2])
        cover|=inside(xy,q)&(rayz>0)&(rayz+eps<sample[:,:,2])
    witness=cover.all(axis=1);seconds[2]+=time.perf_counter()-t
    assert not np.any(fast&~witness)
    counts+=np.array([ref.sum(),fast.sum(),witness.sum()])
print(f'{N} scenes; {total} eligible boxes')
for name,count,sec in zip(['8 projected corners','4 direct cone planes','27-point ray witness'],counts,seconds):
    print(f'{name}: {count} ({100*count/total:.2f}%), {sec:.3f}s Python')
print('PASS: identical decisions to 8-corner test; zero sampled witness failures')
