// CSE WARP V17 Vulkan Raster (experimental independent backend).
// Requires Vulkan API 1.3.204, native GPU raster of the existing Scene and Camera.
// Two paths: legacy offscreen QImage A/B tests, or native Win32 Vulkan swapchain.
// The direct path sends rendered GPU pixels to the window without CPU readback.
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef VK_USE_PLATFORM_WIN32_KHR
#define VK_USE_PLATFORM_WIN32_KHR 1
#endif
#include <windows.h>
// Windows legacy distance macros collide with the Escargot BVH traversal names.
#ifdef near
#undef near
#endif
#ifdef far
#undef far
#endif
#endif
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif
#include "m3d_engine.h"
#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_zshadow005.h"
#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_shadow_upload_rows.h"
#include "../../engine/render/function_profile.h"
#include "m3d_vulkan_mesh.h"
#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_object_occlusion.h"
#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_generic_instances.h"
#include "escargot_spirv/plan_session.h"
#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_surface_continuity.h"
#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_static_geometry_prepare.h"
#include "m3d_vulkan_version.h"
#include "m3d_vulkan_readback.h"
#include "m3d_vulkan_resources.h"
#include "m3d_vulkan_mips.h"
#include "khronos_capture.h"
#include "vulkan_dirty_policy.h"
#include "../weather/clouds.h"
#include "../atmosphere/atmosphere.h"
#include "../../engine/atmosphere/runtime_weather.h"
#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_raster_material.h"
#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_raster_material_cache.h"
#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_raster_light_pack.h"
#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_lt25_upload_memo.h"
#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_raster_lights.h"
#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_gi_bake.h"
#include <vulkan/vulkan.h>
#ifdef __ANDROID__
#include "../../experiments/android-vulkan/presentation_epoch.h"
#endif
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <cstdlib>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <numeric>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>
#if defined(__ANDROID__) && defined(__x86_64__) && defined(CSE_ANDROID_EMULATOR_TEST)
#include <QDebug>
#endif

