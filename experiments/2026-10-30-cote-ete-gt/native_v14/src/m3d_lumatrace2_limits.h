#pragma once
#include "m3d_lumatrace2_policy.h"
#include <cstdint>
#include <cstdlib>
namespace m3d::lumatrace2 {
constexpr uint64_t MiB=1024ull*1024ull;
constexpr uint64_t maxResourceBytes=128ull*MiB;
constexpr uint64_t cpuPlanLimit=256ull*MiB;
constexpr uint64_t unknownGpuLimit=32ull*MiB;
constexpr uint64_t maxGpuPlan=128ull*MiB;
constexpr uint64_t maxSlots=uint64_t(maxTriangles)*3u;
static_assert(maxSlots*16u<0xffffffffull);
static_assert(maxSlots*4u<0xffffffffull);
static_assert(uint64_t(maxTriangles)*3u*36u<0xffffffffull);
static_assert((uint64_t(maxTriangles-1u)<<2u)+2u<0xffffffffull);
constexpr uint64_t gpuBytes(uint64_t t,uint64_t c,uint64_t s){
    return t*4u+c*sizeof(RasterState)+s*20u+uint64_t(budget)*sizeof(Work);
}
// Conservative payload ceiling: includes temporary union-find+dense tables,
// full sample reserve, worst-case job/fade queues, candidate/alias arrays,
// traversal validation scratch, and 2 MiB of small bookkeeping/headroom.
// Allocator/driver overhead and the existing engine are separate.
constexpr uint64_t cpuBytes(uint64_t t,uint64_t c,uint64_t s,uint64_t nodes){
    return t*4u+c*(sizeof(Candidate)+sizeof(RasterState)+sizeof(uint32_t))+s*27u+nodes+
        uint64_t(budget)*sizeof(Work)+2u*MiB;
}
constexpr bool gpuFits(uint64_t t,uint64_t c,uint64_t s,uint64_t cap){
    return t<=maxTriangles&&c<=t&&s<=c*3u&&s>0&&
        s*16u<=maxResourceBytes&&c*sizeof(RasterState)<=maxResourceBytes&&
        t*4u<=maxResourceBytes&&s*4u<=maxResourceBytes&&gpuBytes(t,c,s)<=cap;
}
constexpr uint64_t gpuCap(uint64_t available){return available/4u<maxGpuPlan?available/4u:maxGpuPlan;}
inline uint32_t parseWorkBudget(const char* raw) noexcept {
    if(!raw)return defaultBudget;
    char* end=nullptr;
    const long parsed=std::strtol(raw,&end,10);
    return end!=raw&&end&&*end=='\0'&&parsed>=64&&parsed<=long(budget)
        ?uint32_t(parsed):defaultBudget;
}
inline bool safePosition(V v){
    // Limit only the optional extension; protects float32 subtraction,
    // cross products, squared barycentric denominators and edge comparisons.
    constexpr float bound=1.e6f;
    return finitePosition(v)&&std::abs(v.x)<=bound&&std::abs(v.y)<=bound&&std::abs(v.z)<=bound;
}
inline bool safeNormalValue(V v){
    return finitePosition(v)&&std::abs(v.x)<=2.f&&std::abs(v.y)<=2.f&&std::abs(v.z)<=2.f&&dot(v,v)>1.e-12f;
}
} // namespace m3d::lumatrace2
