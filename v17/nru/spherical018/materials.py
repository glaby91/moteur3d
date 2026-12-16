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
