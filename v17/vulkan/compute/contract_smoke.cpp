#include "dispatch.h"
#include "gi_cache.h"
#include "genesis_visibility.h"
#include <limits>
using namespace m3d::vkcompute;
int main(){
 GiKey a{};a.sceneIdentity=1;a.width=17;a.height=11;a.samples=1;
 GiCache cache;
 if(cache.reusable(a))return 1;
 const auto stale=cache.begin(a);
 auto b=a;++b.cameraRevision;
 const auto current=cache.begin(b);
 if(cache.complete(stale)||cache.reusable(a)||cache.reusable(b))return 2;
 if(!cache.complete(current)||!cache.reusable(b)||cache.reusable(a))return 3;
 cache.invalidate();
 if(cache.complete(current)||cache.reusable(b))return 4;
 VisibilityKey k{1,1,1,17,11,1,0};
 PrimaryVisibility v{};v.exact=1;v.rayIndex=3;v.hit.status=1;
 v.hit.primitive=0;v.hit.t=2;v.hit.u=.25f;v.hit.v=.25f;
 if(!canReusePrimary(v,k,k,3,1,.01f,10.f))return 5;
 auto moved=k;++moved.cameraRevision;
 if(canReusePrimary(v,k,moved,3,1,.01f,10.f)||
    canReusePrimary(v,k,k,4,1,.01f,10.f)||
    canReusePrimary(v,k,k,3,0,.01f,10.f)||
    canReusePrimary(v,k,k,3,1,.01f,2.f))return 6;
 v.hit.t=std::numeric_limits<float>::quiet_NaN();
 if(canReusePrimary(v,k,k,3,1,.01f,10.f))return 7;
 return 0;
}
