#if defined(_WIN32)
#ifndef M3D_LUMATRACE_GPU_D3D11_H
#define M3D_LUMATRACE_GPU_D3D11_H

#include "m3d_lumatrace_cpu.h"
#include "m3d_lumatrace_instances.h"
#include "m3d_lumatrace_light_updates.h"
#include "m3d_lumatrace_adaptive.h"
#include "m3d_lumatrace2_plan.h"
#include "m3d_lumatrace2_safety.h"
#include "m3d_lumatrace15_plan.h"
#include "m3d_lt25_upload_memo.h"
#include <new>
#include <stdexcept>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3d11.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <vector>

namespace m3d { namespace lumatrace_gpu {
using Microsoft::WRL::ComPtr;

// Owns only LumaTrace's D3D11 compute resources and dispatch. Raster geometry,
// swapchain, presentation and CPU BVH construction remain separate modules.
class Compute {
public:
    bool prepare(ID3D11Device* device,const LumaTraceBvh4& bvh,
                 const LumaTraceCpuScene& cpuScene,const Scene& scene,bool adaptive,std::wstring& error);
    bool dispatch(ID3D11DeviceContext* context,ID3D11ShaderResourceView* vertexStream,
                  ID3D11ShaderResourceView* indices,const Scene& scene,ID3D11ShaderResourceView* albedo,
                  ID3D11ShaderResourceView* preserved,ID3D11SamplerState* sampler,
                  const std::array<int32_t,256>& layers,bool probes,bool adaptive,std::wstring& error,
                  const LumaTraceCpuScene* cpu=nullptr,const LumaTraceBvh4* bvh=nullptr,uint32_t splitCount=0);
    const lumatrace_adaptive::Mask& zeroMask() const noexcept { return zeroMask_; }
    uint32_t zeroTriangles() const noexcept { return zeroTriangles_; }
    uint32_t triangleCount() const noexcept { return triangleCount_; }
    bool adaptiveEnabled() const noexcept { return adaptiveEnabled_; }
    // Nodes retain original Scene::order leaf ranges; the opaque remap is
    // deliberately not exposed as the optical primitive list.
    ID3D11ShaderResourceView* bvhSrv() const noexcept { return bvhSrv_.Get(); }
    void setSharedRayGeometry(ID3D11ShaderResourceView* view) noexcept {sharedRaySrv_=view;}
    ID3D11ShaderResourceView* radianceSrv() const noexcept { return radianceSrv_.Get(); }

