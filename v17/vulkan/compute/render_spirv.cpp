#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "render_spirv.h"
#include "compute_contract.h"
#include "m3d_primary_quarter.h"
#include <vulkan/vulkan.h>
#include <cstdlib>
#include <stdexcept>
#include <memory>
#include <type_traits>
#include <utility>
namespace m3d::vkcompute {
namespace {
using Clock=std::chrono::steady_clock;
double elapsed(Clock::time_point t){return std::chrono::duration<double,std::milli>(Clock::now()-t).count();}
void require(bool ok,const char* msg){if(!ok)throw std::runtime_error(msg);}
void check(VkResult r,const char* msg){if(r!=VK_SUCCESS)throw std::runtime_error(std::string(msg)+" (VkResult "+std::to_string(int(r))+")");}
bool enabled(const char* key){const char* v=std::getenv(key);return v&&std::strcmp(v,"1")==0;}
void v3(float* out,V v){out[0]=v.x;out[1]=v.y;out[2]=v.z;}
struct alignas(16) PbrTri {
 float p0[3];uint32_t material;float p1[3];uint32_t p1pad;float p2[3];uint32_t p2pad;
 float n0[3];uint32_t n0pad;float n1[3];uint32_t n1pad;float n2[3];uint32_t n2pad;
 float uv0[2],uv1[2],uv2[2],pad[2];
};
struct alignas(16) PbrMat {
 float albedo[3],roughnessScale,metallic,transmission,ior,dielectricF0;
 uint32_t flags,padding[3];
};
struct alignas(16) PbrLight {float position[3],radius,color[3],intensity;uint32_t exterior,pad[3];float cone[4];};
struct alignas(16) Frame {
 float eye[3],tanHalf,forward[3],aspect,right[3],nearPlane,up[3],farPlane;
 uint32_t width,height,nodeCount,triangleCount,rootIndex,maxTraversal,materialCount,textureBaseSize;
 float sunDirection[3],ambientStrength,skyZenith[3],skyStrength,skyHorizon[3],sunStrength,sunColor[3],skyFillStrength;
 uint32_t lightCount;float sceneLightScale,indirectFill;uint32_t gpuIndirectSamples;
 uint32_t adaptiveGI,indirectWidth,indirectHeight,primaryQuarter;
 float exteriorLightScale;uint32_t gpuIndirectBounces,visibility,pad;
};
static_assert(sizeof(PbrTri)==128&&offsetof(PbrTri,uv0)==96);
static_assert(sizeof(PbrMat)==48&&sizeof(PbrLight)==64&&offsetof(PbrLight,cone)==48);
static_assert(sizeof(Frame)==208&&offsetof(Frame,visibility)==200);
constexpr uint32_t atlasSize=512,atlasLevels=10;
constexpr uint32_t group=8;
struct Buffer {
 VkDevice d{};VkBuffer b{};VkDeviceMemory mem{};VkDeviceSize bytes=0;
 void* mapped=nullptr;bool coherent=false;
 Buffer()=default;Buffer(const Buffer&)=delete;Buffer& operator=(const Buffer&)=delete;
 Buffer(Buffer&& o) noexcept{*this=std::move(o);}
 Buffer& operator=(Buffer&& o)noexcept {
  if(this!=&o){reset();d=std::exchange(o.d,VkDevice{});b=std::exchange(o.b,VkBuffer{});mem=std::exchange(o.mem,VkDeviceMemory{});bytes=std::exchange(o.bytes,0);mapped=std::exchange(o.mapped,nullptr);coherent=o.coherent;}return *this;
 }
 void reset()noexcept{if(mapped)vkUnmapMemory(d,mem);if(b)vkDestroyBuffer(d,b,nullptr);if(mem)vkFreeMemory(d,mem,nullptr);b={};mem={};mapped=nullptr;bytes=0;}
 ~Buffer(){reset();}
 void flush(){if(!coherent){VkMappedMemoryRange r{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE};r.memory=mem;r.size=VK_WHOLE_SIZE;check(vkFlushMappedMemoryRanges(d,1,&r),"flush buffer");}}
 void invalidate(){if(!coherent){VkMappedMemoryRange r{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE};r.memory=mem;r.size=VK_WHOLE_SIZE;check(vkInvalidateMappedMemoryRanges(d,1,&r),"invalidate buffer");}}
 void write(const void* data,size_t n){require(mapped&&n<=bytes,"buffer write outside extent");std::memcpy(mapped,data,n);flush();}
};
struct Atlas {
 VkDevice d{};VkImage image{};VkDeviceMemory mem{};VkImageView view{};
 void reset()noexcept{if(view)vkDestroyImageView(d,view,nullptr);if(image)vkDestroyImage(d,image,nullptr);if(mem)vkFreeMemory(d,mem,nullptr);view={};image={};mem={};}
 ~Atlas(){reset();}
};
std::vector<uint32_t> readSpv(const std::filesystem::path& path){
 std::ifstream f(path,std::ios::binary|std::ios::ate);require(bool(f),"SPIR-V file missing");
 const std::streamoff bytes=f.tellg();require(bytes>0 && bytes<=32*1024*1024 && (static_cast<size_t>(bytes)%4)==0,"invalid SPIR-V length");
 std::vector<uint32_t> code(static_cast<size_t>(bytes)/4);f.seekg(0);
 require(bool(f.read(reinterpret_cast<char*>(code.data()),static_cast<std::streamsize>(bytes)))&&code[0]==0x07230203u,"invalid SPIR-V");
 return code;
}
class Gpu {
 public:
 VkInstance instance{};VkPhysicalDevice physical{};VkDevice device{};VkQueue queue{};uint32_t family=0;
 VkPhysicalDeviceProperties props{};VkPhysicalDeviceMemoryProperties memory{};uint32_t timestampBits=0;
 VkCommandPool pool{};VkCommandBuffer cmd{};VkFence fence{};VkQueryPool timestamps{};
 VkDescriptorSetLayout layout{};VkDescriptorPool descriptors{};VkDescriptorSet set{};VkPipelineLayout pipelineLayout{};
 VkPipeline main{},gi{},visibility{};VkSampler sampler{};
 std::array<Buffer,12> buffers;Atlas atlas;
 uint64_t identity=0,revision=0;bool sceneReady=false,giValid=false,visibilityValid=false;
 Frame cachedGi{},cachedVisibility{};std::filesystem::path directory;
 ~Gpu(){reset();}
 void reset()noexcept{
  if(device){vkDeviceWaitIdle(device);for(auto& b:buffers)b.reset();atlas.reset();
   if(main)vkDestroyPipeline(device,main,nullptr);if(gi)vkDestroyPipeline(device,gi,nullptr);if(visibility)vkDestroyPipeline(device,visibility,nullptr);
   if(sampler)vkDestroySampler(device,sampler,nullptr);if(pipelineLayout)vkDestroyPipelineLayout(device,pipelineLayout,nullptr);
   if(descriptors)vkDestroyDescriptorPool(device,descriptors,nullptr);if(layout)vkDestroyDescriptorSetLayout(device,layout,nullptr);
   if(timestamps)vkDestroyQueryPool(device,timestamps,nullptr);if(fence)vkDestroyFence(device,fence,nullptr);
   if(pool)vkDestroyCommandPool(device,pool,nullptr);vkDestroyDevice(device,nullptr);}
  if(instance)vkDestroyInstance(instance,nullptr);
 }
 uint32_t memoryType(uint32_t bits,VkMemoryPropertyFlags required,VkMemoryPropertyFlags preferred){
  for(int pass=0;pass<2;++pass)for(uint32_t i=0;i<memory.memoryTypeCount;++i){
   const auto flags=memory.memoryTypes[i].propertyFlags;
   if((bits&(1u<<i))&&(flags&required)==required&&(pass||((flags&preferred)==preferred)))return i;
  }throw std::runtime_error("Vulkan memory type unavailable");
 }
 Buffer makeBuffer(VkDeviceSize bytes,VkBufferUsageFlags usage,bool host){
  require(bytes>0,"empty buffer");
  if(usage&VK_BUFFER_USAGE_STORAGE_BUFFER_BIT)require(bytes<=props.limits.maxStorageBufferRange,"storage buffer exceeds Vulkan maxStorageBufferRange");
  Buffer out;out.d=device;out.bytes=bytes;
  VkBufferCreateInfo c{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};c.size=bytes;c.usage=usage;c.sharingMode=VK_SHARING_MODE_EXCLUSIVE;
  check(vkCreateBuffer(device,&c,nullptr,&out.b),"create buffer");
  VkMemoryRequirements req{};vkGetBufferMemoryRequirements(device,out.b,&req);
  VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};a.allocationSize=req.size;
  a.memoryTypeIndex=memoryType(req.memoryTypeBits,host?VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT:0,
                  host?VK_MEMORY_PROPERTY_HOST_COHERENT_BIT|VK_MEMORY_PROPERTY_HOST_CACHED_BIT:VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  check(vkAllocateMemory(device,&a,nullptr,&out.mem),"allocate buffer");
  check(vkBindBufferMemory(device,out.b,out.mem,0),"bind buffer");
  out.coherent=(memory.memoryTypes[a.memoryTypeIndex].propertyFlags&VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)!=0;
  if(host)check(vkMapMemory(device,out.mem,0,VK_WHOLE_SIZE,0,&out.mapped),"map buffer");
  return out;
 }
 void begin(){
  check(vkResetCommandBuffer(cmd,0),"reset command buffer");
  VkCommandBufferBeginInfo info{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};info.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  check(vkBeginCommandBuffer(cmd,&info),"begin commands");
 }
 void submit(){
  check(vkEndCommandBuffer(cmd),"end commands");check(vkResetFences(device,1,&fence),"reset fence");
  VkSubmitInfo s{VK_STRUCTURE_TYPE_SUBMIT_INFO};s.commandBufferCount=1;s.pCommandBuffers=&cmd;
  check(vkQueueSubmit(queue,1,&s,fence),"submit compute");
  check(vkWaitForFences(device,1,&fence,VK_TRUE,UINT64_MAX),"wait compute");
 }
 void barrier(VkPipelineStageFlags src,VkPipelineStageFlags dst,VkAccessFlags accessSrc,VkAccessFlags accessDst){
  VkMemoryBarrier b{VK_STRUCTURE_TYPE_MEMORY_BARRIER};b.srcAccessMask=accessSrc;b.dstAccessMask=accessDst;
  vkCmdPipelineBarrier(cmd,src,dst,0,1,&b,0,nullptr,0,nullptr);
 }
 template<class T> void upload(uint32_t binding,const std::vector<T>& src){
  require(!src.empty(),"empty scene buffer");
  const auto size=VkDeviceSize(src.size())*sizeof(T);
  // Device-local immutable resources; a bounded per-buffer staging copy.
  auto dst=makeBuffer(size,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT,false);
  auto staging=makeBuffer(size,VK_BUFFER_USAGE_TRANSFER_SRC_BIT,true);staging.write(src.data(),size_t(size));
  begin();barrier(VK_PIPELINE_STAGE_HOST_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_HOST_WRITE_BIT,VK_ACCESS_TRANSFER_READ_BIT);
  VkBufferCopy copy{0,0,size};vkCmdCopyBuffer(cmd,staging.b,dst.b,1,&copy);
  barrier(VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT);
  submit();buffers[binding]=std::move(dst);
 }
 VkPipeline createPipeline(const char* file,const char* entry){
  auto code=readSpv(directory/file);VkShaderModule module{};
  VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};sm.codeSize=code.size()*4;sm.pCode=code.data();
  check(vkCreateShaderModule(device,&sm,nullptr,&module),"shader module");
  VkComputePipelineCreateInfo c{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};c.layout=pipelineLayout;
  c.stage.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;c.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;c.stage.module=module;c.stage.pName=entry;
  VkPipeline p{};const VkResult r=vkCreateComputePipelines(device,VK_NULL_HANDLE,1,&c,nullptr,&p);
  vkDestroyShaderModule(device,module,nullptr);if(r!=VK_SUCCESS&&p)vkDestroyPipeline(device,p,nullptr);
  check(r,"compute pipeline");return p;
 }
 void init(const std::filesystem::path& dir){
  directory=dir;
  VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};app.pApplicationName="CSE WARP SPIR-V Compute";app.apiVersion=VK_API_VERSION_1_1;
  VkInstanceCreateInfo c{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};c.pApplicationInfo=&app;
  std::vector<const char*> extensions;
#ifdef VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME
  uint32_t extCount=0;check(vkEnumerateInstanceExtensionProperties(nullptr,&extCount,nullptr),"instance extensions");
  std::vector<VkExtensionProperties> exts(extCount);check(vkEnumerateInstanceExtensionProperties(nullptr,&extCount,exts.data()),"instance extensions");
  for(auto& e:exts)if(std::strcmp(e.extensionName,VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME)==0){extensions.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);c.flags|=VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;break;}
#endif
  c.enabledExtensionCount=uint32_t(extensions.size());c.ppEnabledExtensionNames=extensions.data();
  check(vkCreateInstance(&c,nullptr,&instance),"Vulkan instance");
  uint32_t count=0;check(vkEnumeratePhysicalDevices(instance,&count,nullptr),"enumerate devices");require(count>0,"no Vulkan device");
  std::vector<VkPhysicalDevice> devices(count);check(vkEnumeratePhysicalDevices(instance,&count,devices.data()),"enumerate devices");
  int best=-1;
  for(auto candidate:devices){
   VkPhysicalDeviceProperties p{};vkGetPhysicalDeviceProperties(candidate,&p);
   if(p.apiVersion<VK_API_VERSION_1_1||p.limits.maxPerStageDescriptorStorageBuffers<9||p.limits.maxDescriptorSetStorageBuffers<9||
      p.limits.maxComputeWorkGroupInvocations<64||p.limits.maxComputeWorkGroupSize[0]<8||p.limits.maxComputeWorkGroupSize[1]<8)continue;
   if(p.deviceType==VK_PHYSICAL_DEVICE_TYPE_CPU&&!enabled("CSE_WARP_SPV_ALLOW_CPU"))continue;
   VkFormatProperties format{};vkGetPhysicalDeviceFormatProperties(candidate,VK_FORMAT_R8G8B8A8_UNORM,&format);
   if(!(format.optimalTilingFeatures&VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT))continue;
   uint32_t n=0;vkGetPhysicalDeviceQueueFamilyProperties(candidate,&n,nullptr);std::vector<VkQueueFamilyProperties> queues(n);vkGetPhysicalDeviceQueueFamilyProperties(candidate,&n,queues.data());
   for(uint32_t i=0;i<n;++i)if(queues[i].queueCount&&(queues[i].queueFlags&VK_QUEUE_COMPUTE_BIT)){
    int score=(p.deviceType==VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU?100:p.deviceType==VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU?80:10)+(queues[i].timestampValidBits?1:0);
    if(score>best){best=score;physical=candidate;props=p;family=i;timestampBits=queues[i].timestampValidBits;}
   }
  }
  require(physical!=VK_NULL_HANDLE,"no compatible Vulkan compute GPU (9 storage buffers required)");
  vkGetPhysicalDeviceMemoryProperties(physical,&memory);
  float priority=1.f;VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};q.queueFamilyIndex=family;q.queueCount=1;q.pQueuePriorities=&priority;
  VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};dc.queueCreateInfoCount=1;dc.pQueueCreateInfos=&q;
  uint32_t ne=0;check(vkEnumerateDeviceExtensionProperties(physical,nullptr,&ne,nullptr),"device extensions");
  std::vector<VkExtensionProperties> available(ne);check(vkEnumerateDeviceExtensionProperties(physical,nullptr,&ne,available.data()),"device extensions");
  std::vector<const char*> devExtensions;
  for(const auto& e:available)if(std::strcmp(e.extensionName,"VK_KHR_portability_subset")==0)devExtensions.push_back("VK_KHR_portability_subset");
  dc.enabledExtensionCount=uint32_t(devExtensions.size());dc.ppEnabledExtensionNames=devExtensions.data();
  check(vkCreateDevice(physical,&dc,nullptr,&device),"Vulkan device");vkGetDeviceQueue(device,family,0,&queue);
  VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};pc.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;pc.queueFamilyIndex=family;
  check(vkCreateCommandPool(device,&pc,nullptr,&pool),"command pool");
  VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};ca.commandPool=pool;ca.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;ca.commandBufferCount=1;
  check(vkAllocateCommandBuffers(device,&ca,&cmd),"command buffer");VkFenceCreateInfo fc{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};check(vkCreateFence(device,&fc,nullptr,&fence),"fence");
  if(timestampBits){VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};qi.queryType=VK_QUERY_TYPE_TIMESTAMP;qi.queryCount=5;
   if(vkCreateQueryPool(device,&qi,nullptr,&timestamps)!=VK_SUCCESS)timestamps={};}
  std::array<VkDescriptorSetLayoutBinding,12> bindings{};
  for(uint32_t i=0;i<bindings.size();++i){auto& b=bindings[i];b.binding=i;b.descriptorCount=1;b.stageFlags=VK_SHADER_STAGE_COMPUTE_BIT;b.descriptorType=i==0?VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER:i==5?VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE:i==7?VK_DESCRIPTOR_TYPE_SAMPLER:VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;}
  VkDescriptorSetLayoutCreateInfo dl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};dl.bindingCount=uint32_t(bindings.size());dl.pBindings=bindings.data();
  check(vkCreateDescriptorSetLayout(device,&dl,nullptr,&layout),"descriptor layout");
  const VkDescriptorPoolSize sizes[]={{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,1},{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,9},{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,1},{VK_DESCRIPTOR_TYPE_SAMPLER,1}};
  VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};dp.maxSets=1;dp.poolSizeCount=4;dp.pPoolSizes=sizes;
  check(vkCreateDescriptorPool(device,&dp,nullptr,&descriptors),"descriptor pool");
  VkDescriptorSetAllocateInfo da{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};da.descriptorPool=descriptors;da.descriptorSetCount=1;da.pSetLayouts=&layout;
  check(vkAllocateDescriptorSets(device,&da,&set),"descriptor set");
  VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};pl.setLayoutCount=1;pl.pSetLayouts=&layout;
  check(vkCreatePipelineLayout(device,&pl,nullptr,&pipelineLayout),"pipeline layout");
  VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};si.magFilter=si.minFilter=VK_FILTER_LINEAR;si.mipmapMode=VK_SAMPLER_MIPMAP_MODE_LINEAR;si.addressModeU=si.addressModeV=VK_SAMPLER_ADDRESS_MODE_REPEAT;si.addressModeW=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;si.maxLod=float(atlasLevels-1);
  check(vkCreateSampler(device,&si,nullptr,&sampler),"texture sampler");
  main=createPipeline("compute-main.spv","CSMain");gi=createPipeline("compute-gi.spv","CSIndirect");visibility=createPipeline("compute-visibility.spv","CSVisibility");
  buffers[0]=makeBuffer(sizeof(Frame),VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,true);
 }
 template<class Chain> static const typename Chain::value_type* choose(const Chain& chain,uint32_t size){
  const typename Chain::value_type* best=nullptr;
  for(const auto& l:chain){if(!l.size||l.p.size()!=size_t(l.size)*l.size)continue;if(l.size==size)return &l;
   if(l.size>size){if(!best||best->size<size||l.size<best->size)best=&l;}
   else if(!best||(best->size<size&&l.size>best->size))best=&l;}
  return best;
 }
 void uploadAtlas(const Scene& scene){
  const uint32_t layers=uint32_t(scene.mat.size())*3;
  require(layers<=props.limits.maxImageArrayLayers&&atlasSize<=props.limits.maxImageDimension2D,"PBR atlas unsupported by GPU");
  atlas.reset();atlas.d=device;
  VkImageCreateInfo image{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};image.imageType=VK_IMAGE_TYPE_2D;image.format=VK_FORMAT_R8G8B8A8_UNORM;image.extent={atlasSize,atlasSize,1};image.mipLevels=atlasLevels;image.arrayLayers=layers;image.samples=VK_SAMPLE_COUNT_1_BIT;image.tiling=VK_IMAGE_TILING_OPTIMAL;image.usage=VK_IMAGE_USAGE_TRANSFER_DST_BIT|VK_IMAGE_USAGE_SAMPLED_BIT;image.sharingMode=VK_SHARING_MODE_EXCLUSIVE;image.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;
  check(vkCreateImage(device,&image,nullptr,&atlas.image),"PBR texture array");
  VkMemoryRequirements req{};vkGetImageMemoryRequirements(device,atlas.image,&req);VkMemoryAllocateInfo ma{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};ma.allocationSize=req.size;
#ifdef __APPLE__
  // Match the existing MoltenVK optimal-image policy: avoid host-visible
  // image backing, which can crash the macOS paravirtual Metal driver.
  uint32_t privateBits=0;
  for(uint32_t i=0;i<memory.memoryTypeCount;++i){
   const auto flags=memory.memoryTypes[i].propertyFlags;
   if((flags&VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)&&
      !(flags&(VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT|VK_MEMORY_PROPERTY_PROTECTED_BIT)))privateBits|=1u<<i;
  }
  ma.memoryTypeIndex=memoryType(req.memoryTypeBits&privateBits,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,0);
  VkMemoryDedicatedAllocateInfo dedicated{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO};dedicated.image=atlas.image;ma.pNext=&dedicated;
#else
  ma.memoryTypeIndex=memoryType(req.memoryTypeBits,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,0);
#endif
  check(vkAllocateMemory(device,&ma,nullptr,&atlas.mem),"PBR memory");check(vkBindImageMemory(device,atlas.image,atlas.mem,0),"PBR image memory");
  // One layer at a time: bound CPU staging memory even on HD620.
  VkDeviceSize layerBytes=0;for(uint32_t m=0;m<atlasLevels;++m){uint32_t n=atlasSize>>m;layerBytes+=VkDeviceSize(n)*n*4;}
  auto staging=makeBuffer(layerBytes,VK_BUFFER_USAGE_TRANSFER_SRC_BIT,true);
  for(uint32_t layer=0;layer<layers;++layer){
   const auto& mat=scene.mat[layer/3];const uint32_t kind=layer%3;
   auto* out=static_cast<uint8_t*>(staging.mapped);std::vector<VkBufferImageCopy> regions;VkDeviceSize offset=0;
   for(uint32_t mip=0;mip<atlasLevels;++mip){
    uint32_t n=atlasSize>>mip;
    const auto* color=kind==0?choose(mat.colorMip,n):nullptr;
    const auto* mono=kind!=0?choose(kind==1?mat.normalMip:mat.roughnessMip,n):nullptr;
    require(color||mono,"missing or invalid PBR mip chain");
    for(uint32_t y=0;y<n;++y)for(uint32_t x=0;x<n;++x){
     uint32_t r,g,b;
     if(color){uint32_t c=color->p[size_t(y)*color->size/n*color->size+size_t(x)*color->size/n];r=(c>>16)&255;g=(c>>8)&255;b=c&255;}
     else{uint32_t c=mono->p[size_t(y)*mono->size/n*mono->size+size_t(x)*mono->size/n];r=((c>>11)&31)*255/31;g=((c>>5)&63)*255/63;b=(c&31)*255/31;if(kind==2)g=b=r;}
     const size_t k=size_t(offset)+4*(size_t(y)*n+x);out[k]=uint8_t(r);out[k+1]=uint8_t(g);out[k+2]=uint8_t(b);out[k+3]=255;
    }
    VkBufferImageCopy r{};r.bufferOffset=offset;r.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,mip,layer,1};r.imageExtent={n,n,1};regions.push_back(r);offset+=VkDeviceSize(n)*n*4;
   }
   staging.flush();begin();
   barrier(VK_PIPELINE_STAGE_HOST_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_HOST_WRITE_BIT,VK_ACCESS_TRANSFER_READ_BIT);
   VkImageMemoryBarrier ib{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};ib.oldLayout=VK_IMAGE_LAYOUT_UNDEFINED;ib.newLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;ib.srcQueueFamilyIndex=ib.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;ib.image=atlas.image;ib.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,atlasLevels,layer,1};ib.dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
   vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,1,&ib);
   vkCmdCopyBufferToImage(cmd,staging.b,atlas.image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,uint32_t(regions.size()),regions.data());
   ib.oldLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;ib.newLayout=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;ib.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;ib.dstAccessMask=VK_ACCESS_SHADER_READ_BIT;
   vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,0,nullptr,0,nullptr,1,&ib);submit();
  }
  VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};vi.image=atlas.image;vi.viewType=VK_IMAGE_VIEW_TYPE_2D_ARRAY;vi.format=image.format;vi.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,atlasLevels,0,layers};
  check(vkCreateImageView(device,&vi,nullptr,&atlas.view),"PBR image view");
 }
 void uploadScene(const Scene& s){
  require(s.root>=0&&size_t(s.root)<s.node.size()&&!s.obj.empty()&&s.obj.size()<0xfffffffeu&&s.node.size()<=UINT32_MAX&&s.order.size()==s.obj.size()&&!s.mat.empty()&&s.mat.size()<=256,"invalid scene or BVH");
  sceneReady=giValid=visibilityValid=false;
  for(uint32_t binding:{1u,2u,3u,4u,6u})buffers[binding].reset();
  atlas.reset();
  // All immutable buffers replaced only after previous submission has completed.
  std::vector<m3d::vkcompute::Node> nodes;nodes.reserve(s.node.size());
  for(const auto& n:s.node){
   require(n.count>=0&&n.start>=0&&uint64_t(n.start)+uint64_t(n.count)<=s.order.size()&&
     (n.count>0||(n.left>=0&&n.right>=0&&size_t(n.left)<s.node.size()&&size_t(n.right)<s.node.size())),"invalid BVH node");
   m3d::vkcompute::Node g{};v3(g.lo,n.mn);v3(g.hi,n.mx);g.left=uint32_t(n.left);g.right=uint32_t(n.right);g.first=uint32_t(n.start);g.count=uint32_t(n.count);nodes.push_back(g);
  }
  upload(1,nodes);nodes.clear();nodes.shrink_to_fit();
  std::vector<PbrTri> tris;tris.reserve(s.obj.size());
  for(const auto& o:s.obj){
   require(o.kind==Kind::Triangle&&o.mat<s.mat.size(),"Compute supports triangulated scene geometry only");
   PbrTri t{};v3(t.p0,o.a);v3(t.p1,o.b);v3(t.p2,o.c);v3(t.n0,o.n0);v3(t.n1,o.n1);v3(t.n2,o.n2);t.material=o.mat;
   t.uv0[0]=o.uv0.x;t.uv0[1]=o.uv0.y;t.uv1[0]=o.uv1.x;t.uv1[1]=o.uv1.y;t.uv2[0]=o.uv2.x;t.uv2[1]=o.uv2.y;tris.push_back(t);
  }
  upload(2,tris);tris.clear();tris.shrink_to_fit();
  for(uint32_t i:s.order)require(i<s.obj.size(),"invalid primitive index");
  upload(3,s.order);
  std::vector<PbrMat> mats;
  for(const auto& m:s.mat){PbrMat g{};uint32_t rgb=0xb0b0b0;if(!m.colorMip.empty()&&!m.colorMip.back().p.empty())rgb=m.colorMip.back().p[0];g.albedo[0]=float((rgb>>16)&255)/255;g.albedo[1]=float((rgb>>8)&255)/255;g.albedo[2]=float(rgb&255)/255;g.roughnessScale=m.roughnessScale;g.metallic=std::clamp(m.metallic,0.f,1.f);g.transmission=float(m.transmissionPercent)/100;g.ior=m.refractiveIndex;g.flags=m.name=="v653_zorb_mirror"?1u:0u;g.dielectricF0=m.reflectivityPercent?std::clamp(float(m.reflectivityPercent)*.01f,.02f,.95f):.04f;mats.push_back(g);}
  upload(4,mats);
  std::vector<PbrLight> lights;for(bool exterior:{true,false})for(const auto& l:s.lights)if(l.exterior==exterior&&lights.size()<64){PbrLight g{};v3(g.position,l.p);g.radius=l.radius;v3(g.color,l.color/255.f);g.intensity=l.intensity;g.exterior=exterior;v3(g.cone,l.emissionDirection);g.cone[3]=l.coneCos;lights.push_back(g);}
  if(lights.empty())lights.emplace_back();upload(6,lights);
  uploadAtlas(s);identity=s.gpuCacheIdentity;revision=s.gpuCacheRevision;sceneReady=true;
 }
 void resize(uint32_t binding,VkDeviceSize size,bool host){
  if(buffers[binding].bytes==size)return;
  buffers[binding]=makeBuffer(size,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,host);giValid=visibilityValid=false;
 }
 void writeDescriptors(){
  std::array<VkDescriptorBufferInfo,12> bi{};std::array<VkWriteDescriptorSet,12> writes{};
  VkDescriptorImageInfo texture{};texture.imageView=atlas.view;texture.imageLayout=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;VkDescriptorImageInfo samplerInfo{};samplerInfo.sampler=sampler;
  for(uint32_t i=0;i<writes.size();++i){auto& w=writes[i];w.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;w.dstSet=set;w.dstBinding=i;w.descriptorCount=1;
   if(i==5){w.descriptorType=VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;w.pImageInfo=&texture;}
   else if(i==7){w.descriptorType=VK_DESCRIPTOR_TYPE_SAMPLER;w.pImageInfo=&samplerInfo;}
   else{bi[i]={buffers[i].b,0,buffers[i].bytes};w.descriptorType=i==0?VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER:VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;w.pBufferInfo=&bi[i];}}
  vkUpdateDescriptorSets(device,uint32_t(writes.size()),writes.data(),0,nullptr);
 }
 void dispatch(VkPipeline p,uint32_t w,uint32_t h){
  require((w+group-1)/group<=props.limits.maxComputeWorkGroupCount[0]&&(h+group-1)/group<=props.limits.maxComputeWorkGroupCount[1],"compute dispatch too large");
  vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,p);vkCmdDispatch(cmd,(w+group-1)/group,(h+group-1)/group,1);
 }
 double duration(uint64_t a,uint64_t b) const {uint64_t mask=timestampBits==64?UINT64_MAX:(uint64_t(1)<<timestampBits)-1;return double((b-a)&mask)*props.limits.timestampPeriod/1e6;}
 void run(const Scene& s,const Camera& cam,int w,int h,std::vector<uint32_t>& pixels,Stats& stats,unsigned bounces,unsigned samples){
  require(w>0&&h>0&&w<=8192&&h<=8192,"invalid render dimensions");
  const auto start=Clock::now();
  if(!sceneReady||!s.gpuCacheIdentity||identity!=s.gpuCacheIdentity||revision!=s.gpuCacheRevision){auto a=Clock::now();uploadScene(s);stats.geometryUploadMs=elapsed(a);}
  Frame f{};v3(f.eye,cam.eye);f.tanHalf=cam.tanHalf;v3(f.forward,cam.f);f.aspect=cam.aspect;v3(f.right,cam.r);v3(f.up,cam.u);f.nearPlane=.0001f;f.farPlane=100000.f;
  f.width=uint32_t(w);f.height=uint32_t(h);f.nodeCount=uint32_t(s.node.size());f.triangleCount=uint32_t(s.obj.size());f.rootIndex=uint32_t(s.root);f.maxTraversal=uint32_t(std::min<size_t>(1000000,s.node.size()*4+1));f.materialCount=uint32_t(s.mat.size());f.textureBaseSize=atlasSize;
  v3(f.sunDirection,sun);v3(f.skyZenith,skyZenith/255.f);v3(f.skyHorizon,skyHorizon/255.f);v3(f.sunColor,sunTint/255.f);f.skyStrength=1.f;f.sunStrength=2.8f*daylight;f.lightCount=uint32_t(std::min<size_t>(64,s.lights.size()));f.sceneLightScale=.42f+.58f*(1.f-daylight);f.exteriorLightScale=lampFactor;
  f.gpuIndirectSamples=std::clamp(samples,0u,4u);f.gpuIndirectBounces=std::clamp(bounces,1u,4u);f.adaptiveGI=f.gpuIndirectSamples&&!enabled("CSE_WARP_SPV_FULL_GI");f.indirectWidth=(f.width+1)/2;f.indirectHeight=(f.height+1)/2;f.primaryQuarter=primaryQuarterEnabled()?1u:0u;f.visibility=enabled("CSE_WARP_SPV_VISIBILITY")?1u:0u;
  const uint64_t n=uint64_t(w)*h,gn=uint64_t(f.indirectWidth)*f.indirectHeight;
  resize(8,f.adaptiveGI?gn*16:16,false);resize(9,f.adaptiveGI?gn*16:16,false);resize(10,n*4,true);resize(11,f.visibility?n*16:16,false);
  buffers[0].write(&f,sizeof(f));writeDescriptors();
  const bool doGI=f.adaptiveGI&&(!giValid||std::memcmp(&f,&cachedGi,sizeof f)!=0);
  // A conservative key covers the entire frame; only identical camera, geometry and settings reuse.
  const bool doVis=f.visibility&&(!visibilityValid||std::memcmp(&f,&cachedVisibility,sizeof f)!=0);
  const uint32_t rw=f.primaryQuarter?(f.width+1)/2:f.width,rh=f.primaryQuarter?(f.height+1)/2:f.height;
  begin();barrier(VK_PIPELINE_STAGE_HOST_BIT|VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_HOST_WRITE_BIT|VK_ACCESS_SHADER_WRITE_BIT,VK_ACCESS_UNIFORM_READ_BIT|VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT);
  if(timestamps){vkCmdResetQueryPool(cmd,timestamps,0,5);vkCmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,timestamps,0);}
  vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipelineLayout,0,1,&set,0,nullptr);
  if(doVis){dispatch(visibility,rw,rh);barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT);}
  if(timestamps)vkCmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,timestamps,1);
  if(doGI){dispatch(gi,f.indirectWidth,f.indirectHeight);barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT);}
  if(timestamps)vkCmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,timestamps,2);
  dispatch(main,rw,rh);
  if(timestamps)vkCmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,timestamps,3);
  barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_HOST_BIT,VK_ACCESS_SHADER_WRITE_BIT,VK_ACCESS_HOST_READ_BIT);
  if(timestamps)vkCmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,timestamps,4);
  auto before=Clock::now();submit();stats.cpuMapWaitMs=elapsed(before);
  if(doGI){cachedGi=f;giValid=true;}if(doVis){cachedVisibility=f;visibilityValid=true;}
  if(timestamps){uint64_t t[5]{};if(vkGetQueryPoolResults(device,timestamps,0,5,sizeof(t),t,sizeof(uint64_t),VK_QUERY_RESULT_64_BIT)==VK_SUCCESS){
   stats.gpuTimingValid=true;stats.gpuDrawMs=duration(t[2],t[3]);stats.gpuTotalMs=duration(t[0],t[4]);
   stats.spvComputeTimingValid=true;stats.spvVisibilityMs=doVis?duration(t[0],t[1]):0;stats.spvGiMs=doGI?duration(t[1],t[2]):0;stats.spvMainMs=stats.gpuDrawMs;
  }}
  auto readStart=Clock::now();buffers[10].invalidate();pixels.resize(size_t(n));
  const auto* data=static_cast<const uint32_t*>(buffers[10].mapped);
  if(f.primaryQuarter){for(int y=0;y<h;y+=2)for(int x=0;x<w;x+=2)pixels[size_t(y)*w+x]=data[size_t(y)*w+x];reconstructQuarterPixels(pixels,w,h);}
  else std::memcpy(pixels.data(),data,size_t(n)*4);
  stats.cpuPixelConvertMs=elapsed(readStart);stats.spvReadbackMs=stats.cpuPixelConvertMs;stats.spvComputeActive=true;stats.spvSoftwareDevice=props.deviceType==VK_PHYSICAL_DEVICE_TYPE_CPU;stats.spvAdaptiveGI=f.adaptiveGI!=0;stats.spvVisibilityEnabled=f.visibility!=0;stats.spvGiReused=f.adaptiveGI&&!doGI;stats.spvVisibilityReused=f.visibility&&!doVis;stats.primarySamples=uint64_t(rw)*rh;stats.gpu=true;stats.ms=elapsed(start);
 }
};
thread_local std::unique_ptr<Gpu> cache;
}
void releaseSpirv() noexcept {cache.reset();}
bool renderSpirv(const Scene& scene,const Camera& camera,int w,int h,std::vector<uint32_t>& pixels,Stats& stats,std::wstring& error,const std::filesystem::path& path,unsigned bounces,unsigned samples){
 stats={};pixels.clear();error.clear();
 try{
  if(!cache||cache->directory!=path){cache.reset();auto next=std::make_unique<Gpu>();next->init(path);cache=std::move(next);}
  cache->run(scene,camera,w,h,pixels,stats,bounces,samples);return true;
 }catch(const std::exception& e){const std::string message=e.what();error.assign(message.begin(),message.end());cache.reset();pixels.clear();stats={};return false;}
}
}
