#pragma once
#include "m3d_lumatrace_cpu.h"
#include <array>
#include <cstdint>
#include <vector>

namespace m3d::lumatrace2 {
// Read-only check for the existing shader's top<60 push condition.
// Traverse in exactly the shader's LIFO child order with every box accepted.
// A pruned traversal of a proper tree cannot require more pending nodes.
inline bool checkTraversalCapacity(const LumaTraceBvh4& bvh,const LumaTraceCpuScene& cpu){
    constexpr size_t capacity=60;
    if(bvh.nodes.empty()||bvh.primitiveCount!=cpu.primitiveOrder.size())return false;
    for(uint32_t id:cpu.primitiveOrder)if(id!=0xffffffffu&&id>=cpu.triangleCount)return false;
    std::array<uint32_t,capacity> stack{};
    std::vector<uint8_t> seen(bvh.nodes.size(),0);
    size_t top=1,visited=0;
    while(top){
        const uint32_t id=stack[--top];
        if(id>=bvh.nodes.size()||seen[id])return false;
        seen[id]=1;++visited;
        const auto& n=bvh.nodes[id];
        if(n.primitiveCount){
            if(n.childCount!=0||uint64_t(n.firstPrimitive)+n.primitiveCount>cpu.primitiveOrder.size())return false;
        }else{
            if(n.childCount<2||n.childCount>4||n.childCount>capacity-top)return false;
            const uint32_t children[4]={n.child0,n.child1,n.child2,n.child3};
            for(uint32_t k=0;k<n.childCount;++k)stack[top++]=children[k];
        }
    }
    return visited==bvh.nodes.size();
}
} // namespace m3d::lumatrace2
