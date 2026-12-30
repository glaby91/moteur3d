#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "src/m3d_physics.h"
namespace cse::weather { struct SolarPolicy; }
namespace m3d {
struct LumaTraceBvh4;
constexpr float PI=3.14159265358979323846f, INF=std::numeric_limits<float>::infinity();
inline constexpr unsigned kMaxGiAccumulationSamples=4096;
inline constexpr unsigned kMaxCpuPathBounces=8;
inline constexpr uint64_t kMaxCpuRenderPixels=3840ull*2160ull;
struct V { float x=0,y=0,z=0; V operator+(V b)const{return{x+b.x,y+b.y,z+b.z};} V operator-(V b)const{return{x-b.x,y-b.y,z-b.z};} V operator*(float s)const{return{x*s,y*s,z*s};} V operator/(float s)const{return{x/s,y/s,z/s};} };
inline float dot(V a,V b){return a.x*b.x+a.y*b.y+a.z*b.z;} inline V cross(V a,V b){return{a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};} inline float length(V a){return std::sqrt(dot(a,a));} inline V norm(V a){float l=length(a);return l>1e-20f?a/l:V{0,1,0};} inline float clampf(float x,float a,float b){return std::max(a,std::min(b,x));}
// Shared dielectric optics for every CPU material: cosine is measured against
// a normal facing the incident ray; absorption is specified per scene unit.
inline float dielectricFresnel(float cosIncident,float etaIncident,float etaTransmitted){
    if(!std::isfinite(cosIncident))return 1.f;
    cosIncident=clampf(cosIncident,0.f,1.f);
    if(!(etaIncident>0.f)||!(etaTransmitted>0.f)||
       !std::isfinite(etaIncident)||!std::isfinite(etaTransmitted))return 1.f;
    const float eta=etaIncident/etaTransmitted;
    const float sinTransmitted2=eta*eta*std::max(0.f,1.f-cosIncident*cosIncident);
    if(!std::isfinite(sinTransmitted2)||sinTransmitted2>=1.f)return 1.f;
    const float cosTransmitted=std::sqrt(std::max(0.f,1.f-sinTransmitted2));
    const float ds=etaIncident*cosIncident+etaTransmitted*cosTransmitted;
    const float dp=etaTransmitted*cosIncident+etaIncident*cosTransmitted;
    if(ds<=1e-8f||dp<=1e-8f)return 1.f;
    const float rs=(etaIncident*cosIncident-etaTransmitted*cosTransmitted)/ds;
    const float rp=(etaTransmitted*cosIncident-etaIncident*cosTransmitted)/dp;
    return clampf(.5f*(rs*rs+rp*rp),0.f,1.f);
}
inline bool refractDielectric(V incident,V normalFacingIncident,float etaIncident,
                              float etaTransmitted,V& transmitted){
    const auto finite=[](V v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);};
    if(!finite(incident)||!finite(normalFacingIncident)||
       !(length(incident)>1e-12f)||!(length(normalFacingIncident)>1e-12f)||
       !(etaIncident>0.f)||!(etaTransmitted>0.f)||
       !std::isfinite(etaIncident)||!std::isfinite(etaTransmitted))return false;
    incident=norm(incident);normalFacingIncident=norm(normalFacingIncident);
    if(dot(incident,normalFacingIncident)>0.f)normalFacingIncident=normalFacingIncident*-1.f;
    const float cosine=clampf(-dot(incident,normalFacingIncident),0.f,1.f);
    const float eta=etaIncident/etaTransmitted;
    const float k=1.f-eta*eta*std::max(0.f,1.f-cosine*cosine);
    if(!(k>=0.f)||!std::isfinite(k))return false;
    transmitted=norm(incident*eta+normalFacingIncident*(eta*cosine-std::sqrt(k)));
    return finite(transmitted);
}
struct SurfaceLobeProbabilities {float reflection=0.f,transmission=0.f,diffuse=1.f;};
inline SurfaceLobeProbabilities surfaceLobeProbabilities(float fresnel,float metallic,
                                                         float transmission){
    if(!std::isfinite(fresnel))fresnel=1.f;
    if(!std::isfinite(metallic))metallic=0.f;
    if(!std::isfinite(transmission))transmission=0.f;
    fresnel=clampf(fresnel,0.f,1.f);
    metallic=clampf(metallic,0.f,1.f);
    transmission=clampf(transmission,0.f,1.f);
    return{metallic+(1.f-metallic)*fresnel,
           (1.f-fresnel)*(1.f-metallic)*transmission,
           (1.f-fresnel)*(1.f-metallic)*(1.f-transmission)};
}
inline V beerLambert(V coefficient,float distance){
    if(std::isnan(distance)||distance<=0.f)return{1.f,1.f,1.f};
    const auto channel=[&](float sigma){
        sigma=std::max(0.f,std::isfinite(sigma)?sigma:0.f);
        if(std::isinf(distance))return sigma>0.f?0.f:1.f;
        return std::exp(-sigma*distance);
    };
    return{channel(coefficient.x),channel(coefficient.y),channel(coefficient.z)};
}
constexpr unsigned clampCpuPathBounces(unsigned bounces) noexcept {
    return bounces<1u?1u:(bounces>kMaxCpuPathBounces?kMaxCpuPathBounces:bounces);
}
inline bool validCpuPbrWorkload(int width,int height,uint64_t samples) noexcept {
    if(width<=0||height<=0||samples==0||samples>kMaxGiAccumulationSamples)return false;
    return uint64_t(width)*uint64_t(height)<=kMaxCpuRenderPixels;
}
enum class Kind:uint8_t{Triangle=0,Box=1,RoundBox=2,Capsule=3,Cone=4,Ellipse=5};
struct Obj { Kind kind{}; uint8_t mat=0; V mn,mx,a,b,c,n0,n1,n2,uv0,uv1,uv2,center,core; float r=0,r1=0,k=0,len=0,len2=0; };
// V18 authored object boundaries in the legacy triangle stream. Bounds are
// world-space and updated with the instance, independently of camera visibility.
struct SourceObject {
 std::uint64_t id=0;
 std::uint32_t firstTriangle=0,triangleCount=0;
 V mn{},mx{},visibilityMin{},visibilityMax{};
 std::uint64_t transformRevision=0;
};
// Optional source-box metadata for GPU raster instancing.
struct SourceBox {
    uint32_t firstTriangle=0, triangleCount=0;
    V mn{},mx{};
    uint32_t material=0;
};
// V16 foliage canopy source metadata: CPU/Compute triangles remain untouched,
// while the rasterizer can select a shared mesh at a distance-dependent LOD.
struct SourceFoliage {
    uint32_t firstTriangle=0,triangleCount=0;
    V center{},radii{};
    uint32_t material=0;
};
struct Node { V mn,mx; int32_t left=-1,right=-1,start=0,count=0; bool simdTrianglePair=false; };
struct Level { uint32_t size=0; std::vector<uint16_t> p; };
// Version-5 albedo mips keep full 8-bit RGB channels (0x00RRGGBB).
struct ColorLevel { uint32_t size=0; std::vector<uint32_t> p; };
// Legacy optical percentages are retained for old scene formats and backends.
struct Ray { V o,d; };
struct Hit { float t=INF; V p,n; int mat=-1,id=-1; };
struct Camera { V eye,f,r,u; float tanHalf=0,aspect=1,pixelAngle=0,focusDistance=12,apertureRadius=0; };
struct RendererCapabilities { bool dxrHardware=false; bool dxrBackend=false; };
// Actual submitted triangles, not visibility or pixel-shader invocation estimates.
struct ZReflectPassStats {
    uint32_t planeId=0;
    uint64_t colorTriangles=0,depthTriangles=0;
    bool cpuCull=false,depthPrepass=false;
};
struct EscargotProfile {double mapMs=0,allocationMs=0,uploadMs=0,opticalSubmitMs=0,computeGpuMs=0,opticalGpuMs=0,mainGpuMs=0,copyGpuMs=0,gpuTotalMs=0,waitMs=0;uint64_t uploadBytes=0,layerPixels=0,scissorPixels=0,residentGeometryBytes=0,residentSubmittedVertices=0;uint32_t draws=0,ze2LitTriangles=0,ze2SavedTriangles=0,ze2LightGroups=0,lt25LightBlockHits=0,lt25LightBlockMisses=0;bool gpuValid=false,completed=false,cacheHit=false,ze2LightDispatchSkipped=false,lt25LightKeyReset=false;};
struct ZMemoryGpuTiming {bool valid=false;uint64_t frame=0,age=0;float hour=0,eye[3]{};int width=0,height=0;double computeMs=0,opticalMs=0,mainMs=0,copyMs=0,totalMs=0,depthPrepassMs=0;bool depthPrepassValid=false,pipelineValid=false;uint64_t iaVertices=0,iaPrimitives=0,vsInvocations=0,clipInvocations=0,clipPrimitives=0,psInvocations=0,opticalPlan=0;};
struct Stats { bool ssrActive=false;
    bool probesActive=false,hybridOpticsActive=false,ssaoActive=false,bloomActive=false,ssrTemporalActive=false;
    uint32_t probeCount=0;double probeBakeMs=0;bool probeBaked=false;
    bool surfaceGpuTimingValid=false;unsigned surfaceGpuTimingMask=0;uint64_t surfaceGpuTimingFrame=0;
    double reflectionsGpuMs=0,ssaoGpuMs=0,bloomGpuMs=0,compositeGpuMs=0;