    ID3D11ShaderResourceView* probeSrv() const noexcept { return probeSrv_.Get(); }
    V probeOrigin() const noexcept { return origin_; }
    V probeInvSpan() const noexcept { return {1.f/span_.x,1.f/span_.y,1.f/span_.z}; }
    bool configureExtended(ID3D11Device* device,const Scene& scene,const LumaTraceBvh4& bvh,const LumaTraceCpuScene& cpu,bool enabled,bool areaPolicy,std::wstring& error);
    bool dispatchExtended(ID3D11DeviceContext* context,ID3D11ShaderResourceView* vertices,ID3D11ShaderResourceView* indices,V eye,std::wstring& error,const lumatrace2::ScreenView* screen=nullptr);
    bool extendedReady() const noexcept {return bool(extendedMapSrv_);}
    bool extendedPending() const noexcept {return extendedReady()&&extendedPlan_.pending;}
    bool extendedScreenActive() const noexcept {return extendedReady()&&extendedPlan_.screenActive;}
    uint32_t extendedAppliedBudget() const noexcept {return extendedReady()?extendedPlan_.appliedScreenBudget:0u;}
    uint32_t extendedSubmitted() const noexcept {return uint32_t(extendedPlan_.work.size());}
    uint32_t extendedCapacity() const noexcept {return uint32_t(extendedPlan_.valid.size());}
    uint32_t extendedCached() const noexcept {return extendedPlan_.cachedSlots;}
    uint32_t extendedActive() const noexcept {return extendedPlan_.activeSlots;}
    uint32_t extendedDesired() const noexcept {return extendedPlan_.desiredSlots;}
    uint32_t extendedIncidentReceivers() const noexcept {return extendedPlan_.incidentReceivers;}
    uint32_t extendedCandidateCount() const noexcept {return uint32_t(extendedPlan_.states.size());}
    std::array<uint32_t,5> extendedLevelCounts() const noexcept {
        std::array<uint32_t,5> counts{};
        if(!extendedReady())return counts;
        counts[0]=adaptiveEnabled_?std::min(zeroTriangles_,triangleCount_):0u;
        uint32_t remaining=triangleCount_-counts[0];
        for(unsigned k=2;k<=4;++k){counts[k]=std::min(remaining,extendedPlan_.requestedHigher[k]);remaining-=counts[k];}
        counts[1]=remaining;
        return counts;
    }
    ID3D11ShaderResourceView* extendedMapSrv() const noexcept{return extendedMapSrv_.Get();}
    ID3D11ShaderResourceView* extendedRadianceSrv() const noexcept{return extendedRadianceSrv_.Get();}
    ID3D11ShaderResourceView* extendedStateSrv() const noexcept{return extendedStateSrv_.Get();}
    ID3D11ShaderResourceView* extendedSampleStateSrv() const noexcept{return extendedSampleStateSrv_.Get();}
    bool configureSurface(ID3D11Device* device,const Scene& scene,const LumaTraceCpuScene& cpu,const LumaTraceBvh4& bvh,bool enabled,std::wstring& error);
    bool surfaceReady() const noexcept {return bool(surfaceMapSrv_)&&bool(surfaceAtlasSrv_);}
    void protectSurfaceGroups(uint32_t (&mask)[lumatrace_adaptive::maskWords]) const noexcept {
        if(surfaceReady())for(size_t i=0;i<lumatrace_adaptive::maskWords;++i)mask[i]&=~surfacePlan_.mappedGroups[i];
    }
    uint32_t surfaceActiveCount() const noexcept{return surfacePlan_.activeAtlasCount;}
    uint32_t surfaceChartCount() const noexcept {return surfaceReady()?uint32_t(surfacePlan_.charts.size()):0u;}
    uint32_t surfaceMapped() const noexcept {return surfaceReady()?surfacePlan_.mapped:0u;}
    uint32_t surfaceVisibilityCells() const noexcept {return surfaceReady()&&surfaceVisibilityUpdated_?surfacePlan_.visibility:0u;}
    uint32_t surfaceLightJobs() const noexcept {return surfaceReady()?uint32_t(surfacePlan_.jobs.size()):0u;}
    uint64_t surfaceRayCap() const noexcept {return surfaceReady()&&surfaceUpdated_?surfacePlan_.rayCap:0u;}
    uint64_t surfaceBudgetChecks() const noexcept {return surfaceReady()&&surfaceUpdated_?surfacePlan_.budgetChecks:0u;}
    uint64_t surfaceBlockerChecks() const noexcept {return surfaceReady()&&surfaceUpdated_?surfacePlan_.blockerChecks:0u;}
    bool surfaceUpdated() const noexcept {return surfaceReady()&&surfaceUpdated_;}
    ID3D11ShaderResourceView* surfaceMapSrv() const noexcept{return surfaceMapSrv_.Get();}
    ID3D11ShaderResourceView* surfaceChartsSrv() const noexcept{return surfaceChartsSrv_.Get();}
    ID3D11ShaderResourceView* surfaceAtlasSrv() const noexcept{return surfaceAtlasSrv_.Get();}
    void resetSurface() noexcept;
    void resetExtended() noexcept;
    void reset() noexcept;
    void beginUploadFrame() noexcept {paramsMemo_.beginFrame();radianceReused_=probeReused_=surfaceReused_=false;}
    bool radianceReused()const noexcept{return radianceReused_;}
    bool probeReused()const noexcept{return probeReused_;}
    bool surfaceReused()const noexcept{return surfaceReused_;}
    lt25::UploadCounts uploadCounts()const noexcept{return paramsMemo_.counts();}
private:
    struct alignas(16) Params {
        uint32_t counts[4];
        float lights[lumatrace_adaptive::maxLocalLights][4],colors[lumatrace_adaptive::maxLocalLights][4];
        uint32_t probeDims[4];
        float probeOrigin[4],probeSpan[4],sunDirection[4],sunColor[4];
        uint32_t preservedLayers[64][4];
        uint32_t geometryLayout[4];
        uint32_t adaptiveZero[512];
        uint32_t surfaceControls[4];
        float cones[lumatrace_adaptive::maxLocalLights][4];
    };
    static_assert(sizeof(Params)==15488 && sizeof(Params)<=65536,"LumaTrace HLSL constant packing");
    lt25::UploadMemo<Params> paramsMemo_;
    bool radianceReused_=false,probeReused_=false,surfaceReused_=false;
    bool uploadParams(ID3D11DeviceContext* context,const Params& p);

