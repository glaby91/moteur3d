"""Deterministic conservation regression, including coplanar grid boundaries."""
import numpy as np
from scene_to_objects020 import partition,area,box_data
def check(data,limit):
    parts=partition(data,limit)
    original=sum(map(area,data));out=sum(sum(map(area,p[2])) for p in parts)
    assert np.isclose(original,out,rtol=1e-8,atol=1e-8),(original,out)
    for _,center,arr,extent in parts:
        assert max(extent)<=limit+1e-8
        assert np.isfinite(arr).all()
        # UV affine in original world coordinates for the triangle fixtures.
    return parts
rng=np.random.default_rng(2020)
for i in range(1000):
    v=rng.uniform(-12,12,(1,3,3))
    if i%4==0:v[:,:,i%3]=rng.uniform(-20,20)
    uv=v[...,:2]*.25+.3
    for _,center,arr,_ in check(np.concatenate((v,uv),axis=-1),4.):
        assert np.allclose(arr[...,3:],(arr[...,:2]+center[:2])*.25+.3,atol=1e-10)
for size in ([12,4,8],[.001,18,4],[12.1,7.3,9.9],[4,4,4]):
    check(box_data(size,False),4.)
print('PARTITION020 1000 randomized triangle/UV cases plus 4 box fixtures passed')
