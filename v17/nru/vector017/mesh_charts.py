"""Offline planar chart compiler for authored meshes. No triangle reconstruction.
Adjacent coplanar faces share a chart where their union is convex and has no holes.
Otherwise retain independent planar patches. Material UV fidelity is not claimed.
"""
from collections import defaultdict
from math import sqrt,isfinite

def sub(a,b):return tuple(x-y for x,y in zip(a,b))
def dot(a,b):return sum(x*y for x,y in zip(a,b))
def cross(a,b):return (a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0])
def unit(a):
    n=sqrt(dot(a,a))
    if n<1e-12:raise ValueError('degenerate chart')
    return tuple(x/n for x in a)
def hull(points):
    p=sorted(set(points))
    def turn(a,b,c):return (b[0]-a[0])*(c[1]-a[1])-(b[1]-a[1])*(c[0]-a[0])
    def chain(seq):
        out=[]
        for q in seq:
            while len(out)>1 and turn(out[-2],out[-1],q)<=1e-12:out.pop()
            out.append(q)
        return out
    return chain(p)[:-1]+chain(reversed(p))[:-1]
def area(p):return abs(sum(a[0]*b[1]-a[1]*b[0] for a,b in zip(p,p[1:]+p[:1])))*.5

def compile_mesh(vertices,faces):
    groups=defaultdict(list)
    for f in faces:
        if len(f)!=3:raise ValueError('expected triangular authored input')
        p=[tuple(vertices[i]) for i in f]
        try:n=unit(cross(sub(p[1],p[0]),sub(p[2],p[0])))
        except ValueError:continue
        # Plane key is a candidate only; exact tolerance checked below.
        key=tuple(round(x,8) for x in (*n,dot(n,p[0])))
        groups[key].append((tuple(f),p,n))
    result=[]
    for group in groups.values():
        # Connected components by shared edge, not plane alone.
        edges=defaultdict(list)
        for i,(ids,p,n) in enumerate(group):
            for a,b in zip(ids,ids[1:]+ids[:1]):edges[tuple(sorted((a,b)))].append(i)
        adjacency=[set() for _ in group]
        for ids in edges.values():
            if len(ids)==2:
                a,b=ids;adjacency[a].add(b);adjacency[b].add(a)
        remaining=set(range(len(group)))
        while remaining:
            seed=min(remaining);remaining.remove(seed);stack=[seed];comp=[]
            while stack:
                i=stack.pop();comp.append(group[i])
                for j in sorted(adjacency[i]&remaining):
                    remaining.remove(j);stack.append(j)
            def make(parts):
                _,p,n=parts[0];o=p[0];u=unit(sub(p[1],o));v=cross(n,u)
                polygons=[]
                for _,q,_ in parts:
                    if any(abs(dot(sub(x,o),n))>1e-8 for x in q):return None
                    polygons.append([(dot(sub(x,o),u),dot(sub(x,o),v)) for x in q])
                outline=hull([x for p in polygons for x in p])
                total=sum(area(p) for p in polygons)
                # Conservative boundary proof: one simple boundary with unique
                # vertices and no interior overlaps for ordinary manifold inputs.
                boundary=defaultdict(int)
                for ids,_,_ in parts:
                    for a,b in zip(ids,ids[1:]+ids[:1]):boundary[tuple(sorted((a,b)))]+=1
                if any(c>2 for c in boundary.values()):return None
                deg=defaultdict(int)
                for (a,b),c in boundary.items():
                    if c==1:deg[a]+=1;deg[b]+=1
                if any(d!=2 for d in deg.values()) or len(deg)<3:return None
                if abs(area(outline)-total)>1e-8*max(1,total):return None
                lo=[min(p[i] for p in outline) for i in (0,1)]
                hi=[max(p[i] for p in outline) for i in (0,1)]
                w,h=hi[0]-lo[0],hi[1]-lo[1]
                if min(w,h)<1e-12:return None
                origin=tuple(o[i]+lo[0]*u[i]+lo[1]*v[i] for i in range(3))
                return (origin,tuple(x*w for x in u),tuple(x*h for x in v),tuple(((x-lo[0])/w,(y-lo[1])/h) for x,y in outline),n,len(parts))
            merged=make(comp)
            if merged:result.append(merged)
            else:
                for part in comp:
                    chart=make([part])
                    if chart:result.append(chart)
    return result
