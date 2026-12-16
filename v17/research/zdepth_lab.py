"""Synthetic conservative occlusion study. No engine or GPU timing claims."""
import numpy as np
import time

rng = np.random.default_rng(14025)
N, B, W = 1000, 128, 6
signs = np.array([[-1,-1,-1],[-1,-1,1],[-1,1,-1],[-1,1,1],
                  [1,-1,-1],[1,-1,1],[1,1,-1],[1,1,1]])
uv = np.array([[0,0],[1,0],[1,1],[0,1],[.5,.5],[.25,.25],[.75,.25],[.75,.75],[.25,.75]])
corner_uv = uv[:4]
eps=1e-8

def inside(points, q):
    edges=np.roll(q,-1,axis=0)-q
    rel=points[...,None,:]-q
    return np.all(edges[:,0]*rel[...,1]-edges[:,1]*rel[...,0]>eps,axis=-1)

def projected_quad(center, half, angle):
    u=np.array([np.cos(angle),0,np.sin(angle)])*half[0]
    v=np.array([0,half[1],0])
    p=np.array([center-u-v,center+u-v,center+u+v,center-u+v])
    if np.min(p[:,2])<=.08:return None
    q=p[:,:2]/p[:,2,None]
    normal=np.cross(u,v)
    return q,p[:,2].max(),normal,normal@center

def grid_test(lo,hi,znear,quads,g):
    axis=np.linspace(-1,1,g+1)
    a,b=np.meshgrid(axis[:-1],axis[:-1]);p=np.stack((a,b),axis=-1)
    cells=p[:,:,None,:]+corner_uv[None,None,:,:]*(2/g)
    depth=np.full((g,g),np.inf)
    for q,z,n,d in quads:
        full=inside(cells,q).all(axis=-1)
        depth=np.minimum(depth,np.where(full,z,np.inf))
    result=np.zeros(len(lo),bool)
    for k in range(len(lo)):
        if np.any(lo[k]<-1) or np.any(hi[k]>=1):continue
        l=np.floor((lo[k]+1)*g/2).astype(int);h=np.floor((hi[k]+1)*g/2).astype(int)
        result[k]=np.max(depth[l[1]:h[1]+1,l[0]:h[0]+1])+eps<znear[k]
    return result

def run():
    names=['quad','support','plane','grid8','grid16','grid32']
    hits=dict.fromkeys(names,0);bad=dict.fromkeys(names,0);elapsed=dict.fromkeys(names,0.)
    total=0;oracle_hits=0
    for trial in range(N):
        kind=trial%4
        centers=rng.uniform([-12,-8,2],[12,8,35],(B,3))
        radii=rng.uniform(.08,1.8,(B,3))
        if kind==3:centers[:12,2]=rng.uniform(.01,2,12)
        corners=centers[:,None,:]+signs[None,:,:]*radii[:,None,:]
        good=corners[:,:,2].min(axis=1)>.08
        corners=corners[good];total+=len(corners)
        projected=corners[:,:,:2]/corners[:,:,2,None]
        lo=projected.min(axis=1);hi=projected.max(axis=1);znear=corners[:,:,2].min(axis=1)
        pts=lo[:,None,:]+uv[None,:,:]*(hi-lo)[:,None,:]
        quads=[]
        for w in range(W):
            c=rng.uniform([-5,-3,1],[5,3,14]);half=rng.uniform([.8,.8],[5,4])*(.45 if kind==1 else 1)
            angle=rng.uniform(-1.1,1.1) if kind==2 or kind==3 else rng.uniform(-.3,.3)
            quad=projected_quad(c,half,angle)
            if quad is not None:quads.append(quad)
        # Sampled ray-plane witness, not exhaustive pixel validation.
        covered=np.zeros(pts.shape[:2],bool)
        for q,z,n,d in quads:
            den=pts@n[:2]+n[2]
            with np.errstate(divide='ignore',invalid='ignore'):
                rayz=d/den
            covered|=inside(pts,q)&(rayz>0)&(rayz+eps<znear[:,None])
        oracle=covered.all(axis=1);oracle_hits+=oracle.sum()
        t=time.perf_counter();mask=np.zeros(len(lo),bool)
        for q,z,n,d in quads:
            mask|=inside(pts[:,:4],q).all(axis=1)&(z+eps<znear)
        elapsed['quad']+=time.perf_counter()-t
        t=time.perf_counter();support=np.zeros(len(lo),bool)
        for q,z,n,d in quads:
            edge=np.roll(q,-1,axis=0)-q
            a,b=-edge[:,1],edge[:,0]
            x=np.where(a>=0,lo[:,0,None],hi[:,0,None]);y=np.where(b>=0,lo[:,1,None],hi[:,1,None])
            full=np.all(a*(x-q[:,0])+b*(y-q[:,1])>eps,axis=1)
            support|=full&(z+eps<znear)
        elapsed['support']+=time.perf_counter()-t
        assert np.array_equal(mask,support)
        t=time.perf_counter();plane=np.zeros(len(lo),bool)
        for q,z,n,d in quads:
            edge=np.roll(q,-1,axis=0)-q;a,b=-edge[:,1],edge[:,0]
            x=np.where(a>=0,lo[:,0,None],hi[:,0,None]);y=np.where(b>=0,lo[:,1,None],hi[:,1,None])
            full=np.all(a*(x-q[:,0])+b*(y-q[:,1])>eps,axis=1)
            den=pts[:,:4]@n[:2]+n[2]
            with np.errstate(divide='ignore',invalid='ignore'):
                rayz=d/den
            plane|=full&np.all(np.isfinite(rayz)&(rayz>0)&(rayz+eps<znear[:,None]),axis=1)
        elapsed['plane']+=time.perf_counter()-t
        for name,result in [('quad',mask),('support',support),('plane',plane)]:
            hits[name]+=result.sum();bad[name]+=(result&~oracle).sum()
        for g in (8,16,32):
            name=f'grid{g}';t=time.perf_counter();result=grid_test(lo,hi,znear,quads,g);elapsed[name]+=time.perf_counter()-t
            hits[name]+=result.sum();bad[name]+=(result&~oracle).sum()
    print(f'{N} scenes; {total} eligible boxes; sampled witness {oracle_hits}')
    for name in names:print(f'{name}: {hits[name]} culled ({100*hits[name]/total:.2f}%), {bad[name]} witness failures, {elapsed[name]:.3f}s Python')
    assert all(v==0 for v in bad.values())
if __name__=='__main__':run()