    uint32_t genesisMode=0; EscargotProfile escProfile{}; ZMemoryGpuTiming zMemoryGpuTiming{};
    bool genesis011StatusValid=false;uint32_t genesis011WorkTriangles=0,genesis011Projected=0,genesis011RecordOverflow=0,genesis011TileOverflow=0;
    bool genesis010StageTimingValid=false;double genesis010LtPrepareMs=0,genesis010VisibilityMs=0,genesis010LightingMs=0;
    uint64_t zMemoryTextureBytes=0,zMemoryTextureBaselineBytes=0,zMemoryGridBytes=0,zMemorySharedRayBytes=0;
    uint32_t zMemoryNormalLayers=0,zMemoryRoughnessLayers=0,zMemoryAtlasActive=0,zMemorySplitVertices=0;
    uint64_t zMemoryDepthOnlyIndices=0;
    uint32_t lt25DepthRuns=0;bool lt25DepthPlanUsed=false,lt25DepthReordered=false;
    bool zMemoryTexturesCompact=false,zMemoryGridEnabled=false,zMemorySharedRayUsed=false; uint64_t rays=0,tests=0,aabb=0,nodes=0,hits=0,sky=0,texels=0,depthReads=0,shadowRays=0; uint64_t simdRayPackets=0,simdTrianglePackets=0,simdTextureSamples=0,simdLightBatches=0; double ms=0,postMs=0,shadowMs=0;
    // DX11-only hardware counters; CPU/Compute paths leave these at zero.
    uint64_t gpuDrawCalls=0,gpuBoxInstances=0,gpuEllipseInstances=0,gpuFoliageInstances=0;
    bool planarReflectionRendered=false,lumaProbeLightingEnabled=false;
    uint32_t zReflectActive=0,zReflectCandidates=0,zReflectNodeVisits=0,zReflectDeferred=0,zReflectTotal=0;
    ZReflectPassStats zReflectPasses[2]{};
    double zReflectSelectUs=0,zReflectSubmitMs=0,zReflectGpuMs=0; uint32_t zReflectGpuSamples=0; bool zReflectEnabled=false;
    bool lumaAdaptiveEnabled=false;
    bool lumaTrace2Enabled=false,lumaTrace2Pending=false,lumaTrace2ScreenActive=false;
    bool lt2PreparedVisibilityUsed=false;
    bool lt2ExperimentalBatchUsed=false;
    bool lt2TransparentUploadReused=false;
    double lt2PresentMs=0,lt2CpuBeforePresentMs=0;
    uint64_t lt2PreparedVisibilityChunks=0;
    uint64_t lt25ConstantUploads=0,lt25ConstantUploadSkips=0,lt25ConstantBytesSkipped=0;
    bool lt25RadianceReused=false,lt25ProbeReused=false,lt25SurfaceReused=false;
    bool lt25RangeActive=false;
    uint64_t lt25RangeCalls=0,lt25RangeBytes=0,lt25RangeFullBytes=0;
    uint32_t lumaTrace2AppliedBudget=0;
    bool lumaTrace15Enabled=false,lumaTrace15Updated=false;
    uint32_t lumaTrace15Charts=0,lumaTrace15Mapped=0,lumaTrace15VisibilityCells=0,lumaTrace15LightJobs=0;
    uint64_t lumaTrace15RayCap=0,lumaTrace15BudgetChecks=0,lumaTrace15BlockerChecks=0;
    uint32_t lumaTrace2Submitted=0,lumaTrace2Capacity=0;
    uint32_t lumaTrace2Cached=0,lumaTrace2Active=0,lumaTrace2Desired=0,lumaTrace2IncidentReceivers=0;
    std::array<uint32_t,5> lumaTrace2Levels{}; // requested LOD, not unique samples or rays
    uint64_t lumaAdaptiveZeroTriangles=0,lumaAdaptiveTriangleCount=0;
    // Hardware D3D11 timestamp results, independent of the CPU-side Map wait.
    // Valid only if GPU query timestamps are supported and not disjoint.
    double gpuDrawMs=0,gpuTransferMs=0,gpuTotalMs=0;
    double cpuSubmitMs=0,cpuMapWaitMs=0,cpuPixelConvertMs=0;
    uint32_t readbackBufferCount=1;
#ifdef __ANDROID__
    uint32_t androidRenderWidth=0,androidRenderHeight=0,androidSurfaceWidth=0,androidSurfaceHeight=0,androidMsaa=1;
#endif
    // Static geometry A/B telemetry: preparation and upload are separate from frame timing.
    uint64_t geometrySourceVertices=0,geometryUniqueVertices=0,geometryIndexCount=0;
    uint64_t geometryVertexBytes=0,geometryIndexBytes=0;
    double geometryPrepareMs=0.,geometryUploadMs=0.;
    bool geometryPreparationEnabled=false;
    bool gpuTimingValid=false;
    // Actual raster configuration; 0 = not reported. Present mode: 1 immediate, 2 mailbox, 3 FIFO, 4 offscreen, 5 DXGI interval 0, 6 DXGI synchronized.
    uint32_t rasterMsaaActual=0,rasterMsaaRequested=0,rasterPresentMode=0;
    float rasterAnisotropyActual=0.f;
    unsigned threads=1; bool avx2=false,gpu=false;
    // Number of actual primary BVH queries before pixel reconstruction.
    uint64_t primarySamples=0;
    // Native Vulkan Compute timings (GPU timestamps, not CPU wall clock).
    bool spvComputeActive=false,spvComputeTimingValid=false,spvGiReused=false,spvVisibilityReused=false;
    bool spvSoftwareDevice=false,spvAdaptiveGI=false,spvVisibilityEnabled=false;
    double spvVisibilityMs=0,spvGiMs=0,spvMainMs=0,spvReadbackMs=0;
    bool dxR001Enabled=false;
    uint32_t dxLightReferenceCount=0,dxLightSubmittedCount=0;
    // Optional, synchronously read back only by the optics laboratory.
    bool opticalPixelCountsValid=false;
    uint64_t opticalEligiblePixels=0,opticalScreenHits=0,opticalProbePixels=0,opticalHistoryAccepted=0; };
