#include "m3d_lt25_shared_light_cache.h"
#include <cassert>
#include <iostream>
#include <random>
#include <limits>
using namespace m3d::escargot_gpu::lt25;
struct CB {float eye[3]{},light[3]{},shadowBase[3]{},shadowSpan=1,shadowRight[3]{},shadowDist=1,shadowUp[3]{},shadowSize=1,zShadowDirection[4]{},zShadowDualUp[4]{},materialDiffuse[256][4]{};};
struct Block{unsigned first,count;};
struct Plan{int builds=0;bool build(const std::vector<Block>& b){++builds;return b.size()>1;}};
int main(){CB cb;int source=0,shadow=0,context=0;LightKey key{LightInputs::from(cb),1,&source,&shadow,&context}; assert(key.valid());
LightMemo<Block> m;Plan p;bool reused=false;std::vector<Block> b{{1,32},{1,32}};
assert(m.prepare(p,b,reused)&&!reused&&!m.gpuHit(key,reused));m.commit(key);
assert(m.prepare(p,b,reused)&&reused&&m.gpuHit(key,reused));assert(p.builds==1);
cb.eye[0]=42;auto moved=key;moved.inputs=LightInputs::from(cb);assert(m.gpuHit(moved,true));
for(std::size_t i=0;i<key.inputs.values.size();++i){auto changed=key;changed.inputs.values[i]+=2;assert(!m.gpuHit(changed,true));}
std::mt19937 rng(173);int hits=0,misses=0;
for(int i=0;i<10000;++i){auto next=key;bool change=rng()%3==0;if(change)++b[0].first;assert(m.prepare(p,b,reused));assert(reused==!change);assert(m.gpuHit(next,reused)==!change);if(change)++misses;else ++hits;m.commit(next);}
for(int i=0;i<3;++i){auto k=key;if(i==0)++k.shadowRevision;if(i==1)k.source=&shadow;if(i==2)k.context=&shadow;assert(!m.gpuHit(k,true));}
cb.light[0]=std::numeric_limits<float>::quiet_NaN();auto bad=key;bad.inputs=LightInputs::from(cb);assert(!bad.valid()&&!m.gpuHit(bad,true));
m.invalidateGpu();assert(!m.gpuHit(key,true));m.invalidate();assert(m.prepare(p,b,reused)&&!reused);assert(!m.gpuHit(key,reused));
std::cout<<"PASS 276 constant changes, 10000 plans, hits="<<hits<<" misses="<<misses<<"\n";
}
