"""Near-field depth-image reprojection. No geometry input.
Reprojects samples of learned color/depth observations; missing disoccluded
surfaces are possible. Bounded splats, no mesh or ray traversal."""
import math
import numpy as np
from runtime import basis

def project_samples(m,obj,p,right,up,forward,f,w,h,near=.05):
    co,si=math.cos(obj.yaw),math.sin(obj.yaw)
    rot=np.array([[co,0,si],[0,1,0],[-si,0,co]])
    cam=np.stack((right,up,forward));transform=cam@rot;center=cam@p
    local=-rot.T@p
    if np.linalg.norm(local)<1e-10:local=-rot.T@forward
    j,i=m.select(local);e,a=m.rgba.shape[:2]
    views=[(j,i),(j,(i-1)%a),(j,(i+1)%a)]
    if j>0:views.append((j-1,i))
    if j+1<e:views.append((j+1,i))
    rgba=np.zeros((h,w,4),np.uint8);best=np.full((h,w),np.inf)
    for j,i in views:
        pitch=math.pi*(j/max(1,e-1)-.5);yaw=i*math.tau/a
        direction=np.array([math.sin(yaw)*math.cos(pitch),math.sin(pitch),math.cos(yaw)*math.cos(pitch)])
        u,v,z=basis(-direction);src=m.rgba[j,i];dep=m.depth[j,i]
        yy,xx=np.nonzero(src[...,3]);nh,nw=dep.shape
        if not len(xx):continue
        samples=((2*(xx+.5)/nw-1)[:,None]*u+(1-2*(yy+.5)/nh)[:,None]*v+dep[yy,xx,None]*z)*obj.radius
        q=samples@transform.T+center
        keep=q[:,2]>=near;q=q[keep];colors=src[yy[keep],xx[keep]]
        if not len(q):continue
        X=w/2+f*q[:,0]/q[:,2];Y=h/2-f*q[:,1]/q[:,2]
        # Limit splat radius to prevent runaway screen coverage.
        radii=np.clip(np.ceil(f*obj.radius/(min(nh,nw)*q[:,2])).astype(int),1,8)
        for k in np.argsort(-q[:,2],kind='stable'):
            x,y=int(math.floor(X[k])),int(math.floor(Y[k]));r=int(radii[k])
            L,T,R,B=max(0,x-r),max(0,y-r),min(w,x+r+1),min(h,y+r+1)
            if L>=R or T>=B:continue
            zpatch=best[T:B,L:R];hit=q[k,2]<zpatch
            zpatch[hit]=q[k,2];rgba[T:B,L:R][hit]=colors[k]
    return rgba,best
