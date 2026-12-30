#include "backend_host.h"
#include "presentation_policy.h"
#include "rain_overlay.h"
#include "../../engine/render/function_profile.h"


#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QVector3D>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <unordered_map>
#include <vector>

namespace cse::warp::viewer {
namespace {
uint64_t stableId(const std::string& value) {
    uint64_t hash = UINT64_C(14695981039346656037);
    for (unsigned char c : value) { hash ^= c; hash *= UINT64_C(1099511628211); }
    return hash ? hash : 1;
}
void copyVector(float* out, scene::Vec3 v) { out[0]=float(v.x); out[1]=float(v.y); out[2]=float(v.z); }
void copyColor(float* out, render::LightColor c) { out[0]=float(c.red); out[1]=float(c.green); out[2]=float(c.blue); }
QString modulePath(const QString& id) {
    return QDir(QCoreApplication::applicationDirPath()).filePath("backends/" + id);
}
// Spatial AA may call the backend several times for one displayed image.
// Sum disjoint CPU spans across passes and keep GPU data only when all
// passes supplied the same set of timestamped stages.
void mergeFunctionProfile(QJsonObject& total,const QJsonObject& next) {
    if(total.isEmpty()) { total=next; return; }
    if(next.isEmpty()) { total={}; return; }
    total.insert("wall_ms",total.value("wall_ms").toDouble()+next.value("wall_ms").toDouble());
    total.insert("unscoped_ms",total.value("unscoped_ms").toDouble()+next.value("unscoped_ms").toDouble());
    for(const QString key: {QStringLiteral("main"),QStringLiteral("workers"),QStringLiteral("gpu")}) {
        const auto a=total.value(key).toArray(), b=next.value(key).toArray();
        if(key=="gpu" && a.size()!=b.size()) { total.insert(key,QJsonArray{}); continue; }
        std::map<QString,QJsonObject> rows;
        for(const auto& v:a) { auto o=v.toObject(); rows[o.value("name").toString()]=o; }
        bool mismatch=false;
        for(const auto& v:b) {
            const auto o=v.toObject(); const auto name=o.value("name").toString();
            if(key=="gpu" && !rows.count(name)) { mismatch=true; break; }
            auto& dst=rows[name]; dst.insert("name",name);
            for(auto it=o.begin();it!=o.end();++it) {
                if(it.key()=="name")continue;
                const double old=dst.value(it.key()).toDouble(), value=it.value().toDouble();
                dst.insert(it.key(),it.key()=="max_ms" ? std::max(old,value) : old+value);
            }
        }
        QJsonArray merged;
        if(!mismatch)for(const auto& row:rows)merged.append(row.second);
        total.insert(key,merged);
    }
}
}

struct BackendHost::Snapshot {
    render::SceneDrawView view;
    std::vector<std::vector<CseWarpMeshVertexV1>> vertices;
    std::vector<CseWarpMeshV1> meshes;
    std::vector<CseWarpTextureV1> textures;
    std::vector<CseWarpMaterialV1> materials;
    std::vector<std::string> materialProperties,drawProperties;
    std::vector<scene::ZEscargotPolicy> drawPolicies;
    std::vector<CseWarpDrawItemV1> draws;
    std::vector<std::vector<const char*>> semantics;
    std::vector<float> shadowFocus;
    uint64_t resourceRevision = 0;
};

namespace {
bool sameShadowFocus(const std::vector<float>& stored,const std::vector<scene::Vec3>& requested) {
    const size_t count=std::min<size_t>(requested.size(),64);
    if(stored.size()!=count*3)return false;
    for(size_t i=0;i<count;++i) {
        const auto& p=requested[i];
        if(stored[3*i]!=float(p.x) || stored[3*i+1]!=float(p.y) || stored[3*i+2]!=float(p.z))return false;
    }
    return true;
}
}

BackendHost::BackendHost(bool software,CseWarpProgressV1 progress) : software_(software),progress_(progress) {}
BackendHost::~BackendHost() { close(); }
void BackendHost::close() {
    presenter_.reset();
    forceReadback_=false;
    nativePresented_=false;
    if (api_ && scene_) api_->destroy_scene(instance_, scene_);
    scene_ = nullptr;
    if (api_ && instance_) api_->destroy(instance_);
    instance_ = nullptr;
    api_ = nullptr;
    snapshot_.reset();
    library_.unload();
    id_.clear();
}

bool BackendHost::select(const QString& id, QString& error) {
    cse::warp::profile::Activity timing(cse::warp::profile::ActivityId::BackendSelect);
    error.clear();
    if (id == id_ && api_) return true;
    close();
    library_.setFileName(modulePath(id));
    if (!library_.load()) { error = library_.errorString(); return false; }
    const auto query = reinterpret_cast<CseWarpBackendQueryV1>(library_.resolve("cse_warp_backend_query"));
    api_ = query ? query(CSE_WARP_BACKEND_ABI_MAJOR, CSE_WARP_BACKEND_ABI_MINOR) : nullptr;
    if (!api_ || api_->struct_size < sizeof(CseWarpBackendApiV1) || !api_->get_info || !api_->create ||
        !api_->create_scene || !api_->destroy_scene || !api_->destroy || !api_->render) {
        error = QStringLiteral("DLL incompatible avec le contrat V18"); close(); return false;
    }
    const auto* info = api_->get_info();
    if (!info || !info->backend_id || id != QString::fromUtf8(info->backend_id)) {
        error = QStringLiteral("Identifiant de backend inattendu"); close(); return false;
    }
    if (software_) qputenv("M3D_V16_FORCE_WARP", "1");
    char message[2048]{};
    if (api_->create(&instance_, message, sizeof(message)) != CSE_WARP_BACKEND_OK) {
        error = QString::fromUtf8(message); close(); return false;
    }
    id_ = id;
    return true;
}

bool BackendHost::prepare(const render::SceneDrawView& view, const std::vector<scene::Vec3>& shadowFocus, QString& error) {
    cse::warp::profile::Activity timing(cse::warp::profile::ActivityId::BackendPrepare);
    const bool sameFocus=snapshot_ && sameShadowFocus(snapshot_->shadowFocus,shadowFocus);
    if (sameFocus && snapshot_->view.owner == view.owner &&
        snapshot_->view.resources == view.resources && snapshot_->view.sceneGeneration==view.sceneGeneration &&
        snapshot_->view.transformRevision == view.transformRevision)
        return true;
    const bool compatible=sameFocus && scene_ && api_->update_scene &&
        snapshot_->view.owner==view.owner && snapshot_->view.resources==view.resources &&
        snapshot_->view.sceneGeneration==view.sceneGeneration && snapshot_->draws.size()==view.itemCount && view.items &&
        snapshot_->drawPolicies.size()==view.itemCount;
    if(compatible) {
        const bool incremental=view.changedIndices &&
            snapshot_->view.transformRevision>=view.changeBaseRevision &&
            snapshot_->view.transformRevision<=view.transformRevision;
        const size_t candidateCount=incremental ? view.changedIndices->size() : view.itemCount;
        bool samePolicies=true;
        std::vector<CseWarpTransformUpdateV1> changes;
        std::vector<size_t> changedDraws;
        for(size_t candidate=0;candidate<candidateCount;++candidate) {
            const size_t i=incremental ? (*view.changedIndices)[candidate] : candidate;
            if(i>=view.itemCount || snapshot_->drawPolicies[i]!=view.items[i].zEscargotPolicy) {
                samePolicies=false;break;
            }
            const auto& item=view.items[i]; const auto& draw=snapshot_->draws[i];
            float world[16];
            for(size_t k=0;k<16;++k)world[k]=float(item.worldTransform.values[k]);
            if(std::memcmp(world,draw.world_from_local,sizeof(world))!=0) {
                CseWarpTransformUpdateV1 update{};update.item_id=draw.item_id;
                std::copy_n(world,16,update.world_from_local);
                changes.push_back(update);changedDraws.push_back(i);
            }
        }
        if(samePolicies) {
            CseWarpSceneDeltaV1 delta{};delta.struct_size=sizeof(delta);
            delta.resource_revision=snapshot_->resourceRevision;delta.transform_revision=view.transformRevision;
            delta.transform_count=uint32_t(changes.size());delta.transforms=changes.data();
            char message[2048]{};
            if(api_->update_scene(instance_,scene_,&delta,message,sizeof(message))==CSE_WARP_BACKEND_OK) {
                for(size_t n=0;n<changes.size();++n)
                    std::copy_n(changes[n].world_from_local,16,snapshot_->draws[changedDraws[n]].world_from_local);
                snapshot_->view=view;
                snapshot_->view.items=nullptr;snapshot_->view.changedIndices=nullptr;
                return true;
            }
        }
    }
    // A changed resource catalog or unsupported delta requires a new snapshot.
    if (scene_) api_->destroy_scene(instance_, scene_);
    scene_ = nullptr;
    snapshot_.reset();
    if (!view.owner || !view.resources || !view.items || !view.itemCount || view.itemCount > UINT32_MAX) {
        error = QStringLiteral("Scène V18 vide ou invalide"); return false;
    }
    auto s = std::make_unique<Snapshot>();
    s->view = view;
    s->view.items=nullptr;s->view.changedIndices=nullptr;
    s->resourceRevision = uint64_t(reinterpret_cast<uintptr_t>(view.resources.get()));
    std::unordered_map<const scene::MeshResource*, uint32_t> meshIds;
    std::unordered_map<const scene::MaterialResource*, uint32_t> materialIds;
    std::unordered_map<std::string, uint32_t> textureIds;
    auto texture = [&](const std::string& id) -> uint32_t {
        if (id.empty()) return CSE_WARP_BACKEND_NO_INDEX;
        auto existing = textureIds.find(id);
        if (existing != textureIds.end()) return existing->second;
        const auto* t = view.resources->texture(id);
        if (!t || s->textures.size() >= UINT32_MAX) return CSE_WARP_BACKEND_NO_INDEX;
        const uint32_t index = uint32_t(s->textures.size());
        CseWarpTextureV1 out{};
        out.struct_size = sizeof(out); out.mime_type = t->mimeType.c_str(); out.resource_id = t->id.c_str();
        out.encoded_bytes = t->encodedData.data(); out.byte_count = t->encodedData.size();
        s->textures.push_back(out); textureIds.emplace(id, index); return index;
    };
    s->draws.reserve(view.itemCount); s->semantics.reserve(view.itemCount);
    s->materialProperties.reserve(view.itemCount);
    s->drawProperties.reserve(view.itemCount);
    s->drawPolicies.reserve(view.itemCount);
    for (size_t i = 0; i < view.itemCount; ++i) {
        const auto& item = view.items[i];
        if (!item.mesh || !item.material) { error = QStringLiteral("Ressource de scène introuvable"); return false; }
        auto [meshIt, newMesh] = meshIds.emplace(item.mesh, uint32_t(s->meshes.size()));
        if (newMesh) {
            const auto& mesh = *item.mesh;
            if (mesh.vertices.size() > UINT32_MAX || mesh.indices.size() > UINT32_MAX) {
                error = QStringLiteral("Maillage trop grand"); return false;
            }
            s->vertices.emplace_back();
            auto& vertices = s->vertices.back(); vertices.reserve(mesh.vertices.size());
            for (const auto& v : mesh.vertices) {
                CseWarpMeshVertexV1 out{};
                std::copy(v.position.begin(), v.position.end(), out.position);
                std::copy(v.normal.begin(), v.normal.end(), out.normal);
                std::copy(v.uv.begin(), v.uv.end(), out.uv); vertices.push_back(out);
            }
            CseWarpMeshV1 out{}; out.struct_size = sizeof(out);
            out.vertex_count = uint32_t(vertices.size()); out.index_count = uint32_t(mesh.indices.size());
            out.vertices = vertices.data(); out.indices = mesh.indices.data(); s->meshes.push_back(out);
        }
        auto [matIt, newMat] = materialIds.emplace(item.material, uint32_t(s->materials.size()));
        if (newMat) {
            const auto& m = *item.material;
            CseWarpMaterialV1 out{}; out.struct_size = sizeof(out);
            out.base_color_texture = texture(m.baseColorTexture); out.normal_texture = texture(m.normalTexture);
            out.metallic_roughness_texture = texture(m.metallicRoughnessTexture); out.emission_texture = texture(m.emissionTexture);
            out.flags = (m.opticalMirror ? CSE_WARP_MATERIAL_OPTICAL_MIRROR : 0) |
                        (m.doubleSided ? CSE_WARP_MATERIAL_DOUBLE_SIDED : 0);
            out.alpha_mode = m.alphaMode == scene::AlphaMode::Mask ? CSE_WARP_ALPHA_MASK :
                m.alphaMode == scene::AlphaMode::Blend ? CSE_WARP_ALPHA_BLEND : CSE_WARP_ALPHA_OPAQUE;
            std::copy(m.baseColor.begin(), m.baseColor.end(), out.base_color);
            std::copy(m.emissionColor.begin(), m.emissionColor.end(), out.emission_color);
            out.emission_intensity=float(m.emissionIntensity); out.metallic=float(m.metallic); out.roughness=float(m.roughness);
            out.transmission=float(m.transmission); out.refractive_index=float(m.refractiveIndex);
            out.alpha_cutoff=float(m.alphaCutoff);
            auto properties=QJsonDocument::fromJson(QByteArray::fromStdString(m.sourcePropertiesJson)).object();
            properties.insert("resourceId",QString::fromStdString(m.id));
            s->materialProperties.push_back(QJsonDocument(properties).toJson(QJsonDocument::Compact).toStdString());
            out.source_properties_json=s->materialProperties.back().c_str();
            s->materials.push_back(out);
        }
        CseWarpDrawItemV1 out{};
        out.item_id = stableId(item.instanceId + '\0' + item.partId); out.object_id = stableId(item.instanceId);
        out.mesh_index=meshIt->second; out.material_index=matIt->second;
        for (size_t k=0; k<16; ++k) out.world_from_local[k]=float(item.worldTransform.values[k]);
        const auto instance = view.owner->scene().instances.find(item.instanceId);
        const auto asset = view.owner->scene().assets.find(item.assetId);
        s->semantics.emplace_back(); auto& sem = s->semantics.back();
        s->drawPolicies.push_back(item.zEscargotPolicy);
        if (instance != view.owner->scene().instances.end()) {
            const auto& raw=instance->second.propertiesJson;
            if(item.zEscargotPolicy!=scene::ZEscargotPolicy::Default ||
               raw.find("zEscargotReceiver")!=std::string::npos){
                auto props=QJsonDocument::fromJson(QByteArray::fromStdString(raw)).object();
                if(item.zEscargotPolicy==scene::ZEscargotPolicy::Default)props.remove("zEscargotReceiver");
                else props.insert("zEscargotReceiver",item.zEscargotPolicy==scene::ZEscargotPolicy::Allowed);
                s->drawProperties.push_back(QJsonDocument(props).toJson(QJsonDocument::Compact).toStdString());
                out.properties_json=s->drawProperties.back().c_str();
            }else out.properties_json=raw.c_str();
            for (const auto& x : instance->second.semantic) sem.push_back(x.c_str());
        }
        if (asset != view.owner->scene().assets.end()) {
            for (const auto& x : asset->second.semantic) sem.push_back(x.c_str());
            for (const auto& part : asset->second.parts) if (part.id == item.partId)
                for (const auto& x : part.semantic) sem.push_back(x.c_str());
        }
        out.semantic_count=uint32_t(sem.size()); out.semantic_ids=sem.data();
        s->draws.push_back(out);
    }
    CseWarpSceneDescV1 desc{}; desc.struct_size=sizeof(desc);
    desc.mesh_count=uint32_t(s->meshes.size()); desc.texture_count=uint32_t(s->textures.size());
    desc.material_count=uint32_t(s->materials.size()); desc.draw_item_count=uint32_t(s->draws.size());
    desc.resource_revision=s->resourceRevision; desc.transform_revision=view.transformRevision;
    desc.meshes=s->meshes.data(); desc.textures=s->textures.data(); desc.materials=s->materials.data(); desc.draw_items=s->draws.data();
    auto& focus=s->shadowFocus;
    for (size_t i=0;i<std::min<size_t>(shadowFocus.size(),64);++i) {
        const auto p=shadowFocus[i]; focus.insert(focus.end(),{float(p.x),float(p.y),float(p.z)});
    }
    CseWarpShadowFocusV1 focusData{sizeof(focusData),uint32_t(focus.size()/3),focus.data()};
    CseWarpExtensionV1 focusExtension{sizeof(focusExtension),1,CSE_WARP_EXT_SHADOW_FOCUS,&focusData,sizeof(focusData),0};
    desc.extensions=&focusExtension; desc.extension_count=1;
    char message[2048]{};
    if (api_->create_scene(instance_, &desc, &scene_, message, sizeof(message)) != CSE_WARP_BACKEND_OK) {
        error = QString::fromUtf8(message); if (error.isEmpty()) error = QStringLiteral("Préparation de scène impossible"); return false;
    }
    snapshot_ = std::move(s); return true;
}

bool BackendHost::render(const render::RenderRequest& request, QImage& image, QString& error,
                         QString* diagnostics,PipelineHandoffs* trace) {
    cse::warp::profile::Activity timing(cse::warp::profile::ActivityId::BackendRender);
    error.clear();
    if(progress_.report)progress_.report(progress_.user_data,CSE_WARP_PROGRESS_PREPARE);
    {
        HandoffScope timing(trace,Handoff::BackendPrepare);
        if (!api_ || !prepare(request.scene, request.shadowFocusPoints, error)) return false;
    }
    HandoffScope encode(trace,Handoff::HostEncode);
    const auto extent=request.output.extent;
    if (!extent.width || !extent.height || extent.width > 16384 || extent.height > 16384) {
        error=QStringLiteral("Résolution invalide"); return false;
    }
    const bool displayNative=request.output.kind==render::OutputKind::NativeTarget && request.output.native.window;
    const auto route=presentationRoute(displayNative,
        (api_->get_info()->capabilities & CSE_WARP_CAP_NATIVE_PRESENT)!=0,
        forceReadback_ || request.options.snailVision ||
        render::imageGradeActive(request.options.imageGrade));
    // Release a native swapchain before presenting through the upload path.
    if(displayNative && route!=PresentationRoute::NativeBackend && nativePresented_){
        const QString selected=id_;
        close();
        if(!select(selected,error))return false;
        return render(request,image,error,diagnostics,trace);
    }
    const bool backendNative=route==PresentationRoute::NativeBackend;
    if (backendNative) presenter_.reset();
    image={};
    if (!backendNative) {
        image=QImage(int(extent.width), int(extent.height), QImage::Format_ARGB32);
        if (image.isNull()) { error=QStringLiteral("Mémoire image insuffisante"); return false; }
    }
    CseWarpFrameV1 frame{}; frame.struct_size=sizeof(frame); frame.frame_id=request.frameId;
    frame.generation=request.frameId; frame.sample_count=request.options.sampleCount;
    frame.maximum_ray_bounces=request.options.maximumRayBounces; frame.exposure=float(request.options.exposure);
    frame.flags=(request.options.shadows ? CSE_WARP_FRAME_SHADOWS : 0) |
        (request.options.reflections ? CSE_WARP_FRAME_REFLECTIONS : 0) |
        (request.options.edgeAntialiasing ? CSE_WARP_FRAME_EDGE_AA : 0) |
        (request.options.denoising ? CSE_WARP_FRAME_DENOISE : 0) |
        (request.options.progressive ? CSE_WARP_FRAME_PROGRESSIVE : 0);
    copyVector(frame.camera.position, request.camera.position); copyVector(frame.camera.target, request.camera.target);
    copyVector(frame.camera.up, request.camera.up);
    frame.camera.field_of_view_radians=float(request.camera.fieldOfViewDegrees * 0.017453292519943295);
    frame.camera.field_of_view_axis=request.camera.fieldOfViewAxis == render::FieldOfViewAxis::Horizontal ? CSE_WARP_FOV_HORIZONTAL : CSE_WARP_FOV_VERTICAL;
    frame.camera.near_plane=float(request.camera.nearPlane); frame.camera.far_plane=float(request.camera.farPlane);
    const auto& lighting=request.lighting;
    frame.lighting.struct_size=sizeof(CseWarpLightingV1);
    copyColor(frame.lighting.ambient_color, lighting.ambientColor); frame.lighting.ambient_intensity=float(lighting.ambientIntensity);
    frame.lighting.color_encoding=lighting.colorEncoding == render::ColorEncoding::SrgbEncoded ? 1 : 0;
    std::vector<CseWarpLightV1> lights;
    lights.reserve(lighting.localLights.size() + (lighting.hasSun ? 1u : 0u));
    if (lighting.hasSun) {
        CseWarpLightV1 l{}; copyVector(l.position_or_direction, lighting.sun.direction); copyColor(l.color, lighting.sun.color);
        l.intensity=float(lighting.sun.intensity); l.enabled=lighting.sun.enabled; l.kind=0; lights.push_back(l);
    }
    for (const auto& source : lighting.localLights) {
        CseWarpLightV1 l{}; copyVector(l.position_or_direction, source.position); copyColor(l.color, source.color);
        l.intensity=float(source.intensity); l.radius=float(source.radius); l.enabled=source.enabled; l.kind=source.spot?2:1;
        l.flags=source.exterior ? CSE_WARP_LIGHT_EXTERIOR : 0;
        copyVector(l.emission_direction,source.emissionDirection); l.cone_cos=float(source.coneCos); lights.push_back(l);
    }
    frame.lighting.light_count=uint32_t(lights.size()); frame.lighting.lights=lights.data();
    frame.render_hour=float(lighting.hourOfDay); frame.shadow_hour=float(lighting.shadowHour);
    frame.shadow_prefetch_hour=float(lighting.shadowPrefetchHour);
    const bool opticalBackend=request.backendId=="lumatrace" || request.backendId=="vulkan" || request.backendId=="dx11_raster";
    const bool escActive=request.options.reflections && request.options.escargot &&
        (!(request.options.ssr || request.options.localProbes) || request.options.hybridOptics) && opticalBackend &&
        !(request.backendId=="lumatrace" && request.options.lumaProfile==1);
    CseWarpEscargotOptionsV1 esc{sizeof(esc), (escActive ? CSE_WARP_ESCARGOT_ENABLED : 0u) |
        (escActive && request.options.snailVision ? CSE_WARP_ESCARGOT_SNAIL_VISION : 0u)};
    CseWarpExtensionV1 extension{sizeof(extension), 1, CSE_WARP_EXT_Z_ESCARGOT, &esc, sizeof(esc), 0};
    CseWarpRasterMsaaV1 msaa{sizeof(msaa), request.options.msaaSamples};
    CseWarpLumaTraceOptionsV1 luma{sizeof(luma),request.options.lumaProfile,
        (request.options.lt2Prepare ? CSE_WARP_LUMATRACE_LT2_PREPARE : 0u) |
        (request.options.denoiseDirect ? CSE_WARP_LUMATRACE_DENOISE_DIRECT : 0u),0};
    CseWarpGiProfileOptionsV1 gi{sizeof(gi),request.options.computeGiProfile};
    const auto flag=[](bool on,uint32_t bit){ return on ? bit : 0u; };
    const auto& opt=request.options;
    CseWarpOpticalOptionsV1 optical{sizeof(optical),
        flag(opt.zReflect && !opt.ssr && !escActive && request.backendId=="lumatrace",CSE_WARP_OPT_ZREFLECT) |
        flag(opt.reflectionCull,CSE_WARP_OPT_REFLECTION_CULL) |
        flag(opt.reflectionPrepass,CSE_WARP_OPT_REFLECTION_PREPASS) |
        flag(opt.ze2,CSE_WARP_OPT_ZE2) | flag(opt.ze2Temporal,CSE_WARP_OPT_ZE2_TEMPORAL) |
        flag(opt.ze2SharedLight,CSE_WARP_OPT_ZE2_SHARED_LIGHT) |
        flag(opt.ze2AtomicSources,CSE_WARP_OPT_ZE2_ATOMIC_SOURCES) |
        flag(opt.widthBucket,CSE_WARP_OPT_WIDTH_BUCKET) | flag(opt.ssr && opt.reflections,CSE_WARP_OPT_SSR) |
        flag(opt.localProbes && opt.reflections,CSE_WARP_OPT_LOCAL_PROBES) |
        flag(opt.hybridOptics && opt.reflections,CSE_WARP_OPT_HYBRID) |
        flag(opt.ssao,CSE_WARP_OPT_SSAO) | flag(opt.hdrBloom,CSE_WARP_OPT_HDR_BLOOM) |
        flag(opt.ssrTemporal && opt.ssr && opt.reflections,CSE_WARP_OPT_SSR_TEMPORAL) |
        flag(opt.functionProfiling,CSE_WARP_OPT_EFFECT_TIMING)};
    const uint32_t qualityFlags=
        flag(opt.rasterCull,CSE_WARP_RASTER_CULL) | flag(opt.rasterDynamicLod,CSE_WARP_RASTER_DYNAMIC_LOD) |
        flag(opt.rasterHybridLight,CSE_WARP_RASTER_HYBRID_LIGHT) | flag(opt.rasterColorBalance,CSE_WARP_RASTER_COLOR_BALANCE) |
        flag(opt.rasterFilmic,CSE_WARP_RASTER_FILMIC) | flag(opt.rasterClouds,CSE_WARP_RASTER_CLOUDS);
    CseWarpRasterQualityV1 quality{sizeof(quality),opt.rasterAnisotropy,opt.rasterLodPercent,qualityFlags};
    CseWarpFunctionProfileV1 profiling{sizeof(profiling),request.options.functionProfiling ? 1u : 0u};
    CseWarpZAtmosphereOptionsV2 atmosphere{sizeof(atmosphere),opt.zAtmosphere ? 1u : 0u,float(opt.zAtmosphereGain),0,
        opt.volumetricFog ? 1u : 0u,float(opt.fogDensity),float(opt.fogBaseHeight),float(opt.fogHeightFalloff)};
    CseWarpMemoryOptionsV1 memory{sizeof(memory),
        flag(opt.memorySplit,CSE_WARP_MEMORY_SPLIT) | flag(opt.memoryTextures,CSE_WARP_MEMORY_TEXTURES) |
        flag(opt.memoryGrid,CSE_WARP_MEMORY_GRID) | flag(opt.memoryShared,CSE_WARP_MEMORY_SHARED) |
        flag(opt.memoryDepth,CSE_WARP_MEMORY_DEPTH) | flag(opt.memoryTiming,CSE_WARP_MEMORY_TIMING)};
    CseWarpWeatherOptionsV1 weather{sizeof(weather),float(requestedRain(request)),
        float(std::fmod(std::max(0.,opt.weatherSeconds),4096.)),0};
    CseWarpExtensionV1 extensions[] = {extension,
        {sizeof(CseWarpExtensionV1), 1, CSE_WARP_EXT_PROGRESS, &progress_, sizeof(progress_), 0},
        {sizeof(CseWarpExtensionV1), 1, CSE_WARP_EXT_RASTER_MSAA, &msaa, sizeof(msaa), 0},
        {sizeof(CseWarpExtensionV1), 1, CSE_WARP_EXT_LUMATRACE_PROFILE, &luma, sizeof(luma), 0},
        {sizeof(CseWarpExtensionV1), 1, CSE_WARP_EXT_COMPUTE_GI_PROFILE, &gi, sizeof(gi), 0},
        {sizeof(CseWarpExtensionV1), 1, CSE_WARP_EXT_OPTICAL_OPTIONS, &optical, sizeof(optical), 0},
        {sizeof(CseWarpExtensionV1), 1, CSE_WARP_EXT_FUNCTION_PROFILE, &profiling, sizeof(profiling), 0},
        {sizeof(CseWarpExtensionV1), 1, CSE_WARP_EXT_RASTER_QUALITY, &quality, sizeof(quality), 0},
        {sizeof(CseWarpExtensionV1), 2, CSE_WARP_EXT_Z_ATMOSPHERE, &atmosphere, sizeof(atmosphere), 0},
        {sizeof(CseWarpExtensionV1), 1, CSE_WARP_EXT_Z_MEMORY, &memory, sizeof(memory), 0},
        {sizeof(CseWarpExtensionV1), 1, CSE_WARP_EXT_WEATHER, &weather, sizeof(weather), 0}};
    frame.extensions=extensions; frame.extension_count=uint32_t(sizeof(extensions)/sizeof(extensions[0]));
    CseWarpOutputV1 output{}; output.struct_size=sizeof(output); output.width=extent.width; output.height=extent.height;
    output.pixel_format=CSE_WARP_PIXEL_BGRA8;
    if (backendNative) {
        output.native.window=request.output.native.window;
        output.native_api=request.backendId=="vulkan" ? CSE_WARP_NATIVE_VULKAN : CSE_WARP_NATIVE_D3D11;
        output.flags=CSE_WARP_OUTPUT_PRESENT;
    } else {
        output.row_stride_bytes=uint64_t(image.bytesPerLine());
        output.pixels=image.bits(); output.flags=CSE_WARP_OUTPUT_READBACK;
    }
    char message[2048]{}; CseWarpFrameResultV1 result{}; result.struct_size=sizeof(result);
    result.message=message; result.message_capacity=sizeof(message);
    char metrics[65536];
    metrics[0]='\0';
    result.backend_metrics_json=metrics; result.backend_metrics_capacity=sizeof(metrics);
    const bool rasterMsaa = (api_->get_info()->capabilities & CSE_WARP_CAP_RASTER_MSAA) != 0;
    const unsigned passes = rasterMsaa ? 1u : std::clamp(request.options.msaaSamples, 1u, 8u);
    std::vector<uint32_t> sum;
    QJsonObject combinedProfile,combinedUpdate,backendDiag;
    if (passes > 1) sum.resize(size_t(extent.width)*extent.height*3);
    QVector3D target,right,vertical;
    float sampleScale=0.f;
    if (passes > 1) {
        const auto& camera=request.camera;
        const QVector3D eye{float(camera.position.x),float(camera.position.y),float(camera.position.z)};
        target={float(camera.target.x),float(camera.target.y),float(camera.target.z)};
        const QVector3D up{float(camera.up.x),float(camera.up.y),float(camera.up.z)};
        const auto front=(target-eye).normalized();
        right=QVector3D::crossProduct(front,up).normalized();
        vertical=QVector3D::crossProduct(right,front).normalized();
        const double aspect=double(extent.width)/extent.height;
        const double tangent=std::tan(camera.fieldOfViewDegrees*0.008726646259971648) *
            (camera.fieldOfViewAxis == render::FieldOfViewAxis::Vertical ? aspect : 1.0);
        sampleScale=float((target-eye).length()*2*tangent/extent.width);
    }
    encode.finish();
    for (unsigned pass=0; pass<passes; ++pass) {
        if (passes > 1) {
            const unsigned columns=passes==8 ? 4 : 2, rows=passes/columns;
            const float dx=(float(pass%columns)+.5f)/columns-.5f;
            const float dy=(float(pass/columns)+.5f)/rows-.5f;
            const auto shifted=target+(right*dx+vertical*dy)*sampleScale;
            frame.camera.target[0]=shifted.x(); frame.camera.target[1]=shifted.y(); frame.camera.target[2]=shifted.z();
        }
        CseWarpBackendStatus status;
        result.backend_metrics_bytes_written=0;
        {
            HandoffScope timing(trace,Handoff::BackendCall);
            status=api_->render(instance_, scene_, &frame, &output, &result);
        }
        if(progress_.report)progress_.report(progress_.user_data,CSE_WARP_PROGRESS_READBACK);
        if (status != CSE_WARP_BACKEND_OK) {
            error=QString::fromUtf8(message);
            if (backendNative) {
                // Release the native swapchain before opening the GPU upload presenter.
                const QString id=id_, reason=error;
                close();
                if (!select(id,error)) return false;
                forceReadback_=true;
                if (!render(request,image,error,diagnostics,trace)) return false;
                if (diagnostics) {
                    auto data=QJsonDocument::fromJson(diagnostics->toUtf8()).object();
                    data.insert("native_present_fallback",reason.isEmpty() ? QString::number(status) : reason);
                    *diagnostics=QString::fromUtf8(QJsonDocument(data).toJson(QJsonDocument::Compact));
                }
                return true;
            }
            if (error.isEmpty()) error=QStringLiteral("Échec du backend (%1)").arg(status);
            return false;
        }
        HandoffScope resolve(trace,Handoff::HostResolve);
        backendDiag=QJsonDocument::fromJson(QByteArray(metrics,int(std::min<uint32_t>(
            result.backend_metrics_bytes_written,uint32_t(sizeof(metrics)-1))))).object();
        if(passes>1) {
            const auto update=backendDiag.value("scene_update").toObject();
            for(auto it=update.begin();it!=update.end();++it)
                combinedUpdate.insert(it.key(),combinedUpdate.value(it.key()).toDouble()+it.value().toDouble());
        }
        if(request.options.functionProfiling && passes>1) {
            const auto part=backendDiag.value("function_profile").toObject();
            mergeFunctionProfile(combinedProfile,part);
        }
        if (passes>1) for (uint32_t y=0;y<extent.height;++y) {
            const auto* row=reinterpret_cast<const QRgb*>(image.constScanLine(int(y)));
            for (uint32_t x=0;x<extent.width;++x) {
                const size_t p=(size_t(y)*extent.width+x)*3;
                sum[p]+=qRed(row[x]); sum[p+1]+=qGreen(row[x]); sum[p+2]+=qBlue(row[x]);
            }
        }
    }
    HandoffScope resolve(trace,Handoff::HostResolve);
    if (passes>1) for (uint32_t y=0;y<extent.height;++y) {
        auto* row=reinterpret_cast<QRgb*>(image.scanLine(int(y)));
        for (uint32_t x=0;x<extent.width;++x) {
            const size_t p=(size_t(y)*extent.width+x)*3;
            row[x]=qRgb(sum[p]/passes,sum[p+1]/passes,sum[p+2]/passes);
        }
    }
    if(backendNative)nativePresented_=true;
    const bool gradeActive=render::imageGradeActive(request.options.imageGrade);
    if(gradeActive){
        if(image.isNull() || image.format()!=QImage::Format_ARGB32 ||
           !render::applyImageGradeArgb32(image.bits(),extent.width,extent.height,
               std::size_t(image.bytesPerLine()),request.options.imageGrade)){
            error=QStringLiteral("Étalonnage de l’image impossible");
            return false;
        }
    }
    const bool gpuRain=backendDiag.value("weather").toObject().value("rain_applied").toBool();
    const bool rainDrawn=gpuRain || drawRain(image,request);
    resolve.finish();
    if (displayNative && !backendNative) {
        HandoffScope timing(trace,Handoff::Present);
        if (!presenter_) presenter_=std::make_unique<GpuPresenter>();
        if (!presenter_->present(quintptr(request.output.native.window),image,software_,error)) return false;
        image={};
    }
    if (diagnostics) {
        HandoffScope timing(trace,Handoff::Diagnostics);
        auto data=backendDiag;
        if(request.options.functionProfiling && passes>1) data.insert("function_profile",combinedProfile);
        if(passes>1 && !combinedUpdate.isEmpty())data.insert("scene_update",combinedUpdate);
        data.insert("presentation",backendNative ? "native_gpu" : displayNative ? "gpu_upload" : "offscreen");
        data.insert("image_grade",QJsonObject{{"applied",gradeActive},{"stage","host_argb32"},
            {"readback_required",gradeActive && displayNative}});
        data.insert("rain",QJsonObject{{"requested",request.options.rainMode!=0},
            {"drawn",rainDrawn},{"strength",requestedRain(request)},
            {"implementation",gpuRain ? "gpu_depth" : rainDrawn ? "cpu_preview" : "off"}});
        *diagnostics=QString::fromUtf8(QJsonDocument(data).toJson(QJsonDocument::Compact));
    }
    return true;
}
} // namespace cse::warp::viewer
