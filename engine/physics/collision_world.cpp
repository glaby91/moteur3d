#include "collision_world.h"
#include <algorithm>
#include <cmath>
#include <numeric>
#include <utility>

namespace cse::warp::physics {
namespace {
constexpr float eps=1.e-6f;
float dot(Vec3 a,Vec3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
Vec3 cross(Vec3 a,Vec3 b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
float axis(Vec3 p,int i){return i==0?p.x:i==1?p.y:p.z;}
Vec3 transform(const Affine& m,Vec3 p,bool point) {
    return {float(m[0]*p.x+m[4]*p.y+m[8]*p.z+(point?m[12]:0)),
            float(m[1]*p.x+m[5]*p.y+m[9]*p.z+(point?m[13]:0)),
            float(m[2]*p.x+m[6]*p.y+m[10]*p.z+(point?m[14]:0))};
}
bool inverse(const Affine& m,Affine& out) {
    for(double v:m) if(!std::isfinite(v)) return false;
    if(std::abs(m[3])+std::abs(m[7])+std::abs(m[11])+std::abs(m[15]-1)>1.e-8) return false;
    const double a=m[0],b=m[4],c=m[8],d=m[1],e=m[5],f=m[9],g=m[2],h=m[6],i=m[10];
    const double det=a*(e*i-f*h)-b*(d*i-f*g)+c*(d*h-e*g);
    if(!std::isfinite(det) || std::abs(det)<1.e-12) return false;
    out={{(e*i-f*h)/det,(f*g-d*i)/det,(d*h-e*g)/det,0,
          (c*h-b*i)/det,(a*i-c*g)/det,(b*g-a*h)/det,0,
          (b*f-c*e)/det,(c*d-a*f)/det,(a*e-b*d)/det,0,0,0,0,1}};
    const auto t=transform(out,{float(m[12]),float(m[13]),float(m[14])},false);
    out[12]=-t.x;out[13]=-t.y;out[14]=-t.z;
    for(double v:out) if(!std::isfinite(v)) return false;
    return true;
}
bool triangle(Vec3 o,Vec3 d,Vec3 a,Vec3 b,Vec3 c,float limit,float& t) {
    const Vec3 e=b-a,f=c-a,p=cross(d,f);
    const float det=dot(e,p);
    if(std::abs(det)<eps) return false;
    const float inv=1.f/det;
    const Vec3 s=o-a; const float u=dot(s,p)*inv;
    if(u<0 || u>1) return false;
    const Vec3 q=cross(s,e); const float v=dot(d,q)*inv;
    if(v<0 || u+v>1) return false;
    t=dot(f,q)*inv; return t>=0 && t<=limit;
}
template<class B> bool rayBox(Vec3 o,Vec3 d,const B& b,float limit) {
    float lo=0,hi=limit;
    for(int k=0;k<3;++k) {
        const float p=axis(o,k),v=axis(d,k),a=axis(b.lo,k),z=axis(b.hi,k);
        if(std::abs(v)<1.e-12f) { if(p<a || p>z)return false; continue; }
        float t0=(a-p)/v,t1=(z-p)/v; if(t0>t1)std::swap(t0,t1);
        lo=std::max(lo,t0);hi=std::min(hi,t1);if(lo>hi)return false;
    }
    return true;
}
}
int CollisionWorld::build(std::vector<Node>& nodes,std::vector<std::uint32_t>& order,
    const std::vector<Bounds>& boxes,std::size_t first,std::size_t count) {
    if(!count)return -1;
    auto merge=[](Bounds a,const Bounds& b) {
        a.lo={std::min(a.lo.x,b.lo.x),std::min(a.lo.y,b.lo.y),std::min(a.lo.z,b.lo.z)};
        a.hi={std::max(a.hi.x,b.hi.x),std::max(a.hi.y,b.hi.y),std::max(a.hi.z,b.hi.z)};return a;
    };
    Bounds b=boxes[order[first]];
    for(std::size_t j=1;j<count;++j)b=merge(b,boxes[order[first+j]]);
    const int n=int(nodes.size());nodes.push_back({b,-1,-1,first,count});
    if(count<=8)return n;
    const Vec3 span=b.hi-b.lo;
    const int k=span.x>=span.y && span.x>=span.z?0:span.y>=span.z?1:2;
    const auto middle=first+count/2;
    std::nth_element(order.begin()+first,order.begin()+middle,order.begin()+first+count,
        [&](auto a,auto z){return axis(boxes[a].lo,k)+axis(boxes[a].hi,k)<axis(boxes[z].lo,k)+axis(boxes[z].hi,k);});
    const int l=build(nodes,order,boxes,first,middle-first);
    const int r=build(nodes,order,boxes,middle,first+count-middle);
    nodes[n].left=l;nodes[n].right=r;nodes[n].count=0;return n;
}
CollisionWorld::MeshId CollisionWorld::addMesh(const std::vector<Vec3>& vertices,
                                               const std::vector<std::uint32_t>& indices) {
    if(indices.size()%3 || vertices.size()>UINT32_MAX) return invalid;
    for(const auto& v:vertices)
        if(!std::isfinite(v.x)||!std::isfinite(v.y)||!std::isfinite(v.z))return invalid;
    Mesh m;m.vertices=vertices;
    for(std::size_t j=0;j+2<indices.size();j+=3) {
        const auto a=indices[j],b=indices[j+1],c=indices[j+2];
        if(a>=vertices.size()||b>=vertices.size()||c>=vertices.size())continue;
        const Vec3 p=vertices[a],q=vertices[b],r=vertices[c];
        const Vec3 n=cross(q-p,r-p); if(dot(n,n)<1.e-16f)continue;
        m.indices.insert(m.indices.end(),{a,b,c});
        m.bounds.push_back({{std::min({p.x,q.x,r.x}),std::min({p.y,q.y,r.y}),std::min({p.z,q.z,r.z})},
                            {std::max({p.x,q.x,r.x}),std::max({p.y,q.y,r.y}),std::max({p.z,q.z,r.z})}});
    }
    if(m.bounds.empty())return invalid;
    m.order.resize(m.bounds.size());std::iota(m.order.begin(),m.order.end(),0u);
    build(m.nodes,m.order,m.bounds,0,m.order.size());
    meshes_.push_back(std::move(m));return meshes_.size()-1;
}
CollisionWorld::InstanceId CollisionWorld::addInstance(MeshId mesh,const Affine& transform) {
    if(mesh>=meshes_.size())return invalid;
    Instance item{mesh,transform,{}, {},false,false};
    instances_.push_back(item);
    const auto id=instances_.size()-1;
    if(!setTransform(id,transform)){instances_.pop_back();return invalid;}
    topologyDirty_=true;
    return id;
}
bool CollisionWorld::setTransform(InstanceId id,const Affine& m) {
    if(id>=instances_.size())return false;
    auto& inst=instances_[id];Affine inv{};
    if(inst.valid && inst.transform==m)return true;
    if(!inverse(m,inv))return false;
    const auto b=meshes_[inst.mesh].nodes.front().bounds;
    auto finitePoint=[](Vec3 v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);};
    Vec3 p=transform(m,b.lo,true);
    if(!finitePoint(p))return false;
    Bounds bounds{p,p};
    for(int k=1;k<8;++k) {
        p=transform(m,{k&1?b.hi.x:b.lo.x,k&2?b.hi.y:b.lo.y,k&4?b.hi.z:b.lo.z},true);
        if(!finitePoint(p))return false;
        auto& a=bounds;
        a.lo={std::min(a.lo.x,p.x),std::min(a.lo.y,p.y),std::min(a.lo.z,p.z)};
        a.hi={std::max(a.hi.x,p.x),std::max(a.hi.y,p.y),std::max(a.hi.z,p.z)};
    }
    if(!inst.dirty){dirtyInstances_.push_back(id);inst.dirty=true;}
    inst.transform=m;inst.inverse=inv;inst.bounds=bounds;inst.valid=true;
    return true;
}
void CollisionWorld::updateBounds() {
    const auto merge=[](const Bounds& a,const Bounds& b) {
        return Bounds{{std::min(a.lo.x,b.lo.x),std::min(a.lo.y,b.lo.y),std::min(a.lo.z,b.lo.z)},
                      {std::max(a.hi.x,b.hi.x),std::max(a.hi.y,b.hi.y),std::max(a.hi.z,b.hi.z)}};
    };
    if(topologyDirty_) {
        std::vector<Bounds> boxes;boxes.reserve(instances_.size());
        std::vector<std::uint32_t> order;
        for(std::size_t i=0;i<instances_.size();++i) {
            boxes.push_back(instances_[i].bounds);
            if(instances_[i].valid)order.push_back(std::uint32_t(i));
        }
        std::vector<Node> nodes;
        build(nodes,order,boxes,0,order.size());
        std::vector<int> parents(nodes.size(),-1),leaves(instances_.size(),-1);
        for(std::size_t i=0;i<nodes.size();++i) {
            const auto& n=nodes[i];
            if(n.left>=0){parents[n.left]=int(i);parents[n.right]=int(i);}
            else for(std::size_t j=0;j<n.count;++j)leaves[order[n.first+j]]=int(i);
        }
        nodes_.swap(nodes);order_.swap(order);nodeParents_.swap(parents);instanceLeaves_.swap(leaves);
        nodeDirty_.assign(nodes_.size(),0);dirtyNodes_.clear();dirtyNodes_.reserve(nodes_.size());
        topologyDirty_=false;
    } else if(!dirtyInstances_.empty()) {
        const auto refit=[&](int index) {
            auto& n=nodes_[index];
            if(n.left>=0)n.bounds=merge(nodes_[n.left].bounds,nodes_[n.right].bounds);
            else if(n.count) {
                n.bounds=instances_[order_[n.first]].bounds;
                for(std::size_t j=1;j<n.count;++j)n.bounds=merge(n.bounds,instances_[order_[n.first+j]].bounds);
            }
        };
        if(dirtyInstances_.size()>instances_.size()/4) {
            // Dense motion is cheaper as a single bottom-up pass.
            for(std::size_t i=nodes_.size();i>0;--i)refit(int(i-1));
        } else {
            dirtyNodes_.clear();
            for(const auto id:dirtyInstances_) {
                int n=instanceLeaves_[id];
                while(n>=0 && !nodeDirty_[n]) {
                    dirtyNodes_.push_back(n);nodeDirty_[n]=1;n=nodeParents_[n];
                }
            }
            // build() stores children after their parents.
            std::sort(dirtyNodes_.begin(),dirtyNodes_.end(),std::greater<int>());
            for(const int n:dirtyNodes_){refit(n);nodeDirty_[n]=0;}
        }
    }
    for(const auto id:dirtyInstances_)instances_[id].dirty=false;
    dirtyInstances_.clear();
}
RayHit CollisionWorld::raycast(Vec3 origin,Vec3 direction,float limit) const {
    RayHit result{limit,{},false};
    auto finitePoint=[](Vec3 v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);};
    if(nodes_.empty() || !std::isfinite(limit) || !(limit>0) ||
       !finitePoint(origin) || !finitePoint(direction))return result;
    std::vector<int> top{0},local;
    while(!top.empty()) {
        const int ni=top.back();top.pop_back();const auto& n=nodes_[ni];
        if(!rayBox(origin,direction,n.bounds,result.distance))continue;
        if(n.left>=0){top.push_back(n.left);top.push_back(n.right);continue;}
        for(std::size_t j=0;j<n.count;++j) {
            const auto& inst=instances_[order_[n.first+j]];
            if(!inst.valid || !rayBox(origin,direction,inst.bounds,result.distance))continue;
            const auto& mesh=meshes_[inst.mesh];
            const Vec3 o=transform(inst.inverse,origin,true),d=transform(inst.inverse,direction,false);
            local.clear();local.push_back(0);
            while(!local.empty()) {
                const int mi=local.back();local.pop_back();const auto& m=mesh.nodes[mi];
                if(!rayBox(o,d,m.bounds,result.distance))continue;
                if(m.left>=0){local.push_back(m.left);local.push_back(m.right);continue;}
                for(std::size_t k=0;k<m.count;++k) {
                    const auto idx=mesh.order[m.first+k]*3;
                    const auto a=mesh.vertices[mesh.indices[idx]],b=mesh.vertices[mesh.indices[idx+1]],c=mesh.vertices[mesh.indices[idx+2]];
                    float t=0;
                    if(!triangle(o,d,a,b,c,result.distance,t))continue;
                    const auto wa=transform(inst.transform,a,true),wb=transform(inst.transform,b,true),wc=transform(inst.transform,c,true);
                    Vec3 normal=cross(wb-wa,wc-wa);const float len=std::sqrt(dot(normal,normal));
                    if(len<eps)continue;
                    normal=normal*(1.f/len);if(dot(normal,direction)>0)normal=normal*(-1.f);
                    result={t,normal,true};
                }
            }
        }
    }
    return result;
}
}
