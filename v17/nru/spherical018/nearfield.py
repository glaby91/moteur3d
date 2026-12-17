"""Near-field architectural patterns: project six learned 2D face views.
No triangles, mesh traversal or ray tracing. Inverse 2D homography samples
the learned face image and computes its projective depth. Only exterior faces.
"""
import math
import numpy as np
from runtime import basis

def clip_near(corners,near):
    # Ordered quad, clipped as a polygon, never triangulated.
    result=[]
    for a,b in zip(corners,np.roll(corners,-1,axis=0)):
        ia=a[2]>=near;ib=b[2]>=near
        if ia:result.append(a)
        if ia!=ib:result.append(a+(b-a)*((near-a[2])/(b[2]-a[2])))
    return np.asarray(result)

def face_plan(half,yaw,p,right,up,forward,f,w,h,near=.05,optimized=True):
    co,si=math.cos(yaw),math.sin(yaw)
    rot=np.array([[co,0,si],[0,1,0],[-si,0,co]])
    cam=np.stack((right,up,forward))
    transform=cam@rot;center=cam@p;half=np.asarray(half)
    faces=[]
    for axis in range(3):
        for sign in (-1,1):
            normal=np.zeros(3);normal[axis]=sign
            origin=normal*half[axis]
            # Exterior face only: camera is on outward side.
            if (-rot.T@p-origin)@normal<=0:continue
            u,v,_=basis(-normal);ue=abs(u)@half;ve=abs(v)@half
            q=center+transform@origin;U=transform@u;V=transform@v
            corners=np.array([q+x*ue*U+y*ve*V for x,y in ((-1,-1),(1,-1),(1,1),(-1,1))])
            if np.max(corners[:,2])<=near:continue
            if optimized or np.min(corners[:,2])>near:
                poly=clip_near(corners,near)
                if len(poly)==0:continue
                xx=w/2+f*poly[:,0]/poly[:,2];yy=h/2-f*poly[:,1]/poly[:,2]
                L,R=max(0,int(np.floor(xx.min()))),min(w,int(np.ceil(xx.max())))
                T,B=max(0,int(np.floor(yy.min()))),min(h,int(np.ceil(yy.max())))
            else:L,T,R,B=0,0,w,h
            if L>=R or T>=B:continue
            # Homography maps face coordinates (u,v,1) to homogeneous screen.
            H=np.column_stack((U,V,q))
            if abs(np.linalg.det(H))<1e-12:continue
            inv=np.linalg.inv(H)
            faces.append((L,T,R,B,normal,ue,ve,inv))
    return faces

def project_box(m,half,yaw,p,right,up,forward,f,w,h,near=.05,optimized=True,plan=None,crop=False):
    faces=face_plan(half,yaw,p,right,up,forward,f,w,h,near,optimized) if plan is None else plan
    if crop and faces:
        l,t,r,b=min(x[0] for x in faces),min(x[1] for x in faces),max(x[2] for x in faces),max(x[3] for x in faces)
    elif crop:l,t,r,b=0,0,0,0
    else:l,t,r,b=0,0,w,h
    bounds=(l,t,r,b)
    rgba=np.zeros((b-t,r-l,4),np.uint8);best=np.full((b-t,r-l),np.inf)
    for L,T,R,B,normal,ue,ve,inv in faces:
            x=(np.arange(L,R)[None,:]+.5-w/2)/f
            y=(h/2-np.arange(T,B)[:,None]-.5)/f
            L,R,T,B=L-l,R-l,T-t,B-t
            a=inv[0,0]*x+inv[0,1]*y+inv[0,2]
            b=inv[1,0]*x+inv[1,1]*y+inv[1,2]
            k=inv[2,0]*x+inv[2,1]*y+inv[2,2]
            valid=k>0
            d=np.divide(1.,k,out=np.full_like(k,np.inf),where=valid)
            sx=np.divide(a,k,out=np.zeros_like(a),where=valid)
            sy=np.divide(b,k,out=np.zeros_like(b),where=valid)
            valid &= (d>=near)&(abs(sx)<=ue)&(abs(sy)<=ve)&(d<best[T:B,L:R])
            # Cardinal acquisition view uses the same local basis; map is radius normalized.
            if hasattr(m,'sample_face'):
                pix=m.sample_face(normal,sx,sy);valid &= pix[...,3]>0
                rgba[T:B,L:R][valid]=pix[valid];best[T:B,L:R][valid]=d[valid]
                continue
            angle=m.select(normal);src=m.rgba[angle];nY,nX=src.shape[:2];radius=np.linalg.norm(half)
            ix=np.clip(((sx/radius+1)*nX/2).astype(int),0,nX-1)
            iy=np.clip(((1-sy/radius)*nY/2).astype(int),0,nY-1)
            # The face rectangle is authoritative for architectural coverage.
            # Clamp to acquired texel centers inside its footprint to avoid sampling
            # background at shared block boundaries; do not extend outside the face.
            xlo=int(np.ceil((1-ue/radius)*nX/2-.5));xhi=int(np.floor((1+ue/radius)*nX/2-.5))
            ylo=int(np.ceil((1-ve/radius)*nY/2-.5));yhi=int(np.floor((1+ve/radius)*nY/2-.5))
            if xlo<=xhi:ix=np.clip(ix,max(0,xlo),min(nX-1,xhi))
            if ylo<=yhi:iy=np.clip(iy,max(0,ylo),min(nY-1,yhi))
            pix=src[iy,ix];valid &= pix[...,3]>0
            rgba[T:B,L:R][valid]=pix[valid];best[T:B,L:R][valid]=d[valid]
    return (rgba,best,bounds) if crop else (rgba,best)
