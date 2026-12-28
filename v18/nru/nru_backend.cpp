#include "nru_render.h"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

using namespace cse::warp::nru;
namespace {
struct Backend {};
struct Scene {
    Bank bank;
    std::vector<Instance> items;
    std::unordered_map<uint64_t,size_t> indices;
    uint64_t resources=0, transforms=0;
};
void message(char* out,uint32_t cap,const std::string& text) {
    if(!out || !cap) return;
    auto n=std::min<size_t>(cap-1,text.size());std::memcpy(out,text.data(),n);out[n]=0;
}
const CseWarpBackendInfoV1 info={sizeof(info),CSE_WARP_BACKEND_ABI_MAJOR,CSE_WARP_BACKEND_ABI_MINOR,
    0,CSE_WARP_CAP_OBJECT_COMPOSITION|CSE_WARP_CAP_TRANSFORMS|CSE_WARP_CAP_PIXEL_READBACK|
    CSE_WARP_CAP_LOCAL_LIGHTS,"nru","18.019/nru-reference-" CSE_WARP_NRU_REVISION,0,0,nullptr};
const CseWarpBackendInfoV1* CSE_WARP_BACKEND_CALL getInfo(){return &info;}
CseWarpBackendStatus CSE_WARP_BACKEND_CALL create(void** out,char* msg,uint32_t cap) {
    if(!out) return CSE_WARP_BACKEND_INVALID_ARGUMENT;
    *out=nullptr;
    try {*out=new Backend;return CSE_WARP_BACKEND_OK;}
    catch(...) {message(msg,cap,"NRU allocation failed");return CSE_WARP_BACKEND_OUT_OF_MEMORY;}
}
void CSE_WARP_BACKEND_CALL destroy(void* p){delete static_cast<Backend*>(p);}
CseWarpBackendStatus CSE_WARP_BACKEND_CALL createScene(void* backend,const CseWarpSceneDescV1* desc,
    void** out,char* msg,uint32_t cap) {
    if(out) *out=nullptr;
    if(!backend || !desc || !out || desc->struct_size<sizeof(*desc) ||
       (desc->draw_item_count && !desc->draw_items)) return CSE_WARP_BACKEND_INVALID_ARGUMENT;
    try {
        const char* path=std::getenv("CSE_WARP_NRU_BANK");
        if(!path || !*path) {message(msg,cap,"NRU requires CSE_WARP_NRU_BANK");return CSE_WARP_BACKEND_UNSUPPORTED;}
        auto s=std::make_unique<Scene>();std::string error;
        if(!loadBank(path,s->bank,error)) {message(msg,cap,error);return CSE_WARP_BACKEND_UNSUPPORTED;}
        s->resources=desc->resource_revision;s->transforms=desc->transform_revision;
        s->items.reserve(desc->draw_item_count);
        for(uint32_t k=0;k<desc->draw_item_count;++k) {
            const auto& d=desc->draw_items[k];auto binding=s->bank.bindings.find(d.item_id);
            if(binding==s->bank.bindings.end()) {message(msg,cap,"NRU bank has no binding for item "+std::to_string(d.item_id));return CSE_WARP_BACKEND_UNSUPPORTED;}
            Instance i;i.id=d.item_id;i.master=binding->second.master;i.meshFromMaster=binding->second.meshFromMaster;
            if(!setTransform(i,d.world_from_local) || !s->indices.emplace(i.id,s->items.size()).second) {
                message(msg,cap,"Invalid or duplicate NRU draw item");return CSE_WARP_BACKEND_INVALID_ARGUMENT;
            }
            s->items.push_back(i);
        }
        *out=s.release();return CSE_WARP_BACKEND_OK;
    } catch(...) {message(msg,cap,"NRU scene preparation failed");return CSE_WARP_BACKEND_FAILURE;}
}
CseWarpBackendStatus CSE_WARP_BACKEND_CALL updateScene(void* backend,void* raw,const CseWarpSceneDeltaV1* d,
    char* msg,uint32_t cap) {
    auto* s=static_cast<Scene*>(raw);
    if(!backend || !s || !d || d->struct_size<sizeof(*d) || (d->transform_count && !d->transforms))
        return CSE_WARP_BACKEND_INVALID_ARGUMENT;
    if(d->resource_revision!=s->resources || d->transform_revision<=s->transforms) {
        message(msg,cap,"NRU scene revision mismatch");return CSE_WARP_BACKEND_UNSUPPORTED;
    }
    try {
        // Commit only after every update has been validated.
        std::vector<std::pair<size_t,Instance>> changes;changes.reserve(d->transform_count);
        for(uint32_t k=0;k<d->transform_count;++k) {
            auto pos=s->indices.find(d->transforms[k].item_id);
            if(pos==s->indices.end()) return CSE_WARP_BACKEND_INVALID_ARGUMENT;
            Instance i=s->items[pos->second];
            if(!setTransform(i,d->transforms[k].world_from_local)) return CSE_WARP_BACKEND_INVALID_ARGUMENT;
            changes.emplace_back(pos->second,i);
        }
        for(const auto& change:changes) s->items[change.first]=change.second;
        s->transforms=d->transform_revision;return CSE_WARP_BACKEND_OK;
    } catch(...) {message(msg,cap,"NRU transform update failed");return CSE_WARP_BACKEND_FAILURE;}
}
void CSE_WARP_BACKEND_CALL destroyScene(void*,void* p){delete static_cast<Scene*>(p);}
CseWarpBackendStatus CSE_WARP_BACKEND_CALL render(void* backend,void* raw,const CseWarpFrameV1* f,
    CseWarpOutputV1* o,CseWarpFrameResultV1* r) {
    if(!r || r->struct_size<sizeof(*r)) return CSE_WARP_BACKEND_INVALID_ARGUMENT;
    r->status=CSE_WARP_BACKEND_INVALID_ARGUMENT;r->flags=0;r->draw_calls=0;
    r->triangles_submitted=0;r->triangles_skipped=0;r->rays_traced=0;r->gpu_timing_available=0;
    r->cpu_milliseconds=0;r->gpu_milliseconds=0;r->backend_metrics_bytes_written=0;
    if(!backend || !raw || !f || !o || f->struct_size<sizeof(*f) || o->struct_size<sizeof(*o))
        return r->status;
    r->frame_id=f->frame_id;
    try {
        r->status=compose(static_cast<Scene*>(raw)->bank,static_cast<Scene*>(raw)->items,*f,*o,*r);
        if(r->status==CSE_WARP_BACKEND_OK) {
            if(f->flags&(CSE_WARP_FRAME_SHADOWS|CSE_WARP_FRAME_REFLECTIONS|CSE_WARP_FRAME_EDGE_AA|
                         CSE_WARP_FRAME_DENOISE|CSE_WARP_FRAME_PROGRESSIVE)) r->flags|=CSE_WARP_RESULT_FEATURE_FALLBACK;
            message(r->message,r->message_capacity,"NRU CPU reference: point composition, approximate lighting");
        } else message(r->message,r->message_capacity,"NRU reference composition failed");
        return r->status;
    } catch(...) {r->status=CSE_WARP_BACKEND_FAILURE;message(r->message,r->message_capacity,"NRU composition failed");return r->status;}
}
const CseWarpBackendApiV1 api={sizeof(api),CSE_WARP_BACKEND_ABI_MAJOR,CSE_WARP_BACKEND_ABI_MINOR,0,
    getInfo,create,destroy,createScene,updateScene,destroyScene,render};
}
extern "C" CSE_WARP_BACKEND_EXPORT const CseWarpBackendApiV1* CSE_WARP_BACKEND_CALL
cse_warp_backend_query(uint32_t major,uint32_t minor) {
    return major==CSE_WARP_BACKEND_ABI_MAJOR && minor<=CSE_WARP_BACKEND_ABI_MINOR?&api:nullptr;
}
