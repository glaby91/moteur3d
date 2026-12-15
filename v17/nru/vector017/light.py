"""CPU photometric reference: per-region polynomial response, linear-light blending.
Coefficients describe a measured/learned response, not full global illumination.
"""
from math import isfinite
from PIL import Image
from canonical import Atlas
from prepare import solve

def basis(u,v):
    if not all(isfinite(x) for x in (u,v)) or u*u+v*v>1+1e-10:
        raise ValueError('local light direction outside unit disk')
    return (1,u,v,u*u,u*v,v*v)

def fit(samples):
    if len(samples)!=6:raise ValueError('six independent calibration samples required')
    rows=[]
    for u,v,value in samples:
        if not isfinite(value) or value<0:raise ValueError('invalid calibration')
        rows.append((*basis(u,v),value))
    return solve(rows)

def response(coeff,u,v):
    if len(coeff)!=6 or not all(isfinite(x) for x in coeff):raise ValueError('invalid coefficients')
    return max(0.,sum(a*b for a,b in zip(coeff,basis(u,v))))

def decode(x):
    s=x/255
    return s/12.92 if s<=.04045 else ((s+.055)/1.055)**2.4
SRGB_TO_LINEAR=tuple(decode(i) for i in range(256))

def encode(x):
    x=max(0.,min(1.,x))
    return round(255*(12.92*x if x<=.0031308 else 1.055*x**(1/2.4)-.055))

def shade(tile,gain,ambient=0.,emission=(0.,0.,0.)):
    if not all(isfinite(v) and v>=0 for v in (gain,ambient,*emission)) or len(emission)!=3:
        raise ValueError('invalid lighting')
    maps=[tuple(encode(v*(gain+ambient)+e) for v in SRGB_TO_LINEAR) for e in emission]
    r,g,b,a=tile.convert('RGBA').split()
    return Image.merge('RGBA',(r.point(maps[0]),g.point(maps[1]),b.point(maps[2]),a))

def blend_linear(fragments):
    """Near-to-far straight RGBA8 fragments, alpha is linear coverage."""
    remain=1.;rgb=[0.,0.,0.]
    for rgba in fragments:
        weight=remain*rgba[3]/255
        for k in range(3):rgb[k]+=weight*SRGB_TO_LINEAR[rgba[k]]
        remain-=weight
        if remain<=1e-12:break
    alpha=1-remain
    if alpha<=0:return (0,0,0,0)
    return tuple(encode(v/alpha) for v in rgb)+(round(alpha*255),)
