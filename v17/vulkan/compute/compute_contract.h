#pragma once
#include <cstdint>
#include <cstddef>
namespace m3d::vkcompute {
struct alignas(16) Node { float lo[3]; uint32_t left; float hi[3]; uint32_t right; uint32_t first,count,pad0,pad1; };
struct alignas(16) Triangle { float p0[3]; uint32_t material; float p1[3]; uint32_t pad0; float p2[3]; uint32_t pad1; };
struct alignas(16) Ray { float origin[3]; float limit; float direction[3]; uint32_t skipPrimitive; };
struct alignas(16) Hit { float t,u,v; uint32_t primitive; uint32_t status,pad0,pad1,pad2; };
struct alignas(16) Params { uint32_t rayCount,nodeCount,triangleCount,rootIndex; uint32_t maxTraversal,shadowOnly,materialCount,pad; float nearPlane,farPlane,pad0,pad1; };
static_assert(sizeof(Node)==48 && offsetof(Node,first)==32);
static_assert(sizeof(Triangle)==48 && offsetof(Triangle,p2)==32);
static_assert(sizeof(Ray)==32 && offsetof(Ray,direction)==16);
static_assert(sizeof(Hit)==32 && offsetof(Hit,status)==16);
static_assert(sizeof(Params)==48 && offsetof(Params,nearPlane)==32);
enum Binding : uint32_t { Nodes=0,Triangles=1,PrimitiveOrder=2,Rays=3,Hits=4,Materials=5 };
struct alignas(16) Material { float transmission; float pad[3]; };
static_assert(sizeof(Material)==16);
}