namespace m3d {
#ifdef __ANDROID__
namespace { cse::android_wsi::PresentationEpoch androidPresentationEpoch; }
void setAndroidVulkanForeground(bool active) noexcept {androidPresentationEpoch.setForeground(active);}
bool androidVulkanForeground() noexcept {return (androidPresentationEpoch.snapshot()&1u)!=0;}
#endif
namespace {
namespace resources=vulkan::resources;
using resources::Buffer;
using resources::Texture;
using Clock=std::chrono::steady_clock;
template<class Handle>
Handle vulkanHandleFromBits(uintptr_t bits) noexcept{
    if constexpr(std::is_pointer_v<Handle>)return reinterpret_cast<Handle>(bits);
    else return static_cast<Handle>(bits);
}
using Vertex=vkmesh::GpuVertex;
constexpr uint32_t kMaxMaterials=256, kLights=64;
void vkcheck(VkResult code,const char* name) {
    if(code!=VK_SUCCESS)throw std::runtime_error(std::string(name)+" Vulkan error "+std::to_string(int(code)));
}
struct alignas(16) Uniforms {
    float eye[4]{},forward[4]{},right[4]{},up[4]{},sunDir[4]{},sky[4]{};
    float shadowBase[4]{},shadowRight[4]{},shadowUp[4]{},shadowDirection[4]{},shadowDualRight[4]{},shadowDualUp[4]{};
    float material[kMaxMaterials][4]{},emission[kMaxMaterials][4]{};
    float lightPos[kLights][4]{},lightRgb[kLights][4]{},lightCone[kLights][4]{},misc[4]{};
    float textureDetail[kMaxMaterials][4]{}; // x = protected layer, -1 for auto
    float skyZenith[4]{},skyHorizon[4]{},skyWind[4]{},skyViewport[4]{};
    float giOrigin[4]{},giInvSpan[4]{},giInfo[4]{};
    float atmosphereInfo[4]{};
    atmosphere::Lights atmosphereLights{};
    float shadowGlobal[4]{};
    float fogSettings[4]{};
};
static_assert(sizeof(Uniforms)%16==0,"std140 uniform size must be aligned");
// Keep existing Frame ABI (including atmosphere and vertex shaders).
// New per-frame storage avoids exceeding the guaranteed 16 KiB UBO range.
constexpr uint32_t kParityLights=raster_lights::maxLights;
struct alignas(16) RasterParityData {
    float diffuse[kMaxMaterials][4]{},specular[kMaxMaterials][4]{},glow[kMaxMaterials][4]{};
    float lightPos[kParityLights][4]{},lightRgb[kParityLights][4]{},lightCone[kParityLights][4]{};
    float controls[4]{}; // balanced, exposure, filmic, number of lights
};
static_assert(sizeof(RasterParityData)==24592,"std430 parity ABI");

struct Chunk {uint32_t first=0,count=0;V lo{},hi{};};
struct DrawRange {uint32_t first=0,count=0;};
template<typename Visible>
void collectVisibleRanges(const std::vector<Chunk>& chunks,std::vector<DrawRange>& ranges,Visible visible,bool merge){
    ranges.clear();
    for(const auto& chunk:chunks){
        if(!chunk.count||!visible(chunk))continue;
        if(merge && !ranges.empty() && uint64_t(ranges.back().first)+ranges.back().count==chunk.first &&
           uint64_t(ranges.back().count)+chunk.count<=UINT32_MAX)
            ranges.back().count+=chunk.count;
        else ranges.push_back({chunk.first,chunk.count});
    }
}
std::vector<uint32_t> spirv(const std::filesystem::path& file){
    std::ifstream in(file,std::ios::binary|std::ios::ate);
    if(!in)throw std::runtime_error("Missing Vulkan SPIR-V shader: "+file.u8string());
    const std::streamoff byteCount=static_cast<std::streamoff>(in.tellg());
    if(byteCount<=0||(byteCount%4)!=0)throw std::runtime_error("Invalid SPIR-V bytes: "+file.u8string());
    std::vector<uint32_t> result(static_cast<size_t>(byteCount)/4u);
    in.seekg(0);in.read(reinterpret_cast<char*>(result.data()),static_cast<std::streamsize>(byteCount));
    if(!in)throw std::runtime_error("Incomplete SPIR-V shader: "+file.u8string());
    return result;
}
std::filesystem::path shaderFile(const char* name){
    std::vector<std::filesystem::path> roots;
#ifdef _WIN32
    wchar_t exe[MAX_PATH]{};
    if(GetModuleFileNameW(nullptr,exe,MAX_PATH)){
        auto p=std::filesystem::path(exe).parent_path();
        roots.push_back(p/"vulkan");
        roots.push_back(p);
    }
#elif defined(__linux__)
    std::error_code ec;
    const auto exe=std::filesystem::read_symlink("/proc/self/exe",ec);
    if(!ec){roots.push_back(exe.parent_path()/"vulkan");roots.push_back(exe.parent_path());}
#elif defined(__APPLE__)
    uint32_t executableSize=0;
    (void)_NSGetExecutablePath(nullptr,&executableSize);
    if(executableSize){
        std::vector<char> executable(executableSize);
        if(_NSGetExecutablePath(executable.data(),&executableSize)==0){
            std::error_code ec;
            auto path=std::filesystem::weakly_canonical(executable.data(),ec);
            if(ec)path=std::filesystem::path(executable.data());
            roots.push_back(path.parent_path()/"vulkan");
            roots.push_back(path.parent_path());
        }
    }
#endif
    roots.push_back(std::filesystem::current_path()/"vulkan");
    roots.push_back(std::filesystem::current_path());
    for(const auto& root:roots)if(std::filesystem::exists(root/name))return root/name;
    throw std::runtime_error(std::string("Vulkan shader not installed: ")+name);
}
uint32_t rgba8(uint32_t rgb) {
    // ColorLevel holds 0x00RRGGBB. Vk RGBA8 expects R in least-significant byte.
    return (rgb>>16&255u)|((rgb>>8&255u)<<8)|((rgb&255u)<<16)|0xff000000u;
}
uint32_t unpack565(uint16_t c){
    return ((uint32_t(c>>11&31)*255/31)<<16)|
           ((uint32_t(c>>5&63)*255/63)<<8)|
            (uint32_t(c&31)*255/31);
}
template<typename T>const T* nearestLevel(const std::vector<T>& levels,uint32_t size) {
    if(levels.empty())return nullptr;
    const T* found=&levels.front();
    for(const T& level:levels)
       if(level.size>0 && (found->size==0 || std::abs(int(level.size)-int(size))<std::abs(int(found->size)-int(size))))
           found=&level;
    return found;
}
class VulkanRaster final {
    // Only the direct renderer creates a surface and swapchain. The existing
    // preview/benchmark renderer remains completely offscreen.
    void* presentWindow_=nullptr;
    VkSurfaceKHR displaySurface_=VK_NULL_HANDLE;
    VkSwapchainKHR swapchain_=VK_NULL_HANDLE;
    struct RetiredSwapchain {
        VkSwapchainKHR handle=VK_NULL_HANDLE;
        std::vector<VkSemaphore> presentSemaphores;
    };
    std::vector<RetiredSwapchain> retiredSwapchains_;
    std::vector<VkImage> swapImages_;
    std::vector<VkSemaphore> imageReady_;
    VkSemaphore imageAcquired_=VK_NULL_HANDLE;
    VkFence imageAcquiredFence_=VK_NULL_HANDLE;
    VkExtent2D swapExtent_{};
    VkFormat swapFormat_=VK_FORMAT_UNDEFINED;
    bool swapDirty_=false;
    // Khronos' pre-maintenance1 retirement pattern: old swapchains and their
    // present-wait semaphores survive until the first image from the new chain
    // has itself been presented and reacquired.
    bool retireMarkerPending_=false;
    uint32_t retireMarkerImage_=UINT32_MAX;
    VkPresentModeKHR swapMode_=VK_PRESENT_MODE_FIFO_KHR;
    VkInstance instance_=VK_NULL_HANDLE;
    bool ownsInstance_=true;
    bool ownsSurface_=true;
    VkPhysicalDevice physical_=VK_NULL_HANDLE;
    VkDevice device_=VK_NULL_HANDLE;
    VkQueue queue_=VK_NULL_HANDLE;
    uint32_t family_=0;
    VkPhysicalDeviceMemoryProperties memoryTypes_{};
    VkPhysicalDeviceProperties props_{};
    VkPhysicalDeviceFeatures features_{};
    bool indirectSupported_=false,indirectBoundsDirty_=true;
    VkDescriptorSetLayout indirectLayout_=VK_NULL_HANDLE;
    VkDescriptorPool indirectPool_=VK_NULL_HANDLE;
    VkPipelineLayout indirectPipelineLayout_=VK_NULL_HANDLE;
    VkPipeline indirectPipeline_=VK_NULL_HANDLE;
    VkDescriptorSet indirectSet_=VK_NULL_HANDLE;
    Buffer indirectBounds_{},indirectCommands_{};
    uint32_t indirectMeshCount_=0,indirectBoxCount_=0,indirectFoliageCount_=0;
    VkCommandPool commands_=VK_NULL_HANDLE;
    VkCommandBuffer cmd_=VK_NULL_HANDLE;
    VkFence fence_=VK_NULL_HANDLE;
    VkQueryPool queries_=VK_NULL_HANDLE;
    VkRenderPass renderPass_=VK_NULL_HANDLE;
    VkPipelineLayout layout_=VK_NULL_HANDLE;
    VkPipeline opaquePipeline_=VK_NULL_HANDLE,alphaPipeline_=VK_NULL_HANDLE,boxPipeline_=VK_NULL_HANDLE,foliagePipeline_=VK_NULL_HANDLE;
    VkPipeline depthOpaque_=VK_NULL_HANDLE,depthBox_=VK_NULL_HANDLE,depthFoliage_=VK_NULL_HANDLE;
    VkPipeline skyPipeline_=VK_NULL_HANDLE,atmospherePipeline_=VK_NULL_HANDLE;
    VkPipelineCache pipelineCache_=VK_NULL_HANDLE;
    VkDescriptorPool descriptorPool_=VK_NULL_HANDLE;
    VkDescriptorSetLayout descriptorLayout_=VK_NULL_HANDLE;
    VkDescriptorSet descriptor_=VK_NULL_HANDLE;
    VkSampler albedoSampler_=VK_NULL_HANDLE,protectedSampler_=VK_NULL_HANDLE,shadowSampler_=VK_NULL_HANDLE;
    // Optional Z-Escargot-SPIR-V resources. They are created only after an opt-in frame.
    VkDescriptorSetLayout escargotDescriptorLayout_=VK_NULL_HANDLE;
    VkDescriptorPool escargotDescriptorPool_=VK_NULL_HANDLE;
    VkDescriptorSet escargotDescriptor_=VK_NULL_HANDLE;
    VkPipelineLayout escargotPipelineLayout_=VK_NULL_HANDLE;
    VkRenderPass escargotRenderPass_=VK_NULL_HANDLE;
    VkPipeline escargotRasterPipeline_=VK_NULL_HANDLE,escargotRasterAlphaPipeline_=VK_NULL_HANDLE;
    VkPipeline escargotResidentPipeline_=VK_NULL_HANDLE,escargotResidentAlphaPipeline_=VK_NULL_HANDLE;
    VkSampler escargotSampler_=VK_NULL_HANDLE,escargotTextureSampler_=VK_NULL_HANDLE;
    bool escargotPipelinesReady_=false,receiverGeometryEnabled_=false;
    std::array<Texture,4> escargotColor_{},escargotDepth_{};
    std::array<VkFramebuffer,4> escargotFramebuffer_{};
    uint32_t escargotTargetWidth_=0,escargotTargetHeight_=0;
    uint64_t escargotUploadedPlanKey_=0,escargotUploadedSceneIdentity_=0,escargotUploadedSceneRevision_=0;
    const Scene* escargotUploadedScene_=nullptr;
    bool escargotPlanUploaded_=false;
    uint64_t escargotUploadedGeometryRevision_=0,escargotUploadedMaterialRevision_=0;
    std::vector<EscargotResidentBlock> escargotUploadedOriginalBlocks_;
    Buffer receiverIds_,transparentReceiver_,escargotSource_,escargotBlocks_,escargotReceiverMap_,escargotReceiverData_;
    VkDeviceSize escargotSourceRange_=0,escargotBlocksRange_=0,escargotReceiverMapRange_=0;
    std::vector<uint32_t> glassReceiverIds_;
    std::vector<EscargotResidentBlock> residentBlocks_;
    Texture color_,msColor_,depth_,albedo_,surface_,shadow_,shadowEdge_,detailAlbedo_,detailSurface_;
    Texture gi0_,gi1_;
    VkSampler giSampler_=VK_NULL_HANDLE;
    gibake::Table giTable_{};
    std::filesystem::path giPath_{};
    uint64_t giSceneHash_=0,giSceneIdentity_=0,giSceneRevision_=~uint64_t(0);
    const Scene* giScenePointer_=nullptr;
    bool giAvailable_=false,gi0Uploaded_=false,gi1Uploaded_=false;
    int giHour0_=-1,giHour1_=-1;
    float giMix_=0.f;
    VkFramebuffer framebuffer_=VK_NULL_HANDLE;
    Buffer vertices_,indices_,transparent_,boxTemplate_,boxInstances_,foliageTemplate_,foliageInstances_,uniform_,parity_,readback_;
    raster_material::PreparedCache materialCache_;
    raster_lights::PackedCache lightPack050_;
    RasterParityData packedParity050_{};
    bool parityMaterialsValid050_=false,parityLightsValid050_=false;
    // Upload history belongs to the physical buffer in each in-flight slot.
    using ParityMemo=lt25::UploadMemo<RasterParityData>;
    std::unique_ptr<ParityMemo> parityMemo_;
    uint32_t vertexCount_=0,indexCount_=0,transparentCount_=0,boxCount_=0,foliageCount_=0,foliageTemplateCount_=0;
    bool staticGeometryPrepared_=false; double geometryPrepareMs_=0.,geometryUploadMs_=0.;
    std::size_t sourceVertexCount_=0,uniqueVertexCount_=0;
    std::vector<vkmesh::TransparentTriangle> glass_;
    surface_continuity::TransparentSort glassSort_;
    std::vector<uint32_t> glassUploaded006_;
    uint64_t glassRevision006_=0,glassUploadedRevision006_=~uint64_t(0);
    std::vector<Chunk> chunks_,boxChunks_,foliageChunks_;
    std::vector<DrawRange> visibleMesh_,visibleBoxes_,visibleFoliage_;
    Buffer packedBoxes002_{};
    bool v18BoxCache_=false;
    uint64_t v18BoxRevision_=0;
    std::vector<vkmesh::BoxInstance> v18Boxes_;
    std::vector<uint32_t> v18BoxFirst_;
    std::array<float,4> v18GroundBounds_{};
    std::vector<vkmesh::BoxInstance> packedSource002_;
    bool mergeVisibleDraws_=false;
    std::vector<uint32_t> stagingColors_;
    std::array<int32_t,kMaxMaterials> protectedLayer_{};
    uint32_t width_=0,height_=0;
    uint64_t sceneIdentity_=0,sceneRevision_=~uint64_t(0);
    size_t sceneObjects_=0,sceneMaterials_=0;
    const Scene* scenePointer_=nullptr;
    vkdirty::Key sceneKey_{};
    // Persistent CPU copy and mapped instance buffer for mutable opaque boxes.
    // Identical sizes/materials mean only altered 48-byte instances are written.
    std::vector<vkmesh::BoxInstance> boxCpuCache_;
    std::array<float,4> cachedGroundBounds_{};
    bool fastBoxCache_=false;
    static std::array<float,4> groundBounds(const Scene& scene){
        // Authored scenes do not use the legacy grid. Moving an object beyond
        // the old grid bounds must not invalidate their raster geometry.
        if(scene.finiteGround || scene.obj.empty())return {};
        if(!scene.sourceObjects.empty() && scene.root>=0 && size_t(scene.root)<scene.node.size()){
            const auto& root=scene.node[size_t(scene.root)];
            return {std::floor(root.mn.x-4.f),std::ceil(root.mx.x+4.f),
                    std::floor(root.mn.z-4.f),std::ceil(root.mx.z+4.f)};
        }
        float minX=scene.obj.front().mn.x,maxX=scene.obj.front().mx.x;
        float minZ=scene.obj.front().mn.z,maxZ=scene.obj.front().mx.z;
        for(const auto& obj:scene.obj){
            minX=std::min(minX,obj.mn.x);maxX=std::max(maxX,obj.mx.x);
            minZ=std::min(minZ,obj.mn.z);maxZ=std::max(maxZ,obj.mx.z);
        }
        return {std::floor(minX-4.f),std::ceil(maxX+4.f),
                std::floor(minZ-4.f),std::ceil(maxZ+4.f)};
    }
    static bool incrementalEnabled(){
        const char* disabled=std::getenv("CSE_WARP_VK_OPT_INCREMENTAL");
        return !disabled || std::strcmp(disabled,"0")!=0;
    }
    static vkdirty::Key sceneKey(const Scene& s){
        return {&s,s.gpuCacheIdentity,s.gpuCacheRevision,
                s.gpuGeometryRevision,s.gpuMaterialRevision,s.gpuParametersRevision,
                s.obj.size(),s.mat.size()};
    }
    uint64_t shadowImmutableSerial_=0;
    std::vector<std::array<float,4>> shadowEdgeUploadCache_;
    std::vector<float> shadowDepthUploadCache_;
    uint32_t shadowSize_=0,shadowWidth_=0;int shadowR16Support_=-1;bool shadowCompact_=false;float shadowDepthScale_=1.f;
    std::string adapter_;
    bool bgraReadback_=false;
    bool srgbColorEnabled_=false;
    VkFormat colorFormat_=VK_FORMAT_R8G8B8A8_UNORM;
    bool started_=false;
    bool depthPrepassEnabled_=false;
    uint32_t msaaSetting_=2;
    RasterQualitySettings configuredQuality_{};
    float anisotropyActual_=1.f;
    bool cullingEnabled_=true;
    ObjectOcclusion objectHiZ_;
    GenericInstances generic_;
    RasterUpdates rasterUpdates_;
    uint64_t rasterRevision_=0,rasterCacheRevision_=0,rasterLayoutRevision_=0;
    std::array<float,4> rasterGroundBounds_{};
    const uint32_t* rasterReceiverData_=nullptr;
    size_t rasterReceiverCount_=0;
    Buffer genericVertices_{},genericTransforms_{};
    VkPipeline genericPipeline_=VK_NULL_HANDLE,depthGeneric_=VK_NULL_HANDLE;
    VkSampleCountFlagBits msaaSamples_=VK_SAMPLE_COUNT_1_BIT;
    VkFormat depthFormat_=VK_FORMAT_D32_SFLOAT;
    // Two GPU frames in flight without modifying the established shading path.
    // All per-frame mutable state is owned by the slot rather than shared.
    // Static meshes and material textures are reused; mutation drains pending
    // frames before freeing or rewriting a shared GPU resource.
    struct FrameSlot {
        VkCommandPool commands=VK_NULL_HANDLE;
        VkCommandBuffer cmd=VK_NULL_HANDLE;
        VkFence fence=VK_NULL_HANDLE;
        VkFence acquiredFence=VK_NULL_HANDLE;
        VkQueryPool queries=VK_NULL_HANDLE;
        VkSemaphore acquired=VK_NULL_HANDLE;
        VkDescriptorSet descriptor=VK_NULL_HANDLE;
        VkFramebuffer framebuffer=VK_NULL_HANDLE;
        Texture color{},msColor{},depth{};
        Buffer readback{},transparent{},uniform{},parity{},packedBoxes002{},indirectCommands{};
        std::unique_ptr<ParityMemo> parityMemo;
        VkDescriptorSet indirectSet=VK_NULL_HANDLE;
        std::vector<uint32_t> glassUploaded006;
        uint64_t glassUploadedRevision006=~uint64_t(0);
        uint32_t width=0,height=0;
        bool pending=false,descriptorReady=false;
    };
    std::array<FrameSlot,2> frameSlots_{};
    bool asyncFrames_=false,frameSlotsReady_=false;
    int activeSlot_=0;
    uint64_t submittedFrames_=0;
    bool activePending_=false,activeDescriptorReady_=false;
    double frameRetireWaitMs_=0.0,frameDrainWaitMs_=0.0;
    Stats completedGpuStats_{};
    void swapSlot(FrameSlot& slot){
        using std::swap;
        swap(commands_,slot.commands);swap(cmd_,slot.cmd);
        swap(fence_,slot.fence);swap(imageAcquiredFence_,slot.acquiredFence);
        swap(queries_,slot.queries);
        swap(imageAcquired_,slot.acquired);swap(descriptor_,slot.descriptor);
        swap(framebuffer_,slot.framebuffer);
        swap(color_,slot.color);swap(msColor_,slot.msColor);swap(depth_,slot.depth);
        swap(readback_,slot.readback);swap(transparent_,slot.transparent);swap(packedBoxes002_,slot.packedBoxes002);
        swap(indirectCommands_,slot.indirectCommands);swap(indirectSet_,slot.indirectSet);
        swap(glassUploaded006_,slot.glassUploaded006);swap(glassUploadedRevision006_,slot.glassUploadedRevision006);
        swap(uniform_,slot.uniform);swap(parity_,slot.parity);
        swap(parityMemo_,slot.parityMemo);
        swap(width_,slot.width);swap(height_,slot.height);
        swap(activePending_,slot.pending);
        swap(activeDescriptorReady_,slot.descriptorReady);
    }
    void collectCompletedGpuTiming(){
        uint64_t stamp[3]{};
        if(vkGetQueryPoolResults(device_,queries_,0,3,sizeof(stamp),stamp,
                                 sizeof(uint64_t),VK_QUERY_RESULT_64_BIT)==VK_SUCCESS &&
           stamp[2]>=stamp[1] && stamp[1]>=stamp[0]){
            const double period=double(props_.limits.timestampPeriod)*1e-6;
            completedGpuStats_.gpuDrawMs=double(stamp[1]-stamp[0])*period;
            completedGpuStats_.gpuTransferMs=double(stamp[2]-stamp[1])*period;
            completedGpuStats_.gpuTotalMs=double(stamp[2]-stamp[0])*period;
            completedGpuStats_.gpuTimingValid=true;
        }
    }
    void waitActiveSlot(){
        if(!activePending_)return;
        vkcheck(vkWaitForFences(device_,1,&fence_,VK_TRUE,UINT64_MAX),
                "retire in-flight frame");
        collectCompletedGpuTiming();
        activePending_=false;
    }
    void useFrameSlot(int slot){
        if(activeSlot_==slot)return;
        swapSlot(frameSlots_[activeSlot_]);
        swapSlot(frameSlots_[slot]);
        activeSlot_=slot;
        const auto before=Clock::now();
        waitActiveSlot();
        frameRetireWaitMs_=ms(before,Clock::now());
    }
    void drainPendingFrames(){
        if(!asyncFrames_ || !frameSlotsReady_)return;
        // Expensive only for actual geometry/material/light resource changes,
        // never for camera movement through a static scene.
        const auto before=Clock::now();
        // Scene buffers are read by graphics submissions. Waiting for their
        // fences retires those reads without draining the presentation engine.
        waitActiveSlot();
        for(auto& slot:frameSlots_){
            if(!slot.pending)continue;
            vkcheck(vkWaitForFences(device_,1,&slot.fence,VK_TRUE,UINT64_MAX),"retire scene readers");
            slot.pending=false;
        }
        frameDrainWaitMs_=ms(before,Clock::now());
    }
    void allocateSecondFrame(){
        if(!asyncFrames_ || frameSlotsReady_)return;
        swapSlot(frameSlots_[0]); // preserve configured first slot
        VkCommandPoolCreateInfo ci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        ci.queueFamilyIndex=family_;
        vkcheck(vkCreateCommandPool(device_,&ci,nullptr,&commands_),"second-frame pool");
        VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ca.commandPool=commands_;ca.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;ca.commandBufferCount=1;
        vkcheck(vkAllocateCommandBuffers(device_,&ca,&cmd_),"second-frame commands");
        VkFenceCreateInfo fc{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        vkcheck(vkCreateFence(device_,&fc,nullptr,&fence_),"second-frame fence");
        VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
        qi.queryType=VK_QUERY_TYPE_TIMESTAMP;qi.queryCount=3;
        vkcheck(vkCreateQueryPool(device_,&qi,nullptr,&queries_),"second-frame timestamps");
        VkSemaphoreCreateInfo sem{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        vkcheck(vkCreateSemaphore(device_,&sem,nullptr,&imageAcquired_),"second-frame image acquired");
        VkFenceCreateInfo acquiredFence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        vkcheck(vkCreateFence(device_,&acquiredFence,nullptr,&imageAcquiredFence_),
                "second-frame image acquired fence");
        uniform_=buffer(sizeof(Uniforms),VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
        if(parityMemo_)parityMemo_->invalidate();
        parity_=buffer(sizeof(RasterParityData),VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
        VkDescriptorSetAllocateInfo da{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        da.descriptorPool=descriptorPool_;da.descriptorSetCount=1;da.pSetLayouts=&descriptorLayout_;
        vkcheck(vkAllocateDescriptorSets(device_,&da,&descriptor_),"second-frame descriptor");
        swapSlot(frameSlots_[1]); // both slots stored, current empty
        swapSlot(frameSlots_[0]); // restore first slot
        frameSlotsReady_=true;
        std::clog<<"[CSE WARP Vulkan] Two frames in flight enabled (separate targets/UBO/queries/fences)\n";
    }
    static double ms(Clock::time_point start,Clock::time_point end) {
        return std::chrono::duration<double,std::milli>(end-start).count();
    }
    uint32_t type(uint32_t bits,VkMemoryPropertyFlags required,bool cache=false)const {
        return resources::findMemoryType(memoryTypes_,bits,required,cache);
    }
    Buffer buffer(VkDeviceSize bytes,VkBufferUsageFlags usage,VkMemoryPropertyFlags flags,bool preferCached=false){
        return resources::createBuffer(device_,memoryTypes_,bytes,usage,flags,preferCached);
    }
    void flush(Buffer& b){resources::flushBuffer(device_,b);}
    void invalidate(Buffer& b){resources::invalidateBuffer(device_,b);}
    void free(Buffer& b){resources::destroyBuffer(device_,b);}
    Texture image(uint32_t w,uint32_t h,uint32_t layers,VkFormat format,
                  VkImageUsageFlags usage,VkImageAspectFlags aspect,bool forceArrayView=false,
                  uint32_t mipLevels=1,VkSampleCountFlagBits samples=VK_SAMPLE_COUNT_1_BIT){
        return resources::createImage(device_,memoryTypes_,w,h,layers,format,usage,aspect,
                                      forceArrayView,mipLevels,samples);
    }
    Texture image3D(uint32_t w,uint32_t h,uint32_t d){
#ifdef __APPLE__
        // Keep RGBA32F and trilinear sampling: unsupported hardware must fail
        // explicitly rather than silently lower GI precision or disable it.
        constexpr VkFormat format=VK_FORMAT_R32G32B32A32_SFLOAT;
        constexpr VkImageUsageFlags usage=VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        VkFormatProperties formatProperties{};
        vkGetPhysicalDeviceFormatProperties(physical_,format,&formatProperties);
        constexpr VkFormatFeatureFlags required=VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT|
            VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT|VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
        if((formatProperties.optimalTilingFeatures&required)!=required)
            throw std::runtime_error("GI 3D RGBA32F sampled/linear/transfer format unsupported on macOS");
        VkImageFormatProperties limits{};
        vkcheck(vkGetPhysicalDeviceImageFormatProperties(physical_,format,VK_IMAGE_TYPE_3D,
            VK_IMAGE_TILING_OPTIMAL,usage,0,&limits),"GI 3D RGBA32F image capabilities");
        if(!w||!h||!d||w>limits.maxExtent.width||h>limits.maxExtent.height||d>limits.maxExtent.depth||
           !(limits.sampleCounts&VK_SAMPLE_COUNT_1_BIT))
            throw std::runtime_error("GI 3D dimensions or sample count unsupported on macOS");
#endif
        return resources::createImage3D(device_,memoryTypes_,w,h,d);
    }
    void uploadProbe(Texture& t,const float* data,size_t bytes,bool uploaded){
        Buffer stage=buffer(VkDeviceSize(bytes),VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
        memcpy(stage.mapped,data,bytes);flush(stage);
        begin();
        barrier(t,uploaded?VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:VK_IMAGE_LAYOUT_UNDEFINED,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                uploaded?VK_ACCESS_SHADER_READ_BIT:0,VK_ACCESS_TRANSFER_WRITE_BIT,
                uploaded?VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT:VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                VK_PIPELINE_STAGE_TRANSFER_BIT);
        VkBufferImageCopy region{};
        region.imageSubresource.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
        region.imageSubresource.layerCount=1;
        region.imageExtent={t.width,t.height,t.depth};
        vkCmdCopyBufferToImage(cmd_,stage.handle,t.image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&region);
        barrier(t,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT,
                VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        submit();free(stage);
    }
    void ensureGI(const Scene& scene){
        giAvailable_=false;
        if(!rasterHybridLightingEnabled())return;
        const auto path=rasterGiCachePath();
        if(path.empty())return;
        const bool changed=path!=giPath_||giScenePointer_!=&scene||
            giSceneIdentity_!=scene.gpuCacheIdentity||
            giSceneRevision_!=scene.gpuCacheRevision||scene.gpuCacheIdentity==0;
        if(changed){
            giScenePointer_=&scene;giSceneIdentity_=scene.gpuCacheIdentity;
            giSceneRevision_=scene.gpuCacheRevision;
            const uint64_t hash=gibake::signature(scene);
            giPath_=path;giSceneHash_=hash;
            giTable_=gibake::Table{};
            gibake::Table candidate;std::string reason;
            if(gibake::readFile(path,candidate,reason)&&candidate.valid()&&
                candidate.sceneHash==hash&&candidate.nx<=128&&
                candidate.ny<=128&&candidate.nz<=128){
                VkFormatProperties p{};
                vkGetPhysicalDeviceFormatProperties(physical_,VK_FORMAT_R32G32B32A32_SFLOAT,&p);
                constexpr VkFormatFeatureFlags required=VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT|
                    VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
                if((p.optimalTilingFeatures&required)==required)
                    giTable_=std::move(candidate);
                else std::clog<<"[CSE WARP Vulkan] GPU cannot linearly filter GI 3D float textures\n";
            }else std::clog<<"[CSE WARP Vulkan] GI cache absent, invalid or different scene\n";
            giHour0_=giHour1_=-1;
            if(giTable_.valid()&&(gi0_.width!=giTable_.nx||gi0_.height!=giTable_.ny||
                                   gi0_.depth!=giTable_.nz)){
                free(gi0_);free(gi1_);
                gi0_=image3D(giTable_.nx,giTable_.ny,giTable_.nz);
                gi1_=image3D(giTable_.nx,giTable_.ny,giTable_.nz);
                gi0Uploaded_=gi1Uploaded_=false;
            }
        }
        if(!giTable_.valid())return;
        unsigned h0=0,h1=0;float mix=0;
        gibake::hourIndices(giTable_,solarHour,h0,h1,mix);
        const size_t frame=giTable_.voxelCount()*4;
        if(giHour0_!=int(h0)){
            uploadProbe(gi0_,giTable_.rgba.data()+size_t(h0)*frame,
                        frame*sizeof(float),gi0Uploaded_);
            gi0Uploaded_=true;giHour0_=int(h0);
        }
        if(giHour1_!=int(h1)){
            uploadProbe(gi1_,giTable_.rgba.data()+size_t(h1)*frame,
                        frame*sizeof(float),gi1Uploaded_);
            gi1Uploaded_=true;giHour1_=int(h1);
        }
        giMix_=mix;giAvailable_=true;updateDescriptors();
    }
    void free(Texture& t){resources::destroyTexture(device_,t);}

    void destroyRetiredSwapchains(){
        for(auto& retired:retiredSwapchains_){
            for(VkSemaphore semaphore:retired.presentSemaphores)
                if(semaphore)vkDestroySemaphore(device_,semaphore,nullptr);
            if(retired.handle)vkDestroySwapchainKHR(device_,retired.handle,nullptr);
        }
        retiredSwapchains_.clear();
        retireMarkerPending_=false;
        retireMarkerImage_=UINT32_MAX;
    }
    // Pixels are presented by Vulkan, not by a QImage or CPU-mediated upload.
    // The existing offscreen render pass remains intact and is blitted GPU-to-GPU.
    void createSwapchain(uint32_t preferredW,uint32_t preferredH){
        if(!displaySurface_)return;
        VkSurfaceCapabilitiesKHR caps{};
        vkcheck(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical_,displaySurface_,&caps),
                "surface capabilities");
        if(!(caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT))
            throw std::runtime_error("Win32 surface cannot accept Vulkan GPU transfer destination");
        VkExtent2D extent=caps.currentExtent;
        if(extent.width==UINT32_MAX){
            extent.width=std::max(caps.minImageExtent.width,
                         std::min(preferredW,caps.maxImageExtent.width));
            extent.height=std::max(caps.minImageExtent.height,
                          std::min(preferredH,caps.maxImageExtent.height));
        }
        if(extent.width==0||extent.height==0)
            throw std::runtime_error("Native Vulkan viewport has no visible pixels");
        if(swapchain_&&!swapDirty_&&swapExtent_.width==extent.width&&
           swapExtent_.height==extent.height)return;

        uint32_t nFormats=0;
        vkcheck(vkGetPhysicalDeviceSurfaceFormatsKHR(physical_,displaySurface_,&nFormats,nullptr),
                "surface format count");
        if(!nFormats)throw std::runtime_error("No Vulkan swapchain surface format");
        std::vector<VkSurfaceFormatKHR> formats(nFormats);
        vkcheck(vkGetPhysicalDeviceSurfaceFormatsKHR(physical_,displaySurface_,&nFormats,formats.data()),
                "surface formats");
        VkSurfaceFormatKHR chosen{};
        for(const auto& f:formats){
            if(f.colorSpace!=VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)continue;
            if(f.format!=VK_FORMAT_B8G8R8A8_SRGB&&
               f.format!=VK_FORMAT_R8G8B8A8_SRGB)continue;
            VkFormatProperties properties{};
            vkGetPhysicalDeviceFormatProperties(physical_,f.format,&properties);
            if(properties.optimalTilingFeatures&VK_FORMAT_FEATURE_BLIT_DST_BIT){
                chosen=f;break;
            }
        }
        // Preserve sRGB. Do not silently substitute UNORM (would darken all
        // pixels after the hardware sRGB framebuffer conversion).
        if(chosen.format==VK_FORMAT_UNDEFINED)
            throw std::runtime_error("No sRGB transfer-destination swapchain; use existing QImage mode");
        VkFormatProperties sourceProperties{};
        vkGetPhysicalDeviceFormatProperties(physical_,colorFormat_,&sourceProperties);
        if(!(sourceProperties.optimalTilingFeatures&VK_FORMAT_FEATURE_BLIT_SRC_BIT))
            throw std::runtime_error("GPU cannot blit Vulkan sRGB color to display");

        uint32_t nModes=0;
        vkcheck(vkGetPhysicalDeviceSurfacePresentModesKHR(physical_,displaySurface_,&nModes,nullptr),
                "surface present-mode count");
        std::vector<VkPresentModeKHR> modes(nModes);
        if(nModes)vkcheck(vkGetPhysicalDeviceSurfacePresentModesKHR(physical_,displaySurface_,&nModes,
                                                                    modes.data()),"present modes");
        // Prefer uncapped native presentation. FIFO is the only mandatory mode.
        // An explicit IMMEDIATE benchmark request must not silently fall back.
        VkPresentModeKHR mode=VK_PRESENT_MODE_FIFO_KHR;
        const char* requestedMode=std::getenv("CSE_WARP_VK_BENCH_PRESENT_MODE");
        const bool immediate=std::find(modes.begin(),modes.end(),VK_PRESENT_MODE_IMMEDIATE_KHR)!=modes.end();
        const bool mailbox=std::find(modes.begin(),modes.end(),VK_PRESENT_MODE_MAILBOX_KHR)!=modes.end();
        if(requestedMode&&std::strcmp(requestedMode,"IMMEDIATE")==0){
            if(!immediate)throw std::runtime_error("VSync OFF benchmark requires Vulkan IMMEDIATE present mode (unsupported by driver)");
            mode=VK_PRESENT_MODE_IMMEDIATE_KHR;
        }else if(!requestedMode||!*requestedMode){
            if(immediate)mode=VK_PRESENT_MODE_IMMEDIATE_KHR;
            else if(mailbox)mode=VK_PRESENT_MODE_MAILBOX_KHR;
        }else if(std::strcmp(requestedMode,"FIFO")!=0&&mailbox)
            mode=VK_PRESENT_MODE_MAILBOX_KHR;
        uint32_t requestedImages=3;
        if(const char* n=std::getenv("CSE_WARP_VK_BENCH_SWAP_IMAGES")){
            if(std::strcmp(n,"2")==0)requestedImages=2;
            else if(std::strcmp(n,"3")!=0)throw std::runtime_error("CSE_WARP_VK_BENCH_SWAP_IMAGES accepts 2 or 3");
        }
        const uint32_t imageCount=std::max(caps.minImageCount,requestedImages);
        uint32_t actualCount=caps.maxImageCount?
            std::min(imageCount,caps.maxImageCount):imageCount;
        VkCompositeAlphaFlagBitsKHR alpha=VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        if(!(caps.supportedCompositeAlpha&alpha)){
            for(VkCompositeAlphaFlagBitsKHR candidate:{
                VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
                VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR,
                VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR}){
                if(caps.supportedCompositeAlpha&candidate){alpha=candidate;break;}
            }
        }
        VkSwapchainCreateInfoKHR ci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
        ci.surface=displaySurface_;ci.minImageCount=actualCount;
        ci.imageFormat=chosen.format;ci.imageColorSpace=chosen.colorSpace;
        ci.imageExtent=extent;ci.imageArrayLayers=1;
        ci.imageUsage=VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        ci.imageSharingMode=VK_SHARING_MODE_EXCLUSIVE;
        ci.preTransform=caps.currentTransform;
        ci.compositeAlpha=alpha;ci.presentMode=mode;ci.clipped=VK_TRUE;
        ci.oldSwapchain=swapchain_;
        VkSwapchainKHR newSwapchain=VK_NULL_HANDLE;
        vkcheck(vkCreateSwapchainKHR(device_,&ci,nullptr,&newSwapchain),"create WSI swapchain");
        if(swapchain_){
            // vkDeviceWaitIdle does not prove that the presentation engine has
            // consumed every present-wait semaphore. Keep the retired chain and
            // its semaphores until a new-chain present has completed and its
            // image is reacquired (tracked by acquireSwapImage below).
            retiredSwapchains_.push_back({swapchain_,std::move(imageReady_)});
            imageReady_.clear();
        }
        swapchain_=newSwapchain;
        retireMarkerPending_=!retiredSwapchains_.empty();
        retireMarkerImage_=UINT32_MAX;
        uint32_t nImages=0;
        vkcheck(vkGetSwapchainImagesKHR(device_,swapchain_,&nImages,nullptr),
                "swapchain image count");
        swapImages_.resize(nImages);
        vkcheck(vkGetSwapchainImagesKHR(device_,swapchain_,&nImages,swapImages_.data()),
                "swapchain image list");
        imageReady_.resize(nImages,VK_NULL_HANDLE);
        VkSemaphoreCreateInfo sem{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        for(auto& slot:imageReady_)
            vkcheck(vkCreateSemaphore(device_,&sem,nullptr,&slot),"per-image present semaphore");
        swapExtent_=extent;swapFormat_=chosen.format;swapMode_=mode;swapDirty_=false;
        std::clog<<"[CSE WARP Vulkan] DIRECT DISPLAY via Win32 Vulkan swapchain: "
                 <<extent.width<<"x"<<extent.height
                 <<" images="<<nImages<<" mode="<<(mode==VK_PRESENT_MODE_IMMEDIATE_KHR?"IMMEDIATE":mode==VK_PRESENT_MODE_MAILBOX_KHR?"MAILBOX":"FIFO")
                 <<" GPU blit, no QImage, no mapped readback\n";
    }
    uint32_t acquireSwapImage(){
        uint32_t index=0;
        auto acquire=[&]{
            vkcheck(vkResetFences(device_,1,&imageAcquiredFence_),
                    "reset swapchain acquire retirement fence");
            return vkAcquireNextImageKHR(device_,swapchain_,UINT64_MAX,
                                         imageAcquired_,imageAcquiredFence_,&index);
        };
        VkResult status=acquire();
        if(status==VK_ERROR_OUT_OF_DATE_KHR){
            swapDirty_=true;
            createSwapchain(swapExtent_.width,swapExtent_.height);
            status=acquire();
        }
        if(status!=VK_SUCCESS&&status!=VK_SUBOPTIMAL_KHR)
            throw std::runtime_error("Acquire native Vulkan display image: "+std::to_string(int(status)));
        if(status==VK_SUBOPTIMAL_KHR)swapDirty_=true;
        if(retireMarkerPending_&&index==retireMarkerImage_){
            vkcheck(vkWaitForFences(device_,1,&imageAcquiredFence_,VK_TRUE,UINT64_MAX),
                    "wait for first replacement-chain present before retirement");
            destroyRetiredSwapchains();
        }
        return index;
    }
    void recordSwapchainBlit(uint32_t index){
        VkImage image=swapImages_.at(index);
        VkImageMemoryBarrier enter{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        enter.oldLayout=VK_IMAGE_LAYOUT_UNDEFINED;
        enter.newLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        enter.dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
        enter.srcQueueFamilyIndex=enter.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
        enter.image=image;enter.subresourceRange.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
        enter.subresourceRange.levelCount=1;enter.subresourceRange.layerCount=1;
        vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                             VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,1,&enter);
        VkImageBlit blit{};
        blit.srcSubresource.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
        blit.srcSubresource.layerCount=1;
        blit.dstSubresource.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
        blit.dstSubresource.layerCount=1;
        blit.srcOffsets[1]={int32_t(width_),int32_t(height_),1};
        blit.dstOffsets[1]={int32_t(swapExtent_.width),int32_t(swapExtent_.height),1};
        // Probe 1 clears the swapchain (WSI only). Probe 2 clears the actual
        // scene framebuffer, then uses the exact production framebuffer->WSI
        // blit. This separates presentation from scene rasterization.
        const char* probe=std::getenv("CSE_WARP_VK_KHRONOS_VISUAL_PROBE");
        if(probe && std::strcmp(probe,"1")==0){
            const VkClearColorValue marker{{1.f,0.f,.85f,1.f}};
            VkImageSubresourceRange range{};
            range.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
            range.levelCount=1;range.layerCount=1;
            vkCmdClearColorImage(cmd_,image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                 &marker,1,&range);
        }else{
            if(probe && std::strcmp(probe,"2")==0){
                VkImageMemoryBarrier sourceToWrite{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
                sourceToWrite.oldLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
                sourceToWrite.newLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
                sourceToWrite.srcAccessMask=VK_ACCESS_TRANSFER_READ_BIT;
                sourceToWrite.dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
                sourceToWrite.srcQueueFamilyIndex=sourceToWrite.dstQueueFamilyIndex=
                    VK_QUEUE_FAMILY_IGNORED;
                sourceToWrite.image=color_.image;
                sourceToWrite.subresourceRange.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
                sourceToWrite.subresourceRange.levelCount=1;
                sourceToWrite.subresourceRange.layerCount=1;
                vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_TRANSFER_BIT,
                    VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,1,&sourceToWrite);
                const VkClearColorValue sourceMarker{{0.f,1.f,.15f,1.f}};
                VkImageSubresourceRange sourceRange{};
                sourceRange.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
                sourceRange.levelCount=1;sourceRange.layerCount=1;
                vkCmdClearColorImage(cmd_,color_.image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                     &sourceMarker,1,&sourceRange);
                VkImageMemoryBarrier sourceToRead{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
                sourceToRead.oldLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
                sourceToRead.newLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
                sourceToRead.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
                sourceToRead.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT;
                sourceToRead.srcQueueFamilyIndex=sourceToRead.dstQueueFamilyIndex=
                    VK_QUEUE_FAMILY_IGNORED;
                sourceToRead.image=color_.image;
                sourceToRead.subresourceRange=sourceRange;
                vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_TRANSFER_BIT,
                    VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,1,&sourceToRead);
            }
            vkCmdBlitImage(cmd_,color_.image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&blit,VK_FILTER_NEAREST);
        }
        VkImageMemoryBarrier exit{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        exit.oldLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        exit.newLayout=VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        exit.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
        exit.srcQueueFamilyIndex=exit.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
        exit.image=image;exit.subresourceRange.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
        exit.subresourceRange.levelCount=1;exit.subresourceRange.layerCount=1;
        vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,0,0,nullptr,0,nullptr,1,&exit);
    }
    bool presentSwapImage(uint32_t index){
        VkPresentInfoKHR present{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        present.waitSemaphoreCount=1;present.pWaitSemaphores=&imageReady_[index];
        present.swapchainCount=1;present.pSwapchains=&swapchain_;
        present.pImageIndices=&index;
        VkResult status;
        {
            cse::warp::profile::Scope timing(cse::warp::profile::Stage::VkPresent);
            status=vkQueuePresentKHR(queue_,&present);
        }
        if(status==VK_ERROR_OUT_OF_DATE_KHR){
            swapDirty_=true;
            return false; // Do not report a frame that never reached the window.
        }
        if(status!=VK_SUCCESS&&status!=VK_SUBOPTIMAL_KHR)
            vkcheck(status,"present swapchain image");
        if(retireMarkerPending_&&retireMarkerImage_==UINT32_MAX)
            retireMarkerImage_=index;
        if(status==VK_SUBOPTIMAL_KHR){swapDirty_=true;return true;}
        return true;
    }
    void begin(){
        vkcheck(vkResetCommandPool(device_,commands_,0),"reset commands");
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vkcheck(vkBeginCommandBuffer(cmd_,&bi),"begin commands");
    }
    void submit(double* submissionMs=nullptr,double* waitMs=nullptr,int presentIndex=-1){
        vkcheck(vkEndCommandBuffer(cmd_),"end commands");
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount=1;si.pCommandBuffers=&cmd_;
        // The acquired image is first touched by a TOP_OF_PIPE -> TRANSFER
        // layout transition. Waiting only at TRANSFER can let the transition
        // run before WSI has released the image on some drivers. Cover the
        // complete command buffer so the first transition is also protected.
        VkPipelineStageFlags acquireStage=VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
        if(presentIndex>=0){
            si.waitSemaphoreCount=1;si.pWaitSemaphores=&imageAcquired_;
            si.pWaitDstStageMask=&acquireStage;
            si.signalSemaphoreCount=1;si.pSignalSemaphores=&imageReady_.at(size_t(presentIndex));
        }
        const auto start=Clock::now();
        const bool asyncSubmit=asyncFrames_ && frameSlotsReady_ && presentIndex>=0;
        // After draining an asynchronous frame, a fence may remain signaled.
        // Reset before *any* new submission, including synchronous uploads.
        if(asyncFrames_ && frameSlotsReady_)
            vkcheck(vkResetFences(device_,1,&fence_),"reset reusable frame fence");
        {
            cse::warp::profile::Scope timing(cse::warp::profile::Stage::VkSubmit);
            vkcheck(vkQueueSubmit(queue_,1,&si,fence_),"submit commands");
        }
        const auto issued=Clock::now();
        if(asyncSubmit){
            activePending_=true;
            if(submissionMs)*submissionMs=ms(start,issued);
            if(waitMs)*waitMs=0.0; // GPU wait measured on slot retirement
        }else{
            {
                cse::warp::profile::Scope timing(cse::warp::profile::Stage::VkWait);
                vkcheck(vkWaitForFences(device_,1,&fence_,VK_TRUE,UINT64_MAX),"wait GPU");
            }
            const auto completed=Clock::now();
            // VLK-R008: async-slot mode already resets before every submission.
            // Avoid resetting the same fence twice on synchronous uploads.
            if(!(asyncFrames_ && frameSlotsReady_))
                vkcheck(vkResetFences(device_,1,&fence_),"reset fence");
            if(submissionMs)*submissionMs=ms(start,issued);
            if(waitMs)*waitMs=ms(issued,completed);
        }
    }
    void barrier(Texture& t,VkImageLayout from,VkImageLayout to,
                 VkAccessFlags src,VkAccessFlags dst,VkPipelineStageFlags srcStage,VkPipelineStageFlags dstStage){
        VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        b.oldLayout=from;b.newLayout=to;
        b.srcAccessMask=src;b.dstAccessMask=dst;
        b.srcQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
        b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
        b.image=t.image;b.subresourceRange.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
        b.subresourceRange.levelCount=t.mips;b.subresourceRange.layerCount=t.layers;
        vkCmdPipelineBarrier(cmd_,srcStage,dstStage,0,0,nullptr,0,nullptr,1,&b);
    }
    void uploadImage(Texture& tex,const void* src,size_t bytes){
        Buffer stage=buffer(bytes,VK_BUFFER_USAGE_TRANSFER_SRC_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
        std::memcpy(stage.mapped,src,bytes);flush(stage);
        begin();
        barrier(tex,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,0,VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT);
        VkBufferImageCopy region{};
        region.imageSubresource.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
        region.imageSubresource.layerCount=tex.layers;
        region.imageExtent={tex.width,tex.height,1};
        vkCmdCopyBufferToImage(cmd_,stage.handle,tex.image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&region);
        if(tex.mips>1){
            // Generate all layers once at texture upload. Never generate mips per frame.
            auto moveLevel=[&](uint32_t level,VkImageLayout oldLayout,
                 VkImageLayout newLayout,VkAccessFlags src,VkAccessFlags dst,
                 VkPipelineStageFlags srcStage,VkPipelineStageFlags dstStage){
                VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
                b.oldLayout=oldLayout;b.newLayout=newLayout;
                b.srcAccessMask=src;b.dstAccessMask=dst;
                b.srcQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
                b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
                b.image=tex.image;b.subresourceRange.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
                b.subresourceRange.baseMipLevel=level;b.subresourceRange.levelCount=1;
                b.subresourceRange.layerCount=tex.layers;
                vkCmdPipelineBarrier(cmd_,srcStage,dstStage,0,0,nullptr,0,nullptr,1,&b);
            };
            for(uint32_t i=1;i<tex.mips;i++){
                moveLevel(i-1,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                    VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_ACCESS_TRANSFER_WRITE_BIT,
                    VK_ACCESS_TRANSFER_READ_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT);
                VkImageBlit b{};
                b.srcSubresource.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
                b.srcSubresource.mipLevel=i-1;b.srcSubresource.layerCount=tex.layers;
                b.dstSubresource.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
                b.dstSubresource.mipLevel=i;b.dstSubresource.layerCount=tex.layers;
                b.srcOffsets[1]={int32_t(vkmips::extent(tex.width,i-1)),
                                 int32_t(vkmips::extent(tex.height,i-1)),1};
                b.dstOffsets[1]={int32_t(vkmips::extent(tex.width,i)),
                                 int32_t(vkmips::extent(tex.height,i)),1};
                vkCmdBlitImage(cmd_,tex.image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                               tex.image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&b,VK_FILTER_LINEAR);
            }
            // VLK candidate: batch final mip transitions; preserve both old layouts.
            VkImageMemoryBarrier ready[2]{};
            for(auto& b:ready){
                b.sType=VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
                b.newLayout=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                b.dstAccessMask=VK_ACCESS_SHADER_READ_BIT;
                b.srcQueueFamilyIndex=b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
                b.image=tex.image;
                b.subresourceRange.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
                b.subresourceRange.layerCount=tex.layers;
            }
            ready[0].oldLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            ready[0].srcAccessMask=VK_ACCESS_TRANSFER_READ_BIT|VK_ACCESS_TRANSFER_WRITE_BIT;
            ready[0].subresourceRange.levelCount=tex.mips-1;
            ready[1].oldLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            ready[1].srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
            ready[1].subresourceRange.baseMipLevel=tex.mips-1;
            ready[1].subresourceRange.levelCount=1;
            vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,0,0,nullptr,0,nullptr,2,ready);
        }else{
            barrier(tex,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT,
                    VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        }
        submit();free(stage);
    }
    Buffer uploadBuffer(const void* src,size_t bytes,VkBufferUsageFlags usage,
                        VkAccessFlags destinationAccess){
        Buffer vertex=buffer(bytes,usage|VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                             VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        Buffer stage=buffer(bytes,VK_BUFFER_USAGE_TRANSFER_SRC_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
        memcpy(stage.mapped,src,bytes);flush(stage);
        begin();VkBufferCopy bc{};bc.size=bytes;
        vkCmdCopyBuffer(cmd_,stage.handle,vertex.handle,1,&bc);
        VkBufferMemoryBarrier b{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
        b.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;b.dstAccessMask=destinationAccess;
        b.srcQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
        b.buffer=vertex.handle;b.size=VK_WHOLE_SIZE;
        vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_VERTEX_INPUT_BIT,0,0,nullptr,1,&b,0,nullptr);
        submit();free(stage);return vertex;
    }
    Buffer uploadVertices(const void* src,size_t bytes){
        return uploadBuffer(src,bytes,VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT);
    }
    Buffer uploadIndices(const void* src,size_t bytes){
        return uploadBuffer(src,bytes,VK_BUFFER_USAGE_INDEX_BUFFER_BIT,VK_ACCESS_INDEX_READ_BIT);
    }
    void updateDescriptors(){
        if(!uniform_.handle||!parity_.handle||!albedo_.view||!surface_.view||!shadow_.view||!shadowEdge_.view||!gi0_.view||!gi1_.view||!depth_.view)return;
        VkDescriptorBufferInfo u{uniform_.handle,0,sizeof(Uniforms)};
        VkDescriptorImageInfo a{albedoSampler_,albedo_.view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo n{albedoSampler_,surface_.view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo s{shadowSampler_,shadow_.view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo highAlbedo{protectedSampler_,detailAlbedo_.view?detailAlbedo_.view:albedo_.view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo highSurface{protectedSampler_,detailSurface_.view?detailSurface_.view:surface_.view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo giLow{giSampler_,gi0_.view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo giHigh{giSampler_,gi1_.view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo fogDepth{VK_NULL_HANDLE,depth_.view,VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo edge{shadowSampler_,shadowEdge_.view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorBufferInfo parity{parity_.handle,0,sizeof(RasterParityData)};
        std::array<VkWriteDescriptorSet,11> writes{};
        for(uint32_t i=0;i<11;i++){
            auto& w=writes[i];w.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            w.dstSet=descriptor_;w.dstBinding=i;w.descriptorCount=1;
            w.descriptorType=i?VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER:VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        }
        writes[0].pBufferInfo=&u;writes[1].pImageInfo=&a;writes[2].pImageInfo=&n;writes[3].pImageInfo=&s;
        writes[4].pImageInfo=&highAlbedo;writes[5].pImageInfo=&highSurface;
        writes[6].pImageInfo=&giLow;writes[7].pImageInfo=&giHigh;
        writes[8].descriptorType=VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT;writes[8].pImageInfo=&fogDepth;writes[9].pImageInfo=&edge;
        writes[10].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;writes[10].pBufferInfo=&parity;
        vkUpdateDescriptorSets(device_,uint32_t(writes.size()),writes.data(),0,nullptr);
        activeDescriptorReady_=true;
    }
    // Pipeline cache is driver-specific but NEVER scene-specific. Cache is
    // optional and never allowed to change the shader/pipeline parameters.
    std::filesystem::path pipelineCacheFile() const {
#ifdef _WIN32
        wchar_t dir[32768]{};
        const DWORD len=GetEnvironmentVariableW(L"LOCALAPPDATA",dir,32768);
        if(len==0 || len>=32768)return {};
        static constexpr char hex[]="0123456789abcdef";
        std::string name=std::to_string(props_.vendorID)+"-"+
            std::to_string(props_.deviceID)+"-"+
            std::to_string(props_.driverVersion)+"-";
        for(uint8_t b:props_.pipelineCacheUUID){
            name.push_back(hex[b>>4]);name.push_back(hex[b&15]);
        }
        return std::filesystem::path(dir)/L"CSE-WARP"/L"VulkanCache"/(name+".bin");
#else
        return {};
#endif
    }
    std::vector<uint8_t> readPipelineCache() const noexcept {
        try{
            const auto file=pipelineCacheFile();
            if(file.empty())return {};
            std::ifstream in(file,std::ios::binary|std::ios::ate);
            if(!in)return {};
            const auto n=in.tellg();
            if(n<32 || n>32*1024*1024)return {};
            std::vector<uint8_t> bytes(size_t(n),0);
            in.seekg(0);
            in.read(reinterpret_cast<char*>(bytes.data()),std::streamsize(bytes.size()));
            if(!in)return {};
            uint32_t h[4]{};
            std::memcpy(h,bytes.data(),sizeof(h));
            if(h[0]<32 || h[0]>bytes.size() ||
               h[1]!=uint32_t(VK_PIPELINE_CACHE_HEADER_VERSION_ONE) ||
               h[2]!=props_.vendorID || h[3]!=props_.deviceID ||
               std::memcmp(bytes.data()+16,props_.pipelineCacheUUID,VK_UUID_SIZE)!=0)
                return {};
            return bytes;
        }catch(...){return {};}
    }
    void writePipelineCache() const noexcept {
        if(!pipelineCache_)return;
        try{
            size_t n=0;
            if(vkGetPipelineCacheData(device_,pipelineCache_,&n,nullptr)!=VK_SUCCESS ||
               n<32 || n>32*1024*1024)return;
            std::vector<uint8_t> bytes(n);
            if(vkGetPipelineCacheData(device_,pipelineCache_,&n,bytes.data())!=VK_SUCCESS)
                return;
            bytes.resize(n);
            const auto target=pipelineCacheFile();
            if(target.empty())return;
            std::error_code ec;
            std::filesystem::create_directories(target.parent_path(),ec);
            if(ec)return;
#ifdef _WIN32
            auto temporary=target;
            temporary+=L"."+std::to_wstring(GetCurrentProcessId())+L".tmp";
#else
            auto temporary=target;
            temporary+=".tmp";
#endif
            {
                std::ofstream out(temporary,std::ios::binary|std::ios::trunc);
                if(!out)return;
                out.write(reinterpret_cast<const char*>(bytes.data()),std::streamsize(bytes.size()));
                if(!out)return;
            }
            std::filesystem::rename(temporary,target,ec);
            if(ec){
                std::filesystem::remove(target,ec);
                ec.clear();
                std::filesystem::rename(temporary,target,ec);
            }
            if(ec)std::filesystem::remove(temporary,ec);
        }catch(...){/* A failed cache write must never affect rendering. */}
    }
    void configure(){
        configuredQuality_=rasterQualitySettings();
        msaaSetting_=configuredQuality_.msaaSamples;
        // Explicit minimum selected for this experiment: Vulkan API 1.3.204.
        // The installed SDK/loader and physical device versions are independent.
        constexpr uint32_t kMinimumVulkanVersion=vulkanVersion::minimum;
        uint32_t instanceVersion=VK_API_VERSION_1_0;
        auto enumerateVersion=reinterpret_cast<PFN_vkEnumerateInstanceVersion>(
            vkGetInstanceProcAddr(VK_NULL_HANDLE,"vkEnumerateInstanceVersion"));
        if(enumerateVersion)
            vkcheck(enumerateVersion(&instanceVersion),"query Vulkan loader version");
        if(!vulkanVersion::supported(instanceVersion))
            throw std::runtime_error("Vulkan loader below required API 1.3.204; update Vulkan runtime / Intel graphics driver");
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        app.pApplicationName="CSE WARP V17 Vulkan Native Raster";
        app.apiVersion=kMinimumVulkanVersion;
        std::clog<<"[CSE WARP Vulkan] Loader="
                 <<VK_VERSION_MAJOR(instanceVersion)<<"."
                 <<VK_VERSION_MINOR(instanceVersion)<<"."
                 <<VK_VERSION_PATCH(instanceVersion)
                 <<" requested="<<VK_VERSION_MAJOR(app.apiVersion)<<"."
                 <<VK_VERSION_MINOR(app.apiVersion)<<"."
                 <<VK_VERSION_PATCH(app.apiVersion)<<"\n";
        if(!instance_){
            VkInstanceCreateInfo i{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};i.pApplicationInfo=&app;
#ifdef _WIN32
            const char* surfaceExtensions[]={VK_KHR_SURFACE_EXTENSION_NAME,VK_KHR_WIN32_SURFACE_EXTENSION_NAME};
            if(presentWindow_){i.enabledExtensionCount=2;i.ppEnabledExtensionNames=surfaceExtensions;}
#else
            if(presentWindow_)throw std::runtime_error("Native Vulkan presentation is Windows-only");
#endif
#ifdef __APPLE__
            uint32_t extensionCount=0;
            vkcheck(vkEnumerateInstanceExtensionProperties(nullptr,&extensionCount,nullptr),"enumerate instance extensions");
            std::vector<VkExtensionProperties> extensions(extensionCount);
            vkcheck(vkEnumerateInstanceExtensionProperties(nullptr,&extensionCount,extensions.data()),"list instance extensions");
            const char* portability=VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME;
            for(const auto& extension:extensions)if(std::strcmp(extension.extensionName,portability)==0){
                i.flags|=VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
                i.enabledExtensionCount=1;i.ppEnabledExtensionNames=&portability;
                break;
            }
#endif
            vkcheck(vkCreateInstance(&i,nullptr,&instance_),"create instance");
        }
#ifdef _WIN32
        if(presentWindow_&&!displaySurface_){
            VkWin32SurfaceCreateInfoKHR si{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
            si.hinstance=reinterpret_cast<HINSTANCE>(
                GetWindowLongPtrW(reinterpret_cast<HWND>(presentWindow_),GWLP_HINSTANCE));
            si.hwnd=reinterpret_cast<HWND>(presentWindow_);
            vkcheck(vkCreateWin32SurfaceKHR(instance_,&si,nullptr,&displaySurface_),"Win32 Vulkan surface");
        }
#endif
        uint32_t n=0;vkcheck(vkEnumeratePhysicalDevices(instance_,&n,nullptr),"enumerate GPUs");
        if(!n)throw std::runtime_error("No Vulkan GPU/driver installed");
        std::vector<VkPhysicalDevice> devices(n);
        vkcheck(vkEnumeratePhysicalDevices(instance_,&n,devices.data()),"list GPUs");
        int best=-1;
        const char* vendor=std::getenv("M3D_BENCH_GPU_VENDOR");
        const uint32_t wanted=vendor&&*vendor?(std::strcmp(vendor,"intel")==0?0x8086u:std::strcmp(vendor,"nvidia")==0?0x10deu:0u):0u;
        if(vendor&&*vendor&&!wanted)throw std::runtime_error("Invalid explicit GPU vendor");
        unsigned matches=0;
        for(auto pd:devices){
            VkPhysicalDeviceProperties props{};vkGetPhysicalDeviceProperties(pd,&props);
            if(wanted&&props.vendorID!=wanted)continue;
            if(wanted&&++matches>1)throw std::runtime_error("Multiple matching GPUs; explicit vendor is ambiguous");
            // Software ICD is only permitted by explicit opt-in for Linux CI.
            const char* software=std::getenv("CSE_WARP_VK_ALLOW_SOFTWARE_TEST");
            if(props.deviceType==VK_PHYSICAL_DEVICE_TYPE_CPU&&!(software&&std::strcmp(software,"1")==0))continue;
            std::clog<<"[CSE WARP Vulkan] Candidate GPU "<<props.deviceName<<" API="
                     <<VK_VERSION_MAJOR(props.apiVersion)<<"."
                     <<VK_VERSION_MINOR(props.apiVersion)<<"."
                     <<VK_VERSION_PATCH(props.apiVersion)<<"\n";
            bool versionOk=vulkanVersion::supported(props.apiVersion);
#if defined(__ANDROID__) && defined(__x86_64__) && defined(CSE_ANDROID_EMULATOR_TEST)
            const bool swiftShaderCpu=props.deviceType==VK_PHYSICAL_DEVICE_TYPE_CPU &&
                std::strcmp(props.deviceName,"SwiftShader Device (Subzero)")==0;
            versionOk=vulkanVersion::diagnosticDeviceSupported(props.apiVersion,true,
                software&&std::strcmp(software,"1")==0,swiftShaderCpu);
#endif
            if(!versionOk)continue;
            uint32_t qn=0;vkGetPhysicalDeviceQueueFamilyProperties(pd,&qn,nullptr);
            std::vector<VkQueueFamilyProperties> qs(qn);
            vkGetPhysicalDeviceQueueFamilyProperties(pd,&qn,qs.data());
            for(uint32_t j=0;j<qn;j++)if(qs[j].queueFlags&VK_QUEUE_GRAPHICS_BIT){
                if(displaySurface_){
                    VkBool32 supportsPresent=VK_FALSE;
                    vkcheck(vkGetPhysicalDeviceSurfaceSupportKHR(pd,j,displaySurface_,&supportsPresent),
                            "GPU graphics/present queue compatibility");
                    if(!supportsPresent)continue;
                }
                const int score=(props.deviceType==VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU?100:
                                 props.deviceType==VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU?90:10);
                if(score>best){best=score;physical_=pd;family_=j;}
                break;
            }
        }
        if(!physical_)throw std::runtime_error("No hardware GPU exposing Vulkan API 1.3.204 or newer; the Vulkan SDK/loader version does not prove GPU compatibility. Try DirectX11 or check the Intel driver");
        vkGetPhysicalDeviceProperties(physical_,&props_);
        vkGetPhysicalDeviceMemoryProperties(physical_,&memoryTypes_);
        vkGetPhysicalDeviceFeatures(physical_,&features_);
        adapter_=props_.deviceName;
#if defined(__ANDROID__) && defined(__x86_64__) && defined(CSE_ANDROID_EMULATOR_TEST)
        qInfo().noquote()<<"CSE_ANDROID DIAGNOSTIC_DEVICE"<<props_.deviceName
            <<VK_API_VERSION_MAJOR(props_.apiVersion)<<VK_API_VERSION_MINOR(props_.apiVersion)
            <<VK_API_VERSION_PATCH(props_.apiVersion)
            <<"strict_minimum_met"<<vulkanVersion::supported(props_.apiVersion);
#endif
        if(wanted){std::fprintf(stderr,"BENCH_GPU vendor=%04x device=%04x backend=vulkan\\n",unsigned(props_.vendorID),unsigned(props_.deviceID));std::fflush(stderr);}
        // Optional color-format experiment: BGRA8 matches Qt ARGB32 byte order
        // on little-endian Windows. Leave RGBA8 as the default reference.
#ifdef __APPLE__
        const char* mergeDraws=std::getenv("CSE_WARP_MAC_MERGE_DRAWS");
        mergeVisibleDraws_=mergeDraws&&std::strcmp(mergeDraws,"1")==0;
        std::clog<<"[CSE WARP Vulkan] macOS exact draw merging="<<mergeVisibleDraws_<<"\n";
#endif
        const char* requestedBgra=std::getenv("CSE_WARP_VK_BGRA_READBACK");
        if(requestedBgra && std::strcmp(requestedBgra,"1")==0) {
            VkFormatProperties format{};
            vkGetPhysicalDeviceFormatProperties(physical_,VK_FORMAT_B8G8R8A8_UNORM,&format);
            constexpr VkFormatFeatureFlags needed=VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT |
                VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT | VK_FORMAT_FEATURE_TRANSFER_SRC_BIT;
            if((format.optimalTilingFeatures & needed)!=needed)
                throw std::runtime_error("BGRA8 readback unsupported by physical Vulkan GPU (COLOR_ATTACHMENT, BLEND and TRANSFER_SRC); unset CSE_WARP_VK_BGRA_READBACK");
            bgraReadback_=true;
            colorFormat_=VK_FORMAT_B8G8R8A8_UNORM;
        }
        // HD620 4-scene fidelity validation: sRGB hardware target is default.
        // Explicit CSE_WARP_VK_SRGB_COLOR_TEST=0 restores old UNORM for diagnostics.
        const char* requestedSrgb=std::getenv("CSE_WARP_VK_SRGB_COLOR_TEST");
        if(requestedSrgb && std::strcmp(requestedSrgb,"0")!=0 &&
           std::strcmp(requestedSrgb,"1")!=0)
            throw std::runtime_error("CSE_WARP_VK_SRGB_COLOR_TEST accepts only 0 or 1");
        srgbColorEnabled_=!requestedSrgb || std::strcmp(requestedSrgb,"0")!=0;
        if(srgbColorEnabled_){
            const VkFormat candidate=bgraReadback_?
                VK_FORMAT_B8G8R8A8_SRGB:VK_FORMAT_R8G8B8A8_SRGB;
            VkFormatProperties properties{};
            vkGetPhysicalDeviceFormatProperties(physical_,candidate,&properties);
            constexpr VkFormatFeatureFlags required=VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT |
                VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT | VK_FORMAT_FEATURE_TRANSFER_SRC_BIT;
            if((properties.optimalTilingFeatures & required)!=required)
                throw std::runtime_error("GPU lacks sRGB framebuffer support; use DirectX11 or set CSE_WARP_VK_SRGB_COLOR_TEST=0 for legacy diagnostics");
            colorFormat_=candidate;
        }
        std::clog<<"[CSE WARP Vulkan] Readback color="<<(bgraReadback_?"BGRA8":"RGBA8")
                 <<" transfer="<<(srgbColorEnabled_?"sRGB hardware default":"legacy UNORM diagnostic")
                 <<" (no calibration, =0 legacy diagnostic)\n";
        // Keep the measured Vulkan path as the default. An opt-out is available
        // for controlled A/B comparisons on the same scene and camera.
        const char* disableZPrepass=std::getenv("M3D_V17_DISABLE_Z_PREPASS");
        depthPrepassEnabled_=!(disableZPrepass&&std::strcmp(disableZPrepass,"1")==0);
        std::clog<<"[CSE WARP Vulkan] Opaque Z-prepass="
                 <<(depthPrepassEnabled_?"enabled (default)":"disabled (diagnostic)")<<"\n";
        // Query the exact color and depth image sample counts as Khronos recommends.
        VkFormatProperties dp{};
        vkGetPhysicalDeviceFormatProperties(physical_,depthFormat_,&dp);
        if(!(dp.optimalTilingFeatures&VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT))
            depthFormat_=VK_FORMAT_D16_UNORM;
        auto capabilities=[&](VkFormat fmt,VkImageUsageFlags usage){
            VkImageFormatProperties result{};
            return vkGetPhysicalDeviceImageFormatProperties(physical_,fmt,VK_IMAGE_TYPE_2D,
                VK_IMAGE_TILING_OPTIMAL,usage,0,&result)==VK_SUCCESS
                ?result.sampleCounts:VkSampleCountFlags(0);
        };
        const VkSampleCountFlags supported=props_.limits.framebufferColorSampleCounts&
            props_.limits.framebufferDepthSampleCounts&
            capabilities(colorFormat_,VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT)&
            capabilities(depthFormat_,VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT|VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT);
        const char* msaa=std::getenv("CSE_WARP_VK_MSAA");
        if(msaa){
            if(std::strcmp(msaa,"1")==0)msaaSetting_=1;
            else if(std::strcmp(msaa,"2")==0)msaaSetting_=2;
            else if(std::strcmp(msaa,"4")==0)msaaSetting_=4;
            else if(std::strcmp(msaa,"8")==0)msaaSetting_=8;
            else throw std::runtime_error("CSE_WARP_VK_MSAA accepts 1, 2, 4, or 8");
        }
        msaaSamples_=(msaaSetting_>=8&&(supported&VK_SAMPLE_COUNT_8_BIT))?VK_SAMPLE_COUNT_8_BIT:
            (msaaSetting_>=4&&(supported&VK_SAMPLE_COUNT_4_BIT))?
            VK_SAMPLE_COUNT_4_BIT:(msaaSetting_>=2&&(supported&VK_SAMPLE_COUNT_2_BIT))?
            VK_SAMPLE_COUNT_2_BIT:VK_SAMPLE_COUNT_1_BIT;
        if(!(supported&msaaSamples_))
            throw std::runtime_error("No supported Vulkan color/depth framebuffer sample count");
        std::clog<<"[CSE WARP Vulkan] MSAA requested="<<msaaSetting_
                 <<" active="<<uint32_t(msaaSamples_)<<" inline resolve\n";
        std::clog<<"[CSE WARP Vulkan] GPU="<<adapter_
                 <<" version="<<VK_VERSION_MAJOR(props_.apiVersion)<<"."
                 <<VK_VERSION_MINOR(props_.apiVersion)<<"."
                 <<VK_VERSION_PATCH(props_.apiVersion)<<" driver="<<props_.driverVersion<<"\n";
        float priority=1.f;
        VkDeviceQueueCreateInfo queue{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
        queue.queueFamilyIndex=family_;queue.queueCount=1;queue.pQueuePriorities=&priority;
        VkPhysicalDeviceFeatures enable{};
        enable.samplerAnisotropy=features_.samplerAnisotropy;
        enable.multiDrawIndirect=features_.multiDrawIndirect;
        enable.drawIndirectFirstInstance=features_.drawIndirectFirstInstance;
        uint32_t familyCount=0;
        vkGetPhysicalDeviceQueueFamilyProperties(physical_,&familyCount,nullptr);
        std::vector<VkQueueFamilyProperties> families(familyCount);
        vkGetPhysicalDeviceQueueFamilyProperties(physical_,&familyCount,families.data());
        indirectSupported_=enable.multiDrawIndirect && enable.drawIndirectFirstInstance &&
            family_<familyCount && (families[family_].queueFlags&VK_QUEUE_COMPUTE_BIT);
        VkDeviceCreateInfo d{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        d.queueCreateInfoCount=1;d.pQueueCreateInfos=&queue;d.pEnabledFeatures=&enable;
        const char* swapchainExtension=VK_KHR_SWAPCHAIN_EXTENSION_NAME;
        if(displaySurface_){d.enabledExtensionCount=1;d.ppEnabledExtensionNames=&swapchainExtension;}
#ifdef __APPLE__
        uint32_t extensionCount=0;
        vkcheck(vkEnumerateDeviceExtensionProperties(physical_,nullptr,&extensionCount,nullptr),"enumerate device extensions");
        std::vector<VkExtensionProperties> extensions(extensionCount);
        vkcheck(vkEnumerateDeviceExtensionProperties(physical_,nullptr,&extensionCount,extensions.data()),"list device extensions");
        std::vector<const char*> enabledExtensions;
        if(displaySurface_)enabledExtensions.push_back(swapchainExtension);
        for(const auto& extension:extensions)
            if(std::strcmp(extension.extensionName,"VK_KHR_portability_subset")==0)
                enabledExtensions.push_back("VK_KHR_portability_subset");
        d.enabledExtensionCount=uint32_t(enabledExtensions.size());d.ppEnabledExtensionNames=enabledExtensions.data();
#endif
        vkcheck(vkCreateDevice(physical_,&d,nullptr,&device_),"create GPU device");
        if(displaySurface_){
            VkSemaphoreCreateInfo sem{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
            vkcheck(vkCreateSemaphore(device_,&sem,nullptr,&imageAcquired_),
                    "swapchain acquire semaphore");
            VkFenceCreateInfo acquireFence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
            vkcheck(vkCreateFence(device_,&acquireFence,nullptr,&imageAcquiredFence_),
                    "swapchain acquire retirement fence");
            const char* requestedFrames=std::getenv("CSE_WARP_VK_FRAMES_IN_FLIGHT");
            if(requestedFrames && std::strcmp(requestedFrames,"1")!=0 &&
               std::strcmp(requestedFrames,"2")!=0)
                throw std::runtime_error("CSE_WARP_VK_FRAMES_IN_FLIGHT accepts 1 or 2");
            // Keep native presentation on the serial, fence-complete baseline
            // unless two frames are explicitly requested for profiling. This
            // avoids exposing the experimental async path as the default on
            // drivers where WSI and camera-driven presents are not yet proven.
            asyncFrames_=requestedFrames && std::strcmp(requestedFrames,"2")==0;
            std::clog<<"[CSE WARP Vulkan] native frames in flight="
                     <<(asyncFrames_?2:1)<<" (set CSE_WARP_VK_FRAMES_IN_FLIGHT=2 to profile async)\n";
        }
        vkGetDeviceQueue(device_,family_,0,&queue_);
        VkCommandPoolCreateInfo cp{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};cp.queueFamilyIndex=family_;
        vkcheck(vkCreateCommandPool(device_,&cp,nullptr,&commands_),"command pool");
        VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ca.commandPool=commands_;ca.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;ca.commandBufferCount=1;
        vkcheck(vkAllocateCommandBuffers(device_,&ca,&cmd_),"command buffer");
        VkFenceCreateInfo fc{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        vkcheck(vkCreateFence(device_,&fc,nullptr,&fence_),"fence");
        VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
        qi.queryType=VK_QUERY_TYPE_TIMESTAMP;qi.queryCount=3;
        vkcheck(vkCreateQueryPool(device_,&qi,nullptr,&queries_),"GPU timestamps");
        VkDescriptorSetLayoutBinding bindings[11]{};
        for(uint32_t j=0;j<11;j++){
            bindings[j].binding=j;bindings[j].descriptorCount=1;
            bindings[j].descriptorType=j?VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER:VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
            bindings[j].stageFlags=j?VK_SHADER_STAGE_FRAGMENT_BIT:(VK_SHADER_STAGE_VERTEX_BIT|VK_SHADER_STAGE_FRAGMENT_BIT);
        }
        VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        bindings[8].descriptorType=VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT;
        bindings[10].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        li.bindingCount=11;li.pBindings=bindings;
        vkcheck(vkCreateDescriptorSetLayout(device_,&li,nullptr,&descriptorLayout_),"descriptor layout");
        VkDescriptorPoolSize pools[4]={{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,2},
                                        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,16},{VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT,2},{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,2}};
        VkDescriptorPoolCreateInfo p{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        p.maxSets=2;p.poolSizeCount=4;p.pPoolSizes=pools;
        vkcheck(vkCreateDescriptorPool(device_,&p,nullptr,&descriptorPool_),"descriptor pool");
        VkDescriptorSetAllocateInfo da{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        da.descriptorPool=descriptorPool_;da.descriptorSetCount=1;da.pSetLayouts=&descriptorLayout_;
        vkcheck(vkAllocateDescriptorSets(device_,&da,&descriptor_),"descriptor");
        VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        pl.setLayoutCount=1;pl.pSetLayouts=&descriptorLayout_;
        vkcheck(vkCreatePipelineLayout(device_,&pl,nullptr,&layout_),"pipeline layout");
        VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        si.magFilter=VK_FILTER_LINEAR;si.minFilter=VK_FILTER_LINEAR;
        si.mipmapMode=VK_SAMPLER_MIPMAP_MODE_LINEAR;
        si.addressModeU=VK_SAMPLER_ADDRESS_MODE_REPEAT;
        si.addressModeV=VK_SAMPLER_ADDRESS_MODE_REPEAT;
        si.addressModeW=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        si.anisotropyEnable=features_.samplerAnisotropy;
        anisotropyActual_=features_.samplerAnisotropy?std::min(float(configuredQuality_.anisotropy),props_.limits.maxSamplerAnisotropy):1.f;
        si.anisotropyEnable=anisotropyActual_>1.f?VK_TRUE:VK_FALSE;
        si.maxAnisotropy=anisotropyActual_;
        si.maxLod=32.f; // Auto tier: GPU trilinear down to last valid mip.
        vkcheck(vkCreateSampler(device_,&si,nullptr,&albedoSampler_),"texture sampler");
        si.maxLod=0.f;  // Preserve tier: never lower resolution with distance.
        vkcheck(vkCreateSampler(device_,&si,nullptr,&protectedSampler_),"protected sampler");
        si.addressModeU=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        si.addressModeV=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        si.anisotropyEnable=VK_FALSE;si.minFilter=VK_FILTER_NEAREST;si.magFilter=VK_FILTER_NEAREST;
        vkcheck(vkCreateSampler(device_,&si,nullptr,&shadowSampler_),"shadow sampler");
        si.minFilter=VK_FILTER_LINEAR;si.magFilter=VK_FILTER_LINEAR;
        si.mipmapMode=VK_SAMPLER_MIPMAP_MODE_NEAREST;si.maxLod=0.f;
        vkcheck(vkCreateSampler(device_,&si,nullptr,&giSampler_),"GI sampler");
        uniform_=buffer(sizeof(Uniforms),VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
        if(parityMemo_)parityMemo_->invalidate();
        parity_=buffer(sizeof(RasterParityData),VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
        VkAttachmentDescription attach[3]{};
        attach[0].format=colorFormat_;
        attach[0].samples=msaaSamples_;
        attach[0].loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;
        attach[0].storeOp=msaaSamples_==VK_SAMPLE_COUNT_1_BIT?VK_ATTACHMENT_STORE_OP_STORE:VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attach[0].initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;
        attach[0].finalLayout=msaaSamples_==VK_SAMPLE_COUNT_1_BIT?VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        attach[1].format=depthFormat_;attach[1].samples=msaaSamples_;
        attach[1].loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;
        attach[1].storeOp=VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attach[1].initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;
        attach[1].finalLayout=VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
        // MSAA color + MSAA depth + inline single-sample color resolve.
        attach[2].format=colorFormat_;attach[2].samples=VK_SAMPLE_COUNT_1_BIT;
        attach[2].loadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attach[2].storeOp=VK_ATTACHMENT_STORE_OP_STORE;
        attach[2].initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;
        attach[2].finalLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        VkAttachmentReference refs[3]={{0,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL},
                                        {1,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL},
                                        {2,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}};
        VkSubpassDescription sub{};sub.pipelineBindPoint=VK_PIPELINE_BIND_POINT_GRAPHICS;
        sub.colorAttachmentCount=1;sub.pColorAttachments=&refs[0];sub.pDepthStencilAttachment=&refs[1];
        VkAttachmentReference fogDepthRef{1,VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
        VkSubpassDescription fogSub{};fogSub.pipelineBindPoint=VK_PIPELINE_BIND_POINT_GRAPHICS;
        fogSub.colorAttachmentCount=1;fogSub.pColorAttachments=&refs[0];
        fogSub.inputAttachmentCount=1;fogSub.pInputAttachments=&fogDepthRef;
        fogSub.pResolveAttachments=msaaSamples_==VK_SAMPLE_COUNT_1_BIT?nullptr:&refs[2];
        VkSubpassDescription subs[2]={sub,fogSub};
        VkSubpassDependency dep[3]{};
        dep[0].srcSubpass=VK_SUBPASS_EXTERNAL;dep[0].dstSubpass=0;
        dep[0].srcStageMask=VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
        // VLK-R004: include late depth writes in the initial attachment dependency.
        dep[0].dstStageMask=VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT|VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT|VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        dep[0].dstAccessMask=VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT|VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        dep[1].srcSubpass=0;dep[1].dstSubpass=1;
        dep[1].srcStageMask=VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT|VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT|VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        dep[1].dstStageMask=VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT|VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        dep[1].srcAccessMask=VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT|VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        dep[1].dstAccessMask=VK_ACCESS_INPUT_ATTACHMENT_READ_BIT|VK_ACCESS_COLOR_ATTACHMENT_READ_BIT|VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        dep[1].dependencyFlags=VK_DEPENDENCY_BY_REGION_BIT;
        dep[2].srcSubpass=1;dep[2].dstSubpass=VK_SUBPASS_EXTERNAL;
        dep[2].srcStageMask=VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        dep[2].dstStageMask=VK_PIPELINE_STAGE_TRANSFER_BIT;
        dep[2].srcAccessMask=VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        dep[2].dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT;
        VkRenderPassCreateInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        rp.attachmentCount=msaaSamples_==VK_SAMPLE_COUNT_1_BIT?2:3;rp.pAttachments=attach;rp.subpassCount=2;rp.pSubpasses=subs;
        rp.dependencyCount=3;rp.pDependencies=dep;
        vkcheck(vkCreateRenderPass(device_,&rp,nullptr,&renderPass_),"render pass");
        VkPipelineCacheCreateInfo pc{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
        const std::vector<uint8_t> initialCache=readPipelineCache();
        pc.initialDataSize=initialCache.size();
        pc.pInitialData=initialCache.empty()?nullptr:initialCache.data();
        VkResult cacheResult=vkCreatePipelineCache(device_,&pc,nullptr,&pipelineCache_);
        if(cacheResult!=VK_SUCCESS){
            // Driver may reject stale cache for reasons beyond UUID/version.
            pc.initialDataSize=0;pc.pInitialData=nullptr;
            vkcheck(vkCreatePipelineCache(device_,&pc,nullptr,&pipelineCache_),
                    "create fresh pipeline cache");
        }
        buildPipelines();
        gi0_=image3D(1,1,1);gi1_=image3D(1,1,1);
        const float blackProbe[4]={0.f,0.f,0.f,1.f};
        uploadProbe(gi0_,blackProbe,sizeof(blackProbe),false);
        uploadProbe(gi1_,blackProbe,sizeof(blackProbe),false);
        gi0Uploaded_=gi1Uploaded_=true;
        // Pipelines are already created; cache I/O is outside the frame loop.
        writePipelineCache();
        started_=true;
    }
    void buildPipelines(){
        const auto vs=spirv(shaderFile("raster.vert.spv"));
        // Use the optimized profile by default for the HD620 exploration path.
        // Set CSE_WARP_VK_FAST_FRAGMENT=0 to compare against the reference shader.
        const char* selected=std::getenv("CSE_WARP_VK_FAST_FRAGMENT");
        const bool fastFragment=!selected || std::strcmp(selected,"0")!=0;
        std::clog<<"[CSE WARP Vulkan] Fragment profile="
                 <<(fastFragment?"optimized":"baseline")<<"\n";
        const auto fs=spirv(shaderFile(fastFragment?"raster_fast.frag.spv":"raster.frag.spv"));
        VkShaderModule modules[2]{};
        for(int i=0;i<2;i++){
            const auto& code=i?fs:vs;
            VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            ci.codeSize=code.size()*4;ci.pCode=code.data();
            vkcheck(vkCreateShaderModule(device_,&ci,nullptr,&modules[i]),"shader module");
        }
        VkPipelineShaderStageCreateInfo stages[2]{};
        for(int i=0;i<2;i++){
            stages[i].sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            stages[i].stage=i?VK_SHADER_STAGE_FRAGMENT_BIT:VK_SHADER_STAGE_VERTEX_BIT;
            stages[i].module=modules[i];stages[i].pName="main";
        }
        VkVertexInputBindingDescription vb{0,sizeof(Vertex),VK_VERTEX_INPUT_RATE_VERTEX};
        VkVertexInputAttributeDescription attrs[4]{
            {0,0,VK_FORMAT_R32G32B32_SFLOAT,offsetof(Vertex,p)},
            {1,0,VK_FORMAT_R32G32B32_SFLOAT,offsetof(Vertex,n)},
            {2,0,VK_FORMAT_R32G32_SFLOAT,offsetof(Vertex,uv)},
            {3,0,VK_FORMAT_R32_UINT,offsetof(Vertex,material)}};
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        vi.vertexBindingDescriptionCount=1;vi.pVertexBindingDescriptions=&vb;
        vi.vertexAttributeDescriptionCount=4;vi.pVertexAttributeDescriptions=attrs;
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount=1;vp.scissorCount=1;
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode=VK_POLYGON_MODE_FILL;rs.lineWidth=1.f;rs.cullMode=VK_CULL_MODE_NONE;
        rs.frontFace=VK_FRONT_FACE_COUNTER_CLOCKWISE;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples=msaaSamples_;
        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        ds.depthTestEnable=VK_TRUE;ds.depthWriteEnable=VK_TRUE;
        ds.depthCompareOp=VK_COMPARE_OP_LESS_OR_EQUAL;
        VkPipelineColorBlendAttachmentState blend{};
        blend.colorWriteMask=VK_COLOR_COMPONENT_R_BIT|VK_COLOR_COMPONENT_G_BIT|VK_COLOR_COMPONENT_B_BIT|VK_COLOR_COMPONENT_A_BIT;
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount=1;cb.pAttachments=&blend;
        VkDynamicState dynamicStates[]={VK_DYNAMIC_STATE_VIEWPORT,VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dy.dynamicStateCount=2;dy.pDynamicStates=dynamicStates;
        VkGraphicsPipelineCreateInfo pi{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        pi.stageCount=2;pi.pStages=stages;pi.pVertexInputState=&vi;pi.pInputAssemblyState=&ia;
        pi.pViewportState=&vp;pi.pRasterizationState=&rs;pi.pMultisampleState=&ms;
        pi.pDepthStencilState=&ds;pi.pColorBlendState=&cb;pi.pDynamicState=&dy;
        pi.layout=layout_;pi.renderPass=renderPass_;
        // Optional opaque depth-only pipeline: same vertex shader and geometry,
        // but NO fragment shader or color writes. Transparent draw is excluded.
        // State is restored exactly for the normal color pass.
        auto depthPipeline=[&](VkPipeline* result,const char* label){
            const uint32_t stagesBefore=pi.stageCount;
            const VkColorComponentFlags maskBefore=blend.colorWriteMask;
            const VkBool32 writeBefore=ds.depthWriteEnable;
            pi.stageCount=1; // vertex only; fragment shader never runs.
            blend.colorWriteMask=0;
            ds.depthWriteEnable=VK_TRUE;
            vkcheck(vkCreateGraphicsPipelines(device_,pipelineCache_,1,&pi,nullptr,result),label);
            ds.depthWriteEnable=writeBefore;
            blend.colorWriteMask=maskBefore;
            pi.stageCount=stagesBefore;
        };
        vkcheck(vkCreateGraphicsPipelines(device_,pipelineCache_,1,&pi,nullptr,&opaquePipeline_),"opaque Vulkan pipeline");
        depthPipeline(&depthOpaque_,"opaque depth-only Vulkan pipeline");
        // VLK-R005: opaque color reuses depth already generated by the prepass.
        // Opt-in until depth and image parity are verified on hardware.
        const char* reuseDepth005=std::getenv("CSE_WARP_VLK_REUSE_DEPTH_005");
        const bool reuse005=depthPrepassEnabled_&&reuseDepth005&&std::strcmp(reuseDepth005,"1")==0;
        if(reuse005){
            VkPipeline candidate=VK_NULL_HANDLE;
            ds.depthWriteEnable=VK_FALSE;
            const VkResult result=vkCreateGraphicsPipelines(device_,pipelineCache_,1,&pi,nullptr,&candidate);
            ds.depthWriteEnable=VK_TRUE;
            if(result==VK_SUCCESS){
                vkDestroyPipeline(device_,opaquePipeline_,nullptr);
                opaquePipeline_=candidate;
            }else if(candidate)vkDestroyPipeline(device_,candidate,nullptr);
        }
        blend.blendEnable=VK_TRUE;blend.srcColorBlendFactor=VK_BLEND_FACTOR_SRC_ALPHA;
        blend.dstColorBlendFactor=VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        blend.colorBlendOp=VK_BLEND_OP_ADD;
        blend.srcAlphaBlendFactor=VK_BLEND_FACTOR_ONE;blend.dstAlphaBlendFactor=VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        blend.alphaBlendOp=VK_BLEND_OP_ADD;
        ds.depthWriteEnable=VK_FALSE;
        vkcheck(vkCreateGraphicsPipelines(device_,pipelineCache_,1,&pi,nullptr,&alphaPipeline_),"transparent Vulkan pipeline");
        // Third pipeline: original V17 instanced box geometry, no CPU tessellation per box.
        const auto boxCode=spirv(shaderFile("raster_box.vert.spv"));
        VkShaderModule boxModule=VK_NULL_HANDLE;
        VkShaderModuleCreateInfo boxCI{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        boxCI.codeSize=boxCode.size()*4;boxCI.pCode=boxCode.data();
        vkcheck(vkCreateShaderModule(device_,&boxCI,nullptr,&boxModule),"box shader module");
        stages[0].module=boxModule;
        std::array<VkVertexInputBindingDescription,2> boxBindings{{
            {0,sizeof(Vertex),VK_VERTEX_INPUT_RATE_VERTEX},
            {1,sizeof(vkmesh::BoxInstance),VK_VERTEX_INPUT_RATE_INSTANCE}
        }};
        std::array<VkVertexInputAttributeDescription,10> boxAttrs{};
        for(size_t i=0;i<4;i++)boxAttrs[i]=attrs[i];
        using Box=vkmesh::BoxInstance;
        boxAttrs[4]={4,1,VK_FORMAT_R32G32B32_SFLOAT,uint32_t(offsetof(Box,lo))};
        boxAttrs[5]={5,1,VK_FORMAT_R32_SFLOAT,uint32_t(offsetof(Box,uvScale))};
        boxAttrs[6]={6,1,VK_FORMAT_R32G32B32_SFLOAT,uint32_t(offsetof(Box,hi))};
        boxAttrs[7]={7,1,VK_FORMAT_R32_UINT,uint32_t(offsetof(Box,material))};
        boxAttrs[8]={8,1,VK_FORMAT_R32G32B32_SFLOAT,uint32_t(offsetof(Box,dimensions))};
        boxAttrs[9]={9,1,VK_FORMAT_R32_UINT,uint32_t(offsetof(Box,uvMode))};
        vi.vertexBindingDescriptionCount=2;vi.pVertexBindingDescriptions=boxBindings.data();
        vi.vertexAttributeDescriptionCount=uint32_t(boxAttrs.size());vi.pVertexAttributeDescriptions=boxAttrs.data();
        ds.depthWriteEnable=VK_TRUE;
        blend.blendEnable=VK_FALSE;
        vkcheck(vkCreateGraphicsPipelines(device_,pipelineCache_,1,&pi,nullptr,&boxPipeline_),"instanced box Vulkan pipeline");
        depthPipeline(&depthBox_,"instanced box depth-only Vulkan pipeline");
        vkDestroyShaderModule(device_,boxModule,nullptr);
        // Shared arbitrary meshes use the same material shading as ordinary
        // vertices, with affine and normal rows supplied per instance.
        {
            VkShaderModule module=VK_NULL_HANDLE;
            try {
            const auto code=spirv(shaderFile("raster_instance.vert.spv"));
            VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            ci.codeSize=code.size()*4;ci.pCode=code.data();
            vkcheck(vkCreateShaderModule(device_,&ci,nullptr,&module),"instance shader module");
            stages[0].module=module;
            std::array<VkVertexInputBindingDescription,2> bindings{{
                {0,sizeof(Vertex),VK_VERTEX_INPUT_RATE_VERTEX},
                {1,sizeof(InstanceTransform),VK_VERTEX_INPUT_RATE_INSTANCE}}};
            std::array<VkVertexInputAttributeDescription,10> attributes{};
            for(size_t i=0;i<4;i++)attributes[i]=attrs[i];
            for(uint32_t i=0;i<6;i++)attributes[4+i]={4+i,1,VK_FORMAT_R32G32B32A32_SFLOAT,i*16};
            vi.vertexBindingDescriptionCount=2;vi.pVertexBindingDescriptions=bindings.data();
            vi.vertexAttributeDescriptionCount=uint32_t(attributes.size());vi.pVertexAttributeDescriptions=attributes.data();
            const auto result=vkCreateGraphicsPipelines(device_,pipelineCache_,1,&pi,nullptr,&genericPipeline_);
            vkcheck(result,"generic instance pipeline");
            depthPipeline(&depthGeneric_,"generic instance depth pipeline");
            }catch(const std::exception& e){
                if(genericPipeline_)vkDestroyPipeline(device_,genericPipeline_,nullptr);
                if(depthGeneric_)vkDestroyPipeline(device_,depthGeneric_,nullptr);
                genericPipeline_=depthGeneric_=VK_NULL_HANDLE;
                std::clog<<"[CSE WARP Vulkan] generic instancing unavailable: "<<e.what()<<"\n";
            }
            if(module)vkDestroyShaderModule(device_,module,nullptr);
        }

        // Shared canopy geometry: V17 CPU-generated foliage uses a 32-byte instance.
        const auto foliageCode=spirv(shaderFile("raster_foliage.vert.spv"));
        VkShaderModule foliageModule=VK_NULL_HANDLE;
        VkShaderModuleCreateInfo folCI{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        folCI.codeSize=foliageCode.size()*4;folCI.pCode=foliageCode.data();
        vkcheck(vkCreateShaderModule(device_,&folCI,nullptr,&foliageModule),"foliage shader module");
        stages[0].module=foliageModule;
        std::array<VkVertexInputBindingDescription,2> folBindings{{
            {0,sizeof(Vertex),VK_VERTEX_INPUT_RATE_VERTEX},
            {1,sizeof(vkmesh::FoliageInstance),VK_VERTEX_INPUT_RATE_INSTANCE}
        }};
        std::array<VkVertexInputAttributeDescription,8> folAttrs{};
        for(size_t i=0;i<4;i++)folAttrs[i]=attrs[i];
        using Foliage=vkmesh::FoliageInstance;
        folAttrs[4]={4,1,VK_FORMAT_R32G32B32_SFLOAT,uint32_t(offsetof(Foliage,center))};
        folAttrs[5]={5,1,VK_FORMAT_R32_UINT,uint32_t(offsetof(Foliage,material))};
        folAttrs[6]={6,1,VK_FORMAT_R32G32B32_SFLOAT,uint32_t(offsetof(Foliage,radii))};
        folAttrs[7]={7,1,VK_FORMAT_R32_SFLOAT,uint32_t(offsetof(Foliage,padding))};
        vi.vertexBindingDescriptionCount=2;vi.pVertexBindingDescriptions=folBindings.data();
        vi.vertexAttributeDescriptionCount=uint32_t(folAttrs.size());vi.pVertexAttributeDescriptions=folAttrs.data();
        vkcheck(vkCreateGraphicsPipelines(device_,pipelineCache_,1,&pi,nullptr,&foliagePipeline_),"instanced foliage Vulkan pipeline");
        depthPipeline(&depthFoliage_,"instanced foliage depth-only Vulkan pipeline");
        vkDestroyShaderModule(device_,foliageModule,nullptr);

        // Dedicated fullscreen sky pass (no vertex buffer, no depth test or write).
        // Vulkan pipeline/descriptor layout follows the official Khronos contract.
        const auto skyVsCode=spirv(shaderFile("sky.vert.spv"));
        const auto skyFsCode=spirv(shaderFile("sky.frag.spv"));
        VkShaderModule skyModules[2]{};
        for(int i=0;i<2;++i){
            const auto& code=i?skyFsCode:skyVsCode;
            VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            info.codeSize=code.size()*sizeof(uint32_t);info.pCode=code.data();
            vkcheck(vkCreateShaderModule(device_,&info,nullptr,&skyModules[i]),"sky SPIR-V shader");
        }
        VkPipelineShaderStageCreateInfo skyStages[2]={stages[0],stages[1]};
        skyStages[0].module=skyModules[0];
        skyStages[1].module=skyModules[1];
        VkPipelineVertexInputStateCreateInfo emptyVertex{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        VkPipelineDepthStencilStateCreateInfo skyDepth=ds;
        // With the optional prepass, shade only untouched background pixels.
        // Otherwise draw the sky first and let the opaque color pass overwrite it.
        skyDepth.depthTestEnable=depthPrepassEnabled_?VK_TRUE:VK_FALSE;
        skyDepth.depthWriteEnable=VK_FALSE;
        skyDepth.depthCompareOp=depthPrepassEnabled_?VK_COMPARE_OP_EQUAL:VK_COMPARE_OP_ALWAYS;
        VkGraphicsPipelineCreateInfo skyPi=pi;
        skyPi.pStages=skyStages;
        skyPi.pVertexInputState=&emptyVertex;
        skyPi.pDepthStencilState=&skyDepth;
        vkcheck(vkCreateGraphicsPipelines(device_,pipelineCache_,1,&skyPi,nullptr,&skyPipeline_),
                "atmospheric sky Vulkan graphics pipeline");
        const auto fogCode=spirv(shaderFile(msaaSamples_==VK_SAMPLE_COUNT_1_BIT?"atmosphere.frag.spv":"atmosphere_ms.frag.spv"));
        VkShaderModule fogModule=VK_NULL_HANDLE;VkShaderModuleCreateInfo fi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        fi.codeSize=fogCode.size()*sizeof(uint32_t);fi.pCode=fogCode.data();
        vkcheck(vkCreateShaderModule(device_,&fi,nullptr,&fogModule),"Z Atmosphere SPIR-V");
        VkPipelineShaderStageCreateInfo fogStages[2]={skyStages[0],skyStages[1]};fogStages[1].module=fogModule;
        VkPipelineDepthStencilStateCreateInfo fogDs=skyDepth;fogDs.depthTestEnable=VK_FALSE;fogDs.depthWriteEnable=VK_FALSE;
        VkPipelineColorBlendAttachmentState fogBlend{};fogBlend.blendEnable=VK_TRUE;
        fogBlend.srcColorBlendFactor=VK_BLEND_FACTOR_ONE;fogBlend.dstColorBlendFactor=VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        fogBlend.colorBlendOp=VK_BLEND_OP_ADD;fogBlend.srcAlphaBlendFactor=VK_BLEND_FACTOR_ZERO;fogBlend.dstAlphaBlendFactor=VK_BLEND_FACTOR_ONE;fogBlend.alphaBlendOp=VK_BLEND_OP_ADD;
        fogBlend.colorWriteMask=VK_COLOR_COMPONENT_R_BIT|VK_COLOR_COMPONENT_G_BIT|VK_COLOR_COMPONENT_B_BIT|VK_COLOR_COMPONENT_A_BIT;
        VkPipelineColorBlendStateCreateInfo fogCb=cb;fogCb.pAttachments=&fogBlend;
        VkGraphicsPipelineCreateInfo fogPi=skyPi;fogPi.pStages=fogStages;fogPi.subpass=1;fogPi.pDepthStencilState=&fogDs;fogPi.pColorBlendState=&fogCb;
        vkcheck(vkCreateGraphicsPipelines(device_,pipelineCache_,1,&fogPi,nullptr,&atmospherePipeline_),"Z Atmosphere Vulkan pipeline");
        vkDestroyShaderModule(device_,fogModule,nullptr);
        vkDestroyShaderModule(device_,skyModules[0],nullptr);
        vkDestroyShaderModule(device_,skyModules[1],nullptr);
        vkDestroyShaderModule(device_,modules[0],nullptr);
        vkDestroyShaderModule(device_,modules[1],nullptr);
    }
    void targets(uint32_t w,uint32_t h){
        if(w==width_&&h==height_)return;
        if(framebuffer_)vkDestroyFramebuffer(device_,framebuffer_,nullptr);
        framebuffer_=VK_NULL_HANDLE;
        free(color_);free(msColor_);free(depth_);free(readback_);
        width_=w;height_=h;activeDescriptorReady_=false;
        color_=image(w,h,1,colorFormat_,
                     VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT|
                     VK_IMAGE_USAGE_TRANSFER_DST_BIT,VK_IMAGE_ASPECT_COLOR_BIT);
        if(msaaSamples_!=VK_SAMPLE_COUNT_1_BIT)
            msColor_=image(w,h,1,colorFormat_,VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
                           VK_IMAGE_ASPECT_COLOR_BIT,false,1,msaaSamples_);
        depth_=image(w,h,1,depthFormat_,VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT|VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT,
                     VK_IMAGE_ASPECT_DEPTH_BIT,false,1,msaaSamples_);
        VkImageView views[3]={msaaSamples_==VK_SAMPLE_COUNT_1_BIT?color_.view:msColor_.view,
                              depth_.view,color_.view};
        VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fb.renderPass=renderPass_;
        fb.attachmentCount=msaaSamples_==VK_SAMPLE_COUNT_1_BIT?2:3;
        fb.pAttachments=views;fb.width=w;fb.height=h;fb.layers=1;
        vkcheck(vkCreateFramebuffer(device_,&fb,nullptr,&framebuffer_),"Vulkan framebuffer");
        if(!displaySurface_)readback_=buffer(VkDeviceSize(w)*h*4,VK_BUFFER_USAGE_TRANSFER_DST_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,true);
        std::clog<<"[CSE WARP Vulkan] Readback memory HOST_CACHED="
                 <<bool(readback_.flags&VK_MEMORY_PROPERTY_HOST_CACHED_BIT)
                 <<" HOST_COHERENT="<<bool(readback_.flags&VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)<<"\n";
    }
    void textures(const Scene& scene){
        free(albedo_);free(surface_);
        free(detailAlbedo_);free(detailSurface_);
        protectedLayer_.fill(-1);
        const uint32_t layers=uint32_t(std::max<size_t>(1,std::min<size_t>(kMaxMaterials,scene.mat.size())));
        if(layers>props_.limits.maxImageArrayLayers)
            throw std::runtime_error("GPU maxImageArrayLayers insufficient for scene");
        // Allocate within a fixed working set on shared-memory HD620. Keep full
        // 2048 pixels when there are few materials; reduce only busy scenes.
        uint64_t budget=128ull*1024ull*1024ull;
        for(uint32_t i=0;i<memoryTypes_.memoryHeapCount;i++)
            if(memoryTypes_.memoryHeaps[i].flags&VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)
                budget=std::min(budget,std::max<uint64_t>(16ull*1024ull*1024ull,memoryTypes_.memoryHeaps[i].size/8));
        uint32_t side=128;
        for(uint32_t candidate:{256u,512u,1024u,2048u})
            if(candidate<=props_.limits.maxImageDimension2D &&
               uint64_t(candidate)*candidate*layers*8ull<=budget)side=candidate;
        if(side>props_.limits.maxImageDimension2D)
            throw std::runtime_error("GPU image dimensions too small");
        auto supportsLinearBlit=[&](VkFormat format){
            VkFormatProperties properties{};
            vkGetPhysicalDeviceFormatProperties(physical_,format,&properties);
            constexpr VkFormatFeatureFlags required=VK_FORMAT_FEATURE_BLIT_SRC_BIT |
               VK_FORMAT_FEATURE_BLIT_DST_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
            return (properties.optimalTilingFeatures&required)==required;
        };
        const bool supported=supportsLinearBlit(VK_FORMAT_R8G8B8A8_SRGB) &&
                             supportsLinearBlit(VK_FORMAT_R8G8B8A8_UNORM);
        uint32_t levels=1;
        if(supported){
            for(uint32_t n=2;n<=vkmips::levelCount(side);n++){
                if(vkmips::texelsForLevels(side,n)*layers*8ull<=budget)
                    levels=n;
                else break;
            }
        }
        // Never reduce the original base texture resolution to fit mips.
        // If the budget is tight, keep fewer mips; preserve level 0.
        std::clog<<"[CSE WARP Vulkan] PBR array layers="<<layers
                 <<" texture-side="<<side<<" pixels, mip-levels="<<levels
                 <<" trilinear="<<(levels>1?"yes":"unsupported")<<", budget="
                 <<budget/(1024*1024)<<" MiB\n";
        const VkImageUsageFlags usage=VK_IMAGE_USAGE_SAMPLED_BIT |
            VK_IMAGE_USAGE_TRANSFER_DST_BIT | (levels>1?VK_IMAGE_USAGE_TRANSFER_SRC_BIT:0u);
        albedo_=image(side,side,layers,VK_FORMAT_R8G8B8A8_SRGB,
                      usage,VK_IMAGE_ASPECT_COLOR_BIT,true,levels);
        surface_=image(side,side,layers,VK_FORMAT_R8G8B8A8_UNORM,
                       usage,VK_IMAGE_ASPECT_COLOR_BIT,true,levels);
        std::vector<uint32_t> alb(size_t(side)*side*layers,0xff808080u);
        std::vector<uint32_t> surf(alb.size(),0xffFF8080u); // norm (128,128,255), roughness 255
        for(uint32_t layer=0;layer<layers&&layer<scene.mat.size();layer++){
            const Material& m=scene.mat[layer];
            const ColorLevel* color=nearestLevel(m.colorMip,side);
            const Level* legacy=nearestLevel(m.mip,side);
            const Level* normal=nearestLevel(m.normalMip,side);
            const Level* rough=nearestLevel(m.roughnessMip,side);
            for(uint32_t y=0;y<side;y++)for(uint32_t x=0;x<side;x++){
                const size_t index=size_t(layer)*side*side+size_t(y)*side+x;
                uint32_t rgb=0x999999u;
                if(color&&!color->p.empty()&&color->size){
                    const size_t i=size_t(y*color->size/side)*color->size+(x*color->size/side);
                    if(i<color->p.size())rgb=color->p[i]&0xffffffu;
                }else if(legacy&&!legacy->p.empty()&&legacy->size){
                    const size_t i=size_t(y*legacy->size/side)*legacy->size+(x*legacy->size/side);
                    if(i<legacy->p.size())rgb=unpack565(legacy->p[i]);
                }
                alb[index]=rgba8(rgb);
                uint32_t n=0x8080ffu;
                if(normal&&!normal->p.empty()&&normal->size){
                    const size_t i=size_t(y*normal->size/side)*normal->size+(x*normal->size/side);
                    if(i<normal->p.size())n=unpack565(normal->p[i]);
                }
                uint32_t rv=255;
                if(rough&&!rough->p.empty()&&rough->size){
                    const size_t i=size_t(y*rough->size/side)*rough->size+(x*rough->size/side);
                    if(i<rough->p.size()){
                        const uint32_t c=unpack565(rough->p[i]);
                        rv=((c>>16&255u)+(c>>8&255u)+(c&255u))/3;
                    }
                }
                surf[index]=(n>>16&255u)|((n>>8&255u)<<8)|((n&255u)<<16)|(rv<<24);
            }
        }
        uploadImage(albedo_,alb.data(),alb.size()*sizeof(uint32_t));
        uploadImage(surface_,surf.data(),surf.size()*sizeof(uint32_t));

        // A separate GPU texture tier for any scene-authored 'preserve' material.
        // Only those materials consume high-resolution memory; default auto
        // materials retain the exact historical budget, sampling and colors.
        std::vector<uint32_t> protectedIds;
        uint32_t highSide=0;
        for(uint32_t m=0;m<scene.mat.size();++m){
            const Material& material=scene.mat[m];
            if(!material.preserveTextureDetail)continue;
            if(material.colorMip.empty()||material.colorMip.front().size<material.minimumTextureResolution)
                throw std::runtime_error("Texture preservation impossible: source mip missing for "+material.name);
            highSide=std::max(highSide,material.colorMip.front().size);
            protectedLayer_[m]=int32_t(protectedIds.size());
            protectedIds.push_back(m);
        }
        if(!protectedIds.empty()){
            if(highSide>props_.limits.maxImageDimension2D ||
               protectedIds.size()>props_.limits.maxImageArrayLayers)
                throw std::runtime_error("GPU cannot preserve requested texture resolution/layers");
            const uint32_t protectedMipLevels=supported?vkmips::levelCount(highSide):1u;
            const uint64_t baseTexels=uint64_t(highSide)*highSide;
            const uint64_t protectedAlbedoTexels=vkmips::texelsForLevels(highSide,protectedMipLevels);
            const uint64_t needed=(protectedAlbedoTexels+baseTexels)*protectedIds.size()*4ull;
            // Count the optical mip chain against the same hard budget. The main
            // protected sampler remains at LOD 0; Escargot gets its own filtered sampler.
            constexpr uint64_t kMaxProtectedBytes=256ull*1024ull*1024ull;
            if(needed>kMaxProtectedBytes)
                throw std::runtime_error("Protected PBR textures exceed 256 MiB budget; split assets or raise compatible GPU capacity");
            const VkImageUsageFlags protectedAlbedoUsage=VK_IMAGE_USAGE_SAMPLED_BIT|
                VK_IMAGE_USAGE_TRANSFER_DST_BIT|
                (protectedMipLevels>1?VK_IMAGE_USAGE_TRANSFER_SRC_BIT:0u);
            detailAlbedo_=image(highSide,highSide,uint32_t(protectedIds.size()),
                VK_FORMAT_R8G8B8A8_SRGB,protectedAlbedoUsage,
                VK_IMAGE_ASPECT_COLOR_BIT,true,protectedMipLevels);
            detailSurface_=image(highSide,highSide,uint32_t(protectedIds.size()),
                VK_FORMAT_R8G8B8A8_UNORM,VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                VK_IMAGE_ASPECT_COLOR_BIT,true);
            const size_t layerPixels=size_t(highSide)*highSide;
            std::vector<uint32_t> albedoHigh(layerPixels*protectedIds.size(),0xff808080u);
            std::vector<uint32_t> surfaceHigh(layerPixels*protectedIds.size(),0xffff8080u);
            for(size_t layer=0;layer<protectedIds.size();++layer){
                const Material& mat=scene.mat[protectedIds[layer]];
                const ColorLevel* color=nearestLevel(mat.colorMip,highSide);
                const Level* legacy=nearestLevel(mat.mip,highSide);
                const Level* normal=nearestLevel(mat.normalMip,highSide);
                const Level* rough=nearestLevel(mat.roughnessMip,highSide);
                if(!color || color->size<mat.minimumTextureResolution)
                    throw std::runtime_error("Protected color mip resolution below descriptor minimum: "+mat.name);
                for(uint32_t y=0;y<highSide;y++)for(uint32_t x=0;x<highSide;x++){
                    const size_t dst=layer*layerPixels+size_t(y)*highSide+x;
                    uint32_t rgb=0x999999u;
                    if(color&&!color->p.empty()&&color->size){
                        const size_t at=size_t(y*color->size/highSide)*color->size+(x*color->size/highSide);
                        if(at<color->p.size())rgb=color->p[at]&0xffffffu;
                    }else if(legacy&&!legacy->p.empty()&&legacy->size){
                        const size_t at=size_t(y*legacy->size/highSide)*legacy->size+(x*legacy->size/highSide);
                        if(at<legacy->p.size())rgb=unpack565(legacy->p[at]);
                    }
                    albedoHigh[dst]=rgba8(rgb);
                    uint32_t n=0x8080ffu;
                    if(normal&&!normal->p.empty()&&normal->size){
                        const size_t at=size_t(y*normal->size/highSide)*normal->size+(x*normal->size/highSide);
                        if(at<normal->p.size())n=unpack565(normal->p[at]);
                    }
                    uint32_t rv=255;
                    if(rough&&!rough->p.empty()&&rough->size){
                        const size_t at=size_t(y*rough->size/highSide)*rough->size+(x*rough->size/highSide);
                        if(at<rough->p.size()){
                            const uint32_t c=unpack565(rough->p[at]);
                            rv=((c>>16&255u)+(c>>8&255u)+(c&255u))/3;
                        }
                    }
                    surfaceHigh[dst]=(n>>16&255u)|((n>>8&255u)<<8)|((n&255u)<<16)|(rv<<24);
                }
            }
            uploadImage(detailAlbedo_,albedoHigh.data(),albedoHigh.size()*sizeof(uint32_t));
            uploadImage(detailSurface_,surfaceHigh.data(),surfaceHigh.size()*sizeof(uint32_t));
            std::clog<<"[CSE WARP Vulkan] Protected texture tier: "<<protectedIds.size()
                     <<" materials, "<<highSide<<"x"<<highSide<<", optical mip-levels="
                     <<protectedMipLevels<<", "<<needed/(1024*1024)
                     <<" MiB, stable trilinear reflection sampling\n";
        }
    }
    bool shadowCompactFor(const ShadowMap& sh){
        const int width=shadowWidth(sh);
        const bool valid=sh.size>0&&sh.size<=4096&&width>0&&width<=4096&&
                         sh.d.size()==size_t(width)*sh.size;
        if(!valid)return false;
        if(shadowR16Support_<0){
            VkFormatProperties p{};
            vkGetPhysicalDeviceFormatProperties(physical_,VK_FORMAT_R16_UNORM,&p);
            const VkFormatFeatureFlags needed=VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT|VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
            shadowR16Support_=(p.optimalTilingFeatures&needed)==needed?1:0;
        }
        return shadowR16Support_==1&&zshadow005::prefer16(sh);
    }
    // Batch all changed depth and edge rows in a single staging submission.
    // Partial copies preserve the untouched image rows and their layout.
    void uploadShadowImages(const ShadowMap& sh,bool valid,bool compact,bool refine,
                            const shadow_upload::Plan& depthPlan,
                            const shadow_upload::Plan& edgePlan) {
        using namespace shadow_upload;
        if(depthPlan.mode==Mode::Unchanged&&edgePlan.mode==Mode::Unchanged)return;
        cse::warp::profile::Scope uploadTiming(cse::warp::profile::Stage::VkShadowUpload);
        static const std::vector<float> noGlobal;
        static const std::vector<std::array<float,4>> noEdge(1);
        const auto& global=valid&&zshadow005::globalReady(sh)?sh.globalDepth:noGlobal;
        const auto& edges=refine?sh.edgeAtlas:noEdge;
        const auto rowsFor=[](const Plan& p,int height) {
            std::vector<Rows> rows;
            if(p.mode==Mode::Full)rows.push_back({0,height});
            else if(p.mode==Mode::Partial)rows.assign(p.rows.begin(),p.rows.begin()+p.count);
            return rows;
        };
        const auto depthRows=rowsFor(depthPlan,int(shadow_.height));
        const auto edgeRows=rowsFor(edgePlan,int(shadowEdge_.height));
        std::vector<VkBufferImageCopy> depthCopies,edgeCopies;
        size_t bytes=0;
        const auto add=[&](Texture& tex,const std::vector<Rows>& rows,size_t texelBytes,
                           std::vector<VkBufferImageCopy>& copies) {
            for(const auto r:rows) {
                // R32G32B32A32 copies require a texel-aligned offset.
                bytes=(bytes+15u)&~size_t(15u);
                VkBufferImageCopy copy{};
                copy.bufferOffset=bytes;
                copy.imageSubresource.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
                copy.imageSubresource.layerCount=1;
                copy.imageOffset.y=r.first;
                copy.imageExtent={tex.width,uint32_t(r.last-r.first),1};
                copies.push_back(copy);
                bytes+=size_t(tex.width)*size_t(r.last-r.first)*texelBytes;
            }
        };
        add(shadow_,depthRows,compact?sizeof(uint16_t):sizeof(float),depthCopies);
        add(shadowEdge_,edgeRows,sizeof(std::array<float,4>),edgeCopies);
        if(!bytes)return;
        Buffer stage=buffer(bytes,VK_BUFFER_USAGE_TRANSFER_SRC_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
        {
            cse::warp::profile::Scope pack(cse::warp::profile::Stage::VkShadowPack);
            auto* mapped=static_cast<unsigned char*>(stage.mapped);
            for(size_t i=0;i<depthRows.size();++i) {
                auto* dst=mapped+size_t(depthCopies[i].bufferOffset);
                const auto r=depthRows[i];
                if(!valid) {
                    const float fallback=1e9f;
                    std::memcpy(dst,&fallback,sizeof(fallback));
                } else if(compact) {
                    writeRows(reinterpret_cast<uint16_t*>(dst),int(shadow_.width),r,sh.d,global,
                        uint16_t(UINT16_MAX),[&](float z){return zshadow005::quantize(z,sh.depthRange);});
                } else {
                    copyRows(reinterpret_cast<float*>(dst),int(shadow_.width),r,sh.d,global,INF);
                }
            }
            for(size_t i=0;i<edgeRows.size();++i) {
                const auto r=edgeRows[i];
                std::memcpy(mapped+size_t(edgeCopies[i].bufferOffset),
                    edges.data()+size_t(r.first)*shadowEdge_.width,
                    size_t(r.last-r.first)*shadowEdge_.width*sizeof(edges[0]));
            }
        }
        flush(stage);begin();
        const auto copy=[&](Texture& tex,const Plan& plan,const std::vector<VkBufferImageCopy>& copies) {
            if(copies.empty())return;
            const bool partial=plan.mode==Mode::Partial;
            barrier(tex,partial?VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:VK_IMAGE_LAYOUT_UNDEFINED,
                    VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,partial?VK_ACCESS_MEMORY_READ_BIT:0,
                    VK_ACCESS_TRANSFER_WRITE_BIT,partial?VK_PIPELINE_STAGE_ALL_COMMANDS_BIT:
                    VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT);
            vkCmdCopyBufferToImage(cmd_,stage.handle,tex.image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                   uint32_t(copies.size()),copies.data());
            barrier(tex,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT,
                    VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
        };
        copy(shadow_,depthPlan,depthCopies);
        copy(shadowEdge_,edgePlan,edgeCopies);
        submit();free(stage);
    }
    void updateShadow(const ShadowMap& sh){
        using namespace shadow_upload;
        const int requestedWidth=shadowWidth(sh);
        const bool valid=sh.size>0&&sh.size<=4096&&requestedWidth>0&&requestedWidth<=4096&&
                         sh.d.size()==size_t(requestedWidth)*sh.size;
        const uint32_t height=valid?uint32_t(sh.size):1,width=valid?uint32_t(requestedWidth):1;
        const bool compact=shadowCompactFor(sh);
        const uint32_t packedHeight=valid?uint32_t(zshadow005::packedHeight(sh)):1u;
        if(sh.immutableSerial!=0&&sh.immutableSerial==shadowImmutableSerial_&&height==shadowSize_&&
           width==shadowWidth_&&compact==shadowCompact_&&shadow_.image&&
           shadow_.height==packedHeight&&shadowEdge_.image)return;
        const bool refine=valid&&shadowEdgeReady(sh);
        bool descriptorsChanged=false;
        if(!shadow_.image||shadow_.width!=width||shadow_.height!=packedHeight||compact!=shadowCompact_){
            free(shadow_);shadowDepthUploadCache_.clear();
            shadow_=image(width,packedHeight,1,compact?VK_FORMAT_R16_UNORM:VK_FORMAT_R32_SFLOAT,
                          VK_IMAGE_USAGE_TRANSFER_DST_BIT|VK_IMAGE_USAGE_SAMPLED_BIT,VK_IMAGE_ASPECT_COLOR_BIT);
            descriptorsChanged=true;
        }
        const uint32_t ew=refine?shadowEdgeAtlasWidth:1u,eh=refine?sh.edgeAtlasHeight:1u;
        if(!shadowEdge_.image||shadowEdge_.width!=ew||shadowEdge_.height!=eh){
            free(shadowEdge_);shadowEdgeUploadCache_.clear();
            shadowEdge_=image(ew,eh,1,VK_FORMAT_R32G32B32A32_SFLOAT,
                VK_IMAGE_USAGE_TRANSFER_DST_BIT|VK_IMAGE_USAGE_SAMPLED_BIT,VK_IMAGE_ASPECT_COLOR_BIT);
            descriptorsChanged=true;
        }
        static const std::vector<float> noGlobal, fallbackDepth{1e9f};
        static const std::vector<std::array<float,4>> noEdges(1),emptyEdges;
        const auto& fine=valid?sh.d:fallbackDepth;
        const auto& global=valid&&zshadow005::globalReady(sh)?sh.globalDepth:noGlobal;
        const auto& edges=refine?sh.edgeAtlas:noEdges;
        const char* bypass=std::getenv("M3D_V17_DISABLE_SHADOW_UPLOAD_CACHE");
        const bool enabled=!(bypass&&std::strcmp(bypass,"1")==0);
        const bool cacheDepth=enabled&&(fine.size()+global.size())<=cacheLimitBytes/sizeof(float);
        const bool cacheEdge=enabled&&edges.size()<=cacheLimitBytes/sizeof(edges[0]);
        const Plan depthPlan=cacheDepth&&(!compact||shadowDepthScale_==sh.depthRange)?
            plan(int(width),int(packedHeight),fine,global,shadowDepthUploadCache_):Plan{};
        const Plan edgePlan=cacheEdge?plan(int(ew),int(eh),edges,emptyEdges,shadowEdgeUploadCache_):Plan{};
        uploadShadowImages(sh,valid,compact,refine,depthPlan,edgePlan);
        if(cacheDepth){try{rememberRows(int(width),fine,global,shadowDepthUploadCache_,depthPlan);}
            catch(const std::bad_alloc&){shadowDepthUploadCache_.clear();}}
        else std::vector<float>().swap(shadowDepthUploadCache_);
        if(cacheEdge){try{rememberRows(int(ew),edges,emptyEdges,shadowEdgeUploadCache_,edgePlan);}
            catch(const std::bad_alloc&){shadowEdgeUploadCache_.clear();}}
        else std::vector<std::array<float,4>>().swap(shadowEdgeUploadCache_);
        shadowCompact_=compact;shadowDepthScale_=compact?sh.depthRange:1.f;
        shadowSize_=height;shadowWidth_=width;shadowImmutableSerial_=sh.immutableSerial;
        if(descriptorsChanged)updateDescriptors();
    }
    // Update only authored raster triangles. Scene readers have been retired
    // by render() before this path is entered when frames are in flight.
    bool updateRasterObjects(const Scene& scene,bool optical){
        if(scenePointer_!=&scene || sceneIdentity_!=scene.gpuCacheIdentity ||
           scene.gpuGeometryLayoutRevision!=rasterLayoutRevision_ ||
           scene.gpuCacheRevision-rasterCacheRevision_!=scene.gpuGeometryRevision-rasterRevision_ ||
           groundBounds(scene)!=rasterGroundBounds_ ||
           (optical && (scene.escargotReceiverIds.size()!=scene.obj.size() ||
                        scene.escargotReceiverIds.data()!=rasterReceiverData_ ||
                        scene.escargotReceiverIds.size()!=rasterReceiverCount_)) ||
           !rasterUpdates_.canUpdate(scene,rasterRevision_,vertexCount_,glass_.size()))
            return false;
        if(vertexCount_ && !vertices_.handle)return false;
        std::vector<Vertex> upload;
        std::vector<VkBufferCopy> copies;
        bool glassMoved=false;
        rasterUpdates_.visitChanged(scene,rasterRevision_,[&](const SourceObject& object){
            uint32_t lo=UINT32_MAX,hi=0;
            for(uint32_t j=0;j<object.triangleCount;++j){
                const uint32_t source=object.firstTriangle+j;
                const auto& tri=scene.obj[source];
                const uint32_t entry=rasterUpdates_.slot(source),slot=RasterUpdates::offset(entry);
                const V positions[]={tri.a,tri.b,tri.c};
                const V normals[]={tri.n0,tri.n1,tri.n2};
                const V uvs[]={tri.uv0,tri.uv1,tri.uv2};
                if(RasterUpdates::transparent(entry)){
                    glassMoved=true;auto& target=glass_[slot];
                    for(unsigned k=0;k<3;++k)
                        vkmesh::put(target.v[k],positions[k],normals[k],uvs[k].x,uvs[k].y,tri.mat);
                    target.center=(tri.a+tri.b+tri.c)/3.f;
                }else{
                    const VkDeviceSize src=VkDeviceSize(upload.size())*sizeof(Vertex);
                    const VkDeviceSize dst=VkDeviceSize(slot)*sizeof(Vertex),bytes=3u*sizeof(Vertex);
                    if(!copies.empty() && copies.back().srcOffset+copies.back().size==src &&
                       copies.back().dstOffset+copies.back().size==dst)copies.back().size+=bytes;
                    else copies.push_back(VkBufferCopy{src,dst,bytes});
                    for(unsigned k=0;k<3;++k){
                        Vertex v{};vkmesh::put(v,positions[k],normals[k],uvs[k].x,uvs[k].y,tri.mat);
                        upload.push_back(v);
                    }
                    lo=std::min(lo,slot);hi=std::max(hi,slot+3u);
                }
            }
            if(lo!=UINT32_MAX){
                auto it=std::lower_bound(chunks_.begin(),chunks_.end(),lo,
                    [](const Chunk& c,uint32_t v){return uint64_t(c.first)+c.count<=v;});
                for(;it!=chunks_.end() && it->first<hi;++it){
                    it->lo={std::min(it->lo.x,object.mn.x),std::min(it->lo.y,object.mn.y),std::min(it->lo.z,object.mn.z)};
                    it->hi={std::max(it->hi.x,object.mx.x),std::max(it->hi.y,object.mx.y),std::max(it->hi.z,object.mx.z)};
                }
            }
        });
        if(!upload.empty()){
            const size_t bytes=upload.size()*sizeof(Vertex);
            Buffer stage=buffer(bytes,VK_BUFFER_USAGE_TRANSFER_SRC_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
            std::memcpy(stage.mapped,upload.data(),bytes);flush(stage);
            begin();
            VkBufferMemoryBarrier before{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
            before.srcAccessMask=VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT;before.dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
            before.srcQueueFamilyIndex=before.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
            before.buffer=vertices_.handle;before.size=VK_WHOLE_SIZE;
            vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_VERTEX_INPUT_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 0,0,nullptr,1,&before,0,nullptr);
            vkCmdCopyBuffer(cmd_,stage.handle,vertices_.handle,uint32_t(copies.size()),copies.data());
            VkBufferMemoryBarrier after=before;
            after.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;after.dstAccessMask=VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT;
            vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_VERTEX_INPUT_BIT,
                                 0,0,nullptr,1,&after,0,nullptr);
            submit();free(stage);
        }
        if(glassMoved){
            glassSort_.build(glass_);++glassRevision006_;
            glassUploadedRevision006_=~uint64_t(0);glassUploaded006_.clear();
        }
        rasterRevision_=scene.gpuGeometryRevision;rasterCacheRevision_=scene.gpuCacheRevision;
        return true;
    }
    // No geometry generation, allocation or texture upload when a mutable
    // scene contains only opaque instances of the already cached box mesh.
    // Same byte layout, material UV mapping and chunk culling as vkmesh::build().
    bool updateGenericInstances(const Scene& scene){
        if(!genericTransforms_.mapped || scenePointer_!=&scene ||
           sceneIdentity_!=scene.gpuCacheIdentity)return false;
        bool dirty=false;
        const bool ok=generic_.update(scene,[&](uint32_t slot,const InstanceTransform& transform){
            std::memcpy(static_cast<char*>(genericTransforms_.mapped)+size_t(slot)*sizeof(transform),
                        &transform,sizeof(transform));
            dirty=true;
        });
        if(dirty)flush(genericTransforms_);
        return ok;
    }
    bool updateV18Boxes(const Scene& scene){
        if(!v18BoxCache_ || !boxInstances_.mapped || !scene.gpuObjectTransformsOnly ||
           scenePointer_!=&scene || sceneIdentity_!=scene.gpuCacheIdentity ||
           scene.sourceBoxes.size()!=v18Boxes_.size() ||
           groundBounds(scene)!=v18GroundBounds_)return false;
        // A non-box edit requires a full mesh rebuild. No writes occur until
        // every changed source item and box mapping has been validated.
        std::vector<uint32_t> changed;
        for(size_t i=0;i<scene.sourceBoxes.size();++i)
            if(scene.sourceBoxes[i].firstTriangle!=v18BoxFirst_[i])return false;
        for(const auto& item:scene.sourceObjects){
            if(item.transformRevision<=v18BoxRevision_)continue;
            const auto it=std::lower_bound(v18BoxFirst_.begin(),v18BoxFirst_.end(),item.firstTriangle);
            if(it==v18BoxFirst_.end()||*it!=item.firstTriangle)return false;
            changed.push_back(uint32_t(it-v18BoxFirst_.begin()));
        }
        for(const auto i:changed){
            const auto& box=scene.sourceBoxes[i];
            auto& inst=v18Boxes_[i];
            inst.lo[0]=box.mn.x;inst.lo[1]=box.mn.y;inst.lo[2]=box.mn.z;
            inst.hi[0]=box.mx.x;inst.hi[1]=box.mx.y;inst.hi[2]=box.mx.z;
            inst.dimensions[0]=box.mx.x-box.mn.x;
            inst.dimensions[1]=box.mx.y-box.mn.y;
            inst.dimensions[2]=box.mx.z-box.mn.z;
            std::memcpy(static_cast<char*>(boxInstances_.mapped)+size_t(i)*sizeof(inst),&inst,sizeof(inst));
            // V18 uses one chunk per box for visibility.
            if(i<boxChunks_.size() && boxChunks_[i].first==i && boxChunks_[i].count==1){
                boxChunks_[i].lo=box.mn;boxChunks_[i].hi=box.mx;
            }else return false;
        }
        if(!changed.empty())flush(boxInstances_);
        v18BoxRevision_=scene.gpuGeometryRevision;
        return true;
    }
    bool updateBoxInstances(const Scene& scene){
        if(!fastBoxCache_ || !boxInstances_.mapped ||
           !scene.sourceBoxes.empty() || !scene.sourceFoliage.empty() ||
           scene.finiteGround || scene.mat.size()!=1 ||
           cachedGroundBounds_!=groundBounds(scene) ||
           scene.obj.size()!=boxCpuCache_.size() ||
           scene.obj.size()!=boxCount_)return false;
        bool dirty=false;
        for(size_t i=0;i<scene.obj.size();++i){
            const Obj& obj=scene.obj[i];
            if(obj.kind!=Kind::Box || obj.mat>=scene.mat.size() ||
               scene.mat[obj.mat].transmissionPercent>0)return false;
            vkmesh::BoxInstance inst{};
            inst.lo[0]=obj.mn.x;inst.lo[1]=obj.mn.y;inst.lo[2]=obj.mn.z;
            inst.hi[0]=obj.mx.x;inst.hi[1]=obj.mx.y;inst.hi[2]=obj.mx.z;
            inst.dimensions[0]=obj.mx.x-obj.mn.x;
            inst.dimensions[1]=obj.mx.y-obj.mn.y;
            inst.dimensions[2]=obj.mx.z-obj.mn.z;
            inst.material=obj.mat;
            inst.uvScale=vkmesh::uvScaleForMaterial(scene,obj.mat);
            inst.uvMode=0;
            if(std::memcmp(&inst,&boxCpuCache_[i],sizeof(inst))==0)continue;
            std::memcpy(static_cast<char*>(boxInstances_.mapped)+i*sizeof(inst),
                        &inst,sizeof(inst));
            boxCpuCache_[i]=inst;
            dirty=true;
        }
        if(dirty){
            flush(boxInstances_); // host-coherent memory is already visible
            // Refit the existing coarse bounds for correct moving-object culling.
            for(Chunk& chunk:boxChunks_){
                const size_t begin=chunk.first;
                const size_t end=begin+chunk.count;
                const auto& a=boxCpuCache_[begin];
                chunk.lo={a.lo[0],a.lo[1],a.lo[2]};
                chunk.hi={a.hi[0],a.hi[1],a.hi[2]};
                for(size_t i=begin+1;i<end;++i){
                    const auto& b=boxCpuCache_[i];
                    chunk.lo.x=std::min(chunk.lo.x,b.lo[0]);
                    chunk.lo.y=std::min(chunk.lo.y,b.lo[1]);
                    chunk.lo.z=std::min(chunk.lo.z,b.lo[2]);
                    chunk.hi.x=std::max(chunk.hi.x,b.hi[0]);
                    chunk.hi.y=std::max(chunk.hi.y,b.hi[1]);
                    chunk.hi.z=std::max(chunk.hi.z,b.hi[2]);
                }
            }
        }
        return true;
    }
    void setupEscargotPipelines(bool needRasterAlpha,bool needResident,bool needResidentAlpha){
        if(!escargotPipelinesReady_){
        VkDescriptorSetLayoutBinding bindings[10]{};
        for(uint32_t i=0;i<10;i++){
            bindings[i].binding=i;bindings[i].descriptorCount=1;
            bindings[i].descriptorType=(i==0||i==1||i==7||i==8)?
                VK_DESCRIPTOR_TYPE_STORAGE_BUFFER:VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            bindings[i].stageFlags=(i<=2)?VK_SHADER_STAGE_VERTEX_BIT:VK_SHADER_STAGE_FRAGMENT_BIT;
        }
        VkDescriptorSetLayoutCreateInfo dl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        dl.bindingCount=10;dl.pBindings=bindings;
        vkcheck(vkCreateDescriptorSetLayout(device_,&dl,nullptr,&escargotDescriptorLayout_),
                "Z Escargot SPIR-V descriptor layout");
        VkDescriptorPoolSize pools[2]={{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,6},
                                        {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,4}};
        VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        dp.maxSets=1;dp.poolSizeCount=2;dp.pPoolSizes=pools;
        vkcheck(vkCreateDescriptorPool(device_,&dp,nullptr,&escargotDescriptorPool_),
                "Z Escargot SPIR-V descriptor pool");
        VkDescriptorSetAllocateInfo da{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        da.descriptorPool=escargotDescriptorPool_;da.descriptorSetCount=1;
        da.pSetLayouts=&escargotDescriptorLayout_;
        vkcheck(vkAllocateDescriptorSets(device_,&da,&escargotDescriptor_),
                "Z Escargot SPIR-V descriptor set");
        VkDescriptorSetLayout setLayouts[2]={descriptorLayout_,escargotDescriptorLayout_};
        VkPushConstantRange pushRange{VK_SHADER_STAGE_VERTEX_BIT,0,64};
        VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        pl.setLayoutCount=2;pl.pSetLayouts=setLayouts;
        pl.pushConstantRangeCount=1;pl.pPushConstantRanges=&pushRange;
        vkcheck(vkCreatePipelineLayout(device_,&pl,nullptr,&escargotPipelineLayout_),
                "Z Escargot SPIR-V pipeline layout");

        VkAttachmentDescription attachments[2]{};
        attachments[0].format=colorFormat_;attachments[0].samples=VK_SAMPLE_COUNT_1_BIT;
        attachments[0].loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;attachments[0].storeOp=VK_ATTACHMENT_STORE_OP_STORE;
        attachments[0].stencilLoadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE;attachments[0].stencilStoreOp=VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[0].initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;
        attachments[0].finalLayout=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        attachments[1].format=depthFormat_;attachments[1].samples=VK_SAMPLE_COUNT_1_BIT;
        attachments[1].loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;attachments[1].storeOp=VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[1].stencilLoadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE;attachments[1].stencilStoreOp=VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[1].initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;
        attachments[1].finalLayout=VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        VkAttachmentReference colorRef{0,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkAttachmentReference depthRef{1,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sub{};sub.pipelineBindPoint=VK_PIPELINE_BIND_POINT_GRAPHICS;
        sub.colorAttachmentCount=1;sub.pColorAttachments=&colorRef;sub.pDepthStencilAttachment=&depthRef;
        VkSubpassDependency deps[2]{};
        deps[0].srcSubpass=VK_SUBPASS_EXTERNAL;deps[0].dstSubpass=0;
        deps[0].srcStageMask=VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
        deps[0].dstStageMask=VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT|VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
        deps[0].dstAccessMask=VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT|VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        deps[1].srcSubpass=0;deps[1].dstSubpass=VK_SUBPASS_EXTERNAL;
        deps[1].srcStageMask=VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        deps[1].dstStageMask=VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        deps[1].srcAccessMask=VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        deps[1].dstAccessMask=VK_ACCESS_SHADER_READ_BIT;
        VkRenderPassCreateInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        rp.attachmentCount=2;rp.pAttachments=attachments;rp.subpassCount=1;rp.pSubpasses=&sub;
        rp.dependencyCount=2;rp.pDependencies=deps;
        vkcheck(vkCreateRenderPass(device_,&rp,nullptr,&escargotRenderPass_),
                "Z Escargot SPIR-V optical render pass");
        VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        si.magFilter=VK_FILTER_LINEAR;si.minFilter=VK_FILTER_LINEAR;
        si.mipmapMode=VK_SAMPLER_MIPMAP_MODE_NEAREST;
        si.addressModeU=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        si.addressModeV=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        si.addressModeW=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        si.maxLod=0.f;
        vkcheck(vkCreateSampler(device_,&si,nullptr,&escargotSampler_),
                "Z Escargot SPIR-V layer sampler");
        si.mipmapMode=VK_SAMPLER_MIPMAP_MODE_LINEAR;
        si.addressModeU=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        si.addressModeV=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        si.addressModeW=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        si.anisotropyEnable=anisotropyActual_>1.f?VK_TRUE:VK_FALSE;
        si.maxAnisotropy=anisotropyActual_;
        si.maxLod=32.f;
        vkcheck(vkCreateSampler(device_,&si,nullptr,&escargotTextureSampler_),
                "Z Escargot SPIR-V protected-texture sampler");
        escargotPipelinesReady_=true;
        }
        const bool makeRaster=!escargotRasterPipeline_;
        const bool makeRasterAlpha=needRasterAlpha&&!escargotRasterAlphaPipeline_;
        const bool makeResident=needResident&&!escargotResidentPipeline_;
        const bool makeResidentAlpha=needResidentAlpha&&!escargotResidentAlphaPipeline_;
        if(!makeRaster&&!makeRasterAlpha&&!makeResident&&!makeResidentAlpha)return;

        const auto makeModule=[&](const char* filename,const char* label){
            const auto code=spirv(shaderFile(filename));
            VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            ci.codeSize=code.size()*sizeof(uint32_t);ci.pCode=code.data();
            VkShaderModule module=VK_NULL_HANDLE;
            vkcheck(vkCreateShaderModule(device_,&ci,nullptr,&module),label);
            return module;
        };
        const char* profile=std::getenv("CSE_WARP_VK_FAST_FRAGMENT");
        const char* fragName=(!profile||std::strcmp(profile,"0")!=0)?
            "z_escargot_spirv.raster.fast.frag.spv":"z_escargot_spirv.raster.baseline.frag.spv";
        VkShaderModule rasterVs=VK_NULL_HANDLE,rasterFs=VK_NULL_HANDLE;
        VkShaderModule residentVs=VK_NULL_HANDLE,residentFs=VK_NULL_HANDLE;
        if(makeRaster||makeRasterAlpha){
            rasterVs=makeModule("z_escargot_spirv.raster.vert.spv","Escargot raster vertex SPIR-V");
            rasterFs=makeModule(fragName,"Escargot raster fragment SPIR-V");
        }
        if(makeResident||makeResidentAlpha){
            residentVs=makeModule("z_escargot_spirv.resident.vert.spv","Escargot resident vertex SPIR-V");
            residentFs=makeModule("z_escargot_spirv.resident.frag.spv","Escargot resident fragment SPIR-V");
        }

        VkPipelineShaderStageCreateInfo rasterStages[2]{};
        rasterStages[0]={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
        rasterStages[0].stage=VK_SHADER_STAGE_VERTEX_BIT;rasterStages[0].module=rasterVs;rasterStages[0].pName="main";
        rasterStages[1]={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
        rasterStages[1].stage=VK_SHADER_STAGE_FRAGMENT_BIT;rasterStages[1].module=rasterFs;rasterStages[1].pName="main";
        VkVertexInputBindingDescription rasterBindings[2]={{0,sizeof(Vertex),VK_VERTEX_INPUT_RATE_VERTEX},
                                                            {1,sizeof(uint32_t),VK_VERTEX_INPUT_RATE_VERTEX}};
        VkVertexInputAttributeDescription rasterAttrs[5]={
            {0,0,VK_FORMAT_R32G32B32_SFLOAT,offsetof(Vertex,p)},
            {1,0,VK_FORMAT_R32G32B32_SFLOAT,offsetof(Vertex,n)},
            {2,0,VK_FORMAT_R32G32_SFLOAT,offsetof(Vertex,uv)},
            {3,0,VK_FORMAT_R32_UINT,offsetof(Vertex,material)},
            {4,1,VK_FORMAT_R32_UINT,0}
        };
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        vi.vertexBindingDescriptionCount=2;vi.pVertexBindingDescriptions=rasterBindings;
        vi.vertexAttributeDescriptionCount=5;vi.pVertexAttributeDescriptions=rasterAttrs;
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount=1;vp.scissorCount=1;
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode=VK_POLYGON_MODE_FILL;rs.lineWidth=1.f;rs.cullMode=VK_CULL_MODE_NONE;
        rs.frontFace=VK_FRONT_FACE_COUNTER_CLOCKWISE;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples=msaaSamples_;
        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        ds.depthTestEnable=VK_TRUE;ds.depthWriteEnable=VK_TRUE;ds.depthCompareOp=VK_COMPARE_OP_LESS_OR_EQUAL;
        VkPipelineColorBlendAttachmentState blend{};
        blend.colorWriteMask=VK_COLOR_COMPONENT_R_BIT|VK_COLOR_COMPONENT_G_BIT|VK_COLOR_COMPONENT_B_BIT|VK_COLOR_COMPONENT_A_BIT;
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount=1;cb.pAttachments=&blend;
        VkDynamicState dynamics[2]={VK_DYNAMIC_STATE_VIEWPORT,VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dy.dynamicStateCount=2;dy.pDynamicStates=dynamics;
        VkGraphicsPipelineCreateInfo pi{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        pi.stageCount=2;pi.pStages=rasterStages;pi.pVertexInputState=&vi;pi.pInputAssemblyState=&ia;
        pi.pViewportState=&vp;pi.pRasterizationState=&rs;pi.pMultisampleState=&ms;
        pi.pDepthStencilState=&ds;pi.pColorBlendState=&cb;pi.pDynamicState=&dy;
        pi.layout=escargotPipelineLayout_;pi.renderPass=renderPass_;pi.subpass=0;
        if(makeRaster)vkcheck(vkCreateGraphicsPipelines(device_,pipelineCache_,1,&pi,nullptr,&escargotRasterPipeline_),
                "Z Escargot Vulkan raster pipeline");
        blend.blendEnable=VK_TRUE;blend.srcColorBlendFactor=VK_BLEND_FACTOR_SRC_ALPHA;
        blend.dstColorBlendFactor=VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;blend.colorBlendOp=VK_BLEND_OP_ADD;
        blend.srcAlphaBlendFactor=VK_BLEND_FACTOR_ONE;blend.dstAlphaBlendFactor=VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        blend.alphaBlendOp=VK_BLEND_OP_ADD;ds.depthWriteEnable=VK_FALSE;
        if(makeRasterAlpha)vkcheck(vkCreateGraphicsPipelines(device_,pipelineCache_,1,&pi,nullptr,&escargotRasterAlphaPipeline_),
                "Z Escargot Vulkan transparent raster pipeline");

        VkPipelineShaderStageCreateInfo residentStages[2]{};
        residentStages[0]={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
        residentStages[0].stage=VK_SHADER_STAGE_VERTEX_BIT;residentStages[0].module=residentVs;residentStages[0].pName="main";
        residentStages[1]={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
        residentStages[1].stage=VK_SHADER_STAGE_FRAGMENT_BIT;residentStages[1].module=residentFs;residentStages[1].pName="main";
        VkPipelineVertexInputStateCreateInfo noInputs{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        VkPipelineMultisampleStateCreateInfo singleSample=ms;singleSample.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
        VkPipelineColorBlendAttachmentState opticalBlend{};
        opticalBlend.colorWriteMask=VK_COLOR_COMPONENT_R_BIT|VK_COLOR_COMPONENT_G_BIT|VK_COLOR_COMPONENT_B_BIT|VK_COLOR_COMPONENT_A_BIT;
        VkPipelineColorBlendStateCreateInfo opticalCb=cb;opticalCb.pAttachments=&opticalBlend;
        VkPipelineDepthStencilStateCreateInfo opticalDepth=ds;
        opticalDepth.depthTestEnable=VK_TRUE;opticalDepth.depthWriteEnable=VK_TRUE;
        VkGraphicsPipelineCreateInfo opticalPi=pi;
        opticalPi.pStages=residentStages;opticalPi.pVertexInputState=&noInputs;
        opticalPi.pMultisampleState=&singleSample;opticalPi.pColorBlendState=&opticalCb;
        opticalPi.pDepthStencilState=&opticalDepth;opticalPi.layout=escargotPipelineLayout_;
        opticalPi.renderPass=escargotRenderPass_;opticalPi.subpass=0;
        if(makeResident)vkcheck(vkCreateGraphicsPipelines(device_,pipelineCache_,1,&opticalPi,nullptr,&escargotResidentPipeline_),
                "Z Escargot Vulkan resident pipeline");
        opticalBlend.blendEnable=VK_TRUE;opticalBlend.srcColorBlendFactor=VK_BLEND_FACTOR_SRC_ALPHA;
        opticalBlend.dstColorBlendFactor=VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;opticalBlend.colorBlendOp=VK_BLEND_OP_ADD;
        opticalBlend.srcAlphaBlendFactor=VK_BLEND_FACTOR_ONE;
        opticalBlend.dstAlphaBlendFactor=VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        opticalBlend.alphaBlendOp=VK_BLEND_OP_ADD;opticalDepth.depthWriteEnable=VK_FALSE;
        if(makeResidentAlpha)vkcheck(vkCreateGraphicsPipelines(device_,pipelineCache_,1,&opticalPi,nullptr,&escargotResidentAlphaPipeline_),
                "Z Escargot Vulkan resident alpha pipeline");
        if(rasterVs)vkDestroyShaderModule(device_,rasterVs,nullptr);
        if(rasterFs)vkDestroyShaderModule(device_,rasterFs,nullptr);
        if(residentVs)vkDestroyShaderModule(device_,residentVs,nullptr);
        if(residentFs)vkDestroyShaderModule(device_,residentFs,nullptr);
        // Persist the newly created variants for subsequent runs.
        writePipelineCache();
    }
    void ensureEscargotTargets(uint32_t w,uint32_t h){
        const uint32_t maxW=std::max(1u,uint32_t((uint64_t(w)*75u+99u)/100u));
        const uint32_t maxH=std::max(1u,uint32_t((uint64_t(h)*75u+99u)/100u));
        if(maxW==escargotTargetWidth_&&maxH==escargotTargetHeight_)return;
        for(size_t i=0;i<4;i++){
            if(escargotFramebuffer_[i])vkDestroyFramebuffer(device_,escargotFramebuffer_[i],nullptr);
            escargotFramebuffer_[i]=VK_NULL_HANDLE;
            free(escargotColor_[i]);free(escargotDepth_[i]);
            escargotColor_[i]=image(maxW,maxH,1,colorFormat_,
                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT,VK_IMAGE_ASPECT_COLOR_BIT);
            escargotDepth_[i]=image(maxW,maxH,1,depthFormat_,
                VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,VK_IMAGE_ASPECT_DEPTH_BIT);
            VkImageView views[2]={escargotColor_[i].view,escargotDepth_[i].view};
            VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
            fb.renderPass=escargotRenderPass_;fb.attachmentCount=2;fb.pAttachments=views;
            fb.width=maxW;fb.height=maxH;fb.layers=1;
            vkcheck(vkCreateFramebuffer(device_,&fb,nullptr,&escargotFramebuffer_[i]),
                    "Z Escargot Vulkan optical framebuffer");
        }
        escargotTargetWidth_=maxW;escargotTargetHeight_=maxH;
        escargotPlanUploaded_=false; // optical image views and viewport metadata changed
    }
    void writeEscargotBuffer(Buffer& target,const void* data,size_t bytes,VkDeviceSize& descriptorRange){
        const size_t allocation=std::max<size_t>(bytes,4u);
        if(!target.mapped||target.size<allocation){
            free(target);
            target=buffer(allocation,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
        }
        if(bytes)std::memcpy(target.mapped,data,bytes);
        else std::memset(target.mapped,0,allocation);
        if(target.size>bytes&&bytes)std::memset(static_cast<uint8_t*>(target.mapped)+bytes,0,size_t(target.size)-bytes);
        flush(target);
        descriptorRange=VkDeviceSize(allocation);
        if(descriptorRange>props_.limits.maxStorageBufferRange)
            throw std::runtime_error("Z Escargot SPIR-V storage buffer exceeds Vulkan maxStorageBufferRange");
    }
    void updateEscargotPlan(const Scene& scene,const EscargotPacketBuild& packet,int w,int h){
        static_assert(std::tuple_size<decltype(escargotColor_)>::value ==
            vulkan::escargotSpirv::receiverCapacity, "Vulkan optical layer capacity mismatch");
        if(packet.projectedRanges.size()>escargotColor_.size())
            throw std::runtime_error("Z Escargot SPIR-V optical layers exceed Vulkan capacity");
        // The planner keeps projectedKey stable while camera, scene and viewport are unchanged.
        // Repacking and flushing up to 120k triangles every frame was wasting CPU and bus bandwidth.
        static const bool residentReuse=[](){
            const char* v=std::getenv("CSE_WARP_VK_OPT_ESCARGOT_RESIDENT");
            return !v||std::strcmp(v,"0")!=0;
        }();
        const bool sameScene=escargotPlanUploaded_&&escargotUploadedScene_==&scene&&
           escargotUploadedSceneIdentity_==scene.gpuCacheIdentity&&
           escargotUploadedSceneRevision_==scene.gpuCacheRevision&&
           escargotUploadedGeometryRevision_==scene.gpuGeometryRevision&&
           escargotUploadedMaterialRevision_==scene.gpuMaterialRevision;
        if(packet.projectedKey!=0&&sameScene&&escargotUploadedPlanKey_==packet.projectedKey)return;
        // A camera move may change receiver metadata but not the source blocks.
        // Match every ordered block, never trust a hash alone. Untracked
        // scenes use the original full pack path.
        const auto& original=packet.resident.blocks;
        const bool geometryReused=residentReuse&&sameScene&&scene.gpuCacheIdentity&&
           scene.gpuCacheRevision&&original.size()==escargotUploadedOriginalBlocks_.size()&&
           std::equal(original.begin(),original.end(),escargotUploadedOriginalBlocks_.begin(),
               [](const EscargotResidentBlock& a,const EscargotResidentBlock& b){return a.first==b.first&&a.count==b.count;});
        escargotPlanUploaded_=false; // errors must never publish a partially updated packet
        if(!geometryReused){
            std::vector<vulkan::escargotSpirv::SourceVertex> source;
            std::vector<EscargotResidentBlock> compactBlocks;
            std::string planError;
            if(!vulkan::escargotSpirv::buildResidentGeometry(scene,packet,source,compactBlocks,planError,residentReuse))
                throw std::runtime_error(planError);
            writeEscargotBuffer(escargotSource_,source.data(),source.size()*sizeof(vulkan::escargotSpirv::SourceVertex),escargotSourceRange_);
            writeEscargotBuffer(escargotBlocks_,compactBlocks.data(),compactBlocks.size()*sizeof(EscargotResidentBlock),escargotBlocksRange_);
            residentBlocks_=std::move(compactBlocks);
            if(residentReuse)escargotUploadedOriginalBlocks_=original;
        }

        uint32_t maxReceiver=0;
        for(uint32_t id:scene.escargotReceiverIds)maxReceiver=std::max(maxReceiver,id);
        for(const auto& range:packet.projectedRanges)maxReceiver=std::max(maxReceiver,range.receiver);
        if(size_t(maxReceiver)>std::numeric_limits<size_t>::max()/sizeof(uint32_t)-1)
            throw std::runtime_error("Z Escargot SPIR-V receiver map size overflow");
        if(uint64_t(maxReceiver)+1u>props_.limits.maxStorageBufferRange/sizeof(uint32_t))
            throw std::runtime_error("Z Escargot SPIR-V receiver map exceeds Vulkan storage-buffer limit");
        std::vector<uint32_t> receiverMap(size_t(maxReceiver)+1u,0u);
        std::array<std::array<float,4>,12> receiverData{};
        if(packet.data.size()<4||!std::isfinite(packet.data[0])||packet.data[0]<0.f)
            throw std::runtime_error("Z Escargot SPIR-V packet metadata is missing");
        const size_t objectCount=size_t(packet.data[0]);
        for(size_t i=0;i<packet.projectedRanges.size();i++){
            const auto& range=packet.projectedRanges[i];
            const size_t planeAt=4u*(size_t(range.receiver)+1u);
            const size_t distanceAt=4u*(objectCount+1u+size_t(range.receiver));
            if(planeAt+3u>=packet.data.size()||distanceAt>=packet.data.size()||
               range.receiver>=receiverMap.size())
                throw std::runtime_error("Z Escargot SPIR-V plane metadata is outside the packet");
            receiverMap[range.receiver]=uint32_t(i+1u);
            receiverData[3u*i]={packet.data[planeAt+1],packet.data[planeAt+2],
                                packet.data[planeAt+3],packet.data[distanceAt]};
            receiverData[3u*i+1u]={float(w),float(h),0.f,0.f};
            const uint32_t targetW=std::clamp(uint32_t((uint64_t(w)*range.resolutionPercent)/100u),1u,escargotTargetWidth_);
            const uint32_t targetH=std::clamp(uint32_t((uint64_t(h)*range.resolutionPercent)/100u),1u,escargotTargetHeight_);
            receiverData[3u*i+2u]={float(targetW)/float(escargotTargetWidth_),
                                   float(targetH)/float(escargotTargetHeight_),0.f,0.f};
        }
        writeEscargotBuffer(escargotReceiverMap_,receiverMap.data(),
            receiverMap.size()*sizeof(uint32_t),escargotReceiverMapRange_);
        VkDeviceSize receiverDataRange=0;
        writeEscargotBuffer(escargotReceiverData_,receiverData.data(),sizeof(receiverData),receiverDataRange);
        updateEscargotDescriptors();
        escargotUploadedPlanKey_=packet.projectedKey;
        escargotUploadedSceneIdentity_=scene.gpuCacheIdentity;
        escargotUploadedSceneRevision_=scene.gpuCacheRevision;
        escargotUploadedGeometryRevision_=scene.gpuGeometryRevision;
        escargotUploadedMaterialRevision_=scene.gpuMaterialRevision;
        escargotUploadedScene_=&scene;
        escargotPlanUploaded_=packet.projectedKey!=0;
    }
    void updateEscargotDescriptors(){
        if(!escargotDescriptor_||!escargotSource_.handle||!escargotBlocks_.handle||
           !escargotReceiverMap_.handle||!escargotReceiverData_.handle||!shadow_.view||
           !escargotColor_[0].view)return;
        VkDescriptorBufferInfo source{escargotSource_.handle,0,escargotSourceRange_};
        VkDescriptorBufferInfo blocks{escargotBlocks_.handle,0,escargotBlocksRange_};
        VkDescriptorBufferInfo receiverMap{escargotReceiverMap_.handle,0,escargotReceiverMapRange_};
        VkDescriptorBufferInfo receiverData{escargotReceiverData_.handle,0,sizeof(std::array<std::array<float,4>,12>)};
        VkDescriptorImageInfo shadow{shadowSampler_,shadow_.view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo layer[4]{};
        for(uint32_t i=0;i<4;i++)layer[i]={escargotSampler_,escargotColor_[i].view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo opticalProtected{
            escargotTextureSampler_,detailAlbedo_.view?detailAlbedo_.view:albedo_.view,
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet writes[10]{};
        for(uint32_t i=0;i<10;i++){
            writes[i].sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[i].dstSet=escargotDescriptor_;writes[i].dstBinding=i;writes[i].descriptorCount=1;
            writes[i].descriptorType=(i==0||i==1||i==7||i==8)?
                VK_DESCRIPTOR_TYPE_STORAGE_BUFFER:VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        }
        writes[0].pBufferInfo=&source;writes[1].pBufferInfo=&blocks;
        writes[2].pImageInfo=&shadow;
        for(uint32_t i=0;i<4;i++)writes[3+i].pImageInfo=&layer[i];
        writes[7].pBufferInfo=&receiverMap;writes[8].pBufferInfo=&receiverData;
        writes[9].pImageInfo=&opticalProtected;
        vkUpdateDescriptorSets(device_,10,writes,0,nullptr);
    }
    void recordEscargotOptics(const Camera& cam,int w,int h,
                              const EscargotPacketBuild& packet,const V& clearColor,
                              uint64_t& drawCalls){
        struct alignas(16) Push {
            float plane[4];float planeSign;uint32_t blockBase;uint32_t padding[2];
            float screenRect[4];float viewport[4];
        };
        static_assert(sizeof(Push)==64,"Escargot optical push constants must match GLSL");
        const VkDescriptorSet sets[2]={descriptor_,escargotDescriptor_};
        for(size_t r=0;r<packet.projectedRanges.size();r++){
            const auto& range=packet.projectedRanges[r];
            const size_t planeAt=4u*(size_t(range.receiver)+1u);
            const size_t objectCount=size_t(packet.data[0]);
            const size_t distanceAt=4u*(objectCount+1u+size_t(range.receiver));
            Push pc{};
            pc.plane[0]=packet.data[planeAt+1];pc.plane[1]=packet.data[planeAt+2];
            pc.plane[2]=packet.data[planeAt+3];pc.plane[3]=packet.data[distanceAt];
            pc.planeSign=dot(cam.eye,V{pc.plane[0],pc.plane[1],pc.plane[2]})>=pc.plane[3]?1.f:-1.f;
            pc.blockBase=0;
            pc.screenRect[0]=float(range.x);pc.screenRect[1]=float(range.y);
            pc.screenRect[2]=float(range.w);pc.screenRect[3]=float(range.h);
            // DX11 renders each receiver into a full-frame, resolution-scaled
            // optical layer and clips it to that receiver's projected screen rect.
            const uint32_t targetW=std::clamp(uint32_t((uint64_t(w)*range.resolutionPercent)/100u),1u,escargotTargetWidth_);
            const uint32_t targetH=std::clamp(uint32_t((uint64_t(h)*range.resolutionPercent)/100u),1u,escargotTargetHeight_);
            pc.viewport[0]=float(w);pc.viewport[1]=float(h);
            pc.viewport[2]=float(targetW);pc.viewport[3]=float(targetH);
            VkClearValue clears[2]{};
            clears[0].color={{clearColor.x/255.f,clearColor.y/255.f,clearColor.z/255.f,1.f}};
            clears[1].depthStencil={1.f,0};
            VkRect2D area{{0,0},{targetW,targetH}};
            const int64_t x0=std::max<int64_t>(0,int64_t(range.x)*targetW/w-1);
            const int64_t y0=std::max<int64_t>(0,int64_t(range.y)*targetH/h-1);
            const int64_t x1=std::min<int64_t>(targetW,
                ((int64_t(range.x)+range.w)*targetW+w-1)/w+1);
            const int64_t y1=std::min<int64_t>(targetH,
                ((int64_t(range.y)+range.h)*targetH+h-1)/h+1);
            VkRect2D scissor{{int32_t(x0),int32_t(y0)},
                {uint32_t(std::max<int64_t>(0,x1-x0)),
                 uint32_t(std::max<int64_t>(0,y1-y0))}};
            VkRenderPassBeginInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
            pass.renderPass=escargotRenderPass_;pass.framebuffer=escargotFramebuffer_[r];
            pass.renderArea=area;pass.clearValueCount=2;pass.pClearValues=clears;
            vkCmdBeginRenderPass(cmd_,&pass,VK_SUBPASS_CONTENTS_INLINE);
            VkViewport viewport{0.f,0.f,float(targetW),float(targetH),0.f,1.f};
            vkCmdSetViewport(cmd_,0,1,&viewport);vkCmdSetScissor(cmd_,0,1,&scissor);
            vkCmdBindDescriptorSets(cmd_,VK_PIPELINE_BIND_POINT_GRAPHICS,escargotPipelineLayout_,
                                    0,2,sets,0,nullptr);
            vkCmdPushConstants(cmd_,escargotPipelineLayout_,VK_SHADER_STAGE_VERTEX_BIT,0,sizeof(Push),&pc);
            auto drawBlocks=[&](uint32_t first,uint32_t count,VkPipeline pipeline){
                if(!count)return;
                vkCmdBindPipeline(cmd_,VK_PIPELINE_BIND_POINT_GRAPHICS,pipeline);
                const uint32_t end=first+count;
                while(first<end){
                    const uint32_t triangles=residentBlocks_[first].count;
                    uint32_t next=first+1;
                    while(next<end&&residentBlocks_[next].count==triangles)++next;
                    vkCmdDraw(cmd_,triangles*3u,next-first,0,first);
                    ++drawCalls;first=next;
                }
            };
            drawBlocks(range.blockFirst,range.blockOpaque,escargotResidentPipeline_);
            drawBlocks(range.blockFirst+range.blockOpaque,range.blockTransparent,escargotResidentAlphaPipeline_);
            vkCmdEndRenderPass(cmd_);
        }
    }
    struct alignas(16) IndirectBound {
        float lo[4],hi[4];
        uint32_t draw[4];
    };
    struct alignas(16) IndirectCamera {
        float eye[4],forward[4],right[4],up[4];
        uint32_t settings[4];
    };
    static_assert(sizeof(IndirectBound)==48 && sizeof(IndirectCamera)==80,"Indirect shader ABI");

    void releaseIndirectPipeline(){
        if(indirectPipeline_)vkDestroyPipeline(device_,indirectPipeline_,nullptr);
        if(indirectPipelineLayout_)vkDestroyPipelineLayout(device_,indirectPipelineLayout_,nullptr);
        if(indirectPool_)vkDestroyDescriptorPool(device_,indirectPool_,nullptr);
        if(indirectLayout_)vkDestroyDescriptorSetLayout(device_,indirectLayout_,nullptr);
        indirectPipeline_=VK_NULL_HANDLE;indirectPipelineLayout_=VK_NULL_HANDLE;
        indirectPool_=VK_NULL_HANDLE;indirectLayout_=VK_NULL_HANDLE;
        indirectSet_=VK_NULL_HANDLE;
        for(auto& slot:frameSlots_)slot.indirectSet=VK_NULL_HANDLE;
    }
    bool setupIndirectPipeline(){
        if(indirectPipeline_)return true;
        const char* mode=std::getenv("CSE_WARP_VK_OBJECT_INDIRECT");
        if(!indirectSupported_ || (mode&&std::strcmp(mode,"0")==0))return false;
        VkShaderModule module=VK_NULL_HANDLE;
        try {
            const auto code=spirv(shaderFile("object_cull.comp.spv"));
            VkDescriptorSetLayoutBinding bindings[2]{};
            for(uint32_t i=0;i<2;++i){
                bindings[i].binding=i;bindings[i].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
                bindings[i].descriptorCount=1;bindings[i].stageFlags=VK_SHADER_STAGE_COMPUTE_BIT;
            }
            VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
            li.bindingCount=2;li.pBindings=bindings;
            vkcheck(vkCreateDescriptorSetLayout(device_,&li,nullptr,&indirectLayout_),"indirect layout");
            VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(IndirectCamera)};
            VkPipelineLayoutCreateInfo pi{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
            pi.setLayoutCount=1;pi.pSetLayouts=&indirectLayout_;pi.pushConstantRangeCount=1;pi.pPushConstantRanges=&range;
            vkcheck(vkCreatePipelineLayout(device_,&pi,nullptr,&indirectPipelineLayout_),"indirect pipeline layout");
            VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,4};
            VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
            pool.maxSets=2;pool.poolSizeCount=1;pool.pPoolSizes=&ps;
            vkcheck(vkCreateDescriptorPool(device_,&pool,nullptr,&indirectPool_),"indirect descriptor pool");
            VkDescriptorSetLayout layouts[]={indirectLayout_,indirectLayout_};
            VkDescriptorSet sets[2]{};
            VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            alloc.descriptorPool=indirectPool_;alloc.descriptorSetCount=2;alloc.pSetLayouts=layouts;
            vkcheck(vkAllocateDescriptorSets(device_,&alloc,sets),"indirect descriptor sets");
            indirectSet_=sets[0];frameSlots_[1-activeSlot_].indirectSet=sets[1];
            VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            mi.codeSize=code.size()*sizeof(uint32_t);mi.pCode=code.data();
            vkcheck(vkCreateShaderModule(device_,&mi,nullptr,&module),"indirect shader");
            VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
            ci.stage.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            ci.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;ci.stage.module=module;ci.stage.pName="main";
            ci.layout=indirectPipelineLayout_;
            vkcheck(vkCreateComputePipelines(device_,pipelineCache_,1,&ci,nullptr,&indirectPipeline_),"indirect compute");
            vkDestroyShaderModule(device_,module,nullptr);
            return true;
        }catch(const std::exception& e){
            if(module)vkDestroyShaderModule(device_,module,nullptr);
            releaseIndirectPipeline();
            indirectSupported_=false;
            std::clog<<"[CSE WARP Vulkan] object indirect unavailable: "<<e.what()<<"\n";
            return false;
        }
    }
    bool prepareIndirect(const Scene& scene,bool optical){
        if(scene.sourceObjects.empty() || optical || staticGeometryPrepared_ ||
           ObjectOcclusion::requested() || !setupIndirectPipeline())return false;
        if(indirectBoundsDirty_){
            const size_t total=chunks_.size()+boxChunks_.size()+foliageChunks_.size();
            const uint64_t maxGroups=props_.limits.maxComputeWorkGroupCount[0];
            if(!total || total>UINT32_MAX || (total+63)/64>maxGroups ||
               total>props_.limits.maxStorageBufferRange/sizeof(IndirectBound) ||
               total>props_.limits.maxStorageBufferRange/sizeof(VkDrawIndirectCommand))return false;
            std::vector<IndirectBound> bounds;bounds.reserve(total);
            const auto append=[&](const std::vector<Chunk>& source,uint32_t kind){
                for(const auto& c:source){
                    IndirectBound b{};
                    b.lo[0]=c.lo.x;b.lo[1]=c.lo.y;b.lo[2]=c.lo.z;
                    b.hi[0]=c.hi.x;b.hi[1]=c.hi.y;b.hi[2]=c.hi.z;
                    if(kind==0){b.draw[0]=c.count;b.draw[1]=1;b.draw[2]=c.first;}
                    else {b.draw[0]=kind==1?36u:foliageTemplateCount_;
                          b.draw[1]=c.count;b.draw[2]=0;b.draw[3]=c.first;}
                    bounds.push_back(b);
                }
            };
            append(chunks_,0);append(boxChunks_,1);append(foliageChunks_,2);
            free(indirectBounds_);
            indirectBounds_=buffer(bounds.size()*sizeof(IndirectBound),VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                                   VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
            std::memcpy(indirectBounds_.mapped,bounds.data(),bounds.size()*sizeof(IndirectBound));
            flush(indirectBounds_);
            indirectMeshCount_=uint32_t(chunks_.size());indirectBoxCount_=uint32_t(boxChunks_.size());
            indirectFoliageCount_=uint32_t(foliageChunks_.size());
            indirectBoundsDirty_=false;
        }
        const uint64_t count=uint64_t(indirectMeshCount_)+indirectBoxCount_+indirectFoliageCount_;
        if(!count || !indirectBounds_.handle)return false;
        const VkDeviceSize bytes=count*sizeof(VkDrawIndirectCommand);
        if(!indirectCommands_.handle || indirectCommands_.size<bytes){
            free(indirectCommands_);
            indirectCommands_=buffer(bytes,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT,
                                     VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        }
        VkDescriptorBufferInfo info[]={{indirectBounds_.handle,0,indirectBounds_.size},
                                       {indirectCommands_.handle,0,bytes}};
        VkWriteDescriptorSet writes[2]{};
        for(uint32_t i=0;i<2;++i){
            writes[i].sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;writes[i].dstSet=indirectSet_;
            writes[i].dstBinding=i;writes[i].descriptorCount=1;
            writes[i].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;writes[i].pBufferInfo=&info[i];
        }
        vkUpdateDescriptorSets(device_,2,writes,0,nullptr);
        return true;
    }
    void recordIndirect(const Camera& cam){
        IndirectCamera pc{};
        pc.eye[0]=cam.eye.x;pc.eye[1]=cam.eye.y;pc.eye[2]=cam.eye.z;
        pc.forward[0]=cam.f.x;pc.forward[1]=cam.f.y;pc.forward[2]=cam.f.z;pc.forward[3]=cam.aspect;
        pc.right[0]=cam.r.x;pc.right[1]=cam.r.y;pc.right[2]=cam.r.z;pc.right[3]=cam.tanHalf;
        pc.up[0]=cam.u.x;pc.up[1]=cam.u.y;pc.up[2]=cam.u.z;
        pc.settings[0]=indirectMeshCount_+indirectBoxCount_+indirectFoliageCount_;
        pc.settings[1]=cullingEnabled_?1u:0u;
        vkCmdBindPipeline(cmd_,VK_PIPELINE_BIND_POINT_COMPUTE,indirectPipeline_);
        vkCmdBindDescriptorSets(cmd_,VK_PIPELINE_BIND_POINT_COMPUTE,indirectPipelineLayout_,0,1,&indirectSet_,0,nullptr);
        vkCmdPushConstants(cmd_,indirectPipelineLayout_,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(pc),&pc);
        vkCmdDispatch(cmd_,(pc.settings[0]+63)/64,1,1);
        VkBufferMemoryBarrier barrier{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
        barrier.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;barrier.dstAccessMask=VK_ACCESS_INDIRECT_COMMAND_READ_BIT;
        barrier.srcQueueFamilyIndex=barrier.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
        barrier.buffer=indirectCommands_.handle;barrier.size=VK_WHOLE_SIZE;
        vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT,
                             0,0,nullptr,1,&barrier,0,nullptr);
    }
    void drawIndirect(uint32_t first,uint32_t count,uint64_t& draws){
        const uint32_t limit=std::max(1u,props_.limits.maxDrawIndirectCount);
        while(count){
            const uint32_t n=std::min(count,limit);
            vkCmdDrawIndirect(cmd_,indirectCommands_.handle,VkDeviceSize(first)*sizeof(VkDrawIndirectCommand),
                              n,sizeof(VkDrawIndirectCommand));
            first+=n;count-=n;++draws;
        }
    }
    void rebuild(const Scene& scene,bool uploadPbr,bool collectReceiverIds=false){
        if(scene.mat.size()>kMaxMaterials)throw std::runtime_error("Vulkan port: more than 256 materials");
        indirectBoundsDirty_=true;
        free(vertices_);free(indices_);free(transparent_);free(receiverIds_);free(boxTemplate_);free(boxInstances_);
        free(foliageTemplate_);free(foliageInstances_);
        fastBoxCache_=false;boxCpuCache_.clear();
        packedSource002_.clear();
        ++glassRevision006_;glassUploaded006_.clear();glass_.clear();glassReceiverIds_.clear();glassSort_={};chunks_.clear();boxChunks_.clear();foliageChunks_.clear();
        boxCount_=0;foliageCount_=0;foliageTemplateCount_=0;
        free(genericVertices_);free(genericTransforms_);generic_.clear();
        std::vector<uint8_t> genericSkip;
        const bool genericReady=genericPipeline_ && depthGeneric_ && !collectReceiverIds && generic_.prepare(scene,genericSkip);
        if(genericReady){
            vkmesh::MeshBuilder prototype;
            for(const auto& batch:scene.sourceMeshBatches)for(const auto& t:batch.prototype)
                prototype.tri(t.a,t.b,t.c,t.n0,t.n1,t.n2,t.uv0.x,t.uv0.y,t.uv1.x,t.uv1.y,t.uv2.x,t.uv2.y,t.mat);
            if(prototype.limitExceeded||prototype.vertices.empty())throw std::runtime_error("Invalid generic instance geometry");
            genericVertices_=uploadVertices(prototype.vertices.data(),prototype.vertices.size()*sizeof(Vertex));
            genericTransforms_=buffer(generic_.transforms.size()*sizeof(InstanceTransform),
                VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
            std::memcpy(genericTransforms_.mapped,generic_.transforms.data(),generic_.transforms.size()*sizeof(InstanceTransform));
            flush(genericTransforms_);
        }
        std::vector<vkmesh::BoxInstance> boxData;
        std::vector<vkmesh::FoliageInstance> foliageData;
        const char* prepEnv=std::getenv("M3D_V17_STATIC_GEOMETRY_PREP");
        const bool prepareEnabled=!collectReceiverIds&&prepEnv&&std::strcmp(prepEnv,"1")==0;
        rasterUpdates_.reset(scene,!prepareEnabled && scene.gpuCacheIdentity!=0);
        vkmesh::MeshBuilder mesh=vkmesh::build(scene,&boxData,&foliageData,collectReceiverIds,
                                              genericReady?&genericSkip:nullptr,&rasterUpdates_);
        if(mesh.limitExceeded)
            throw std::runtime_error(mesh.groundLimitExceeded
                ? "Vulkan legacy ground exceeds 12M vertex safety limit"
                : "Vulkan scene objects exceed 12M vertex safety limit");
        if(collectReceiverIds&&!mesh.receiverIdMapValid)
            throw std::runtime_error("Z Escargot SPIR-V: Vulkan receiver ownership map is stale");
        if(mesh.vertices.empty()&&mesh.transparent.empty()&&boxData.empty()&&foliageData.empty()&&!genericReady)
            throw std::runtime_error("Vulkan: scene contains no rasterizable geometry");
        if(mesh.vertices.size()+mesh.transparent.size()*3>12000000u)
            throw std::runtime_error("Vulkan scene exceeds 12M vertex safety limit");
        const auto prepareStarted=Clock::now();
        auto prepared=static_geometry::prepareStaticMesh(mesh.vertices,prepareEnabled);
        geometryPrepareMs_=ms(prepareStarted,Clock::now());
        if(!prepared.valid)throw std::runtime_error("Vulkan static geometry preparation rejected an invalid triangle stream");
        staticGeometryPrepared_=prepareEnabled;
        sourceVertexCount_=prepared.sourceVertexCount;uniqueVertexCount_=prepared.uniqueVertexCount;
        const auto& geometryVertices=prepareEnabled?prepared.vertices:mesh.vertices;
        vertexCount_=uint32_t(geometryVertices.size());indexCount_=prepareEnabled?uint32_t(prepared.indices.size()):0u;
        const auto uploadStarted=Clock::now();
        if(vertexCount_)vertices_=uploadVertices(geometryVertices.data(),size_t(vertexCount_)*sizeof(Vertex));
        if(collectReceiverIds&&!mesh.receiverIds.empty())
            receiverIds_=uploadVertices(mesh.receiverIds.data(),mesh.receiverIds.size()*sizeof(uint32_t));
        if(prepareEnabled&&indexCount_)indices_=uploadIndices(prepared.indices.data(),size_t(indexCount_)*sizeof(std::uint32_t));
        geometryUploadMs_=ms(uploadStarted,Clock::now());
        v18BoxCache_=!collectReceiverIds && !scene.sourceObjects.empty() &&
            !boxData.empty() && boxData.size()==scene.sourceBoxes.size() &&
            std::all_of(scene.obj.begin(),scene.obj.end(),[](const Obj& o){return o.kind==Kind::Triangle;});
        v18Boxes_.clear();v18BoxFirst_.clear();
        if(v18BoxCache_){
            v18Boxes_=boxData;
            for(const auto& box:scene.sourceBoxes)v18BoxFirst_.push_back(box.firstTriangle);
            v18GroundBounds_=groundBounds(scene);v18BoxRevision_=scene.gpuGeometryRevision;
        }
        if(!boxData.empty()){
            // Only pure instanced boxes use a host-visible persistent buffer.
            // Complex static scenes retain the faster GPU-local staging path.
            const bool candidate=incrementalEnabled() && !scene.finiteGround &&
                scene.sourceBoxes.empty() && scene.sourceFoliage.empty() &&
                boxData.size()==scene.obj.size() && scene.mat.size()==1 &&
                mesh.transparent.empty() && std::all_of(scene.obj.begin(),scene.obj.end(),
                [&](const Obj& o){return o.kind==Kind::Box &&
                    o.mat<scene.mat.size() && scene.mat[o.mat].transmissionPercent==0;});
            vkmesh::MeshBuilder cube;
            cube.box({0,0,0},{1,1,1},0,1.f);
            if(cube.vertices.size()!=36u)throw std::runtime_error("Invalid V17 box template");
            boxTemplate_=uploadVertices(cube.vertices.data(),cube.vertices.size()*sizeof(Vertex));
            if(v18BoxCache_){
                boxInstances_=buffer(VkDeviceSize(boxData.size()*sizeof(vkmesh::BoxInstance)),
                    VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
                std::memcpy(boxInstances_.mapped,boxData.data(),boxData.size()*sizeof(vkmesh::BoxInstance));
                flush(boxInstances_);
            }else if(candidate){
                boxInstances_=buffer(VkDeviceSize(boxData.size()*sizeof(vkmesh::BoxInstance)),
                    VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
                std::memcpy(boxInstances_.mapped,boxData.data(),
                    boxData.size()*sizeof(vkmesh::BoxInstance));
                flush(boxInstances_);
                boxCpuCache_=boxData;
                cachedGroundBounds_=groundBounds(scene);
                fastBoxCache_=true;
            }else{
                boxInstances_=uploadVertices(boxData.data(),boxData.size()*sizeof(vkmesh::BoxInstance));
            }
            boxCount_=uint32_t(boxData.size());
            // Do not retain duplicate geometry in the default path. The packing
            // option is selected when the scene is built; otherwise use original draws.
            const char* retain002=std::getenv("CSE_WARP_VLK_PACK_BOXES_002");
            if(!fastBoxCache_&&retain002&&std::strcmp(retain002,"1")==0)packedSource002_=boxData;
            const size_t boxBatch=scene.sourceObjects.empty()?128u:1u;
            for(size_t first=0;first<boxData.size();first+=boxBatch){
                const size_t end=std::min(first+boxBatch,boxData.size());
                Chunk chunk;chunk.first=uint32_t(first);chunk.count=uint32_t(end-first);
                chunk.lo={boxData[first].lo[0],boxData[first].lo[1],boxData[first].lo[2]};
                chunk.hi={boxData[first].hi[0],boxData[first].hi[1],boxData[first].hi[2]};
                for(size_t i=first+1;i<end;i++){
                    const auto& box=boxData[i];
                    for(int ax=0;ax<3;ax++){
                        float* lo=ax==0?&chunk.lo.x:ax==1?&chunk.lo.y:&chunk.lo.z;
                        float* hi=ax==0?&chunk.hi.x:ax==1?&chunk.hi.y:&chunk.hi.z;
                        *lo=std::min(*lo,box.lo[ax]);
                        *hi=std::max(*hi,box.hi[ax]);
                    }
                }
                boxChunks_.push_back(chunk);
            }
        }
        if(!foliageData.empty()){
            auto tpl=vkmesh::makeFoliageTemplate(12,6,12);
            if(tpl.empty()||tpl.size()%3)throw std::runtime_error("Foliage template invalid");
            foliageTemplate_=uploadVertices(tpl.data(),tpl.size()*sizeof(Vertex));
            foliageInstances_=uploadVertices(foliageData.data(),foliageData.size()*sizeof(vkmesh::FoliageInstance));
            foliageTemplateCount_=uint32_t(tpl.size());foliageCount_=uint32_t(foliageData.size());
            constexpr size_t foliageBatch=128;
            for(size_t first=0;first<foliageData.size();first+=foliageBatch){
                const size_t end=std::min(first+foliageBatch,foliageData.size());
                Chunk chunk;chunk.first=uint32_t(first);chunk.count=uint32_t(end-first);
                const auto& start=foliageData[first];
                chunk.lo={start.center[0]-start.radii[0],start.center[1]-start.radii[1],start.center[2]-start.radii[2]};
                chunk.hi={start.center[0]+start.radii[0],start.center[1]+start.radii[1],start.center[2]+start.radii[2]};
                for(size_t i=first+1;i<end;i++){
                    const auto& obj=foliageData[i];
                    for(int a=0;a<3;a++){
                        float* lo=a==0?&chunk.lo.x:a==1?&chunk.lo.y:&chunk.lo.z;
                        float* hi=a==0?&chunk.hi.x:a==1?&chunk.hi.y:&chunk.hi.z;
                        *lo=std::min(*lo,obj.center[a]-obj.radii[a]*1.25f);
                        *hi=std::max(*hi,obj.center[a]+obj.radii[a]*1.25f);
                    }
                }
                foliageChunks_.push_back(chunk);
            }
        }
        glassReceiverIds_=std::move(mesh.transparentReceiverIds);
        glass_=std::move(mesh.transparent);
        glassSort_.build(glass_);
        transparentCount_=uint32_t(glass_.size()*3);
        if(transparentCount_)transparent_=buffer(size_t(transparentCount_)*sizeof(Vertex),
                  VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
        constexpr size_t chunkSize=4096*3;
        const size_t drawIndexCount=prepareEnabled?prepared.indices.size():geometryVertices.size();
        size_t firstFallback=0;
        for(const auto& span:mesh.objectSpans){
            Chunk c{};c.first=span.first;c.count=span.count;
            c.lo=span.mn;c.hi=span.mx;chunks_.push_back(c);
            firstFallback=size_t(span.first)+span.count;
        }
        // Ground and non-V18 scenes retain their existing chunk bounds.
        for(size_t first=firstFallback;first<drawIndexCount;first+=chunkSize){
            const size_t end=std::min(first+chunkSize,drawIndexCount);
            Chunk c;c.first=uint32_t(first);c.count=uint32_t(end-first);
            const auto vertexAt=[&](size_t i)->const Vertex&{
                return prepareEnabled?prepared.vertices[prepared.indices[i]]:geometryVertices[i];
            };
            const Vertex& firstVertex=vertexAt(first);
            c.lo=c.hi={firstVertex.p[0],firstVertex.p[1],firstVertex.p[2]};
            for(size_t i=first;i<end;i++){
                const Vertex& indexed=vertexAt(i);
                for(int axis=0;axis<3;axis++){
                    float* lo=axis==0?&c.lo.x:axis==1?&c.lo.y:&c.lo.z;
                    float* hi=axis==0?&c.hi.x:axis==1?&c.hi.y:&c.hi.z;
                    *lo=std::min(*lo,indexed.p[axis]);*hi=std::max(*hi,indexed.p[axis]);
                }
            }
            chunks_.push_back(c);
        }
        // PBR arrays are immutable across geometry-only revisions. Avoid
        // reallocating/uploading tens or hundreds of MiB for moving geometry.
        if(uploadPbr || !albedo_.image){
            textures(scene);
            updateDescriptors();
        }
        receiverGeometryEnabled_=collectReceiverIds;
        sceneIdentity_=scene.gpuCacheIdentity;
        sceneRevision_=scene.gpuCacheRevision;
        sceneObjects_=scene.obj.size();sceneMaterials_=scene.mat.size();scenePointer_=&scene;
        if(rasterUpdates_.active()){
            rasterRevision_=scene.gpuGeometryRevision;rasterCacheRevision_=scene.gpuCacheRevision;
            rasterLayoutRevision_=scene.gpuGeometryLayoutRevision;rasterGroundBounds_=groundBounds(scene);
            rasterReceiverData_=scene.escargotReceiverIds.data();rasterReceiverCount_=scene.escargotReceiverIds.size();
        }
    }
    bool visible(const Chunk& c,const Camera& cam) const{
        if(!cullingEnabled_)return true;
        if(objectHiZ_.hidden(c.lo,c.hi))return false;
        const V center=(c.lo+c.hi)*.5f;
        const float radius=length(c.hi-c.lo)*.5f+.01f;
        const V q=center-cam.eye;
        const float z=dot(q,cam.f);
        if(z+radius<.08f||z-radius>10000.f)return false;
        const float x=dot(q,cam.r),y=dot(q,cam.u);
        const float h=std::max(.001f,cam.tanHalf),v=h/std::max(.001f,cam.aspect);
        if(std::abs(x)>z*h+radius*std::sqrt(1.f+h*h))return false;
        if(std::abs(y)>z*v+radius*std::sqrt(1.f+v*v))return false;
        return true;
    }
    void updateUniforms(const Scene& scene,const ShadowMap& shadows,const Camera& cam){
        Uniforms f{};
        f.eye[0]=cam.eye.x;f.eye[1]=cam.eye.y;f.eye[2]=cam.eye.z;f.eye[3]=10000.f;
        f.forward[0]=cam.f.x;f.forward[1]=cam.f.y;f.forward[2]=cam.f.z;f.forward[3]=cam.aspect;
        f.right[0]=cam.r.x;f.right[1]=cam.r.y;f.right[2]=cam.r.z;f.right[3]=cam.tanHalf;
        f.up[0]=cam.u.x;f.up[1]=cam.u.y;f.up[2]=cam.u.z;f.up[3]=.08f;
        f.sunDir[0]=sun.x;f.sunDir[1]=sun.y;f.sunDir[2]=sun.z;f.sunDir[3]=daylight;
        const V sk=scene.underwaterEnvironment?V{7,27,39}:skyHorizon*.65f+skyZenith*.35f;
        f.sky[0]=sk.x/255.f;f.sky[1]=sk.y/255.f;f.sky[2]=sk.z/255.f;
        // Reuse the V17 weather model and DX11 atmospheric constants.
        cse::weather::CloudState weather;
        weather.coverage=.28f;weather.opacity=.65f;
        weather.windEastMetersPerSecond=12.f;
        weather.windNorthMetersPerSecond=3.5f;
        static const auto cloudEpoch=Clock::now();
        const char* animate=std::getenv("M3D_V17_ANIMATE_CLOUDS");
        const double elapsed=(animate && std::strcmp(animate,"1")==0)?
            std::chrono::duration<double>(Clock::now()-cloudEpoch).count():0.0;
        const auto clouds=cse::weather::cirrusAt(
            weather,elapsed,std::asin(clampf(sun.y,-1.f,1.f))*180.0f/3.14159265f);
        f.skyZenith[0]=skyZenith.x/255.f;
        f.skyZenith[1]=skyZenith.y/255.f;
        f.skyZenith[2]=skyZenith.z/255.f;
        f.skyZenith[3]=clouds.opacity;
        f.skyHorizon[0]=skyHorizon.x/255.f;
        f.skyHorizon[1]=skyHorizon.y/255.f;
        f.skyHorizon[2]=skyHorizon.z/255.f;
        f.skyHorizon[3]=clouds.coverage;
        f.skyWind[0]=clouds.uOffset;
        f.skyWind[1]=clouds.vOffset;
        f.skyWind[2]=solarHour;
        f.skyViewport[0]=float(width_);
        f.skyViewport[1]=float(height_);
        f.skyViewport[2]=scene.underwaterEnvironment?1.f:0.f;
        f.shadowBase[0]=shadows.base.x;f.shadowBase[1]=shadows.base.y;f.shadowBase[2]=shadows.base.z;
        f.shadowBase[3]=shadows.span;
        f.shadowRight[0]=shadows.right.x;f.shadowRight[1]=shadows.right.y;f.shadowRight[2]=shadows.right.z;
        f.shadowRight[3]=shadows.dist;
        f.shadowUp[0]=shadows.up.x;f.shadowUp[1]=shadows.up.y;f.shadowUp[2]=shadows.up.z;
        f.shadowUp[3]=float(shadowSize_);
        const V projection=norm(cross(shadows.up,shadows.right));
        f.shadowDirection[0]=projection.x;f.shadowDirection[1]=projection.y;f.shadowDirection[2]=projection.z;f.shadowDirection[3]=float(shadowWidth_);
        const V dr=shadowDualRight(shadows),du=shadowDualUp(shadows);
        f.shadowDualRight[0]=dr.x;f.shadowDualRight[1]=dr.y;f.shadowDualRight[2]=dr.z;f.shadowDualRight[3]=shadowEdge_.width==shadowEdgeAtlasWidth?1.f:0.f;
        f.shadowDualUp[0]=du.x;f.shadowDualUp[1]=du.y;f.shadowDualUp[2]=du.z;f.shadowDualUp[3]=shadowDepthScale_;
        if(zshadow005::globalReady(shadows)){f.shadowGlobal[0]=shadows.globalCenterX;f.shadowGlobal[1]=shadows.globalCenterY;f.shadowGlobal[2]=shadows.globalPitch;f.shadowGlobal[3]=zshadow005::shaderGlobalSide();}
        // CPU packing is independent of each in-flight GPU buffer. Existing
        // per-slot upload, flush and synchronization paths remain unchanged.
        RasterParityData& parity=packedParity050_;
        const char* parityPackOpt=std::getenv("CSE_WARP_VK_PARITY_PACK_050");
        const bool packParity=!(parityPackOpt&&std::strcmp(parityPackOpt,"0")==0);
        const bool zMaterialOn=zmaterial::enabled();
        parity.controls[0]=rasterColorEnergyBalanceEnabled()?1.f:0.f;
        parity.controls[1]=rasterColorExposure();
        parity.controls[2]=rasterFilmicTonemapEnabled()?1.f:0.f;
        const char* cacheOpt=std::getenv("CSE_WARP_VK_MATERIAL_CACHE");
        const bool cacheHit=materialCache_.update(scene,lampFactor,zMaterialOn,
            !(cacheOpt&&std::strcmp(cacheOpt,"0")==0));
        if(cacheHit){
            const char* diagnostic=std::getenv("CSE_WARP_OPT_DIAGNOSTICS");
            static std::atomic<bool> reported{false};
            if(diagnostic&&std::strcmp(diagnostic,"1")==0&&!reported.exchange(true)){
                std::fprintf(stderr,"WARP_045_VK_MATERIAL_CACHE_HIT=1\n");std::fflush(stderr);
            }
        }
        const bool packMaterials=!packParity || !cacheHit || !parityMaterialsValid050_;
        if(packMaterials){
            parityMaterialsValid050_=false;
            std::memset(parity.diffuse,0,sizeof(parity.diffuse));
            std::memset(parity.specular,0,sizeof(parity.specular));
            std::memset(parity.glow,0,sizeof(parity.glow));
        }
        for(size_t i=0;i<scene.mat.size()&&i<kMaxMaterials;i++){
            const Material& m=scene.mat[i];
            const auto& p=materialCache_.material(i);
            f.textureDetail[i][0]=float(protectedLayer_[i]);
            f.textureDetail[i][1]=p.emissionStrength<0.f?1.f:0.f;
            f.textureDetail[i][2]=p.zm.metal;f.textureDetail[i][3]=p.zm.diffuse;
            f.material[i][0]=p.metal;
            f.material[i][1]=p.zm.roughScale;
            f.material[i][2]=1.f-float(m.transmissionPercent)/100.f;
            f.material[i][3]=m.normalMip.empty()?0.f:1.f;
            f.emission[i][0]=p.emissionR;f.emission[i][1]=p.emissionG;f.emission[i][2]=p.emissionB;f.emission[i][3]=p.emissionStrength;
            if(packMaterials){
                parity.diffuse[i][0]=p.diffuseBase;parity.diffuse[i][1]=p.diffuseDay;parity.diffuse[i][2]=p.diffuseDirect;parity.diffuse[i][3]=float(materialCache_.mask(i));
                parity.specular[i][0]=p.spec;parity.specular[i][1]=p.power;
                parity.specular[i][2]=(!m.roughnessMip.empty()&&m.rasterSpecularPower<0.f)?1.f:0.f;
                parity.glow[i][0]=p.glowR;parity.glow[i][1]=p.glowG;parity.glow[i][2]=p.glowB;parity.glow[i][3]=p.glowStrength;
            }
        }
        parityMaterialsValid050_=true;
        const bool lightHit=lightPack050_.update(scene,raster_lights::packingEnabled());
        raster_lights::reportHit(lightHit);
        const auto& packedLights=lightPack050_.data();
        const uint32_t lights=packedLights.count;
        if(!packParity || !lightHit || !parityLightsValid050_){
            std::memcpy(parity.lightPos,packedLights.position,sizeof(parity.lightPos));
            std::memcpy(parity.lightRgb,packedLights.color,sizeof(parity.lightRgb));
            std::memcpy(parity.lightCone,packedLights.cone,sizeof(parity.lightCone));
            parityLightsValid050_=true;
        }
        const size_t uniformLightBytes=size_t(std::min(lights,kLights))*sizeof(f.lightPos[0]);
        std::memcpy(f.lightPos,packedLights.position,uniformLightBytes);
        std::memcpy(f.lightRgb,packedLights.color,uniformLightBytes);
        std::memcpy(f.lightCone,packedLights.cone,uniformLightBytes);
        parity.controls[3]=float(lights);
        if(packParity && !packMaterials && lightHit){
            const char* diagnostic=std::getenv("CSE_WARP_OPT_DIAGNOSTICS");
            static std::atomic<bool> reported{false};
            if(diagnostic&&std::strcmp(diagnostic,"1")==0&&!reported.exchange(true)){
                std::fprintf(stderr,"WARP_050_VK_PARITY_PACK_HIT=1\n");std::fflush(stderr);
            }
        }
        auto uploadParity=[&](const RasterParityData& value){
            std::memcpy(parity_.mapped,&value,sizeof(value));flush(parity_);return true;
        };
        const char* parityOpt=std::getenv("CSE_WARP_VK_PARITY_MEMO");
        if(parityOpt&&std::strcmp(parityOpt,"1")==0){
            if(!parityMemo_)parityMemo_=std::make_unique<ParityMemo>();
            bool uploaded=false;
            parityMemo_->submit(parity,parity_.mapped,this,true,[&](const RasterParityData& value){
                uploaded=true;return uploadParity(value);
            });
            if(!uploaded){
                const char* diagnostic=std::getenv("CSE_WARP_OPT_DIAGNOSTICS");
                static std::atomic<bool> reported{false};
                if(diagnostic&&std::strcmp(diagnostic,"1")==0&&!reported.exchange(true)){
                    std::fprintf(stderr,"WARP_045_VK_PARITY_SKIP=1\n");std::fflush(stderr);
                }
            }
        }else{
            if(parityMemo_)parityMemo_->invalidate();
            uploadParity(parity);
        }
        if(giAvailable_){
            f.giOrigin[0]=giTable_.origin.x;f.giOrigin[1]=giTable_.origin.y;
            f.giOrigin[2]=giTable_.origin.z;
            f.giInvSpan[0]=1.f/std::max(.001f,giTable_.span.x);
            f.giInvSpan[1]=1.f/std::max(.001f,giTable_.span.y);
            f.giInvSpan[2]=1.f/std::max(.001f,giTable_.span.z);
            f.giInfo[0]=1.f;f.giInfo[1]=giMix_;
        }
        f.misc[0]=float(std::min(lights,kLights));
        f.misc[1]=srgbColorEnabled_?1.f:0.f; // linear shader -> sRGB framebuffer output
        f.atmosphereInfo[0]=scene.underwaterEnvironment?0.f:cse::warp::atmosphere::density();
        f.atmosphereInfo[1]=atmosphere::maxDistance;
        f.atmosphereInfo[2]=scene.underwaterEnvironment?0.f:cse::warp::atmosphere::rain();
        f.atmosphereInfo[3]=cse::warp::optical::currentOptions().weatherSeconds;
        const auto fog=scene.underwaterEnvironment?cse::warp::atmosphere::FogSettings{}:cse::warp::atmosphere::fog();
        f.fogSettings[0]=fog.density;f.fogSettings[1]=fog.baseHeight;
        f.fogSettings[2]=fog.heightFalloff;f.fogSettings[3]=daylight;
        if(f.atmosphereInfo[0]>0.f || fog.density>0.f)
            f.atmosphereLights=atmosphere::selectLights(scene,cam,daylight,lampFactor,
                fog.density>0.f?cse::warp::atmosphere::fogMaxDistance:0.f);
        memcpy(uniform_.mapped,&f,sizeof(f));flush(uniform_);
    }
public:
    bool matchesRequestedQuality() const {
        if(!started_)return true;
        const auto q=rasterQualitySettings();
        return q.msaaSamples==configuredQuality_.msaaSamples&&q.anisotropy==configuredQuality_.anisotropy;
    }
    explicit VulkanRaster(void* win32Window=nullptr,void* sharedInstance=nullptr,
                          uintptr_t sharedSurface=0):presentWindow_(win32Window){
        if(sharedInstance||sharedSurface){
            if(!sharedInstance||!sharedSurface)
                throw std::runtime_error("Qt Vulkan WSI requires both VkInstance and QWindow VkSurfaceKHR");
            instance_=reinterpret_cast<VkInstance>(sharedInstance);
            displaySurface_=vulkanHandleFromBits<VkSurfaceKHR>(sharedSurface);
            ownsInstance_=false;
            ownsSurface_=false;
        }
    }
    ~VulkanRaster(){
        // Opt-in teardown breadcrumbs to distinguish GPU shutdown from
        // Windows CRT/thread-local runtime termination (0xC0000409).
        const bool trace=std::getenv("CSE_WARP_VK_DIAG_TEARDOWN")!=nullptr;
        auto checkpoint=[&](const char* stage){
            if(trace)std::cerr<<"[WARP Vulkan] cleanup "<<stage<<std::endl;
        };
        checkpoint("BEGIN");
        if(!device_){
            if(ownsSurface_&&displaySurface_&&instance_)vkDestroySurfaceKHR(instance_,displaySurface_,nullptr);
            if(ownsInstance_&&instance_)vkDestroyInstance(instance_,nullptr);
            return;
        }
        checkpoint("DEVICE_IDLE_BEGIN");
        const VkResult idleResult=vkDeviceWaitIdle(device_);
        if(trace)std::cerr<<"[WARP Vulkan] cleanup DEVICE_IDLE_RESULT "<<int(idleResult)<<std::endl;
        // The active slot lives in the original members. The inactive slot
        // must be destroyed explicitly before the shared device/descriptors.
        for(FrameSlot& slot:frameSlots_){
            if(slot.framebuffer)vkDestroyFramebuffer(device_,slot.framebuffer,nullptr);
            if(slot.acquired)vkDestroySemaphore(device_,slot.acquired,nullptr);
            if(slot.acquiredFence)vkDestroyFence(device_,slot.acquiredFence,nullptr);
            free(slot.readback);free(slot.uniform);free(slot.parity);free(slot.transparent);free(slot.packedBoxes002);
            free(slot.indirectCommands);
            free(slot.color);free(slot.msColor);free(slot.depth);
            if(slot.queries)vkDestroyQueryPool(device_,slot.queries,nullptr);
            if(slot.fence)vkDestroyFence(device_,slot.fence,nullptr);
            if(slot.commands)vkDestroyCommandPool(device_,slot.commands,nullptr);
            slot=FrameSlot{};
        }
        checkpoint("FRAME_SLOTS_RELEASED");
        if(framebuffer_)vkDestroyFramebuffer(device_,framebuffer_,nullptr);
        for(VkSemaphore sem:imageReady_)if(sem)vkDestroySemaphore(device_,sem,nullptr);
        if(imageAcquired_)vkDestroySemaphore(device_,imageAcquired_,nullptr);
        if(imageAcquiredFence_)vkDestroyFence(device_,imageAcquiredFence_,nullptr);
        if(swapchain_)vkDestroySwapchainKHR(device_,swapchain_,nullptr);
        destroyRetiredSwapchains();
        for(size_t i=0;i<4;i++){if(escargotFramebuffer_[i])vkDestroyFramebuffer(device_,escargotFramebuffer_[i],nullptr);free(escargotColor_[i]);free(escargotDepth_[i]);}
        free(genericVertices_);free(genericTransforms_);
        free(indirectBounds_);free(indirectCommands_);releaseIndirectPipeline();
        free(packedBoxes002_);free(readback_);free(uniform_);free(parity_);free(vertices_);free(indices_);free(transparent_);free(receiverIds_);free(transparentReceiver_);free(escargotSource_);free(escargotBlocks_);free(escargotReceiverMap_);free(escargotReceiverData_);free(boxTemplate_);free(boxInstances_);free(foliageTemplate_);free(foliageInstances_);
        free(color_);free(msColor_);free(depth_);free(albedo_);free(surface_);free(shadow_);free(shadowEdge_);
        free(detailAlbedo_);free(detailSurface_);
        free(gi0_);free(gi1_);
        checkpoint("BUFFERS_TEXTURES_RELEASED");
        if(escargotRasterAlphaPipeline_)vkDestroyPipeline(device_,escargotRasterAlphaPipeline_,nullptr);
        if(escargotRasterPipeline_)vkDestroyPipeline(device_,escargotRasterPipeline_,nullptr);
        if(escargotResidentAlphaPipeline_)vkDestroyPipeline(device_,escargotResidentAlphaPipeline_,nullptr);
        if(escargotResidentPipeline_)vkDestroyPipeline(device_,escargotResidentPipeline_,nullptr);
        if(escargotRenderPass_)vkDestroyRenderPass(device_,escargotRenderPass_,nullptr);
        if(escargotPipelineLayout_)vkDestroyPipelineLayout(device_,escargotPipelineLayout_,nullptr);
        if(escargotSampler_)vkDestroySampler(device_,escargotSampler_,nullptr);
        if(escargotTextureSampler_)vkDestroySampler(device_,escargotTextureSampler_,nullptr);
        if(escargotDescriptorPool_)vkDestroyDescriptorPool(device_,escargotDescriptorPool_,nullptr);
        if(escargotDescriptorLayout_)vkDestroyDescriptorSetLayout(device_,escargotDescriptorLayout_,nullptr);
        if(atmospherePipeline_)vkDestroyPipeline(device_,atmospherePipeline_,nullptr);
        if(skyPipeline_)vkDestroyPipeline(device_,skyPipeline_,nullptr);
        if(depthFoliage_)vkDestroyPipeline(device_,depthFoliage_,nullptr);
        if(depthGeneric_)vkDestroyPipeline(device_,depthGeneric_,nullptr);
        if(genericPipeline_)vkDestroyPipeline(device_,genericPipeline_,nullptr);
        if(depthBox_)vkDestroyPipeline(device_,depthBox_,nullptr);
        if(depthOpaque_)vkDestroyPipeline(device_,depthOpaque_,nullptr);
        if(foliagePipeline_)vkDestroyPipeline(device_,foliagePipeline_,nullptr);
        if(boxPipeline_)vkDestroyPipeline(device_,boxPipeline_,nullptr);
        if(alphaPipeline_)vkDestroyPipeline(device_,alphaPipeline_,nullptr);
        if(opaquePipeline_)vkDestroyPipeline(device_,opaquePipeline_,nullptr);
        if(pipelineCache_)vkDestroyPipelineCache(device_,pipelineCache_,nullptr);
        if(layout_)vkDestroyPipelineLayout(device_,layout_,nullptr);
        if(renderPass_)vkDestroyRenderPass(device_,renderPass_,nullptr);
        if(albedoSampler_)vkDestroySampler(device_,albedoSampler_,nullptr);
        if(protectedSampler_)vkDestroySampler(device_,protectedSampler_,nullptr);
        if(shadowSampler_)vkDestroySampler(device_,shadowSampler_,nullptr);
        if(giSampler_)vkDestroySampler(device_,giSampler_,nullptr);
        if(descriptorPool_)vkDestroyDescriptorPool(device_,descriptorPool_,nullptr);
        if(descriptorLayout_)vkDestroyDescriptorSetLayout(device_,descriptorLayout_,nullptr);
        if(queries_)vkDestroyQueryPool(device_,queries_,nullptr);
        if(fence_)vkDestroyFence(device_,fence_,nullptr);
        if(commands_)vkDestroyCommandPool(device_,commands_,nullptr);
        checkpoint("DEVICE_OBJECTS_RELEASED");
        vkDestroyDevice(device_,nullptr);
        checkpoint("DEVICE_DESTROYED");
        if(ownsSurface_&&displaySurface_)vkDestroySurfaceKHR(instance_,displaySurface_,nullptr);
        if(ownsInstance_&&instance_)vkDestroyInstance(instance_,nullptr);
        checkpoint("INSTANCE_DESTROYED");
    }
    bool render(const Scene& scene,const ShadowMap& shadows,const Camera& cam,
                int w,int h,std::vector<uint32_t>& pixels,Stats& stats,std::wstring& error,
                const EscargotPacketBuild* escargotPacket=nullptr){
        const auto started=Clock::now();
        try {
#ifdef __ANDROID__
            const auto presentationEpoch=androidPresentationEpoch.snapshot();
            const auto checkPresentation=[&]{
                if(displaySurface_&&!androidPresentationEpoch.accepts(presentationEpoch))
                    throw std::runtime_error("Android presentation interrupted by lifecycle");
            };
            checkPresentation();
#endif
            if(w<1||h<1||w>4096||h>4096)throw std::runtime_error("Invalid render size");
            if(!started_)configure();
            const bool escargotActive=escargotPacket&&!escargotPacket->projectedRanges.empty();
            cullingEnabled_=rasterQualitySettings().frustumCulling;
            frameRetireWaitMs_=frameDrainWaitMs_=0.0;
            if(asyncFrames_){
                allocateSecondFrame();
                const auto incoming=sceneKey(scene);
                const bool sceneModified=vkdirty::classify(sceneKey_,incoming)!=vkdirty::Update::None;
                const bool shadowModified=shadowSize_!=uint32_t(shadows.size)||shadowWidth_!=uint32_t(shadowWidth(shadows)) ||
                    shadows.immutableSerial==0||shadowImmutableSerial_!=shadows.immutableSerial;
                const bool shadowFormatModified=shadowCompactFor(shadows)!=shadowCompact_;
                const bool resourceMutation=sceneModified||shadowModified||shadowFormatModified||
                    (receiverGeometryEnabled_!=escargotActive)||
                    (swapExtent_.width && (swapExtent_.width!=uint32_t(w)||
                                            swapExtent_.height!=uint32_t(h)));
                if(resourceMutation){
                    drainPendingFrames();
                    // Descriptor resources may have been reallocated after
                    // the drain; refresh each frame's descriptor on next use.
                    activeDescriptorReady_=false;
                    for(auto& slot:frameSlots_)slot.descriptorReady=false;
                }
                useFrameSlot(int(submittedFrames_%2));
                // Module buffers and target descriptors are shared across this renderer;
                // serialize only the opt-in path while its optical packet is refreshed.
                if(escargotActive)drainPendingFrames();
            }
            const auto setupEnd=Clock::now();
            if(displaySurface_){
                createSwapchain(uint32_t(w),uint32_t(h));
                w=int(swapExtent_.width);h=int(swapExtent_.height);
#ifdef __ANDROID__
                const char* scale=std::getenv("CSE_WARP_ANDROID_RENDER_SCALE");
                int percent=100;
                if(scale&&std::strcmp(scale,"75")==0)percent=75;
                else if(scale&&std::strcmp(scale,"50")==0)percent=50;
                w=std::max(1,w*percent/100);h=std::max(1,h*percent/100);
#endif
            }
            const auto swapchainEnd=Clock::now();
            if(width_!=uint32_t(w)||height_!=uint32_t(h))targets(uint32_t(w),uint32_t(h));
            const auto targetsEnd=Clock::now();
            const auto nextKey=sceneKey(scene);
            auto invalidation=vkdirty::classify(sceneKey_,nextKey);
            // A/B opt-out retains the original all-or-nothing behavior.
            if(!incrementalEnabled() && invalidation!=vkdirty::Update::None)
                invalidation=vkdirty::Update::Full;
            const bool changed=invalidation!=vkdirty::Update::None||receiverGeometryEnabled_!=escargotActive;
            if(changed){
                bool updated=false;
                if(invalidation!=vkdirty::Update::Full && receiverGeometryEnabled_==escargotActive) {
                    cse::warp::profile::Scope timing(cse::warp::profile::Stage::VkSceneMotion);
                    updated=updateRasterObjects(scene,escargotActive) || updateGenericInstances(scene) ||
                            updateV18Boxes(scene) || updateBoxInstances(scene);
                }
                if(!updated) {
                    cse::warp::profile::Scope timing(cse::warp::profile::Stage::VkSceneBuild);
                    rebuild(scene,invalidation==vkdirty::Update::Full,escargotActive);
                }
                sceneKey_=nextKey;
                indirectBoundsDirty_=true;
            }
            if(escargotActive){
                bool resident=false,residentAlpha=false;
                for(const auto& range:escargotPacket->projectedRanges){
                    resident|=range.blockOpaque!=0;
                    residentAlpha|=range.blockTransparent!=0;
                }
                setupEscargotPipelines(transparentCount_!=0,resident,residentAlpha);
                ensureEscargotTargets(uint32_t(w),uint32_t(h));
            }
            const auto rebuiltEnd=Clock::now();
            updateShadow(shadows);
            const auto shadowEnd=Clock::now();
            ensureGI(scene);
            const auto giEnd=Clock::now();
            if(!activeDescriptorReady_)updateDescriptors();
            updateUniforms(scene,shadows,cam);
            if(escargotActive)updateEscargotPlan(scene,*escargotPacket,w,h);
            const auto uniformsEnd=Clock::now();
            #ifdef __ANDROID__
            checkPresentation();
            // Keep the Android window image unacquired while the expensive offscreen
            // render runs. A pause can retire ANativeWindow buffers during that work.
            const bool deferAcquire=displaySurface_!=VK_NULL_HANDLE;
            #else
            const bool deferAcquire=false;
            #endif
            int acquiredIndex=-1;
            auto acquireStart=Clock::now();
            auto acquireEnd=acquireStart;
            if(displaySurface_&&!deferAcquire){
                acquireStart=Clock::now();
                acquiredIndex=int(acquireSwapImage());
                acquireEnd=Clock::now();
            }
            VkViewport viewport{0.f,0.f,float(w),float(h),0.f,1.f};
            VkRect2D scissor{{0,0},{uint32_t(w),uint32_t(h)}};
            const auto recordingStart=Clock::now();
            uint64_t drawCalls=0;
            objectHiZ_.clear();
            if(ObjectOcclusion::requested() && cullingEnabled_ && !escargotActive)
                objectHiZ_.build(scene,cam);
            bool indirect=false;
            try { indirect=prepareIndirect(scene,escargotActive); }
            catch(const std::exception& e) {
                indirectSupported_=false;
                indirectBoundsDirty_=true;
                std::clog<<"[CSE WARP Vulkan] indirect allocation unavailable, CPU fallback: "<<e.what()<<"\n";
            }
            // Same culling, same primitive order; share visibility across passes.
            {
                const auto test=[&](const Chunk& c){return visible(c,cam);};
                if(!indirect)collectVisibleRanges(chunks_,visibleMesh_,test,mergeVisibleDraws_ || !scene.sourceObjects.empty());
                else visibleMesh_.clear();
                if(!indirect)collectVisibleRanges(boxChunks_,visibleBoxes_,test,mergeVisibleDraws_ || !scene.sourceObjects.empty());
                else visibleBoxes_.clear();
                if(!indirect)collectVisibleRanges(foliageChunks_,visibleFoliage_,test,mergeVisibleDraws_ || !scene.sourceObjects.empty());
                else visibleFoliage_.clear();
            }
            // VLK-R002: per-frame-slot packed visible box stream.
            uint32_t packedCount002=0;
            const char* pack002=std::getenv("CSE_WARP_VLK_PACK_BOXES_002");
            const auto& source002=fastBoxCache_?boxCpuCache_:packedSource002_;
            if(pack002&&std::strcmp(pack002,"1")==0&&!escargotActive&&
               visibleBoxes_.size()>=4&&source002.size()==boxCount_){
                size_t count=0;for(const auto& range:visibleBoxes_)count+=range.count;
                if(count>0&&count<boxCount_){
                    const size_t bytes=count*sizeof(vkmesh::BoxInstance);
                    if(!packedBoxes002_.mapped||packedBoxes002_.size<bytes){
                        free(packedBoxes002_);
                        try{
                            packedBoxes002_=buffer(bytes,VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
                        }catch(const std::runtime_error&){
                            // Optional optimization: ordinary range draws remain valid.
                            packedBoxes002_={};
                        }
                    }
                    if(packedBoxes002_.mapped&&packedBoxes002_.size>=bytes){
                        auto* dest=static_cast<vkmesh::BoxInstance*>(packedBoxes002_.mapped);
                        for(const auto& range:visibleBoxes_){
                            std::memcpy(dest,source002.data()+range.first,range.count*sizeof(vkmesh::BoxInstance));
                            dest+=range.count;
                        }
                        flush(packedBoxes002_);packedCount002=uint32_t(count);
                    }
                }
            }
            begin();
            vkCmdResetQueryPool(cmd_,queries_,0,3);
            vkCmdWriteTimestamp(cmd_,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,queries_,0);
            if(indirect)recordIndirect(cam);
            const V sky=scene.underwaterEnvironment?V{7,27,39}:skyHorizon*.65f+skyZenith*.35f;
            if(escargotActive)recordEscargotOptics(cam,w,h,*escargotPacket,sky,drawCalls);
            VkClearValue clears[3]{};
            clears[0].color={{sky.x/255.f,sky.y/255.f,sky.z/255.f,1.f}};
            clears[1].depthStencil={1.f,0};
            VkRenderPassBeginInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
            pass.renderPass=renderPass_;pass.framebuffer=framebuffer_;
            pass.renderArea=scissor;pass.clearValueCount=msaaSamples_==VK_SAMPLE_COUNT_1_BIT?2:3;pass.pClearValues=clears;
            vkCmdBeginRenderPass(cmd_,&pass,VK_SUBPASS_CONTENTS_INLINE);
            vkCmdSetViewport(cmd_,0,1,&viewport);vkCmdSetScissor(cmd_,0,1,&scissor);
            vkCmdBindDescriptorSets(cmd_,VK_PIPELINE_BIND_POINT_GRAPHICS,layout_,0,1,&descriptor_,0,nullptr);
            // Opaque depth is generated first. The sky then runs only for
            // background pixels (depth still == 1) through early depth tests.
            // No new visual approximation: opaque color and transparencies
            // retain their exact passes, and sky runs under transparent glass.
            // Transparent triangles are drawn once after the opaque color pass.
            // VLK-R003: index binding survives pipeline and vertex-buffer changes.
            // Track only this render pass, never across command buffers.
            bool opaqueIndexBound003=false;
            auto drawOpaque=[&](bool depthOnly){
                if(vertexCount_&&(indirect?indirectMeshCount_>0:!visibleMesh_.empty())){
                const bool opticalColorPass=escargotActive&&!depthOnly;
                vkCmdBindPipeline(cmd_,VK_PIPELINE_BIND_POINT_GRAPHICS,opticalColorPass?escargotRasterPipeline_:(depthOnly?depthOpaque_:opaquePipeline_));
                VkDeviceSize off=0;VkBuffer vb=vertices_.handle;
                if(opticalColorPass){
                    VkBuffer buffers[2]={vertices_.handle,receiverIds_.handle};
                    VkDeviceSize offsets[2]={0,0};
                    vkCmdBindVertexBuffers(cmd_,0,2,buffers,offsets);
                    const VkDescriptorSet sets[2]={descriptor_,escargotDescriptor_};
                    vkCmdBindDescriptorSets(cmd_,VK_PIPELINE_BIND_POINT_GRAPHICS,escargotPipelineLayout_,0,2,sets,0,nullptr);
                }else{
                    vkCmdBindVertexBuffers(cmd_,0,1,&vb,&off);
                }
                // VLK-R003: both optical and standard indexed draws need an index
                // binding even when the depth prepass is disabled.
                if(staticGeometryPrepared_&&!opaqueIndexBound003){
                    vkCmdBindIndexBuffer(cmd_,indices_.handle,0,VK_INDEX_TYPE_UINT32);
                    opaqueIndexBound003=true;
                }
                const auto draw=[&](uint32_t first,uint32_t count){
                    if(staticGeometryPrepared_)vkCmdDrawIndexed(cmd_,count,1,first,0,0);
                    else vkCmdDraw(cmd_,count,1,first,0);
                    ++drawCalls;
                };
                if(indirect)drawIndirect(0,indirectMeshCount_,drawCalls);
                else for(const auto& range:visibleMesh_)draw(range.first,range.count);
            }
            if(genericTransforms_.handle){
                vkCmdBindPipeline(cmd_,VK_PIPELINE_BIND_POINT_GRAPHICS,depthOnly?depthGeneric_:genericPipeline_);
                VkBuffer buffers[]={genericVertices_.handle,genericTransforms_.handle};
                VkDeviceSize offsets[]={0,0};
                vkCmdBindVertexBuffers(cmd_,0,2,buffers,offsets);
                generic_.draw([&](V mn,V mx){return visible(Chunk{0,0,mn,mx},cam);},
                    [&](uint32_t first,uint32_t vertices,uint32_t instance,uint32_t count){
                        vkCmdDraw(cmd_,vertices,count,first,instance);++drawCalls;
                    });
            }
            if(boxCount_&&(indirect?indirectBoxCount_>0:!visibleBoxes_.empty())){
                vkCmdBindPipeline(cmd_,VK_PIPELINE_BIND_POINT_GRAPHICS,depthOnly?depthBox_:boxPipeline_);
                VkBuffer boxVBs[2]={boxTemplate_.handle,packedCount002?packedBoxes002_.handle:boxInstances_.handle};
                VkDeviceSize boxOffsets[2]{0,0};
                vkCmdBindVertexBuffers(cmd_,0,2,boxVBs,boxOffsets);
                const auto draw=[&](uint32_t first,uint32_t count){vkCmdDraw(cmd_,36,count,0,first);++drawCalls;};
                if(indirect)drawIndirect(indirectMeshCount_,indirectBoxCount_,drawCalls);
                else if(packedCount002)draw(0,packedCount002);else for(const auto& range:visibleBoxes_)draw(range.first,range.count);
            }
            if(foliageCount_&&(indirect?indirectFoliageCount_>0:!visibleFoliage_.empty())){
                vkCmdBindPipeline(cmd_,VK_PIPELINE_BIND_POINT_GRAPHICS,depthOnly?depthFoliage_:foliagePipeline_);
                VkBuffer buffers[2]={foliageTemplate_.handle,foliageInstances_.handle};
                VkDeviceSize offsets[2]{0,0};
                vkCmdBindVertexBuffers(cmd_,0,2,buffers,offsets);
                const auto draw=[&](uint32_t first,uint32_t count){vkCmdDraw(cmd_,foliageTemplateCount_,count,0,first);++drawCalls;};
                if(indirect)drawIndirect(indirectMeshCount_+indirectBoxCount_,indirectFoliageCount_,drawCalls);
                else for(const auto& range:visibleFoliage_)draw(range.first,range.count);
            }
            };
            if(depthPrepassEnabled_)drawOpaque(true);
            // One fullscreen triangle; with the prepass, sky skips opaque pixels.
            vkCmdBindPipeline(cmd_,VK_PIPELINE_BIND_POINT_GRAPHICS,skyPipeline_);
            vkCmdDraw(cmd_,3,1,0,0);++drawCalls;
            drawOpaque(false); // Identical opaque color pass; glass once afterwards.
            if(transparentCount_){
                // Each frame owns its transparent vertex storage while two
                // command buffers are simultaneously in flight.
                if(!transparent_.mapped ||
                   transparent_.size<size_t(transparentCount_)*sizeof(Vertex)){
                    free(transparent_);glassUploaded006_.clear();
                    transparent_=buffer(size_t(transparentCount_)*sizeof(Vertex),
                        VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
                }
                // CPU depth-sort transparent triangles every frame, then draw with depth-test but no depth-write.
                const auto& glassOrder_=glassSort_.sort(cam.f);
                // VLK-R006: reuse exact sorted vertex bytes in this retired frame slot.
                const bool same006=glassUploadedRevision006_==glassRevision006_&&
                    glassUploaded006_.size()==glassOrder_.size()&&
                    std::equal(glassUploaded006_.begin(),glassUploaded006_.end(),glassOrder_.begin());
                if(!same006){
                    auto* dest=static_cast<Vertex*>(transparent_.mapped);
                    for(size_t i=0;i<glassOrder_.size();i++)
                        memcpy(dest+3*i,glass_[glassOrder_[i]].v,3*sizeof(Vertex));
                    flush(transparent_);
                    glassUploaded006_.assign(glassOrder_.begin(),glassOrder_.end());
                    glassUploadedRevision006_=glassRevision006_;
                }
                VkDeviceSize off=0;VkBuffer vb=transparent_.handle;
                if(escargotActive){
                    const size_t idBytes=size_t(transparentCount_)*sizeof(uint32_t);
                    if(!transparentReceiver_.mapped||transparentReceiver_.size<idBytes){
                        free(transparentReceiver_);
                        transparentReceiver_=buffer(idBytes,VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
                    }
                    auto* receiverDest=static_cast<uint32_t*>(transparentReceiver_.mapped);
                    for(size_t i=0;i<glassOrder_.size();i++){
                        const uint32_t id=glassOrder_[i]<glassReceiverIds_.size()?glassReceiverIds_[glassOrder_[i]]:0u;
                        receiverDest[3*i]=receiverDest[3*i+1]=receiverDest[3*i+2]=id;
                    }
                    flush(transparentReceiver_);
                    VkBuffer buffers[2]={transparent_.handle,transparentReceiver_.handle};
                    VkDeviceSize offsets[2]={0,0};
                    vkCmdBindPipeline(cmd_,VK_PIPELINE_BIND_POINT_GRAPHICS,escargotRasterAlphaPipeline_);
                    vkCmdBindVertexBuffers(cmd_,0,2,buffers,offsets);
                    const VkDescriptorSet sets[2]={descriptor_,escargotDescriptor_};
                    vkCmdBindDescriptorSets(cmd_,VK_PIPELINE_BIND_POINT_GRAPHICS,escargotPipelineLayout_,0,2,sets,0,nullptr);
                }else{
                    vkCmdBindPipeline(cmd_,VK_PIPELINE_BIND_POINT_GRAPHICS,alphaPipeline_);
                    vkCmdBindVertexBuffers(cmd_,0,1,&vb,&off);
                }
                vkCmdDraw(cmd_,transparentCount_,1,0,0);drawCalls++;
            }
            vkCmdNextSubpass(cmd_,VK_SUBPASS_CONTENTS_INLINE);
            if(!scene.underwaterEnvironment&&(cse::warp::atmosphere::density()>0.f||
                cse::warp::atmosphere::rain()>0.f||cse::warp::atmosphere::fog().density>0.f)){
                auto& weather=cse::warp::optical::currentOptions();
                weather.atmosphereApplied=cse::warp::atmosphere::density()>0.f;
                weather.rainApplied=cse::warp::atmosphere::rain()>0.f;
                weather.fogApplied=cse::warp::atmosphere::fog().density>0.f;
                vkCmdBindPipeline(cmd_,VK_PIPELINE_BIND_POINT_GRAPHICS,atmospherePipeline_);
                vkCmdDraw(cmd_,3,1,0,0);++drawCalls;
            }
            vkCmdEndRenderPass(cmd_);
            vkCmdWriteTimestamp(cmd_,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,queries_,1);
            if(acquiredIndex>=0)recordSwapchainBlit(uint32_t(acquiredIndex));
            if(!displaySurface_){
            VkBufferImageCopy bc{};
            bc.imageSubresource.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;bc.imageSubresource.layerCount=1;
            bc.imageExtent={uint32_t(w),uint32_t(h),1};
            vkCmdCopyImageToBuffer(cmd_,color_.image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                   readback_.handle,1,&bc);
            VkBufferMemoryBarrier barrier{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
            barrier.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
            barrier.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
            barrier.srcQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
            barrier.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
            barrier.buffer=readback_.handle;barrier.size=VK_WHOLE_SIZE;
            vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,
                                 0,nullptr,1,&barrier,0,nullptr);
            }
            if(!deferAcquire)
                vkCmdWriteTimestamp(cmd_,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,queries_,2);
            const auto recordingEnd=Clock::now();
            double additionalRecordMs=0;
            double submissionMs=0,waitMs=0;
            #ifdef __ANDROID__
            checkPresentation();
            #endif
            submit(&submissionMs,&waitMs,acquiredIndex);
            auto copied=Clock::now();
            const auto presentingStart=Clock::now();
#ifdef __ANDROID__
            if(deferAcquire){
                // Let the offscreen raster finish before reserving an Android surface
                // image. If the activity paused during the render, abort here with no
                // outstanding WSI image for the retired ANativeWindow to cancel.
                checkPresentation();
                acquireStart=Clock::now();
                acquiredIndex=int(acquireSwapImage());
                acquireEnd=Clock::now();
                const auto blitRecordingStart=Clock::now();
                begin();
                recordSwapchainBlit(uint32_t(acquiredIndex));
                vkCmdWriteTimestamp(cmd_,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,queries_,2);
                const auto blitRecordingEnd=Clock::now();
                additionalRecordMs=ms(blitRecordingStart,blitRecordingEnd);
                double blitSubmissionMs=0,blitWaitMs=0;
                submit(&blitSubmissionMs,&blitWaitMs,acquiredIndex);
                submissionMs+=blitSubmissionMs;
                waitMs+=blitWaitMs;
                copied=Clock::now();
            }
#endif
            if(acquiredIndex>=0){
#ifdef __ANDROID__
                // On Android the acquired image is presented immediately after its
                // small blit submission so a lifecycle change cannot strand it.
                waitActiveSlot();
#endif
                if(!presentSwapImage(uint32_t(acquiredIndex)))
                    throw std::runtime_error("Vulkan swapchain became out of date before presentation");
                pixels.clear();
            }else{
                invalidate(readback_);
                pixels.resize(size_t(w)*h);
                const auto* mapped=static_cast<const uint32_t*>(readback_.mapped);
                vkreadback::toArgb32(mapped,pixels.data(),pixels.size(),
                    bgraReadback_?vkreadback::PixelBytes::Bgra8:vkreadback::PixelBytes::Rgba8);
            }
            const auto presentingEnd=Clock::now();
            if(asyncFrames_ && frameSlotsReady_ && acquiredIndex>=0)
                ++submittedFrames_;
            stats=Stats{};
            stats.gpu=true;stats.gpuDrawCalls=drawCalls;
            stats.rasterMsaaActual=uint32_t(msaaSamples_);stats.rasterMsaaRequested=msaaSetting_;
            stats.rasterAnisotropyActual=anisotropyActual_;
            stats.rasterPresentMode=acquiredIndex<0?4u:swapMode_==VK_PRESENT_MODE_IMMEDIATE_KHR?1u:swapMode_==VK_PRESENT_MODE_MAILBOX_KHR?2u:3u;
#ifdef __ANDROID__
            stats.androidRenderWidth=uint32_t(w);stats.androidRenderHeight=uint32_t(h);
            stats.androidSurfaceWidth=acquiredIndex>=0?swapExtent_.width:0;
            stats.androidSurfaceHeight=acquiredIndex>=0?swapExtent_.height:0;
            stats.androidMsaa=uint32_t(msaaSamples_);
#endif
            stats.geometryPreparationEnabled=staticGeometryPrepared_;
            stats.geometrySourceVertices=sourceVertexCount_;stats.geometryUniqueVertices=uniqueVertexCount_;
            stats.geometryIndexCount=indexCount_;stats.geometryVertexBytes=uint64_t(vertexCount_)*sizeof(Vertex);
            stats.geometryIndexBytes=uint64_t(indexCount_)*sizeof(std::uint32_t);
            stats.geometryPrepareMs=geometryPrepareMs_;stats.geometryUploadMs=geometryUploadMs_;
            stats.gpuBoxInstances=boxCount_;
            stats.gpuFoliageInstances=foliageCount_;
            if(acquiredIndex>=0 && std::getenv("CSE_WARP_VK_SCENE_DIAGNOSTIC")){
                static unsigned diagnosticFrames=0;
                if(diagnosticFrames++<12){
                    std::error_code ec;
                    const auto logPath=std::filesystem::temp_directory_path(ec)/
                        "CSE_WARP_VK_SCENE_DIAGNOSTIC.txt";
                    if(!ec){
                        std::ofstream log(logPath,std::ios::app);
                        if(log)log<<"frame="<<diagnosticFrames
                            <<" extent="<<w<<"x"<<h
                            <<" drawCalls="<<drawCalls
                            <<" meshVertices="<<vertexCount_<<" sourceVertices="<<sourceVertexCount_<<" indices="<<indexCount_<<" prep="<<(staticGeometryPrepared_?1:0)<<" prepMs="<<geometryPrepareMs_<<" uploadMs="<<geometryUploadMs_
                            <<" drawCallCount="<<drawCalls
                            <<" boxes="<<boxCount_<<" foliage="<<foliageCount_
                            <<" eye=("<<cam.eye.x<<","<<cam.eye.y<<","<<cam.eye.z<<")"
                            <<" forward=("<<cam.f.x<<","<<cam.f.y<<","<<cam.f.z<<")"
                            <<" probe="<<(std::getenv("CSE_WARP_VK_KHRONOS_VISUAL_PROBE")?
                                std::getenv("CSE_WARP_VK_KHRONOS_VISUAL_PROBE"):"0")<<"\\n";
                    }
                }
            }
            stats.cpuSubmitMs=submissionMs;
            stats.cpuMapWaitMs=waitMs+frameRetireWaitMs_+frameDrainWaitMs_;
            stats.cpuPixelConvertMs=acquiredIndex>=0?0.0:ms(copied,Clock::now());
            stats.readbackBufferCount=acquiredIndex>=0?0:1;
            stats.ms=ms(started,Clock::now());
            const auto freq=props_.limits.timestampPeriod;
            uint64_t stamps[3]{};
            if(asyncFrames_ && frameSlotsReady_){
                // Timestamps are harvested when the previous slot retires.
                // Never block the render loop just to read a current-frame
                // timestamp. GPU telemetry is delayed by up to two frames.
                stats.gpuDrawMs=completedGpuStats_.gpuDrawMs;
                stats.gpuTransferMs=completedGpuStats_.gpuTransferMs;
                stats.gpuTotalMs=completedGpuStats_.gpuTotalMs;
                stats.gpuTimingValid=completedGpuStats_.gpuTimingValid;
            }else if(vkGetQueryPoolResults(device_,queries_,0,3,sizeof(stamps),stamps,sizeof(uint64_t),VK_QUERY_RESULT_64_BIT)==VK_SUCCESS
               &&stamps[2]>=stamps[1] && stamps[1]>=stamps[0]){
                stats.gpuDrawMs=double(stamps[1]-stamps[0])*double(freq)*1e-6;
                stats.gpuTransferMs=double(stamps[2]-stamps[1])*double(freq)*1e-6;
                stats.gpuTotalMs=double(stamps[2]-stamps[0])*double(freq)*1e-6;
                stats.gpuTimingValid=true;
            }
            if(const char* csv=std::getenv("CSE_WARP_VK_KHRONOS_CSV");csv&&*csv){
                const auto frameEnd=Clock::now();
                static thread_local Clock::time_point prevFrameEnd{};
                khronos::Sample sample{};
                sample.width=uint32_t(w);sample.height=uint32_t(h);
                sample.direct=acquiredIndex>=0;sample.swapchainImages=uint32_t(swapImages_.size());
                sample.presentMode=sample.direct?(swapMode_==VK_PRESENT_MODE_IMMEDIATE_KHR?"IMMEDIATE":swapMode_==VK_PRESENT_MODE_MAILBOX_KHR?"MAILBOX":"FIFO"):"OFFSCREEN";
                sample.msaa=uint32_t(msaaSamples_);sample.objects=uint32_t(scene.obj.size());
                sample.lights=uint32_t(std::min<size_t>(kLights,zlight::sourceCount(scene)));
                sample.sceneRevision=scene.gpuCacheRevision;sample.rebuilt=changed;
                sample.draws=drawCalls;sample.boxInstances=boxCount_;
                sample.total=ms(started,frameEnd);sample.setup=ms(started,setupEnd);
                sample.swapchain=ms(setupEnd,swapchainEnd);sample.targets=ms(swapchainEnd,targetsEnd);
                sample.rebuild=ms(targetsEnd,rebuiltEnd);sample.shadow=ms(rebuiltEnd,shadowEnd);
                sample.gi=ms(shadowEnd,giEnd);sample.uniforms=ms(giEnd,uniformsEnd);
                sample.acquire=ms(acquireStart,acquireEnd);
                sample.record=ms(recordingStart,recordingEnd)+additionalRecordMs;
                sample.submit=submissionMs;sample.fence=waitMs;
                sample.present=sample.direct?ms(presentingStart,presentingEnd):0.0;
                sample.readback=sample.direct?0.0:ms(presentingStart,presentingEnd);
                sample.presentInterval=prevFrameEnd.time_since_epoch().count()?ms(prevFrameEnd,frameEnd):0.0;
                prevFrameEnd=frameEnd;
                sample.gpuDraw=stats.gpuDrawMs;sample.gpuTransfer=stats.gpuTransferMs;
                sample.gpuTotal=stats.gpuTotalMs;sample.gpuValid=stats.gpuTimingValid;
                khronos::capture(sample);
            }
            error.clear();return true;
        }catch(const std::exception& e){
            const std::string what=e.what();
            error.assign(what.begin(),what.end());
            return false;
        }
    }
};
} // namespace

// Make Vulkan optional for CPU and DirectX11. The MSVC linker delay-loads
// vulkan-1.dll; check explicitly before making ANY Vulkan API call to avoid
// unhandled delayimp loader exceptions when a driver/runtime is absent.
namespace {
bool vulkanRuntimeAvailable(std::wstring& error){
    // Keep the successful loader reference alive through renderer teardown.
#ifdef _WIN32
    static const HMODULE loader=LoadLibraryW(L"vulkan-1.dll");
    if(!loader){
        error=L"Vulkan runtime vulkan-1.dll unavailable. "
              L"Install a Vulkan 1.3-capable display driver or select DirectX 11.";
        return false;
    }
#else
    // libvulkan.so.1 is an explicit ELF dependency on Linux.
    (void)error;
#endif
    return true;
}
}
// Explicit current-thread ownership, rather than an opaque thread_local
// instance that can only be destroyed during DLL/CRT thread detach.
namespace {
thread_local std::unique_ptr<VulkanRaster> tlsPreviewRenderer;
thread_local std::unique_ptr<VulkanRaster> tlsDirectRenderer;
thread_local void* tlsDirectWindow=nullptr;
thread_local void* tlsDirectSharedInstance=nullptr;
thread_local uintptr_t tlsDirectSharedSurface=0;
}
void releaseVulkanPreviewForCurrentThread(){
    tlsPreviewRenderer.reset();
}
void releaseVulkanDirectForCurrentThread(){
    // Destroy device/swapchain objects while the Win32 HWND and borrowed Qt
    // Vulkan surface are still alive. QVulkanInstance owns its VkSurfaceKHR.
    tlsDirectRenderer.reset();
    tlsDirectWindow=nullptr;
    tlsDirectSharedInstance=nullptr;
    tlsDirectSharedSurface=0;
}
bool renderVulkanPreview(const Scene& scene,const ShadowMap& shadow,const Camera& camera,
                         int w,int h,std::vector<uint32_t>& out,Stats& stats,std::wstring& error){
    // One Vulkan context per Qt worker; standalone tools may release early.
    if(!vulkanRuntimeAvailable(error))return false;
    if(tlsPreviewRenderer&&!tlsPreviewRenderer->matchesRequestedQuality())tlsPreviewRenderer.reset();
    if(!tlsPreviewRenderer)tlsPreviewRenderer=std::make_unique<VulkanRaster>();
    return tlsPreviewRenderer->render(scene,shadow,camera,w,h,out,stats,error);
}

bool renderVulkanEscargotSpirvPreview(const Scene& scene,const ShadowMap& shadow,const Camera& camera,
                                     int w,int h,const EscargotPacketBuild& packet,
                                     std::vector<uint32_t>& out,Stats& stats,std::wstring& error){
    if(!vulkanRuntimeAvailable(error))return false;
    if(tlsPreviewRenderer&&!tlsPreviewRenderer->matchesRequestedQuality())tlsPreviewRenderer.reset();
    if(!tlsPreviewRenderer)tlsPreviewRenderer=std::make_unique<VulkanRaster>();
    return tlsPreviewRenderer->render(scene,shadow,camera,w,h,out,stats,error,&packet);
}

bool renderVulkanDirectPresent(const Scene& scene,const ShadowMap& shadow,const Camera& camera,
                               int w,int h,void* nativeWindow,Stats& stats,std::wstring& error,
                               void* sharedVulkanInstance,uintptr_t sharedVulkanSurface){
    if(!nativeWindow){error=L"Null native window for Vulkan presentation";return false;}
#ifdef __ANDROID__
    if(!androidVulkanForeground()){error=L"Android presentation interrupted by lifecycle";return false;}
#endif
    if(!vulkanRuntimeAvailable(error))return false;
    if(!tlsDirectRenderer || !tlsDirectRenderer->matchesRequestedQuality() || tlsDirectWindow!=nativeWindow ||
       tlsDirectSharedInstance!=sharedVulkanInstance ||
       tlsDirectSharedSurface!=sharedVulkanSurface){
        releaseVulkanDirectForCurrentThread();
        tlsDirectRenderer=std::make_unique<VulkanRaster>(
            nativeWindow,sharedVulkanInstance,sharedVulkanSurface);
        tlsDirectWindow=nativeWindow;
        tlsDirectSharedInstance=sharedVulkanInstance;
        tlsDirectSharedSurface=sharedVulkanSurface;
    }
    std::vector<uint32_t> noCpuImage;
    return tlsDirectRenderer->render(scene,shadow,camera,w,h,noCpuImage,stats,error);
}

bool renderVulkanEscargotSpirvDirectPresent(const Scene& scene,const ShadowMap& shadow,const Camera& camera,
                                            int w,int h,void* nativeWindow,const EscargotPacketBuild& packet,
                                            Stats& stats,std::wstring& error,void* sharedVulkanInstance,
                                            uintptr_t sharedVulkanSurface){
    if(!nativeWindow){error=L"Null native window for Vulkan Z-Escargot-SPIR-V";return false;}
#ifdef __ANDROID__
    if(!androidVulkanForeground()){error=L"Android presentation interrupted by lifecycle";return false;}
#endif
    if(!vulkanRuntimeAvailable(error))return false;
    if(!tlsDirectRenderer || !tlsDirectRenderer->matchesRequestedQuality() || tlsDirectWindow!=nativeWindow ||
       tlsDirectSharedInstance!=sharedVulkanInstance || tlsDirectSharedSurface!=sharedVulkanSurface){
        releaseVulkanDirectForCurrentThread();
        tlsDirectRenderer=std::make_unique<VulkanRaster>(nativeWindow,sharedVulkanInstance,sharedVulkanSurface);
        tlsDirectWindow=nativeWindow;tlsDirectSharedInstance=sharedVulkanInstance;
        tlsDirectSharedSurface=sharedVulkanSurface;
    }
    std::vector<uint32_t> noCpuImage;
    return tlsDirectRenderer->render(scene,shadow,camera,w,h,noCpuImage,stats,error,&packet);
}

} // namespace m3d
