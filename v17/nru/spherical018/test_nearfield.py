"""Compare clipped near-field projection against the previous full-screen fallback."""
import math,time,json
import numpy as np
from runtime import AngularMap,basis
from nearfield import project_box,face_plan
from bake_warp import bake
from scene import triangles

def main():
    rng=np.random.default_rng(18003);half=np.array([1.,.8,.08]);radius=np.linalg.norm(half)
    vertices=np.asarray(list(triangles(dict(type='box',size=(2*half).tolist()))))/radius
    rgba,depth=bake(vertices,(220,180,90,255),64,3,8);m=AngularMap(rgba,depth)
    right,up,forward=basis((0,0,1));w,h=128,72;f=w/(2*math.tan(math.radians(70)/2))
    old_time=new_time=0.;old_pixels=new_pixels=0;visible=0
    for i in range(1000):
        p=rng.uniform((-4,-3,-1),(4,3,2));yaw=float(rng.uniform(-math.pi,math.pi))
        args=(m,half,yaw,p,right,up,forward,f,w,h)
        t=time.perf_counter();a,z=project_box(*args,optimized=False);old_time+=time.perf_counter()-t
        t=time.perf_counter();b,zz,rect=project_box(*args,crop=True);new_time+=time.perf_counter()-t
        L,T,R,B=rect
        restored=np.zeros_like(a);restored[T:B,L:R]=b
        restored_z=np.full_like(z,np.inf);restored_z[T:B,L:R]=zz
        assert np.array_equal(a,restored),(i,p,yaw)
        assert np.array_equal(z,restored_z),(i,'depth')
        visible+=int(np.any(a[...,3]))
        for opt in (False,True):
            plan=face_plan(half,yaw,p,right,up,forward,f,w,h,optimized=opt)
            count=sum((x[2]-x[0])*(x[3]-x[1]) for x in plan)
            if opt:new_pixels+=count
            else:old_pixels+=count
    print(json.dumps(dict(nearfield_cases=1000,pixel_mismatches=0,depth_mismatches=0,visible_cases=visible,old_seconds=old_time,new_seconds=new_time,old_sample_pixels=old_pixels,new_sample_pixels=new_pixels),indent=2))
if __name__=='__main__':main()
