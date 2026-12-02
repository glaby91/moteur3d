#pragma once
#include <cstddef>
#include <cstdint>
namespace m3d::scene_resource_policy {
struct SceneKey {
    const void* objects=nullptr;
    std::size_t count=0;
    std::uint64_t identity=0,revision=0;
};
inline bool sameImmutableScene(const SceneKey& a,const SceneKey& b) noexcept {
    return a.objects==b.objects&&a.count==b.count&&a.identity!=0&&
        a.identity==b.identity&&a.revision==b.revision;
}
struct TextureReuse {bool color=false,all=false;};
inline TextureReuse textureReuse(bool sameScene,bool complete,bool disabled,bool oldCompact,bool newCompact) noexcept {
    const bool color=sameScene&&complete&&!disabled;
    return {color,color&&oldCompact==newCompact};
}
} // namespace m3d::scene_resource_policy
