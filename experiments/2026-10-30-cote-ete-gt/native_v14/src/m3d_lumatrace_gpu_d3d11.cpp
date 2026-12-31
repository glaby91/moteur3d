#if defined(_WIN32)

#include "m3d_lumatrace_gpu_d3d11.h"
#include "m3d_lumatrace_bvh4_upload.h"
#include "../../../../engine/render/function_profile.h"
#include "m3d_surface_continuity.h"
#include "m3d_lumatrace_shader.h"


#include <d3dcompiler.h>
#include "m3d_dx11_shader_cache.h"
#include <dxgi1_4.h>
#include <algorithm>
#include <cstring>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <type_traits>
#include <iterator>
#include <limits>
#include <map>
#include <string>
#include <tuple>
#include <vector>

namespace m3d { namespace lumatrace_gpu {

void Compute::reset() noexcept {
    paramsMemo_.invalidate();beginUploadFrame();
    resetSurface();resetExtended();resetRayInstances();resetLightUpdates();rayShaderVariant_=false;
    lightGeneration_=0;sharedRaySrv_.Reset();
    bvhBuffer_.Reset();orderBuffer_.Reset();radianceBuffer_.Reset();paramsBuffer_.Reset();
    bvhSrv_.Reset();orderSrv_.Reset();radianceSrv_.Reset();radianceUav_.Reset();shader_.Reset();
    probeSrv_.Reset();coarseSrv_.Reset();probeUav_.Reset();coarseUav_.Reset();
    probeTexture_.Reset();coarseTexture_.Reset();probeShader_.Reset();probeCacheValid_=false;
    probeAlbedoKey_=probePreservedKey_=nullptr;
    triangleCount_=nodeCount_=orderCount_=0;
    sceneIdentity_=sceneRevision_=geometryRevision_=0;
    radianceCacheValid_=false;
    adaptiveBounds_.clear();zeroMask_.fill(0);zeroTriangles_=0;
    lightIndexBuffer_.Reset();lightIndexSrv_.Reset();lightIndexReady_=false;lightOverflowReported_=false;
    adaptiveEnabled_=adaptiveMaskValid_=adaptiveBoundsPrepared_=false;
}

bool Compute::makeStructuredBuffer(ID3D11Device* device,const void* data,size_t count,
                                   UINT stride,UINT bind,D3D11_USAGE usage,
                                   ComPtr<ID3D11Buffer>& output) {
    if(!device||!count||!stride||stride%4u||stride>2048u||count>std::numeric_limits<UINT>::max()/stride||
       (usage==D3D11_USAGE_IMMUTABLE&&!data))return false;
    D3D11_BUFFER_DESC desc{};
    desc.ByteWidth=UINT(count*stride);
    desc.Usage=usage;
    desc.BindFlags=bind;
    desc.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    desc.StructureByteStride=stride;
    D3D11_SUBRESOURCE_DATA initial{};
    initial.pSysMem=data;
    return SUCCEEDED(device->CreateBuffer(&desc,data?&initial:nullptr,&output));
}

bool Compute::makeSrv(ID3D11Device* device,ID3D11Buffer* buffer,UINT count,
                      ComPtr<ID3D11ShaderResourceView>& output) {
    if(!device||!buffer||!count)return false;
    D3D11_BUFFER_DESC b{};buffer->GetDesc(&b);
    if(!b.StructureByteStride||uint64_t(count)*b.StructureByteStride>b.ByteWidth)return false;
    D3D11_SHADER_RESOURCE_VIEW_DESC desc{};
    desc.Format=DXGI_FORMAT_UNKNOWN;
    desc.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;
    desc.Buffer.NumElements=count;
    return SUCCEEDED(device->CreateShaderResourceView(buffer,&desc,&output));
}

bool Compute::updateLightIndex(ID3D11DeviceContext* context,const std::vector<lumatrace_adaptive::LightMask>& masks){
    if(!context||masks.empty()||masks.size()>lumatrace_adaptive::maxGroups||
       masks.size()!=(triangleCount_+lumatrace_adaptive::groupSize-1)/lumatrace_adaptive::groupSize)return false;
    const UINT count=UINT(masks.size()*lumatrace_adaptive::lightMaskWords);
    if(lightIndexBuffer_&&lightIndexSrv_){
        context->UpdateSubresource(lightIndexBuffer_.Get(),0,nullptr,masks.data(),0,0);
        return true;
    }
    ComPtr<ID3D11Device> device;context->GetDevice(device.GetAddressOf());
    if(!makeStructuredBuffer(device.Get(),masks.data(),count,sizeof(uint32_t),D3D11_BIND_SHADER_RESOURCE,D3D11_USAGE_DEFAULT,lightIndexBuffer_)||
       !makeSrv(device.Get(),lightIndexBuffer_.Get(),count,lightIndexSrv_)){
        lightIndexBuffer_.Reset();lightIndexSrv_.Reset();return false;
    }
    return true;
}

void Compute::resetLightUpdates() noexcept {
    lightUpdates_.clear();lightGroupsShader_.Reset();dirtyProbesShader_.Reset();
    lightGroupsBuffer_.Reset();dirtyProbesBuffer_.Reset();lightGroupsView_.Reset();dirtyProbesView_.Reset();
    partialRadiancePending_=partialProbesPending_=false;
}

void Compute::resetRayInstances() noexcept {
    rayInstancesEnabled_=false;
    for(auto& view:rayViews_)view.Reset();
    for(auto& buffer:rayBuffers_)buffer.Reset();
    rayInstances_.clear();
}

void Compute::bindRayInstances(ID3D11DeviceContext* context) const {
    ID3D11ShaderResourceView* views[6]{};
    if(rayInstancesEnabled_)for(size_t i=0;i<6;++i)views[i]=rayViews_[i].Get();
    context->CSSetShaderResources(16,6,views);
}

void Compute::prepareRayInstances(ID3D11Device* device,ID3D11DeviceContext* context,
                                  const Scene& scene,const LumaTraceCpuScene& cpu,
                                  const LumaTraceBvh4& bvh,bool refit) noexcept {
    if(!rayShaderVariant_||!cpu.instanceTraversal||!device||!context) {
        resetRayInstances();return;
    }
    try {
        if(refit&&rayInstancesEnabled_) {
            std::vector<uint32_t> slots,nodes;
            if(rayInstances_.refit(scene,cpu,slots,nodes)) {
                auto upload=[&](size_t bufferIndex,const auto& values,auto& indices) {
                    if(indices.empty())return;
                    std::sort(indices.begin(),indices.end());
                    indices.erase(std::unique(indices.begin(),indices.end()),indices.end());
                    using Element=typename std::decay_t<decltype(values)>::value_type;
                    auto send=[&](size_t begin,size_t end) {
                        const UINT left=UINT(begin*sizeof(Element)),right=UINT(end*sizeof(Element));
                        const D3D11_BOX box{left,0,0,right,1,1};
                        context->UpdateSubresource(rayBuffers_[bufferIndex].Get(),0,&box,values.data()+begin,0,0);
                    };
                    if(indices.size()*4>=values.size()||indices.size()>128) {send(0,values.size());return;}
                    size_t first=indices[0],end=first+1;
                    for(size_t j=1;j<indices.size();++j) {
                        // Include up to four unchanged entries to avoid extra
                        // driver calls. The CPU array is authoritative.
                        if(indices[j]>=end && indices[j]-end<=4)end=size_t(indices[j])+1;
                        else {send(first,end);first=indices[j];end=first+1;}
                    }
                    send(first,end);
                };
                upload(3,rayInstances_.instances,slots);
                upload(2,rayInstances_.tlas,nodes);
                return;
            }
        }
        resetRayInstances();
        if(!rayInstances_.build(scene,cpu,bvh)) {resetRayInstances();return;}
        auto create=[&](size_t i,const auto& values) {
            using Element=typename std::decay_t<decltype(values)>::value_type;
            const Element dummy{};
            const size_t count=std::max<size_t>(1,values.size());
            const void* data=values.empty()?static_cast<const void*>(&dummy):static_cast<const void*>(values.data());
            if(count>std::numeric_limits<UINT>::max())return false;
            return makeStructuredBuffer(device,data,count,sizeof(Element),D3D11_BIND_SHADER_RESOURCE,
                       D3D11_USAGE_DEFAULT,rayBuffers_[i]) &&
                   makeSrv(device,rayBuffers_[i].Get(),UINT(count),rayViews_[i]);
        };
        if(!create(0,rayInstances_.staticNodes)||!create(1,rayInstances_.staticOrder)||
           !create(2,rayInstances_.tlas)||!create(3,rayInstances_.instances)||
           !create(4,rayInstances_.blas)||!create(5,rayInstances_.triangles)) {
            resetRayInstances();return;
        }
        rayInstancesEnabled_=true;
        char message[256]{};
        std::snprintf(message,sizeof(message),
            "[WARP LT] ray instances=%zu shared triangles=%zu static triangles=%zu TLAS nodes=%zu\n",
            rayInstances_.instances.size(),rayInstances_.triangles.size(),
            rayInstances_.staticOrder.size(),rayInstances_.tlas.size());
        OutputDebugStringA(message);
    } catch(...) {
        resetRayInstances();
        OutputDebugStringW(L"LT ray instancing allocation failed; using world BVH.\n");
    }
}

bool Compute::prepare(ID3D11Device* device,const LumaTraceBvh4& bvh,
                      const LumaTraceCpuScene& cpuScene,const Scene& scene,bool adaptive,std::wstring& error) {
    const uint32_t triangleCount=cpuScene.triangleCount;
    if(!device||!triangleCount||triangleCount>lumatrace2::maxTriangles||bvh.nodes.empty()||
       bvh.nodes.size()>std::numeric_limits<UINT>::max()||cpuScene.primitiveOrder.size()>std::numeric_limits<UINT>::max()||
       bvh.primitiveCount!=cpuScene.primitiveOrder.size()||
       scene.root<0||size_t(scene.root)>=scene.node.size()){
        error=L"LumaTrace BVH4 : géométrie ou table de primitives incompatible.";
        return false;
    }
    if(sceneIdentity_==cpuScene.sceneIdentity&&sceneRevision_==cpuScene.sceneRevision&&
       triangleCount_==triangleCount&&bvhSrv_&&orderSrv_&&radianceSrv_&&radianceUav_&&
       shader_&&probeShader_&&probeSrv_&&paramsBuffer_){
        if(adaptive&&!adaptiveBoundsPrepared_){adaptiveBounds_=lumatrace_adaptive::prepare(scene,cpuScene);adaptiveBoundsPrepared_=true;}
        return true;
    }

    // A transform-only refit keeps the primitive mapping and traversal
    // topology. Retain shaders, order, radiance and probe allocations.
    if(cpuScene.refitOnly && sceneIdentity_==cpuScene.sceneIdentity &&
       triangleCount_==triangleCount && nodeCount_==bvh.nodes.size() &&
       orderCount_==cpuScene.primitiveOrder.size() && bvhBuffer_ && bvhSrv_ &&
       orderSrv_ && radianceUav_ && shader_ && probeShader_ && probeSrv_ && paramsBuffer_) {
        ComPtr<ID3D11DeviceContext> context;
        device->GetImmediateContext(&context);
        if(!context) {error=L"Contexte D3D11 LumaTrace indisponible.";return false;}
        {
            cse::warp::profile::Scope timing(cse::warp::profile::Stage::LtBvhUpload);
            std::vector<lumatrace_bvh_upload::Range> ranges;
            bool sparse=false;
            try {sparse=lumatrace_bvh_upload::ranges(bvh,geometryRevision_,scene.gpuGeometryRevision,ranges);}
            catch(const std::bad_alloc&) {}
            catch(const std::length_error&) {}
            const uint64_t bytes=uint64_t(bvh.nodes.size())*sizeof(LumaTraceBvh4Node);
            if(sparse && bytes<=std::numeric_limits<UINT>::max()) {
                for(const auto& r:ranges) {
                    const UINT first=UINT(uint64_t(r.first)*sizeof(LumaTraceBvh4Node));
                    const UINT end=UINT((uint64_t(r.first)+r.count)*sizeof(LumaTraceBvh4Node));
                    const D3D11_BOX box{first,0,0,end,1,1};
                    context->UpdateSubresource(bvhBuffer_.Get(),0,&box,bvh.nodes.data()+r.first,0,0);
                }
            } else context->UpdateSubresource(bvhBuffer_.Get(),0,nullptr,bvh.nodes.data(),0,0);
        }
        const Node& root=scene.node[size_t(scene.root)];
        const V size=root.mx-root.mn;
        const V padding={std::max(1.f,size.x*.01f),std::max(1.f,size.y*.03f),std::max(1.f,size.z*.01f)};
        origin_=root.mn-padding;span_=size+padding*2.f;
        // Preserve the old radiance/probe values only when the conservative
        // tracker can describe every affected receiver and occluder.
        const bool keepRadiance=radianceCacheValid_ && !surfaceReady() && bool(lightGroupsShader_);
        const bool keepProbes=keepRadiance && probeCacheValid_ && bool(dirtyProbesShader_);
        const bool hadBounds=adaptiveBoundsPrepared_;
        bool tracked=false;
        try {tracked=lightUpdates_.update(scene,cpuScene);}
        catch(...) {tracked=false;}
        if(!tracked)lightUpdates_.clear();
        partialRadiancePending_=keepRadiance && tracked;
        partialProbesPending_=keepProbes && tracked;
        radianceCacheValid_=false;probeCacheValid_=false;
        adaptiveMaskValid_=false;adaptiveBoundsPrepared_=false;
        zeroMask_.fill(0);zeroTriangles_=0;lightIndexReady_=false;
        paramsMemo_.invalidate();
        if(surfaceReady() && surfacePlan_.canRetain(scene,cpuScene,geometryRevision_)) {
            // Chart members are still at the same world positions. Occlusion
            // is checked against the moved objects when scheduling.
            surfaceRefitPending_=surfaceRefitPending_||surfaceCacheValid_;
            surfaceCacheValid_=surfaceUpdated_=surfaceVisibilityUpdated_=false;
        } else resetSurface();
        resetExtended();
        prepareRayInstances(device,context.Get(),scene,cpuScene,bvh,true);
        if(adaptive||hadBounds){
            if(lightUpdates_.valid)adaptiveBounds_=lightUpdates_.groups;
            else if(!hadBounds || !lumatrace_adaptive::expandMoved(adaptiveBounds_,scene,cpuScene,geometryRevision_))
                adaptiveBounds_=lumatrace_adaptive::prepare(scene,cpuScene);
            adaptiveBoundsPrepared_=true;
        }else adaptiveBounds_.clear();
        sceneRevision_=cpuScene.sceneRevision;geometryRevision_=scene.gpuGeometryRevision;
        return true;
    }

    // The common LT1/LT2 shaders use a fixed traversal stack. Validate once
    // per scene revision before creating buffers, not on every frame.
    try {
        if(!lumatrace2::checkTraversalCapacity(bvh,cpuScene)){
            error=L"LumaTrace: BVH4 traversal capacity exceeded or invalid tree.";return false;
        }
    }catch(const std::bad_alloc&){error=L"LumaTrace: BVH validation allocation failed.";return false;}
     catch(const std::length_error&){error=L"LumaTrace: BVH validation size invalid.";return false;}
    reset();
    if(!makeStructuredBuffer(device,bvh.nodes.data(),bvh.nodes.size(),
            sizeof(LumaTraceBvh4Node),D3D11_BIND_SHADER_RESOURCE,
            D3D11_USAGE_DEFAULT,bvhBuffer_)||
       !makeStructuredBuffer(device,cpuScene.primitiveOrder.data(),cpuScene.primitiveOrder.size(),sizeof(uint32_t),
            D3D11_BIND_SHADER_RESOURCE,D3D11_USAGE_IMMUTABLE,orderBuffer_)||
       !makeStructuredBuffer(device,nullptr,triangleCount,surface_continuity::lumaLightingStride,
            D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_UNORDERED_ACCESS,
            D3D11_USAGE_DEFAULT,radianceBuffer_)){
        error=L"Allocation des tables GPU LumaTrace impossible.";
        reset();
        return false;
    }
    if(!makeSrv(device,bvhBuffer_.Get(),UINT(bvh.nodes.size()),bvhSrv_)||
       !makeSrv(device,orderBuffer_.Get(),UINT(cpuScene.primitiveOrder.size()),orderSrv_)||
       !makeSrv(device,radianceBuffer_.Get(),triangleCount,radianceSrv_)){
        error=L"Création des vues GPU LumaTrace impossible.";
        reset();
        return false;
    }
    D3D11_UNORDERED_ACCESS_VIEW_DESC uavDesc{};
    uavDesc.Format=DXGI_FORMAT_UNKNOWN;
    uavDesc.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;
    uavDesc.Buffer.NumElements=triangleCount;
    if(FAILED(device->CreateUnorderedAccessView(radianceBuffer_.Get(),&uavDesc,&radianceUav_))){
        error=L"UAV de radiance LumaTrace impossible.";
        reset();
        return false;
    }

    const char* rayOpt=std::getenv("CSE_WARP_LT_RAY_INSTANCING");
    rayShaderVariant_=cpuScene.instanceTraversal && !(rayOpt && std::strcmp(rayOpt,"0")==0);
    auto compileShader=[&](const char* entry,ComPtr<ID3D11ComputeShader>& output){
        ComPtr<ID3DBlob> code,diagnostics;
        HRESULT hr=m3d::dx11::compileCached(lumatrace_detail::computeShaderSource(rayShaderVariant_).data(),lumatrace_detail::computeShaderSource(rayShaderVariant_).size(),
            "m3d_lumatrace_compute",nullptr,nullptr,entry,"cs_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&diagnostics);
        if(FAILED(hr)){
            error=L"Compilation LumaTrace impossible (HRESULT "+std::to_wstring(uint32_t(hr))+L")";
            if(diagnostics&&diagnostics->GetBufferPointer()){
                error+=L": ";const char* msg=static_cast<const char*>(diagnostics->GetBufferPointer());
                for(size_t i=0;i<std::min<size_t>(diagnostics->GetBufferSize(),1024);++i)
                    error.push_back(msg[i]>=32&&msg[i]<127?wchar_t(msg[i]):L' ');
            }
            return false;
        }
        hr=device->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&output);
        if(FAILED(hr)){error=L"Création du shader LumaTrace impossible.";return false;}return true;
    };
    if(!compileShader("CSShadeTriangles",shader_)||!compileShader("CSBuildProbeVolume",probeShader_)){
        if(!rayShaderVariant_){reset();return false;}
        // Preserve the established shader if the optional variant is rejected.
        shader_.Reset();probeShader_.Reset();rayShaderVariant_=false;error.clear();
        OutputDebugStringW(L"LT ray instancing shader unavailable; using world BVH.\n");
        if(!compileShader("CSShadeTriangles",shader_)||!compileShader("CSBuildProbeVolume",probeShader_)){reset();return false;}
    }
    D3D11_TEXTURE3D_DESC td{};td.Width=12;td.Height=5;td.Depth=12;td.MipLevels=1;
    td.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;td.Usage=D3D11_USAGE_DEFAULT;
    td.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_UNORDERED_ACCESS;
    auto volume=[&](ComPtr<ID3D11Texture3D>& texture,ComPtr<ID3D11ShaderResourceView>& srv,
                    ComPtr<ID3D11UnorderedAccessView>& uav){
        return SUCCEEDED(device->CreateTexture3D(&td,nullptr,&texture))&&
            SUCCEEDED(device->CreateShaderResourceView(texture.Get(),nullptr,&srv))&&
            SUCCEEDED(device->CreateUnorderedAccessView(texture.Get(),nullptr,&uav));
    };
    if(!volume(probeTexture_,probeSrv_,probeUav_)||!volume(coarseTexture_,coarseSrv_,coarseUav_)){
        error=L"Allocation des volumes de sondes LumaTrace impossible.";reset();return false;
    }
    const Node& root=scene.node[size_t(scene.root)];
    const V size=root.mx-root.mn;
    const V padding={std::max(1.f,size.x*.01f),std::max(1.f,size.y*.03f),std::max(1.f,size.z*.01f)};
    origin_=root.mn-padding;span_=size+padding*2.f;
    D3D11_BUFFER_DESC paramsDesc{};
    paramsDesc.ByteWidth=sizeof(Params);
    paramsDesc.Usage=D3D11_USAGE_DYNAMIC;
    paramsDesc.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
    paramsDesc.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
    if(FAILED(device->CreateBuffer(&paramsDesc,nullptr,&paramsBuffer_))){
        error=L"Constantes compute LumaTrace impossibles.";
        reset();
        return false;
    }
    // Optional sparse updates are independent of the reference shaders.
    // Allocation or shader failure simply retains the full passes.
    const char* sparseOpt=std::getenv("CSE_WARP_LT_SPARSE_LIGHT_UPDATES");
    if(rayShaderVariant_ && !(sparseOpt && std::strcmp(sparseOpt,"0")==0)) {
        try {
            if(lightUpdates_.initialize(scene,cpuScene) &&
               compileShader("CSShadeGroups",lightGroupsShader_) &&
               compileShader("CSBuildDirtyProbes",dirtyProbesShader_) &&
               makeStructuredBuffer(device,nullptr,lightUpdates_.groups.size(),4,D3D11_BIND_SHADER_RESOURCE,D3D11_USAGE_DEFAULT,lightGroupsBuffer_) &&
               makeSrv(device,lightGroupsBuffer_.Get(),UINT(lightUpdates_.groups.size()),lightGroupsView_) &&
               makeStructuredBuffer(device,nullptr,720,4,D3D11_BIND_SHADER_RESOURCE,D3D11_USAGE_DEFAULT,dirtyProbesBuffer_) &&
               makeSrv(device,dirtyProbesBuffer_.Get(),720,dirtyProbesView_)) {
                // Ready for transform-only updates after the first full pass.
            } else {resetLightUpdates();error.clear();}
        } catch(...) {resetLightUpdates();error.clear();}
    }
    if(adaptive){
        adaptiveBounds_=lightUpdates_.valid?lightUpdates_.groups:lumatrace_adaptive::prepare(scene,cpuScene);
        adaptiveBoundsPrepared_=true;
    }
    triangleCount_=triangleCount;
    nodeCount_=uint32_t(bvh.nodes.size());
    orderCount_=uint32_t(cpuScene.primitiveOrder.size());
    sceneIdentity_=cpuScene.sceneIdentity;
    sceneRevision_=cpuScene.sceneRevision;geometryRevision_=scene.gpuGeometryRevision;
    ComPtr<ID3D11DeviceContext> context;
    device->GetImmediateContext(context.GetAddressOf());
    if(context)prepareRayInstances(device,context.Get(),scene,cpuScene,bvh,false);
    return true;
}

bool Compute::uploadParams(ID3D11DeviceContext* context,const Params& p){
    if(!context||!paramsBuffer_){paramsMemo_.invalidate();return false;}
    return paramsMemo_.submit(p,paramsBuffer_.Get(),context,lt25::uploadMemoEnabled(),[&](const Params& value){
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if(FAILED(context->Map(paramsBuffer_.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&mapped)))return false;
        std::memcpy(mapped.pData,&value,sizeof(value));context->Unmap(paramsBuffer_.Get(),0);return true;
    });
}
bool Compute::dispatch(ID3D11DeviceContext* context,ID3D11ShaderResourceView* vertexStream,
                       ID3D11ShaderResourceView* indices,const Scene& scene,ID3D11ShaderResourceView* albedo,
                       ID3D11ShaderResourceView* preserved,ID3D11SamplerState* sampler,
                       const std::array<int32_t,256>& layers,bool probes,bool adaptive,std::wstring& error,
                        const LumaTraceCpuScene* cpu,const LumaTraceBvh4* bvh,uint32_t splitCount) {
    if(!context||!vertexStream||!shader_||!paramsBuffer_||!radianceUav_||!bvhSrv_||!orderSrv_||
       !triangleCount_||(probes&&(!albedo||!sampler||!probeShader_))){
        error=L"Ressources compute LumaTrace non préparées.";return false;
    }
    if(splitCount>12000000u){error=L"Z Memory 004: invalid split count";return false;}
    Params p{};p.geometryLayout[0]=(indices?1u:0u)|(sharedRaySrv_?2u:0u)|
        (rayInstancesEnabled_?4u:0u)|(splitCount<<3u);
    p.counts[0]=triangleCount_;p.counts[1]=orderCount_;p.counts[2]=nodeCount_;
    p.probeDims[0]=12;p.probeDims[1]=5;p.probeDims[2]=12;
    p.probeOrigin[0]=origin_.x;p.probeOrigin[1]=origin_.y;p.probeOrigin[2]=origin_.z;
    p.probeSpan[0]=span_.x;p.probeSpan[1]=span_.y;p.probeSpan[2]=span_.z;
    auto linear=[](float v){v=clampf(v/255.f,0.f,1.f);return v<=.04045f?v/12.92f:std::pow((v+.055f)/1.055f,2.4f);};
    p.sunDirection[0]=sun.x;p.sunDirection[1]=sun.y;p.sunDirection[2]=sun.z;
    p.sunColor[0]=linear(sunTint.x);p.sunColor[1]=linear(sunTint.y);p.sunColor[2]=linear(sunTint.z);
    p.sunColor[3]=daylight*.88f;
    for(auto& row:p.preservedLayers)std::fill(std::begin(row),std::end(row),0xffffffffu);
    for(size_t m=0;m<layers.size();++m)if(layers[m]>=0)p.preservedLayers[m>>2][m&3]=uint32_t(layers[m]);
    const uint32_t lightCap=extendedReady()?lumatrace_adaptive::maxLocalLights:64u;
    auto append=[&](const Light& light,float scale){
        if(p.counts[3]>=lightCap){
            if(extendedReady()&&!lightOverflowReported_){
                OutputDebugStringW(L"LumaTrace2: 256-source raster-compatible limit reached.\n");
                lightOverflowReported_=true;
            }
            return;
        }
        const uint32_t i=p.counts[3]++;
        p.lights[i][0]=light.p.x;p.lights[i][1]=light.p.y;p.lights[i][2]=light.p.z;p.lights[i][3]=light.radius;
        p.colors[i][0]=linear(light.color.x);p.colors[i][1]=linear(light.color.y);p.colors[i][2]=linear(light.color.z);
        p.colors[i][3]=light.intensity*scale;
        p.cones[i][0]=light.emissionDirection.x;p.cones[i][1]=light.emissionDirection.y;p.cones[i][2]=light.emissionDirection.z;p.cones[i][3]=light.coneCos;
    };
    surface_continuity::forEachLumaLight(scene,append);
    // LT1 keeps its historical 64-light cap and raster adaptive setting.
    // Reuse the existing exact indexed compute path only for sufficiently
    // populated light lists. Explicit legacy adaptive=0 is an A/B override.
    const bool lt1Index=[](){
        const char* v=std::getenv("CSE_WARP_LT1_OPT_GROUP_INDEX");
        if(v)return std::strcmp(v,"0")!=0;
        const char* old=std::getenv("M3D_V17_LUMA_ADAPTIVE");
        return !old||std::strcmp(old,"0")!=0;
    }();
    const bool lt1Indexed=lt1Index&&!extendedReady()&&!surfaceReady()&&p.counts[3]>=8u;
    if(lt1Indexed&&!adaptiveBoundsPrepared_&&cpu){
        try{adaptiveBounds_=lumatrace_adaptive::prepare(scene,*cpu);}
        catch(const std::bad_alloc&){adaptiveBounds_.clear();}
        catch(const std::length_error&){adaptiveBounds_.clear();}
        adaptiveBoundsPrepared_=true; // no retry storm on allocation failure
    }
    adaptiveEnabled_=(adaptive||extendedReady()||surfaceReady())&&!adaptiveBounds_.empty();
    const bool requestIndex=(extendedReady()||surfaceReady()||lt1Indexed)&&!adaptiveBounds_.empty();
    if(adaptiveEnabled_||requestIndex){
        // Only light position/radius and on/off state affect the group mask.
        // Preserve original summation order; LT1 retains its historical cap.
        LightIndexKey maskKey{};maskKey[0]=p.counts[3]|(requestIndex?0x80000000u:0u);
        std::memcpy(maskKey.data()+1,p.lights,sizeof(p.lights));
        for(uint32_t i=0;i<p.counts[3];++i){
            const auto& c=p.colors[i];bool finite=true;
            for(float x:c)finite=finite&&std::isfinite(x);
            maskKey[1+4*lumatrace_adaptive::maxLocalLights+i]=finite?((c[3]!=0.f&&(c[0]!=0.f||c[1]!=0.f||c[2]!=0.f))?1u:0u):2u;
        }
        if(!adaptiveMaskValid_||maskKey!=adaptiveLightKey_){
            lightIndexReady_=false;
            if(requestIndex){
                try {
                    std::vector<lumatrace_adaptive::LightMask> masks;
                    zeroTriangles_=lumatrace_adaptive::classify(adaptiveBounds_,triangleCount_,p.lights,p.colors,p.counts[3],zeroMask_,&masks);
                    lightIndexReady_=updateLightIndex(context,masks);
                }catch(const std::bad_alloc&){lightIndexReady_=false;}
                 catch(const std::length_error&){lightIndexReady_=false;}
            }
            // Allocation failure degrades to complete light scanning, never to
            // a truncated or stale index.
            if(!lightIndexReady_)
                zeroTriangles_=lumatrace_adaptive::classify(adaptiveBounds_,triangleCount_,p.lights,p.colors,p.counts[3],zeroMask_);
            adaptiveLightKey_=maskKey;adaptiveMaskValid_=true;
        }
        // Auto LT1 indexing changes only the compute path; leave the legacy
        // raster adaptive indicator untouched. Failed index allocation falls
        // back to the original full light scan.
        p.geometryLayout[1]=adaptiveEnabled_||(requestIndex&&lightIndexReady_)?1u:0u;
        if(p.geometryLayout[1])std::memcpy(p.adaptiveZero,zeroMask_.data(),sizeof(p.adaptiveZero));
        p.geometryLayout[3]=requestIndex&&lightIndexReady_?1u:0u;
    }
    if(!dispatchSurface(context,vertexStream,indices,scene,cpu,bvh,p,error))return false;
    // CSShadeTriangles reads only Counts, Lights, Colors, GeometryLayout
    // and AdaptiveZero. The sun, probe dimensions and texture layers belong
    // to the GI probe cache, not to local-light barycenter visibility.
    Params local{};
    std::memcpy(local.counts,p.counts,sizeof(local.counts));
    std::memcpy(local.lights,p.lights,sizeof(local.lights));
    std::memcpy(local.colors,p.colors,sizeof(local.colors));
    std::memcpy(local.cones,p.cones,sizeof(local.cones));
    std::memcpy(local.geometryLayout,p.geometryLayout,sizeof(local.geometryLayout));
    std::memcpy(local.adaptiveZero,p.adaptiveZero,sizeof(local.adaptiveZero));
    std::memcpy(local.surfaceControls,p.surfaceControls,sizeof(local.surfaceControls));
    CacheKey localKey{},fullKey{};
    std::memcpy(localKey.data(),&local,sizeof(local));
    std::memcpy(fullKey.data(),&p,sizeof(p));
    auto upload=[&](const Params& params){
        if(!uploadParams(context,params)){error=L"Upload constantes LumaTrace impossible.";return false;}
        return true;
    };
    auto unbind=[&](){
        ID3D11ShaderResourceView* ns[24]{};ID3D11UnorderedAccessView* nu[3]{};ID3D11SamplerState* sm[1]{};
        context->CSSetUnorderedAccessViews(0,3,nu,nullptr);context->CSSetShaderResources(0,24,ns);
        context->CSSetSamplers(0,1,sm);context->CSSetShader(nullptr,nullptr,0);
    };
    ID3D11Buffer* constants[]={paramsBuffer_.Get()};
    const bool sameLocal=localKey==radianceKey_;
    std::vector<uint32_t> dirtyGroups,dirtyProbes;
    bool sparse=partialRadiancePending_ && sameLocal && !surfaceReady() && lightGroupsShader_ && lightGroupsView_;
    bool sparseProbes=partialProbesPending_ && sparse && fullKey==probeKey_ &&
        probeAlbedoKey_==albedo && probePreservedKey_==preserved &&
        p.sunColor[3]<=0.f && dirtyProbesShader_ && dirtyProbesView_;
    if(sparse) {
        try {
            sparse=lightUpdates_.select(p.lights,p.colors,p.counts[3],dirtyGroups);
            // Dense updates use the existing full dispatch. The 75% threshold
            // is a conservative starting point pending hardware profiling.
            if(sparse && dirtyGroups.size()*4>=lightUpdates_.groups.size()*3)sparse=false;
            if(sparseProbes)sparseProbes=sparse && lightUpdates_.selectProbes(
                p.probeOrigin,p.probeSpan,dirtyGroups,dirtyProbes);
            if(sparseProbes && dirtyProbes.size()*4>=720u*3u)sparseProbes=false;
        } catch(...) {sparse=false;sparseProbes=false;}
    }
    if(!sparse)sparseProbes=false;
    if(!radianceCacheValid_||localKey!=radianceKey_){
        if(!upload(p))return false;
        ID3D11ShaderResourceView* noRadiance[]={nullptr};context->PSSetShaderResources(7,1,noRadiance);
        ID3D11ShaderResourceView* srvs[15]={vertexStream,orderSrv_.Get(),bvhSrv_.Get(),nullptr,nullptr,nullptr,nullptr,indices,nullptr,p.geometryLayout[3]?lightIndexSrv_.Get():nullptr,surfaceReady()?surfaceMapSrv_.Get():nullptr,nullptr,nullptr,nullptr,nullptr};
        ID3D11UnorderedAccessView* uavs[]={radianceUav_.Get()};
        context->CSSetShader(sparse?lightGroupsShader_.Get():shader_.Get(),nullptr,0);context->CSSetConstantBuffers(0,1,constants);
        context->CSSetShaderResources(0,15,srvs);ID3D11ShaderResourceView* ray=sharedRaySrv_.Get();context->CSSetShaderResources(15,1,&ray);bindRayInstances(context);context->CSSetUnorderedAccessViews(0,1,uavs,nullptr);
        if(sparse) {
            if(!dirtyGroups.empty()) {
                const D3D11_BOX range{0,0,0,UINT(dirtyGroups.size()*4),1,1};
                context->UpdateSubresource(lightGroupsBuffer_.Get(),0,&range,dirtyGroups.data(),0,0);
                ID3D11ShaderResourceView* groups=lightGroupsView_.Get();context->CSSetShaderResources(22,1,&groups);
                context->Dispatch(4,UINT(dirtyGroups.size()),1);
            }
        } else context->Dispatch((triangleCount_+63)/64,1,1);
        unbind();
        radianceKey_=localKey;radianceCacheValid_=true;probeCacheValid_=false;++lightGeneration_;
    }else radianceReused_=true;
    if(probes&&(!probeCacheValid_||fullKey!=probeKey_||probeAlbedoKey_!=albedo||probePreservedKey_!=preserved)){
        probeCacheValid_=false;
        ID3D11ShaderResourceView* noProbes[2]{};context->PSSetShaderResources(4,2,noProbes);
        if(sparseProbes && !dirtyProbes.empty()) {
            const D3D11_BOX range{0,0,0,UINT(dirtyProbes.size()*4),1,1};
            context->UpdateSubresource(dirtyProbesBuffer_.Get(),0,&range,dirtyProbes.data(),0,0);
        }
        for(uint32_t mode=0;mode<2;++mode){
            p.probeDims[3]=mode;
            if(sparseProbes && dirtyProbes.empty())continue;
            if(sparseProbes)p.geometryLayout[2]=UINT(dirtyProbes.size());
            if(!upload(p)){unbind();return false;}
            ID3D11ShaderResourceView* srvs[15]={vertexStream,orderSrv_.Get(),bvhSrv_.Get(),
                radianceSrv_.Get(),albedo,preserved?preserved:albedo,mode?coarseSrv_.Get():nullptr,indices,nullptr,p.geometryLayout[3]?lightIndexSrv_.Get():nullptr,
                surfaceReady()?surfaceMapSrv_.Get():nullptr,surfaceReady()?surfaceChartsSrv_.Get():nullptr,nullptr,nullptr,surfaceReady()?surfaceAtlasSrv_.Get():nullptr};
            ID3D11UnorderedAccessView* uavs[3]={nullptr,mode?probeUav_.Get():nullptr,mode?nullptr:coarseUav_.Get()};
            context->CSSetShader(sparseProbes?dirtyProbesShader_.Get():probeShader_.Get(),nullptr,0);context->CSSetConstantBuffers(0,1,constants);
            context->CSSetSamplers(0,1,&sampler);context->CSSetShaderResources(0,15,srvs);ID3D11ShaderResourceView* ray=sharedRaySrv_.Get();context->CSSetShaderResources(15,1,&ray);bindRayInstances(context);
            context->CSSetUnorderedAccessViews(0,3,uavs,nullptr);
            if(sparseProbes) {
                ID3D11ShaderResourceView* probesView=dirtyProbesView_.Get();context->CSSetShaderResources(23,1,&probesView);
                context->Dispatch((UINT(dirtyProbes.size())+63u)/64u,1,1);
            } else context->Dispatch((12u*5u*12u+63u)/64u,1,1);
            unbind();
        }
        p.geometryLayout[2]=0;
        probeKey_=fullKey;probeAlbedoKey_=albedo;probePreservedKey_=preserved;probeCacheValid_=true;
    }else if(probes)probeReused_=true;
    partialRadiancePending_=partialProbesPending_=false;
    if(extendedReady())extendedParams_=p;
    return true;
}
#include "m3d_lumatrace2_gpu_d3d11.inl"
#include "m3d_lumatrace15_gpu_d3d11.inl"
} } // namespace m3d::lumatrace_gpu

#endif // _WIN32