struct Light { V p; float radius,intensity; V color; bool exterior=false; V emissionDirection{}; float coneCos=-1.f; };
struct Material { std::string name; uint8_t reflectivityPercent=0,transmissionPercent=0; float refractiveIndex=1.5f; float metallic=0.f, roughnessScale=1.f; std::vector<Level> mip,normalMip,roughnessMip;
    // Image albedo has no authored tangent normal or roughness map. CPU PBR
    // must not inherit the procedural surface recipe used to seed its mip chains.
    bool imageAlbedo=false;
    float imageAlbedoRoughness=.72f; std::vector<ColorLevel> colorMip;
    // Scene-authored optional texture quality policy. Default auto: renderer decides.
    // Preserve: dedicated full-resolution GPU tier, independent of camera distance.
    bool preserveTextureDetail=false;
    uint32_t minimumTextureResolution=0;
    // Optional scene-authored emission. Old materials keep the legacy shader
    // behavior; an explicit JSON "emission" overrides material-name aliases.
    V emissionColor{};
    float emissionIntensity=0.f;
    bool emissionAuthored=false;
    bool waterSurface=false;
    bool surfaceAuthored=false;
    bool opticalMirror=false;
    // Beer-Lambert absorption coefficient in inverse scene units. Thin panes
    // use opticalThickness directly; closed solids use ray distance while
    // the path remains inside the active medium.
    V absorptionCoefficient{};
    float opticalThickness=.02f;
    bool thinWalled=true;
    bool reflectivityOverride=false;
    // Negative = use legacy/default raster material policy; zero is explicit.
    float rasterAmbient=-1.f,rasterDayAmbient=-1.f,rasterSun=-1.f,rasterSpecular=-1.f,rasterSpecularPower=-1.f;
};
// Immutable, scene-authored optical patches. No GPU allocations per descriptor.
struct OpticalIndexNode { V lo{},hi{}; uint32_t begin=0,end=0,left=0,right=0; bool leaf=true; };
struct OpticalPlane { V normal{},lo{},hi{}; double offset=0,area=0; int side=0; bool forced=false; std::vector<uint32_t> triangles; };
// Shared raster instances. The prototype is frozen in the first placement's
// original world space. Relative affine and inverse-transpose rows let every
// backend reuse it even after that first placement moves.
struct InstanceTransform { float world[3][4]{}, normal[3][4]{}; };
static_assert(sizeof(InstanceTransform)==96,"Instance shader layout");
struct SourceMeshInstance {
    uint32_t firstTriangle=0,triangleCount=0;
    V mn{},mx{};
    uint64_t transformRevision=0;
    InstanceTransform transform{};
};
struct SourceMeshBatch {
    std::vector<Obj> prototype;
    std::vector<SourceMeshInstance> instances;
    float referenceInverse[16]{};
};
struct Scene { bool underwaterEnvironment=false; bool finiteGround=false; std::vector<Obj> obj; std::vector<SourceObject> sourceObjects; std::vector<SourceMeshBatch> sourceMeshBatches; std::vector<SourceBox> sourceBoxes; std::vector<SourceFoliage> sourceFoliage; std::vector<Node> node; std::vector<uint32_t> order; std::vector<Material> mat; std::vector<Light> lights; int32_t root=-1;
 // Authored, immutable view targets; never the current camera.
 std::vector<V> shadowFocusPoints;
 // LumaTrace2 authoring: 0=automatic, 1..4=forced, 255=unspecified/legacy.
 std::vector<uint8_t> lumaTraceSamples;
 std::vector<OpticalPlane> opticalPlanes;
 // Optional experimental source-object IDs; zero = unassigned. Set before A/B mesh creation.
 std::vector<uint32_t> escargotReceiverIds;
 std::vector<OpticalIndexNode> opticalIndexNodes;
 std::vector<uint32_t> opticalIndexOrder;
 // V16 builder assigns a unique identity after scene construction. Tracked scenes
 // are immutable except for explicit editor mutations, which MUST call
 // markGpuContentChanged(). Legacy/untracked scenes (identity == 0) retain
 // the full byte-for-byte scene hash as a safe fallback.
 uint64_t gpuCacheIdentity=0, gpuCacheRevision=0;
 // Independent GPU invalidation epochs for Vulkan incremental updates.
 // The legacy invalidator remains conservative (geometry AND material data).
 uint64_t gpuGeometryRevision=0, gpuMaterialRevision=0, gpuParametersRevision=0, gpuLightsRevision=0;
 // Indices of objects transformed since scene creation. Retained across
 // skipped render frames, with per-object revisions selecting newer changes.
 std::vector<uint32_t> gpuMovedObjectIndices;
 bool gpuObjectTransformsOnly=false;
 uint64_t gpuGeometryLayoutRevision=0;
 void markGpuContentChanged(){gpuObjectTransformsOnly=false;++gpuGeometryLayoutRevision;++gpuCacheRevision;}
 // Geometry-only changes preserve all immutable GPU material/PBR textures.
 void markGpuGeometryChanged(){gpuObjectTransformsOnly=false;++gpuGeometryLayoutRevision;++gpuGeometryRevision;++gpuCacheRevision;}
 void markGpuObjectTransformsChanged(){gpuObjectTransformsOnly=true;++gpuGeometryRevision;++gpuCacheRevision;}
 // Material texture changes invalidate PBR arrays and descriptors.
 void markGpuMaterialsChanged(){gpuObjectTransformsOnly=false;++gpuMaterialRevision;++gpuCacheRevision;}
 // Metallicity/roughness/emission and other scalar values are sent through
 // Vulkan uniforms; keep texture arrays and meshes unchanged. Other backends
 // still see the general gpuCacheRevision invalidation.
 void markGpuParametersChanged(){gpuObjectTransformsOnly=false;++gpuParametersRevision;++gpuCacheRevision;}
 // Local lights are uploaded independently of geometry. Do not advance the geometry/content epoch.
 void markGpuLightsChanged(){++gpuLightsRevision;}
};
struct ShadowMap { int size=1024; float span=30,dist=42; V base={0,1.5f,0},right,up;std::vector<float>d,min,max; V projectionDirection{},dualRight{},dualUp{}; uint64_t immutableSerial=0; int width=0;
    std::vector<std::array<float,4>> edgeAtlas; uint32_t edgeAtlasHeight=0,edgeRequested=0,edgeRefined=0;
    std::vector<float> globalDepth;float globalCenterX=0.f,globalCenterY=0.f,globalPitch=0.f,depthRange=0.f;
};
inline int shadowWidth(const ShadowMap& m){return m.width>0?m.width:m.size;}
inline constexpr uint32_t shadowEdgeAtlasWidth=512u,shadowEdgeMaxCells=262144u;
static_assert(sizeof(std::array<float,4>)==16,"Z Shadow 004 RGBA32F atlas ABI");
inline bool shadowEdgeReady(const ShadowMap& m){
    const int w=shadowWidth(m),h=m.size;
    if(w<5||h<5||w>4096||h>4096||!m.edgeRefined||m.edgeRefined>shadowEdgeMaxCells||m.edgeRefined>m.edgeRequested)return false;
    const uint32_t tiles=uint32_t((w+3)/4)*uint32_t((h+3)/4);
    const uint32_t headers=(tiles+1023u)/1024u,rows=headers+(m.edgeRefined+511u)/512u;
    return m.edgeAtlasHeight==rows&&m.edgeAtlas.size()==size_t(shadowEdgeAtlasWidth)*rows;
}
inline V shadowDualRight(const ShadowMap& m){return dot(m.dualRight,m.dualRight)>1e-8f?m.dualRight:m.right;}
inline V shadowDualUp(const ShadowMap& m){return dot(m.dualUp,m.dualUp)>1e-8f?m.dualUp:m.up;}
extern V sun,skyZenith,skyHorizon,sunTint;
extern float daylight,lampFactor,solarHour;
// Z Light 001: modern scenes own their artificial sources.
namespace zlight {
// Omnidirectional legacy lights are unchanged. Directional sources use a soft edge.
inline float angular(const Light& l,V fromLight){return l.coneCos<0.f?1.f:clampf((dot(l.emissionDirection,fromLight)-l.coneCos)*4.f,0.f,1.f);}
inline float authoredScale(const Light& l) {
    return l.exterior ? lampFactor : .42f+.58f*(1.f-daylight);
}
template<class Append> inline void forEach(const Scene& scene,Append append) {
    for(const Light& l:scene.lights)if(l.exterior)append(l,authoredScale(l));
    for(const Light& l:scene.lights)if(!l.exterior)append(l,authoredScale(l));
}
inline size_t sourceCount(const Scene& scene) {
    return scene.lights.size();
}
}
void updateLighting(float hour);
void updateLighting(float hour,const cse::weather::SolarPolicy& policy);
void escargotLightingSnapshot(float& day,V& direction);
void setExteriorLightingEnabled(bool enabled) noexcept;
bool exteriorLightingEnabled() noexcept;
bool loadScene(const std::filesystem::path& path,Scene& s,std::wstring& error);
inline bool loadScene(const wchar_t* path,Scene& s,std::wstring& error){return loadScene(std::filesystem::path(path),s,error);}
void closest(const Scene& s,const Ray& r,Hit& best,Stats* st,bool ground=true,int ignoreObject=-1,bool ignoreTransparent=false,float maxDistance=INF);
int groundMaterial(const Scene& s,V p);
ShadowMap buildShadow(const Scene& s,Stats& st);
ShadowMap buildShadow(const Scene& s,Stats& st,V projectionDirection);
ShadowMap buildShadowLimited(const Scene& s,Stats& st,V projectionDirection,unsigned workerLimit);
// Stamp only after construction, immediately before publishing a read-only map.
// Never retain a stamp across depth/atlas mutations. Zero denotes mutable data.
void stampImmutableShadow(ShadowMap& shadow) noexcept;
V shade(const Scene& s,const ShadowMap& sm,const Camera& cam,const Ray& r,const Hit& h,Stats& st,bool fog,bool reflections=true);
V traceColor(const Scene& s,const ShadowMap& sm,const Camera& cam,const Ray& r,Stats& st,bool fog);
Camera camera(float angleDeg,float elevationDeg,float distance,int w,int h,V look=V{0,1,-8});
Stats renderHybrid(const Scene& s,const ShadowMap& sm,const Camera& cam,int w,int h,std::vector<uint32_t>& pixels,unsigned threads,bool fog,const std::atomic<uint64_t>& generation,uint64_t token);
Stats render(const Scene& s,const ShadowMap& sm,const Camera& cam,int w,int h,std::vector<uint32_t>& pixels,unsigned threads,bool fog,const std::atomic<uint64_t>& generation,uint64_t token,unsigned samplesPerPixel=1,bool depthOfField=false,bool useAvx2=false,bool offlinePathTrace=false,unsigned maxBounces=3);
V traceOfflineColor(const Scene& s,const ShadowMap& sm,const Camera& cam,const Ray& ray,Stats& st,bool fog,uint64_t seed,unsigned maxBounces);
/* Accumulate distinct, deterministic Monte-Carlo samples as linear HDR RGB.
 * Each pass updates accum and returns an sRGB/tonemapped preview of all samples
 * [0, firstSample+batchSamples). The same image must result whether rendered in
 * one batch or in several progressive passes. Cancellation is checked per tile.
 * Caller must reset accum on changes of scene, camera or render settings. */
