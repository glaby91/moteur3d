"""Near-field architectural patterns: project six learned 2D face views.
No triangles, mesh traversal or ray tracing. Inverse 2D homography samples
the learned face image and computes its projective depth. Only exterior faces.
"""
import math
import numpy as np
from runtime import basis

def project_box(m,half,yaw,p,right,up,forward,f,w,h,near=.05):
    co,si=math.cos(yaw),math.sin(yaw)
    rot=np.array([[co,0,si],[0,1,0],[-si,0,co]])
    cam=np.stack((right,up,forward))
    transform=cam@rot;center=cam@p;half=np.asarray(half)
    rgba=np.zeros((h,w,4),np.uint8);best=np.full((h,w),np.inf)
    for axis in range(3):
        for sign in (-1,1):
            normal=np.zeros(3);normal[axis]=sign
            origin=normal*half[axis]
            # Exterior face only: camera is on outward side.
            if (-rot.T@p-origin)@normal<=0:continue
            u,v,_=basis(-normal);ue=abs(u)@half;ve=abs(v)@half
            q=center+transform@origin;U=transform@u;V=transform@v
            corners=np.array([q+x*ue*U+y*ve*V for x in (-1,1) for y in (-1,1)])
            if np.max(corners[:,2])<=near:continue
            if np.min(corners[:,2])>near:
                xx=w/2+f*corners[:,0]/corners[:,2];yy=h/2-f*corners[:,1]/corners[:,2]
                L,R=max(0,int(np.floor(xx.min()))),min(w,int(np.ceil(xx.max())))
                T,B=max(0,int(np.floor(yy.min()))),min(h,int(np.ceil(yy.max())))
            else:L,T,R,B=0,0,w,h
            if L>=R or T>=B:continue
            # Homography maps face coordinates (u,v,1) to homogeneous screen.
            H=np.column_stack((U,V,q))
            if abs(np.linalg.det(H))<1e-12:continue
            inv=np.linalg.inv(H)
            x,y=np.meshgrid((np.arange(L,R)+.5-w/2)/f,(h/2-np.arange(T,B)-.5)/f)
            a=inv[0,0]*x+inv[0,1]*y+inv[0,2]
            b=inv[1,0]*x+inv[1,1]*y+inv[1,2]
            k=inv[2,0]*x+inv[2,1]*y+inv[2,2]
            valid=k>0
            d=np.divide(1.,k,out=np.full_like(k,np.inf),where=valid)
            sx=np.divide(a,k,out=np.zeros_like(a),where=valid)
            sy=np.divide(b,k,out=np.zeros_like(b),where=valid)
            valid &= (d>=near)&(abs(sx)<=ue)&(abs(sy)<=ve)&(d<best[T:B,L:R])
            # Cardinal acquisition view uses the same local basis; map is radius normalized.
            angle=m.select(normal);src=m.rgba[angle];nY,nX=src.shape[:2];radius=np.linalg.norm(half)
            ix=np.clip(((sx/radius+1)*nX/2).astype(int),0,nX-1)
            iy=np.clip(((1-sy/radius)*nY/2).astype(int),0,nY-1)
            pix=src[iy,ix];valid &= pix[...,3]>0
            rgba[T:B,L:R][valid]=pix[valid];best[T:B,L:R][valid]=d[valid]
    return rgba,best
