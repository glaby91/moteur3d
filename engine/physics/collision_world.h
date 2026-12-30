#pragma once
#include "physics_core.h"
#include <array>
#include <cstdint>
#include <limits>
#include <vector>

namespace cse::warp::physics {
// Column-major affine matrix, matching the scene placement convention.
using Affine = std::array<double,16>;
struct RayHit { float distance=0; Vec3 normal{}; bool hit=false; };
class CollisionWorld final {
public:
    using MeshId=std::size_t;
    using InstanceId=std::size_t;
    static constexpr std::size_t invalid=std::numeric_limits<std::size_t>::max();
    MeshId addMesh(const std::vector<Vec3>& vertices,const std::vector<std::uint32_t>& indices);
    InstanceId addInstance(MeshId mesh,const Affine& transform);
    bool setTransform(InstanceId instance,const Affine& transform);
    // Call once after adding instances, then after a batch of transform changes.
    void updateBounds();
    RayHit raycast(Vec3 origin,Vec3 direction,float maxDistance) const;
private:
    struct Bounds { Vec3 lo{},hi{}; };
    struct Node { Bounds bounds; int left=-1,right=-1; std::size_t first=0,count=0; };
    struct Mesh { std::vector<Vec3> vertices; std::vector<std::uint32_t> indices,order;
        std::vector<Bounds> bounds; std::vector<Node> nodes; };
    struct Instance { MeshId mesh; Affine transform,inverse; Bounds bounds; bool valid=false,dirty=false; };
    std::vector<Mesh> meshes_;
    std::vector<Instance> instances_;
    std::vector<std::uint32_t> order_;
    std::vector<Node> nodes_;
    // Top-level BVH links for refitting only the paths touched by moved instances.
    std::vector<int> nodeParents_,instanceLeaves_,dirtyNodes_;
    std::vector<std::uint8_t> nodeDirty_;
    std::vector<std::size_t> dirtyInstances_;
    bool topologyDirty_=true;
    static int build(std::vector<Node>&,std::vector<std::uint32_t>&,
                     const std::vector<Bounds>&,std::size_t,std::size_t);
};
}