Stats renderGiAccumulatePass(const Scene& scene,const ShadowMap& shadow,
    const Camera& cam,int w,int h,std::vector<V>& accum,
    std::vector<uint32_t>& preview,uint32_t firstSample,uint32_t batchSamples,
    unsigned threads,const std::atomic<uint64_t>& generation,uint64_t token,
    unsigned maxBounces);

RendererCapabilities detectRendererCapabilities() noexcept;
// GI arguments are optional for older callers. Passing an explicit sample
// count makes request/UI settings take precedence over diagnostic env vars.
bool renderCompute11Preview(const Scene& s,const Camera& cam,int w,int h,
                            std::vector<uint32_t>& pixels,Stats& stats,
                            std::wstring& error,unsigned giBounces=0u,
                            unsigned giSamples=~0u,int adaptiveGI=-1);
bool renderDirectX11Preview(const Scene& s,const ShadowMap& sm,const Camera& cam,int w,int h,std::vector<uint32_t>& pixels,Stats& stats,std::wstring& error);
// Native HWND DXGI flip-model presentation: no GPU->CPU readback. Call on
// the same persistent renderer thread; desktop Qt owns the HWND lifetime.
bool renderDirectX11Native(const Scene& s,const ShadowMap& sm,const Camera& cam,
    int w,int h,void* hwnd,Stats& stats,std::wstring& error);
