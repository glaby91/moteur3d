#pragma once

#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_lumatrace_bvh4.h"
#include <algorithm>
#include <cstdint>
#include <functional>
#include <utility>
#include <cstddef>
#include <vector>

namespace cse::warp::v18backends {
// Both hierarchies retain their topology while instances move. The legacy
// adapter still owns world-space triangles; only affected bounds are refitted.
class SceneRefitIndex {
    std::vector<int> binaryParent_, binaryLeaf_, wideParent_, wideLeaf_;
    std::vector<std::uint32_t> binaryMarks_,wideMarks_;
    std::vector<int> nodes_;
    std::uint32_t epoch_=0;

    static void dirtyNodes(const std::vector<int>& leafForPrimitive,
                           const std::vector<int>& parent,
                           const std::vector<std::pair<int,int>>& ranges,
                           std::vector<std::uint32_t>& marks,std::uint32_t epoch,
                           std::vector<int>& result) {
        result.clear();
        for (const auto& range : ranges) {
            int previousLeaf=-2;
            for (int p=0; p<range.second; ++p) {
                int n=leafForPrimitive[std::size_t(range.first+p)];
                // Adjacent triangles commonly share a leaf. Its ancestors
                // have already been visited for the previous primitive.
                if(n==previousLeaf)continue;
                previousLeaf=n;
                while(n>=0 && marks[std::size_t(n)]!=epoch) {
                    marks[std::size_t(n)]=epoch;
                    result.push_back(n);
                    n=parent[std::size_t(n)];
                }
            }
        }
        // Descending indices visit children before parents. For dense updates,
        // scanning the marks avoids sorting thousands of nodes.
        if(result.size()>parent.size()/8) {
            result.clear();
            for(std::size_t i=parent.size();i>0;--i)
                if(marks[i-1]==epoch)result.push_back(int(i-1));
        } else std::sort(result.begin(),result.end(),std::greater<int>());
    }
public:
    bool initialize(const m3d::Scene& scene,m3d::LumaTraceBvh4& wide) {
        epoch_=0;nodes_.clear();
        binaryParent_.assign(scene.node.size(),-1);
        wideParent_.assign(wide.nodes.size(),-1);
        binaryLeaf_.assign(scene.obj.size(),-1);
        wideLeaf_.assign(scene.obj.size(),-1);
        if(scene.node.empty() || wide.nodes.empty())return false;
        auto fillLeaf=[&](std::vector<int>& leaves,int node,std::size_t first,std::size_t count) {
            if(first>scene.order.size() || count>scene.order.size()-first)return false;
            for(std::size_t j=first;j<first+count;++j) {
                const auto p=scene.order[j];
                if(p>=leaves.size() || leaves[p]!=-1)return false;
                leaves[p]=node;
            }
            return true;
        };
        for(std::size_t i=0;i<scene.node.size();++i) {
            const auto& n=scene.node[i];
            if(n.count>0) {
                if(n.start<0 || !fillLeaf(binaryLeaf_,int(i),std::size_t(n.start),std::size_t(n.count)))return false;
            } else {
                if(n.left<=int(i) || n.right<=int(i) || std::size_t(n.left)>=scene.node.size() ||
                   std::size_t(n.right)>=scene.node.size())return false;
                binaryParent_[std::size_t(n.left)]=int(i);
                binaryParent_[std::size_t(n.right)]=int(i);
            }
        }
        for(std::size_t i=0;i<wide.nodes.size();++i) {
            const auto& n=wide.nodes[i];
            if(!n.childCount) {
                if(!n.primitiveCount || !fillLeaf(wideLeaf_,int(i),n.firstPrimitive,n.primitiveCount))return false;
            } else {
                if(n.childCount>4)return false;
                const std::uint32_t children[]={n.child0,n.child1,n.child2,n.child3};
                for(unsigned j=0;j<n.childCount;++j) {
                    if(children[j]<=i || children[j]>=wide.nodes.size())return false;
                    wideParent_[children[j]]=int(i);
                }
            }
        }
        const bool valid=std::find(binaryLeaf_.begin(),binaryLeaf_.end(),-1)==binaryLeaf_.end() &&
                         std::find(wideLeaf_.begin(),wideLeaf_.end(),-1)==wideLeaf_.end();
        if(valid) {
            binaryMarks_.assign(scene.node.size(),0);
            wideMarks_.assign(wide.nodes.size(),0);
            wide.refitNodeRevisions.assign(wide.nodes.size(),0);
            wide.refitChangedNodes.clear();
            wide.refitChangedNodes.reserve(wide.nodes.size());
        }
        return valid;
    }

