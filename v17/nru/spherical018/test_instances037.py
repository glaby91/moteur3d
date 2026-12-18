"""Conservative canonicalization unit checks; real scene validation is separate."""
import numpy as np
from scene_instances037 import canonical,transform,verify_pair,object_id,yaw_matrix
mats={"flat":{"textureSet":"flat"},"image":{"textureSet":"art"}}
pbr={"flat":{"pattern":"solid"},"art":{"pattern":"image","imageFile":"unique.png","channels":["normal"]}}
v=np.array([[0,0,0],[1,0,0],[0,2,0],[0,0,3]],float)
uv=np.array([[0,0],[1,0],[0,1],[.5,.5]])
faces=[[0,1,2],[0,3,1],[0,2,3],[1,3,2]]
def asset(v,uv,f,mat="flat"):
    return dict(id="fixture",vertices=v.tolist(),uv=uv.tolist(),faces=f,material=mat)
a=canonical(asset(v,uv,faces),mats,pbr)
rot=yaw_matrix(np.pi/2);pt=np.array([11.,-2.,4.])
b=canonical(asset((v*np.array([3,5,7]))@rot.T+pt,uv+10,faces[::-1]),mats,pbr)
assert a["signature"]==b["signature"]
T,t=transform(b,a)
target=(v*np.array([3,5,7]))@rot.T+pt
np.testing.assert_allclose(v@T.T+t,target,atol=1e-8)
assert max(verify_pair(b,a))<1e-8
c=canonical(asset(v,uv,faces,"image"),mats,pbr)
d=canonical(asset(v,uv+.1,faces,"image"),mats,pbr)
assert c["signature"]!=d["signature"]
e=canonical(asset(v,uv,[f[::-1] for f in faces]),mats,pbr)
assert a["signature"]!=e["signature"]
assert object_id("v600_garden_tree_01_bark")==object_id("v600_garden_tree_01_foliage")
assert object_id("v600_garden_tree_01_bark")!=object_id("v600_garden_tree_02_bark")
assert object_id("rev_flower0_000")==object_id("rev_flower0_001")
print("NRU037 unit tests passed")