bool renderLumaTracePreview(const Scene& s,const LumaTraceBvh4& bvh4,
    const ShadowMap& sm,const Camera& cam,int w,int h,
    std::vector<uint32_t>& pixels,Stats& stats,std::wstring& error);
bool renderLumaTraceNative(const Scene& s,const LumaTraceBvh4& bvh4,
    const ShadowMap& sm,const Camera& cam,int w,int h,void* hwnd,
    Stats& stats,std::wstring& error);
bool renderLumaTraceEscargotPreview(const Scene&,const LumaTraceBvh4&,const ShadowMap&,const Camera&,int,int,const std::vector<float>&,const std::vector<float>&,std::vector<uint32_t>&,Stats&,std::wstring&);
bool renderLumaTraceEscargotGpuPreview(const Scene&,const LumaTraceBvh4&,const ShadowMap&,const Camera&,int,int,const std::vector<float>&,std::vector<uint32_t>&,Stats&,std::wstring&);
// Experimental query ABI: all original triangles, including transparent receivers.
struct EscargotRayQuery { float origin[3];float low;float direction[3];uint32_t previousPrimitive=0xffffffffu; };
struct EscargotRayHit { uint32_t primitive,status;float depth,u;float v;float pad[3]; };
// One GPU invocation per independent optical path. Event ranges are disjoint.
struct EscargotPathQuery { EscargotRayQuery initial;uint32_t receiver,quota,offset,maxCrossings; };
struct EscargotPathEvent { EscargotRayQuery query;EscargotRayHit hit; }; // hit.pad[0] in first slot = event count, pad[1] = error flag
struct EscargotPathTiming { double prepareMs=0,submitMs=0,readbackMs=0,gpuMs=0;bool gpuTimingValid=false;uint64_t transferredBytes=0; };
// Compact source observations and tile jobs; final optical packet built on GPU.
struct EscargotResidentBlock {uint32_t first=0,count=0;}; // original scene triangle range, <=32
inline uint32_t escargotResidentWidth(uint32_t n) noexcept {
    return n<=1?1u:n<=2?2u:n<=4?4u:n<=8?8u:n<=16?16u:32u;
}
struct EscargotProjectedRange {uint32_t receiver=0,first=0,opaque=0,transparent=0;int x=0,y=0,w=0,h=0;uint32_t blockFirst=0,blockOpaque=0,blockTransparent=0;uint32_t resolutionPercent=75;};
struct EscargotResidentLayout {bool enabled=false;std::vector<EscargotResidentBlock> blocks;};
struct EscargotPacketBuild {bool rasterProjected=false;uint64_t projectedKey=0;std::vector<float> projectedVertices;std::vector<EscargotProjectedRange> projectedRanges;EscargotResidentLayout resident;std::vector<float> data;uint32_t prefixRecords=0,jobBase=0,jobCount=0,maxRecords=0;bool capturePacket=false;bool rasterDirect=false;std::vector<uint32_t> rasterReceivers;uint32_t opticalTriangleLimit=120000;};
 // Stable identity for the common resident selection plan. Deliberately excludes
 // projectedKey and backend-specific GPU packing, shader output and composition.
 inline uint64_t escargotResidentPlanSignature(const EscargotPacketBuild& packet) noexcept {
     if (!packet.rasterProjected || !packet.resident.enabled) return 0;
     uint64_t hash = 14695981039346656037ull;
     const auto addU32 = [&hash](uint32_t value) {
         for (unsigned shift = 0; shift < 32; shift += 8) {
             hash ^= uint8_t(value >> shift);
             hash *= 1099511628211ull;
         }
     };
     addU32(0x45534331u); // "ESC1": signature layout version
     addU32(uint32_t(packet.projectedRanges.size()));
     for (const auto& range : packet.projectedRanges) {
         addU32(range.receiver); addU32(range.first); addU32(range.opaque);
         addU32(range.transparent); addU32(uint32_t(range.x)); addU32(uint32_t(range.y));
         addU32(uint32_t(range.w)); addU32(uint32_t(range.h));
         addU32(range.blockFirst); addU32(range.blockOpaque);
         addU32(range.blockTransparent); addU32(range.resolutionPercent);
     }
     addU32(uint32_t(packet.resident.blocks.size()));
     for (const auto& block : packet.resident.blocks) {
         addU32(block.first); addU32(block.count);
     }
     return hash ? hash : 1u;
 }
