"""Offline box subdivision and runtime conservative spatial queries, no mesh required."""
import itertools,math
from collections import defaultdict
import numpy as np

def blocks(dims,maximum=2.):
    dims=np.asarray(dims,dtype=float)
    if maximum<=0 or np.any(dims<=0):raise ValueError('dimensions')
    counts=np.maximum(1,np.ceil(dims/maximum).astype(int))
    step=dims/counts
    for index in itertools.product(*(range(n) for n in counts)):
        yield (np.array(index)+.5)*step-dims/2,step.copy()

class Grid:
    def __init__(self,records,cell=2.):
        if cell<=0:raise ValueError('cell')
        self.records=records;self.cell=cell;self.cells=defaultdict(list);self.large=[]
        self.bounds=[]
        for i,r in enumerate(records):
            c=np.asarray(r['center']);h=np.asarray(r['half_extent']);yaw=r.get('yaw',0.)
            co,si=abs(math.cos(yaw)),abs(math.sin(yaw))
            ext=np.array([co*h[0]+si*h[2],h[1],si*h[0]+co*h[2]])
            lo,hi=c-ext,c+ext;self.bounds.append((lo,hi))
            a,b=self.span(lo,hi)
            if math.prod(int(x) for x in b-a+1)>4096:self.large.append(i);continue
            for key in itertools.product(*(range(x,y+1) for x,y in zip(a,b))):self.cells[key].append(i)
    def span(self,lo,hi):
        return np.floor(np.asarray(lo)/self.cell).astype(int),np.floor(np.asarray(hi)/self.cell).astype(int)
    def query(self,lo,hi):
        lo,hi=np.asarray(lo),np.asarray(hi);a,b=self.span(lo,hi)
        if math.prod(int(x) for x in b-a+1)>4096:ids=range(len(self.records))
        else:
            ids=set(self.large)
            for k in itertools.product(*(range(x,y+1) for x,y in zip(a,b))):ids.update(self.cells.get(k,()))
        return sorted(i for i in ids if np.all(self.bounds[i][1]>=lo) and np.all(self.bounds[i][0]<=hi))
    def nearby_light(self,center,radius):
        c=np.asarray(center);return [i for i in self.query(c-radius,c+radius) if np.linalg.norm(np.maximum(0,np.maximum(self.bounds[i][0]-c,c-self.bounds[i][1])))<=radius]
    def collision_candidates(self,center,half_extent):
        c,h=np.asarray(center),np.asarray(half_extent)
        return [i for i in self.query(c-h,c+h) if self.records[i].get('solid',False)]
    def light_changes(self,old,new,radius):
        return sorted(set(self.nearby_light(old,radius))|set(self.nearby_light(new,radius)))
