"""Offline material sampling. World-aligned repeat is an explicit fallback
when authored UVs are unavailable; shared parent-local coordinates preserve
texture phase across architectural block boundaries."""
import numpy as np
from PIL import Image
import hashlib

def load_texture(root,desc):
    rel=desc.get('imageFile')
    if not rel:return None
    p=(root/rel).resolve()
    if not p.is_relative_to(root):raise ValueError('unsafe texture')
    if not p.is_file():return None
    with Image.open(p) as im:return np.asarray(im.convert('RGB')).copy()

def sample(texture,points,normal,period=1.):
    # Dominant-axis projection, stable in original parent coordinates.
    axis=int(np.argmax(np.abs(normal)))
    u,v=((2,1),(0,2),(0,1))[axis]
    h,w=texture.shape[:2]
    x=np.floor(np.mod(points[...,u]/period,1)*w).astype(int)%w
    y=np.floor(np.mod(-points[...,v]/period,1)*h).astype(int)%h
    return texture[y,x]

def signature(texture,offset,radius,period):
    if texture is None:return b'flat'
    phase=np.mod(np.asarray(offset)/period,1)
    phase=np.where(np.isclose(phase,1,atol=1e-10),0,phase)
    return hashlib.sha256(texture.tobytes()+str(texture.shape).encode()+np.round(phase,10).astype('<f8').tobytes()+np.asarray([radius,period],dtype='<f8').tobytes()).digest()

def sample_uv(texture,uv,clamp=False):
    """WARP image convention: authored V=0 is the bottom of the source image."""
    uv=np.asarray(uv,dtype=float);h,w=texture.shape[:2]
    q=np.clip(uv,0,np.nextafter(1.,0.)) if clamp else np.mod(uv,1.)
    x=np.minimum(w-1,np.floor(q[...,0]*w).astype(int))
    y=h-1-np.minimum(h-1,np.floor(q[...,1]*h).astype(int))
    return texture[y,x]

def box_uv(points,normal,parent_size,unique=False):
    """Match m3d_v16_bridge.cpp box face orientation and repeat counts."""
    p=np.asarray(points,dtype=float);size=np.asarray(parent_size,dtype=float)
    axis=int(np.argmax(np.abs(normal)));sign=1 if normal[axis]>=0 else -1
    if axis==2:u=sign*p[...,0]+size[0]/2;v=p[...,1]+size[1]/2;su,sv=size[0],size[1]
    elif axis==0:u=-sign*p[...,2]+size[2]/2;v=p[...,1]+size[1]/2;su,sv=size[2],size[1]
    else:u=p[...,0]+size[0]/2;v=-sign*p[...,2]+size[2]/2;su,sv=size[0],size[2]
    return np.stack((u/su,v/sv) if unique else (u*.5,v*.5),axis=-1)

def acquisition_resolution(base,textured,texture_size,dims,unique,triangles,quality=False):
    n=max(base,texture_size) if textured else base
    if quality:
        if unique:n=max(n,256)
        elif textured and max(dims)>=1:n=max(n,96)
        elif triangles>=128:n=max(n,64)
    return n