struct EscargotBuildTiming {double prepareMs=0,submitMs=0,gpuMs=0,statusMs=0;uint32_t records=0,tiles=0;bool gpuTimingValid=false;std::vector<float> diagnosticPacket;};
bool renderLumaTraceEscargotGpuBuiltPreview(const Scene&,const LumaTraceBvh4&,const ShadowMap&,const Camera&,int,int,const EscargotPacketBuild&,std::vector<uint32_t>&,Stats&,EscargotBuildTiming&,std::wstring&);
bool renderLumaTraceEscargotGpuBuiltNative(const Scene&,const LumaTraceBvh4&,const ShadowMap&,const Camera&,int,int,void*,const EscargotPacketBuild&,Stats&,EscargotBuildTiming&,std::wstring&);
// Z Escargot optical overlay with the ordinary DirectX 11 raster shader as base.
bool renderD3D11EscargotGpuBuiltPreview(const Scene&,const LumaTraceBvh4&,const ShadowMap&,const Camera&,int,int,const EscargotPacketBuild&,std::vector<uint32_t>&,Stats&,EscargotBuildTiming&,std::wstring&);
bool renderD3D11EscargotGpuBuiltNative(const Scene&,const LumaTraceBvh4&,const ShadowMap&,const Camera&,int,int,void*,const EscargotPacketBuild&,Stats&,EscargotBuildTiming&,std::wstring&);
bool traceEscargotGpuPaths(const Scene&,const LumaTraceBvh4&,const std::vector<EscargotPathQuery>&,std::vector<EscargotPathEvent>&,EscargotPathTiming&,std::wstring&);
bool traceEscargotGpuBatch(const Scene&,const LumaTraceBvh4&,const std::vector<EscargotRayQuery>&,std::vector<EscargotRayHit>&,double&,double&,std::wstring&);
bool renderLumaTraceEscargotGpuResidentPreview(const Scene&,const LumaTraceBvh4&,const ShadowMap&,const Camera&,int,int,const std::vector<float>&,std::vector<uint32_t>&,Stats&,std::wstring&);
void releaseDirectX11NativeForCurrentThread();
// Called on the owning render worker after synchronous rendering has stopped.
void releaseDirectX11ResourcesForCurrentThread();
// Compute cache is internally serialized; retain device and compiled shaders.
void releaseCompute11SceneResources();
// Experimental Vulkan 1.0 Raster GPU backend; offscreen ARGB32 preview, shared Scene/Camera API.
bool renderVulkanPreview(const Scene& s,const ShadowMap& sm,const Camera& cam,int w,int h,std::vector<uint32_t>& pixels,Stats& stats,std::wstring& error);
bool renderVulkanEscargotSpirvPreview(const Scene& s,const ShadowMap& sm,const Camera& cam,
    int w,int h,const EscargotPacketBuild& packet,std::vector<uint32_t>& pixels,
    Stats& stats,std::wstring& error);
