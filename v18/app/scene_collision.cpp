#include "scene_collision.h"
#include <algorithm>
#include <unordered_map>

namespace cse::warp::viewer {
namespace {
bool has(const std::vector<std::string>& values,const char* tag) {
    return std::find(values.begin(),values.end(),tag)!=values.end();
}
bool collidable(const scene::Runtime& runtime,const scene::DrawItem& item) {
    const auto& scene=runtime.scene();
    const auto instance=scene.instances.find(item.instanceId);
    if(instance==scene.instances.end())return false;
    const auto asset=scene.assets.find(instance->second.asset);
    if(asset==scene.assets.end())return false;
    const auto part=std::find_if(asset->second.parts.begin(),asset->second.parts.end(),
        [&](const auto& p){return p.id==item.partId;});
    if(has(instance->second.semantic,"warp.collision.none") || has(asset->second.semantic,"warp.collision.none") ||
       (part!=asset->second.parts.end() && has(part->semantic,"warp.collision.none"))) return false;
    if(has(instance->second.semantic,"warp.collision.solid") || has(asset->second.semantic,"warp.collision.solid") ||
       (part!=asset->second.parts.end() && has(part->semantic,"warp.collision.solid")))return true;
    return item.material && item.material->alphaMode!=scene::AlphaMode::Blend && item.material->transmission<.5f;
}
}
bool SceneCollision::synchronize(std::string& error) {
    error.clear();
    if(!runtime_){error="Scène absente";return false;}
    if(!runtime_->applyPendingTransforms(error))return false;
    if(initialized_ && revision_==runtime_->revision())return true;
    const auto& draws=runtime_->drawItems();
    if(!initialized_) {
        std::unordered_map<const scene::MeshResource*,physics::CollisionWorld::MeshId> meshes;
        for(std::size_t i=0;i<draws.size();++i) {
            const auto& item=draws[i];
            if(!item.mesh || !collidable(*runtime_,item))continue;
            auto found=meshes.find(item.mesh);
            if(found==meshes.end()) {
                std::vector<physics::Vec3> vertices;vertices.reserve(item.mesh->vertices.size());
                for(const auto& v:item.mesh->vertices)vertices.push_back({v.position[0],v.position[1],v.position[2]});
                const auto id=world_.addMesh(vertices,item.mesh->indices);
                found=meshes.emplace(item.mesh,id).first;
            }
            if(found->second==physics::CollisionWorld::invalid)continue;
            const auto id=world_.addInstance(found->second,item.worldTransform.values);
            if(id!=physics::CollisionWorld::invalid)placements_.push_back({i,id,item.worldTransform});
        }
        if(placements_.empty()){error="Aucune géométrie de collision utilisable";return false;}
        world_.updateBounds();initialized_=true;
    } else {
        bool changed=false;
        for(auto& p:placements_) {
            if(p.drawIndex>=draws.size()){error="Liste des objets modifiée";return false;}
            const auto& matrix=draws[p.drawIndex].worldTransform;
            if(matrix.values==p.matrix.values)continue;
            if(!world_.setTransform(p.id,matrix.values)){error="Transformation de collision invalide";return false;}
            p.matrix=matrix;changed=true;
        }
        if(changed)world_.updateBounds();
    }
    revision_=runtime_->revision();return true;
}
}