    bool makeStructuredBuffer(ID3D11Device* device,const void* data,size_t count,
                              UINT stride,UINT bind,D3D11_USAGE usage,
                              ComPtr<ID3D11Buffer>& output);
    bool makeSrv(ID3D11Device* device,ID3D11Buffer* buffer,UINT count,
                 ComPtr<ID3D11ShaderResourceView>& output);
    // t16..t21 are reserved for the optional two-level ray traversal.
    lt_instances::Acceleration rayInstances_;
    std::array<ComPtr<ID3D11Buffer>,6> rayBuffers_;
    std::array<ComPtr<ID3D11ShaderResourceView>,6> rayViews_;
    bool rayShaderVariant_=false,rayInstancesEnabled_=false;
    lt_light_updates::Tracker lightUpdates_;
    ComPtr<ID3D11ComputeShader> lightGroupsShader_,dirtyProbesShader_;
    ComPtr<ID3D11Buffer> lightGroupsBuffer_,dirtyProbesBuffer_;
    ComPtr<ID3D11ShaderResourceView> lightGroupsView_,dirtyProbesView_;
    bool partialRadiancePending_=false,partialProbesPending_=false;
    void resetLightUpdates() noexcept;
    void resetRayInstances() noexcept;
    void prepareRayInstances(ID3D11Device* device,ID3D11DeviceContext* context,
                             const Scene& scene,const LumaTraceCpuScene& cpu,
                             const LumaTraceBvh4& bvh,bool refit) noexcept;
    void bindRayInstances(ID3D11DeviceContext* context) const;
    ComPtr<ID3D11Buffer> bvhBuffer_,orderBuffer_,radianceBuffer_,paramsBuffer_;
    ComPtr<ID3D11ShaderResourceView> sharedRaySrv_;
    ComPtr<ID3D11ShaderResourceView> bvhSrv_,orderSrv_,radianceSrv_,probeSrv_,coarseSrv_;
    ComPtr<ID3D11UnorderedAccessView> radianceUav_,probeUav_,coarseUav_;
    ComPtr<ID3D11Texture3D> probeTexture_,coarseTexture_;
    V origin_{},span_{1,1,1};
    ComPtr<ID3D11ComputeShader> shader_,probeShader_;
    using CacheKey=std::array<uint32_t,sizeof(Params)/sizeof(uint32_t)>;
    CacheKey radianceKey_{},probeKey_{};
    ID3D11ShaderResourceView* probeAlbedoKey_=nullptr;
    ID3D11ShaderResourceView* probePreservedKey_=nullptr;
    uint32_t triangleCount_=0,nodeCount_=0,orderCount_=0;
    uint64_t sceneIdentity_=0,sceneRevision_=0,geometryRevision_=0;
    bool radianceCacheValid_=false,probeCacheValid_=false;
    std::vector<lumatrace_adaptive::Bounds> adaptiveBounds_;
    lumatrace_adaptive::Mask zeroMask_{};
    using LightIndexKey=std::array<uint32_t,1+5*lumatrace_adaptive::maxLocalLights>;
    LightIndexKey adaptiveLightKey_{};
    ComPtr<ID3D11Buffer> lightIndexBuffer_;
    ComPtr<ID3D11ShaderResourceView> lightIndexSrv_;
    bool lightIndexReady_=false,lightOverflowReported_=false;
    bool updateLightIndex(ID3D11DeviceContext* context,const std::vector<lumatrace_adaptive::LightMask>& masks);
    bool adaptiveEnabled_=false,adaptiveMaskValid_=false,adaptiveBoundsPrepared_=false;
    uint32_t zeroTriangles_=0;
    bool allocateExtendedResources(ID3D11Device* device);
    bool fallbackExtended(ID3D11Device* device,ID3D11DeviceContext* context,bool areaPolicy,const wchar_t* reason,std::wstring& error);
    static uint32_t extendedWorkBudget();
    bool submitExtendedWork(ID3D11DeviceContext* context,ID3D11ShaderResourceView* vertices,
                            ID3D11ShaderResourceView* indices,std::wstring& error);
    void publishExtendedState(ID3D11DeviceContext* context);
    bool dispatchSurface(ID3D11DeviceContext* context,ID3D11ShaderResourceView* vertices,ID3D11ShaderResourceView* indices,
                         const Scene& scene,const LumaTraceCpuScene* cpu,const LumaTraceBvh4* bvh,Params& p,std::wstring& error);
    lumatrace15::Plan surfacePlan_;
    CacheKey surfaceKey_{};
    bool surfaceConfigured_=false,surfaceCacheValid_=false,surfaceUpdated_=false,surfaceVisibilityUpdated_=false;
    bool surfaceRefitPending_=false;
    std::vector<lumatrace15::ChartGPU> surfacePreviousCharts_;
    std::vector<lumatrace15::JobGPU> surfacePreviousJobs_;
    ID3D11ShaderResourceView* surfaceVertexKey_=nullptr;
    ID3D11ShaderResourceView* surfaceIndexKey_=nullptr;
    ID3D11ShaderResourceView* surfaceRayKey_=nullptr;
    ComPtr<ID3D11Buffer> surfaceMap_,surfaceCharts_,surfaceJobs_,surfaceVisibility_;
    ComPtr<ID3D11Texture2D> surfaceAtlas_;
    ComPtr<ID3D11ShaderResourceView> surfaceMapSrv_,surfaceChartsSrv_,surfaceJobsSrv_,surfaceVisibilitySrv_,surfaceAtlasSrv_;
    ComPtr<ID3D11UnorderedAccessView> surfaceVisibilityUav_,surfaceAtlasUav_;
    ComPtr<ID3D11ComputeShader> surfaceVisShader_,surfaceAtlasShader_;
    lumatrace2::Plan extendedPlan_;
    Params extendedParams_{};
    uint64_t lightGeneration_=0;
    bool extendedConfigured_=false,extendedAreaPolicy_=false;
    ComPtr<ID3D11Buffer> extendedMap_,extendedRadiance_,extendedWork_,extendedState_,extendedSampleState_;
    ComPtr<ID3D11ShaderResourceView> extendedMapSrv_,extendedRadianceSrv_,extendedWorkSrv_,extendedStateSrv_,extendedSampleStateSrv_;
    ComPtr<ID3D11UnorderedAccessView> extendedUav_;
    ComPtr<ID3D11ComputeShader> extendedShader_;
};

} } // namespace m3d::lumatrace_gpu

#endif // M3D_LUMATRACE_GPU_D3D11_H
#endif // _WIN32