    bool refit(m3d::Scene& scene,m3d::LumaTraceBvh4& wide,
               const std::vector<std::pair<int,int>>& ranges) {
        // Reject malformed ranges before touching either hierarchy.
        for(const auto& range:ranges) {
            if(range.first<0 || range.second<0) return false;
            const auto first=std::size_t(range.first),count=std::size_t(range.second);
            if(first>binaryLeaf_.size() || count>binaryLeaf_.size()-first ||
               first>wideLeaf_.size() || count>wideLeaf_.size()-first) return false;
        }
        if(scene.node.size()!=binaryParent_.size() || wide.nodes.size()!=wideParent_.size() ||
           scene.obj.size()!=binaryLeaf_.size() || binaryMarks_.size()!=scene.node.size() ||
           wideMarks_.size()!=wide.nodes.size())return false;
        if(++epoch_==0) {
            std::fill(binaryMarks_.begin(),binaryMarks_.end(),0);
            std::fill(wideMarks_.begin(),wideMarks_.end(),0);
            epoch_=1;
        }
        auto extend=[](m3d::V& lo,m3d::V& hi,m3d::V a,m3d::V b) {
            lo={std::min(lo.x,a.x),std::min(lo.y,a.y),std::min(lo.z,a.z)};
            hi={std::max(hi.x,b.x),std::max(hi.y,b.y),std::max(hi.z,b.z)};
        };
        // A nearly complete contiguous update touches most leaves. Walking
        // primitives to mark ancestors then sorting them costs more than
        // visiting the already topologically ordered nodes directly.
        const bool dense = ranges.size()==1 && !binaryLeaf_.empty() &&
            std::size_t(ranges[0].second) >= binaryLeaf_.size()-binaryLeaf_.size()/8;
        const auto updateBinary=[&](int index) {
            auto& n=scene.node[std::size_t(index)];
            m3d::V lo{m3d::INF,m3d::INF,m3d::INF},hi{-m3d::INF,-m3d::INF,-m3d::INF};
            if(n.count>0) {
                for(int j=0;j<n.count;++j) {
                    const auto& p=scene.obj[scene.order[std::size_t(n.start+j)]];
                    extend(lo,hi,p.mn,p.mx);
                }
            } else {
                const auto& a=scene.node[std::size_t(n.left)];
                const auto& b=scene.node[std::size_t(n.right)];
                extend(lo,hi,a.mn,a.mx);extend(lo,hi,b.mn,b.mx);
            }
            n.mn=lo;n.mx=hi;
        };
        if(dense) {
            for(std::size_t i=scene.node.size();i>0;--i)updateBinary(int(i-1));
        } else {
            dirtyNodes(binaryLeaf_,binaryParent_,ranges,binaryMarks_,epoch_,nodes_);
            for(int index:nodes_)updateBinary(index);
        }
        const uint64_t revision=scene.gpuGeometryRevision+1;
        const bool track=revision!=0 && wide.refitNodeRevisions.size()==wide.nodes.size() &&
            wide.refitChangedNodes.capacity()>=wide.nodes.size();
        if(!track) {
            // An untracked hierarchy always uses the complete GPU upload.
            wide.refitNodeRevisions.clear();
            wide.refitChangedNodes.clear();
        }
        const auto updateWide=[&](int index) {
            auto& n=wide.nodes[std::size_t(index)];
            m3d::V lo{m3d::INF,m3d::INF,m3d::INF},hi{-m3d::INF,-m3d::INF,-m3d::INF};
            if(!n.childCount) {
                for(std::uint32_t j=0;j<n.primitiveCount;++j) {
                    const auto& p=scene.obj[scene.order[n.firstPrimitive+j]];
                    extend(lo,hi,p.mn,p.mx);
                }
            } else {
                const std::uint32_t children[]={n.child0,n.child1,n.child2,n.child3};
                for(unsigned j=0;j<n.childCount;++j) {
                    const auto& c=wide.nodes[children[j]];
                    extend(lo,hi,{c.minX,c.minY,c.minZ},{c.maxX,c.maxY,c.maxZ});
                }
            }
            n.minX=lo.x;n.minY=lo.y;n.minZ=lo.z;
            n.maxX=hi.x;n.maxY=hi.y;n.maxZ=hi.z;
            if(track) {
                auto& last=wide.refitNodeRevisions[std::size_t(index)];
                if(!last)wide.refitChangedNodes.push_back(uint32_t(index));
                last=revision;
            }
        };
        if(dense) {
            for(std::size_t i=wide.nodes.size();i>0;--i)updateWide(int(i-1));
        } else {
            dirtyNodes(wideLeaf_,wideParent_,ranges,wideMarks_,epoch_,nodes_);
            for(int index:nodes_)updateWide(index);
        }
        return true;
    }
};
}
