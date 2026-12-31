#include "m3d_engine.h"
#include "../../../../engine/render/optical_runtime_options.h"
#include "../../../../engine/render/function_profile.h"
#include "m3d_zshadow005.h"
#include "m3d_shadow_upload_rows.h"
#include <optional>
#include "m3d_static_geometry_prepare.h"
#include "m3d_nru_learning013.h"
#include "m3d_surface_continuity.h"
#include "m3d_gi_bake.h"
#include "m3d_lumatrace_bvh4.h"
#include "m3d_directx11_raster_shader.h"
#include "m3d_zflow_r027_specialize.h"
#include "m3d_directx11_sky_shader.h"
#include "m3d_directx11_composite_shader.h"
#include "m3d_directx11_mesh.h"
#include "m3d_object_draw_spans.h"
#include "m3d_object_occlusion.h"
#include "m3d_generic_instances.h"
#include "m3d_raster_updates.h"
#include "m3d_lumatrace_motion_layout.h"
#include "m3d_lt2_visibility.h"
#include "m3d_lt25_upload_memo.h"
#include "m3d_lt25_depth_order.h"
#include "m3d_lt2_geometry001.h"
#include "m3d_genesis002.h"
#include "m3d_lt2_experimental004.h"
#include "m3d_dx11_r001.h"
#include "m3d_dx11_readback.h"
#include "m3d_dx11_emission.h"
#include "m3d_zmaterial.h"
#include "m3d_raster_material.h"
#include "m3d_raster_material_cache.h"
#include "m3d_raster_light_pack.h"
#include "m3d_raster_quality.h"
#include "m3d_raster_lights.h"
#include "m3d_scene_resource_policy.h"
#include "m3d_zreflect_runtime.h"
#include "../../../../v17/weather/clouds.h"

// Backend-independent state, compiled on every supported platform.
namespace m3d {
namespace {
// Single atomic configuration word: host and GUI may update quality while
// the dedicated GPU worker is rendering. Each frame gets one full snapshot.
// Bits: 0..7 MSAA, 8..15 anisotropy, 16..31 LOD quality percent,
// 32 culling, 33 LOD.
constexpr uint64_t defaultQualityBits=4ull|(16ull<<8)|(100ull<<16)|(1ull<<32)|(1ull<<33);
std::atomic<uint64_t> gpuQualityBits{defaultQualityBits};
// -1 = legacy environment-driven benchmark; GUI sets 0 at idle, 1 only on motion.
// A single atomic snapshot per submitted frame avoids UI/worker environment races.
std::atomic<int> peripheralOverride{-1};
// -1 preserves command-line/environment benchmark mode; GUI uses atomic override.
std::atomic<int> lumaTrace2Override{-1};
// Opt-in: keep all reference benchmarks and pre-existing renders pixel-exact.
std::atomic<bool> hybridLighting{false};
// Separate, independently reversible display-referred highlight compression.
std::atomic<bool> filmicTonemap{false};
// Corrected linear-energy material lighting (core OFF for parity, GUI ON).
std::atomic<bool> colorEnergyBalance{false};
std::atomic<float> colorExposure{1.f};
std::atomic<float> cloudTimeScale{1.f};
std::atomic<bool> rasterCloudsEnabled{true};
// The GUI sets this to scene.json.m3dgi. Updated only on user action or
// scene loading; render worker snapshots it when creating its probe texture.
std::mutex giPathMutex;
std::filesystem::path giFilePath;
std::atomic<uint64_t> giFileRevision{1};
std::atomic<bool> giTableLoaded{false};
using raster_quality::packQuality;
using raster_quality::unpackQuality;

}
RasterQualitySettings rasterQualityProfile(RasterQualityProfile preset){
    RasterQualitySettings q;
    switch(preset){
    case RasterQualityProfile::Performance:
        q.msaaSamples=1;q.anisotropy=2;q.lodQualityPercent=60;break;
    case RasterQualityProfile::Balanced:
        q.msaaSamples=2;q.anisotropy=8;q.lodQualityPercent=85;break;
    case RasterQualityProfile::High:
        q.msaaSamples=4;q.anisotropy=16;q.lodQualityPercent=100;break;
    case RasterQualityProfile::Ultra:
        q.msaaSamples=8;q.anisotropy=16;q.lodQualityPercent=200;
        q.dynamicLod=false;break;
    }
    return q;
}
RasterQualitySettings rasterQualitySettings(){
    return unpackQuality(gpuQualityBits.load(std::memory_order_acquire));
}
bool rasterHybridLightingEnabled(){return hybridLighting.load(std::memory_order_acquire);}
void setRasterHybridLightingEnabled(bool enabled){hybridLighting.store(enabled,std::memory_order_release);}
bool rasterFilmicTonemapEnabled(){return filmicTonemap.load(std::memory_order_acquire);}
void setRasterFilmicTonemapEnabled(bool enabled){filmicTonemap.store(enabled,std::memory_order_release);}
bool rasterColorEnergyBalanceEnabled(){return colorEnergyBalance.load(std::memory_order_acquire);}
void setRasterColorEnergyBalanceEnabled(bool enabled){colorEnergyBalance.store(enabled,std::memory_order_release);}
float rasterColorExposure(){return colorExposure.load(std::memory_order_acquire);}
void setRasterColorExposure(float x){colorExposure.store(clampf(x,.65f,1.45f),std::memory_order_release);}
void setRasterGiCachePath(const std::filesystem::path& file){
    {std::lock_guard<std::mutex> lock(giPathMutex);giFilePath=file;}
    giFileRevision.fetch_add(1,std::memory_order_acq_rel);
    giTableLoaded.store(false,std::memory_order_release);
}
bool rasterGiCacheLoaded(){return giTableLoaded.load(std::memory_order_acquire);}
std::filesystem::path rasterGiCachePath(){
    std::lock_guard<std::mutex> lock(giPathMutex);
    return giFilePath;
}
void setRasterPeripheralMultiresOverride(int mode){
    peripheralOverride.store(std::clamp(mode,-1,1),std::memory_order_release);
}
void setLumaTrace2Enabled(bool enabled){lumaTrace2Override.store(enabled?1:0,std::memory_order_relaxed);}
int setLumaTraceProfileForCurrentThread(int profile) noexcept {
    const int old=lt25::profileOverride;
    lt25::profileOverride=profile;
    return old;
}
void setRasterCloudTimeScale(float x){
    cloudTimeScale.store(std::clamp(x,0.f,480.f),std::memory_order_release);
}
void setRasterCloudsEnabled(bool enabled){rasterCloudsEnabled.store(enabled,std::memory_order_release);}
bool setRasterQualitySettings(const RasterQualitySettings& q,std::wstring& error){
    const auto validSample=q.msaaSamples==1||q.msaaSamples==2||q.msaaSamples==4||q.msaaSamples==8;
    const auto validAniso=q.anisotropy==1||q.anisotropy==2||
        q.anisotropy==4||q.anisotropy==8||q.anisotropy==16;
    if(!validSample||!validAniso||q.lodQualityPercent<50||q.lodQualityPercent>200){
        error=L"Réglages raster invalides : MSAA 1/2/4/8, anisotropie 1/2/4/8/16, LOD 50..200%.";
        return false;
    }
    gpuQualityBits.store(packQuality(q),std::memory_order_release);
    return true;
}

} // namespace m3d

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <d3d11_1.h>
#include "m3d_lt25_constant_ranges.h"
#include "m3d_lt25_depth_order.h"
#include <dxgi1_4.h>
#include <d3dcompiler.h>
#include "m3d_dx11_shader_cache.h"
#include "m3d_ssr_d3d11.h"
#include "m3d_surface_effects_d3d11.h"
#include <wrl/client.h>
#include "m3d_lumatrace_gpu_d3d11.h"
#include "m3d_escargot_trace_d3d11.h"
#include "m3d_escargot_raster_d3d11.h"
#include "m3d_escargot_projected_d3d11.h"
#include "m3d_escargot_pack_d3d11.h"
#include "m3d_zmemory_light_grid_d3d11.h"
#include "m3d_zmemory_vertex.h"
#include "m3d_zmemory006.h"
#include "m3d_zmemory_timing_d3d11.h"
#include "m3d_genesis008_d3d11.h"
#include "m3d_genesis010_d3d11.h"
#include <cstddef>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <array>
#include <atomic>
#include <deque>
#include <cmath>
#include <limits>
#include <unordered_map>
#include "m3d_dx11_atmosphere.h"
#include "../../../../engine/atmosphere/runtime_weather.h"

using Microsoft::WRL::ComPtr;

namespace m3d::lt2 {
static thread_local const FrameContext* activeFrameContext=nullptr;
void setFrameContext(const FrameContext* frame) noexcept {activeFrameContext=frame;}
}

namespace m3d {
namespace {
using d3d11::GpuVertex;
using d3d11::TransparentTriangle;
using d3d11::MeshBuilder;
using d3d11::DrawChunk;
using d3d11::makeFoliageTemplate;
using d3d11::uvScaleForMaterial;
using d3d11::visibleChunk;
struct EscargotInput {const std::vector<float>* color;const std::vector<float>* meta;int w,h;const std::vector<float>* packet=nullptr;bool resident=false;const EscargotPacketBuild* build=nullptr;EscargotBuildTiming* buildTiming=nullptr;bool rasterOnly=false;};
thread_local const EscargotInput* escargotInput=nullptr;
struct HourlyIrradiance { V sky,bounce,sun; };
// Bake 25 half-hour samples once. This is a temporal irradiance LUT, not
// a substitute for fully ray-traced light transport. Spatial influence comes
// from the separate scene-dependent ray-sampled volume below.
HourlyIrradiance irradianceAt(float hour){
    static const auto samples=[](){
        std::array<HourlyIrradiance,25> lut{};
        for(int i=0;i<25;++i){
            const float h=7.f+float(i)*.5f;
            const float day=std::max(0.f,std::sin(PI*clampf((h-6.f)/13.f,0.f,1.f)));
            const float dusk=clampf(1.f-std::abs(h-18.3f)/2.3f,0.f,1.f);
            const float dawn=clampf(1.f-std::abs(h-7.1f)/1.8f,0.f,1.f);
            const float warm=std::max(dusk,dawn*.72f);
            lut[i].sky={.08f+day*(.27f+.05f*warm),
                        .10f+day*(.31f-.02f*warm),
                        .15f+day*(.37f-.16f*warm)};
            lut[i].bounce={.13f+day*(.10f+.22f*warm),
                           .10f+day*(.10f+.08f*warm),
                           .08f+day*(.11f-.05f*warm)};
            lut[i].sun={1.f,1.f-.14f*warm,1.f-.32f*warm};
        }
        return lut;
    }();
    const float u=clampf((hour-7.f)*2.f,0.f,24.f);
    const size_t i=size_t(u);
    const size_t j=std::min<size_t>(i+1,24);
    const float a=u-float(i);
    return {samples[i].sky*(1.f-a)+samples[j].sky*a,
            samples[i].bounce*(1.f-a)+samples[j].bounce*a,
            samples[i].sun*(1.f-a)+samples[j].sun*a};
}

struct GpuVertexLuma {
    float p[3];
    uint32_t normalPacked;
    float uv[2];
    uint32_t material,primitiveId,receiverId;
};
static_assert(sizeof(GpuVertexLuma)==surface_continuity::lumaVertexStride,"LumaTrace packed vertex layout");
static_assert(offsetof(GpuVertexLuma,normalPacked)==12 && offsetof(GpuVertexLuma,uv)==16 && offsetof(GpuVertexLuma,material)==24 && offsetof(GpuVertexLuma,primitiveId)==28 && offsetof(GpuVertexLuma,receiverId)==32,"LumaTrace raw stream offsets");
uint32_t packLumaNormal(const float n[3]){
    const auto pack=[](float v)->uint32_t{
        const uint32_t q=uint32_t(std::lround((std::clamp(v,-1.f,1.f)*0.5f+0.5f)*1023.f));
        return q&0x3ffu;
    };
    return pack(n[0])|(pack(n[1])<<10)|(pack(n[2])<<20);
}
// Box geometry is immutable and shared. Per-object bounds/materials occupy
// 32 bytes instead of duplicating 36 vertex records (~1.3 kB) per box.
struct GpuBoxInstance {
    float lo[3], uvScale;
    float hi[3]; uint32_t material;
    float size[3]; uint32_t uvMode;
};
static_assert(sizeof(GpuBoxInstance)==48,"D3D11 per-instance layout must be 48 bytes");
// Ellipsoids use a single dynamic instance buffer per frame. Three immutable
// unit-sphere meshes provide GPU LOD without regenerating scene geometry.
struct GpuEllipseInstance {
    float center[3];uint32_t material;
    float radii[3];float padding;
};
static_assert(sizeof(GpuEllipseInstance)==32,"D3D11 ellipsoid instance size");
struct ZReflectTarget {
    ComPtr<ID3D11Texture2D> tex,depth;
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11DepthStencilView> dsv;
    ComPtr<ID3D11ShaderResourceView> srv;
    int w=0,h=0;
};
struct FrameConstants {
    float eye[3], tanHalf;
    float forward[3], aspect;
    float right[3], nearPlane;
    float up[3], farPlane;
    float light[3], ambient;
    float sky[3]; uint32_t materialCount;
    float shadowBase[3], shadowSpan;
    float shadowRight[3], shadowDist;
    float shadowUp[3], shadowSize;
    float materialGlow[256][4];
    float materialSpecular[256][4];
    float materialOpacity[256][4];
    float materialDiffuse[256][4];
    float materialEmission[256][4];
    float materialTextureDetail[256][4];
    float lightPositionRadius[256][4];
    float lightColorIntensity[256][4];
    uint32_t lightCount; float padding[3];
    float indirectSky[4];
    float indirectBounce[4];
    float indirectSun[4];
    float probeOrigin[4];
    float probeInvSpan[4];
    float hybridControls[4];
    float colorControls[4];
    float peripheralControls[4];
    float reflectionControls[4];
    uint32_t adaptiveZero[512];
    float zClip[4]; // inward plane, zero outside secondary passes
    float zPlaneIds[4]; // slot IDs + 1, count, secondary flag
    float zEye[2][4],zForward[2][4],zRight[2][4],zUp[2][4];
    uint32_t lt2Bounds[4]; // triangle, candidate, sample, packed vertex counts
    uint32_t lt2IndexBounds[4]; // index count, reserved
    float zShadowDirection[4],zShadowDualRight[4],zShadowDualUp[4];
    float zLightCone[256][4];
    float zShadowGlobal[4];
    float unitLight[4];
};
static_assert(sizeof(FrameConstants)%16==0 && sizeof(FrameConstants)<=65536,"DX11 frame constant buffer limits");

// Independent sky constants avoid disturbing the existing PBR/shadow shader layout.
struct CloudConstants {
    float forward[3],tanHalf;
    float right[3],aspect;
    float up[3],pad0;
    float sun[3],day;
    float zenith[3],opacity;
    float horizon[3],coverage;
    float wind[4];
};



// World-locked, hemispherical cirrus. The procedural field is evaluated only
// on uncovered background pixels; its cloud mask is never applied over objects.



// Explicit benchmark-only synchronous GPU timestamps; production submission
// remains asynchronous. Completion event is independent of timestamp support.
class EscargotFrameProfile {
    using Clock=std::chrono::steady_clock;
    ID3D11DeviceContext* c_=nullptr;
    ComPtr<ID3D11Query> disjoint_,event_;
    std::array<ComPtr<ID3D11Query>,5> ticks_;
    bool timed_=false,open_=false;
public:
    EscargotFrameProfile(ID3D11Device* d,ID3D11DeviceContext* c,bool enabled){
        if(!enabled)return;c_=c;D3D11_QUERY_DESC q{};q.Query=D3D11_QUERY_EVENT;
        if(FAILED(d->CreateQuery(&q,event_.GetAddressOf())))return;
        q.Query=D3D11_QUERY_TIMESTAMP_DISJOINT;
        timed_=SUCCEEDED(d->CreateQuery(&q,disjoint_.GetAddressOf()));
        q.Query=D3D11_QUERY_TIMESTAMP;
        for(auto& t:ticks_)if(timed_&&FAILED(d->CreateQuery(&q,t.GetAddressOf())))timed_=false;
    }
    void start(){if(timed_){c_->Begin(disjoint_.Get());open_=true;mark(0);}}
    void mark(size_t n){if(open_)c_->End(ticks_[n].Get());}
    void finish(EscargotProfile& p){
        if(!event_)return;
        if(open_){mark(4);c_->End(disjoint_.Get());open_=false;}
        c_->End(event_.Get());c_->Flush();const auto start=Clock::now();
        BOOL ready=FALSE;HRESULT hr=S_FALSE;
        while((hr=c_->GetData(event_.Get(),&ready,sizeof(ready),D3D11_ASYNC_GETDATA_DONOTFLUSH))==S_FALSE){
            if(Clock::now()-start>std::chrono::seconds(30))break;Sleep(1);
        }
        p.waitMs=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
        p.completed=hr==S_OK&&ready;
        if(!p.completed||!timed_)return;
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT d{};UINT64 t[5]{};
        if(c_->GetData(disjoint_.Get(),&d,sizeof(d),0)!=S_OK||d.Disjoint||!d.Frequency)return;
        for(size_t i=0;i<5;++i)if(c_->GetData(ticks_[i].Get(),&t[i],sizeof(t[i]),0)!=S_OK||(i&&t[i]<t[i-1]))return;
        double k=1000./double(d.Frequency);
        p.computeGpuMs=(t[1]-t[0])*k;p.opticalGpuMs=(t[2]-t[1])*k;p.mainGpuMs=(t[3]-t[2])*k;p.copyGpuMs=(t[4]-t[3])*k;p.gpuTotalMs=(t[4]-t[0])*k;p.gpuValid=true;
    }
    ~EscargotFrameProfile(){if(open_)c_->End(disjoint_.Get());}
};
#include "m3d_zraster_profile001.h"
class DirectX11Preview {
    using Clock=std::chrono::steady_clock;
    struct ReadbackSlot {
        ComPtr<ID3D11Texture2D> staging;
        ComPtr<ID3D11Query> disjoint,start,afterDraw,afterCopy,genesisStart,genesisVisible,genesisShaded;
        bool genesisTiming=false,genesisDetailTiming=false;
        std::array<ComPtr<ID3D11Query>,5> genesisDetail;
        ComPtr<ID3D11Buffer> genesisStatus;
        bool genesisStatusValid=false;
        uint32_t genesisWorkTriangles=0;
        bool queryReady=false;
        int width=0,height=0;
        Clock::time_point cpuStarted{},copyQueued{};
        Stats submitted{};
    };
    // Native presentation timing is asynchronous; never stall or flush for queries.
    struct ReflectionTimer {
        ComPtr<ID3D11Query> disjoint,begin,end;
        bool pending=false;
        uint64_t epoch=0;
    };
    std::array<ReflectionTimer,8> reflectionTimers_{};
    uint64_t reflectionTimingEpoch_=0;
    ReflectionTimer* acquireReflectionTimer(double& total,uint32_t& samples){
        ReflectionTimer* available=nullptr;
        for(auto& q:reflectionTimers_){
            if(q.pending){
                D3D11_QUERY_DATA_TIMESTAMP_DISJOINT d{};UINT64 a=0,b=0;
                const auto hr=context_->GetData(q.disjoint.Get(),&d,sizeof(d),D3D11_ASYNC_GETDATA_DONOTFLUSH);
                if(hr==S_FALSE)continue;
                if(hr==S_OK){
                    const auto ha=context_->GetData(q.begin.Get(),&a,sizeof(a),D3D11_ASYNC_GETDATA_DONOTFLUSH);
                    const auto hb=context_->GetData(q.end.Get(),&b,sizeof(b),D3D11_ASYNC_GETDATA_DONOTFLUSH);
                    if(ha==S_FALSE||hb==S_FALSE)continue;
                    if(ha==S_OK&&hb==S_OK&&q.epoch==reflectionTimingEpoch_&&!d.Disjoint&&d.Frequency&&b>=a){
                        total+=double(b-a)*1000./double(d.Frequency);++samples;
                    }
                }
                q.pending=false;
            }
            if(!available)available=&q;
        }
        if(!available)return nullptr;
        if(!available->disjoint||!available->begin||!available->end){
            D3D11_QUERY_DESC desc{};desc.Query=D3D11_QUERY_TIMESTAMP_DISJOINT;
            if(FAILED(device_->CreateQuery(&desc,available->disjoint.ReleaseAndGetAddressOf())))return nullptr;
            desc.Query=D3D11_QUERY_TIMESTAMP;
            if(FAILED(device_->CreateQuery(&desc,available->begin.ReleaseAndGetAddressOf()))||
               FAILED(device_->CreateQuery(&desc,available->end.ReleaseAndGetAddressOf())))return nullptr;
        }
        available->epoch=reflectionTimingEpoch_;
        return available;
    }
public:
    bool startupFailed() const noexcept { return deviceInitializationFailed_; }
    bool renderBuiltEscargot(const Scene& scene,const LumaTraceBvh4& bvh,const ShadowMap& shadows,const Camera& cam,int w,int h,std::vector<uint32_t>& pixels,Stats& stats,EscargotBuildTiming& timing,std::wstring& error){
        if(!renderLumaTrace(scene,bvh,shadows,cam,w,h,pixels,stats,error))return false;
        return (escargotInput&&escargotInput->build&&(escargotInput->build->rasterDirect||escargotInput->build->rasterProjected))||escBuild_.finish(context_.Get(),timing,error);
    }
    bool traceEscargotPaths(const Scene& scene,const LumaTraceBvh4& bvh,const std::vector<EscargotPathQuery>& q,std::vector<EscargotPathEvent>& events,EscargotPathTiming& timing,std::wstring& error){
        if(!ensureDevice(error)||!ensureScene(scene,error,&bvh))return false;
        if(!lumaTraceCompute_.prepare(device_.Get(),bvh,lumaCpuScene_,scene,false,error))return false;
        return escTrace_.runPaths(device_.Get(),context_.Get(),lumaTraceCompute_.bvhSrv(),scene,bvh,q,events,timing,error,&rayGeometry_);
    }
    bool traceEscargot(const Scene& scene,const LumaTraceBvh4& bvh,const std::vector<EscargotRayQuery>& q,std::vector<EscargotRayHit>& hits,double& preparation,double& execution,std::wstring& error){
        if(!ensureDevice(error)||!ensureScene(scene,error,&bvh))return false;
        if(!lumaTraceCompute_.prepare(device_.Get(),bvh,lumaCpuScene_,scene,false,error))return false;
        return escTrace_.run(device_.Get(),context_.Get(),lumaTraceCompute_.bvhSrv(),scene,bvh,q,hits,preparation,execution,error,&rayGeometry_);
    }
    bool render(const Scene& scene,const ShadowMap& shadows,const Camera& cam,int w,int h,
                std::vector<uint32_t>& pixels,Stats& stats,std::wstring& error) {
        // The exported offline benchmark and PNG path are unchanged.
        releasePresenter();
        return enqueue(scene,shadows,cam,w,h,1,error)&&receive(pixels,stats,error);
    }
    bool renderLumaTrace(const Scene& scene,const LumaTraceBvh4& bvh,
                const ShadowMap& shadows,const Camera& cam,int w,int h,
                std::vector<uint32_t>& pixels,Stats& stats,std::wstring& error){
        releasePresenter();
        return enqueue(scene,shadows,cam,w,h,1,error,nullptr,nullptr,&bvh)&&
               receive(pixels,stats,error);
    }
    bool renderEscargotRaster(const Scene& scene,const LumaTraceBvh4* bvh,const ShadowMap& shadows,const Camera& cam,int w,int h,
                std::vector<uint32_t>& pixels,Stats& stats,std::wstring& error){
        releasePresenter();
        return enqueue(scene,shadows,cam,w,h,1,error,nullptr,nullptr,nullptr,bvh)&&receive(pixels,stats,error);
    }
    bool presentEscargotRaster(const Scene& scene,const LumaTraceBvh4* bvh,const ShadowMap& shadows,const Camera& cam,int w,int h,
                 HWND hwnd,Stats& stats,std::wstring& error) {
        if(!hwnd || !IsWindow(hwnd)){error=L"Fenêtre native DirectX 11 indisponible.";return false;}
        return enqueue(scene,shadows,cam,w,h,1,error,hwnd,&stats,nullptr,bvh);
    }
    bool present(const Scene& scene,const ShadowMap& shadows,const Camera& cam,int w,int h,
                 HWND hwnd,Stats& stats,std::wstring& error,
                 const LumaTraceBvh4* lumaBvh=nullptr) {
        if(!hwnd || !IsWindow(hwnd)){error=L"Fenêtre native DirectX 11 indisponible.";return false;}
        return enqueue(scene,shadows,cam,w,h,1,error,hwnd,&stats,lumaBvh);
    }
    void releasePresenter() {
        ++reflectionTimingEpoch_;zMemoryTiming_.invalidate();
        if(context_ && swapchain_)context_->Flush();
        if(frameLatencyHandle_){CloseHandle(frameLatencyHandle_);frameLatencyHandle_=nullptr;}
        swapchain_.Reset();
        nativeHwnd_=nullptr;
        nativeW_=nativeH_=0;
    }
    bool enqueue(const Scene& scene,const ShadowMap& shadows,const Camera& cam,int w,int h,
                 unsigned depth,std::wstring& error,
                 HWND nativeHwnd=nullptr,Stats* nativeStats=nullptr,
                 const LumaTraceBvh4* lumaBvh=nullptr,
                 const LumaTraceBvh4* opticalBvh=nullptr) {
        cse::warp::profile::Scope profileScope(cse::warp::profile::Stage::DxSubmit);
        const auto started=Clock::now();
        const bool rasterEscargot=escargotInput&&escargotInput->rasterOnly;
        if((opticalBvh&&!rasterEscargot)||
           (rasterEscargot&&(!escargotInput->build||
             (escargotInput->build->rasterDirect&&!opticalBvh)))){
            error=L"Mode Escargot raster DirectX 11 incomplet.";return false;
        }
        const LumaTraceBvh4* queryBvh=lumaBvh?lumaBvh:opticalBvh;
        if(w<=0||h<=0){error=L"Résolution GPU invalide.";return false;}
        if(depth<1||depth>3){error=L"Profondeur des tampons GPU attendue : 1 à 3.";return false;}
        if(pending_.size()>=depth || (!pending_.empty()&&depth!=readbackDepth_)){
            error=L"Lecture GPU en attente : vider la file avant de changer la profondeur.";return false;
        }
        if(!pending_.empty() && (w!=width_||h!=height_)){
            error=L"Changement de résolution avec des images GPU en attente.";return false;
        }
        const uint64_t qualityBits=gpuQualityBits.load(std::memory_order_acquire);
        const bool hybrid=hybridLighting.load(std::memory_order_acquire);
        const bool tone=filmicTonemap.load(std::memory_order_acquire);
        const bool balanced=colorEnergyBalance.load(std::memory_order_acquire);
        const float exposure=clampf(colorExposure.load(std::memory_order_acquire),.65f,1.45f);
        const RasterQualitySettings quality=unpackQuality(qualityBits);
        const char* dxR001Env=std::getenv("M3D_V17_DX11_R001");
        const bool dxR001=!lumaBvh&&!(dxR001Env&&std::strcmp(dxR001Env,"0")==0);
        const dx11::r001::Frustum dxFrustum(cam);
        const int peripheralSetting=peripheralOverride.load(std::memory_order_acquire);
        const char* multiresEnv=peripheralSetting<0
            ?std::getenv("M3D_V17_PERIPHERAL_MULTIREZ"):nullptr;
        const float atmosphereDensity=scene.underwaterEnvironment?0.f:cse::warp::atmosphere::density();
        const float rainStrength=scene.underwaterEnvironment?0.f:cse::warp::atmosphere::rain();
        auto heightFog=scene.underwaterEnvironment?cse::warp::atmosphere::FogSettings{}:cse::warp::atmosphere::fog();
        const bool escEnabled=escargotInput&&(queryBvh||rasterEscargot);
        const unsigned genesis010Mode=genesis010::envMode();
        const bool genesis010Reference=m3d::zm006::enabled("CSE_WARP_GENESIS010_REFERENCE");
        const bool genesis010Bench=genesis010Mode||genesis010Reference;
        const auto& opticalOptions=cse::warp::optical::currentOptions();
        const bool ssrRequested=opticalOptions.ssr!=0;
        const bool probesRequested=opticalOptions.localProbes!=0;
        const bool reflectionPost=ssrRequested||probesRequested;
        const bool aoRequested=opticalOptions.ssao!=0,bloomRequested=opticalOptions.hdrBloom!=0;
        const bool surfacePost=aoRequested||bloomRequested;
        const bool hybridOptics=reflectionPost&&escEnabled&&opticalOptions.hybrid!=0;
        if((reflectionPost&&escEnabled&&!hybridOptics)||((reflectionPost||surfacePost)&&genesis010Bench)){
            error=L"Les reflets combinés nécessitent leur coordination. GENESIS reste indépendant.";return false;
        }
        if(genesis010Bench&&(!lumaBvh||escEnabled||atmosphereDensity>0.f||heightFog.density>0.f)){
            error=L"GENESIS010 opaque benchmark requires LT2.5 with optics/atmosphere disabled";return false;
        }
        if(genesis010Mode&&genesis010Reference){error=L"GENESIS010 cannot use reference and compute together";return false;}
        // F16's stencil is defined in full-resolution pixel coordinates.
        const bool multires=!reflectionPost&&!surfacePost&&!genesis010Bench&&!escEnabled&&atmosphereDensity<=0.f&&rainStrength<=0.f&&heightFog.density<=0.f&&(peripheralSetting==1 ||
            (peripheralSetting<0&&multiresEnv&&std::strcmp(multiresEnv,"1")==0))
            &&w>=320&&h>=240;
        if(!pending_.empty() &&
           (lumaTraceGeometryEnabled_!=(lumaBvh!=nullptr) || sceneKey_!=scene.obj.data() || objectCount_!=scene.obj.size() ||
            sceneIdentity_!=scene.gpuCacheIdentity ||
            sceneRevision_!=scene.gpuCacheRevision ||
            lastSubmissionQualityBits_!=qualityBits ||
            lastSubmissionHybrid_!=hybrid ||
            lastSubmissionTone_!=tone ||
            lastSubmissionBalanced_!=balanced ||
            lastSubmissionExposure_!=exposure || lastSubmissionMultires_!=multires)){
            error=L"Vider les lectures différées avant de changer de scène ou de qualité.";
            return false;
        }
        if(queryBvh&&(queryBvh->nodes.empty()||queryBvh->primitiveCount==0)){
            error=L"Le BVH4 requis par Escargot n’a pas été préparé pour cette scène.";return false;
        }
        {
            m3d::dx11::StartupTimer timing("device_and_scene",!device_||sceneKey_!=scene.obj.data()||
                sceneIdentity_!=scene.gpuCacheIdentity||sceneRevision_!=scene.gpuCacheRevision||
                lumaTraceGeometryEnabled_!=(lumaBvh!=nullptr));
            if(!ensureDevice(error)||!ensureScene(scene,error,lumaBvh,rasterEscargot?queryBvh:nullptr,rasterEscargot))return false;
            refreshOpticalMetadata(scene);
        }
        frameConstantsMemo_.beginFrame();lumaTraceCompute_.beginUploadFrame();
        lt25RangeCalls_=lt25RangeBytes_=lt25RangeFullBytes_=0;
        const auto* preparation=nativeHwnd&&lumaBvh?lt2::activeFrameContext:nullptr;
        bool preparedVisibility=false,lt2VisibilityUsed=false,lt2TransparentReused=false;
        const unsigned expFlags=nativeHwnd&&lumaBvh?lt2::experimental004::mask():0u;
        bool expBatchUsed=false;
        if(preparation&&preparation->exchange){
            // Publish only CPU bounds, once per successful geometry lifetime.
            // No scene or COM pointer is present in this immutable catalogue.
            constexpr size_t maxChunks=262144;
            if(!lt2Catalogue_&&chunks_.size()<=maxChunks&&boxChunks_.size()<=maxChunks-chunks_.size()){
                try {
                    auto catalogue=std::make_shared<lt2::Catalogue>();
                    catalogue->opaque.reserve(chunks_.size());catalogue->boxes.reserve(boxChunks_.size());
                    for(const auto& chunk:chunks_)catalogue->opaque.push_back({chunk.mn,chunk.mx});
                    for(const auto& chunk:boxChunks_)catalogue->boxes.push_back({chunk.mn,chunk.mx});
                    lt2Catalogue_=std::move(catalogue);
                }catch(const std::bad_alloc&){ /* preserve the original synchronous path */ }
            }
            preparation->exchange->publish(lt2Catalogue_);
            preparedVisibility=lt2::usable(preparation->candidate,lt2Catalogue_,cam,chunks_.size(),boxChunks_.size());
        }
        char zValue[16]{};const DWORD zLength=GetEnvironmentVariableA("M3D_V17_ZREFLECT",zValue,DWORD(sizeof(zValue)));
        const char* zOpt=(zLength>0&&zLength<sizeof(zValue))?zValue:nullptr;
        // Z Reflect is retained for explicit diagnostics only. Production
        // stays on the authored Escargot path or the ordinary raster path.
        if(escEnabled&&(escargotInput->w!=w||escargotInput->h!=h||multires)){error=L"Escargot incompatible dimensions/multires";return false;}
        const bool zRequested=opticalOptions.zReflect>=0 ? opticalOptions.zReflect!=0 : (zOpt&&std::strcmp(zOpt,"1")==0);
        const bool zEnabled=lumaBvh&&!escEnabled&&!reflectionPost&&zRequested;
        zActive_.clear();zreflect::QueryStats zStats{};
        const auto zStart=Clock::now();
        // Production "Z Reflect off" intentionally retains water. The profiler
        // needs a distinct, explicit all-optics-off control (including water).
        char profileBaseOff[4]{};
        const DWORD profileBaseLength=GetEnvironmentVariableA("CSE_WARP_ESCARGOT_PROFILE_BASE_OFF",profileBaseOff,DWORD(sizeof(profileBaseOff)));
        const bool allOpticsOff=profileBaseLength==1&&profileBaseOff[0]=='1';
        if(lumaBvh&&!escEnabled&&!reflectionPost&&!allOpticsOff&&!genesis010Bench)zStats=zRuntime_.select(scene,cam,zActive_,zEnabled);
        const bool escDirect=escEnabled&&escargotInput->build&&escargotInput->build->rasterDirect;
        const bool escProjected=escEnabled&&escargotInput->build&&escargotInput->build->rasterProjected;
        const bool escBuilt=escEnabled&&escargotInput->build&&!escDirect&&!escProjected;
        const bool escGpu=escEnabled&&(escargotInput->packet||escBuilt);
        EscargotProfile escProfile{};const char* ep=std::getenv("CSE_WARP_ESCARGOT_PROFILE");
        const bool profileEnabled=ep&&std::strcmp(ep,"1")==0;
        if(escProjected){
            const auto mapStart=Clock::now();
            if(!uploadEscargotPacket(escargotInput->build->data,error,true))return false;
            escProfile.mapMs=std::chrono::duration<double,std::milli>(Clock::now()-mapStart).count();
        }else if(escDirect){
            if(!objectPs_){error=objectShaderError_.empty()?L"Object GPU shader not enabled at device startup":objectShaderError_;return false;}
        }else if(escBuilt){
            if(!escargotInput->buildTiming||!escBuild_.build(device_.Get(),context_.Get(),*escargotInput->build,*escargotInput->buildTiming,error))return false;
        }else if(escEnabled&&!(escGpu?uploadEscargotPacket(*escargotInput->packet,error,escargotInput->resident):uploadEscargot(w,h,*escargotInput,error)))return false;
        const double zSelectUs=lumaBvh?std::chrono::duration<double,std::micro>(Clock::now()-zStart).count():0.;
        const uint32_t zTotal=lumaBvh?uint32_t(scene.opticalPlanes.size()):0u;
        // Two shared slots for all optical surfaces, including water.
        // Oversubscription is visible in telemetry; no global descriptor limit.
        const uint32_t zDeferred=uint32_t(zActive_.size()>2?zActive_.size()-2:0);
        if(zActive_.size()>2)zActive_.resize(2);
        for(size_t i=0;i<zActive_.size();++i)
            if(!ensureZTarget(zTargets_[i],std::max(1,w/2),std::max(1,h/2),error))return false;
        const bool planarReflection=std::any_of(zActive_.begin(),zActive_.end(),[&](const auto& a){return zRuntime_.water(a.id);});
        const bool anyReflection=!zActive_.empty();
        if(!ensureShadow(shadows,error)||
           (hybrid&&!lumaBvh&&!ensureProbeVolume(scene,error))||
           (hybrid&&!lumaBvh&&!ensureGiHours(error))||
           !ensureTargets(w,h,quality.msaaSamples,error,bloomRequested)||
           (multires&&!ensureMultires(w,h,error))||
           !ensureAnisotropy(quality.anisotropy,error)||
           (nativeHwnd?!ensureSwapchain(nativeHwnd,w,h,error):
                        !ensureReadback(depth,w,h,error)))return false;
        const bool captureMaterial=reflectionPost||aoRequested||bloomRequested;
        if(captureMaterial&&!ensureSsrMaterialShader(error,hybridOptics,escDirect))return false;
        if((reflectionPost||aoRequested)&&!ssrPass_.prepareSurface(device_.Get(),UINT(w),UINT(h),sampleCount_,sampleQuality_,error))return false;
        if(surfacePost&&!surfaceFx_.prepare(device_.Get(),UINT(w),UINT(h),sampleCount_,sampleQuality_,
            aoRequested,bloomRequested,error))return false;
        // Optional DXGI pacing. A bounded wait keeps an occluded window responsive.
        if(nativeHwnd && frameLatencyHandle_){
            cse::warp::profile::Scope timing(cse::warp::profile::Stage::DxFrameWait);
            WaitForSingleObject(frameLatencyHandle_,100);
        }
        const char* adaptiveEnv=std::getenv("M3D_V17_LUMA_ADAPTIVE");
        const bool adaptiveRequested=lumaBvh&&adaptiveEnv&&std::strcmp(adaptiveEnv,"1")==0;
        if(queryBvh){
            m3d::dx11::StartupTimer timing("lt_prepare_and_bvh_upload",lumaTraceCompute_.triangleCount()==0);
            if(!lumaTraceCompute_.prepare(device_.Get(),*queryBvh,lumaCpuScene_,scene,adaptiveRequested,error))return false;
        }
        if(escDirect&&!objectOptics_.prepare(device_.Get(),context_.Get(),scene,*queryBvh,escargotInput->build->rasterReceivers,error,&rayGeometry_))return false;
        const char* sharedOpt=std::getenv("M3D_V17_ZMEMORY_SHARED_RAYS");
        const int sharedOptOverride=cse::warp::optical::currentOptions().memoryShared;
        const bool sharedRayUsed=queryBvh&&escEnabled&&(sharedOptOverride>=0 ? sharedOptOverride!=0 : (!sharedOpt||std::strcmp(sharedOpt,"0")!=0))&&rayGeometry_.ready(device_.Get(),scene);
        if(queryBvh)lumaTraceCompute_.setSharedRayGeometry(sharedRayUsed?rayGeometry_.positions():nullptr);
        const unsigned slotIndex=nextReadbackSlot_;
        ReadbackSlot& slot=readbackSlots_[slotIndex];
        slot.cpuStarted=started;slot.genesisTiming=false;slot.genesisDetailTiming=false;slot.genesisStatusValid=false;slot.genesisWorkTriangles=0;
        FrameConstants cb{};
        cb.eye[0]=cam.eye.x;cb.eye[1]=cam.eye.y;cb.eye[2]=cam.eye.z;cb.tanHalf=cam.tanHalf;
        cb.forward[0]=cam.f.x;cb.forward[1]=cam.f.y;cb.forward[2]=cam.f.z;cb.aspect=cam.aspect;
        cb.right[0]=cam.r.x;cb.right[1]=cam.r.y;cb.right[2]=cam.r.z;cb.nearPlane=.08f;
        cb.up[0]=cam.u.x;cb.up[1]=cam.u.y;cb.up[2]=cam.u.z;cb.farPlane=10000.f;
        cb.light[0]=sun.x;cb.light[1]=sun.y;cb.light[2]=sun.z;cb.ambient=.66f;
        const V unitSun=norm(sun);
        cb.unitLight[0]=unitSun.x;cb.unitLight[1]=unitSun.y;cb.unitLight[2]=unitSun.z;
        probes::Bindings probeBindings=localProbes_.bindings(cam,false);
        if(probesRequested){
            if(!localProbes_.update(device_.Get(),scene,unitSun,daylight,error))return false;
            probeBindings=localProbes_.bindings(cam);
        }
        V bg=scene.underwaterEnvironment?V{7,27,39}:skyHorizon*.65f+skyZenith*.35f;
        // Sky authoring is in sRGB, while the target expects linear light.
        auto decodeSrgb=[](float v)->float{
            v=clampf(v,0.f,1.f);
            return v<=.04045f?v/12.92f:std::pow((v+.055f)/1.055f,2.4f);
        };
        cb.sky[0]=balanced?decodeSrgb(bg.x/255.f):bg.x/255.f;
        cb.sky[1]=balanced?decodeSrgb(bg.y/255.f):bg.y/255.f;
        cb.sky[2]=balanced?decodeSrgb(bg.z/255.f):bg.z/255.f;
        cb.materialCount=uint32_t(std::max<size_t>(1,scene.mat.size()));
        for(size_t m=0;m<256;m++)cb.materialTextureDetail[m][0]=-1.f;
        cb.shadowBase[0]=shadows.base.x;cb.shadowBase[1]=shadows.base.y;cb.shadowBase[2]=shadows.base.z;cb.shadowSpan=shadows.span;
        cb.shadowRight[0]=shadows.right.x;cb.shadowRight[1]=shadows.right.y;cb.shadowRight[2]=shadows.right.z;cb.shadowDist=shadows.dist;
        cb.shadowUp[0]=shadows.up.x;cb.shadowUp[1]=shadows.up.y;cb.shadowUp[2]=shadows.up.z;cb.shadowSize=float(shadows.size);
        const V projection=norm(cross(shadows.up,shadows.right));
        cb.zShadowDirection[0]=projection.x;cb.zShadowDirection[1]=projection.y;cb.zShadowDirection[2]=projection.z;cb.zShadowDirection[3]=float(shadowWidth(shadows));
        const V dr=shadowDualRight(shadows),du=shadowDualUp(shadows);
        cb.zShadowDualRight[0]=dr.x;cb.zShadowDualRight[1]=dr.y;cb.zShadowDualRight[2]=dr.z;
        cb.zShadowDualRight[3]=shadowEdgeSrv_?1.f:0.f;
        cb.zShadowDualUp[0]=du.x;cb.zShadowDualUp[1]=du.y;cb.zShadowDualUp[2]=du.z;cb.zShadowDualUp[3]=shadowDepthScale_;
        if(zshadow005::globalReady(shadows)){cb.zShadowGlobal[0]=shadows.globalCenterX;cb.zShadowGlobal[1]=shadows.globalCenterY;cb.zShadowGlobal[2]=shadows.globalPitch;cb.zShadowGlobal[3]=zshadow005::shaderGlobalSide();}
        if(hybrid){
            const HourlyIrradiance ir=irradianceAt(solarHour);
            cb.indirectSky[0]=ir.sky.x;cb.indirectSky[1]=ir.sky.y;cb.indirectSky[2]=ir.sky.z;
            cb.indirectBounce[0]=ir.bounce.x;cb.indirectBounce[1]=ir.bounce.y;cb.indirectBounce[2]=ir.bounce.z;
            cb.indirectSun[0]=ir.sun.x;cb.indirectSun[1]=ir.sun.y;cb.indirectSun[2]=ir.sun.z;
            const V origin=lumaBvh?lumaTraceCompute_.probeOrigin():probeOrigin_;
            const V invSpan=lumaBvh?lumaTraceCompute_.probeInvSpan():probeInvSpan_;
            cb.probeOrigin[0]=origin.x;cb.probeOrigin[1]=origin.y;cb.probeOrigin[2]=origin.z;
            cb.probeInvSpan[0]=invSpan.x;cb.probeInvSpan[1]=invSpan.y;cb.probeInvSpan[2]=invSpan.z;
            cb.hybridControls[0]=1.f;
            cb.hybridControls[1]=giHourMix_;
            cb.hybridControls[3]=lumaBvh?2.f:(hasBakedGi_?1.f:0.f);
        }
        cb.hybridControls[2]=tone?1.f:0.f;
        cb.colorControls[0]=balanced?1.f:0.f;
        cb.colorControls[1]=exposure;
        cb.peripheralControls[3]=lumaBvh?1.f:0.f;
        cb.reflectionControls[3]=dxR001?1.f:0.f;
        const bool zMaterialOn=zmaterial::enabled();
        const char* materialCacheOpt=std::getenv("CSE_WARP_DX11_MATERIAL_CACHE");
        const bool materialCacheHit=materialCache_.update(scene,lampFactor,zMaterialOn,
            !(materialCacheOpt&&std::strcmp(materialCacheOpt,"0")==0));
        if(materialCacheHit){
            const char* diagnostic=std::getenv("CSE_WARP_OPT_DIAGNOSTICS");
            static std::atomic<bool> reported{false};
            if(diagnostic&&std::strcmp(diagnostic,"1")==0&&!reported.exchange(true)){
                std::fprintf(stderr,"WARP_045_MATERIAL_CACHE_HIT=1\n");std::fflush(stderr);
            }
        }
        for(size_t m=0;m<scene.mat.size()&&m<raster_material::PreparedCache::capacity;m++){
            if(preservedTextureLayers_[m]>=0)
                cb.materialTextureDetail[m][0]=float(preservedTextureLayers_[m]);
            const auto& prepared=materialCache_.material(m);
            const auto& zm=prepared.zm;
            cb.materialGlow[m][0]=prepared.glowR;cb.materialGlow[m][1]=prepared.glowG;cb.materialGlow[m][2]=prepared.glowB;cb.materialGlow[m][3]=prepared.glowStrength;
            cb.materialTextureDetail[m][1]=zm.metal;
            cb.materialTextureDetail[m][2]=zm.diffuse;
            cb.materialTextureDetail[m][3]=zm.roughScale;
            cb.materialSpecular[m][0]=prepared.spec;cb.materialSpecular[m][1]=prepared.power;cb.materialSpecular[m][2]=scene.mat[m].rasterSpecularPower>=0.f?-std::abs(float(roughnessLayers_[m])):float(roughnessLayers_[m]);cb.materialSpecular[m][3]=prepared.metal;
            cb.materialOpacity[m][0]=1.f-float(scene.mat[m].transmissionPercent)/100.f;
            cb.materialOpacity[m][1]=float(normalLayers_[m]);
            cb.materialOpacity[m][2]=zreflect::dielectricF0(scene.mat[m].refractiveIndex);
            cb.materialOpacity[m][3]=float(materialCache_.mask(m)|
                (uint32_t(lt2ConstantRoughness_[m])<<8u));
            cb.materialDiffuse[m][0]=prepared.diffuseBase;cb.materialDiffuse[m][1]=prepared.diffuseDay;cb.materialDiffuse[m][2]=prepared.diffuseDirect;cb.materialDiffuse[m][3]=daylight;
            cb.materialEmission[m][0]=prepared.emissionR;cb.materialEmission[m][1]=prepared.emissionG;cb.materialEmission[m][2]=prepared.emissionB;cb.materialEmission[m][3]=prepared.emissionStrength;
        }
        uint32_t dxLightReferenceCount=0;
        if(!dxR001){
            const bool hit=lightPack050_.update(scene,raster_lights::packingEnabled());
            raster_lights::reportHit(hit);
            const auto& lights=lightPack050_.data();
            cb.lightCount=lights.count;dxLightReferenceCount=lights.count;
            const size_t bytes=size_t(lights.count)*sizeof(lights.position[0]);
            std::memcpy(cb.lightPositionRadius,lights.position,bytes);
            std::memcpy(cb.lightColorIntensity,lights.color,bytes);
            std::memcpy(cb.zLightCone,lights.cone,bytes);
        }else{
            // Native raster light selection is camera dependent.
            dxLightReferenceCount=raster_lights::forEachReference(scene,[&](const Light& l,float scale){
                if(!dx11::r001::lightMayContribute(dxFrustum,l.p,l.radius,l.intensity*scale,l.color))return;
                const uint32_t i=cb.lightCount++;
                raster_lights::pack(l,scale,cb.lightPositionRadius[i],cb.lightColorIntensity[i],cb.zLightCone[i]);
            });
        }
        const char* gridOpt=std::getenv("M3D_V17_ZMEMORY_GRID");
        const int gridOptOverride=cse::warp::optical::currentOptions().memoryGrid;
        if(lumaBvh&&(gridOptOverride>=0 ? gridOptOverride!=0 : (!gridOpt||std::strcmp(gridOpt,"0")!=0))&&zMemoryGrid_.prepare(device_.Get(),cb.lightPositionRadius,cb.lightCount)){
            cb.lt2IndexBounds[2]=m3d::zm006::enabled("CSE_WARP_ZMEMORY007_EMPTY_GRID")?2u:1u;cb.lt2IndexBounds[3]=zMemoryGrid_.words();
        }
        HRESULT hr=S_OK;
        auto uploadFrameConstants=[&](const FrameConstants& value){
            if(partialConstantsContext_){
                const auto plan=frameRanges_.plan(&value);
                lt25RangeFullBytes_+=sizeof(value);
                const auto* bytes=reinterpret_cast<const unsigned char*>(&value);
                for(std::size_t i=0;i<plan.count;++i){
                    const auto r=plan.ranges[i];
                    if(r.begin==0&&r.end==sizeof(value))context_->UpdateSubresource(constants_.Get(),0,nullptr,bytes,0,0);
                    else{D3D11_BOX box{UINT(r.begin),0,0,UINT(r.end),1,1};partialConstantsContext_->UpdateSubresource1(constants_.Get(),0,&box,bytes+r.begin,0,0,0);}
                    ++lt25RangeCalls_;lt25RangeBytes_+=r.end-r.begin;
                }
                frameRanges_.commit(&value);return true;
            }
            return frameConstantsMemo_.submit(value,constants_.Get(),context_.Get(),
                m3d::lt25::uploadMemoEnabled(),[&](const FrameConstants& data){
                    D3D11_MAPPED_SUBRESOURCE mapped{};
                    if(FAILED(context_->Map(constants_.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&mapped)))return false;
                    std::memcpy(mapped.pData,&data,sizeof(data));context_->Unmap(constants_.Get(),0);return true;
                });
        };
        if(!uploadFrameConstants(cb)){error=L"Impossible de transmettre les paramètres à DirectX 11.";return false;}
        // Animate wind on the sky hemisphere; geometry and PBR are untouched.
        CloudConstants cloudCB{};
        cloudCB.forward[0]=cam.f.x;cloudCB.forward[1]=cam.f.y;cloudCB.forward[2]=cam.f.z;
        cloudCB.tanHalf=cam.tanHalf;
        cloudCB.right[0]=cam.r.x;cloudCB.right[1]=cam.r.y;cloudCB.right[2]=cam.r.z;
        cloudCB.aspect=cam.aspect;
        cloudCB.up[0]=cam.u.x;cloudCB.up[1]=cam.u.y;cloudCB.up[2]=cam.u.z;
        cloudCB.sun[0]=sun.x;cloudCB.sun[1]=sun.y;cloudCB.sun[2]=sun.z;
        cloudCB.day=daylight;
        const V zenith=skyZenith,horizon=skyHorizon;
        const float zen[3]{zenith.x,zenith.y,zenith.z};
        const float hor[3]{horizon.x,horizon.y,horizon.z};
        for(int c=0;c<3;++c){
            cloudCB.zenith[c]=balanced?decodeSrgb(zen[c]/255.f):zen[c]/255.f;
            cloudCB.horizon[c]=balanced?decodeSrgb(hor[c]/255.f):hor[c]/255.f;
        }
        cse::weather::CloudState cloudSettings;
        cloudSettings.coverage=.28f;
        cloudSettings.opacity=.65f;
        cloudSettings.windEastMetersPerSecond=12.f;
        cloudSettings.windNorthMetersPerSecond=3.5f;
        static const auto cloudEpoch=std::chrono::steady_clock::now();
        // Deterministic bench renders remain pixel-exact across readback modes;
        // only the interactive GUI opts into real-time cloud motion.
        const char* movingSky=std::getenv("M3D_V17_ANIMATE_CLOUDS");
        const bool animateSky=movingSky && std::strcmp(movingSky,"1")==0;
        const double cloudSeconds=animateSky ? std::chrono::duration<double>(
            std::chrono::steady_clock::now()-cloudEpoch).count()*
            double(cloudTimeScale.load(std::memory_order_acquire)) : 0.0;
        const auto clouds=cse::weather::cirrusAt(cloudSettings,cloudSeconds,
            std::asin(clampf(sun.y,-1.f,1.f))*180.f/PI);
        cloudCB.wind[0]=clouds.uOffset;cloudCB.wind[1]=clouds.vOffset;
        cloudCB.wind[2]=solarHour; // Night stars rotate with the time of day.
        const char* splitSky=std::getenv("M3D_V17_SPLIT_SKY");
        // Native flip presentation needs its GPU sky; only QImage uses the split alpha sky.
        cloudCB.wind[3]=(!nativeHwnd && splitSky && std::strcmp(splitSky,"1")==0)?1.f:0.f;
        const bool showClouds=rasterCloudsEnabled.load(std::memory_order_acquire);
        cloudCB.coverage=showClouds?clouds.coverage:0.f;
        cloudCB.opacity=showClouds?clouds.opacity:0.f;
        D3D11_MAPPED_SUBRESOURCE cloudMapped{};
        if(FAILED(context_->Map(skyConstants_.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&cloudMapped))){
            error=L"Upload paramètres nuages impossible.";return false;
        }
        std::memcpy(cloudMapped.pData,&cloudCB,sizeof(cloudCB));
        context_->Unmap(skyConstants_.Get(),0);
        const float clear[4]={cb.sky[0],cb.sky[1],cb.sky[2],1.f};
        const char* timingOpt=std::getenv("M3D_V17_ZMEMORY_TIMING");
        const int timingOptOverride=cse::warp::optical::currentOptions().memoryTiming;
        // The profiler requests the existing asynchronous timestamp ring even
        // for ordinary raster rendering. No GPU wait or flush is introduced.
        const auto* activeProfile=cse::warp::profile::local().frame;
        const bool profileGpu=activeProfile&&activeProfile->enabled();
        const bool nativeTimingEnabled=nativeHwnd&&(lumaBvh||escProjected||profileGpu)&&!profileEnabled&&
            (timingOptOverride>=0 ? timingOptOverride!=0 : (!timingOpt||std::strcmp(timingOpt,"0")!=0));
        zmemory::NativeTiming::Scope nativeTiming(zMemoryTiming_,device_.Get(),context_.Get(),nativeTimingEnabled,solarHour,cam.eye,w,h,escProjected?escargotInput->build->projectedKey:0);
        EscargotFrameProfile frameProfile(device_.Get(),context_.Get(),profileEnabled);frameProfile.start();
        ZRasterProfile001 zr(device_.Get(),context_.Get(),w,h,nativeHwnd!=nullptr);zr.mark("lt_compute");
        if(slot.queryReady){context_->Begin(slot.disjoint.Get());context_->End(slot.start.Get());}
        const char* lt2=std::getenv("M3D_V17_LUMATRACE2");
        const int lt2Override=lumaTrace2Override.load(std::memory_order_relaxed);
        const int profile=m3d::lt25::profileOverride;
        const bool lt2Enabled=profile?profile!=1:(lt2Override>=0?lt2Override!=0:lt2&&std::strcmp(lt2,"1")==0);
        if(!lumaBvh||!lt2Enabled){ID3D11ShaderResourceView* clearLt2[6]{};context_->PSSetShaderResources(30,6,clearLt2);}
        const char* v15Opt=std::getenv("M3D_V17_LUMATRACE2_V15");
        const bool v15Requested=lt2Enabled&&(profile?profile==25:(!v15Opt||std::strcmp(v15Opt,"0")!=0));
        if(!lumaBvh||!v15Requested){ID3D11ShaderResourceView* clearSurface[3]{};context_->PSSetShaderResources(36,3,clearSurface);}
        const char* lt2Policy=std::getenv("M3D_V17_LUMATRACE2_AREA_POLICY");
        if(lumaBvh&&!lumaTraceCompute_.configureExtended(device_.Get(),scene,*lumaBvh,lumaCpuScene_,lt2Enabled&&!v15Requested,
            (!lt2Policy||std::strcmp(lt2Policy,"0")!=0),error))return false;
        if(lumaBvh&&!lumaTraceCompute_.configureSurface(device_.Get(),scene,lumaCpuScene_,*lumaBvh,v15Requested,error))return false;
        if(!lumaBvh){lumaTraceCompute_.resetExtended();lumaTraceCompute_.resetSurface();}
        if(lumaBvh&&!lumaTraceCompute_.dispatch(context_.Get(),verticesSrv_.Get(),indicesSrv_.Get(),scene,
            albedo_.Get(),preservedAlbedo_.Get(),sampler_.Get(),preservedTextureLayers_,hybrid,adaptiveRequested,error,&lumaCpuScene_,lumaBvh,splitGeometry_?vertexCount_:0u))return false;
        const lumatrace2::ScreenView lt2010View{cam.eye,cam.f,cam.r,cam.u,cam.tanHalf,cam.aspect,sun.y,w,h};
        // The plan snapshots the opt-in at scene configuration, not per frame/triangle.
        if(lumaBvh&&!lumaTraceCompute_.dispatchExtended(context_.Get(),verticesSrv_.Get(),indicesSrv_.Get(),cam.eye,error,&lt2010View))return false;
        const unsigned genesisMode=genesis008::envMode();
        if(genesisMode&&nativeHwnd&&lumaBvh&&!genesis010Bench){
            genesis008::Params p{};
            p.eye[0]=cam.eye.x;p.eye[1]=cam.eye.y;p.eye[2]=cam.eye.z;
            p.forward[0]=cam.f.x;p.forward[1]=cam.f.y;p.forward[2]=cam.f.z;
            p.right[0]=cam.r.x;p.right[1]=cam.r.y;p.right[2]=cam.r.z;
            p.up[0]=cam.u.x;p.up[1]=cam.u.y;p.up[2]=cam.u.z;
            p.dims[0]=UINT(w);p.dims[1]=UINT(h);p.dims[2]=(indicesSrv_?indexCount_:vertexCount_)/3u;p.dims[3]=splitGeometry_?12u:36u;
            p.config[0]=indicesSrv_?1u:0u;p.config[1]=genesisMode;p.config[3]=genesis008::envLanes();
            p.projection[0]=cam.tanHalf;p.projection[1]=cam.aspect;p.projection[2]=cb.nearPlane;p.projection[3]=cb.farPlane;
            zr.mark("genesis008_visibility");
            if(!genesis008Visibility_.run(device_.Get(),context_.Get(),verticesSrv_.Get(),indicesSrv_.Get(),p,error))return false;
        }
        const bool lt2Ready=lumaBvh&&lumaTraceCompute_.extendedReady();
        const bool surfaceReady=lumaBvh&&lumaTraceCompute_.surfaceReady();
        if(lumaBvh)cb.lt2Bounds[0]=lumaTraceCompute_.triangleCount();
        if(surfaceReady)cb.lt2IndexBounds[1]=lumaTraceCompute_.surfaceChartCount();
        cb.padding[1]=lt2Ready?1.f:0.f;cb.padding[2]=lt2Ready?float((indicesSrv_?1u:0u)|(splitGeometry_?2u:0u)):0.f;
        if(lt2Ready){
            cb.lt2Bounds[0]=lumaTraceCompute_.triangleCount();
            cb.lt2Bounds[1]=lumaTraceCompute_.extendedCandidateCount();
            cb.lt2Bounds[2]=lumaTraceCompute_.extendedCapacity();
            cb.lt2Bounds[3]=vertexCount_;
            cb.lt2IndexBounds[0]=indexCount_;
        }
        const bool adaptiveEnabled=lumaBvh&&lumaTraceCompute_.adaptiveEnabled();
        if(adaptiveEnabled){
            cb.padding[0]=1.f;
            std::memcpy(cb.adaptiveZero,lumaTraceCompute_.zeroMask().data(),sizeof(cb.adaptiveZero));
            if(surfaceReady)lumaTraceCompute_.protectSurfaceGroups(cb.adaptiveZero);
        }
        UINT submittedVertices=0,submittedBoxInstances=0;
        uint64_t drawCalls=0,submittedEllipseTriangles=0,submittedEllipseInstances=0;
        uint64_t depthOnlyIndices=0;
        uint32_t lt25DepthRuns=0;bool lt25DepthPlanUsed=false,lt25DepthReordered=false;
        uint64_t submittedFoliageTriangles=0,submittedFoliageInstances=0;
        Camera activeCam=cam;
        ZReflectPassStats reflectPasses[2]{};
        size_t reflectSlot=0;
        auto drawScene=[&](ID3D11RenderTargetView* rt,ID3D11DepthStencilView* ds,
                           int pw,int ph,bool scissor,bool skipCore)->bool{
            const bool zrMirror=cb.zPlaneIds[3]>.5f;
            // SSR stores material data only for the primary opaque view.
            const bool captureSsrSurface=captureMaterial&&!zrMirror&&!scissor&&!skipCore;
            auto bindSceneTargets=[&](){
                if(captureSsrSurface){
                    ID3D11RenderTargetView* targets[]={rt,(reflectionPost||aoRequested)?ssrPass_.surfaceTarget():nullptr,
                        bloomRequested?surfaceFx_.hdrTarget():nullptr};
                    context_->OMSetRenderTargets(bloomRequested?3:2,targets,ds);
                }else context_->OMSetRenderTargets(1,&rt,ds);
            };
            zr.mark(zrMirror?"mirror_sky_setup":"main_sky_setup");
            if(multires){
                cb.peripheralControls[0]=skipCore?1.f:(scissor?2.f:0.f);
                cb.peripheralControls[1]=1.f/float(pw);
                cb.peripheralControls[2]=1.f/float(ph);
            }
            cb.eye[0]=activeCam.eye.x;cb.eye[1]=activeCam.eye.y;cb.eye[2]=activeCam.eye.z;
            cb.forward[0]=activeCam.f.x;cb.forward[1]=activeCam.f.y;cb.forward[2]=activeCam.f.z;
            cb.right[0]=activeCam.r.x;cb.right[1]=activeCam.r.y;cb.right[2]=activeCam.r.z;
            cb.up[0]=activeCam.u.x;cb.up[1]=activeCam.u.y;cb.up[2]=activeCam.u.z;
            cb.tanHalf=activeCam.tanHalf;cb.aspect=activeCam.aspect;
            cb.reflectionControls[1]=1.f/float(pw);cb.reflectionControls[2]=1.f/float(ph);
            if(!uploadFrameConstants(cb)){
                error=L"Upload constantes de rendu impossible.";return false;
            }
            if(anyReflection){
                cloudCB.forward[0]=activeCam.f.x;cloudCB.forward[1]=activeCam.f.y;cloudCB.forward[2]=activeCam.f.z;
                cloudCB.right[0]=activeCam.r.x;cloudCB.right[1]=activeCam.r.y;cloudCB.right[2]=activeCam.r.z;
                cloudCB.up[0]=activeCam.u.x;cloudCB.up[1]=activeCam.u.y;cloudCB.up[2]=activeCam.u.z;
                cloudCB.aspect=activeCam.aspect;cloudCB.tanHalf=activeCam.tanHalf;
                D3D11_MAPPED_SUBRESOURCE skyMap{};
                if(FAILED(context_->Map(skyConstants_.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&skyMap))){
                    error=L"Upload constantes du ciel réfléchi impossible.";return false;}
                std::memcpy(skyMap.pData,&cloudCB,sizeof(cloudCB));context_->Unmap(skyConstants_.Get(),0);
            }
            context_->OMSetRenderTargets(1,&rt,ds);
            context_->ClearRenderTargetView(rt,clear);
            context_->ClearDepthStencilView(ds,D3D11_CLEAR_DEPTH,1.f,0);
            D3D11_VIEWPORT vp{};vp.Width=float(pw);vp.Height=float(ph);
            vp.MinDepth=0;vp.MaxDepth=1;context_->RSSetViewports(1,&vp);
            // Draw the clouded sky first, with depth completely disabled.
            context_->RSSetState(raster_.Get());
            context_->OMSetDepthStencilState(skyDepth_.Get(),0);
            context_->OMSetBlendState(nullptr,nullptr,0xffffffffu);
            context_->IASetInputLayout(nullptr);
            context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            context_->VSSetShader(skyVs_.Get(),nullptr,0);
            context_->PSSetShader(skyPs_.Get(),nullptr,0);
            ID3D11Buffer* skyCb=skyConstants_.Get();
            context_->PSSetConstantBuffers(1,1,&skyCb);
            if(!genesis010Bench)context_->Draw(3,0);
            if(captureSsrSurface){
                const float emptySurface[4]={0,0,0,0};
                if(reflectionPost||aoRequested)context_->ClearRenderTargetView(ssrPass_.surfaceTarget(),emptySurface);
                if(bloomRequested)context_->ClearRenderTargetView(surfaceFx_.hdrTarget(),emptySurface);
                bindSceneTargets();
            }
            if(scissor){
                const D3D11_RECT rect={LONG(std::floor(pw*.03f)),LONG(std::floor(ph*.02f)),
                    LONG(std::ceil(pw*.97f)),LONG(std::ceil(ph*.98f))};
                context_->RSSetScissorRects(1,&rect);
            }
            UINT stride=lumaBvh?UINT(sizeof(GpuVertexLuma)):UINT(sizeof(GpuVertex)),offset=0;
            ID3D11Buffer* vb=vertices_.Get();
            const bool split=lumaBvh&&splitGeometry_;
            auto bindMainGeometry=[&](){
                if(split){
                    ID3D11Buffer* buffers[]={vb,vb};UINT strides[]={12u,20u},offsets[]={0u,vertexCount_*12u};
                    context_->IASetInputLayout(splitLayout_.Get());context_->IASetVertexBuffers(0,2,buffers,strides,offsets);
                    context_->VSSetShader(splitVs_.Get(),nullptr,0);
                }else{
                    context_->IASetInputLayout(lumaBvh?lumaLayout_.Get():layout_.Get());context_->IASetVertexBuffers(0,1,&vb,&stride,&offset);
                    context_->VSSetShader(lumaBvh?lumaVs_.Get():vs_.Get(),nullptr,0);
                }
            };
            context_->IASetIndexBuffer(indexBuffer_.Get(),DXGI_FORMAT_R32_UINT,0);
            bindMainGeometry();
            context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            context_->RSSetState(scissor?scissorRaster_.Get():raster_.Get());
            context_->OMSetDepthStencilState(depth_.Get(),0);
            // The specialization is selected only on the exact uploaded constants.
            ID3D11PixelShader* mainPixel=captureSsrSurface?materialCaptureShader(hybridOptics,escDirect):
                (escDirect?objectPs_.Get():ps_.Get());
            if(!captureSsrSurface&&r027SpecialPs_&&dx11::r027::eligible(cb.peripheralControls,cb.hybridControls,cb.zPlaneIds,escDirect)){
                mainPixel=r027SpecialPs_.Get();
                static std::atomic<bool> reported{false};
                if(!reported.exchange(true,std::memory_order_relaxed)){
                    std::fprintf(stderr,"ZFLOW_R027_SPECIALIZED_SELECTED=1\n");std::fflush(stderr);
                }
            }
            context_->PSSetShader(mainPixel,nullptr,0);
            ID3D11Buffer* cbuff=constants_.Get();
            context_->VSSetConstantBuffers(0,1,&cbuff);
            context_->PSSetConstantBuffers(0,1,&cbuff);
            ID3D11ShaderResourceView* srvs[]={albedo_.Get(),shadowSrv_.Get(),
                roughness_.Get(),normal_.Get(),hybrid?(lumaBvh?lumaTraceCompute_.probeSrv():probeSrv_.Get()):nullptr,
                hybrid?(lumaBvh?lumaTraceCompute_.probeSrv():(hasBakedGi_?probeNextSrv_.Get():probeSrv_.Get())):nullptr,
                preservedAlbedo_?preservedAlbedo_.Get():albedo_.Get(),
                lumaBvh?lumaTraceCompute_.radianceSrv():nullptr,
                escProjected?projectedOptics_.view():nullptr, // Object005 projected layers
                cb.zPlaneIds[3]<.5f&&cb.zPlaneIds[2]>.5f?zTargets_[0].srv.Get():nullptr,
                cb.zPlaneIds[3]<.5f&&cb.zPlaneIds[2]>1.5f?zTargets_[1].srv.Get():nullptr,
                escEnabled&&!escGpu&&!escDirect&&!escProjected?escColorSrv_.Get():nullptr,escEnabled&&!escGpu&&!escDirect&&!escProjected?escMetaSrv_.Get():nullptr,
                (escGpu||escProjected)?(escBuilt?escBuild_.view():escPacketSrv_.Get()):nullptr};
            context_->PSSetShaderResources(0,14,srvs);
            ID3D11ShaderResourceView* lt2Srvs[6]={lt2Ready?lumaTraceCompute_.extendedMapSrv():nullptr,
                lt2Ready?lumaTraceCompute_.extendedRadianceSrv():nullptr,
                lt2Ready?verticesSrv_.Get():nullptr,lt2Ready?indicesSrv_.Get():nullptr,
                lt2Ready?lumaTraceCompute_.extendedStateSrv():nullptr,
                lt2Ready?lumaTraceCompute_.extendedSampleStateSrv():nullptr};
            context_->PSSetShaderResources(30,6,lt2Srvs);
            ID3D11ShaderResourceView* surfaceSrvs[3]={surfaceReady?lumaTraceCompute_.surfaceMapSrv():nullptr,surfaceReady?lumaTraceCompute_.surfaceChartsSrv():nullptr,surfaceReady?lumaTraceCompute_.surfaceAtlasSrv():nullptr};
            context_->PSSetShaderResources(36,3,surfaceSrvs);
            ID3D11ShaderResourceView* lightGrid=cb.lt2IndexBounds[2]?zMemoryGrid_.view():nullptr;context_->PSSetShaderResources(39,1,&lightGrid);
            ID3D11ShaderResourceView* shadowEdge=shadowEdgeSrv_.Get();context_->PSSetShaderResources(40,1,&shadowEdge);
            if(escDirect)objectOptics_.bind(context_.Get(),lumaTraceCompute_.bvhSrv());else escargot_gpu::RasterOptics::unbind(context_.Get());
            ID3D11SamplerState* samplers[]={sampler_.Get(),probeSampler_.Get()};
            context_->PSSetSamplers(0,2,samplers);
        
        
        const char* noCull=std::getenv("M3D_V17_DISABLE_FRUSTUM_CULLING");
        const bool cullEnabled=quality.frustumCulling
            &&!(noCull && std::strcmp(noCull,"1")==0);
        // Reuse existing opaque geometry for the depth-only pass. This avoids
        // repeating expensive pixel-light loops on hidden fragments; it does
        // not add CPU ray casting, material work, or per-triangle sorting.
        const char* zPrepassEnv=std::getenv("M3D_V17_EXPERIMENT_Z_PREPASS");
        const char* disableZPrepass=std::getenv("M3D_V17_DISABLE_Z_PREPASS");
        const bool secondary=cb.zPlaneIds[3]>.5f;
        const char* disableReflectOpt=std::getenv("M3D_V17_DISABLE_ZREFLECT_DEPTH_OPT");
        const bool legacyDisabled=disableReflectOpt&&std::strcmp(disableReflectOpt,"1")==0;
        // V17.023: measured configuration C. Explicit independent overrides
        // retain all four benchmark modes; legacy disable=1 still disables both.
        auto reflectOption=[&](const char* key,bool defaultEnabled){
            const char* v=std::getenv(key);
            return v&&std::strcmp(v,"0")==0?false:v&&std::strcmp(v,"1")==0?true:(!legacyDisabled&&defaultEnabled);
        };
        const bool reflectionCull=secondary&&(opticalOptions.reflectionCull>=0 ? opticalOptions.reflectionCull!=0 : reflectOption("M3D_V17_ZREFLECT_CPU_CULL",true));
        const bool reflectionDepth=secondary&&(opticalOptions.reflectionPrepass>=0 ? opticalOptions.reflectionPrepass!=0 : reflectOption("M3D_V17_ZREFLECT_PREPASS",false));
        ObjectOcclusion objectHiZ;
        if(ObjectOcclusion::requested() && cullEnabled && !secondary && !lumaBvh && !rasterEscargot)
            objectHiZ.build(scene,activeCam);
        uint64_t reflectColorTriangles=0,reflectDepthTriangles=0;
        // Conservative support point of the AABB against the mirror clip plane.
        // A margin accommodates float interpolation; intersecting chunks survive.
        auto visibleForPass=[&](const DrawChunk& chunk){
            if(dxR001){if(!dxFrustum.visible(chunk.mn,chunk.mx))return false;}
            else if(!visibleChunk(chunk,activeCam))return false;
            if(!secondary && objectHiZ.hidden(chunk.mn,chunk.mx))return false;
            if(!reflectionCull)return true;
            const auto& n=cb.zClip;
            const double x=double(n[0])*(n[0]>=0?chunk.mx.x:chunk.mn.x);
            const double y=double(n[1])*(n[1]>=0?chunk.mx.y:chunk.mn.y);
            const double z=double(n[2])*(n[2]>=0?chunk.mx.z:chunk.mn.z);
            const double d=n[3],margin=.01+1.e-5*(std::abs(x)+std::abs(y)+std::abs(z)+std::abs(d));
            return !(x+y+z+d < -margin);
        };
        // Explicit A/B candidate only: retain color pass depth writes and all optical passes.
        const char* depth013=std::getenv("CSE_WARP_LT25_NO_DEPTH_013");
        const bool skipPrimaryDepth013=lumaBvh&&!secondary&&depth013&&std::strcmp(depth013,"1")==0;
        const bool requestedDepth=lt2::experimental004::depthEnabled(secondary?0u:expFlags,
            (!secondary||reflectionDepth) && !(disableZPrepass&&std::strcmp(disableZPrepass,"1")==0)
            &&!(zPrepassEnv&&std::strcmp(zPrepassEnv,"0")==0));
        if(skipPrimaryDepth013 && requestedDepth){
            const char* diagnostic=std::getenv("CSE_WARP_OPT_DIAGNOSTICS");
            static std::atomic<bool> reported{false};
            if(diagnostic&&std::strcmp(diagnostic,"1")==0&&!reported.exchange(true)){
                std::fprintf(stderr,"WARP_050_LT_DEPTH_SKIPPED=1\n");std::fflush(stderr);
            }
        }
        const bool depthPrepass=!skipPrimaryDepth013&&requestedDepth;
        const bool ltDraw=lumaBvh && ltInstanceVertices_ && ltInstanceTransforms_;
        const bool reuseVisibility=(dxR001||(lumaBvh&&!secondary&&lt2::geometry001::mode()!=0u&&!preparedVisibility))&&cullEnabled&&depthPrepass;
        if(reuseVisibility){
            dx11::r001::fillVisibilityMask(chunks_,dxChunkMask_,visibleForPass);
            dx11::r001::fillVisibilityMask(boxChunks_,dxBoxMask_,visibleForPass);
        }
        // The reference selection remains available for non-instanced draws.
        const bool expSelection=!ltDraw&&!secondary&&cullEnabled&&(expFlags&(2u|4u|16u|32u));
        if(expSelection){
            using namespace lt2::experimental004;
            const bool hit=reuseCache(expFlags,expCacheValid_,lt2::sameCamera(expCacheCamera_,activeCam),expChunkMask_.size(),chunks_.size())&&expBoxMask_.size()==boxChunks_.size();
            if(!hit){
                expCompactValid_=false;
                const auto tight=[&](const DrawChunk& chunk){return dxFrustum.visible(chunk.mn,chunk.mx);};
                const auto ref=[&](const auto& source,const auto* prepared,size_t i){
                    if(preparedVisibility&&prepared){lt2VisibilityUsed=true;return (*prepared)[i]!=0;}
                    return visibleForPass(source[i]);
                };
                const auto* candidate=preparedVisibility?preparation->candidate:nullptr;
                visibility(chunks_,expChunkMask_,expFlags,[&](size_t i){return ref(chunks_,candidate?&candidate->opaque:nullptr,i);},tight,(lt25GroupBounds015()||genesis002::enabled())?&staticHierarchy_:nullptr);
                visibility(boxChunks_,expBoxMask_,expFlags,[&](size_t i){return ref(boxChunks_,candidate?&candidate->boxes:nullptr,i);},tight,(lt25GroupBounds015()||genesis002::enabled())?&boxHierarchy_:nullptr);
                expCacheCamera_=activeCam;expCacheValid_=true;
            }
        }
        auto chunkVisible=[&](const DrawChunk& chunk,const std::vector<DrawChunk>& source,const std::vector<uint8_t>& mask){
            if(expSelection){if(&source==&chunks_)return expChunkMask_[size_t(&chunk-source.data())]!=0;
                if(&source==&boxChunks_)return expBoxMask_[size_t(&chunk-source.data())]!=0;}
            // Primary camera only. Secondary optical passes, ellipses and
            // foliage retain their own original visibility and LOD logic.
            if(preparedVisibility&&!secondary&&cullEnabled&&!dxR001){
                const auto* candidate=preparation->candidate;
                if(&source==&chunks_){lt2VisibilityUsed=true;return candidate->opaque[size_t(&chunk-source.data())]!=0;}
                if(&source==&boxChunks_){lt2VisibilityUsed=true;return candidate->boxes[size_t(&chunk-source.data())]!=0;}
            }
            return reuseVisibility?mask[size_t(&chunk-source.data())]!=0:visibleForPass(chunk);
        };
        bool compact=false;UINT compactCount=0;
        if(expSelection&&(expFlags&16u)&&staticGeometryPreparationEnabled_&&!expSourceIndices_.empty()){
            if((expFlags&32u)&&expCompactValid_){compact=true;compactCount=expCompactCount_;}
            else {compact=prepareExperimentalIndices(compactCount);expCompactValid_=compact;expCompactCount_=compactCount;}
            if(compact&&compactCount)context_->IASetIndexBuffer(expIndexBuffer_.Get(),DXGI_FORMAT_R32_UINT,0);
            expBatchUsed=expBatchUsed||compact;
        }
        // 014: the same contiguous draw ranges are reused for color, in original
        // order. Depth-only min reduction can visit those ranges near-first.
        const char* order014=std::getenv("CSE_WARP_LT25_DEPTH_ORDER_014");
        // DX11-R002: opt-in shared draw ranges for native raster depth/color.
        const char* rasterRuns002=std::getenv("CSE_WARP_DX11_SHARED_RUNS_002");
        const bool sharedRuns002=!lumaBvh&&rasterRuns002&&std::strcmp(rasterRuns002,"1")==0;
        const bool plan014=!ltDraw&&!secondary&&depthPrepass&&cullEnabled&&!compact&&
            ((lumaBvh&&order014&&std::strcmp(order014,"1")==0)||sharedRuns002);
        auto nearDepth=[&](const DrawChunk& ch){
            const auto& f=activeCam.f;const auto& e=activeCam.eye;
            return (double(f.x>=0?ch.mn.x:ch.mx.x)-e.x)*f.x+
                   (double(f.y>=0?ch.mn.y:ch.mx.y)-e.y)*f.y+
                   (double(f.z>=0?ch.mn.z:ch.mx.z)-e.z)*f.z;
        };
        const bool planStatic=plan014&&depthRunsStatic_.build(chunks_,[&](const DrawChunk& ch){return chunkVisible(ch,chunks_,dxChunkMask_);},nearDepth);
        const bool planBoxes=plan014&&depthRunsBoxes_.build(boxChunks_,[&](const DrawChunk& ch){return chunkVisible(ch,boxChunks_,dxBoxMask_);},nearDepth);
        if(planStatic||planBoxes){
            lt25DepthPlanUsed=true;
            lt25DepthReordered=lt25DepthReordered||(planStatic&&depthRunsStatic_.ordered)||(planBoxes&&depthRunsBoxes_.ordered);
            lt25DepthRuns+=uint32_t((planStatic?depthRunsStatic_.depth.size():0)+(planBoxes?depthRunsBoxes_.depth.size():0));
        }
        // DX11-R003: opt-in GPU-side copy of visible instance ranges.
        // Preserve original order and reuse the packed buffer for both passes.
        UINT packedBoxes003=0;bool usePackedBoxes003=false;
        const char* pack003=std::getenv("CSE_WARP_DX11_PACK_BOXES_003");
        if(!lumaBvh&&!secondary&&cullEnabled&&boxInstanceCount_&&pack003&&std::strcmp(pack003,"1")==0){
            std::vector<std::pair<UINT,UINT>> runs;
            for(const auto& ch:boxChunks_){
                if(!chunkVisible(ch,boxChunks_,dxBoxMask_)||!ch.count)continue;
                if(!runs.empty()&&runs.back().first+runs.back().second==ch.first)runs.back().second+=ch.count;
                else runs.emplace_back(ch.first,ch.count);
                packedBoxes003+=ch.count;
            }
            // Avoid copying when a single draw already suffices.
            if(runs.size()>=4&&packedBoxes003<boxInstanceCount_){
                if(!boxCompact003_){
                    D3D11_BUFFER_DESC desc{};boxInstances_->GetDesc(&desc);
                    desc.Usage=D3D11_USAGE_DEFAULT;desc.CPUAccessFlags=0;
                    device_->CreateBuffer(&desc,nullptr,&boxCompact003_);
                }
                if(boxCompact003_){
                    UINT dest=0;
                    for(const auto& run:runs){
                        const UINT bytes=UINT(sizeof(GpuBoxInstance));
                        D3D11_BOX region{run.first*bytes,0,0,(run.first+run.second)*bytes,1,1};
                        context_->CopySubresourceRegion(boxCompact003_.Get(),0,dest*bytes,0,0,boxInstances_.Get(),0,&region);
                        dest+=run.second;
                    }
                    usePackedBoxes003=true;
                }
            }
        }
        zr.mark(zrMirror?"mirror_depth":"main_depth");
        // Scratch masks are valid only for this camera/pass. When a depth
        // prepass is active, reuse the exact same visibility for color.
        const bool reuseLtVisibility=ltDraw&&depthPrepass&&cullEnabled;
        if(reuseLtVisibility) {
            ltStaticVisibility_.resize(ltStaticChunks_.size());
            ltSlotVisibility_.resize(ltSlots_.size());
            for(size_t i=0;i<ltStaticChunks_.size();++i)
                ltStaticVisibility_[i]=uint8_t(visibleForPass(ltStaticChunks_[i]));
            for(size_t i=0;i<ltSlots_.size();++i) {
                const auto& slot=ltSlots_[i];
                ltSlotVisibility_[i]=uint8_t(visibleForPass(DrawChunk{0,0,slot.mn,slot.mx}));
            }
        }
        auto drawLtInstances=[&](bool depthPass) {
            UINT start=0,count=0;
            auto flush=[&] {
                if(!count)return;
                context_->Draw(count,start);
                if(depthPass)reflectDepthTriangles+=count/3;
                else {++drawCalls;submittedVertices+=count;reflectColorTriangles+=count/3;}
                count=0;
            };
            for(size_t chunkIndex=0;chunkIndex<ltStaticChunks_.size();++chunkIndex) {
                const auto& chunk=ltStaticChunks_[chunkIndex];
                if(cullEnabled && !(reuseLtVisibility?ltStaticVisibility_[chunkIndex]!=0:visibleForPass(chunk))){flush();continue;}
                if(count && start+count!=chunk.first)flush();
                if(!count)start=chunk.first;
                count+=chunk.count;
            }
            flush();
            ID3D11Buffer* buffers[]={ltInstanceVertices_.Get(),ltInstanceTransforms_.Get()};
            UINT strides[]={UINT(sizeof(GpuVertex)),UINT(sizeof(LtInstance))},offsets[]={0,0};
            context_->IASetInputLayout(ltInstanceLayout_.Get());
            context_->IASetVertexBuffers(0,2,buffers,strides,offsets);
            context_->VSSetShader(ltInstanceVs_.Get(),nullptr,0);
            // Only these instances use exactly the same VS and geometry in
            // both passes. Other geometry may use a position-only depth VS.
            const char* equalOpt=std::getenv("CSE_WARP_LT_DEPTH_EQUAL");
            const bool equalColor=!depthPass&&depthPrepass&&!secondary&&!multires&&
                !escDirect&&!genesis010Bench&&ltEqualDepth_&&
                equalOpt&&std::strcmp(equalOpt,"1")==0;
            if(equalColor)context_->OMSetDepthStencilState(ltEqualDepth_.Get(),0);
            for(const auto& batch:ltBatches_) {
                UINT first=0,n=0;
                auto submit=[&] {
                    if(!n)return;
                    if(equalColor){
                        const char* diagnostic=std::getenv("CSE_WARP_OPT_DIAGNOSTICS");
                        static std::atomic<bool> reported{false};
                        if(diagnostic&&std::strcmp(diagnostic,"1")==0&&!reported.exchange(true)){
                            std::fprintf(stderr,"WARP_045_DEPTH_EQUAL=1\n");std::fflush(stderr);
                        }
                    }
                    context_->DrawInstanced(batch.count,n,batch.firstVertex,first);
                    const uint64_t vertices=uint64_t(batch.count)*n;
                    if(depthPass)reflectDepthTriangles+=vertices/3;
                    else {++drawCalls;submittedVertices+=vertices;reflectColorTriangles+=vertices/3;}
                    n=0;
                };
                for(UINT j=0;j<batch.instanceCount;++j) {
                    const UINT i=batch.firstInstance+j;const auto& slot=ltSlots_[i];
                    if(cullEnabled && !(reuseLtVisibility?ltSlotVisibility_[i]!=0:
                       visibleForPass(DrawChunk{0,0,slot.mn,slot.mx}))){submit();continue;}
                    if(!n)first=i;
                    ++n;
                }
                submit();
            }
            if(equalColor)context_->OMSetDepthStencilState(depth_.Get(),0);
            bindMainGeometry();
        };
        if(depthPrepass){
            if(!secondary)nativeTiming.depthBegin();
            const char* depthOpt=std::getenv("M3D_V17_ZMEMORY_DEPTH");
        const int depthOptOverride=cse::warp::optical::currentOptions().memoryDepth;
            // DX11-R005: reuse the position-only vertex shader for native raster.
            // Primary depth has no pixel shader; reflection clipping still needs full outputs.
            const char* rasterDepth005=std::getenv("CSE_WARP_DX11_LEAN_DEPTH_005");
            const bool nativeLean005=!lumaBvh&&rasterDepth005&&std::strcmp(rasterDepth005,"1")==0;
            const bool leanDepth=(lumaBvh||nativeLean005)&&!secondary&&depthVs_&&depthLayout_&&(depthOptOverride>=0 ? depthOptOverride!=0 : (!depthOpt||std::strcmp(depthOpt,"0")!=0));
            if(leanDepth){
                UINT depthStride=split?12u:stride;context_->IASetInputLayout(depthLayout_.Get());
                context_->IASetVertexBuffers(0,1,&vb,&depthStride,&offset);context_->VSSetShader(depthVs_.Get(),nullptr,0);
            }
            context_->OMSetRenderTargets(0,nullptr,ds);
            context_->PSSetShader(secondary?reflectionDepthPs_.Get():nullptr,nullptr,0);
            // Static opaque walls, floors and other architectural meshes.
            if(ltDraw)drawLtInstances(true);
            if(vertexCount_ && !ltDraw){
                if(compact){if(compactCount)context_->DrawIndexed(compactCount,0,0);reflectDepthTriangles+=compactCount/3;}
                else if(!cullEnabled){if(staticGeometryPreparationEnabled_)context_->DrawIndexed(indexCount_,0,0);else context_->Draw(vertexCount_,0);reflectDepthTriangles+=(staticGeometryPreparationEnabled_?indexCount_:vertexCount_)/3;}
                else if(planStatic){for(const auto& run:depthRunsStatic_.depth){if(staticGeometryPreparationEnabled_)context_->DrawIndexed(run.count,run.first,0);else context_->Draw(run.count,run.first);reflectDepthTriangles+=run.count/3;}}
                else{
                    UINT start=0,count=0;
                    auto flush=[&]{if(count){if(staticGeometryPreparationEnabled_)context_->DrawIndexed(count,start,0);else context_->Draw(count,start);reflectDepthTriangles+=count/3;count=0;}};
                    for(const DrawChunk& chunk:chunks_){
                        if(!chunkVisible(chunk,chunks_,dxChunkMask_)){flush();continue;}
                        if(count&&start+count!=chunk.first)flush();
                        if(!count)start=chunk.first;
                        count+=chunk.count;
                    }
                    flush();
                }
            }
            if(leanDepth)depthOnlyIndices+=reflectDepthTriangles*3u;
            if(genericTransforms_){
                ID3D11Buffer* buffers[]={genericVertices_.Get(),genericTransforms_.Get()};
                UINT strides[]={UINT(sizeof(GpuVertex)),UINT(generic_.optical?sizeof(LtInstance):sizeof(InstanceTransform))},offsets[]={0,0};
                context_->IASetInputLayout(generic_.optical?ltInstanceLayout_.Get():genericLayout_.Get());
                context_->IASetVertexBuffers(0,2,buffers,strides,offsets);
                context_->VSSetShader(generic_.optical?ltInstanceVs_.Get():genericVs_.Get(),nullptr,0);
                generic_.draw([&](V mn,V mx){return !cullEnabled||visibleForPass(DrawChunk{0,0,mn,mx});},
                    [&](uint32_t first,uint32_t vertices,uint32_t instance,uint32_t count){
                        context_->DrawInstanced(vertices,count,first,instance);
                        reflectDepthTriangles+=uint64_t(vertices/3)*count;
                    });
            }
            // Instanced opaque boxes: buildings/large occluders.
            if(boxInstanceCount_){
                ID3D11Buffer* buffers[]={boxVertices_.Get(),usePackedBoxes003?boxCompact003_.Get():boxInstances_.Get()};
                UINT strides[]={UINT(sizeof(GpuVertex)),UINT(sizeof(GpuBoxInstance))};
                UINT offsets[]={0,0};
                context_->IASetInputLayout(boxLayout_.Get());
                context_->IASetVertexBuffers(0,2,buffers,strides,offsets);
                context_->VSSetShader(boxVs_.Get(),nullptr,0);
                if(usePackedBoxes003){context_->DrawInstanced(36,packedBoxes003,0,0);reflectDepthTriangles+=uint64_t(packedBoxes003)*12;}
                else if(!cullEnabled){context_->DrawInstanced(36,boxInstanceCount_,0,0);reflectDepthTriangles+=uint64_t(boxInstanceCount_)*12;}
                else if(planBoxes){for(const auto& run:depthRunsBoxes_.depth){context_->DrawInstanced(36,run.count,0,run.first);reflectDepthTriangles+=uint64_t(run.count)*12;}}
                else{
                    UINT first=0,count=0;
                    auto flush=[&]{
                        if(count){context_->DrawInstanced(36,count,0,first);reflectDepthTriangles+=uint64_t(count)*12;count=0;}
                    };
                    for(const DrawChunk& chunk:boxChunks_){
                        if(!chunkVisible(chunk,boxChunks_,dxBoxMask_)){flush();continue;}
                        if(count&&first+count!=chunk.first)flush();
                        if(!count)first=chunk.first;
                        count+=chunk.count;
                    }
                    flush();
                }
                // Main geometry is restored once below by bindMainGeometry().
                // No draw occurs between here and that restoration.
            }
            if(!secondary)nativeTiming.depthEnd();
            // Restore the selected color shader, including Object004, after Z-prepass.
            bindSceneTargets();
            context_->PSSetShader(mainPixel,nullptr,0);
            // Without lean depth or box draws, the original IA/VS bindings
            // have not changed during the depth pass.
            if(leanDepth||boxInstanceCount_||genericTransforms_)bindMainGeometry();
        }
        zr.mark(zrMirror?"mirror_opaque":"main_opaque");
        if(ltDraw)drawLtInstances(false);
        if(vertexCount_ && !ltDraw){
            if(compact){if(compactCount){context_->DrawIndexed(compactCount,0,0);++drawCalls;}submittedVertices+=compactCount;reflectColorTriangles+=compactCount/3;}
            else if(!cullEnabled){
                if(staticGeometryPreparationEnabled_)context_->DrawIndexed(indexCount_,0,0);
                else context_->Draw(vertexCount_,0);
                ++drawCalls;
                submittedVertices=staticGeometryPreparationEnabled_?indexCount_:vertexCount_;
                reflectColorTriangles+=submittedVertices/3;
            }else if(planStatic){
                for(const auto& run:depthRunsStatic_.color){if(staticGeometryPreparationEnabled_)context_->DrawIndexed(run.count,run.first,0);else context_->Draw(run.count,run.first);++drawCalls;submittedVertices+=run.count;reflectColorTriangles+=run.count/3;}
            }else{
                // Merge adjacent visible batches to avoid thousands of draw
                // calls. A scene with every batch visible stays one Draw().
                UINT start=0,count=0;
                auto flush=[&]{
                    if(!count)return;
                    if(staticGeometryPreparationEnabled_)context_->DrawIndexed(count,start,0);else context_->Draw(count,start);
                    ++drawCalls;
                    submittedVertices+=count;
                    reflectColorTriangles+=count/3;
                    count=0;
                };
                for(const DrawChunk& chunk:chunks_){
                    if(!chunkVisible(chunk,chunks_,dxChunkMask_)){flush();continue;}
                    if(count && start+count!=chunk.first)flush();
                    if(!count)start=chunk.first;
                    count+=chunk.count;
                }
                flush();
            }
        }
        
        if(genericTransforms_){
            ID3D11Buffer* buffers[]={genericVertices_.Get(),genericTransforms_.Get()};
            UINT strides[]={UINT(sizeof(GpuVertex)),UINT(generic_.optical?sizeof(LtInstance):sizeof(InstanceTransform))},offsets[]={0,0};
            context_->IASetInputLayout(generic_.optical?ltInstanceLayout_.Get():genericLayout_.Get());
            context_->IASetVertexBuffers(0,2,buffers,strides,offsets);
            context_->VSSetShader(generic_.optical?ltInstanceVs_.Get():genericVs_.Get(),nullptr,0);
            generic_.draw([&](V mn,V mx){return !cullEnabled||visibleForPass(DrawChunk{0,0,mn,mx});},
                [&](uint32_t first,uint32_t vertices,uint32_t instance,uint32_t count){
                    context_->DrawInstanced(vertices,count,first,instance);++drawCalls;
                    submittedVertices+=uint64_t(vertices)*count;
                    reflectColorTriangles+=uint64_t(vertices/3)*count;
                });
        }
        if(compact&&compactCount)context_->IASetIndexBuffer(indexBuffer_.Get(),DXGI_FORMAT_R32_UINT,0);
        if(boxInstanceCount_){
            ID3D11Buffer* buffers[]={boxVertices_.Get(),usePackedBoxes003?boxCompact003_.Get():boxInstances_.Get()};
            UINT strides[]={UINT(sizeof(GpuVertex)),UINT(sizeof(GpuBoxInstance))};
            UINT offsets[]={0,0};
            context_->IASetInputLayout(boxLayout_.Get());
            context_->IASetVertexBuffers(0,2,buffers,strides,offsets);
            context_->VSSetShader(boxVs_.Get(),nullptr,0);
            auto drawBoxes=[&](UINT first,UINT count){
                if(!count)return;
                context_->DrawInstanced(36,count,0,first);
                ++drawCalls;
                submittedBoxInstances+=count;
                reflectColorTriangles+=uint64_t(count)*12;
            };
            if(usePackedBoxes003){drawBoxes(0,packedBoxes003);}
            else if(!cullEnabled){
                drawBoxes(0,boxInstanceCount_);
            }else if(planBoxes){for(const auto& run:depthRunsBoxes_.color)drawBoxes(run.first,run.count);
            }else{
                UINT first=0,count=0;
                auto flush=[&]{drawBoxes(first,count);count=0;};
                for(const DrawChunk& chunk:boxChunks_){
                    if(!chunkVisible(chunk,boxChunks_,dxBoxMask_)){flush();continue;}
                    if(count && first+count!=chunk.first)flush();
                    if(!count)first=chunk.first;
                    count+=chunk.count;
                }
                flush();
            }
            context_->IASetInputLayout(layout_.Get());
            context_->VSSetShader(vs_.Get(),nullptr,0);
            context_->IASetVertexBuffers(0,1,&vb,&stride,&offset);
        }
        
        
        if(ellipseInstanceCount_){
            std::array<std::vector<GpuEllipseInstance>,3> level;
            for(auto& bucket:level)bucket.reserve(ellipseInstanceCount_/3+1);
            const char* disableLod=std::getenv("M3D_V17_DISABLE_LOD");
            const bool lodEnabled=quality.dynamicLod
                &&!(disableLod && std::strcmp(disableLod,"1")==0);
            for(const auto& sphere:ellipses_){
                const V center{sphere.center[0],sphere.center[1],sphere.center[2]};
                const float radius=std::max({sphere.radii[0],sphere.radii[1],sphere.radii[2]});
                const DrawChunk bounds{0,0,{center.x-radius,center.y-radius,center.z-radius},
                                           {center.x+radius,center.y+radius,center.z+radius}};
                if(cullEnabled&&!visibleForPass(bounds))continue;
                const float z=std::max(.10f,dot(center-activeCam.eye,activeCam.f));
                const float projectedRadius=radius*float(pw)/(2.f*std::max(.01f,activeCam.tanHalf)*z);
                const float lodScale=100.f/float(quality.lodQualityPercent);
                const int lod=(!lodEnabled||projectedRadius>=48.f*lodScale)?2
                    :(projectedRadius>=14.f*lodScale?1:0);
                level[lod].push_back(sphere);
            }
            // One small streaming allocation/update for all visible
            // ellipsoids, not a per-object Draw() or a CPU rebuild.
            // DX11-R006: no streaming upload or state changes for an empty visible set.
            if(!level[0].empty()||!level[1].empty()||!level[2].empty()){
                D3D11_MAPPED_SUBRESOURCE ellipseMap{};
                hr=context_->Map(ellipseInstances_.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&ellipseMap);
                if(FAILED(hr)){error=L"Mise à jour des LOD ellipsoïdes impossible.";return false;}
                GpuEllipseInstance* dest=static_cast<GpuEllipseInstance*>(ellipseMap.pData);
                for(const auto& bucket:level){
                    if(bucket.empty())continue;
                    std::memcpy(dest,bucket.data(),bucket.size()*sizeof(GpuEllipseInstance));
                    dest+=bucket.size();
                }
                context_->Unmap(ellipseInstances_.Get(),0);
                context_->IASetInputLayout(ellipseLayout_.Get());
                context_->VSSetShader(ellipseVs_.Get(),nullptr,0);
                UINT first=0;
                for(size_t lod=0;lod<level.size();++lod){
                    const UINT count=UINT(level[lod].size());
                    if(!count)continue;
                    ID3D11Buffer* buffers[]={ellipseVertices_[lod].Get(),ellipseInstances_.Get()};
                    UINT strides[]={UINT(sizeof(GpuVertex)),UINT(sizeof(GpuEllipseInstance))};
                    UINT offsets[]={0,0};
                    context_->IASetVertexBuffers(0,2,buffers,strides,offsets);
                    context_->DrawInstanced(ellipseVertexCounts_[lod],count,0,first);
                    ++drawCalls;
                    submittedEllipseInstances+=count;
                    submittedEllipseTriangles+=uint64_t(ellipseVertexCounts_[lod]/3)*count;
                    reflectColorTriangles+=uint64_t(ellipseVertexCounts_[lod]/3)*count;
                    first+=count;
                }
                context_->IASetInputLayout(layout_.Get());
                context_->VSSetShader(vs_.Get(),nullptr,0);
                context_->IASetVertexBuffers(0,1,&vb,&stride,&offset);
            }
        }
        
        
        if(foliageInstanceCount_){
            std::array<std::vector<GpuEllipseInstance>,3> buckets;
            for(auto& bucket:buckets)bucket.reserve(foliageInstanceCount_/3+1);
            const char* disabled=std::getenv("M3D_V17_DISABLE_LOD");
            const bool lodEnabled=quality.dynamicLod
                &&!(disabled&&std::strcmp(disabled,"1")==0);
            for(const auto& plant:foliage_){
                const V center{plant.center[0],plant.center[1],plant.center[2]};
                const float radius=std::max({plant.radii[0],plant.radii[1],plant.radii[2]});
                const DrawChunk bounds{0,0,{center.x-radius,center.y-radius,center.z-radius},
                    {center.x+radius,center.y+radius,center.z+radius}};
                if(cullEnabled&&!visibleForPass(bounds))continue;
                const float z=std::max(.10f,dot(center-activeCam.eye,activeCam.f));
                const float projectedRadius=radius*float(pw)/(2.f*std::max(.01f,activeCam.tanHalf)*z);
                const float lodScale=100.f/float(quality.lodQualityPercent);
                const int lod=(!lodEnabled||projectedRadius>=40.f*lodScale)?2
                    :(projectedRadius>=12.f*lodScale?1:0);
                buckets[lod].push_back(plant);
            }
            // DX11-R006: no streaming upload or state changes for an empty visible set.
            if(!buckets[0].empty()||!buckets[1].empty()||!buckets[2].empty()){
                D3D11_MAPPED_SUBRESOURCE foliageMap{};
                hr=context_->Map(foliageInstances_.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&foliageMap);
                if(FAILED(hr)){error=L"Mise à jour des LOD du feuillage impossible.";return false;}
                GpuEllipseInstance* dest=static_cast<GpuEllipseInstance*>(foliageMap.pData);
                for(const auto& bucket:buckets){
                    if(bucket.empty())continue;
                    std::memcpy(dest,bucket.data(),bucket.size()*sizeof(GpuEllipseInstance));
                    dest+=bucket.size();
                }
                context_->Unmap(foliageInstances_.Get(),0);
                context_->IASetInputLayout(ellipseLayout_.Get());
                context_->VSSetShader(ellipseVs_.Get(),nullptr,0);
                UINT first=0;
                for(size_t lod=0;lod<buckets.size();++lod){
                    const UINT count=UINT(buckets[lod].size());
                    if(!count)continue;
                    ID3D11Buffer* buffers[]={foliageVertices_[lod].Get(),foliageInstances_.Get()};
                    UINT strides[]={UINT(sizeof(GpuVertex)),UINT(sizeof(GpuEllipseInstance))};
                    UINT offsets[]={0,0};
                    context_->IASetVertexBuffers(0,2,buffers,strides,offsets);
                    context_->DrawInstanced(foliageVertexCounts_[lod],count,0,first);
                    ++drawCalls;
                    submittedFoliageTriangles+=uint64_t(foliageVertexCounts_[lod]/3)*count;
                    reflectColorTriangles+=uint64_t(foliageVertexCounts_[lod]/3)*count;
                    submittedFoliageInstances+=count;
                    first+=count;
                }
                context_->IASetInputLayout(layout_.Get());
                context_->VSSetShader(vs_.Get(),nullptr,0);
                context_->IASetVertexBuffers(0,1,&vb,&stride,&offset);
            }
        }
        zr.mark(zrMirror?"mirror_tail":"main_transparent");
        if(!genesis010Bench&&!transparent_.empty()&&cb.zPlaneIds[3]<.5f){
            const auto& transparentOrder=transparentSort_.sort(activeCam.f);
            // The same immutable geometry and exact sorted order produce the
            // same bytes. Avoid WRITE_DISCARD and CPU copy when unchanged.
            if(preparation&&transparentUploaded_&&transparentOrder==lastTransparentOrder_){
                lt2TransparentReused=true;
            }else{
                D3D11_MAPPED_SUBRESOURCE transparentMap{};hr=context_->Map(transparentVertices_.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&transparentMap);
                if(FAILED(hr)){error=L"Impossible de préparer les surfaces transparentes DirectX 11.";return false;}
                auto* out=static_cast<GpuVertex*>(transparentMap.pData);for(size_t i:transparentOrder)for(const auto& v:transparent_[i].v)*out++=v;context_->Unmap(transparentVertices_.Get(),0);
                transparentUploaded_=false;
                if(preparation){
                    try{lastTransparentOrder_=transparentOrder;transparentUploaded_=true;}
                    catch(const std::bad_alloc&){lastTransparentOrder_.clear();}
                }
            }
            context_->IASetInputLayout(layout_.Get());
            context_->VSSetShader(vs_.Get(),nullptr,0);
            UINT transparentStride=sizeof(GpuVertex);ID3D11Buffer* transparentBuffer=transparentVertices_.Get();context_->IASetVertexBuffers(0,1,&transparentBuffer,&transparentStride,&offset);
            // Transparent layers have no matching depth in the opaque buffer.
            // Write a zero post-effect mask while preserving normal color blending.
            const bool transparentSurface=captureSsrSurface&&(reflectionPost||aoRequested);
            if(transparentSurface){
                ID3D11RenderTargetView* targets[]={rt,ssrPass_.surfaceTarget()};
                context_->OMSetRenderTargets(2,targets,ds);
                context_->PSSetShader(materialCaptureShader(hybridOptics,escDirect),nullptr,0);
            }else if(captureSsrSurface){
                context_->OMSetRenderTargets(1,&rt,ds);
                context_->PSSetShader(ps_.Get(),nullptr,0);
            }
            context_->OMSetDepthStencilState(transparentDepth_.Get(),0);
            context_->OMSetBlendState(transparentSurface?surfaceMaskBlend_.Get():blend_.Get(),nullptr,0xffffffffu);
            context_->Draw(UINT(transparent_.size()*3),0);++drawCalls;
            context_->OMSetBlendState(nullptr,nullptr,0xffffffffu);context_->OMSetDepthStencilState(depth_.Get(),0);
            bindMainGeometry();
        }
            if(secondary&&reflectSlot<2){
                auto& p=reflectPasses[reflectSlot];
                p.colorTriangles=reflectColorTriangles;p.depthTriangles=reflectDepthTriangles;
                p.cpuCull=reflectionCull&&cullEnabled;p.depthPrepass=depthPrepass;
            }
            return true;
        };
        zr.mark("optics");
        // Secondary passes only render opaque geometry. No recursive reflections.
        ID3D11ShaderResourceView* noOptics[3]={nullptr,nullptr,nullptr};
        context_->PSSetShaderResources(8,3,noOptics);
        double reflectionGpuSum=0.;uint32_t reflectionGpuSamples=0;
        const char* timingEnv=std::getenv("M3D_V17_ZREFLECT_GPU_TIMING");
        ReflectionTimer* timing=nativeHwnd&&anyReflection&&timingEnv&&std::strcmp(timingEnv,"1")==0
            ?acquireReflectionTimer(reflectionGpuSum,reflectionGpuSamples):nullptr;
        if(timing){context_->Begin(timing->disjoint.Get());context_->End(timing->begin.Get());}
        nativeTiming.mark(1);frameProfile.mark(1);const auto reflectSubmitStart=Clock::now();
        if(escProjected){
            static const bool enabled=m3d::lt25::optionEnabled("CSE_WARP_LT25_SHARED_LIGHT_CACHE")||[](){const char* v=std::getenv("CSE_WARP_LT25_BLOCK_LIGHT_012");return v&&std::strcmp(v,"1")==0;}();
            const auto lightInputs=enabled?escargot_gpu::lt25::LightInputs::from(cb):escargot_gpu::lt25::LightInputs{};
            if(!projectedOptics_.render(device_.Get(),context_.Get(),scene,cam,shadows,shadowRevision_,shadowSrv_.Get(),*escargotInput->build,w,h,clear,constants_.Get(),albedo_.Get(),preservedAlbedo_?preservedAlbedo_.Get():albedo_.Get(),sampler_.Get(),probeSampler_.Get(),scissorRaster_.Get(),depth_.Get(),transparentDepth_.Get(),blend_.Get(),escProfile,error,enabled?&lightInputs:nullptr))return false;
        }
        for(size_t i=0;i<zActive_.size();++i){
            const auto id=zActive_[i].id;const auto& p=zRuntime_.patch(id);
            reflectSlot=i;reflectPasses[i].planeId=id;
            const auto m=zreflect::mirrorCamera(cam,p.normal,p.offset);
            const float sign=zreflect::planeDistance(cam.eye,p)>=0?1.f:-1.f;
            cb.zClip[0]=sign*p.normal.x;cb.zClip[1]=sign*p.normal.y;cb.zClip[2]=sign*p.normal.z;
            cb.zClip[3]=-sign*float(p.offset)-(zRuntime_.water(id)?0.f:.001f);
            cb.zPlaneIds[3]=1.f;activeCam=m;
            cb.reflectionControls[0]=zRuntime_.water(id)?1.f:0.f; // water-specific clipping only
            if(!drawScene(zTargets_[i].rtv.Get(),zTargets_[i].dsv.Get(),zTargets_[i].w,zTargets_[i].h,false,false)){
                if(timing){context_->End(timing->end.Get());context_->End(timing->disjoint.Get());timing->pending=true;++reflectionTimingEpoch_;}
                return false;
            }
            zr.mark("mirror_tail_setup");
            context_->OMSetRenderTargets(0,nullptr,nullptr);
            cb.zPlaneIds[i]=float(id+1u);
            auto put4=[](float* dest,V v,float w){dest[0]=v.x;dest[1]=v.y;dest[2]=v.z;dest[3]=w;};
            put4(cb.zEye[i],m.eye,m.tanHalf);put4(cb.zForward[i],m.f,m.aspect);
            put4(cb.zRight[i],m.r,0);put4(cb.zUp[i],m.u,0);
        }
        if(timing){context_->End(timing->end.Get());context_->End(timing->disjoint.Get());timing->pending=true;}
        nativeTiming.mark(2);frameProfile.mark(2);escProfile.opticalSubmitMs=std::chrono::duration<double,std::milli>(Clock::now()-reflectSubmitStart).count();
        const double reflectSubmitMs=zActive_.empty()?0.:std::chrono::duration<double,std::milli>(Clock::now()-reflectSubmitStart).count();
        cb.zPlaneIds[3]=0.f;activeCam=cam;
        cb.reflectionControls[0]=0.f;
        cb.zPlaneIds[2]=escProjected?-4.f:escDirect?-3.f:(escGpu?-2.f:(escEnabled?-1.f:float(zActive_.size())));
        if(genesis010Mode){
            if(!verticesSrv_||boxInstanceCount_||ellipseInstanceCount_||foliageInstanceCount_||sampleCount_!=quality.msaaSamples){
                error=L"GENESIS010 incomplete opaque geometry or MSAA unavailable";return false;
            }
            context_->OMSetRenderTargets(0,nullptr,nullptr);
            genesis010::Params p{};
            auto put=[](float* dest,V v){dest[0]=v.x;dest[1]=v.y;dest[2]=v.z;};
            put(p.eye,cam.eye);put(p.forward,cam.f);put(p.right,cam.r);put(p.up,cam.u);
            p.dims[0]=UINT(w);p.dims[1]=UINT(h);p.dims[2]=(indicesSrv_?indexCount_:vertexCount_)/3u;p.dims[3]=splitGeometry_?12u:36u;
            p.config[0]=indicesSrv_?1u:0u;p.config[1]=genesis010Mode;p.config[3]=genesis010::envLanes();
            p.projection[0]=cam.tanHalf;p.projection[1]=cam.aspect;p.projection[2]=cb.nearPlane;p.projection[3]=cb.farPlane;p.options[0]=sampleCount_;
            zr.mark("genesis010_visibility");
            slot.genesisTiming=!nativeHwnd&&slot.queryReady&&slot.genesisStart&&slot.genesisVisible&&slot.genesisShaded;
            if(slot.genesisTiming)context_->End(slot.genesisStart.Get());
            const std::vector<genesis010::WorkBlock>* work=nullptr;
            uint32_t workTriangles=p.dims[2];
            if(genesis010Mode>=4){
                genesis011Work_.clear();workTriangles=0;
                const unsigned spatialWindow=genesis010::spatialWindow(genesis010Mode);
                std::vector<uint32_t> spatialKeys;
                // The immutable chunk catalogue already has conservative bounds.
                // Keep original primitive IDs and contiguous source order. No
                // vertex/texture relocation or geometry copies on camera motion.
                auto append=[&](uint32_t first,uint32_t n,uint32_t key=0){
                    workTriangles+=n;for(uint32_t k=0;k<n;k+=64u){genesis011Work_.push_back({first+k,(std::min)(64u,n-k)});if(spatialWindow)spatialKeys.push_back(key);}
                };
                uint32_t next=0;bool valid=true;
                constexpr size_t group=lt2::experimental004::hierarchyGroupSize;
                const bool hierarchical=staticHierarchy_.size()==(chunks_.size()+group-1)/group;
                for(size_t start=0;start<chunks_.size()&&valid;start+=group){
                    const size_t end=(std::min)(chunks_.size(),start+group);
                    bool visibleGroup=true;
                    if(hierarchical){const auto& g=staticHierarchy_[start/group];visibleGroup=!g.valid||dxFrustum.visible(g.bounds.mn,g.bounds.mx);}
                    for(size_t i=start;i<end;++i){const auto& ch=chunks_[i];
                        if(ch.first%3u||ch.count%3u||ch.first/3u!=next||ch.count/3u>p.dims[2]-next){valid=false;break;}
                        if(visibleGroup&&dxFrustum.visible(ch.mn,ch.mx)){
                            uint32_t key=0;if(spatialWindow){const V delta=(ch.mn+ch.mx)*.5f-cam.eye;
                                key=genesis010::spatialKey(dot(delta,cam.r),dot(delta,cam.u),dot(delta,cam.f),cam.tanHalf,cam.aspect);}
                            append(ch.first/3u,ch.count/3u,key);
                        }
                        next+=ch.count/3u;
                    }
                }
                if(!valid||next!=p.dims[2]){genesis011Work_.clear();spatialKeys.clear();workTriangles=0;append(0,p.dims[2]);}
                if(spatialWindow)genesis010::sortLocalized(genesis011Work_,spatialKeys,spatialWindow);
                work=&genesis011Work_;
            }
            genesis010::ProfileMarkers markers{};
            const char* detail=std::getenv("CSE_WARP_GENESIS015_PROFILE");
            slot.genesisDetailTiming=slot.genesisTiming&&genesis010Mode>=4&&genesis010Mode!=6&&genesis010Mode!=7&&detail&&std::strcmp(detail,"1")==0;
            if(slot.genesisDetailTiming)for(size_t i=0;i<5;++i){markers.q[i]=slot.genesisDetail[i].Get();if(!markers.q[i])slot.genesisDetailTiming=false;}
            if(!genesis010Visibility_.run(device_.Get(),context_.Get(),verticesSrv_.Get(),indicesSrv_.Get(),p,error,false,work,slot.genesisDetailTiming?&markers:nullptr))return false;
            slot.genesisWorkTriangles=workTriangles;
            if(genesis010Mode>=4&&!nativeHwnd){
                if(!slot.genesisStatus){D3D11_BUFFER_DESC b{};b.ByteWidth=16;b.Usage=D3D11_USAGE_STAGING;b.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
                    if(FAILED(device_->CreateBuffer(&b,nullptr,&slot.genesisStatus))){error=L"GENESIS011 diagnostics allocation failed";return false;}}
                context_->CopyResource(slot.genesisStatus.Get(),genesis010Visibility_.statusBuffer());slot.genesisStatusValid=true;
            }
            if(slot.genesisTiming)context_->End(slot.genesisVisible.Get());
            cb.reflectionControls[1]=1.f/float(w);cb.reflectionControls[2]=1.f/float(h);
            if(!uploadFrameConstants(cb)){error=L"GENESIS010 frame upload failed";return false;}
            ID3D11ShaderResourceView* srvs[45]{};
            srvs[0]=albedo_.Get();srvs[1]=shadowSrv_.Get();srvs[2]=roughness_.Get();srvs[3]=normal_.Get();
            srvs[4]=srvs[5]=hybrid?lumaTraceCompute_.probeSrv():nullptr;
            srvs[6]=preservedAlbedo_?preservedAlbedo_.Get():albedo_.Get();srvs[7]=lumaTraceCompute_.radianceSrv();
            if(lt2Ready){srvs[30]=lumaTraceCompute_.extendedMapSrv();srvs[31]=lumaTraceCompute_.extendedRadianceSrv();srvs[32]=verticesSrv_.Get();srvs[33]=indicesSrv_.Get();srvs[34]=lumaTraceCompute_.extendedStateSrv();srvs[35]=lumaTraceCompute_.extendedSampleStateSrv();}
            if(surfaceReady){srvs[36]=lumaTraceCompute_.surfaceMapSrv();srvs[37]=lumaTraceCompute_.surfaceChartsSrv();srvs[38]=lumaTraceCompute_.surfaceAtlasSrv();}
            srvs[39]=cb.lt2IndexBounds[2]?zMemoryGrid_.view():nullptr;srvs[40]=shadowEdgeSrv_.Get();
            srvs[41]=genesis010Visibility_.ownerView();srvs[42]=genesis010Visibility_.depthView();srvs[43]=verticesSrv_.Get();srvs[44]=indicesSrv_.Get();
            ID3D11SamplerState* samplers[]={sampler_.Get(),probeSampler_.Get()};
            genesis010::ComposeParams cp{UINT(w),UINT(h),sampleCount_,vertexCount_,indicesSrv_?1u:0u,splitGeometry_?1u:0u,p.dims[2],0u};
            zr.mark("genesis010_lighting");
            if(!genesis010Composer_.run(device_.Get(),context_.Get(),cp,constants_.Get(),srvs,samplers,error))return false;
            if(slot.genesisTiming)context_->End(slot.genesisShaded.Get());
            context_->CopyResource(sampleCount_>1?resolve_.Get():target_.Get(),genesis010Composer_.texture());
            submittedVertices=workTriangles*3u;
            static bool logged=false;if(!logged){std::fprintf(stderr,"GENESIS010_COMPUTE_ACTIVE mode=%u msaa=%u triangles=%u raster_draw_calls=0 omitted_transparent_triangles=%zu\n",genesis010Mode,sampleCount_,p.dims[2],transparent_.size());logged=true;}
        }else if(multires){
            if(!drawScene(lowRtv_.Get(),lowDsv_.Get(),lowW_,lowH_,false,true) ||
               !drawScene(rtv_.Get(),dsv_.Get(),w,h,true,false))return false;
            zr.mark("multires_merge");
            if(sampleCount_>1)
                context_->ResolveSubresource(resolve_.Get(),0,target_.Get(),0,DXGI_FORMAT_R8G8B8A8_UNORM);
            context_->OMSetRenderTargets(1,mergeRtv_.GetAddressOf(),nullptr);
            D3D11_VIEWPORT vp{};vp.Width=float(w);vp.Height=float(h);vp.MinDepth=0;vp.MaxDepth=1;
            context_->RSSetViewports(1,&vp);
            context_->RSSetState(raster_.Get());
            context_->OMSetDepthStencilState(nullptr,0);
            context_->OMSetBlendState(nullptr,nullptr,0xffffffffu);
            context_->IASetInputLayout(nullptr);
            context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            context_->VSSetShader(mergeVs_.Get(),nullptr,0);
            context_->PSSetShader(mergePs_.Get(),nullptr,0);
            ID3D11ShaderResourceView* srcs[]={lowSrv_.Get(),
                sampleCount_>1?resolveSrv_.Get():targetSrv_.Get()};
            context_->PSSetShaderResources(0,2,srcs);
            ID3D11SamplerState* spl=probeSampler_.Get();
            context_->PSSetSamplers(0,1,&spl);
            context_->Draw(3,0);++drawCalls;
            ID3D11ShaderResourceView* empty[]={nullptr,nullptr};
            context_->PSSetShaderResources(0,2,empty);
        }else if(!drawScene(rtv_.Get(),dsv_.Get(),w,h,false,false))return false;
        zr.mark("atmosphere");
        // Apply atmosphere to primary camera only.
        const bool atmosphereOn=atmosphereDensity>0.f || rainStrength>0.f || heightFog.density>0.f;
        if(atmosphereOn){
            context_->OMSetRenderTargets(0,nullptr,nullptr);
            if(sampleCount_>1)context_->ResolveSubresource(resolve_.Get(),0,target_.Get(),0,DXGI_FORMAT_R8G8B8A8_UNORM);
            if(!atmospherePass_.draw(device_.Get(),context_.Get(),atmosphereDepthSrv_.Get(),shadowSrv_.Get(),
                sampleCount_>1?atmosphereResolveRtv_.Get():rtv_.Get(),raster_.Get(),scene,cam,shadows,
                sampleCount_,unsigned(w),unsigned(h),atmosphereDensity,heightFog,shadowDepthScale_,rainStrength,
                cse::warp::optical::currentOptions().weatherSeconds,daylight,lampFactor,error))return false;
            auto& weather=cse::warp::optical::currentOptions();
            weather.atmosphereApplied=atmosphereDensity>0.f; weather.rainApplied=rainStrength>0.f;
            weather.fogApplied=heightFog.density>0.f;
            ++drawCalls;
        }
        // Resolve once for the optional reflection and surface passes. Each
        // pass copies its input before writing to the shared resolve target.
        effect_timing::Frame effectFrame(effectTimer_,device_.Get(),context_.Get(),
            opticalOptions.effectTiming&&(reflectionPost||surfacePost));
        bool ssrApplied=false, surfaceApplied=false;
        const bool temporal=ssrRequested&&opticalOptions.ssrTemporal&&scene.gpuCacheIdentity&&
            rainStrength<=0.f&&!rasterCloudsEnabled.load(std::memory_order_acquire);
        if(reflectionPost||surfacePost){
            context_->OMSetRenderTargets(0,nullptr,nullptr);
            if(sampleCount_>1&&!atmosphereOn)
                context_->ResolveSubresource(resolve_.Get(),0,target_.Get(),0,DXGI_FORMAT_R8G8B8A8_UNORM);
        }
        // Apply contact occlusion to the ambient share before adding screen
        // reflections. Bloom is composed last from the opaque HDR capture.
        auto* initialSource=sampleCount_>1?resolve_.Get():target_.Get();
        if(aoRequested){
            if(!surfaceFx_.draw(context_.Get(),initialSource,atmosphereDepthSrv_.Get(),ssrPass_.surfaceView(),
                atmosphereResolveRtv_.Get(),raster_.Get(),cam.tanHalf,cam.aspect,cb.nearPlane,cb.farPlane,
                true,false,effectFrame.get(),error))return false;
            surfaceApplied=true;++drawCalls;
        }
        if(reflectionPost){
            effect_timing::Scope timing(effectFrame.get(),effect_timing::Stage::Reflections);
            ID3D11Texture2D* source=aoRequested?resolve_.Get():initialSource;
            // Lighting and scene changes invalidate history. Small camera
            // movements are reprojected and checked against depth and normal.
            uint64_t key=scene.gpuCacheIdentity^(scene.gpuCacheRevision*0x9e3779b97f4a7c15ull)^
                (scene.gpuLightsRevision*0x94d049bb133111ebull);
            const float lightState[]={unitSun.x,unitSun.y,unitSun.z,daylight,lampFactor,exposure,
                atmosphereDensity,heightFog.density,heightFog.baseHeight,heightFog.heightFalloff};
            for(float f:lightState){uint32_t bits=0;std::memcpy(&bits,&f,sizeof(bits));key=(key^bits)*1099511628211ull;}
            if(!ssrPass_.draw(device_.Get(),context_.Get(),source,atmosphereDepthSrv_.Get(),
                atmosphereResolveRtv_.Get(),raster_.Get(),UINT(w),UINT(h),sampleCount_,
                cam.tanHalf,cam.aspect,cb.nearPlane,cb.farPlane,probeBindings,
                probesRequested?localProbes_.view():nullptr,ssrRequested,temporal,key,error))return false;
            ssrApplied=ssrRequested;++drawCalls;
        }else ssrPass_.invalidateHistory();
        if(bloomRequested){
            ID3D11Texture2D* source=(reflectionPost||aoRequested)?resolve_.Get():initialSource;
            if(!surfaceFx_.draw(context_.Get(),source,atmosphereDepthSrv_.Get(),nullptr,
                atmosphereResolveRtv_.Get(),raster_.Get(),cam.tanHalf,cam.aspect,cb.nearPlane,cb.farPlane,
                false,true,effectFrame.get(),error))return false;
            surfaceApplied=true;++drawCalls;
        }
        effectFrame.finish();
        const auto effectSample=effectTimer_.sample();
        auto setEffectTiming=[&](Stats& stats){
            if(reflectionPost){
                const auto& pixels=ssrPass_.pixelCounts();
                stats.opticalPixelCountsValid=pixels.valid;
                stats.opticalEligiblePixels=pixels.eligible;
                stats.opticalScreenHits=pixels.screenHits;
                stats.opticalProbePixels=pixels.probePixels;
                stats.opticalHistoryAccepted=pixels.historyAccepted;
            }
            if(!opticalOptions.effectTiming||!(reflectionPost||surfacePost)||!effectSample.valid)return;
            stats.surfaceGpuTimingValid=true;stats.surfaceGpuTimingFrame=effectSample.frame;
            stats.surfaceGpuTimingMask=effectSample.mask|((effectSample.mask&16u)?8u:0u);
            const auto& m=effectSample.ms;
            stats.reflectionsGpuMs=(effectSample.mask&1u)?m[0]:0;
            stats.ssaoGpuMs=(effectSample.mask&2u)?m[1]:0;
            stats.bloomGpuMs=(effectSample.mask&4u)?m[2]:0;
            stats.compositeGpuMs=((effectSample.mask&8u)?m[3]:0)+((effectSample.mask&16u)?m[4]:0);
        };
        const bool postOutput=reflectionPost||surfaceApplied;
        nativeTiming.mark(3);frameProfile.mark(3);zr.mark("resolve_copy");
        // Native DXGI presentation: all transfers remain on the GPU. The
        // offscreen raster and MSAA targets are reused; no CPU staging,
        // Map, swizzle, QImage or Qt painter is touched on this path.
        if(nativeHwnd){
            context_->OMSetRenderTargets(0,nullptr,nullptr);
            // Validate the small packet status before presenting. No image readback.
            // Native callers never request the diagnostic full packet capture.
            if(escBuilt&&!escBuild_.finish(context_.Get(),*escargotInput->buildTiming,error)){
                if(slot.queryReady){context_->End(slot.afterDraw.Get());context_->End(slot.afterCopy.Get());context_->End(slot.disjoint.Get());}
                return false;
            }
            const bool needsResolve=!genesis010Mode&&sampleCount_>1&&!multires&&!atmosphereOn&&!postOutput;
            ID3D11Texture2D* gpuSource=postOutput?resolve_.Get():multires?mergeTex_.Get():
                (sampleCount_>1?resolve_.Get():target_.Get());
            ComPtr<ID3D11Texture2D> backBuffer;
            HRESULT hr=swapchain_->GetBuffer(0,IID_PPV_ARGS(&backBuffer));
            if(FAILED(hr)){
                error=L"DirectX 11 : tampon DXGI inaccessible.";
                releasePresenter();return false;
            }
            // R028: resolve straight into a compatible native swapchain buffer.
            // Atmosphere, multires, GENESIS, and other paths retain their existing copy.
            static const bool directResolve=[](){
                const char* v=std::getenv("CSE_WARP_DX_OPT_DIRECT_RESOLVE");
                return !v||std::strcmp(v,"0")!=0;
            }();
            D3D11_TEXTURE2D_DESC dst{},src{};
            bool resolveToSwap=false;
            if(needsResolve&&directResolve){
                backBuffer->GetDesc(&dst);target_->GetDesc(&src);
                resolveToSwap=dst.Width==src.Width&&dst.Height==src.Height&&
                    dst.Format==DXGI_FORMAT_R8G8B8A8_UNORM&&
                    (src.Format==DXGI_FORMAT_R8G8B8A8_TYPELESS||src.Format==DXGI_FORMAT_R8G8B8A8_UNORM)&&
                    dst.SampleDesc.Count==1&&src.SampleDesc.Count>1&&
                    dst.MipLevels==1&&src.MipLevels==1&&dst.ArraySize==1&&src.ArraySize==1;
            }
            if(resolveToSwap)context_->ResolveSubresource(backBuffer.Get(),0,target_.Get(),0,DXGI_FORMAT_R8G8B8A8_UNORM);
            else{
                if(needsResolve)context_->ResolveSubresource(resolve_.Get(),0,target_.Get(),0,DXGI_FORMAT_R8G8B8A8_UNORM);
                context_->CopyResource(backBuffer.Get(),gpuSource);
            }
            backBuffer.Reset(); // flip-model swapchain must not retain the backbuffer
            zr.finish();nativeTiming.finish();frameProfile.finish(escProfile);
            if(slot.queryReady){
                context_->End(slot.afterDraw.Get());
                context_->End(slot.afterCopy.Get());
                context_->End(slot.disjoint.Get());
            }
            static const UINT syncInterval=[]() -> UINT {
                const char* value=std::getenv("CSE_WARP_DX_BENCH_PRESENT_INTERVAL");
                return value && std::strcmp(value,"1")==0 ? 1u : 0u;
            }();
            const auto presentStart=Clock::now();
            {
                cse::warp::profile::Scope timing(cse::warp::profile::Stage::DxPresent);
                hr=swapchain_->Present(syncInterval,0);
            }
            const auto presentEnd=Clock::now();
            if(syncInterval && hr==DXGI_STATUS_OCCLUDED){
                error=L"DXGI presentation window is occluded.";
                return false;
            }
            if(FAILED(hr)){
                error=L"DirectX 11 : échec de présentation DXGI.";
                releasePresenter();return false;
            }
            if(nativeStats){
                *nativeStats={};nativeStats->escProfile=escProfile;nativeStats->ssrActive=ssrApplied;nativeStats->genesisMode=genesis010Mode;
                nativeStats->probesActive=probesRequested&&probeBindings.eye[3]>0;
                nativeStats->probeCount=probesRequested?unsigned(probeBindings.eye[3]):0;
                nativeStats->probeBakeMs=probesRequested?localProbes_.bakeMs():0;
                nativeStats->probeBaked=probesRequested&&localProbes_.baked();
                nativeStats->hybridOpticsActive=hybridOptics;nativeStats->ssaoActive=aoRequested;
                nativeStats->bloomActive=bloomRequested;nativeStats->ssrTemporalActive=temporal;
                setEffectTiming(*nativeStats);
                nativeStats->zMemoryGpuTiming=nativeTiming.sample();
                (*nativeStats).zMemoryTextureBytes=zMemoryTextureBytes_;(*nativeStats).zMemoryTextureBaselineBytes=zMemoryTextureBaselineBytes_;
                (*nativeStats).zMemoryNormalLayers=zMemoryNormalLayers_;(*nativeStats).zMemoryRoughnessLayers=zMemoryRoughnessLayers_;(*nativeStats).zMemoryTexturesCompact=zMemoryTexturesCompact_;
                (*nativeStats).zMemoryGridBytes=uint64_t(zMemoryGrid_.words())*4u;(*nativeStats).zMemoryGridEnabled=cb.lt2IndexBounds[2]!=0u;
                (*nativeStats).zMemorySharedRayBytes=rayGeometry_.ready(device_.Get(),scene)?uint64_t(scene.order.size())*40u:0u;(*nativeStats).zMemorySharedRayUsed=sharedRayUsed;
                (*nativeStats).zMemoryAtlasActive=surfaceReady?lumaTraceCompute_.surfaceActiveCount():0u;
                nativeStats->gpu=true;
                nativeStats->rasterMsaaActual=sampleCount_;nativeStats->rasterMsaaRequested=quality.msaaSamples;nativeStats->rasterAnisotropyActual=float(samplerAnisotropy_);nativeStats->rasterPresentMode=syncInterval?6u:5u;
                nativeStats->threads=0;
                nativeStats->readbackBufferCount=0;
                nativeStats->lt2PreparedVisibilityUsed=lt2VisibilityUsed;
                nativeStats->lt2ExperimentalBatchUsed=expBatchUsed;
                nativeStats->lt2TransparentUploadReused=lt2TransparentReused;
                const auto rasterUploads=frameConstantsMemo_.counts(),computeUploads=lumaTraceCompute_.uploadCounts();
                nativeStats->lt25ConstantUploads=rasterUploads.uploads+computeUploads.uploads;
                nativeStats->lt25ConstantUploadSkips=rasterUploads.skips+computeUploads.skips;
                nativeStats->lt25ConstantBytesSkipped=rasterUploads.bytesSkipped+computeUploads.bytesSkipped;
                nativeStats->lt25RangeActive=bool(partialConstantsContext_);nativeStats->lt25RangeCalls=lt25RangeCalls_;
                nativeStats->lt25RangeBytes=lt25RangeBytes_;nativeStats->lt25RangeFullBytes=lt25RangeFullBytes_;
                nativeStats->lt25RadianceReused=lumaBvh&&lumaTraceCompute_.radianceReused();
                nativeStats->lt25ProbeReused=lumaBvh&&lumaTraceCompute_.probeReused();
                nativeStats->lt25SurfaceReused=lumaBvh&&lumaTraceCompute_.surfaceReused();
                nativeStats->lt2PresentMs=std::chrono::duration<double,std::milli>(presentEnd-presentStart).count();
                nativeStats->lt2CpuBeforePresentMs=std::chrono::duration<double,std::milli>(presentStart-started).count();
                nativeStats->lt2PreparedVisibilityChunks=lt2VisibilityUsed?uint64_t(chunks_.size())+boxChunks_.size():0;
                nativeStats->gpuDrawCalls=drawCalls;
                nativeStats->dxR001Enabled=dxR001;
                nativeStats->dxLightReferenceCount=dxLightReferenceCount;
                nativeStats->dxLightSubmittedCount=cb.lightCount;
                nativeStats->planarReflectionRendered=planarReflection;
                for(size_t i=0;i<2;++i)nativeStats->zReflectPasses[i]=reflectPasses[i];
                nativeStats->zReflectActive=uint32_t(zActive_.size());nativeStats->zReflectCandidates=uint32_t(zStats.candidates);
                nativeStats->zReflectNodeVisits=uint32_t(zStats.nodeVisits);nativeStats->zReflectDeferred=zDeferred;
                nativeStats->zReflectTotal=zTotal;nativeStats->zReflectSelectUs=zSelectUs;nativeStats->zReflectSubmitMs=reflectSubmitMs;nativeStats->zReflectGpuMs=reflectionGpuSum;nativeStats->zReflectGpuSamples=reflectionGpuSamples;nativeStats->zReflectEnabled=zEnabled;
                nativeStats->lumaProbeLightingEnabled=lumaBvh&&hybrid;
                nativeStats->lumaAdaptiveEnabled=adaptiveEnabled;
                nativeStats->lumaTrace2Enabled=lt2Ready||surfaceReady;nativeStats->lumaTrace2Pending=lt2Ready&&lumaTraceCompute_.extendedPending();
                nativeStats->lumaTrace2ScreenActive=lt2Ready&&lumaTraceCompute_.extendedScreenActive();nativeStats->lumaTrace2AppliedBudget=lt2Ready?lumaTraceCompute_.extendedAppliedBudget():0u;
                nativeStats->lumaTrace2Submitted=lt2Ready?lumaTraceCompute_.extendedSubmitted():0;nativeStats->lumaTrace2Capacity=lt2Ready?lumaTraceCompute_.extendedCapacity():0;
                nativeStats->lumaTrace2Levels=lt2Ready?lumaTraceCompute_.extendedLevelCounts():std::array<uint32_t,5>{};
                nativeStats->lumaTrace2Cached=lt2Ready?lumaTraceCompute_.extendedCached():0;
                nativeStats->lumaTrace2Active=lt2Ready?lumaTraceCompute_.extendedActive():0;
                nativeStats->lumaTrace2Desired=lt2Ready?lumaTraceCompute_.extendedDesired():0;
                nativeStats->lumaTrace2IncidentReceivers=lt2Ready?lumaTraceCompute_.extendedIncidentReceivers():0;
                nativeStats->lumaTrace15Enabled=surfaceReady;nativeStats->lumaTrace15Updated=surfaceReady&&lumaTraceCompute_.surfaceUpdated();
                nativeStats->lumaTrace15Charts=surfaceReady?lumaTraceCompute_.surfaceChartCount():0;nativeStats->lumaTrace15Mapped=surfaceReady?lumaTraceCompute_.surfaceMapped():0;
                nativeStats->lumaTrace15VisibilityCells=surfaceReady?lumaTraceCompute_.surfaceVisibilityCells():0;nativeStats->lumaTrace15LightJobs=surfaceReady?lumaTraceCompute_.surfaceLightJobs():0;
                nativeStats->lumaTrace15RayCap=surfaceReady?lumaTraceCompute_.surfaceRayCap():0;nativeStats->lumaTrace15BudgetChecks=surfaceReady?lumaTraceCompute_.surfaceBudgetChecks():0;
                nativeStats->lumaTrace15BlockerChecks=surfaceReady?lumaTraceCompute_.surfaceBlockerChecks():0;
                nativeStats->lumaAdaptiveZeroTriangles=adaptiveEnabled?lumaTraceCompute_.zeroTriangles():0;
                nativeStats->lumaAdaptiveTriangleCount=lumaBvh?lumaTraceCompute_.triangleCount():0;
                nativeStats->geometryPreparationEnabled=staticGeometryPreparationEnabled_;
                nativeStats->zMemorySplitVertices=splitGeometry_?vertexCount_:0u;nativeStats->zMemoryDepthOnlyIndices=depthOnlyIndices;
                nativeStats->lt25DepthRuns=lt25DepthRuns;nativeStats->lt25DepthPlanUsed=lt25DepthPlanUsed;nativeStats->lt25DepthReordered=lt25DepthReordered;
                nativeStats->geometrySourceVertices=sourceVertexCount_;nativeStats->geometryUniqueVertices=uniqueVertexCount_;
                nativeStats->geometryIndexCount=indexCount_;nativeStats->geometryVertexBytes=geometryVertexBytes_;
                nativeStats->geometryIndexBytes=geometryIndexBytes_;nativeStats->geometryPrepareMs=geometryPrepareMs_;
                nativeStats->geometryUploadMs=geometryUploadMs_;
                nativeStats->gpuBoxInstances=submittedBoxInstances;
                nativeStats->gpuEllipseInstances=submittedEllipseInstances;
                nativeStats->gpuFoliageInstances=submittedFoliageInstances;
                nativeStats->tests=submittedVertices/3+uint64_t(submittedBoxInstances)*12+
                    submittedEllipseTriangles+submittedFoliageTriangles+(genesis010Bench?0:transparent_.size());
                nativeStats->ms=std::chrono::duration<double,std::milli>(
                    Clock::now()-started).count();
                nativeStats->cpuSubmitMs=nativeStats->ms;
            }
            return true;
        }
        // GPU timestamps surround the actual draw commands and the queued
        // GPU copy. They do not include any CPU-side GetData/Map blocking.
        if(slot.queryReady)context_->End(slot.afterDraw.Get());
        if(multires){
            context_->OMSetRenderTargets(0,nullptr,nullptr);
            context_->CopyResource(slot.staging.Get(),mergeTex_.Get());
        }else{
        // V17 WARP lossless fast-path: no MSAA resolve is needed when
        // sampleCount_ == 1. Copy the render target directly into staging,
        // eliminating an entire full-frame GPU copy. Both textures are
        // DXGI R8G8B8A8 compatible; no shading/LOD/pixel changes.
        // Keep the old two-copy path selectable for strict SHA-256 A/B.
        const char* legacyReadback=std::getenv("M3D_V17_LEGACY_DOUBLE_COPY");
        if(sampleCount_>1){
            if(!genesis010Mode&&!atmosphereOn&&!postOutput)context_->ResolveSubresource(resolve_.Get(),0,target_.Get(),0,DXGI_FORMAT_R8G8B8A8_UNORM);
            context_->CopyResource(slot.staging.Get(),resolve_.Get());
        }else if(postOutput){
            context_->CopyResource(slot.staging.Get(),resolve_.Get());
        }else if(legacyReadback&&std::strcmp(legacyReadback,"1")==0){
            context_->CopyResource(resolve_.Get(),target_.Get());
            context_->CopyResource(slot.staging.Get(),resolve_.Get());
        }else{
            context_->CopyResource(slot.staging.Get(),target_.Get());
        }
        }
        if(slot.queryReady){
            context_->End(slot.afterCopy.Get());
            context_->End(slot.disjoint.Get());
        }
        zr.finish();frameProfile.finish(escProfile);
        slot.submitted={};slot.submitted.escProfile=escProfile;slot.submitted.ssrActive=ssrApplied;slot.submitted.genesisMode=genesis010Mode;
        slot.submitted.probesActive=probesRequested&&probeBindings.eye[3]>0;
        slot.submitted.probeCount=probesRequested?unsigned(probeBindings.eye[3]):0;
        slot.submitted.probeBakeMs=probesRequested?localProbes_.bakeMs():0;
        slot.submitted.probeBaked=probesRequested&&localProbes_.baked();
        slot.submitted.hybridOpticsActive=hybridOptics;slot.submitted.ssaoActive=aoRequested;
        slot.submitted.bloomActive=bloomRequested;slot.submitted.ssrTemporalActive=temporal;
        setEffectTiming(slot.submitted);
        slot.submitted.zMemoryTextureBytes=zMemoryTextureBytes_;slot.submitted.zMemoryTextureBaselineBytes=zMemoryTextureBaselineBytes_;
                slot.submitted.zMemoryNormalLayers=zMemoryNormalLayers_;slot.submitted.zMemoryRoughnessLayers=zMemoryRoughnessLayers_;slot.submitted.zMemoryTexturesCompact=zMemoryTexturesCompact_;
                slot.submitted.zMemoryGridBytes=uint64_t(zMemoryGrid_.words())*4u;slot.submitted.zMemoryGridEnabled=cb.lt2IndexBounds[2]!=0u;
                slot.submitted.zMemorySharedRayBytes=rayGeometry_.ready(device_.Get(),scene)?uint64_t(scene.order.size())*40u:0u;slot.submitted.zMemorySharedRayUsed=sharedRayUsed;
                slot.submitted.zMemoryAtlasActive=surfaceReady?lumaTraceCompute_.surfaceActiveCount():0u;
        slot.submitted.gpu=true;slot.submitted.threads=0;
        slot.submitted.rasterMsaaActual=sampleCount_;slot.submitted.rasterMsaaRequested=quality.msaaSamples;slot.submitted.rasterAnisotropyActual=float(samplerAnisotropy_);slot.submitted.rasterPresentMode=4;
        slot.submitted.readbackBufferCount=depth;
        slot.submitted.gpuDrawCalls=drawCalls;
        slot.submitted.dxR001Enabled=dxR001;
        slot.submitted.dxLightReferenceCount=dxLightReferenceCount;
        slot.submitted.dxLightSubmittedCount=cb.lightCount;
        slot.submitted.planarReflectionRendered=planarReflection;
        for(size_t i=0;i<2;++i)slot.submitted.zReflectPasses[i]=reflectPasses[i];
        slot.submitted.zReflectActive=uint32_t(zActive_.size());slot.submitted.zReflectCandidates=uint32_t(zStats.candidates);
        slot.submitted.zReflectNodeVisits=uint32_t(zStats.nodeVisits);slot.submitted.zReflectDeferred=zDeferred;
                slot.submitted.zReflectTotal=zTotal;slot.submitted.zReflectSelectUs=zSelectUs;slot.submitted.zReflectSubmitMs=reflectSubmitMs;slot.submitted.zReflectEnabled=zEnabled;
        slot.submitted.lumaProbeLightingEnabled=lumaBvh&&hybrid;
        slot.submitted.lumaAdaptiveEnabled=adaptiveEnabled;
        slot.submitted.lumaTrace2Enabled=lt2Ready||surfaceReady;slot.submitted.lumaTrace2Pending=lt2Ready&&lumaTraceCompute_.extendedPending();
                slot.submitted.lumaTrace2ScreenActive=lt2Ready&&lumaTraceCompute_.extendedScreenActive();slot.submitted.lumaTrace2AppliedBudget=lt2Ready?lumaTraceCompute_.extendedAppliedBudget():0u;
        slot.submitted.lumaTrace2Submitted=lt2Ready?lumaTraceCompute_.extendedSubmitted():0;slot.submitted.lumaTrace2Capacity=lt2Ready?lumaTraceCompute_.extendedCapacity():0;
        slot.submitted.lumaTrace2Levels=lt2Ready?lumaTraceCompute_.extendedLevelCounts():std::array<uint32_t,5>{};
        slot.submitted.lumaTrace2Cached=lt2Ready?lumaTraceCompute_.extendedCached():0;
        slot.submitted.lumaTrace2Active=lt2Ready?lumaTraceCompute_.extendedActive():0;
        slot.submitted.lumaTrace2Desired=lt2Ready?lumaTraceCompute_.extendedDesired():0;
        slot.submitted.lumaTrace2IncidentReceivers=lt2Ready?lumaTraceCompute_.extendedIncidentReceivers():0;
        slot.submitted.lumaTrace15Enabled=surfaceReady;slot.submitted.lumaTrace15Updated=surfaceReady&&lumaTraceCompute_.surfaceUpdated();
        slot.submitted.lumaTrace15Charts=surfaceReady?lumaTraceCompute_.surfaceChartCount():0;slot.submitted.lumaTrace15Mapped=surfaceReady?lumaTraceCompute_.surfaceMapped():0;
        slot.submitted.lumaTrace15VisibilityCells=surfaceReady?lumaTraceCompute_.surfaceVisibilityCells():0;slot.submitted.lumaTrace15LightJobs=surfaceReady?lumaTraceCompute_.surfaceLightJobs():0;
        slot.submitted.lumaTrace15RayCap=surfaceReady?lumaTraceCompute_.surfaceRayCap():0;slot.submitted.lumaTrace15BudgetChecks=surfaceReady?lumaTraceCompute_.surfaceBudgetChecks():0;
        slot.submitted.lumaTrace15BlockerChecks=surfaceReady?lumaTraceCompute_.surfaceBlockerChecks():0;
        slot.submitted.lumaAdaptiveZeroTriangles=adaptiveEnabled?lumaTraceCompute_.zeroTriangles():0;
        slot.submitted.lumaAdaptiveTriangleCount=lumaBvh?lumaTraceCompute_.triangleCount():0;
        slot.submitted.geometryPreparationEnabled=staticGeometryPreparationEnabled_;
        slot.submitted.zMemorySplitVertices=splitGeometry_?vertexCount_:0u;slot.submitted.zMemoryDepthOnlyIndices=depthOnlyIndices;
        slot.submitted.lt25DepthRuns=lt25DepthRuns;slot.submitted.lt25DepthPlanUsed=lt25DepthPlanUsed;slot.submitted.lt25DepthReordered=lt25DepthReordered;
        slot.submitted.geometrySourceVertices=sourceVertexCount_;slot.submitted.geometryUniqueVertices=uniqueVertexCount_;
        slot.submitted.geometryIndexCount=indexCount_;slot.submitted.geometryVertexBytes=geometryVertexBytes_;
        slot.submitted.geometryIndexBytes=geometryIndexBytes_;slot.submitted.geometryPrepareMs=geometryPrepareMs_;
        slot.submitted.geometryUploadMs=geometryUploadMs_;
        slot.submitted.gpuBoxInstances=submittedBoxInstances;
        slot.submitted.gpuEllipseInstances=submittedEllipseInstances;
        slot.submitted.gpuFoliageInstances=submittedFoliageInstances;
        slot.submitted.tests=submittedVertices/3+uint64_t(submittedBoxInstances)*12
            +submittedEllipseTriangles+submittedFoliageTriangles+(genesis010Bench?0:transparent_.size());
        slot.copyQueued=Clock::now();
        slot.submitted.cpuSubmitMs=std::chrono::duration<double,std::milli>(
            slot.copyQueued-started).count();
        pending_.push_back(slotIndex);
        lastSubmissionQualityBits_=qualityBits;
        lastSubmissionHybrid_=hybrid;
        lastSubmissionTone_=tone;
        lastSubmissionBalanced_=balanced;
        lastSubmissionExposure_=exposure;
        lastSubmissionMultires_=multires;
        nextReadbackSlot_=(slotIndex+1u)%readbackDepth_;
        return true;
    }
    bool receive(std::vector<uint32_t>& pixels,Stats& stats,std::wstring& error){
        cse::warp::profile::Scope profileScope(cse::warp::profile::Stage::DxReadback);
        if(pending_.empty()){error=L"Aucune image GPU en attente.";return false;}
        ReadbackSlot& slot=readbackSlots_[pending_.front()];
        D3D11_MAPPED_SUBRESOURCE mapped{};
        const auto mapStarted=Clock::now();
        const HRESULT hr=[&] {
            cse::warp::profile::Scope timing(cse::warp::profile::Stage::DxMap);
            return context_->Map(slot.staging.Get(),0,D3D11_MAP_READ,0,&mapped);
        }();
        if(FAILED(hr)){error=L"Lecture différée DirectX 11 impossible.";return false;}
        const auto mapDone=Clock::now();
        cse::warp::profile::Scope convertScope(cse::warp::profile::Stage::DxConvert);
        pixels.resize(size_t(slot.width)*size_t(slot.height));
        const char* disableFastSwizzle=std::getenv("M3D_V17_DISABLE_FAST_SWIZZLE");
        const bool fastSwizzle=!(disableFastSwizzle&&std::strcmp(disableFastSwizzle,"1")==0);
        const char* skyCompositor=std::getenv("M3D_V17_SPLIT_SKY");
        const bool preserveAlpha=skyCompositor&&std::strcmp(skyCompositor,"1")==0;
        auto packPixel=[preserveAlpha](uint32_t rgba)->uint32_t {
            uint32_t r=rgba&255u,g=(rgba>>8)&255u,b=(rgba>>16)&255u;
            if(!preserveAlpha)return 0xff000000u|(r<<16)|(g<<8)|b;
            const uint32_t a=(rgba>>24)&255u;
            if(a==0)return 0;
            if(a<255){
                // GPU transparency was blended over transparent black.
                // Convert the premultiplied color to straight ARGB32 for Qt.
                r=std::min(255u,(r*255u+a/2u)/a);
                g=std::min(255u,(g*255u+a/2u)/a);
                b=std::min(255u,(b*255u+a/2u)/a);
            }
            return (a<<24)|(r<<16)|(g<<8)|b;
        };
        for(int y=0;y<slot.height;++y){
            const uint8_t* row=static_cast<const uint8_t*>(mapped.pData)
                +size_t(y)*mapped.RowPitch;
            uint32_t* dest=pixels.data()+size_t(y)*slot.width;
            if(fastSwizzle && !preserveAlpha){
                dx11readback::opaqueRow(row,dest,size_t(slot.width));
            }else{
                // Reference and alpha-preserving paths for pixel-exact A/B.
                for(int x=0;x<slot.width;++x){
                    const uint8_t* p=row+size_t(x)*4;
                    const uint32_t rgba=uint32_t(p[0])|(uint32_t(p[1])<<8)
                        |(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24);
                    dest[x]=packPixel(rgba);
                }
            }
        }
        context_->Unmap(slot.staging.Get(),0);
        const auto finished=Clock::now();
        stats=slot.submitted;stats.genesis011WorkTriangles=slot.genesisWorkTriangles;
        if(slot.genesisStatusValid){D3D11_MAPPED_SUBRESOURCE g{};
            if(SUCCEEDED(context_->Map(slot.genesisStatus.Get(),0,D3D11_MAP_READ,0,&g))){genesis010::Report r{};std::memcpy(&r,g.pData,sizeof(r));context_->Unmap(slot.genesisStatus.Get(),0);stats.genesis011Projected=r.projected;stats.genesis011RecordOverflow=r.recordOverflow;stats.genesis011TileOverflow=r.tileOverflow;stats.genesis011StatusValid=true;}
        }
        stats.ms=std::chrono::duration<double,std::milli>(finished-slot.cpuStarted).count();
        stats.postMs=std::chrono::duration<double,std::milli>(finished-slot.copyQueued).count();
        stats.cpuMapWaitMs=std::chrono::duration<double,std::milli>(mapDone-mapStarted).count();
        stats.cpuPixelConvertMs=std::chrono::duration<double,std::milli>(finished-mapDone).count();
        if(slot.queryReady){
            D3D11_QUERY_DATA_TIMESTAMP_DISJOINT info{};
            UINT64 begin=0,draw=0,copy=0;
            const bool valid=context_->GetData(slot.disjoint.Get(),&info,sizeof(info),0)==S_OK
                &&context_->GetData(slot.start.Get(),&begin,sizeof(begin),0)==S_OK
                &&context_->GetData(slot.afterDraw.Get(),&draw,sizeof(draw),0)==S_OK
                &&context_->GetData(slot.afterCopy.Get(),&copy,sizeof(copy),0)==S_OK;
            if(valid&&!info.Disjoint&&info.Frequency>0&&begin<=draw&&draw<=copy){
                const double ticksToMs=1000.0/double(info.Frequency);
                stats.gpuDrawMs=double(draw-begin)*ticksToMs;
                stats.gpuTransferMs=double(copy-draw)*ticksToMs;
                stats.gpuTotalMs=double(copy-begin)*ticksToMs;
                stats.gpuTimingValid=true;
                if(slot.genesisTiming){UINT64 g0=0,g1=0,g2=0;
                    if(context_->GetData(slot.genesisStart.Get(),&g0,sizeof(g0),0)==S_OK&&context_->GetData(slot.genesisVisible.Get(),&g1,sizeof(g1),0)==S_OK&&context_->GetData(slot.genesisShaded.Get(),&g2,sizeof(g2),0)==S_OK&&begin<=g0&&g0<=g1&&g1<=g2&&g2<=draw){
                        stats.genesis010StageTimingValid=true;stats.genesis010LtPrepareMs=double(g0-begin)*ticksToMs;stats.genesis010VisibilityMs=double(g1-g0)*ticksToMs;stats.genesis010LightingMs=double(g2-g1)*ticksToMs;
                        if(slot.genesisDetailTiming){
                            UINT64 t[5]{};bool ok=true;
                            for(size_t i=0;i<5;++i)if(context_->GetData(slot.genesisDetail[i].Get(),&t[i],sizeof(t[i]),0)!=S_OK||t[i]<(i?t[i-1]:g0)||t[i]>g1){ok=false;break;}
                            if(ok)std::fprintf(stderr,"GENESIS015_PHASE_MS,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f\n",double(t[0]-g0)*ticksToMs,double(t[1]-t[0])*ticksToMs,double(t[2]-t[1])*ticksToMs,double(t[3]-t[2])*ticksToMs,double(t[4]-t[3])*ticksToMs,double(g1-t[4])*ticksToMs);
                        }
                    }
                }
            }
        }
        pending_.pop_front();
        return true;
    }
private:
    bool ensureProbeVolume(const Scene& scene,std::wstring& error){
        const uint64_t version=giFileRevision.load(std::memory_order_acquire);
        if(probeSrv_&&loadedGiFileRevision_==version)return true;
        probeSrv_.Reset();probeTexture_.Reset();
        probeNextSrv_.Reset();probeNextTexture_.Reset();
        bakedGi_=gibake::Table{};hasBakedGi_=false;
        lowFrame_=-1;highFrame_=-1;loadedGiFileRevision_=version;
        std::filesystem::path cachePath;
        {std::lock_guard<std::mutex> lock(giPathMutex);cachePath=giFilePath;}
        if(!cachePath.empty()){
            gibake::Table candidate;std::string reason;
            if(gibake::readFile(cachePath,candidate,reason)&&
               candidate.sceneHash==gibake::signature(scene)){
                bakedGi_=std::move(candidate);
                hasBakedGi_=true;
                probeOrigin_=bakedGi_.origin;
                probeInvSpan_={1.f/std::max(.001f,bakedGi_.span.x),
                               1.f/std::max(.001f,bakedGi_.span.y),
                               1.f/std::max(.001f,bakedGi_.span.z)};
                giTableLoaded.store(true,std::memory_order_release);
                return true;
            }
        }
        giTableLoaded.store(false,std::memory_order_release);
        // Compatibility fallback if a scene has not yet been baked. This
        // retains the V17.310 reference path exactly and is NOT real GI.
        // The coarse fallback exposed probe-cell patches on large flat walls.
        // Match the denser offline GI defaults while keeping render cost fixed.
        constexpr UINT nx=24,ny=10,nz=24;
        V lo{INF,INF,INF},hi{-INF,-INF,-INF};
        for(const Obj& o:scene.obj){
            const V a=o.mn,b=o.mx;
            if(!std::isfinite(a.x)||!std::isfinite(a.y)||!std::isfinite(a.z)||
               !std::isfinite(b.x)||!std::isfinite(b.y)||!std::isfinite(b.z)||
               a.x>b.x||a.y>b.y||a.z>b.z)continue;
            lo={std::min(lo.x,a.x),std::min(lo.y,a.y),std::min(lo.z,a.z)};
            hi={std::max(hi.x,b.x),std::max(hi.y,b.y),std::max(hi.z,b.z)};
        }
        if(!std::isfinite(lo.x))lo={-5.f,-2.f,-5.f},hi={5.f,6.f,5.f};
        const V dimensions=hi-lo;
        const V padding={std::max(1.f,dimensions.x*.01f),
                         std::max(1.f,dimensions.y*.03f),
                         std::max(1.f,dimensions.z*.01f)};
        probeOrigin_=lo-padding;
        const V span=hi-lo+padding*2.f;
        probeInvSpan_={1.f/std::max(span.x,.001f),
                       1.f/std::max(span.y,.001f),
                       1.f/std::max(span.z,.001f)};
        const float maxRay=clampf(std::max(span.x,std::max(span.y,span.z))/12.f,6.f,25.f);
        const std::array<V,8> directions={{
            norm({0.f,1.f,0.f}),norm({.6f,.8f,0.f}),
            norm({-.6f,.8f,0.f}),norm({0.f,.8f,.6f}),
            norm({1.f,.2f,0.f}),norm({-1.f,.2f,0.f}),
            norm({0.f,.2f,-1.f}),norm({0.f,-1.f,0.f})
        }};
        auto pigment=[&](int mi)->V{
            if(mi<0||size_t(mi)>=scene.mat.size())return {.52f,.49f,.43f};
            const Material& m=scene.mat[size_t(mi)];
            if(!m.colorMip.empty()&&!m.colorMip.back().p.empty()){
                const uint32_t c=m.colorMip.back().p.front();
                return {float((c>>16)&255)/255.f,float((c>>8)&255)/255.f,float(c&255)/255.f};
            }
            if(!m.mip.empty()&&!m.mip.back().p.empty()){
                const uint16_t c=m.mip.back().p.front();
                return {float(c>>11)/31.f,float((c>>5)&63)/63.f,float(c&31)/31.f};
            }
            return {.52f,.49f,.43f};
        };
        std::vector<float> voxels(size_t(nx)*ny*nz*4u,0.f);
        for(UINT z=0;z<nz;++z)for(UINT y=0;y<ny;++y)for(UINT x=0;x<nx;++x){
            const V origin=probeOrigin_+V{span.x*(float(x)+.5f)/float(nx),
                                           span.y*(float(y)+.5f)/float(ny),
                                           span.z*(float(z)+.5f)/float(nz)};
            V colors{};float reflectWeight=0.f,open=0.f;
            for(size_t d=0;d<directions.size();++d){
                Hit hit;
                closest(scene,Ray{origin,directions[d]},hit,nullptr,false,-1,true);
                if(hit.id<0||hit.t>maxRay){if(d<4)open+=1.f;continue;}
                const float w=(1.f-hit.t/maxRay)*(d==7?1.15f:1.f);
                colors=colors+pigment(hit.mat)*w;
                reflectWeight+=w;
            }
            const V rgb=reflectWeight>.0001f?colors/reflectWeight:V{.38f,.39f,.42f};
            const float impact=clampf(reflectWeight/4.f,0.f,1.f);
            const size_t p=((size_t(z)*ny+y)*nx+x)*4u;
            voxels[p+0]=rgb.x*impact;voxels[p+1]=rgb.y*impact;
            voxels[p+2]=rgb.z*impact;voxels[p+3]=open*.25f;
        }
        D3D11_TEXTURE3D_DESC td{};
        td.Width=nx;td.Height=ny;td.Depth=nz;td.MipLevels=1;
        td.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;
        td.Usage=D3D11_USAGE_IMMUTABLE;td.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA data{};
        data.pSysMem=voxels.data();data.SysMemPitch=nx*4u*sizeof(float);
        data.SysMemSlicePitch=nx*ny*4u*sizeof(float);
        if(FAILED(device_->CreateTexture3D(&td,&data,&probeTexture_))||
           FAILED(device_->CreateShaderResourceView(probeTexture_.Get(),nullptr,&probeSrv_))){
            error=L"Échec de création des sondes d'éclairage indirect sur GPU.";
            probeTexture_.Reset();probeSrv_.Reset();return false;
        }
        return true;
    }
    bool ensureGiHours(std::wstring& error){
        if(!hasBakedGi_)return true;
        unsigned lo=0,hi=0;float weight=0.f;
        gibake::hourIndices(bakedGi_,solarHour,lo,hi,weight);
        giHourMix_=weight;
        if(lowFrame_==int(lo)&&highFrame_==int(hi)&&probeSrv_&&probeNextSrv_)
            return true;
        const UINT nx=bakedGi_.nx,ny=bakedGi_.ny,nz=bakedGi_.nz;
        D3D11_TEXTURE3D_DESC td{};
        td.Width=nx;td.Height=ny;td.Depth=nz;td.MipLevels=1;
        td.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;
        td.Usage=D3D11_USAGE_IMMUTABLE;td.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        const size_t frameLength=bakedGi_.voxelCount()*4u;
        auto build=[&](unsigned index,ComPtr<ID3D11Texture3D>& texture,
                       ComPtr<ID3D11ShaderResourceView>& srv)->bool{
            texture.Reset();srv.Reset();
            D3D11_SUBRESOURCE_DATA data{};
            data.pSysMem=bakedGi_.rgba.data()+frameLength*index;
            data.SysMemPitch=nx*4u*sizeof(float);
            data.SysMemSlicePitch=nx*ny*4u*sizeof(float);
            return SUCCEEDED(device_->CreateTexture3D(&td,&data,&texture))&&
                SUCCEEDED(device_->CreateShaderResourceView(texture.Get(),nullptr,&srv));
        };
        if(!build(lo,probeTexture_,probeSrv_)||
           !build(hi,probeNextTexture_,probeNextSrv_)){
            error=L"Échec des textures de table GI précalculée";
            return false;
        }
        lowFrame_=int(lo);highFrame_=int(hi);
        return true;
    }
    bool ensureShadow(const ShadowMap& shadows,std::wstring& error) {
        using namespace m3d::shadow_upload;
        cse::warp::profile::Scope profileScope(cse::warp::profile::Stage::DxShadow);
        const int width=shadowWidth(shadows);
        if(shadows.size<=0||width<=0||width>4096||shadows.size>4096||shadows.d.size()!=size_t(width)*shadows.size){error=L"Carte d’ombres invalide pour DirectX 11.";return false;}
        if(shadowR16Support_<0){UINT support=0;shadowR16Support_=SUCCEEDED(device_->CheckFormatSupport(DXGI_FORMAT_R16_UNORM,&support))&&(support&D3D11_FORMAT_SUPPORT_TEXTURE2D)&&(support&D3D11_FORMAT_SUPPORT_SHADER_LOAD)?1:0;}
        const bool compact=shadowR16Support_==1&&zshadow005::prefer16(shadows);
        const int packedHeight=zshadow005::packedHeight(shadows);
        if(!shadowTexture_||!shadowSrv_||shadowSize_!=shadows.size||shadowWidth_!=width||shadowPackedHeight_!=packedHeight||shadowCompact_!=compact){
            shadowTexture_.Reset();shadowSrv_.Reset();
            shadowUploadCache_.clear();shadowEdgeUploadCache_.clear();shadowImmutableSerial_=0;
            D3D11_TEXTURE2D_DESC td{};td.Width=UINT(width);td.Height=UINT(packedHeight);td.MipLevels=1;td.ArraySize=1;td.Format=compact?DXGI_FORMAT_R16_UNORM:DXGI_FORMAT_R32_FLOAT;td.SampleDesc.Count=1;td.Usage=D3D11_USAGE_DEFAULT;td.BindFlags=D3D11_BIND_SHADER_RESOURCE;
            if(FAILED(device_->CreateTexture2D(&td,nullptr,&shadowTexture_))||FAILED(device_->CreateShaderResourceView(shadowTexture_.Get(),nullptr,&shadowSrv_))){error=L"Création de la carte d’ombres DirectX 11 impossible.";return false;}
            shadowSize_=shadows.size;shadowWidth_=width;shadowPackedHeight_=packedHeight;shadowCompact_=compact;
        }
        const bool edgeReady=shadowEdgeReady(shadows);
        const char* bypass=std::getenv("M3D_V17_DISABLE_SHADOW_UPLOAD_CACHE");
        const bool cacheEnabled=!(bypass&&std::strcmp(bypass,"1")==0);
        if(cacheEnabled&&shadows.immutableSerial!=0&&shadowImmutableSerial_==shadows.immutableSerial&&
           (!edgeReady||shadowEdgeSrv_))return true;
        static const std::vector<float> noGlobal;
        const auto& global=zshadow005::globalReady(shadows)?shadows.globalDepth:noGlobal;
        static const std::vector<std::array<float,4>> noEdges;
        const bool cacheDepth=cacheEnabled && (shadows.d.size()+global.size())<=cacheLimitBytes/sizeof(float);
        const bool cacheEdge=cacheEnabled && edgeReady && shadows.edgeAtlas.size()<=cacheLimitBytes/sizeof(std::array<float,4>);
        // A changed quantization range changes every compact texel even when
        // the source depths are identical.
        const Plan depthPlan=cacheDepth&&(!compact||shadowDepthScale_==shadows.depthRange)?
            plan(width,packedHeight,shadows.d,global,shadowUploadCache_):Plan{};
        ID3D11ShaderResourceView* empty=nullptr;
        if(!edgeReady){
            if(shadowEdgeSrv_){context_->PSSetShaderResources(40,1,&empty);shadowEdgeSrv_.Reset();shadowEdgeTexture_.Reset();}
            shadowEdgeUploadCache_.clear();
        } else {
            D3D11_TEXTURE2D_DESC current{};
            if(shadowEdgeTexture_)shadowEdgeTexture_->GetDesc(&current);
            if(!shadowEdgeSrv_ || current.Width!=shadowEdgeAtlasWidth || current.Height!=shadows.edgeAtlasHeight){
                context_->PSSetShaderResources(40,1,&empty);
                shadowEdgeSrv_.Reset();shadowEdgeTexture_.Reset();shadowEdgeUploadCache_.clear();
                D3D11_TEXTURE2D_DESC td{};td.Width=shadowEdgeAtlasWidth;td.Height=shadows.edgeAtlasHeight;
                td.MipLevels=1;td.ArraySize=1;td.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;td.SampleDesc.Count=1;
                td.Usage=D3D11_USAGE_DEFAULT;td.BindFlags=D3D11_BIND_SHADER_RESOURCE;
                if(FAILED(device_->CreateTexture2D(&td,nullptr,&shadowEdgeTexture_)) ||
                   FAILED(device_->CreateShaderResourceView(shadowEdgeTexture_.Get(),nullptr,&shadowEdgeSrv_))){
                    shadowEdgeSrv_.Reset();shadowEdgeTexture_.Reset();
                }
            }
            if(shadowEdgeSrv_){
                const Plan edgePlan=cacheEdge?plan(int(shadowEdgeAtlasWidth),int(shadows.edgeAtlasHeight),
                    shadows.edgeAtlas,noEdges,shadowEdgeUploadCache_):Plan{};
                if(edgePlan.mode!=Mode::Unchanged){
                    context_->PSSetShaderResources(40,1,&empty);
                    cse::warp::profile::Scope timing(cse::warp::profile::Stage::DxShadowUpload);
                    const auto uploadEdge=[&](Rows rows){
                        D3D11_BOX box{0,UINT(rows.first),0,shadowEdgeAtlasWidth,UINT(rows.last),1};
                        context_->UpdateSubresource(shadowEdgeTexture_.Get(),0,&box,
                            shadows.edgeAtlas.data()+size_t(rows.first)*shadowEdgeAtlasWidth,
                            shadowEdgeAtlasWidth*sizeof(std::array<float,4>),0);
                    };
                    if(edgePlan.mode==Mode::Partial)for(size_t i=0;i<edgePlan.count;++i)uploadEdge(edgePlan.rows[i]);
                    else uploadEdge({0,int(shadows.edgeAtlasHeight)});
                }
                if(cacheEdge){try{rememberRows(int(shadowEdgeAtlasWidth),shadows.edgeAtlas,noEdges,shadowEdgeUploadCache_,edgePlan);}
                    catch(const std::bad_alloc&){shadowEdgeUploadCache_.clear();}}
                else std::vector<std::array<float,4>>().swap(shadowEdgeUploadCache_);
            }
        }
        if(depthPlan.mode!=Mode::Unchanged){
            context_->PSSetShaderResources(1,1,&empty);
            const auto uploadDepth=[&](Rows rows,const void* data){
                D3D11_BOX box{0,UINT(rows.first),0,UINT(width),UINT(rows.last),1};
                cse::warp::profile::Scope timing(cse::warp::profile::Stage::DxShadowUpload);
                context_->UpdateSubresource(shadowTexture_.Get(),0,&box,data,
                    UINT(width*(compact?sizeof(uint16_t):sizeof(float))),0);
            };
            if(depthPlan.mode==Mode::Full){
                zshadow005::Upload packed;
                {cse::warp::profile::Scope timing(cse::warp::profile::Stage::DxShadowPack);
                    packed=zshadow005::packDepth(shadows,compact);}
                uploadDepth({0,packedHeight},packed.data(shadows));
            } else {
                for(size_t i=0;i<depthPlan.count;++i){
                    const auto rows=depthPlan.rows[i];
                    const size_t count=size_t(rows.last-rows.first)*width;
                    if(compact){
                        std::vector<uint16_t> data(count);
                        {cse::warp::profile::Scope timing(cse::warp::profile::Stage::DxShadowPack);
                            writeRows(data.data(),width,rows,shadows.d,global,uint16_t(UINT16_MAX),
                                [&](float z){return zshadow005::quantize(z,shadows.depthRange);});}
                        uploadDepth(rows,data.data());
                    } else {
                        std::vector<float> data(count);
                        {cse::warp::profile::Scope timing(cse::warp::profile::Stage::DxShadowPack);
                            copyRows(data.data(),width,rows,shadows.d,global,INF);}
                        uploadDepth(rows,data.data());
                    }
                }
            }
        }
        if(cacheDepth){try{rememberRows(width,shadows.d,global,shadowUploadCache_,depthPlan);}
            catch(const std::bad_alloc&){shadowUploadCache_.clear();}}
        else std::vector<float>().swap(shadowUploadCache_);
        shadowDepthScale_=compact?shadows.depthRange:1.f;
        ++shadowRevision_;
        shadowImmutableSerial_=cacheEnabled?shadows.immutableSerial:0;
        return true;
    }
    bool ensureDevice(std::wstring& error) {
        cse::warp::profile::Scope profileScope(cse::warp::profile::Stage::DxDevice);
        if(deviceReady_)return true;
        // A D3D device pointer alone does not mean shaders, layouts and states
        // were created successfully. Never draw using a half-built renderer.
        if(deviceInitializationFailed_){error=L"DirectX 11 : initialisation incomplète.";return false;}
        deviceInitializationFailed_=true;
        if(!initializeDevice(error))return false;
        deviceReady_=true;deviceInitializationFailed_=false;
        return true;
    }
    ID3D11PixelShader* materialCaptureShader(bool hybrid,bool direct)const {
        return direct?(hybrid?ssrDirectHybridPs_.Get():ssrDirectPs_.Get()):
                      (hybrid?ssrHybridPs_.Get():ssrMaterialPs_.Get());
    }
    bool ensureSsrMaterialShader(std::wstring& error,bool hybrid,bool direct){
        auto& shader=direct?(hybrid?ssrDirectHybridPs_:ssrDirectPs_):(hybrid?ssrHybridPs_:ssrMaterialPs_);
        if(shader)return true;
        const auto& source=direct?rasterSsrObjectSource_:rasterSsrSource_;
        if(source.empty()){error=L"Source du shader de matériaux indisponible.";return false;}
        const D3D_SHADER_MACRO optimized[]={
            {"M3D_V17_OPTIMIZE_PIXELS","1"},
            {rasterSsrLightCull_?"M3D_V17_LIGHT_AABB_CULL":nullptr,rasterSsrLightCull_?"1":nullptr},
            {nullptr,nullptr}};
        const D3D_SHADER_MACRO lightOnly[]={{"M3D_V17_LIGHT_AABB_CULL","1"},{nullptr,nullptr}};
        const D3D_SHADER_MACRO* macros=rasterSsrOptimize_?optimized:(rasterSsrLightCull_?lightOnly:nullptr);
        ComPtr<ID3DBlob> code,diagnostics;
        HRESULT hr=dx11::compileCached(source.c_str(),source.size(),"CSE_WARP_SURFACE_MATERIAL_004",macros,nullptr,
            hybrid?"PSSsrHybridMaterial":"PSSsrMaterial",direct?"ps_5_0":"ps_4_0",
            D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&diagnostics);
        if(FAILED(hr)||FAILED(device_->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&shader))){
            error=L"Shader de capture des matériaux indisponible.";return false;
        }
        return true;
    }
    bool initializeDevice(std::wstring& error) {
        D3D_FEATURE_LEVEL feature{};
        // Hardware rendering remains the default. CI can explicitly use the
        // Microsoft WARP software renderer to test this raster backend.
        const char* warp=std::getenv("M3D_V16_FORCE_WARP");
        const D3D_DRIVER_TYPE driver=(warp&&std::strcmp(warp,"1")==0)
            ?D3D_DRIVER_TYPE_WARP:D3D_DRIVER_TYPE_HARDWARE;
        // Explicit benchmark selection only. Normal application selection unchanged.
        ComPtr<IDXGIAdapter1> selected;
        const char* vendor=std::getenv("M3D_BENCH_GPU_VENDOR");
        if(vendor&&*vendor){
            if(driver==D3D_DRIVER_TYPE_WARP){error=L"Explicit GPU cannot use WARP";return false;}
            const UINT wanted=std::strcmp(vendor,"intel")==0?0x8086u:std::strcmp(vendor,"nvidia")==0?0x10deu:0u;
            if(!wanted){error=L"Invalid explicit GPU vendor";return false;}
            ComPtr<IDXGIFactory1> factory;
            if(FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))){error=L"DXGI inventory failed";return false;}
            for(UINT i=0;;++i){
                ComPtr<IDXGIAdapter1> candidate;
                const HRESULT enumerated=factory->EnumAdapters1(i,&candidate);
                if(enumerated==DXGI_ERROR_NOT_FOUND)break;
                if(FAILED(enumerated)){error=L"DXGI adapter enumeration failed";return false;}
                DXGI_ADAPTER_DESC1 desc{};
                if(SUCCEEDED(candidate->GetDesc1(&desc))&&desc.VendorId==wanted&&!(desc.Flags&DXGI_ADAPTER_FLAG_SOFTWARE)){
                    if(selected){error=L"Multiple matching GPUs; explicit vendor is ambiguous";return false;}
                    selected=candidate;
                }
            }
            if(!selected){error=L"Requested physical GPU absent";return false;}
        }
        HRESULT hr=D3D11CreateDevice(selected.Get(),selected?D3D_DRIVER_TYPE_UNKNOWN:driver,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,nullptr,0,D3D11_SDK_VERSION,&device_,&feature,&context_);
        if(SUCCEEDED(hr)&&selected){
            ComPtr<IDXGIDevice> actualDevice;ComPtr<IDXGIAdapter> actual;DXGI_ADAPTER_DESC actualDesc{};
            if(FAILED(device_.As(&actualDevice))||FAILED(actualDevice->GetAdapter(&actual))||FAILED(actual->GetDesc(&actualDesc))){
                device_.Reset();context_.Reset();error=L"Cannot verify actual GPU";return false;
            }
            DXGI_ADAPTER_DESC1 requestedDesc{};
            if(FAILED(selected->GetDesc1(&requestedDesc))||actualDesc.AdapterLuid.LowPart!=requestedDesc.AdapterLuid.LowPart||actualDesc.AdapterLuid.HighPart!=requestedDesc.AdapterLuid.HighPart){
                device_.Reset();context_.Reset();error=L"Actual GPU differs from requested GPU";return false;
            }
            std::fprintf(stderr,"BENCH_GPU vendor=%04x device=%04x backend=dx11\\n",unsigned(actualDesc.VendorId),unsigned(actualDesc.DeviceId));std::fflush(stderr);
        }
        if(FAILED(hr)){error=L"Aucun périphérique Direct3D 11 matériel n’est disponible.";return false;}
        // Keep each embedded HLSL literal below MSVC C2026 limits, then compile the unchanged source.
        // Independent, process-local flags; invalid values use safe reference mode.
        const char* lt2ShaderMode=std::getenv("CSE_WARP_LT2_SHADER_002");
        const int lt2Mode=!lt2ShaderMode?0:(std::strcmp(lt2ShaderMode,"1")==0?1:std::strcmp(lt2ShaderMode,"2")==0?2:std::strcmp(lt2ShaderMode,"3")==0?3:0);
        std::string lt2ShaderPrefix;
        const char* zeroLight050=std::getenv("CSE_WARP_DX11_ZERO_LIGHT_050");
        if(zeroLight050&&std::strcmp(zeroLight050,"1")==0){
            lt2ShaderPrefix+="#define CSE_RASTER_ZERO_LIGHT_050 1\n";
        }
        const char* arithmetic045=std::getenv("CSE_WARP_DX11_SHADER_045");
        if(!(arithmetic045&&std::strcmp(arithmetic045,"0")==0)){
            lt2ShaderPrefix+="#define CSE_RASTER_ARITHMETIC_045 1\n";
            const char* diagnostic=std::getenv("CSE_WARP_OPT_DIAGNOSTICS");
            if(diagnostic&&std::strcmp(diagnostic,"1")==0){
                std::fprintf(stderr,"WARP_045_SHADER_ARITHMETIC=1\n");std::fflush(stderr);
            }
        }
        if(lt2Mode&1)lt2ShaderPrefix+="#define CSE_LT2_TEXTURE_002 1\n";
        if(lt2Mode&2)lt2ShaderPrefix+="#define CSE_LT2_LIGHT_002 1\n";
        const char* main012=std::getenv("CSE_WARP_LT25_MAIN_012");
        if(main012&&std::strcmp(main012,"1")==0)lt2ShaderPrefix+="#define CSE_LT25_MAIN_012 1\n";
        const char* pcf013=std::getenv("CSE_WARP_LT25_PCF_013");
        if(pcf013&&std::strcmp(pcf013,"1")==0)lt2ShaderPrefix+="#define CSE_LT25_PCF_013 1\n";
        const char* raster027=std::getenv("CSE_WARP_ZFLOW_RASTER_027");
        if(raster027&&std::strcmp(raster027,"1")==0)lt2ShaderPrefix+="#define CSE_ZFLOW_RASTER_027 1\n";
        const std::string shaderSource = lt2ShaderPrefix + dx11::shaders::raster::kShader + dx11::shaders::raster::kShadow005Continuation+dx11::shaders::raster::kShadow005ContinuationB +
            dx11::shaders::raster::kEscargotGpuShader +
            dx11::shaders::raster::kShaderAfterEscargot+dx11::shaders::raster::kShaderAfterEscargotB + dx11::shaders::raster::kShaderPart2+dx11::shaders::raster::kShaderPart2B;
        ComPtr<ID3DBlob> vsCode,lumaVsCode,boxVsCode,ellipseVsCode,psCode,errors;
        auto shaderError=[&](const wchar_t* prefix){
            std::wstring result(prefix);
            if(errors&&errors->GetBufferPointer()){
                result+=L": ";
                const char* p=static_cast<const char*>(errors->GetBufferPointer());
                const size_t n=std::min<size_t>(errors->GetBufferSize(),1024);
                for(size_t i=0;i<n;++i)
                    result.push_back(p[i]>=32&&p[i]<127?wchar_t(p[i]):L' ');
            }
            return result;
        };
        hr=m3d::dx11::compileCached(shaderSource.c_str(),shaderSource.size(),"m3d_directx11_preview",nullptr,nullptr,"VSMain","vs_4_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&vsCode,&errors);
        if(FAILED(hr)){error=shaderError(L"Compilation du vertex shader DirectX 11 impossible");return false;}
        hr=m3d::dx11::compileCached(shaderSource.c_str(),shaderSource.size(),"m3d_luma_packed",nullptr,nullptr,"VSLumaMain","vs_4_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&lumaVsCode,&errors);
        if(FAILED(hr)){error=shaderError(L"Compilation VS LumaTrace G01/G02 impossible");return false;}
        if(FAILED(device_->CreateVertexShader(lumaVsCode->GetBufferPointer(),lumaVsCode->GetBufferSize(),nullptr,&lumaVs_))){error=L"Création VS LumaTrace G01/G02 impossible";return false;}
        hr=m3d::dx11::compileCached(shaderSource.c_str(),shaderSource.size(),"m3d_directx11_preview",nullptr,nullptr,"VSBoxMain","vs_4_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&boxVsCode,&errors);
        if(FAILED(hr)){error=shaderError(L"Compilation du shader d'instancing V17 impossible");return false;}
        hr=m3d::dx11::compileCached(shaderSource.c_str(),shaderSource.size(),"m3d_directx11_preview",nullptr,nullptr,
                      "VSEllipseMain","vs_4_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&ellipseVsCode,&errors);
        if(FAILED(hr)){error=shaderError(L"Compilation du shader LOD ellipsoïdes impossible");return false;}
        // The exact old shader can be selected to A/B test visual fidelity.
        // HLSL is compiled once at device creation, never per frame.
        const char* disableShaderOpt=std::getenv("M3D_V17_DISABLE_SHADER_OPT");
        const bool optimizePixels=!(disableShaderOpt&&std::strcmp(disableShaderOpt,"1")==0);
        // The cheap three-axis rejection is safe for every local light and is
        // part of the normal path. Keep the old opt-in variable compatible
        // with benchmark launchers; the explicit disable flag wins.
        const char* lightCullEnv=std::getenv("M3D_V17_EXPERIMENT_LIGHT_AABB_CULL");
        const char* disableLightCull=std::getenv("M3D_V17_DISABLE_LIGHT_AABB_CULL");
        const bool lightAabbCull=!(disableLightCull&&std::strcmp(disableLightCull,"1")==0)
            &&!(lightCullEnv&&std::strcmp(lightCullEnv,"0")==0);
        const D3D_SHADER_MACRO pixelMacros[]={
            {"M3D_V17_OPTIMIZE_PIXELS","1"},
            {lightAabbCull?"M3D_V17_LIGHT_AABB_CULL":nullptr,lightAabbCull?"1":nullptr},
            {nullptr,nullptr}
        };
        const D3D_SHADER_MACRO lightCullOnlyMacros[]={
            {"M3D_V17_LIGHT_AABB_CULL","1"},{nullptr,nullptr}
        };
        // Old reference shader, optimized shader, and the experimental
        // conservative local-light rejection are independent A/B paths.
        const D3D_SHADER_MACRO* activeMacros=
            optimizePixels?pixelMacros:(lightAabbCull?lightCullOnlyMacros:nullptr);
        // Keep the exact raster source and macro choices for lazy SSR setup.
        rasterSsrSource_=shaderSource;rasterSsrOptimize_=optimizePixels;rasterSsrLightCull_=lightAabbCull;
        hr=m3d::dx11::compileCached(shaderSource.c_str(),shaderSource.size(),"m3d_directx11_preview",
            activeMacros,nullptr,"PSMain","ps_4_0",
            D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&psCode,&errors);
        if(FAILED(hr)){error=shaderError(L"Compilation du pixel shader DirectX 11 impossible");return false;}
        if(zeroLight050&&std::strcmp(zeroLight050,"1")==0){
            const char* diagnostic=std::getenv("CSE_WARP_OPT_DIAGNOSTICS");
            if(diagnostic&&std::strcmp(diagnostic,"1")==0){
                std::fprintf(stderr,"WARP_050_ZERO_LIGHT_SHADER_COMPILED=1\n");std::fflush(stderr);
            }
        }
        const char* special027=std::getenv("CSE_WARP_ZFLOW_SPECIALIZE_027");
        if(special027&&std::strcmp(special027,"1")==0){
            try{
                const auto specialized=dx11::r027::specialize(shaderSource);
                ComPtr<ID3DBlob> code;errors.Reset();
                hr=m3d::dx11::compileCached(specialized.c_str(),specialized.size(),"ZFLOW_R027_LumaAtlas",activeMacros,nullptr,"PSMain","ps_4_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&errors);
                if(FAILED(hr)){error=shaderError(L"R027 specialized shader compile");return false;}
                if(FAILED(device_->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&r027SpecialPs_))){error=L"R027 specialized shader creation";return false;}
            }catch(const std::exception&){error=L"R027 specialized shader source changed";return false;}
        }
        const char* objectEnv=std::getenv("CSE_WARP_ESCARGOT_OBJECT_GPU");
        if(objectEnv&&std::strcmp(objectEnv,"1")==0){
            try{
                const std::string objectSource=lt2ShaderPrefix+"#define CSE_ESCARGOT_RASTER_DIRECT 1\n"+dx11::shaders::raster::kShader+dx11::shaders::raster::kShadow005Continuation+dx11::shaders::raster::kShadow005ContinuationB+dx11::shaders::raster::kEscargotGpuShader+escargot_gpu::rasterTraceSource()+escargot_gpu::kRasterOptics+dx11::shaders::raster::kShaderAfterEscargot+dx11::shaders::raster::kShaderAfterEscargotB+dx11::shaders::raster::kShaderPart2+dx11::shaders::raster::kShaderPart2B;
                rasterSsrObjectSource_=objectSource;
                ComPtr<ID3DBlob> objectCode;errors.Reset();
                HRESULT objectHr=m3d::dx11::compileCached(objectSource.data(),objectSource.size(),"EscargotObjectRaster004",activeMacros,nullptr,"PSMain","ps_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&objectCode,&errors);
                if(FAILED(objectHr))objectShaderError_=shaderError(L"Object GPU pixel shader compilation");
                else if(FAILED(device_->CreatePixelShader(objectCode->GetBufferPointer(),objectCode->GetBufferSize(),nullptr,&objectPs_)))objectShaderError_=L"Object GPU pixel shader creation";
            }catch(const std::exception&){objectShaderError_=L"Object GPU shader source assembly";}
        }
        ComPtr<ID3DBlob> reflectionDepthCode;
        errors.Reset();hr=m3d::dx11::compileCached(shaderSource.c_str(),shaderSource.size(),"m3d_directx11_preview",nullptr,nullptr,"PSReflectionDepth","ps_4_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&reflectionDepthCode,&errors);
        if(FAILED(hr)){error=shaderError(L"Compilation du Z Prepass miroir impossible");return false;}
        if(FAILED(device_->CreatePixelShader(reflectionDepthCode->GetBufferPointer(),reflectionDepthCode->GetBufferSize(),nullptr,&reflectionDepthPs_))){error=L"Creation du Z Prepass miroir impossible";return false;}
        ComPtr<ID3DBlob> skyVsCode,skyPsCode;
        errors.Reset();
        hr=m3d::dx11::compileCached(dx11::shaders::sky::kCloudSkyShader,sizeof(dx11::shaders::sky::kCloudSkyShader)-1,"CSE_WARP_CloudSky",
            nullptr,nullptr,"VSSky","vs_4_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&skyVsCode,&errors);
        if(FAILED(hr)){error=shaderError(L"Compilation sommet ciel impossible");return false;}
        errors.Reset();
        hr=m3d::dx11::compileCached(dx11::shaders::sky::kCloudSkyShader,sizeof(dx11::shaders::sky::kCloudSkyShader)-1,"CSE_WARP_CloudSky",
            nullptr,nullptr,"PSSky","ps_4_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&skyPsCode,&errors);
        if(FAILED(hr)){error=shaderError(L"Compilation nuages DirectX 11 impossible");return false;}
        if(FAILED(device_->CreateVertexShader(skyVsCode->GetBufferPointer(),
               skyVsCode->GetBufferSize(),nullptr,&skyVs_)) ||
           FAILED(device_->CreatePixelShader(skyPsCode->GetBufferPointer(),
               skyPsCode->GetBufferSize(),nullptr,&skyPs_))){
            error=L"Impossible de créer les shaders de nuages.";return false;
        }
        ComPtr<ID3DBlob> mergeVS,mergePS;
        errors.Reset();hr=m3d::dx11::compileCached(dx11::shaders::composite::kPeripheralComposite,sizeof(dx11::shaders::composite::kPeripheralComposite)-1,
            "v17_multires",nullptr,nullptr,"VSC","vs_4_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&mergeVS,&errors);
        if(FAILED(hr)){error=shaderError(L"Compilation VS multires impossible");return false;}
        errors.Reset();hr=m3d::dx11::compileCached(dx11::shaders::composite::kPeripheralComposite,sizeof(dx11::shaders::composite::kPeripheralComposite)-1,
            "v17_multires",nullptr,nullptr,"PSC","ps_4_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&mergePS,&errors);
        if(FAILED(hr)){error=shaderError(L"Compilation PS multires impossible");return false;}
        if(FAILED(device_->CreateVertexShader(mergeVS->GetBufferPointer(),mergeVS->GetBufferSize(),nullptr,&mergeVs_)) ||
           FAILED(device_->CreatePixelShader(mergePS->GetBufferPointer(),mergePS->GetBufferSize(),nullptr,&mergePs_))){
           error=L"Création shaders multires impossible.";return false;
        }
        if(FAILED(device_->CreateVertexShader(vsCode->GetBufferPointer(),vsCode->GetBufferSize(),nullptr,&vs_))||FAILED(device_->CreatePixelShader(psCode->GetBufferPointer(),psCode->GetBufferSize(),nullptr,&ps_))){error=L"Création des shaders DirectX 11 impossible.";return false;}
        const D3D11_INPUT_ELEMENT_DESC input[]={{"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,offsetof(GpuVertex,p),D3D11_INPUT_PER_VERTEX_DATA,0},{"NORMAL",0,DXGI_FORMAT_R32G32B32_FLOAT,0,offsetof(GpuVertex,n),D3D11_INPUT_PER_VERTEX_DATA,0},{"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,offsetof(GpuVertex,uv),D3D11_INPUT_PER_VERTEX_DATA,0},{"MATERIAL",0,DXGI_FORMAT_R32_UINT,0,offsetof(GpuVertex,material),D3D11_INPUT_PER_VERTEX_DATA,0},{"TRIID",0,DXGI_FORMAT_R32_UINT,0,offsetof(GpuVertex,primitiveId),D3D11_INPUT_PER_VERTEX_DATA,0},{"RECEIVERID",0,DXGI_FORMAT_R32_UINT,0,offsetof(GpuVertex,receiverId),D3D11_INPUT_PER_VERTEX_DATA,0}};
        if(FAILED(device_->CreateInputLayout(input,6,vsCode->GetBufferPointer(),vsCode->GetBufferSize(),&layout_))){error=L"Création du format de sommet DirectX 11 impossible.";return false;}
        const D3D11_INPUT_ELEMENT_DESC lumaInput[]={
            {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,offsetof(GpuVertexLuma,p),D3D11_INPUT_PER_VERTEX_DATA,0},
            {"NORMAL",0,DXGI_FORMAT_R10G10B10A2_UNORM,0,offsetof(GpuVertexLuma,normalPacked),D3D11_INPUT_PER_VERTEX_DATA,0},
            {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,offsetof(GpuVertexLuma,uv),D3D11_INPUT_PER_VERTEX_DATA,0},
            {"MATERIAL",0,DXGI_FORMAT_R32_UINT,0,offsetof(GpuVertexLuma,material),D3D11_INPUT_PER_VERTEX_DATA,0},
            {"TRIID",0,DXGI_FORMAT_R32_UINT,0,offsetof(GpuVertexLuma,primitiveId),D3D11_INPUT_PER_VERTEX_DATA,0},
            {"RECEIVERID",0,DXGI_FORMAT_R32_UINT,0,offsetof(GpuVertexLuma,receiverId),D3D11_INPUT_PER_VERTEX_DATA,0}
        };
        if(FAILED(device_->CreateInputLayout(lumaInput,6,lumaVsCode->GetBufferPointer(),lumaVsCode->GetBufferSize(),&lumaLayout_))){
            error=L"Création du format de sommet compact LumaTrace impossible.";return false;
        }
        // Optional optimized layouts: shader creation failure keeps the reference layout.
        auto optionalVertex=[&](const char* entry,const D3D11_INPUT_ELEMENT_DESC* desc,UINT count,ComPtr<ID3D11VertexShader>& vs,ComPtr<ID3D11InputLayout>& layout){
            ComPtr<ID3DBlob> code,diagnostic;
            if(FAILED(m3d::dx11::compileCached(shaderSource.c_str(),shaderSource.size(),entry,nullptr,nullptr,entry,"vs_4_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&diagnostic)))return;
            if(FAILED(device_->CreateVertexShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&vs))||
               FAILED(device_->CreateInputLayout(desc,count,code->GetBufferPointer(),code->GetBufferSize(),&layout))){vs.Reset();layout.Reset();}
        };
        const D3D11_INPUT_ELEMENT_DESC splitInput[]={
            {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"NORMAL",0,DXGI_FORMAT_R10G10B10A2_UNORM,1,0,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,1,4,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"MATERIAL",0,DXGI_FORMAT_R32_UINT,1,12,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"TRIID",0,DXGI_FORMAT_R32_UINT,1,16,D3D11_INPUT_PER_VERTEX_DATA,0}
        };
        optionalVertex("VSLumaSplitMain",splitInput,5,splitVs_,splitLayout_);
        optionalVertex("VSPositionDepth",splitInput,1,depthVs_,depthLayout_);
        const D3D11_INPUT_ELEMENT_DESC instanceInput[]={
            input[0],input[1],input[2],input[3],
            {"IWORLD",0,DXGI_FORMAT_R32G32B32A32_FLOAT,1,0,D3D11_INPUT_PER_INSTANCE_DATA,1},
            {"IWORLD",1,DXGI_FORMAT_R32G32B32A32_FLOAT,1,16,D3D11_INPUT_PER_INSTANCE_DATA,1},
            {"IWORLD",2,DXGI_FORMAT_R32G32B32A32_FLOAT,1,32,D3D11_INPUT_PER_INSTANCE_DATA,1},
            {"INORMAL",0,DXGI_FORMAT_R32G32B32A32_FLOAT,1,48,D3D11_INPUT_PER_INSTANCE_DATA,1},
            {"INORMAL",1,DXGI_FORMAT_R32G32B32A32_FLOAT,1,64,D3D11_INPUT_PER_INSTANCE_DATA,1},
            {"INORMAL",2,DXGI_FORMAT_R32G32B32A32_FLOAT,1,80,D3D11_INPUT_PER_INSTANCE_DATA,1}
        };
        optionalVertex("VSInstanceMain",instanceInput,10,genericVs_,genericLayout_);
        const D3D11_INPUT_ELEMENT_DESC ltInstanceInput[]={
            input[0],input[1],input[2],input[3],input[4],input[5],
            instanceInput[4],instanceInput[5],instanceInput[6],
            instanceInput[7],instanceInput[8],instanceInput[9],
            {"IBASE",0,DXGI_FORMAT_R32_UINT,1,96,D3D11_INPUT_PER_INSTANCE_DATA,1},
            {"IRECEIVER",0,DXGI_FORMAT_R32_UINT,1,100,D3D11_INPUT_PER_INSTANCE_DATA,1}
        };
        optionalVertex("VSInstanceLumaMain",ltInstanceInput,14,ltInstanceVs_,ltInstanceLayout_);


        if(FAILED(device_->CreateVertexShader(boxVsCode->GetBufferPointer(),boxVsCode->GetBufferSize(),nullptr,&boxVs_))){
            error=L"Création du vertex shader d'instancing V17 impossible.";return false;
        }
        const D3D11_INPUT_ELEMENT_DESC boxInput[]={
            input[0],input[1],input[2],input[3],input[4],
            {"BOXMIN",0,DXGI_FORMAT_R32G32B32_FLOAT,1,0,D3D11_INPUT_PER_INSTANCE_DATA,1},
            {"BOXSCALE",0,DXGI_FORMAT_R32_FLOAT,1,12,D3D11_INPUT_PER_INSTANCE_DATA,1},
            {"BOXMAX",0,DXGI_FORMAT_R32G32B32_FLOAT,1,16,D3D11_INPUT_PER_INSTANCE_DATA,1},
            {"BOXMAT",0,DXGI_FORMAT_R32_UINT,1,28,D3D11_INPUT_PER_INSTANCE_DATA,1},
            {"BOXSIZE",0,DXGI_FORMAT_R32G32B32_FLOAT,1,32,D3D11_INPUT_PER_INSTANCE_DATA,1},
            {"BOXUVMODE",0,DXGI_FORMAT_R32_UINT,1,44,D3D11_INPUT_PER_INSTANCE_DATA,1}
        };
        const HRESULT boxLayoutResult=device_->CreateInputLayout(
            boxInput,11,boxVsCode->GetBufferPointer(),boxVsCode->GetBufferSize(),&boxLayout_);
        if(FAILED(boxLayoutResult)){
            error=L"Création du format des instances GPU impossible. HRESULT "
                  +std::to_wstring(uint32_t(boxLayoutResult));return false;
        }
        if(FAILED(device_->CreateVertexShader(ellipseVsCode->GetBufferPointer(),
            ellipseVsCode->GetBufferSize(),nullptr,&ellipseVs_))){
            error=L"Création du shader GPU LOD impossible.";return false;
        }
        const D3D11_INPUT_ELEMENT_DESC ellipseInput[]={
            input[0],input[1],input[2],input[3],input[4],
            {"ELLIPSECENTER",0,DXGI_FORMAT_R32G32B32_FLOAT,1,0,D3D11_INPUT_PER_INSTANCE_DATA,1},
            {"ELLIPSEMAT",0,DXGI_FORMAT_R32_UINT,1,12,D3D11_INPUT_PER_INSTANCE_DATA,1},
            {"ELLIPSERADII",0,DXGI_FORMAT_R32G32B32_FLOAT,1,16,D3D11_INPUT_PER_INSTANCE_DATA,1},
            {"ELLIPSEPAD",0,DXGI_FORMAT_R32_FLOAT,1,28,D3D11_INPUT_PER_INSTANCE_DATA,1}
        };
        const HRESULT ellipseLayoutResult=device_->CreateInputLayout(
            ellipseInput,9,ellipseVsCode->GetBufferPointer(),
            ellipseVsCode->GetBufferSize(),&ellipseLayout_);
        if(FAILED(ellipseLayoutResult)){
            error=L"Format des instances ellipsoïdes incorrect. HRESULT "
                  +std::to_wstring(uint32_t(ellipseLayoutResult));return false;
        }
        D3D11_BUFFER_DESC cbd{};cbd.ByteWidth=sizeof(FrameConstants);cbd.Usage=D3D11_USAGE_DYNAMIC;cbd.BindFlags=D3D11_BIND_CONSTANT_BUFFER;cbd.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
        frameConstantsMemo_.invalidate();frameRanges_.invalidate();partialConstantsContext_.Reset();
        const char* ranges012=std::getenv("CSE_WARP_LT25_RANGES_012");
        D3D11_FEATURE_DATA_D3D11_OPTIONS options{};
        if(ranges012&&std::strcmp(ranges012,"1")==0&&SUCCEEDED(device_->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS,&options,sizeof(options)))&&options.ConstantBufferPartialUpdate&&SUCCEEDED(context_.As(&partialConstantsContext_))){
            cbd.Usage=D3D11_USAGE_DEFAULT;cbd.CPUAccessFlags=0;
            if(FAILED(device_->CreateBuffer(&cbd,nullptr,&constants_)))partialConstantsContext_.Reset();
        }
        cbd.Usage=D3D11_USAGE_DYNAMIC;cbd.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
        if(!partialConstantsContext_&&FAILED(device_->CreateBuffer(&cbd,nullptr,&constants_))){error=L"Création du buffer de constantes DirectX 11 impossible.";return false;}
        cbd.ByteWidth=sizeof(CloudConstants);
        if(FAILED(device_->CreateBuffer(&cbd,nullptr,&skyConstants_))){error=L"Création du buffer de nuages impossible.";return false;}
        D3D11_RASTERIZER_DESC rd{};rd.FillMode=D3D11_FILL_SOLID;rd.CullMode=D3D11_CULL_NONE;rd.DepthClipEnable=TRUE;rd.MultisampleEnable=TRUE;
        if(FAILED(device_->CreateRasterizerState(&rd,&raster_))){error=L"Création de l’état raster DirectX 11 impossible.";return false;}
        rd.ScissorEnable=TRUE;
        if(FAILED(device_->CreateRasterizerState(&rd,&scissorRaster_))){
            error=L"Scissor multires impossible.";return false;
        }
        D3D11_DEPTH_STENCIL_DESC dd{};dd.DepthEnable=TRUE;dd.DepthWriteMask=D3D11_DEPTH_WRITE_MASK_ALL;dd.DepthFunc=D3D11_COMPARISON_LESS_EQUAL;
        if(FAILED(device_->CreateDepthStencilState(&dd,&depth_))){error=L"Création du depth buffer DirectX 11 impossible.";return false;}
        dd.DepthWriteMask=D3D11_DEPTH_WRITE_MASK_ZERO;
        if(FAILED(device_->CreateDepthStencilState(&dd,&transparentDepth_))){error=L"Création de l’état de profondeur transparent DirectX 11 impossible.";return false;}
        // Optional state. Failure leaves the existing depth path available.
        dd.DepthFunc=D3D11_COMPARISON_EQUAL;
        ltEqualDepth_.Reset();
        device_->CreateDepthStencilState(&dd,&ltEqualDepth_);
        dd.DepthEnable=FALSE;dd.DepthWriteMask=D3D11_DEPTH_WRITE_MASK_ZERO;
        if(FAILED(device_->CreateDepthStencilState(&dd,&skyDepth_))){error=L"Création du ciel sans profondeur impossible.";return false;}
        D3D11_BLEND_DESC blendDesc{};blendDesc.RenderTarget[0].BlendEnable=TRUE;blendDesc.RenderTarget[0].SrcBlend=D3D11_BLEND_SRC_ALPHA;blendDesc.RenderTarget[0].DestBlend=D3D11_BLEND_INV_SRC_ALPHA;blendDesc.RenderTarget[0].BlendOp=D3D11_BLEND_OP_ADD;blendDesc.RenderTarget[0].SrcBlendAlpha=D3D11_BLEND_ONE;blendDesc.RenderTarget[0].DestBlendAlpha=D3D11_BLEND_INV_SRC_ALPHA;blendDesc.RenderTarget[0].BlendOpAlpha=D3D11_BLEND_OP_ADD;blendDesc.RenderTarget[0].RenderTargetWriteMask=D3D11_COLOR_WRITE_ENABLE_ALL;
        if(FAILED(device_->CreateBlendState(&blendDesc,&blend_))){error=L"Création de l’état de transparence DirectX 11 impossible.";return false;}
        // Preserve the transparent color blend while replacing the post mask.
        D3D11_BLEND_DESC maskDesc=blendDesc;maskDesc.IndependentBlendEnable=TRUE;
        for(unsigned i=1;i<8;++i){
            maskDesc.RenderTarget[i]=blendDesc.RenderTarget[0];
            maskDesc.RenderTarget[i].BlendEnable=FALSE;
            maskDesc.RenderTarget[i].RenderTargetWriteMask=0;
        }
        maskDesc.RenderTarget[1].RenderTargetWriteMask=D3D11_COLOR_WRITE_ENABLE_ALL;
        if(FAILED(device_->CreateBlendState(&maskDesc,&surfaceMaskBlend_))){
            error=L"Création de l’état du masque optique impossible.";return false;
        }
        D3D11_SAMPLER_DESC sd{};sd.Filter=D3D11_FILTER_ANISOTROPIC;sd.MaxAnisotropy=16;sd.AddressU=sd.AddressV=sd.AddressW=D3D11_TEXTURE_ADDRESS_WRAP;sd.MaxLOD=D3D11_FLOAT32_MAX;
        if(FAILED(device_->CreateSamplerState(&sd,&sampler_))){error=L"Création du sampler DirectX 11 impossible.";return false;}
        sd.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;sd.MaxAnisotropy=1;
        sd.AddressU=sd.AddressV=sd.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
        if(FAILED(device_->CreateSamplerState(&sd,&probeSampler_))){error=L"Création du sampler des sondes indirectes impossible.";return false;}
        return true;
    }
    void unbindSceneResources(){
        ID3D11ShaderResourceView* clearSceneSrvs[D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT]{};
        context_->PSSetShaderResources(0,D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT,clearSceneSrvs);
        context_->VSSetShaderResources(0,D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT,clearSceneSrvs);
        context_->CSSetShaderResources(0,D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT,clearSceneSrvs);
        ID3D11Buffer* clearVertexBuffers[2]{};UINT zeroVertex[2]{};
        context_->IASetVertexBuffers(0,2,clearVertexBuffers,zeroVertex,zeroVertex);
        context_->IASetIndexBuffer(nullptr,DXGI_FORMAT_R32_UINT,0);
    }
    // Incremental geometry uploads do not replace material, light, shadow or
    // index resources. Leave those bindings intact until the next draw.
    void unbindGeometryResources(){
        ID3D11ShaderResourceView* empty[45]{};
        context_->PSSetShaderResources(32,2,empty);
        context_->PSSetShaderResources(43,2,empty);
        // Compute helpers normally clear their own bindings. Clear the
        // geometry slots as well before updating the shared vertex stream.
        context_->CSSetShaderResources(0,45,empty);
        ID3D11Buffer* buffers[2]{};UINT zeros[2]{};
        context_->IASetVertexBuffers(0,2,buffers,zeros,zeros);
    }

    static std::array<float,4> objectGroundBounds(const Scene& scene){
        // Authored V18 ground does not depend on the scene root. Moving an
        // outer object must not invalidate an otherwise reusable GPU stream.
        if(scene.finiteGround)return {};
        if(scene.root<0 || size_t(scene.root)>=scene.node.size())return {};
        const auto& b=scene.node[size_t(scene.root)];
        return {std::floor(b.mn.x-4.f),std::ceil(b.mx.x+4.f),
                std::floor(b.mn.z-4.f),std::ceil(b.mx.z+4.f)};
    }
    size_t v18BoxIndex(const SourceObject& object) const {
        if(!v18BoxCache_||!boxInstances_)return size_t(-1);
        const auto it=std::lower_bound(v18BoxFirst_.begin(),v18BoxFirst_.end(),object.firstTriangle);
        if(it==v18BoxFirst_.end()||*it!=object.firstTriangle)return size_t(-1);
        const size_t i=size_t(it-v18BoxFirst_.begin());
        if(i>=boxChunks_.size()||i>=v18Boxes_.size()||boxChunks_[i].first!=i||boxChunks_[i].count!=1)
            return size_t(-1);
        return i;
    }
    bool updateV18Boxes(const Scene& scene,bool partial=false){
        if(!v18BoxCache_ || !boxInstances_ || !scene.gpuObjectTransformsOnly || sceneIdentity_!=scene.gpuCacheIdentity ||
           sceneKey_!=scene.obj.data() || scene.sourceBoxes.size()!=v18Boxes_.size() ||
           objectGroundBounds(scene)!=v18GroundBounds_ ||
           scene.gpuCacheRevision-sceneRevision_!=scene.gpuGeometryRevision-v18BoxRevision_)
            return false;
        std::vector<UINT> changed;
        for(size_t i=0;i<scene.sourceBoxes.size();++i)
            if(scene.sourceBoxes[i].firstTriangle!=v18BoxFirst_[i])return false;
        for(const auto& item:scene.sourceObjects){
            if(item.transformRevision<=v18BoxRevision_)continue;
            const size_t i=v18BoxIndex(item);
            if(i==size_t(-1)) {if(partial)continue;return false;}
            if(i>=scene.sourceBoxes.size()||scene.sourceBoxes[i].triangleCount!=item.triangleCount)return false;
            changed.push_back(UINT(i));
        }
        for(const auto i:changed){
            const auto& b=scene.sourceBoxes[i];auto& inst=v18Boxes_[i];
            inst.lo[0]=b.mn.x;inst.lo[1]=b.mn.y;inst.lo[2]=b.mn.z;
            inst.hi[0]=b.mx.x;inst.hi[1]=b.mx.y;inst.hi[2]=b.mx.z;
            inst.size[0]=b.mx.x-b.mn.x;inst.size[1]=b.mx.y-b.mn.y;inst.size[2]=b.mx.z-b.mn.z;
            const UINT first=i*UINT(sizeof(inst));
            const D3D11_BOX region{first,0,0,first+UINT(sizeof(inst)),1,1};
            context_->UpdateSubresource(boxInstances_.Get(),0,&region,&inst,0,0);
            boxChunks_[i].mn=b.mn;boxChunks_[i].mx=b.mx;
        }
        v18BoxRevision_=scene.gpuGeometryRevision;
        sceneRevision_=scene.gpuCacheRevision;
        return true;
    }

    // LT draws repeated opaque meshes from a shared prototype. The separate
    // world stream remains indexed by the original compact triangle IDs for
    // ray traversal, surface charts and the reference reflection passes.
    struct LtInstance {
        InstanceTransform transform;
        uint32_t primitiveBase=0,receiverId=0,padding[2]{};
    };
    static_assert(sizeof(LtInstance)==112,"LT instance input layout");
    struct LtBatch { uint32_t firstVertex,count,firstInstance,instanceCount; };
    struct LtSlot { size_t batch,index; V mn,mx; };
    void clearLtInstances() {
        ltInstanceVertices_.Reset();ltInstanceTransforms_.Reset();
        ltBatches_.clear();ltSlots_.clear();ltStaticChunks_.clear();ltSlotByFirst_.clear();
    }
    void prepareLtInstances(const Scene& scene) {
        clearLtInstances();
        ltKnownBatchCount_=scene.sourceMeshBatches.size();
        const char* opt=std::getenv("CSE_WARP_LT_INSTANCING");
        if(!ltInstanceVs_ || !ltInstanceLayout_ || (opt && std::strcmp(opt,"0")==0) ||
           splitGeometry_ || staticGeometryPreparationEnabled_ || scene.sourceMeshBatches.empty())return;
        MeshBuilder prototype;
        std::vector<LtInstance> instances;
        std::vector<std::pair<UINT,UINT>> excluded;
        for(size_t bi=0;bi<scene.sourceMeshBatches.size();++bi) {
            const auto& batch=scene.sourceMeshBatches[bi];
            if(batch.prototype.empty() || batch.instances.empty() ||
               (batch.instances.size()==1 && !batch.instances.front().transformRevision))continue;
            bool valid=true;
            for(const auto& inst:batch.instances) {
                if(inst.triangleCount!=batch.prototype.size() ||
                   uint64_t(inst.firstTriangle)+inst.triangleCount>scene.obj.size()) {valid=false;break;}
                const auto first=lumaCpuScene_.objectToTriangle[inst.firstTriangle];
                if(first==0xffffffffu || uint64_t(first)+inst.triangleCount>lumaCpuScene_.triangleCount) {valid=false;break;}
                const uint32_t receiver=scene.escargotReceiverIds.size()==scene.obj.size()?
                    scene.escargotReceiverIds[inst.firstTriangle]:0u;
                for(uint32_t j=0;j<inst.triangleCount;++j) {
                    const auto k=inst.firstTriangle+j;
                    if(lumaCpuScene_.objectToTriangle[k]!=first+j ||
                       scene.obj[k].kind!=Kind::Triangle || scene.obj[k].mat!=batch.prototype[j].mat ||
                       (scene.escargotReceiverIds.size()==scene.obj.size() && scene.escargotReceiverIds[k]!=receiver)) {
                        valid=false;break;
                    }
                }
                if(!valid)break;
            }
            if(!valid)continue;
            if(uint64_t(prototype.vertices.size())+batch.prototype.size()*3ull>12000000ull ||
               uint64_t(instances.size()+batch.instances.size())*sizeof(LtInstance)>UINT_MAX) {
                clearLtInstances();return;
            }
            LtBatch b{uint32_t(prototype.vertices.size()),uint32_t(batch.prototype.size()*3),
                      uint32_t(instances.size()),uint32_t(batch.instances.size())};
            prototype.transparentMaterial=false;
            for(uint32_t j=0;j<batch.prototype.size();++j) {
                const auto& t=batch.prototype[j];prototype.currentPrimitiveId=j;prototype.currentReceiverId=0;
                prototype.tri(t.a,t.b,t.c,t.n0,t.n1,t.n2,t.uv0.x,t.uv0.y,t.uv1.x,t.uv1.y,t.uv2.x,t.uv2.y,t.mat);
            }
            for(size_t j=0;j<batch.instances.size();++j) {
                const auto& inst=batch.instances[j];
                LtInstance entry{};entry.transform=inst.transform;
                entry.primitiveBase=lumaCpuScene_.objectToTriangle[inst.firstTriangle];
                entry.receiverId=scene.escargotReceiverIds.size()==scene.obj.size()?
                    scene.escargotReceiverIds[inst.firstTriangle]:0u;
                instances.push_back(entry);
                ltSlotByFirst_.emplace(inst.firstTriangle,ltSlots_.size());
                ltSlots_.push_back({bi,j,inst.mn,inst.mx});
                excluded.emplace_back(entry.primitiveBase*3u,inst.triangleCount*3u);
            }
            ltBatches_.push_back(b);
        }
        if(prototype.limitExceeded || prototype.vertices.empty() || instances.empty()) {clearLtInstances();return;}
        std::sort(excluded.begin(),excluded.end());
        for(size_t i=0;i<excluded.size();++i)
            if(uint64_t(excluded[i].first)+excluded[i].second>vertexCount_ ||
               (i && uint64_t(excluded[i-1].first)+excluded[i-1].second>excluded[i].first)) {
                clearLtInstances();return;
            }
        // Split the original conservative chunks around instanced triangles.
        size_t e=0;
        for(const auto& chunk:chunks_) {
            UINT pos=chunk.first;const UINT end=chunk.first+chunk.count;
            while(e<excluded.size() && excluded[e].first+excluded[e].second<=pos)++e;
            size_t k=e;
            while(k<excluded.size() && excluded[k].first<end) {
                if(excluded[k].first>pos) {
                    auto part=chunk;part.first=pos;part.count=excluded[k].first-pos;ltStaticChunks_.push_back(part);
                }
                pos=std::max(pos,excluded[k].first+excluded[k].second);++k;
            }
            if(pos<end) {auto part=chunk;part.first=pos;part.count=end-pos;ltStaticChunks_.push_back(part);}
        }
        D3D11_BUFFER_DESC desc{};D3D11_SUBRESOURCE_DATA init{};
        desc.Usage=D3D11_USAGE_IMMUTABLE;desc.BindFlags=D3D11_BIND_VERTEX_BUFFER;
        desc.ByteWidth=UINT(prototype.vertices.size()*sizeof(GpuVertex));init.pSysMem=prototype.vertices.data();
        if(FAILED(device_->CreateBuffer(&desc,&init,&ltInstanceVertices_))) {clearLtInstances();return;}
        desc.Usage=D3D11_USAGE_DEFAULT;desc.ByteWidth=UINT(instances.size()*sizeof(LtInstance));init.pSysMem=instances.data();
        if(FAILED(device_->CreateBuffer(&desc,&init,&ltInstanceTransforms_))) {clearLtInstances();return;}
    }
    // Keep the LT primitive numbering and world-space ray stream stable. Only
    // opaque, transformed objects can use this path; all other changes rebuild.
    bool updateLumaTraceObjects(const Scene& scene,bool requestedStatic,bool wantSplit,
                                bool compactTextures,bool dedupTextures) {
        if(!ltObjectUpdates_ || !scene.gpuObjectTransformsOnly || !lumaTraceGeometryEnabled_ || !vertices_ ||
           sceneIdentity_!=scene.gpuCacheIdentity || sceneKey_!=scene.obj.data() ||
           scene.gpuGeometryLayoutRevision!=ltLayoutRevision_ ||
           scene.escargotReceiverIds.data()!=ltReceiverData_ ||
           scene.escargotReceiverIds.size()!=ltReceiverCount_ ||
           objectCount_!=scene.obj.size() || requestedStatic!=requestedStaticGeometry_ ||
           wantSplit!=splitRequested_ || compactTextures!=zMemoryTexturesCompact_ ||
           dedupTextures!=zMemory006Dedup_ || objectGroundBounds(scene)!=ltGroundBounds_ ||
           scene.gpuGeometryRevision<=ltGeometryRevision_ ||
           scene.gpuCacheRevision-sceneRevision_!=scene.gpuGeometryRevision-ltGeometryRevision_)
            return false;
        // Validate every changed range before touching GPU resources. Reuse
        // successful checks while the geometry layout remains unchanged.
        struct Range { uint32_t first,count; };
        std::vector<Range> ranges;
        ltMotionLayout_.begin(scene,lumaCpuScene_.objectToTriangle,ltTransparentIndex_,
                              vertexCount_,transparent_.size(),ltOpticalIndex_.size());
        for(const auto objectIndex:scene.gpuMovedObjectIndices) {
            if(objectIndex>=scene.sourceObjects.size())return false;
            const auto& object=scene.sourceObjects[objectIndex];
            if(object.transformRevision<=ltGeometryRevision_)continue;
            if(!ltMotionLayout_.valid(objectIndex,scene,lumaCpuScene_.objectToTriangle,ltTransparentIndex_))
                return false;
            ranges.push_back({object.firstTriangle,object.triangleCount});
        }
        if(ranges.empty())return false;
        std::sort(ranges.begin(),ranges.end(),[](const Range& a,const Range& b){return a.first<b.first;});
        // Coalesce adjacent world-stream ranges across objects. Limit staging
        // memory when many objects move in the same physics tick.
        unbindGeometryResources();
        bool transparentMoved=false;
        std::vector<GpuVertexLuma> upload;
        size_t stagingTriangles=0;
        for(const auto& range:ranges)
            stagingTriangles+=std::min<size_t>(range.count,2730u-stagingTriangles);
        uint32_t uploadFirst=0xffffffffu;
        auto flush=[&] {
            if(upload.empty())return;
            const UINT begin=uploadFirst*UINT(sizeof(GpuVertexLuma));
            const UINT bytes=UINT(upload.size()*sizeof(GpuVertexLuma));
            const D3D11_BOX region{begin,0,0,begin+bytes,1,1};
            context_->UpdateSubresource(vertices_.Get(),0,&region,upload.data(),0,0);
            upload.clear();uploadFirst=0xffffffffu;
        };
        for(const auto& range:ranges) {
            LumaTraceMotionBounds bounds;
            for(uint32_t j=0;j<range.count;++j) {
                const auto index=range.first+j;
                const auto& tri=scene.obj[index];
                const V positions[]={tri.a,tri.b,tri.c};
                const V normals[]={tri.n0,tri.n1,tri.n2};
                const V uvs[]={tri.uv0,tri.uv1,tri.uv2};
                const uint32_t receiver=scene.escargotReceiverIds.size()==scene.obj.size()?
                    scene.escargotReceiverIds[index]:0u;
                const uint32_t opaque=lumaCpuScene_.objectToTriangle[index];
                if(opaque==0xffffffffu) {
                    flush();transparentMoved=true;
                    auto& target=transparent_[ltTransparentIndex_[index]];
                    for(uint32_t k=0;k<3;++k) {
                        auto& v=target.v[k];
                        v.p[0]=positions[k].x;v.p[1]=positions[k].y;v.p[2]=positions[k].z;
                        v.n[0]=normals[k].x;v.n[1]=normals[k].y;v.n[2]=normals[k].z;
                        v.uv[0]=uvs[k].x;v.uv[1]=uvs[k].y;v.receiverId=receiver;
                    }
                    target.center=(tri.a+tri.b+tri.c)/3.f;
                } else {
                    bounds.include(tri,opaque);
                    if(!upload.capacity())upload.reserve(stagingTriangles*3u);
                    if(uploadFirst==0xffffffffu)uploadFirst=opaque*3u;
                    else if(uint64_t(uploadFirst)+upload.size()!=uint64_t(opaque)*3u || upload.size()+3>8190u) {
                        flush();uploadFirst=opaque*3u;
                    }
                    for(uint32_t k=0;k<3;++k) {
                        GpuVertexLuma v{};
                        v.p[0]=positions[k].x;v.p[1]=positions[k].y;v.p[2]=positions[k].z;
                        const float n[]={normals[k].x,normals[k].y,normals[k].z};
                        v.normalPacked=packLumaNormal(n);
                        v.uv[0]=uvs[k].x;v.uv[1]=uvs[k].y;v.material=tri.mat;
                        v.primitiveId=opaque;v.receiverId=receiver;upload.push_back(v);
                    }
                }
            }
            if(bounds.first!=0xffffffffu) {
                auto expand=[&](auto& list) {
                    auto it=std::lower_bound(list.begin(),list.end(),bounds.first,
                        [](const DrawChunk& chunk,uint32_t v){return uint64_t(chunk.first)+chunk.count<=v;});
                    for(;it!=list.end() && it->first<bounds.last;++it) {
                        auto& chunk=*it;
                        chunk.mn={std::min(chunk.mn.x,bounds.mn.x),std::min(chunk.mn.y,bounds.mn.y),std::min(chunk.mn.z,bounds.mn.z)};
                        chunk.mx={std::max(chunk.mx.x,bounds.mx.x),std::max(chunk.mx.y,bounds.mx.y),std::max(chunk.mx.z,bounds.mx.z)};
                    }
                };
                expand(chunks_);expand(ltStaticChunks_);
            }
        }
        flush();
        if(transparentMoved) {
            transparentSort_.build(transparent_);transparentUploaded_=false;lastTransparentOrder_.clear();
        }
        // The adapter promotes a unique movable mesh on its first movement.
        // Incorporate newly promoted batches once, without rebuilding the
        // world stream or the LT shaders.
        if(scene.sourceMeshBatches.size()!=ltKnownBatchCount_)prepareLtInstances(scene);
        for(const auto& range:ranges) {
            const auto it=ltSlotByFirst_.find(range.first);
            if(it==ltSlotByFirst_.end())continue;
            const size_t i=it->second;
            auto& slot=ltSlots_[i];
            const auto& inst=scene.sourceMeshBatches[slot.batch].instances[slot.index];
            LtInstance update{};update.transform=inst.transform;
            update.primitiveBase=lumaCpuScene_.objectToTriangle[inst.firstTriangle];
            update.receiverId=scene.escargotReceiverIds.size()==scene.obj.size()?
                scene.escargotReceiverIds[inst.firstTriangle]:0u;
            const UINT begin=UINT(i*sizeof(LtInstance));
            const D3D11_BOX region{begin,0,0,begin+UINT(sizeof(LtInstance)),1,1};
            context_->UpdateSubresource(ltInstanceTransforms_.Get(),0,&region,&update,0,0);
            slot.mn=inst.mn;slot.mx=inst.mx;
        }
        if(lt25GroupBounds015()||genesis002::enabled()||genesis010::envMode()>=4)
            lt2::experimental004::prepareHierarchy(chunks_,staticHierarchy_);
        expCacheValid_=false;expCompactValid_=false;lt2Catalogue_.reset();
        genesis010Visibility_.invalidateGeometry();
        // BVH topology, order and material tables are unchanged. Compute::prepare
        // observes the new revision and uploads the refitted BVH before dispatch.
        lumaCpuScene_.sceneRevision=scene.gpuCacheRevision;
        lumaCpuScene_.refitOnly=true;
        ltGeometryRevision_=scene.gpuGeometryRevision;
        sceneRevision_=scene.gpuCacheRevision;
        return true;
    }

    // Update the original, non-indexed raster stream without rebuilding
    // immutable materials or unrelated geometry when only rigid poses changed.
    bool updateRasterObjects(const Scene& scene,bool rasterOptics) {
        if(sceneIdentity_!=scene.gpuCacheIdentity || sceneKey_!=scene.obj.data() ||
           objectCount_!=scene.obj.size() || !rasterUpdates_.active() ||
           escargotReceiverGeometryEnabled_!=rasterOptics ||
           scene.gpuGeometryLayoutRevision!=rasterLayoutRevision_ ||
           scene.gpuCacheRevision-sceneRevision_!=scene.gpuGeometryRevision-rasterRevision_ ||
           objectGroundBounds(scene)!=rasterGroundBounds_ ||
           (rasterOptics && (scene.escargotReceiverIds.size()!=scene.obj.size() ||
                             scene.escargotReceiverIds.data()!=rasterReceiverData_ ||
                             scene.escargotReceiverIds.size()!=rasterReceiverCount_)))
            return false;
        // A vertex stream can be absent when every authored triangle is glass.
        if(vertexCount_ && !vertices_)return false;
        // A frame may move ordinary vertices, shared meshes and boxes at once.
        // Validate every stream before submitting any of their updates.
        const bool updateGeneric=bool(genericTransforms_);
        const bool updateBoxes=v18BoxCache_&&bool(boxInstances_);
        if(updateGeneric&&!generic_.canUpdate(scene,true))return false;
        const auto covered=[&](const SourceObject& object){
            return (updateGeneric&&generic_.covers(object))||
                   (updateBoxes&&v18BoxIndex(object)!=size_t(-1));
        };
        if(!rasterUpdates_.canUpdate(scene,rasterRevision_,vertexCount_,transparent_.size(),covered))return false;
        unbindGeometryResources();
        if(updateBoxes&&!updateV18Boxes(scene,true))return false;
        if(updateGeneric&&!generic_.update(scene,[&](uint32_t slot,const InstanceTransform& transform){
            const UINT stride=generic_.optical?UINT(sizeof(LtInstance)):UINT(sizeof(InstanceTransform));
            const UINT first=slot*stride;
            const D3D11_BOX region{first,0,0,first+UINT(sizeof(InstanceTransform)),1,1};
            context_->UpdateSubresource(genericTransforms_.Get(),0,&region,&transform,0,0);
        },true)){
            // A failed validation after a partial upload must force a rebuild.
            sceneIdentity_=0;return false;
        }
        bool glassMoved=false;
        std::vector<GpuVertex> upload;
        uint32_t first=0xffffffffu;
        const auto flush=[&] {
            if(upload.empty())return;
            const UINT begin=first*UINT(sizeof(GpuVertex));
            const UINT bytes=UINT(upload.size()*sizeof(GpuVertex));
            const D3D11_BOX region{begin,0,0,begin+bytes,1,1};
            context_->UpdateSubresource(vertices_.Get(),0,&region,upload.data(),0,0);
            upload.clear();first=0xffffffffu;
        };
        rasterUpdates_.visitChanged(scene,rasterRevision_,[&](const SourceObject& object) {
            if(covered(object))return;
            uint32_t lo=0xffffffffu,hi=0;
            for(uint32_t j=0;j<object.triangleCount;++j) {
                const uint32_t source=object.firstTriangle+j;
                const auto& tri=scene.obj[source];
                const uint32_t entry=rasterUpdates_.slot(source);
                const uint32_t slot=RasterUpdates::offset(entry);
                const V positions[]={tri.a,tri.b,tri.c};
                const V normals[]={tri.n0,tri.n1,tri.n2};
                const V uvs[]={tri.uv0,tri.uv1,tri.uv2};
                const uint32_t receiver=rasterOptics?scene.escargotReceiverIds[source]:0u;
                if(RasterUpdates::transparent(entry)) {
                    flush();glassMoved=true;
                    auto& target=transparent_[slot];
                    for(unsigned k=0;k<3;++k) {
                        d3d11::put(target.v[k],positions[k],normals[k],uvs[k].x,uvs[k].y,tri.mat);
                        target.v[k].primitiveId=0;target.v[k].receiverId=receiver;
                    }
                    target.center=(tri.a+tri.b+tri.c)/3.f;
                } else {
                    if(first==0xffffffffu)first=slot;
                    else if(uint64_t(first)+upload.size()!=slot) {flush();first=slot;}
                    for(unsigned k=0;k<3;++k) {
                        GpuVertex v{};d3d11::put(v,positions[k],normals[k],uvs[k].x,uvs[k].y,tri.mat);
                        v.primitiveId=0;v.receiverId=receiver;upload.push_back(v);
                    }
                    lo=std::min(lo,slot);hi=std::max(hi,slot+3u);
                }
            }
            // Conservative bounds may grow until a full rebuild. They never
            // discard the newly moved geometry during frustum culling.
            if(lo!=0xffffffffu) {
                auto it=std::lower_bound(chunks_.begin(),chunks_.end(),lo,
                    [](const DrawChunk& c,uint32_t v){return uint64_t(c.first)+c.count<=v;});
                for(;it!=chunks_.end() && it->first<hi;++it) {
                    it->mn={std::min(it->mn.x,object.mn.x),std::min(it->mn.y,object.mn.y),std::min(it->mn.z,object.mn.z)};
                    it->mx={std::max(it->mx.x,object.mx.x),std::max(it->mx.y,object.mx.y),std::max(it->mx.z,object.mx.z)};
                }
            }
        });
        flush();
        if(glassMoved) {
            transparentSort_.build(transparent_);transparentUploaded_=false;lastTransparentOrder_.clear();
        }
        expCacheValid_=false;expCompactValid_=false;lt2Catalogue_.reset();
        genesis010Visibility_.invalidateGeometry();
        rasterRevision_=scene.gpuGeometryRevision;sceneRevision_=scene.gpuCacheRevision;
        return true;
    }

    size_t rasterVertexLimit() const {
        constexpr size_t base=MeshBuilder::defaultVertexLimit;
        constexpr size_t ceiling=24000000u;
        // Raise the limit only when both the OS and DXGI report headroom.
        // Leave room for vector growth, staging and other GPU resources.
        MEMORYSTATUSEX memory{};memory.dwLength=sizeof(memory);
        ComPtr<IDXGIDevice> gpu;ComPtr<IDXGIAdapter> adapter;ComPtr<IDXGIAdapter3> budget;
        DXGI_QUERY_VIDEO_MEMORY_INFO info{};
        if(!GlobalMemoryStatusEx(&memory)||!device_||FAILED(device_.As(&gpu))||
           FAILED(gpu->GetAdapter(&adapter))||FAILED(adapter.As(&budget))||
           FAILED(budget->QueryVideoMemoryInfo(0,DXGI_MEMORY_SEGMENT_GROUP_LOCAL,&info))||
           info.Budget<=info.CurrentUsage)return base;
        constexpr uint64_t bytesPerVertex=(sizeof(TransparentTriangle)+2u)/3u;
        const uint64_t cpuAvailable=std::min(memory.ullAvailPhys,memory.ullAvailPageFile);
        const uint64_t gpuAvailable=info.Budget-info.CurrentUsage;
        const uint64_t byCpu=cpuAvailable/(4u*bytesPerVertex);
        const uint64_t byGpu=gpuAvailable/(2u*bytesPerVertex);
        return size_t(std::max<uint64_t>(base,std::min<uint64_t>(ceiling,std::min(byCpu,byGpu))));
    }
    // Rigid optical objects keep their geometry buffers. Plane IDs can still
    // change when coplanar groups split or merge, including on stationary
    // transparent triangles. Retag only the old and new optical members.
    void refreshOpticalMetadata(const Scene& scene) {
        if(opticalRevision_==scene.gpuParametersRevision)return;
        // The planar runtime is consumed by LumaTrace only. Raster motion
        // must not rebuild its index when an optical plane moves.
        if(lumaTraceGeometryEnabled_)zRuntime_.build(scene);
        if(lumaTraceGeometryEnabled_ && ltObjectUpdates_ &&
           ltOpticalIndex_.size()==scene.obj.size()) {
            for(const auto index:ltOpticalTriangles_)ltOpticalIndex_[index]=0xffffffffu;
            ltNextOpticalTriangles_.clear();
            for(size_t p=0;p<scene.opticalPlanes.size();++p)
                for(const auto index:scene.opticalPlanes[p].triangles)
                    if(index<ltOpticalIndex_.size()) {
                        ltOpticalIndex_[index]=uint32_t(p);
                        ltNextOpticalTriangles_.push_back(index);
                    }
            const auto retag=[&](uint32_t index) {
                const uint32_t slot=ltTransparentIndex_[index];
                if(slot==0xffffffffu || slot>=transparent_.size())return;
                const uint32_t plane=ltOpticalIndex_[index];
                const uint32_t tag=plane==0xffffffffu?zreflect::noOptical:zreflect::opticalTag|plane;
                for(auto& vertex:transparent_[slot].v)
                    if(vertex.primitiveId!=tag) {
                        vertex.primitiveId=tag;transparentUploaded_=false;
                    }
            };
            for(const auto index:ltOpticalTriangles_)retag(index);
            for(const auto index:ltNextOpticalTriangles_)retag(index);
            ltOpticalTriangles_.swap(ltNextOpticalTriangles_);
        }
        opticalRevision_=scene.gpuParametersRevision;
    }

    bool ensureScene(const Scene& scene,std::wstring& error,const LumaTraceBvh4* lumaBvh,const LumaTraceBvh4* opticalBvh=nullptr,bool rasterOptics=false) {
        cse::warp::profile::Scope profileScope(cse::warp::profile::Stage::DxScene);
        const bool lumaTrace=lumaBvh!=nullptr;
        const LumaTraceBvh4* queryBvh=lumaBvh?lumaBvh:opticalBvh;
        if(scene.mat.empty()||scene.mat.size()>256u){
            error=L"DirectX 11 : nombre de matériaux hors limite (1 à 256).";return false;
        }
        const char* disableInstancing=std::getenv("M3D_V17_DISABLE_GPU_INSTANCING");
        const bool useInstancing=!lumaTrace && !rasterOptics &&
            !(disableInstancing && std::strcmp(disableInstancing,"1")==0);
        const char* disableBoxes=std::getenv("M3D_V17_DISABLE_BOX_INSTANCING");
        const char* disableEllipses=std::getenv("M3D_V17_DISABLE_ELLIPSE_INSTANCING");
        const bool useBoxInstancing=useInstancing &&
            !(disableBoxes && std::strcmp(disableBoxes,"1")==0);
        const bool useEllipseInstancing=useInstancing &&
            !(disableEllipses && std::strcmp(disableEllipses,"1")==0);
        const char* disableFoliage=std::getenv("M3D_V17_DISABLE_FOLIAGE_INSTANCING");
        const bool useFoliageInstancing=useInstancing &&
            !(disableFoliage && std::strcmp(disableFoliage,"1")==0);
        const char* staticPrepEnv=std::getenv("M3D_V17_STATIC_GEOMETRY_PREP");
        const bool requestNru=nru013::enabled()&&!lumaTrace;
        // LT keeps a stable, non-indexed world stream for ray primitive IDs.
        const char* ltOption=std::getenv("CSE_WARP_LT_INSTANCING");
        const bool ltFastRequested=lumaTrace && !(ltOption && std::strcmp(ltOption,"0")==0);
        const bool requestedStatic=!ltFastRequested&&staticPrepEnv&&std::strcmp(staticPrepEnv,"1")==0;
        const char* splitOpt=std::getenv("M3D_V17_ZMEMORY_VERTEX_SPLIT");
        const int splitOptOverride=cse::warp::optical::currentOptions().memorySplit;
        const bool wantSplit=!ltFastRequested&&lumaTrace&&splitVs_&&splitLayout_&&(splitOptOverride>=0 ? splitOptOverride!=0 : (!splitOpt||std::strcmp(splitOpt,"0")!=0));
        const char* textureOpt=std::getenv("M3D_V17_ZMEMORY_TEXTURES");
        const int textureOptOverride=cse::warp::optical::currentOptions().memoryTextures;
        const bool compactTextures=lumaTrace&&(textureOptOverride>=0 ? textureOptOverride!=0 : (!textureOpt||std::strcmp(textureOpt,"0")!=0));
        const bool dedupTextures=compactTextures&&m3d::zm006::enabled("CSE_WARP_ZMEMORY006_TEXTURES");
        const bool sameSettings=boxInstancingEnabled_==useBoxInstancing &&
            ellipseInstancingEnabled_==useEllipseInstancing && foliageInstancingEnabled_==useFoliageInstancing &&
            requestedStaticGeometry_==requestedStatic && nruRequested_==requestNru &&
            splitRequested_==wantSplit && zMemoryTexturesCompact_==compactTextures &&
            zMemory006Dedup_==dedupTextures && !lumaTrace && !rasterOptics;
        if(ltFastRequested && pending_.empty()){
            cse::warp::profile::Scope timing(cse::warp::profile::Stage::DxSceneMotion);
            if(updateLumaTraceObjects(scene,requestedStatic,wantSplit,compactTextures,dedupTextures))return true;
        }
        if(!lumaTrace && !requestNru && !requestedStatic && pending_.empty() &&
           requestedStaticGeometry_==requestedStatic && nruRequested_==requestNru &&
           splitRequested_==wantSplit && zMemoryTexturesCompact_==compactTextures &&
           zMemory006Dedup_==dedupTextures && !lumaTraceGeometryEnabled_ &&
           updateRasterObjects(scene,rasterOptics))return true;
        if(!rasterUpdates_.active() && sameSettings && objectCount_==scene.obj.size() && pending_.empty() &&
           updateV18Boxes(scene))return true;
        if(!rasterUpdates_.active() && sameSettings && genericTransforms_ && sceneIdentity_==scene.gpuCacheIdentity &&
           sceneKey_==scene.obj.data() && objectCount_==scene.obj.size() && pending_.empty() &&
           scene.gpuCacheRevision-sceneRevision_==scene.gpuGeometryRevision-generic_.revision){
            if(generic_.update(scene,[&](uint32_t slot,const InstanceTransform& transform){
                const UINT first=slot*UINT(sizeof(InstanceTransform));
                const D3D11_BOX region{first,0,0,first+UINT(sizeof(InstanceTransform)),1,1};
                context_->UpdateSubresource(genericTransforms_.Get(),0,&region,&transform,0,0);
            })){
                sceneRevision_=scene.gpuCacheRevision;return true;
            }
        }

        if(sceneKey_==scene.obj.data()&&objectCount_==scene.obj.size()&&
           (vertices_||boxInstances_||ellipseInstances_||genericTransforms_) &&
           boxInstancingEnabled_==useBoxInstancing &&
           ellipseInstancingEnabled_==useEllipseInstancing &&
           foliageInstancingEnabled_==useFoliageInstancing &&
           requestedStaticGeometry_==requestedStatic && nruRequested_==requestNru &&
           splitRequested_==wantSplit &&
           zMemoryTexturesCompact_==compactTextures && zMemory006Dedup_==dedupTextures &&
           lumaTraceGeometryEnabled_==lumaTrace && ltFastMode_==ltFastRequested &&
           escargotReceiverGeometryEnabled_==rasterOptics &&
           sceneIdentity_==scene.gpuCacheIdentity &&
           sceneRevision_==scene.gpuCacheRevision)return true;
        if(!pending_.empty()){
            error=L"Vider les lectures différées avant de reconstruire les ressources de scène.";
            return false;
        }
        cse::warp::profile::Scope buildTiming(cse::warp::profile::Stage::DxSceneBuild);
        // Cache identity and revision are authoritative only after a fully
        // successful build. Keep immutable colour arrays on same-scene backend
        // switches, even when LT uses a different compact normal/rough layout.
        const bool sameScene=scene_resource_policy::sameImmutableScene(
            {sceneKey_,objectCount_,sceneIdentity_,sceneRevision_},
            {scene.obj.data(),scene.obj.size(),scene.gpuCacheIdentity,scene.gpuCacheRevision});
        const char* disableReuse=std::getenv("M3D_V17_DISABLE_TEXTURE_REUSE");
        const auto reuse=scene_resource_policy::textureReuse(sameScene,albedo_&&normal_&&roughness_,
            disableReuse&&std::strcmp(disableReuse,"1")==0,zMemoryTexturesCompact_,compactTextures);
        const bool reuseColor=reuse.color,reuseAllTextures=reuse.all&&zMemory006Dedup_==dedupTextures;
        m3d::dx11::StartupTimer rebuildTiming("scene_rebuild");
        if(m3d::dx11::startupProfile())std::fprintf(stderr,"[WARP startup] textures color=%s all=%s\n",reuseColor?"reuse":"rebuild",reuseAllTextures?"reuse":"rebuild");
        // Invalidate before any destructive operation: failed rebuild cannot
        // advertise the previous geometry or a partially uploaded texture set.
        sceneKey_=nullptr;sceneIdentity_=sceneRevision_=0;objectCount_=0;
        // Drop context-owned references before allocating replacement geometry,
        // atlases and textures. No Flush or GPU wait: queued work retains its
        // own resources until the driver can release them safely.
        unbindSceneResources();
        genesis010Visibility_.invalidateGeometry();
        vertices_.Reset();indexBuffer_.Reset();transparentVertices_.Reset();
        if(!reuseColor)albedo_.Reset();
        splitGeometry_=false;splitRequested_=wantSplit;geometryVertexBytes_=geometryIndexBytes_=0;
        verticesSrv_.Reset();indicesSrv_.Reset();
        if(!reuseColor){preservedAlbedo_.Reset();preservedTextureLayers_.fill(-1);}
        probeSrv_.Reset();probeTexture_.Reset();
        probeNextSrv_.Reset();probeNextTexture_.Reset();
        hasBakedGi_=false;bakedGi_=gibake::Table{};
        lowFrame_=-1;highFrame_=-1; // new scene/revision = reload GI cache
        boxVertices_.Reset();boxInstances_.Reset();boxCompact003_.Reset();boxInstanceCount_=0;
        v18BoxCache_=false;v18Boxes_.clear();v18BoxFirst_.clear();
        ltObjectUpdates_=false;ltMotionLayout_.reset();clearLtInstances();
        generic_.clear();genericVertices_.Reset();genericTransforms_.Reset();
        if(!reuseAllTextures){roughness_.Reset();normal_.Reset();}
        transparent_.clear();transparentSort_={};transparentUploaded_=false;lastTransparentOrder_.clear();vertexCount_=0;indexCount_=0;
        chunks_.clear();boxChunks_.clear();staticHierarchy_.clear();boxHierarchy_.clear();lt2Catalogue_.reset();
        expCacheValid_=false;expCompactValid_=false;expCompactCount_=0;expIndexBuffer_.Reset();expIndexCapacity_=0;std::vector<uint32_t>().swap(expSourceIndices_);std::vector<uint32_t>().swap(expCompactIndices_);
        ellipseInstances_.Reset();
        for(auto& buffer:ellipseVertices_)buffer.Reset();
        ellipseVertexCounts_.fill(0);ellipses_.clear();ellipseInstanceCount_=0;
        foliageInstances_.Reset();
        for(auto& buffer:foliageVertices_)buffer.Reset();
        foliageVertexCounts_.fill(0);foliage_.clear();foliageInstanceCount_=0;
        zMemoryTiming_.invalidate();lumaTraceCompute_.reset();ID3D11ShaderResourceView* noGrid=nullptr;context_->PSSetShaderResources(39,1,&noGrid);zMemoryGrid_=zmemory::LightGridGpu{};rayGeometry_=escargot_gpu::SharedRayGeometry{};escResidentPacket_.clear();escTrace_=escargot_gpu::TraceBatch{};escBuild_=escargot_gpu::PacketBuilder{};objectOptics_=escargot_gpu::RasterOptics{};projectedOptics_.invalidate(); // shaders belong to the device, not the scene
        lumaCpuScene_={};
        if(queryBvh){
            m3d::dx11::StartupTimer timing("lt_cpu_primitive_tables");
            if(!prepareLumaTraceCpuScene(scene,*queryBvh,lumaCpuScene_,error))return false;
            lumaCpuScene_.instanceTraversal=lumaTrace && ltFastRequested;
        }
        const uint32_t lumaTriangleCount=lumaTrace?lumaCpuScene_.triangleCount:0;
        if(lumaTrace)zRuntime_.build(scene);
        std::vector<uint32_t> zTag;
        if(lumaTrace&&!scene.opticalPlanes.empty()){
            zTag.assign(scene.obj.size(),zreflect::noOptical);
            for(size_t i=0;i<scene.opticalPlanes.size()&&i<0x7ffffffeu;++i)
                for(uint32_t t:scene.opticalPlanes[i].triangles)
                    if(t<zTag.size())zTag[t]=zreflect::opticalTag|uint32_t(i);
        }
        rasterUpdates_.reset(scene,!lumaTrace && !requestedStatic && !requestNru && scene.gpuCacheIdentity!=0);
        MeshBuilder mesh;
        if(!lumaTrace)mesh.vertexLimit=rasterVertexLimit();
        std::vector<GpuBoxInstance> boxData;
        // V16 JSON geometry is triangulated for CPU/Compute, but the source
        // builder now retains the exact 12-triangle ranges of unrotated
        // boxes. Skip those triangles only in the raster vertex buffer and
        // submit their identical faces through GPU box instancing instead.
        std::vector<uint8_t> skipSource;
        if((useBoxInstancing && !scene.sourceBoxes.empty()) ||
           (useFoliageInstancing && !scene.sourceFoliage.empty()))
            skipSource.assign(scene.obj.size(),0);
        // The optical instance layout also carries the per-instance receiver
        // ID. Only batches with a uniform ID per instance may be shared.
        const bool genericReady=!lumaTrace&&
            (rasterOptics?(ltInstanceVs_&&ltInstanceLayout_):(genericVs_&&genericLayout_))&&
            generic_.prepare(scene,skipSource,rasterOptics);
        if(genericReady){
            MeshBuilder prototype;
            for(const auto bi:generic_.sourceBatches)for(const auto& t:scene.sourceMeshBatches[bi].prototype)
                prototype.tri(t.a,t.b,t.c,t.n0,t.n1,t.n2,t.uv0.x,t.uv0.y,t.uv1.x,t.uv1.y,t.uv2.x,t.uv2.y,t.mat);
            if(prototype.limitExceeded || prototype.vertices.empty()){error=L"Maillage instancié DX11 trop grand.";return false;}
            D3D11_BUFFER_DESC desc{};desc.Usage=D3D11_USAGE_IMMUTABLE;desc.BindFlags=D3D11_BIND_VERTEX_BUFFER;
            D3D11_SUBRESOURCE_DATA init{};desc.ByteWidth=UINT(prototype.vertices.size()*sizeof(GpuVertex));
            init.pSysMem=prototype.vertices.data();
            if(FAILED(device_->CreateBuffer(&desc,&init,&genericVertices_))){error=L"Allocation des maillages instanciés impossible.";return false;}
            std::vector<LtInstance> opticalInstances;
            if(rasterOptics){
                if(generic_.transforms.size()>UINT_MAX/sizeof(LtInstance)){
                    error=L"Nombre d’instances optiques DX11 trop grand.";return false;
                }
                opticalInstances.resize(generic_.transforms.size());
                for(size_t i=0;i<opticalInstances.size();++i){
                    opticalInstances[i].transform=generic_.transforms[i];
                    opticalInstances[i].receiverId=generic_.receiverIds[i];
                }
            }
            desc.Usage=D3D11_USAGE_DEFAULT;
            desc.ByteWidth=UINT(generic_.transforms.size()*(rasterOptics?sizeof(LtInstance):sizeof(InstanceTransform)));
            init.pSysMem=rasterOptics?static_cast<const void*>(opticalInstances.data()):
                                     static_cast<const void*>(generic_.transforms.data());
            if(FAILED(device_->CreateBuffer(&desc,&init,&genericTransforms_))){error=L"Allocation des transformations instanciées impossible.";return false;}
        }

        if(useBoxInstancing && !scene.sourceBoxes.empty()){
            for(const SourceBox& source:scene.sourceBoxes){
                if(source.triangleCount!=12||source.material>=scene.mat.size()||
                   scene.mat[source.material].transmissionPercent>0||
                   size_t(source.firstTriangle)+12>scene.obj.size())continue;
                bool valid=true;
                for(size_t k=source.firstTriangle;k<size_t(source.firstTriangle)+12;++k){
                    const Obj& o=scene.obj[k];
                    if(o.kind!=Kind::Triangle||o.mat!=source.material||skipSource[k]){
                        valid=false;break;
                    }
                }
                if(!valid)continue;
                GpuBoxInstance box{};
                box.lo[0]=source.mn.x;box.lo[1]=source.mn.y;box.lo[2]=source.mn.z;
                box.hi[0]=source.mx.x;box.hi[1]=source.mx.y;box.hi[2]=source.mx.z;
                box.size[0]=source.mx.x-source.mn.x;
                box.size[1]=source.mx.y-source.mn.y;
                box.size[2]=source.mx.z-source.mn.z;
                box.material=source.material;
                // Two original scene artworks are mapped once to their
                // complete faces, including on GPU-instanced source boxes.
                const std::string& sourceName=scene.mat[source.material].name;
                box.uvMode=(sourceName=="cse_energetik_fresco"||
                            sourceName=="cse_personnage_facade")?2:1;
                boxData.push_back(box);
                for(size_t k=source.firstTriangle;k<size_t(source.firstTriangle)+12;++k)
                    skipSource[k]=1;
            }
        }
        if(useFoliageInstancing && !scene.sourceFoliage.empty()){
            for(const SourceFoliage& source:scene.sourceFoliage){
                const size_t begin=source.firstTriangle,end=begin+source.triangleCount;
                if(!source.triangleCount||end>scene.obj.size()||
                    source.material>=scene.mat.size()||
                    scene.mat[source.material].transmissionPercent>0||
                    source.radii.x<=0||source.radii.y<=0||source.radii.z<=0)continue;
                bool valid=true;
                for(size_t k=begin;k<end;++k){
                    if(skipSource[k]||scene.obj[k].kind!=Kind::Triangle||
                       scene.obj[k].mat!=source.material){valid=false;break;}
                }
                if(!valid)continue;
                GpuEllipseInstance canopy{};
                canopy.center[0]=source.center.x;
                canopy.center[1]=source.center.y;
                canopy.center[2]=source.center.z;
                canopy.radii[0]=source.radii.x;
                canopy.radii[1]=source.radii.y;
                canopy.radii[2]=source.radii.z;
                canopy.material=source.material;
                foliage_.push_back(canopy);
                for(size_t k=begin;k<end;++k)skipSource[k]=1;
            }
        }
        ObjectDrawSpans objectDraws(scene,!lumaTrace);
        for(size_t objectIndex=0;objectIndex<scene.obj.size();++objectIndex){
            objectDraws.before(objectIndex,mesh.vertices.size());
            if(!skipSource.empty() && skipSource[objectIndex])continue;
            const Obj& o=scene.obj[objectIndex];
            const size_t rasterOpaqueBefore=mesh.vertices.size(),rasterGlassBefore=mesh.transparent.size();
            mesh.currentReceiverId=(lumaTrace||rasterOptics)&&scene.escargotReceiverIds.size()==scene.obj.size()?scene.escargotReceiverIds[objectIndex]:0u;
            const uint32_t m=o.mat;
            if(m>=scene.mat.size()){error=L"DirectX 11 : indice de matériau invalide.";return false;}
            const float uvScale=(o.kind==Kind::Box||o.kind==Kind::RoundBox)?uvScaleForMaterial(scene,m):0.f;
            const bool waterSurface=m<scene.mat.size() && (scene.mat[m].waterSurface ||
                (!scene.mat[m].surfaceAuthored && scene.mat[m].name=="cse_pool_water"));
            mesh.transparentMaterial=m<scene.mat.size() && (scene.mat[m].transmissionPercent>0 || waterSurface);
            if(lumaTrace){
                if(o.kind!=Kind::Triangle){
                    error=L"LumaTrace BVH4 : les primitives analytiques ne sont pas encore prises en charge.";
                    return false;
                }
                mesh.currentPrimitiveId=lumaCpuScene_.objectToTriangle[objectIndex];
                if(mesh.transparentMaterial&&!zTag.empty()&&zTag[objectIndex]!=zreflect::noOptical)
                    mesh.currentPrimitiveId=zTag[objectIndex];
            }else mesh.currentPrimitiveId=0;
            if(o.kind==Kind::Triangle)mesh.tri(o.a,o.b,o.c,o.n0,o.n1,o.n2,o.uv0.x,o.uv0.y,o.uv1.x,o.uv1.y,o.uv2.x,o.uv2.y,m);
            else if(o.kind==Kind::Box){
                if(useBoxInstancing && !mesh.transparentMaterial){
                    GpuBoxInstance instance{};
                    instance.lo[0]=o.mn.x;instance.lo[1]=o.mn.y;instance.lo[2]=o.mn.z;
                    instance.hi[0]=o.mx.x;instance.hi[1]=o.mx.y;instance.hi[2]=o.mx.z;
                    instance.uvScale=uvScale;instance.material=m;
                    instance.size[0]=o.mx.x-o.mn.x;
                    instance.size[1]=o.mx.y-o.mn.y;
                    instance.size[2]=o.mx.z-o.mn.z;
                    instance.uvMode=0;
                    boxData.push_back(instance);
                }else mesh.box(o.mn,o.mx,m,uvScale);
            }
            else if(o.kind==Kind::RoundBox)mesh.roundedBox(o.mn,o.mx,o.r,m,uvScale);
            else if(o.kind==Kind::Ellipse){
                if(useEllipseInstancing && !mesh.transparentMaterial
                   && o.b.x>0.f && o.b.y>0.f && o.b.z>0.f){
                    GpuEllipseInstance instance{};
                    instance.center[0]=o.a.x;instance.center[1]=o.a.y;instance.center[2]=o.a.z;
                    instance.radii[0]=o.b.x;instance.radii[1]=o.b.y;instance.radii[2]=o.b.z;
                    instance.material=m;
                    ellipses_.push_back(instance);
                }else mesh.ellipsoid(o.a,o.b,m);
            }
            else if(o.kind==Kind::Capsule)mesh.capsule(o.a,o.b,o.r,m);
            else if(o.kind==Kind::Cone)mesh.frustum(o.a,o.n0,o.len,o.r,o.r1,m);
            mesh.transparentMaterial=false;
            rasterUpdates_.record(objectIndex,rasterOpaqueBefore,rasterGlassBefore,
                                  mesh.vertices.size(),mesh.transparent.size());
            if(mesh.limitExceeded){error=L"Scène trop grande pour DirectX 11 après instanciation (limite de "+
                std::to_wstring(mesh.vertexLimit)+L" sommets développés, selon la mémoire disponible). Essayez Vulkan ou LumaTrace.";return false;}
        }
        if(lumaTrace&&lumaTriangleCount!=mesh.vertices.size()/3){
            error=L"LumaTrace BVH4 : le flux de triangles opaque diverge du tampon GPU.";
            return false;
        }
        const auto objectSpans=objectDraws.finish(mesh.vertices.size());
        // The optional V17 ground is not in Scene::order/BVH; leave it out of
        // LumaTrace's per-triangle radiance lookup while keeping raster output.
        mesh.currentPrimitiveId=lumaTrace?0xffffffffu:0u;mesh.currentReceiverId=0;
        mesh.ground(scene);
        if(mesh.limitExceeded){error=L"Scène trop grande pour DirectX 11 après instanciation (limite de "+
                std::to_wstring(mesh.vertexLimit)+L" sommets développés, selon la mémoire disponible). Essayez Vulkan ou LumaTrace.";return false;}
        if(mesh.vertices.empty()&&mesh.transparent.empty()&&boxData.empty()&&ellipses_.empty()&&foliage_.empty()&&!genericTransforms_){
            error=L"La scène ne contient aucune géométrie affichable par DirectX 11.";return false;
        }
        if(!boxData.empty()){
            // Reuse the exact 12-triangle cube winding and face normals of
            // the existing MeshBuilder. One template is shared by all boxes.
            MeshBuilder templateMesh;
            templateMesh.box({0,0,0},{1,1,1},0,1.f);
            if(templateMesh.vertices.size()!=36){
                error=L"Maillage cube d'instancing incorrect.";return false;
            }
            D3D11_BUFFER_DESC bd{};
            bd.ByteWidth=UINT(templateMesh.vertices.size()*sizeof(GpuVertex));
            bd.Usage=D3D11_USAGE_IMMUTABLE;
            bd.BindFlags=D3D11_BIND_VERTEX_BUFFER;
            D3D11_SUBRESOURCE_DATA init{};init.pSysMem=templateMesh.vertices.data();
            if(FAILED(device_->CreateBuffer(&bd,&init,&boxVertices_))){
                error=L"Allocation de la géométrie cube partagée impossible.";return false;
            }
            v18BoxCache_=!lumaTrace && !rasterOptics && !scene.sourceObjects.empty() &&
                boxData.size()==scene.sourceBoxes.size() && !boxData.empty() &&
                std::all_of(scene.obj.begin(),scene.obj.end(),[](const Obj& o){return o.kind==Kind::Triangle;});
            if(v18BoxCache_){
                bd.Usage=D3D11_USAGE_DEFAULT;
                v18Boxes_=boxData;
                for(const auto& b:scene.sourceBoxes)v18BoxFirst_.push_back(b.firstTriangle);
                v18GroundBounds_=objectGroundBounds(scene);v18BoxRevision_=scene.gpuGeometryRevision;
            }
            bd.ByteWidth=UINT(boxData.size()*sizeof(GpuBoxInstance));
            init.pSysMem=boxData.data();
            if(FAILED(device_->CreateBuffer(&bd,&init,&boxInstances_))){
                error=L"Allocation des instances GPU impossible.";return false;
            }
            boxInstanceCount_=UINT(boxData.size());
            const unsigned geoMode=lumaTrace?lt2::geometry001::mode():0u;
            lt2::geometry001::build(boxChunks_,boxData.size(),(!lumaTrace&&!scene.sourceObjects.empty()) ? size_t(1) : lt2::experimental004::boxBatch(lumaTrace?lt2::experimental004::mask():0u,lt2::geometry001::boxBatch(geoMode)),
                [&](size_t i){DrawChunk c;const auto& box=boxData[i];c.mn={box.lo[0],box.lo[1],box.lo[2]};c.mx={box.hi[0],box.hi[1],box.hi[2]};return c;});
        }
        if(lumaTrace&&(lt25GroupBounds015()||genesis002::enabled()))lt2::experimental004::prepareHierarchy(boxChunks_,boxHierarchy_);
        if(!ellipses_.empty()){
            // Low / medium / high: 8×16, 16×32 and 32×64. Shared meshes are
            // authored once per scene; their UVs match legacy ellipsoids.
            const int ringsLevels[]={8,16,32};
            for(int lod=0;lod<3;++lod){
                const int rings=ringsLevels[lod],slices=rings*2;
                MeshBuilder sphere;
                auto point=[&](int y,int x){
                    const float phi=PI*float(y)/rings,theta=2.f*PI*float(x)/slices;
                    return V{std::sin(phi)*std::cos(theta),std::cos(phi),
                             std::sin(phi)*std::sin(theta)};
                };
                for(int y=0;y<rings;++y)for(int x=0;x<slices;++x){
                    const V p00=point(y,x),p01=point(y,x+1);
                    const V p10=point(y+1,x),p11=point(y+1,x+1);
                    const float u0=2.5f*x/slices,u1=2.5f*(x+1)/slices;
                    const float v0=float(y)/rings,v1=float(y+1)/rings;
                    sphere.tri(p00,p10,p11,p00,p10,p11,u0,v0,u0,v1,u1,v1,0);
                    sphere.tri(p00,p11,p01,p00,p11,p01,u0,v0,u1,v1,u1,v0,0);
                }
                D3D11_BUFFER_DESC bd{};
                bd.ByteWidth=UINT(sphere.vertices.size()*sizeof(GpuVertex));
                bd.Usage=D3D11_USAGE_IMMUTABLE;bd.BindFlags=D3D11_BIND_VERTEX_BUFFER;
                D3D11_SUBRESOURCE_DATA init{};init.pSysMem=sphere.vertices.data();
                if(FAILED(device_->CreateBuffer(&bd,&init,&ellipseVertices_[lod]))){
                    error=L"Allocation des niveaux de détail ellipsoïdes impossible.";return false;
                }
                ellipseVertexCounts_[lod]=UINT(sphere.vertices.size());
            }
            D3D11_BUFFER_DESC bd{};
            bd.ByteWidth=UINT(ellipses_.size()*sizeof(GpuEllipseInstance));
            bd.Usage=D3D11_USAGE_DYNAMIC;bd.BindFlags=D3D11_BIND_VERTEX_BUFFER;
            bd.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
            if(FAILED(device_->CreateBuffer(&bd,nullptr,&ellipseInstances_))){
                error=L"Allocation du buffer dynamique des ellipsoïdes impossible.";return false;
            }
            ellipseInstanceCount_=UINT(ellipses_.size());
        }
        if(!foliage_.empty()){
            const int segmentLevels[]={8,12,18};
            const int ringLevels[]={4,6,9};
            const int leafLevels[]={0,12,36};
            for(int lod=0;lod<3;++lod){
                const auto unit=makeFoliageTemplate(
                    segmentLevels[lod],ringLevels[lod],leafLevels[lod]);
                if(unit.empty()){error=L"Le maillage LOD du feuillage est vide.";return false;}
                D3D11_BUFFER_DESC bd{};
                bd.ByteWidth=UINT(unit.size()*sizeof(GpuVertex));
                bd.Usage=D3D11_USAGE_IMMUTABLE;
                bd.BindFlags=D3D11_BIND_VERTEX_BUFFER;
                D3D11_SUBRESOURCE_DATA init{};init.pSysMem=unit.data();
                if(FAILED(device_->CreateBuffer(&bd,&init,&foliageVertices_[lod]))){
                    error=L"Allocation des maillages LOD du feuillage impossible.";return false;
                }
                foliageVertexCounts_[lod]=UINT(unit.size());
            }
            D3D11_BUFFER_DESC bd{};
            bd.ByteWidth=UINT(foliage_.size()*sizeof(GpuEllipseInstance));
            bd.Usage=D3D11_USAGE_DYNAMIC;
            bd.BindFlags=D3D11_BIND_VERTEX_BUFFER;
            bd.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
            if(FAILED(device_->CreateBuffer(&bd,nullptr,&foliageInstances_))){
                error=L"Allocation des instances de feuillage impossible.";return false;
            }
            foliageInstanceCount_=UINT(foliage_.size());
        }
        const auto prepareStarted=Clock::now();
        auto prepared=requestNru?nru013::prepare(mesh.vertices):static_geometry::prepareStaticMesh(mesh.vertices,requestedStatic);
        const bool useStaticGeometry=prepared.indexedPreparationEnabled;
        requestedStaticGeometry_=requestedStatic;nruRequested_=requestNru;
        geometryPrepareMs_=std::chrono::duration<double,std::milli>(Clock::now()-prepareStarted).count();
        if(!prepared.valid){error=L"Préparation de la géométrie statique DirectX 11 invalide.";return false;}
        staticGeometryPreparationEnabled_=useStaticGeometry;
        sourceVertexCount_=prepared.sourceVertexCount;uniqueVertexCount_=prepared.uniqueVertexCount;
        const auto& geometryVertices=useStaticGeometry?prepared.vertices:mesh.vertices;
        if(!geometryVertices.empty()){
            const unsigned geoMode=lumaTrace?lt2::geometry001::mode():0u;
            const size_t drawIndexCount=useStaticGeometry?prepared.indices.size():geometryVertices.size();
            const auto vertexAt=[&](size_t i)->const GpuVertex&{
                return useStaticGeometry?prepared.vertices[prepared.indices[i]]:geometryVertices[i];
            };
            size_t triangleBatch=lt2::experimental004::triangleBatch(lumaTrace?lt2::experimental004::mask():0u,lt2::geometry001::triangleBatch(geoMode));
            const char* fine013=std::getenv("CSE_WARP_LT25_FINE_013");
            // No primitive reorder. Cap extra catalogue size; never force a larger batch.
            if(lumaTrace&&fine013&&std::strcmp(fine013,"1")==0&&drawIndexCount<=32u*3u*240000u)
                triangleBatch=std::min(triangleBatch,size_t(32));
            if(lumaTrace&&genesis002::enabled())triangleBatch=genesis002::batch(triangleBatch,drawIndexCount);
            // V18 uses authored object bounds for opaque raster submission.
            // Keep generated ground in ordinary chunks and leave LT's
            // triangle-indexed traversal and experimental paths unchanged.
            size_t firstFallback=0;
            for(const auto& span:objectSpans) {
                DrawChunk c{};c.first=span.first;c.count=span.count;
                c.mn=span.mn;c.mx=span.mx;chunks_.push_back(c);
                firstFallback=size_t(span.first)+span.count;
            }
            if(firstFallback<drawIndexCount) {
                std::vector<DrawChunk> fallback;
                lt2::geometry001::build(fallback,drawIndexCount-firstFallback,3u*triangleBatch,
                    [&](size_t i){DrawChunk c;const auto& v=vertexAt(firstFallback+i);
                        c.mn={v.p[0],v.p[1],v.p[2]};c.mx=c.mn;return c;});
                for(auto& c:fallback){c.first+=UINT(firstFallback);chunks_.push_back(c);}
            }
            if(lumaTrace&&(lt25GroupBounds015()||genesis002::enabled()||genesis010::envMode()>=4))lt2::experimental004::prepareHierarchy(chunks_,staticHierarchy_);
            std::vector<GpuVertexLuma> packedLumaVertices;
            std::vector<uint32_t> splitWords;
            const void* geometryData=geometryVertices.data();
            size_t geometryStride=sizeof(GpuVertex);
            if(wantSplit&&zmemory::validSplitCount(geometryVertices.size())){
                bool fits=true;for(const auto& v:geometryVertices)if(!zmemory::canPack(v.material,v.receiverId)){fits=false;break;}
                if(fits){
                    try{
                        const size_t count=geometryVertices.size();splitWords.resize(count*8u);
                        for(size_t i=0;i<count;++i){const auto& v=geometryVertices[i];
                            if(!zmemory::writeSplitVertex(splitWords,count,i,v.p,packLumaNormal(v.n),v.uv,v.material,v.primitiveId,v.receiverId)){fits=false;break;}}
                    }catch(const std::bad_alloc&){fits=false;}catch(const std::length_error&){fits=false;}
                    if(fits){splitGeometry_=true;geometryData=splitWords.data();geometryStride=32u;}
                    else std::vector<uint32_t>().swap(splitWords);
                }
            }
            if(lumaTrace&&!splitGeometry_){
                packedLumaVertices.resize(geometryVertices.size());
                for(size_t i=0;i<geometryVertices.size();++i){
                    const GpuVertex& source=geometryVertices[i];GpuVertexLuma& packed=packedLumaVertices[i];
                    std::copy(std::begin(source.p),std::end(source.p),std::begin(packed.p));
                    packed.normalPacked=packLumaNormal(source.n);
                    std::copy(std::begin(source.uv),std::end(source.uv),std::begin(packed.uv));
                    packed.material=source.material;packed.primitiveId=source.primitiveId;packed.receiverId=source.receiverId;
                }
                geometryData=packedLumaVertices.data();geometryStride=sizeof(GpuVertexLuma);
            }
            const size_t geometryBytes=geometryVertices.size()*geometryStride;
            geometryVertexBytes_=geometryBytes;
            geometryIndexBytes_=useStaticGeometry?prepared.indices.size()*sizeof(uint32_t):0u;
            const auto geometryUploadStarted=Clock::now();
        if(geometryBytes>UINT_MAX || geometryIndexBytes_>UINT_MAX){
            error=L"Géométrie GPU trop volumineuse pour un tampon DirectX 11.";
            return false;
        }
        D3D11_BUFFER_DESC bd{};
        bd.ByteWidth=UINT(geometryBytes);
        bd.Usage=(ltFastRequested || rasterUpdates_.active())?D3D11_USAGE_DEFAULT:D3D11_USAGE_IMMUTABLE;
        bd.BindFlags=D3D11_BIND_VERTEX_BUFFER|(lumaTrace?D3D11_BIND_SHADER_RESOURCE:0u);
        bd.MiscFlags=lumaTrace?D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS:0u;
        bd.StructureByteStride=0u;
        D3D11_SUBRESOURCE_DATA init{};init.pSysMem=geometryData;
        const HRESULT geometryResult=device_->CreateBuffer(&bd,&init,&vertices_);
        if(FAILED(geometryResult)){
            error=L"Allocation de la géométrie GPU impossible ("+
                std::to_wstring((geometryBytes+1048575u)/1048576u)+
                L" Mio demandés, HRESULT "+
                std::to_wstring(uint32_t(geometryResult))+L").";
            return false;
        }
        vertexCount_=UINT(geometryVertices.size());indexCount_=useStaticGeometry?UINT(prepared.indices.size()):0u;
        if(useStaticGeometry){
            D3D11_BUFFER_DESC indexDesc{};indexDesc.ByteWidth=UINT(prepared.indices.size()*sizeof(uint32_t));
            indexDesc.Usage=D3D11_USAGE_IMMUTABLE;indexDesc.BindFlags=D3D11_BIND_INDEX_BUFFER | (lumaTrace?D3D11_BIND_SHADER_RESOURCE:0u);
            D3D11_SUBRESOURCE_DATA indexInit{};indexInit.pSysMem=prepared.indices.data();
            const HRESULT indexResult=device_->CreateBuffer(&indexDesc,&indexInit,&indexBuffer_);
            if(FAILED(indexResult)){error=L"Allocation du tampon d’indices DirectX 11 impossible.";return false;}
            if(lumaTrace&&(lt2::experimental004::mask()&16u)&&prepared.indices.size()<=16u*1024u*1024u){try{expSourceIndices_=prepared.indices;}catch(const std::bad_alloc&){expSourceIndices_.clear();}}
            if(lumaTrace){
                D3D11_SHADER_RESOURCE_VIEW_DESC view{};
                view.Format=DXGI_FORMAT_R32_UINT;
                view.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;
                view.Buffer.NumElements=indexCount_;
                if(FAILED(device_->CreateShaderResourceView(indexBuffer_.Get(),&view,&indicesSrv_))){
                    error=L"Lecture des indices de géométrie impossible pour LumaTrace.";
                    return false;
                }
            }
        }
        geometryUploadMs_=std::chrono::duration<double,std::milli>(Clock::now()-geometryUploadStarted).count();
        if(lumaTrace){
            D3D11_SHADER_RESOURCE_VIEW_DESC sv{};
            sv.Format=DXGI_FORMAT_R32_TYPELESS;
            sv.ViewDimension=D3D11_SRV_DIMENSION_BUFFEREX;
            sv.BufferEx.FirstElement=0;
            sv.BufferEx.NumElements=UINT(geometryBytes/sizeof(uint32_t));
            sv.BufferEx.Flags=D3D11_BUFFEREX_SRV_FLAG_RAW;
            if(FAILED(device_->CreateShaderResourceView(vertices_.Get(),&sv,&verticesSrv_))){
                error=L"Vue brute compute de la géométrie impossible.";
                return false;
            }
        }}
        if(!mesh.transparent.empty()){D3D11_BUFFER_DESC bd{};bd.ByteWidth=UINT(mesh.transparent.size()*3*sizeof(GpuVertex));bd.Usage=D3D11_USAGE_DYNAMIC;bd.BindFlags=D3D11_BIND_VERTEX_BUFFER;bd.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;if(FAILED(device_->CreateBuffer(&bd,nullptr,&transparentVertices_))){error=L"Allocation du tampon des surfaces transparentes impossible.";return false;}}
        transparent_=std::move(mesh.transparent);
        transparentSort_.build(transparent_);
        // Array layers can have different source sizes. Match each mip by
        // texel dimensions instead of applying the array's level index to
        // every source, which blurred smaller protected paintings one level early.
        const auto sourceMipFor=[](const auto& chain,UINT target){
            size_t index=0;
            while(index+1<chain.size()&&chain[index+1].size>=target)++index;
            return index;
        };
        // Material textures arrive at different sizes (256..2048), but D3D11
        if(!reuseAllTextures){
        m3d::dx11::StartupTimer textureTiming("pbr_texture_prepare_upload");
        // Texture2DArray allocates EVERY slice at the largest width/height.
        // For 136 materials one 2048px mural used to balloon the three GPU
        // arrays + CPU upload buffers to more than 12 GiB, starving 8 GiB PCs.
        UINT texSize=512;
        for(const Material& material:scene.mat){
            if(!material.colorMip.empty())
                texSize=std::max(texSize,material.colorMip.front().size);
            else if(!material.mip.empty())
                texSize=std::max(texSize,material.mip.front().size);
        }
        if(scene.mat.empty()||scene.mat.size()>256u){error=L"ZMemory: invalid raster material count";return false;}
        const UINT matCount=UINT(scene.mat.size());
        if(matCount>64u){
            // 512 MiB maximum for the *combined* albedo (4 B), normal (4 B)
            // and roughness (1 B) arrays including mipmaps; mirrored staging
            // memory is also bounded. Do not modify GLB triangles, UVs or
            // the original 2048px CPU/scene textures.
            constexpr uint64_t kMaxGpuTextureArrayBytes=512ull*1024ull*1024ull;
            const auto arrayBytes=[matCount](UINT side)->uint64_t {
                uint64_t pixels=0;
                for(UINT level=side;level>0;level>>=1)
                    pixels+=uint64_t(level)*uint64_t(level);
                return pixels*uint64_t(matCount)*9ull;
            };
            while(texSize>256u && arrayBytes(texSize)>kMaxGpuTextureArrayBytes)
                texSize>>=1;
        }
        UINT mipLevels=1;for(UINT size=texSize;size>1;size>>=1)++mipLevels;
        // Compact the normal/roughness arrays without changing any texel,
        // mip dimension, albedo layer or existing scene resolution budget.
        // Signed roughness layer+1 retains the original authored-map flag.
        normalLayers_.fill(0);roughnessLayers_.fill(-1);
        const bool defaultRough=compactTextures&&std::any_of(scene.mat.begin(),scene.mat.end(),[](const auto& m){return m.roughnessMip.empty();});
        UINT normalCount=compactTextures?0u:matCount,roughCount=compactTextures?(defaultRough?1u:0u):matCount;
        std::vector<uint32_t> normalRep(matCount),roughRep(matCount);
        for(UINT m=0;m<matCount;++m)normalRep[m]=roughRep[m]=m;
        if(dedupTextures){
            normalRep=m3d::zm006::representatives(scene.mat,[](const auto& m)->const auto&{return m.normalMip;});
            roughRep=m3d::zm006::representatives(scene.mat,[](const auto& m)->const auto&{return m.roughnessMip;});
        }
        for(UINT m=0;m<matCount;++m){
            if(compactTextures){
                if(!scene.mat[m].normalMip.empty())normalLayers_[m]=normalRep[m]==m?int32_t(++normalCount):normalLayers_[normalRep[m]];
                if(!scene.mat[m].roughnessMip.empty())roughnessLayers_[m]=roughRep[m]==m?int32_t(++roughCount):roughnessLayers_[roughRep[m]];
            }else{
                normalLayers_[m]=scene.mat[m].normalMip.empty()?0:int32_t(m+1u);
                roughnessLayers_[m]=scene.mat[m].roughnessMip.empty()?-int32_t(m+1u):int32_t(m+1u);
            }
        }
        const bool defaultNormal=normalCount==0u;normalCount=std::max(1u,normalCount);
        uint64_t mipTexels=0;for(UINT level=0;level<mipLevels;++level){const uint64_t side=std::max(1u,texSize>>level);mipTexels+=side*side;}
        zMemoryTextureBytes_=mipTexels*(uint64_t(matCount)*4u+uint64_t(normalCount)*4u+roughCount);
        zMemoryTextureBaselineBytes_=mipTexels*uint64_t(matCount)*9u;
        zMemoryNormalLayers_=normalCount;zMemoryRoughnessLayers_=roughCount;zMemoryTexturesCompact_=compactTextures;zMemory006Dedup_=dedupTextures;
        if(dedupTextures)std::fprintf(stderr,"[Z MEMORY 006] exact texture dedup: normal layers=%u roughness layers=%u bytes=%llu\n",normalCount,roughCount,static_cast<unsigned long long>(zMemoryTextureBytes_));
        std::vector<std::vector<uint32_t>> mipRgba(size_t(matCount)*mipLevels);
        std::vector<std::vector<uint32_t>> mipNormal(size_t(normalCount)*mipLevels);
        std::vector<std::vector<uint8_t>> mipRoughness(size_t(roughCount)*mipLevels);
        std::vector<D3D11_SUBRESOURCE_DATA> sub(size_t(matCount)*mipLevels),normalSub(size_t(normalCount)*mipLevels),roughSub(size_t(roughCount)*mipLevels);
        for(UINT level=0;level<mipLevels;++level){
            const UINT size=std::max(1u,texSize>>level);
            if(defaultNormal){auto& v=mipNormal[level];v.assign(size_t(size)*size,0xffff8080u);normalSub[level]={v.data(),size*4,size*size*4};}
            if(defaultRough){auto& v=mipRoughness[level];v.assign(size_t(size)*size,184);roughSub[level]={v.data(),size,size*size};}
        }
        for(UINT m=0;m<matCount;m++)for(UINT level=0;level<mipLevels;level++){
            const UINT targetSize=std::max(1u,texSize>>level);const size_t subIndex=size_t(m)*mipLevels+level;
            auto& color=mipRgba[subIndex];if(!reuseColor)color.resize(size_t(targetSize)*targetSize);
            const int32_t nl=normalLayers_[m],rl=roughnessLayers_[m];
            const size_t normalIndex=!compactTextures?subIndex:(nl>0?size_t(nl-1)*mipLevels+level:0u);
            const size_t roughIndex=!compactTextures?subIndex:(rl>0?size_t(rl-1)*mipLevels+level:0u);
            auto* normal=(!compactTextures||nl>0)&&normalRep[m]==m?&mipNormal[normalIndex]:nullptr;
            auto* rough=(!compactTextures||rl>0)&&roughRep[m]==m?&mipRoughness[roughIndex]:nullptr;
            if(normal)normal->resize(size_t(targetSize)*targetSize,0xffff8080u);
            if(rough)rough->resize(size_t(targetSize)*targetSize,184);
            const Material& material=scene.mat[m];
            if(!reuseColor){
            if(!material.colorMip.empty()){
                const ColorLevel& l=material.colorMip[sourceMipFor(material.colorMip,targetSize)];
                if(l.size&&l.p.size()>=size_t(l.size)*l.size)for(UINT y=0;y<targetSize;y++)for(UINT x=0;x<targetSize;x++){
                    const UINT sx=std::min(l.size-1,UINT(uint64_t(x)*l.size/targetSize)),sy=std::min(l.size-1,UINT(uint64_t(y)*l.size/targetSize));
                    const uint32_t c=l.p[size_t(sy)*l.size+sx];const uint32_t r=(c>>16)&255,g=(c>>8)&255,b=c&255;
                    color[size_t(y)*targetSize+x]=0xff000000u|(b<<16)|(g<<8)|r;
                }
            }else if(!material.mip.empty()){
                const Level& l=material.mip[sourceMipFor(material.mip,targetSize)];
                if(l.size&&l.p.size()>=size_t(l.size)*l.size)for(UINT y=0;y<targetSize;y++)for(UINT x=0;x<targetSize;x++){
                    const UINT sx=std::min(l.size-1,UINT(uint64_t(x)*l.size/targetSize)),sy=std::min(l.size-1,UINT(uint64_t(y)*l.size/targetSize));
                    const uint16_t c=l.p[size_t(sy)*l.size+sx];const uint32_t r=((c>>11)&31)*255/31,g=((c>>5)&63)*255/63,b=(c&31)*255/31;
                    color[size_t(y)*targetSize+x]=0xff000000u|(b<<16)|(g<<8)|r;
                }
            }else std::fill(color.begin(),color.end(),0xff808080u);
            }
            if(normal&&!material.normalMip.empty()){
                const Level& l=material.normalMip[sourceMipFor(material.normalMip,targetSize)];
                if(l.size&&l.p.size()>=size_t(l.size)*l.size)for(UINT y=0;y<targetSize;y++)for(UINT x=0;x<targetSize;x++){
                    const UINT sx=std::min(l.size-1,UINT(uint64_t(x)*l.size/targetSize)),sy=std::min(l.size-1,UINT(uint64_t(y)*l.size/targetSize));
                    const uint16_t c=l.p[size_t(sy)*l.size+sx];const uint32_t r=((c>>11)&31)*255/31,g=((c>>5)&63)*255/63,b=(c&31)*255/31;
                    (*normal)[size_t(y)*targetSize+x]=0xff000000u|(b<<16)|(g<<8)|r;
                }
            }
            if(rough&&!material.roughnessMip.empty()){
                const Level& l=material.roughnessMip[sourceMipFor(material.roughnessMip,targetSize)];
                if(l.size&&l.p.size()>=size_t(l.size)*l.size)for(UINT y=0;y<targetSize;y++)for(UINT x=0;x<targetSize;x++){
                    const UINT sx=std::min(l.size-1,UINT(uint64_t(x)*l.size/targetSize)),sy=std::min(l.size-1,UINT(uint64_t(y)*l.size/targetSize));
                    (*rough)[size_t(y)*targetSize+x]=uint8_t(((l.p[size_t(sy)*l.size+sx]>>11)&31)*255/31);
                }
            }
            if(!reuseColor){sub[subIndex].pSysMem=color.data();sub[subIndex].SysMemPitch=targetSize*4;sub[subIndex].SysMemSlicePitch=targetSize*targetSize*4;}
            if(normal)normalSub[normalIndex]={normal->data(),targetSize*4,targetSize*targetSize*4};
            if(rough)roughSub[roughIndex]={rough->data(),targetSize,targetSize*targetSize};
        }
        // Cache exact constant-layer metadata from the bytes actually uploaded.
        // Zero = nonconstant/unknown; 1..256 = R8 value + 1.
        lt2ConstantRoughness_.fill(0);
        std::vector<uint16_t> constantCodes(roughCount,0);
        for(UINT layer=0;layer<roughCount;++layer){
            const auto& first=mipRoughness[size_t(layer)*mipLevels];
            if(first.empty())continue;
            const uint8_t value=first.front();
            bool constant=true;
            for(UINT level=0;level<mipLevels&&constant;++level){
                const auto& bytes=mipRoughness[size_t(layer)*mipLevels+level];
                constant=!bytes.empty()&&std::all_of(bytes.begin(),bytes.end(),[value](uint8_t v){return v==value;});
            }
            if(constant)constantCodes[layer]=uint16_t(value)+1u;
        }
        for(UINT m=0;m<matCount;++m){
            const int layer=std::abs(roughnessLayers_[m])-1;
            if(layer>=0&&UINT(layer)<roughCount)lt2ConstantRoughness_[m]=constantCodes[size_t(layer)];
        }
        D3D11_TEXTURE2D_DESC td{};td.Width=texSize;td.Height=texSize;td.MipLevels=mipLevels;td.ArraySize=matCount;td.Format=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;td.SampleDesc.Count=1;td.Usage=D3D11_USAGE_IMMUTABLE;td.BindFlags=D3D11_BIND_SHADER_RESOURCE;ComPtr<ID3D11Texture2D> texture;
        D3D11_SHADER_RESOURCE_VIEW_DESC sv{};sv.Format=td.Format;sv.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE2DARRAY;sv.Texture2DArray.MipLevels=mipLevels;sv.Texture2DArray.ArraySize=matCount;
        if(!reuseColor){
            if(FAILED(device_->CreateTexture2D(&td,sub.data(),&texture))){error=L"Chargement des textures dans DirectX 11 impossible.";return false;}
            if(FAILED(device_->CreateShaderResourceView(texture.Get(),&sv,&albedo_))){error=L"Création de la table de textures DirectX 11 impossible.";return false;}
        }
        td.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
        // SRV format must match the typed normal-map resource. Keeping the
        // previous albedo SRGB view description causes E_INVALIDARG on D3D11.
        sv.Format=td.Format;
        td.ArraySize=normalCount;sv.Texture2DArray.ArraySize=normalCount;
        ComPtr<ID3D11Texture2D> normalTexture;
        if(FAILED(device_->CreateTexture2D(&td,normalSub.data(),&normalTexture))){error=L"Chargement des normales dans DirectX 11 impossible.";return false;}
        if(FAILED(device_->CreateShaderResourceView(normalTexture.Get(),&sv,&normal_))){error=L"Création de la table de normales DirectX 11 impossible.";return false;}
        td.ArraySize=roughCount;sv.Texture2DArray.ArraySize=roughCount;
        td.Format=DXGI_FORMAT_R8_UNORM;ComPtr<ID3D11Texture2D> roughTexture;
        if(FAILED(device_->CreateTexture2D(&td,roughSub.data(),&roughTexture))){error=L"Chargement des rugosités dans DirectX 11 impossible.";return false;}
        sv.Format=td.Format;
        if(FAILED(device_->CreateShaderResourceView(roughTexture.Get(),&sv,&roughness_))){error=L"Création de la table de rugosités DirectX 11 impossible.";return false;}
        }
        if(!reuseColor){
        m3d::dx11::StartupTimer artworkTiming("protected_texture_prepare_upload");
        // Keep scene-authored paintings in a small independent texture array.
        // The ordinary atlas can drop to 256px on crowded scenes; this tier
        // preserves requested mural detail without enlarging every material.
        std::vector<uint32_t> preservedIds;
        UINT preservedSize=0;
        for(UINT m=0;m<scene.mat.size()&&m<256;m++){
            const Material& material=scene.mat[m];
            if(!material.preserveTextureDetail)continue;
            if(material.colorMip.empty()||
               material.colorMip.front().size<material.minimumTextureResolution){
                error=L"Protected texture source resolution is unavailable.";return false;
            }
            preservedTextureLayers_[m]=int32_t(preservedIds.size());
            preservedIds.push_back(m);
            preservedSize=std::max(preservedSize,material.colorMip.front().size);
        }
        preservedAlbedo_.Reset();
        if(!preservedIds.empty()){
            if(preservedSize>2048){error=L"Protected texture exceeds 2048px.";return false;}
            uint64_t preservedTexels=0;
            for(UINT level=preservedSize;level>0;level>>=1)
                preservedTexels+=uint64_t(level)*uint64_t(level);
            const uint64_t preservedBytes=preservedTexels*preservedIds.size()*4ull;
            constexpr uint64_t kMaxPreservedAlbedoBytes=256ull*1024ull*1024ull;
            if(preservedBytes>kMaxPreservedAlbedoBytes){
                error=L"Protected textures exceed the 256 MiB GPU budget.";return false;
            }
            UINT preservedMips=1;
            for(UINT level=preservedSize;level>1;level>>=1)++preservedMips;
            std::vector<std::vector<uint32_t>> highPixels(preservedIds.size()*preservedMips);
            std::vector<D3D11_SUBRESOURCE_DATA> highSub(preservedIds.size()*preservedMips);
            for(size_t layer=0;layer<preservedIds.size();layer++){
                const Material& material=scene.mat[preservedIds[layer]];
                for(UINT level=0;level<preservedMips;level++){
                    const UINT targetSize=std::max(1u,preservedSize>>level);
                    const ColorLevel& source=material.colorMip[sourceMipFor(material.colorMip,targetSize)];
                    if(!source.size||source.p.size()<size_t(source.size)*source.size){
                        error=L"Invalid protected texture color mip.";return false;
                    }
                    const size_t atLayer=layer*preservedMips+level;
                    auto& pixels=highPixels[atLayer];
                    pixels.resize(size_t(targetSize)*targetSize);
                    for(UINT y=0;y<targetSize;y++)for(UINT x=0;x<targetSize;x++){
                        const UINT sx=std::min(source.size-1,UINT(uint64_t(x)*source.size/targetSize));
                        const UINT sy=std::min(source.size-1,UINT(uint64_t(y)*source.size/targetSize));
                        const uint32_t color=source.p[size_t(sy)*source.size+sx];
                        const uint32_t r=(color>>16)&255,g=(color>>8)&255,b=color&255;
                        pixels[size_t(y)*targetSize+x]=0xff000000u|(b<<16)|(g<<8)|r;
                    }
                    highSub[atLayer].pSysMem=pixels.data();
                    highSub[atLayer].SysMemPitch=targetSize*4;
                    highSub[atLayer].SysMemSlicePitch=targetSize*targetSize*4;
                }
            }
            D3D11_TEXTURE2D_DESC highDesc{};
            highDesc.Width=preservedSize;highDesc.Height=preservedSize;
            highDesc.MipLevels=preservedMips;highDesc.ArraySize=UINT(preservedIds.size());
            highDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
            highDesc.SampleDesc.Count=1;highDesc.Usage=D3D11_USAGE_IMMUTABLE;
            highDesc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
            ComPtr<ID3D11Texture2D> highTexture;
            if(FAILED(device_->CreateTexture2D(&highDesc,highSub.data(),&highTexture))){
                error=L"Failed to create protected artwork texture array.";return false;
            }
            D3D11_SHADER_RESOURCE_VIEW_DESC highView{};
            highView.Format=highDesc.Format;highView.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
            highView.Texture2DArray.MipLevels=preservedMips;
            highView.Texture2DArray.ArraySize=UINT(preservedIds.size());
            if(FAILED(device_->CreateShaderResourceView(highTexture.Get(),&highView,&preservedAlbedo_))){
                error=L"Failed to create protected artwork shader view.";return false;
            }
            std::clog<<"[CSE WARP D3D11] Protected artwork tier: "<<preservedIds.size()
                     <<" materials, "<<preservedSize<<"x"<<preservedSize
                     <<", "<<preservedBytes/(1024*1024)<<" MiB\n";
        }
        }
        sceneKey_=scene.obj.data();objectCount_=scene.obj.size();
        sceneIdentity_=scene.gpuCacheIdentity;sceneRevision_=scene.gpuCacheRevision;
        ltFastMode_=ltFastRequested;
        if(rasterUpdates_.active()) {
            rasterRevision_=scene.gpuGeometryRevision;rasterLayoutRevision_=scene.gpuGeometryLayoutRevision;
            rasterGroundBounds_=objectGroundBounds(scene);
            rasterReceiverData_=scene.escargotReceiverIds.data();rasterReceiverCount_=scene.escargotReceiverIds.size();
        }
        if(ltFastRequested && !splitGeometry_ && !staticGeometryPreparationEnabled_ && vertices_ &&
           uint64_t(lumaCpuScene_.triangleCount)*3u<=vertexCount_) {
            ltObjectUpdates_=true;
            ltGeometryRevision_=scene.gpuGeometryRevision;
            ltGroundBounds_=objectGroundBounds(scene);
            ltLayoutRevision_=scene.gpuGeometryLayoutRevision;
            ltReceiverData_=scene.escargotReceiverIds.data();
            ltReceiverCount_=scene.escargotReceiverIds.size();
            ltTransparentIndex_.assign(scene.obj.size(),0xffffffffu);
            uint32_t transparentIndex=0;
            for(size_t i=0;i<scene.obj.size();++i)
                if(lumaCpuScene_.objectToTriangle[i]==0xffffffffu)ltTransparentIndex_[i]=transparentIndex++;
            if(transparentIndex!=transparent_.size())ltObjectUpdates_=false;
            ltOpticalIndex_.assign(scene.obj.size(),0xffffffffu);
            ltOpticalTriangles_.clear();ltNextOpticalTriangles_.clear();
            for(size_t p=0;p<scene.opticalPlanes.size();++p)for(const auto index:scene.opticalPlanes[p].triangles) {
                if(index<ltOpticalIndex_.size()) {
                    ltOpticalIndex_[index]=uint32_t(p);ltOpticalTriangles_.push_back(index);
                }
            }
            prepareLtInstances(scene);
        }
        boxInstancingEnabled_=useBoxInstancing;
        ellipseInstancingEnabled_=useEllipseInstancing;
        foliageInstancingEnabled_=useFoliageInstancing;
        lumaTraceGeometryEnabled_=lumaTrace;
        escargotReceiverGeometryEnabled_=rasterOptics;
        opticalRevision_=scene.gpuParametersRevision;
        return true;
    }
    bool ensureTargets(int w,int h,unsigned msaa,std::wstring& error,bool hdr) {
        cse::warp::profile::Scope profileScope(cse::warp::profile::Stage::DxTargets);
        if(w==width_&&h==height_&&target_&&msaaPreference_==msaa&&hdrPreference_==hdr)return true;
        if(!pending_.empty()){
            error=L"Vider les images GPU différées avant de changer de résolution.";
            return false;
        }
        for(auto& slot:readbackSlots_)slot=ReadbackSlot{};
        readbackDepth_=0;nextReadbackSlot_=0;
        width_=w;height_=h;msaaPreference_=msaa;hdrPreference_=hdr;
        target_.Reset();resolve_.Reset();rtv_.Reset();depthTexture_.Reset();dsv_.Reset();
        atmosphereDepthSrv_.Reset();atmosphereResolveRtv_.Reset();
        targetSrv_.Reset();resolveSrv_.Reset();lowTex_.Reset();lowRtv_.Reset();
        lowSrv_.Reset();lowDepth_.Reset();lowDsv_.Reset();
        mergeTex_.Reset();mergeRtv_.Reset();lowW_=0;lowH_=0;
        sampleCount_=1;sampleQuality_=0;
        for(UINT candidate:{8u,4u,2u}){
            if(candidate>msaa)continue;
            UINT levels=0,depthLevels=0,hdrLevels=std::numeric_limits<UINT>::max();
            if(hdr && FAILED(device_->CheckMultisampleQualityLevels(DXGI_FORMAT_R16G16B16A16_FLOAT,candidate,&hdrLevels)))hdrLevels=0;
            if(SUCCEEDED(device_->CheckMultisampleQualityLevels(DXGI_FORMAT_R8G8B8A8_UNORM,candidate,&levels))&&levels>0&&
               SUCCEEDED(device_->CheckMultisampleQualityLevels(DXGI_FORMAT_D24_UNORM_S8_UINT,candidate,&depthLevels))&&depthLevels>0&&hdrLevels>0){
                sampleCount_=candidate;sampleQuality_=std::min(std::min(levels,depthLevels),hdrLevels)-1;break;
            }
        }
        D3D11_TEXTURE2D_DESC td{};td.Width=UINT(w);td.Height=UINT(h);td.MipLevels=1;td.ArraySize=1;td.Format=DXGI_FORMAT_R8G8B8A8_TYPELESS;td.SampleDesc.Count=sampleCount_;td.SampleDesc.Quality=sampleQuality_;td.Usage=D3D11_USAGE_DEFAULT;td.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
        if(FAILED(device_->CreateTexture2D(&td,nullptr,&target_))){error=L"Création de la cible image DirectX 11 impossible.";return false;}
        // The render target must be TYPELESS for an sRGB RTV on D3D11/WARP.
        // A typed UNORM texture with an sRGB view fails E_INVALIDARG.
        D3D11_RENDER_TARGET_VIEW_DESC rtvDesc{};rtvDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;rtvDesc.ViewDimension=sampleCount_>1?D3D11_RTV_DIMENSION_TEXTURE2DMS:D3D11_RTV_DIMENSION_TEXTURE2D;
        if(sampleCount_==1)rtvDesc.Texture2D.MipSlice=0;
        if(FAILED(device_->CreateRenderTargetView(target_.Get(),&rtvDesc,&rtv_))){error=L"Création de la cible sRGB DirectX 11 impossible.";return false;}
        D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
        srvDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        srvDesc.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE2D;
        srvDesc.Texture2D.MipLevels=1;
        if(sampleCount_==1&&FAILED(device_->CreateShaderResourceView(target_.Get(),&srvDesc,&targetSrv_))){
            error=L"SRV couleur HD indisponible.";return false;
        }
        td.SampleDesc.Count=1;td.SampleDesc.Quality=0;td.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_RENDER_TARGET;
        if(FAILED(device_->CreateTexture2D(&td,nullptr,&resolve_))){error=L"Création de la cible de résolution DirectX 11 impossible.";return false;}
        if(FAILED(device_->CreateShaderResourceView(resolve_.Get(),&srvDesc,&resolveSrv_))){
            error=L"SRV résolution MSAA indisponible.";return false;
        }
        D3D11_RENDER_TARGET_VIEW_DESC fogRtv{};fogRtv.Format=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;fogRtv.ViewDimension=D3D11_RTV_DIMENSION_TEXTURE2D;
        if(FAILED(device_->CreateRenderTargetView(resolve_.Get(),&fogRtv,&atmosphereResolveRtv_))){error=L"Z Atmosphere: resolve RTV indisponible.";return false;}
        td.Format=DXGI_FORMAT_R24G8_TYPELESS;td.SampleDesc.Count=sampleCount_;td.SampleDesc.Quality=sampleQuality_;td.BindFlags=D3D11_BIND_DEPTH_STENCIL|D3D11_BIND_SHADER_RESOURCE;
        D3D11_DEPTH_STENCIL_VIEW_DESC dv{};dv.Format=DXGI_FORMAT_D24_UNORM_S8_UINT;dv.ViewDimension=sampleCount_>1?D3D11_DSV_DIMENSION_TEXTURE2DMS:D3D11_DSV_DIMENSION_TEXTURE2D;
        D3D11_SHADER_RESOURCE_VIEW_DESC sv{};sv.Format=DXGI_FORMAT_R24_UNORM_X8_TYPELESS;sv.ViewDimension=sampleCount_>1?D3D11_SRV_DIMENSION_TEXTURE2DMS:D3D11_SRV_DIMENSION_TEXTURE2D;
        if(sampleCount_==1)sv.Texture2D.MipLevels=1;
        if(FAILED(device_->CreateTexture2D(&td,nullptr,&depthTexture_))||FAILED(device_->CreateDepthStencilView(depthTexture_.Get(),&dv,&dsv_))||
           FAILED(device_->CreateShaderResourceView(depthTexture_.Get(),&sv,&atmosphereDepthSrv_))){error=L"Création du tampon de profondeur DirectX 11 impossible.";return false;}
        return true;
    }
    bool ensureZTarget(ZReflectTarget& t,int w,int h,std::wstring& error){
        if(t.rtv&&t.dsv&&t.srv&&t.w==w&&t.h==h)return true;
        ZReflectTarget fresh;
        D3D11_TEXTURE2D_DESC d{};d.Width=UINT(w);d.Height=UINT(h);d.MipLevels=1;d.ArraySize=1;
        d.Format=DXGI_FORMAT_R8G8B8A8_TYPELESS;d.SampleDesc.Count=1;d.Usage=D3D11_USAGE_DEFAULT;
        d.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
        D3D11_RENDER_TARGET_VIEW_DESC r{};r.Format=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;r.ViewDimension=D3D11_RTV_DIMENSION_TEXTURE2D;
        D3D11_SHADER_RESOURCE_VIEW_DESC s{};s.Format=r.Format;s.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE2D;s.Texture2D.MipLevels=1;
        if(FAILED(device_->CreateTexture2D(&d,nullptr,&fresh.tex))||
           FAILED(device_->CreateRenderTargetView(fresh.tex.Get(),&r,&fresh.rtv))||
           FAILED(device_->CreateShaderResourceView(fresh.tex.Get(),&s,&fresh.srv))){
            error=L"Z Reflect: color target allocation failed";return false;}
        d.Format=DXGI_FORMAT_D24_UNORM_S8_UINT;d.BindFlags=D3D11_BIND_DEPTH_STENCIL;
        if(FAILED(device_->CreateTexture2D(&d,nullptr,&fresh.depth))||
           FAILED(device_->CreateDepthStencilView(fresh.depth.Get(),nullptr,&fresh.dsv))){
            error=L"Z Reflect: depth target allocation failed";return false;}
        fresh.w=w;fresh.h=h;t=std::move(fresh);return true;
    }
    bool ensureMultires(int w,int h,std::wstring& error){
        int lw=std::max(1,w/2),lh=std::max(1,h/2);
        if(lowRtv_&&mergeRtv_&&lowW_==lw&&lowH_==lh)return true;
        if(!pending_.empty()){error=L"Vider les images différées avant de changer de mode.";return false;}
        lowTex_.Reset();lowRtv_.Reset();lowSrv_.Reset();lowDepth_.Reset();
        lowDsv_.Reset();mergeTex_.Reset();mergeRtv_.Reset();
        D3D11_TEXTURE2D_DESC td{};td.Width=UINT(lw);td.Height=UINT(lh);
        td.MipLevels=1;td.ArraySize=1;td.Format=DXGI_FORMAT_R8G8B8A8_TYPELESS;
        td.SampleDesc.Count=1;td.Usage=D3D11_USAGE_DEFAULT;
        td.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
        if(FAILED(device_->CreateTexture2D(&td,nullptr,&lowTex_))){
            error=L"Texture basse résolution impossible.";return false;
        }
        D3D11_RENDER_TARGET_VIEW_DESC rd{};
        rd.Format=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        rd.ViewDimension=D3D11_RTV_DIMENSION_TEXTURE2D;
        if(FAILED(device_->CreateRenderTargetView(lowTex_.Get(),&rd,&lowRtv_))){
            error=L"RTV basse résolution impossible.";return false;
        }
        D3D11_SHADER_RESOURCE_VIEW_DESC sd{};
        sd.Format=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        sd.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE2D;
        sd.Texture2D.MipLevels=1;
        if(FAILED(device_->CreateShaderResourceView(lowTex_.Get(),&sd,&lowSrv_))){
            error=L"SRV basse résolution impossible.";return false;
        }
        td.Format=DXGI_FORMAT_D24_UNORM_S8_UINT;td.BindFlags=D3D11_BIND_DEPTH_STENCIL;
        if(FAILED(device_->CreateTexture2D(&td,nullptr,&lowDepth_)) ||
           FAILED(device_->CreateDepthStencilView(lowDepth_.Get(),nullptr,&lowDsv_))){
            error=L"Profondeur basse résolution impossible.";return false;
        }
        td.Width=UINT(w);td.Height=UINT(h);
        td.Format=DXGI_FORMAT_R8G8B8A8_TYPELESS;td.BindFlags=D3D11_BIND_RENDER_TARGET;
        if(FAILED(device_->CreateTexture2D(&td,nullptr,&mergeTex_)) ||
           FAILED(device_->CreateRenderTargetView(mergeTex_.Get(),&rd,&mergeRtv_))){
            error=L"Composition multires impossible.";return false;
        }
        lowW_=lw;lowH_=lh;return true;
    }
    bool ensureAnisotropy(unsigned aniso,std::wstring& error){
        if(sampler_&&samplerAnisotropy_==aniso)return true;
        D3D11_SAMPLER_DESC sd{};
        sd.Filter=aniso>1?D3D11_FILTER_ANISOTROPIC:D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sd.MaxAnisotropy=aniso;
        sd.AddressU=sd.AddressV=sd.AddressW=D3D11_TEXTURE_ADDRESS_WRAP;
        sd.MaxLOD=D3D11_FLOAT32_MAX;
        ComPtr<ID3D11SamplerState> selected;
        if(FAILED(device_->CreateSamplerState(&sd,&selected))){
            error=L"Réglage anisotropique DirectX 11 non disponible.";return false;
        }
        sampler_=std::move(selected);
        samplerAnisotropy_=aniso;
        return true;
    }
    bool ensureSwapchain(HWND hwnd,int w,int h,std::wstring& error){
        if(swapchain_ && hwnd==nativeHwnd_ && w==nativeW_ && h==nativeH_)return true;
        releasePresenter();
        ComPtr<IDXGIDevice> dxgiDevice;
        ComPtr<IDXGIAdapter> adapter;
        ComPtr<IDXGIFactory2> factory;
        if(FAILED(device_.As(&dxgiDevice))||
           FAILED(dxgiDevice->GetAdapter(&adapter))||
           FAILED(adapter->GetParent(IID_PPV_ARGS(&factory)))){
            error=L"DirectX 11 : fabrique DXGI 1.2 indisponible.";return false;
        }
        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Width=UINT(w);desc.Height=UINT(h);
        desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.Stereo=FALSE;desc.SampleDesc.Count=1;
        desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount=2;desc.Scaling=DXGI_SCALING_STRETCH;
        desc.SwapEffect=DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        desc.AlphaMode=DXGI_ALPHA_MODE_IGNORE;
        const char* latencyOpt=std::getenv("CSE_WARP_DXGI_LOW_LATENCY");
        if(latencyOpt && std::strcmp(latencyOpt,"1")==0){
            desc.Flags=DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
            if(SUCCEEDED(factory->CreateSwapChainForHwnd(device_.Get(),hwnd,&desc,nullptr,nullptr,&swapchain_))){
                ComPtr<IDXGISwapChain2> paced;
                if(SUCCEEDED(swapchain_.As(&paced)) && SUCCEEDED(paced->SetMaximumFrameLatency(1)))
                    frameLatencyHandle_=paced->GetFrameLatencyWaitableObject();
            }
            if(!frameLatencyHandle_){swapchain_.Reset();desc.Flags=0;}
        }
        const HRESULT hr=swapchain_?S_OK:factory->CreateSwapChainForHwnd(
            device_.Get(),hwnd,&desc,nullptr,nullptr,&swapchain_);
        if(FAILED(hr)){
            error=L"DirectX 11 : création de la swapchain DXGI impossible.";
            return false;
        }
        factory->MakeWindowAssociation(hwnd,DXGI_MWA_NO_ALT_ENTER);
        nativeHwnd_=hwnd;nativeW_=w;nativeH_=h;
        return true;
    }
    bool ensureReadback(unsigned depth,int w,int h,std::wstring& error){
        if(depth==readbackDepth_ && readbackSlots_[0].staging)return true;
        if(!pending_.empty()){
            error=L"La profondeur de lecture GPU ne peut changer tant que des images sont en attente.";
            return false;
        }
        for(auto& slot:readbackSlots_)slot=ReadbackSlot{};
        nextReadbackSlot_=0;readbackDepth_=0;
        D3D11_TEXTURE2D_DESC td{};
        td.Width=UINT(w);td.Height=UINT(h);td.MipLevels=1;td.ArraySize=1;
        td.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count=1;td.SampleDesc.Quality=0;
        td.Usage=D3D11_USAGE_STAGING;td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        for(unsigned i=0;i<depth;++i){
            auto& slot=readbackSlots_[i];
            if(FAILED(device_->CreateTexture2D(&td,nullptr,&slot.staging))){
                error=L"Impossible de créer les tampons de lecture GPU différée.";
                return false;
            }
            slot.width=w;slot.height=h;
            // Timestamp/disjoint queries are optional on older drivers;
            // rendering and byte-identical readback still work without them.
            D3D11_QUERY_DESC qd{};
            qd.Query=D3D11_QUERY_TIMESTAMP_DISJOINT;
            const bool disjointOk=SUCCEEDED(device_->CreateQuery(&qd,&slot.disjoint));
            qd.Query=D3D11_QUERY_TIMESTAMP;
            const bool timestampsOk=disjointOk &&
                SUCCEEDED(device_->CreateQuery(&qd,&slot.start)) &&
                SUCCEEDED(device_->CreateQuery(&qd,&slot.afterDraw)) &&
                SUCCEEDED(device_->CreateQuery(&qd,&slot.afterCopy));
            slot.queryReady=disjointOk&&timestampsOk;
            if(slot.queryReady){device_->CreateQuery(&qd,&slot.genesisStart);device_->CreateQuery(&qd,&slot.genesisVisible);device_->CreateQuery(&qd,&slot.genesisShaded);for(auto& t:slot.genesisDetail)device_->CreateQuery(&qd,&t);}
        }
        readbackDepth_=depth;
        return true;
    }
    ComPtr<ID3D11Device> device_;ComPtr<ID3D11DeviceContext> context_;
    bool deviceReady_=false,deviceInitializationFailed_=false;
    ComPtr<IDXGISwapChain1> swapchain_;
    HANDLE frameLatencyHandle_=nullptr;
    HWND nativeHwnd_=nullptr;
    int nativeW_=0,nativeH_=0;
    GenericInstances generic_;
    ComPtr<ID3D11Buffer> genericVertices_,genericTransforms_;
    ComPtr<ID3D11VertexShader> genericVs_;
    ComPtr<ID3D11InputLayout> genericLayout_;
    ComPtr<ID3D11VertexShader> vs_,lumaVs_,boxVs_,ellipseVs_,mergeVs_,skyVs_,splitVs_,depthVs_;
    ComPtr<ID3D11PixelShader> ps_,mergePs_,skyPs_,reflectionDepthPs_,r027SpecialPs_;
    ComPtr<ID3D11InputLayout> layout_,lumaLayout_,boxLayout_,ellipseLayout_,splitLayout_,depthLayout_;
    raster_material::PreparedCache materialCache_;
    raster_lights::PackedCache lightPack050_;
    m3d::lt25::UploadMemo<FrameConstants> frameConstantsMemo_;
    m3d::lt25::ConstantRanges<sizeof(FrameConstants)> frameRanges_;
    m3d::lt25::DepthRuns depthRunsStatic_,depthRunsBoxes_;
    ComPtr<ID3D11DeviceContext1> partialConstantsContext_;
    uint64_t lt25RangeCalls_=0,lt25RangeBytes_=0,lt25RangeFullBytes_=0;
    ComPtr<ID3D11Buffer> skyConstants_,constants_,vertices_,transparentVertices_,boxVertices_,boxInstances_,ellipseInstances_,foliageInstances_;
    ComPtr<ID3D11ShaderResourceView> verticesSrv_,indicesSrv_;
    genesis008::Visibility genesis008Visibility_;
    genesis010::Visibility genesis010Visibility_;
    std::vector<genesis010::WorkBlock> genesis011Work_;
    genesis010::Composer genesis010Composer_;
    std::array<ComPtr<ID3D11Buffer>,3> ellipseVertices_;
    std::array<UINT,3> ellipseVertexCounts_{{0,0,0}};
    std::vector<GpuEllipseInstance> ellipses_;
    UINT ellipseInstanceCount_=0;
    std::array<ComPtr<ID3D11Buffer>,3> foliageVertices_;
    std::array<UINT,3> foliageVertexCounts_{{0,0,0}};
    std::vector<GpuEllipseInstance> foliage_;
    UINT foliageInstanceCount_=0;
    ComPtr<ID3D11RasterizerState> raster_,scissorRaster_;ComPtr<ID3D11DepthStencilState> depth_,transparentDepth_,skyDepth_,ltEqualDepth_;ComPtr<ID3D11BlendState> blend_,surfaceMaskBlend_;ComPtr<ID3D11SamplerState> sampler_,probeSampler_;ComPtr<ID3D11ShaderResourceView> albedo_,roughness_,normal_,shadowSrv_,probeSrv_,preservedAlbedo_;ComPtr<ID3D11Texture3D> probeTexture_,probeNextTexture_;
    std::array<int32_t,256> preservedTextureLayers_=[](){
        std::array<int32_t,256> layers{};layers.fill(-1);return layers;
    }();
    ComPtr<ID3D11ShaderResourceView> probeNextSrv_;
    gibake::Table bakedGi_{};bool hasBakedGi_=false;
    uint64_t loadedGiFileRevision_=0;
    int lowFrame_=-1,highFrame_=-1;
    float giHourMix_=0.f;
    V probeOrigin_{},probeInvSpan_{};ComPtr<ID3D11Texture2D> shadowTexture_,shadowEdgeTexture_;ComPtr<ID3D11ShaderResourceView> shadowEdgeSrv_;std::vector<std::array<float,4>> shadowEdgeUploadCache_;int shadowSize_=0,shadowWidth_=0,shadowPackedHeight_=0,shadowR16Support_=-1;bool shadowCompact_=false;float shadowDepthScale_=1.f;uint64_t shadowRevision_=0,shadowImmutableSerial_=0;std::vector<float> shadowUploadCache_;std::vector<TransparentTriangle> transparent_;surface_continuity::TransparentSort transparentSort_;
    ssr::Pass ssrPass_;
    probes::Capture localProbes_;
    surfacefx::Pass surfaceFx_;
    effect_timing::Timer effectTimer_;
    ComPtr<ID3D11PixelShader> ssrMaterialPs_,ssrHybridPs_,ssrDirectPs_,ssrDirectHybridPs_;
    std::string rasterSsrSource_,rasterSsrObjectSource_;
    bool rasterSsrOptimize_=false,rasterSsrLightCull_=false;
    ComPtr<ID3D11Texture2D> target_,resolve_,depthTexture_,lowTex_,lowDepth_,mergeTex_;
    zreflect::RuntimeOptics zRuntime_;
    std::vector<zreflect::ActivePlane> zActive_;
    std::array<ZReflectTarget,2> zTargets_;
    ComPtr<ID3D11Texture2D> escColor_,escMeta_;
    ComPtr<ID3D11ShaderResourceView> escColorSrv_,escMetaSrv_;
    int escW_=0,escH_=0;
    ComPtr<ID3D11Buffer> escPacket_;
    ComPtr<ID3D11ShaderResourceView> escPacketSrv_;
    size_t escPacketCapacity_=0;
    std::vector<float> escResidentPacket_;
    bool zMemory006Dedup_=false;
    std::array<int32_t,256> normalLayers_{},roughnessLayers_{};
    std::array<uint16_t,256> lt2ConstantRoughness_{};
    uint64_t zMemoryTextureBytes_=0,zMemoryTextureBaselineBytes_=0;
    uint32_t zMemoryNormalLayers_=0,zMemoryRoughnessLayers_=0;bool zMemoryTexturesCompact_=false;
    zmemory::NativeTiming zMemoryTiming_;
    zmemory::LightGridGpu zMemoryGrid_;
    escargot_gpu::SharedRayGeometry rayGeometry_;
    escargot_gpu::TraceBatch escTrace_;
    escargot_gpu::RasterOptics objectOptics_;
    escargot_gpu::ProjectedOptics projectedOptics_;
    ComPtr<ID3D11PixelShader> objectPs_;
    std::wstring objectShaderError_;
    escargot_gpu::PacketBuilder escBuild_;
    bool uploadEscargotPacket(const std::vector<float>& data,std::wstring& error,bool reuse=false){
        ID3D11ShaderResourceView* clear=nullptr;context_->PSSetShaderResources(13,1,&clear);
        const size_t count=data.size()/4;
        if(count<2||count>4u*1024u*1024u||data.size()%4){error=L"Invalid Escargot packet";return false;}
        if(reuse&&escPacket_&&escPacketSrv_&&escResidentPacket_.size()==data.size()&&std::memcmp(escResidentPacket_.data(),data.data(),data.size()*sizeof(float))==0)return true;
        escResidentPacket_.clear();
        if(!escPacket_||!escPacketSrv_||count>escPacketCapacity_){
            escPacket_.Reset();escPacketSrv_.Reset();escPacketCapacity_=0;
            size_t capacity=2;while(capacity<count)capacity*=2;
            D3D11_BUFFER_DESC desc{};desc.ByteWidth=UINT(capacity*16);desc.Usage=D3D11_USAGE_DYNAMIC;
            desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;desc.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
            desc.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;desc.StructureByteStride=16;
            if(FAILED(device_->CreateBuffer(&desc,nullptr,escPacket_.GetAddressOf()))){error=L"Escargot packet allocation";return false;}
            D3D11_SHADER_RESOURCE_VIEW_DESC view{};view.Format=DXGI_FORMAT_UNKNOWN;view.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;view.Buffer.NumElements=UINT(capacity);
            if(FAILED(device_->CreateShaderResourceView(escPacket_.Get(),&view,escPacketSrv_.GetAddressOf()))){error=L"Escargot packet SRV";return false;}
            escPacketCapacity_=capacity;
        }
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if(FAILED(context_->Map(escPacket_.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&mapped))){error=L"Escargot packet map";return false;}
        std::memcpy(mapped.pData,data.data(),data.size()*sizeof(float));context_->Unmap(escPacket_.Get(),0);
        if(reuse)escResidentPacket_=data;return true;
    }
    bool uploadEscargot(int w,int h,const EscargotInput& input,std::wstring& error){
        ID3D11ShaderResourceView* clear[2]={nullptr,nullptr};context_->PSSetShaderResources(11,2,clear);
        if(!escColor_||!escMeta_||!escColorSrv_||!escMetaSrv_||escW_!=w||escH_!=h){
            escColor_.Reset();escMeta_.Reset();escColorSrv_.Reset();escMetaSrv_.Reset();
            D3D11_TEXTURE2D_DESC d{};d.Width=UINT(w);d.Height=UINT(h);d.MipLevels=1;d.ArraySize=1;
            d.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;d.SampleDesc.Count=1;d.Usage=D3D11_USAGE_DEFAULT;d.BindFlags=D3D11_BIND_SHADER_RESOURCE;
            if(FAILED(device_->CreateTexture2D(&d,nullptr,escColor_.GetAddressOf()))||
               FAILED(device_->CreateTexture2D(&d,nullptr,escMeta_.GetAddressOf()))||
               FAILED(device_->CreateShaderResourceView(escColor_.Get(),nullptr,escColorSrv_.GetAddressOf()))||
               FAILED(device_->CreateShaderResourceView(escMeta_.Get(),nullptr,escMetaSrv_.GetAddressOf()))){error=L"Escargot texture allocation failed";return false;}
            escW_=w;escH_=h;
        }
        context_->UpdateSubresource(escColor_.Get(),0,nullptr,input.color->data(),UINT(w*16),0);
        context_->UpdateSubresource(escMeta_.Get(),0,nullptr,input.meta->data(),UINT(w*16),0);
        return true;
    }
    ComPtr<ID3D11ShaderResourceView> targetSrv_,resolveSrv_,lowSrv_,atmosphereDepthSrv_;
    ComPtr<ID3D11RenderTargetView> atmosphereResolveRtv_;
    dx11::AtmospherePass atmospherePass_;
    ComPtr<ID3D11RenderTargetView> lowRtv_,mergeRtv_;
    ComPtr<ID3D11DepthStencilView> lowDsv_;
    int lowW_=0,lowH_=0;
    std::array<ReadbackSlot,3> readbackSlots_;
    std::deque<unsigned> pending_;
    unsigned readbackDepth_=0,nextReadbackSlot_=0;
    uint64_t lastSubmissionQualityBits_=defaultQualityBits;
    bool lastSubmissionHybrid_=false,lastSubmissionTone_=false,lastSubmissionBalanced_=false,lastSubmissionMultires_=false;
    float lastSubmissionExposure_=1.f;
    ComPtr<ID3D11RenderTargetView> rtv_;ComPtr<ID3D11DepthStencilView> dsv_;
    bool prepareExperimentalIndices(UINT& count){
        count=0;
        try{
            if(!lt2::experimental004::compactIndices(expSourceIndices_,chunks_,expChunkMask_,expCompactIndices_,16u*1024u*1024u))return false;
        }catch(const std::bad_alloc&){return false;}
        if(expCompactIndices_.empty())return true;
        count=UINT(expCompactIndices_.size());
        if(count>expIndexCapacity_){
            D3D11_BUFFER_DESC desc{};desc.ByteWidth=count*sizeof(uint32_t);desc.Usage=D3D11_USAGE_DYNAMIC;
            desc.BindFlags=D3D11_BIND_INDEX_BUFFER;desc.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
            ComPtr<ID3D11Buffer> buffer;
            if(FAILED(device_->CreateBuffer(&desc,nullptr,&buffer)))return false;
            expIndexBuffer_=std::move(buffer);expIndexCapacity_=count;
        }
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if(FAILED(context_->Map(expIndexBuffer_.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&mapped)))return false;
        std::memcpy(mapped.pData,expCompactIndices_.data(),size_t(count)*sizeof(uint32_t));
        context_->Unmap(expIndexBuffer_.Get(),0);return true;
    }
    static bool lt25GroupBounds015() noexcept {const char* v=std::getenv("CSE_WARP_LT25_GROUP_BOUNDS_015");return v&&std::strcmp(v,"1")==0;}
    ComPtr<ID3D11Buffer> boxCompact003_;
    std::vector<DrawChunk> chunks_,boxChunks_;
    std::vector<lt2::experimental004::HierarchyGroup<DrawChunk>> staticHierarchy_,boxHierarchy_;
    std::vector<uint8_t> expChunkMask_,expBoxMask_;
    std::vector<uint32_t> expSourceIndices_,expCompactIndices_;
    ComPtr<ID3D11Buffer> expIndexBuffer_;
    UINT expIndexCapacity_=0;
    Camera expCacheCamera_{};
    bool expCacheValid_=false,expCompactValid_=false;
    UINT expCompactCount_=0;
    std::shared_ptr<const lt2::Catalogue> lt2Catalogue_;
    std::vector<size_t> lastTransparentOrder_;
    bool transparentUploaded_=false;
    std::vector<uint8_t> dxChunkMask_,dxBoxMask_;
    ComPtr<ID3D11Buffer> indexBuffer_;
    UINT indexCount_=0,boxInstanceCount_=0;
    bool staticGeometryPreparationEnabled_=false,requestedStaticGeometry_=false,nruRequested_=false,splitRequested_=false,splitGeometry_=false;
    double geometryPrepareMs_=0.,geometryUploadMs_=0.;
    size_t sourceVertexCount_=0,uniqueVertexCount_=0;
    uint64_t geometryVertexBytes_=0,geometryIndexBytes_=0;
    unsigned msaaPreference_=0,samplerAnisotropy_=16;
    bool hdrPreference_=false;
    bool boxInstancingEnabled_=false,ellipseInstancingEnabled_=false,foliageInstancingEnabled_=false,lumaTraceGeometryEnabled_=false,escargotReceiverGeometryEnabled_=false;
    ComPtr<ID3D11VertexShader> ltInstanceVs_;
    ComPtr<ID3D11InputLayout> ltInstanceLayout_;
    ComPtr<ID3D11Buffer> ltInstanceVertices_,ltInstanceTransforms_;
    std::vector<LtBatch> ltBatches_;
    std::vector<LtSlot> ltSlots_;
    std::unordered_map<uint32_t,size_t> ltSlotByFirst_;
    std::vector<DrawChunk> ltStaticChunks_;
    std::vector<uint8_t> ltStaticVisibility_,ltSlotVisibility_;
    std::vector<uint32_t> ltOpticalIndex_,ltTransparentIndex_,ltOpticalTriangles_,ltNextOpticalTriangles_;
    const uint32_t* ltReceiverData_=nullptr;
    size_t ltReceiverCount_=0;
    uint64_t ltLayoutRevision_=0;
    size_t ltKnownBatchCount_=0;
    uint64_t opticalRevision_=0;
    LumaTraceMotionLayout ltMotionLayout_;
    RasterUpdates rasterUpdates_;
    uint64_t rasterRevision_=0,rasterLayoutRevision_=0;
    std::array<float,4> rasterGroundBounds_{};
    const uint32_t* rasterReceiverData_=nullptr;
    size_t rasterReceiverCount_=0;
    bool ltObjectUpdates_=false,ltFastMode_=false;
    uint64_t ltGeometryRevision_=0;
    std::array<float,4> ltGroundBounds_{};
    LumaTraceCpuScene lumaCpuScene_;
    lumatrace_gpu::Compute lumaTraceCompute_;
    bool v18BoxCache_=false;
    uint64_t v18BoxRevision_=0;
    std::array<float,4> v18GroundBounds_{};
    std::vector<GpuBoxInstance> v18Boxes_;
    std::vector<uint32_t> v18BoxFirst_;
    const Obj* sceneKey_=nullptr;size_t objectCount_=0;uint64_t sceneIdentity_=0,sceneRevision_=0;UINT vertexCount_=0;UINT sampleCount_=1,sampleQuality_=0;int width_=0,height_=0;
};
}
static std::optional<DirectX11Preview>& rasterThreadStorage(){
    thread_local std::optional<DirectX11Preview> renderer;
    return renderer;
}
static DirectX11Preview& rasterThreadContext(){
    // Only actual rendering creates a context. Release paths never construct it.
    auto& renderer=rasterThreadStorage();
    if(!renderer||renderer->startupFailed())renderer.emplace();
    return *renderer;
}
bool renderDirectX11Preview(const Scene& scene,const ShadowMap& shadows,const Camera& cam,int w,int h,std::vector<uint32_t>& pixels,Stats& stats,std::wstring& error) {
    return rasterThreadContext().render(scene,shadows,cam,w,h,pixels,stats,error);
}
bool renderLumaTracePreview(const Scene& scene,const LumaTraceBvh4& bvh,const ShadowMap& shadows,const Camera& cam,int w,int h,std::vector<uint32_t>& pixels,Stats& stats,std::wstring& error){
    return rasterThreadContext().renderLumaTrace(scene,bvh,shadows,cam,w,h,pixels,stats,error);
}
bool renderLumaTraceEscargotPreview(const Scene& scene,const LumaTraceBvh4& bvh,const ShadowMap& shadows,const Camera& cam,int w,int h,
    const std::vector<float>& color,const std::vector<float>& metadata,std::vector<uint32_t>& pixels,Stats& stats,std::wstring& error){
    if(w<=0||h<=0||w>4096||h>4096||color.size()!=size_t(w)*h*4||metadata.size()!=color.size()||escargotInput){error=L"Invalid Escargot buffers";return false;}
    const EscargotInput input{&color,&metadata,w,h};
    struct Reset {~Reset(){escargotInput=nullptr;}} reset;
    escargotInput=&input;
    return rasterThreadContext().renderLumaTrace(scene,bvh,shadows,cam,w,h,pixels,stats,error);
}
bool renderLumaTraceEscargotGpuPreview(const Scene& scene,const LumaTraceBvh4& bvh,const ShadowMap& shadows,const Camera& cam,int w,int h,
    const std::vector<float>& packet,std::vector<uint32_t>& pixels,Stats& stats,std::wstring& error){
    if(w<=0||h<=0||w>4096||h>4096||packet.size()<8||packet.size()%4||escargotInput){error=L"Invalid Escargot GPU packet";return false;}
    const EscargotInput input{nullptr,nullptr,w,h,&packet};
    struct Reset {~Reset(){escargotInput=nullptr;}} reset;
    escargotInput=&input;
    return rasterThreadContext().renderLumaTrace(scene,bvh,shadows,cam,w,h,pixels,stats,error);
}
bool traceEscargotGpuPaths(const Scene& scene,const LumaTraceBvh4& bvh,const std::vector<EscargotPathQuery>& q,std::vector<EscargotPathEvent>& events,EscargotPathTiming& timing,std::wstring& error){
    return rasterThreadContext().traceEscargotPaths(scene,bvh,q,events,timing,error);
}
bool traceEscargotGpuBatch(const Scene& scene,const LumaTraceBvh4& bvh,const std::vector<EscargotRayQuery>& q,std::vector<EscargotRayHit>& hits,double& preparation,double& execution,std::wstring& error){
    return rasterThreadContext().traceEscargot(scene,bvh,q,hits,preparation,execution,error);
}
bool renderLumaTraceEscargotGpuBuiltPreview(const Scene& scene,const LumaTraceBvh4& bvh,const ShadowMap& shadows,const Camera& cam,int w,int h,
    const EscargotPacketBuild& plan,std::vector<uint32_t>& pixels,Stats& stats,EscargotBuildTiming& timing,std::wstring& error){
    if(w<=0||h<=0||w>4096||h>4096||escargotInput){error=L"Invalid Escargot GPU build dimensions";return false;}
    const EscargotInput input{nullptr,nullptr,w,h,nullptr,false,&plan,&timing};
    struct Reset {~Reset(){escargotInput=nullptr;}} reset;escargotInput=&input;
    return rasterThreadContext().renderBuiltEscargot(scene,bvh,shadows,cam,w,h,pixels,stats,timing,error);
}
bool renderLumaTraceEscargotGpuBuiltNative(const Scene& scene,const LumaTraceBvh4& bvh,const ShadowMap& shadows,const Camera& cam,int w,int h,void* hwnd,
    const EscargotPacketBuild& plan,Stats& stats,EscargotBuildTiming& timing,std::wstring& error){
    if(w<=0||h<=0||w>4096||h>4096||!hwnd||escargotInput||plan.capturePacket){error=L"Invalid native Escargot GPU build request";return false;}
    const EscargotInput input{nullptr,nullptr,w,h,nullptr,false,&plan,&timing};
    struct Reset {~Reset(){escargotInput=nullptr;}} reset;escargotInput=&input;
    return rasterThreadContext().present(scene,shadows,cam,w,h,reinterpret_cast<HWND>(hwnd),stats,error,&bvh);
}
bool renderD3D11EscargotGpuBuiltPreview(const Scene& scene,const LumaTraceBvh4& bvh,const ShadowMap& shadows,const Camera& cam,int w,int h,
    const EscargotPacketBuild& plan,std::vector<uint32_t>& pixels,Stats& stats,EscargotBuildTiming& timing,std::wstring& error){
    if(w<=0||h<=0||w>4096||h>4096||escargotInput||plan.capturePacket){error=L"Invalid DirectX 11 Escargot build request";return false;}
    const EscargotInput input{nullptr,nullptr,w,h,nullptr,false,&plan,&timing,true};
    struct Reset {~Reset(){escargotInput=nullptr;}} reset;escargotInput=&input;
    return rasterThreadContext().renderEscargotRaster(scene,plan.rasterDirect?&bvh:nullptr,shadows,cam,w,h,pixels,stats,error);
}
bool renderD3D11EscargotGpuBuiltNative(const Scene& scene,const LumaTraceBvh4& bvh,const ShadowMap& shadows,const Camera& cam,int w,int h,void* hwnd,
    const EscargotPacketBuild& plan,Stats& stats,EscargotBuildTiming& timing,std::wstring& error){
    if(w<=0||h<=0||w>4096||h>4096||!hwnd||escargotInput||plan.capturePacket){error=L"Invalid native DirectX 11 Escargot build request";return false;}
    const EscargotInput input{nullptr,nullptr,w,h,nullptr,false,&plan,&timing,true};
    struct Reset {~Reset(){escargotInput=nullptr;}} reset;escargotInput=&input;
    return rasterThreadContext().presentEscargotRaster(scene,plan.rasterDirect?&bvh:nullptr,shadows,cam,w,h,reinterpret_cast<HWND>(hwnd),stats,error);
}
bool renderLumaTraceEscargotGpuResidentPreview(const Scene& scene,const LumaTraceBvh4& bvh,const ShadowMap& shadows,const Camera& cam,int w,int h,
    const std::vector<float>& packet,std::vector<uint32_t>& pixels,Stats& stats,std::wstring& error){
    if(w<=0||h<=0||w>4096||h>4096||packet.size()<8||packet.size()%4||escargotInput){error=L"Invalid resident Escargot packet";return false;}
    const EscargotInput input{nullptr,nullptr,w,h,&packet,true};
    struct Reset {~Reset(){escargotInput=nullptr;}} reset;
    escargotInput=&input;
    return rasterThreadContext().renderLumaTrace(scene,bvh,shadows,cam,w,h,pixels,stats,error);
}
bool renderDirectX11Native(const Scene& scene,const ShadowMap& shadows,const Camera& cam,
                            int w,int h,void* hwnd,Stats& stats,std::wstring& error){
    return rasterThreadContext().present(scene,shadows,cam,w,h,
                                         reinterpret_cast<HWND>(hwnd),stats,error);
}
bool renderLumaTraceNative(const Scene& scene,const LumaTraceBvh4& bvh,const ShadowMap& shadows,const Camera& cam,
                            int w,int h,void* hwnd,Stats& stats,std::wstring& error){
    return rasterThreadContext().present(scene,shadows,cam,w,h,
        reinterpret_cast<HWND>(hwnd),stats,error,&bvh);
}
void releaseDirectX11NativeForCurrentThread(){
    auto& renderer=rasterThreadStorage();
    if(renderer)renderer->releasePresenter();
}
void releaseDirectX11ResourcesForCurrentThread(){
    auto& renderer=rasterThreadStorage();
    if(renderer){renderer->releasePresenter();renderer.reset();}
}
bool enqueueDirectX11Preview(const Scene& scene,const ShadowMap& shadows,const Camera& cam,
                            int w,int h,unsigned depth,std::wstring& error){
    return rasterThreadContext().enqueue(scene,shadows,cam,w,h,depth,error);
}
bool receiveDirectX11Preview(std::vector<uint32_t>& pixels,Stats& stats,std::wstring& error){
    return rasterThreadContext().receive(pixels,stats,error);
}
}
#else
namespace m3d {
bool renderDirectX11Preview(const Scene&,const ShadowMap&,const Camera&,int,int,std::vector<uint32_t>&,Stats&,std::wstring& error) { error=L"Le rendu DirectX 11 est disponible uniquement sous Windows.";return false; }
bool renderDirectX11Native(const Scene&,const ShadowMap&,const Camera&,int,int,void*,Stats&,std::wstring& error){error=L"Présentation DXGI disponible uniquement sous Windows.";return false;}
bool renderLumaTracePreview(const Scene&,const LumaTraceBvh4&,const ShadowMap&,const Camera&,int,int,std::vector<uint32_t>&,Stats&,std::wstring& error){error=L"LumaTrace DX11 disponible uniquement sous Windows.";return false;}
bool renderLumaTraceNative(const Scene&,const LumaTraceBvh4&,const ShadowMap&,const Camera&,int,int,void*,Stats&,std::wstring& error){error=L"LumaTrace DX11 natif disponible uniquement sous Windows.";return false;}
bool renderLumaTraceEscargotPreview(const Scene&,const LumaTraceBvh4&,const ShadowMap&,const Camera&,int,int,const std::vector<float>&,const std::vector<float>&,std::vector<uint32_t>&,Stats&,std::wstring& error){error=L"Escargot DX11 Windows only";return false;}
bool renderLumaTraceEscargotGpuPreview(const Scene&,const LumaTraceBvh4&,const ShadowMap&,const Camera&,int,int,const std::vector<float>&,std::vector<uint32_t>&,Stats&,std::wstring& error){error=L"Escargot GPU DX11 Windows only";return false;}
bool traceEscargotGpuPaths(const Scene&,const LumaTraceBvh4&,const std::vector<EscargotPathQuery>&,std::vector<EscargotPathEvent>&,EscargotPathTiming&,std::wstring& error){error=L"Escargot GPU paths Windows only";return false;}
bool traceEscargotGpuBatch(const Scene&,const LumaTraceBvh4&,const std::vector<EscargotRayQuery>&,std::vector<EscargotRayHit>&,double&,double&,std::wstring& error){error=L"Escargot GPU trace Windows only";return false;}
bool renderLumaTraceEscargotGpuBuiltPreview(const Scene&,const LumaTraceBvh4&,const ShadowMap&,const Camera&,int,int,const EscargotPacketBuild&,std::vector<uint32_t>&,Stats&,EscargotBuildTiming&,std::wstring& error){error=L"Escargot GPU packet build Windows only";return false;}
bool renderLumaTraceEscargotGpuBuiltNative(const Scene&,const LumaTraceBvh4&,const ShadowMap&,const Camera&,int,int,void*,const EscargotPacketBuild&,Stats&,EscargotBuildTiming&,std::wstring& error){error=L"Escargot native GPU build Windows only";return false;}
bool renderD3D11EscargotGpuBuiltPreview(const Scene&,const LumaTraceBvh4&,const ShadowMap&,const Camera&,int,int,const EscargotPacketBuild&,std::vector<uint32_t>&,Stats&,EscargotBuildTiming&,std::wstring& error){error=L"DirectX 11 Escargot is available only on Windows";return false;}
bool renderD3D11EscargotGpuBuiltNative(const Scene&,const LumaTraceBvh4&,const ShadowMap&,const Camera&,int,int,void*,const EscargotPacketBuild&,Stats&,EscargotBuildTiming&,std::wstring& error){error=L"DirectX 11 Escargot is available only on Windows";return false;}
bool renderLumaTraceEscargotGpuResidentPreview(const Scene&,const LumaTraceBvh4&,const ShadowMap&,const Camera&,int,int,const std::vector<float>&,std::vector<uint32_t>&,Stats&,std::wstring& error){error=L"Escargot GPU resident Windows only";return false;}
void releaseDirectX11NativeForCurrentThread(){}
void releaseDirectX11ResourcesForCurrentThread(){}
bool enqueueDirectX11Preview(const Scene&,const ShadowMap&,const Camera&,int,int,unsigned,std::wstring& error) {error=L"Le rendu DirectX 11 est disponible uniquement sous Windows.";return false;}
bool receiveDirectX11Preview(std::vector<uint32_t>&,Stats&,std::wstring& error) {error=L"Le rendu DirectX 11 est disponible uniquement sous Windows.";return false;}
}
#endif