// Explicit cleanup is useful for standalone diagnostics: Vulkan objects must
// be destroyed while their owning thread, Win32 window and runtime are alive.
void releaseVulkanPreviewForCurrentThread();
void releaseVulkanDirectForCurrentThread();
#ifdef __ANDROID__
// Called from the Java UI thread before Qt dispatches application-state events.
void setAndroidVulkanForeground(bool active) noexcept;
bool androidVulkanForeground() noexcept;
#endif
// Native Vulkan WSI: no CPU pixel readback and no QImage. When the host is
// Qt, pass its QVulkanInstance and QWindow surface so the renderer presents
// through the exact surface Qt associated with the embedded Vulkan window.
// Standalone Win32 callers may omit these handles and let the renderer own WSI.
bool renderVulkanDirectPresent(const Scene& s,const ShadowMap& sm,const Camera& cam,
                               int w,int h,void* nativeWindow,Stats& stats,std::wstring& error,
                               void* sharedVulkanInstance=nullptr,
                               uintptr_t sharedVulkanSurface=0);
bool renderVulkanEscargotSpirvDirectPresent(const Scene& s,const ShadowMap& sm,const Camera& cam,
    int w,int h,void* nativeWindow,const EscargotPacketBuild& packet,Stats& stats,
    std::wstring& error,void* sharedVulkanInstance=nullptr,uintptr_t sharedVulkanSurface=0);
