"""Offline ellipsoid chart approximation, retaining authored segment counts."""
from math import sin,cos,pi
from mesh_charts import compile_mesh

def sphere_charts(dims,segments,rings):
    if min(dims)<=0 or not 3<=segments<=256 or not 2<=rings<=128:raise ValueError('invalid sphere')
    vertices=[(0,-dims[1]/2,0)]
    for j in range(1,rings):
        b=pi*(j/rings-.5)
        for i in range(segments):
            a=2*pi*i/segments
            vertices.append((dims[0]*.5*cos(b)*cos(a),dims[1]*.5*sin(b),dims[2]*.5*cos(b)*sin(a)))
    top=len(vertices);vertices.append((0,dims[1]/2,0))
    faces=[]
    for i in range(segments):
        k=(i+1)%segments
        faces.append((0,1+i,1+k))
        for j in range(rings-2):
            a=1+j*segments+i;b=1+j*segments+k
            faces.extend(((a,a+segments,b+segments),(a,b+segments,b)))
        a=1+(rings-2)*segments
        faces.append((a+i,top,a+k))
    return compile_mesh(vertices,faces)