// Renderer quality is a shared public API: embedded host software and the
// standalone Qt interface modify exactly the same settings. Each DX11 frame
// takes one atomic snapshot, preventing partial UI/worker configuration.
// Hardware availability may reduce actual MSAA samples (4 -> 2 -> 1).
enum class RasterQualityProfile:uint8_t{Performance=0,Balanced=1,High=2,Ultra=3};
struct RasterQualitySettings {
    uint32_t msaaSamples=4;          // 1, 2, 4, 8 (auto fallback if unsupported)
    uint32_t anisotropy=16;          // 1, 2, 4, 8, 16
    uint32_t lodQualityPercent=100;  // 50 .. 200; higher retains details farther
    bool frustumCulling=true;        // never changes pixel fidelity
    bool dynamicLod=true;            // Ultra disables reduction of distant assets
};
RasterQualitySettings rasterQualityProfile(RasterQualityProfile preset);
RasterQualitySettings rasterQualitySettings();
// Experimental geometry-aware probe illumination. Default OFF for legacy pixel parity.
// GUI may opt in independently; the renderer snapshots this at frame boundaries.
bool rasterHybridLightingEnabled();
void setRasterHybridLightingEnabled(bool enabled);
// Filmic shoulder control is independent of probe GI, and defaults OFF.
bool rasterFilmicTonemapEnabled();
void setRasterFilmicTonemapEnabled(bool enabled);
// Color-energy balance is independent of GI. Core OFF preserves old images.
bool rasterColorEnergyBalanceEnabled();
void setRasterColorEnergyBalanceEnabled(bool enabled);
float rasterColorExposure();
void setRasterColorExposure(float exposure);
// Selects scene-specific offline GI cache, reloaded on every explicit set.
void setRasterGiCachePath(const std::filesystem::path& path);
std::filesystem::path rasterGiCachePath();
bool rasterGiCacheLoaded();
bool setRasterQualitySettings(const RasterQualitySettings& settings,std::wstring& error);
// -1: follow existing opt-in environment variable (standalone benchmarks).
//  0: force native full resolution; 1: enable experimental peripheral mode.
// The GUI changes this atomic frame setting when the camera starts/stops moving.
void setRasterPeripheralMultiresOverride(int mode);
// Opt-in, atomically applied by the DX11 render worker; other backends are unchanged.
void setLumaTrace2Enabled(bool enabled);
// Scoped profile on the current GPU submission thread; 0 preserves benchmark environment flags.
int setLumaTraceProfileForCurrentThread(int profile) noexcept;
// GUI animation scale: 0=frozen, 24=normal sky, 240=accelerated 24h cycle.
// Headless benchmarks retain 1 for deterministic pixel parity.
void setRasterCloudTimeScale(float scale);
void setRasterCloudsEnabled(bool enabled);


// Experimental pipelined D3D11 readback. Enqueue issues an ordered frame render
// and CopyResource without waiting for CPU pixels; Receive returns the oldest
// submitted frame, preserving exact frame order. Call both on the same thread.
// Depth 1, 2 or 3, selected when queue is empty. Normal renderer stays
// synchronous and is unaffected unless this API is explicitly used.
bool enqueueDirectX11Preview(const Scene& s,const ShadowMap& sm,const Camera& cam,
    int w,int h,unsigned depth,std::wstring& error);
bool receiveDirectX11Preview(std::vector<uint32_t>& pixels,Stats& stats,
    std::wstring& error);
std::vector<uint32_t> upscaleBilinear(const std::vector<uint32_t>& src,int sw,int sh,int dw,int dh,unsigned threads);
std::vector<uint32_t> downsample2x(const std::vector<uint32_t>& src,int sw,int sh,unsigned threads);
bool avx2FmaAvailable() noexcept;
void primaryRays8Avx2(const Camera&,int,int,int,int,float,float,Ray*) noexcept;
bool intersectTriangles8Avx2(const Scene&,const Ray&,const uint32_t*,float,float*) noexcept;

V accumulatePointLightsAvx2(const Light*,size_t,V,V,float) noexcept;
V sampleRgb565Avx2(uint16_t,uint16_t,uint16_t,uint16_t,float,float,float,float) noexcept;
std::vector<uint32_t> antialiasEdges4(const std::vector<uint32_t>& src,int w,int h,unsigned threads,bool useAvx2=false);
std::vector<uint32_t> antialiasEdges4Avx2(const std::vector<uint32_t>& src,int w,int h,unsigned threads);
std::vector<uint32_t> bloomGlow(const std::vector<uint32_t>& src,int w,int h,unsigned threads,float strength=0.22f);
std::vector<uint32_t> denoiseBilateral(const std::vector<uint32_t>& src,int w,int h,unsigned threads);
}

