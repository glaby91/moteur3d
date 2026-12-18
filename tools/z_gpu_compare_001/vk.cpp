#include "common.hpp"
#include <vulkan/vulkan.h>
#include <filesystem>
#include <cstring>
#include <limits>
using namespace z;
static void ck(VkResult r,const char* s){if(r!=VK_SUCCESS)throw std::runtime_error(std::string(s)+": "+std::to_string(r));}
struct Buffer{VkBuffer b{};VkDeviceMemory m{};VkDeviceSize n{};};
struct Image{VkImage i{};VkDeviceMemory m{};VkImageView v{};VkImageAspectFlags aspect{};};
struct App{
 VkInstance instance{};VkPhysicalDevice gpu{};VkDevice d{};VkQueue q{};uint32_t family{};VkCommandPool pool{};VkCommandBuffer cmd{};VkPhysicalDeviceProperties props{};VkPhysicalDeviceMemoryProperties mp{};uint32_t timestampBits{};bool pipelineStats=false;
 PFN_vkCmdBeginDebugUtilsLabelEXT labelBegin{};PFN_vkCmdEndDebugUtilsLabelEXT labelEnd{};
 std::vector<Buffer> bufs;std::vector<Image> imgs;std::vector<VkShaderModule> modules;std::vector<VkPipeline> pipes;
 VkDescriptorSetLayout sl{};VkPipelineLayout pl{};VkDescriptorPool dp{};VkDescriptorSet set{};VkRenderPass rp{};VkFramebuffer fb{};VkQueryPool ts{},stat{};
 ~App(){if(d){vkDeviceWaitIdle(d);if(stat)vkDestroyQueryPool(d,stat,nullptr);if(ts)vkDestroyQueryPool(d,ts,nullptr);for(auto p:pipes)vkDestroyPipeline(d,p,nullptr);for(auto s:modules)vkDestroyShaderModule(d,s,nullptr);if(fb)vkDestroyFramebuffer(d,fb,nullptr);if(rp)vkDestroyRenderPass(d,rp,nullptr);if(dp)vkDestroyDescriptorPool(d,dp,nullptr);if(pl)vkDestroyPipelineLayout(d,pl,nullptr);if(sl)vkDestroyDescriptorSetLayout(d,sl,nullptr);for(auto i:imgs){vkDestroyImageView(d,i.v,nullptr);vkDestroyImage(d,i.i,nullptr);vkFreeMemory(d,i.m,nullptr);}for(auto b:bufs){vkDestroyBuffer(d,b.b,nullptr);vkFreeMemory(d,b.m,nullptr);}if(pool)vkDestroyCommandPool(d,pool,nullptr);vkDestroyDevice(d,nullptr);}if(instance)vkDestroyInstance(instance,nullptr);}
 void init(bool sw){
  VkApplicationInfo ai{VK_STRUCTURE_TYPE_APPLICATION_INFO};ai.pApplicationName="Z-GPU-Compare";ai.apiVersion=VK_API_VERSION_1_0;
  uint32_t en=0;vkEnumerateInstanceExtensionProperties(nullptr,&en,nullptr);std::vector<VkExtensionProperties> ex(en);vkEnumerateInstanceExtensionProperties(nullptr,&en,ex.data());
  const char* debug=VK_EXT_DEBUG_UTILS_EXTENSION_NAME;bool dbg=std::any_of(ex.begin(),ex.end(),[&](auto& e){return std::strcmp(e.extensionName,debug)==0;});
  VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};ci.pApplicationInfo=&ai;if(dbg){ci.enabledExtensionCount=1;ci.ppEnabledExtensionNames=&debug;}ck(vkCreateInstance(&ci,nullptr,&instance),"instance");
  uint32_t n=0;ck(vkEnumeratePhysicalDevices(instance,&n,nullptr),"devices");std::vector<VkPhysicalDevice> gs(n);ck(vkEnumeratePhysicalDevices(instance,&n,gs.data()),"devices");
  for(auto g:gs){VkPhysicalDeviceProperties p;vkGetPhysicalDeviceProperties(g,&p);if((p.deviceType==VK_PHYSICAL_DEVICE_TYPE_CPU)!=sw)continue;uint32_t k=0;vkGetPhysicalDeviceQueueFamilyProperties(g,&k,nullptr);std::vector<VkQueueFamilyProperties> fs(k);vkGetPhysicalDeviceQueueFamilyProperties(g,&k,fs.data());for(uint32_t f=0;f<k;++f){if((fs[f].queueFlags&(VK_QUEUE_GRAPHICS_BIT|VK_QUEUE_COMPUTE_BIT))==(VK_QUEUE_GRAPHICS_BIT|VK_QUEUE_COMPUTE_BIT)&&fs[f].timestampValidBits){gpu=g;family=f;timestampBits=fs[f].timestampValidBits;props=p;break;}}if(gpu)break;}
  if(!gpu)throw std::runtime_error("No requested Vulkan GPU with graphics+compute timestamps");
  vkGetPhysicalDeviceMemoryProperties(gpu,&mp);VkPhysicalDeviceFeatures supported{};vkGetPhysicalDeviceFeatures(gpu,&supported);
  VkPhysicalDeviceFeatures features{};pipelineStats=supported.pipelineStatisticsQuery;features.pipelineStatisticsQuery=pipelineStats;features.shaderStorageImageExtendedFormats=supported.shaderStorageImageExtendedFormats;features.shaderStorageImageReadWithoutFormat=supported.shaderStorageImageReadWithoutFormat;features.shaderStorageImageWriteWithoutFormat=supported.shaderStorageImageWriteWithoutFormat;
  float priority=1;VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};qi.queueFamilyIndex=family;qi.queueCount=1;qi.pQueuePriorities=&priority;
  VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};dc.queueCreateInfoCount=1;dc.pQueueCreateInfos=&qi;dc.pEnabledFeatures=&features;ck(vkCreateDevice(gpu,&dc,nullptr,&d),"device");vkGetDeviceQueue(d,family,0,&q);
  if(dbg){labelBegin=(PFN_vkCmdBeginDebugUtilsLabelEXT)vkGetDeviceProcAddr(d,"vkCmdBeginDebugUtilsLabelEXT");labelEnd=(PFN_vkCmdEndDebugUtilsLabelEXT)vkGetDeviceProcAddr(d,"vkCmdEndDebugUtilsLabelEXT");}
  VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};pc.queueFamilyIndex=family;pc.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;ck(vkCreateCommandPool(d,&pc,nullptr,&pool),"command pool");
  VkCommandBufferAllocateInfo ac{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};ac.commandPool=pool;ac.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;ac.commandBufferCount=1;ck(vkAllocateCommandBuffers(d,&ac,&cmd),"command buffer");
 }
 uint32_t mem(uint32_t bits,VkMemoryPropertyFlags f){for(uint32_t i=0;i<mp.memoryTypeCount;++i)if((bits&(1u<<i))&&(mp.memoryTypes[i].propertyFlags&f)==f)return i;throw std::runtime_error("Memory type unavailable");}
 Buffer buffer(VkDeviceSize n,VkBufferUsageFlags usage,VkMemoryPropertyFlags flags,const void* initial=nullptr){
  Buffer b{};b.n=n;VkBufferCreateInfo c{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};c.size=n;c.usage=usage;c.sharingMode=VK_SHARING_MODE_EXCLUSIVE;ck(vkCreateBuffer(d,&c,nullptr,&b.b),"buffer");
  VkMemoryRequirements r;vkGetBufferMemoryRequirements(d,b.b,&r);VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};a.allocationSize=r.size;a.memoryTypeIndex=mem(r.memoryTypeBits,flags);ck(vkAllocateMemory(d,&a,nullptr,&b.m),"buffer memory");ck(vkBindBufferMemory(d,b.b,b.m,0),"bind buffer");bufs.push_back(b);
  if(initial){void*p;ck(vkMapMemory(d,b.m,0,n,0,&p),"map");std::memcpy(p,initial,size_t(n));vkUnmapMemory(d,b.m);}return b;
 }
 Image image(uint32_t w,uint32_t h,VkFormat format,VkImageUsageFlags use,VkImageAspectFlags aspect){
  Image im{};im.aspect=aspect;VkImageCreateInfo c{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};c.imageType=VK_IMAGE_TYPE_2D;c.format=format;c.extent={w,h,1};c.mipLevels=c.arrayLayers=1;c.samples=VK_SAMPLE_COUNT_1_BIT;c.tiling=VK_IMAGE_TILING_OPTIMAL;c.usage=use;c.sharingMode=VK_SHARING_MODE_EXCLUSIVE;c.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;ck(vkCreateImage(d,&c,nullptr,&im.i),"image");VkMemoryRequirements r;vkGetImageMemoryRequirements(d,im.i,&r);VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};a.allocationSize=r.size;a.memoryTypeIndex=mem(r.memoryTypeBits,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);ck(vkAllocateMemory(d,&a,nullptr,&im.m),"image memory");ck(vkBindImageMemory(d,im.i,im.m,0),"bind image");VkImageViewCreateInfo v{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};v.image=im.i;v.viewType=VK_IMAGE_VIEW_TYPE_2D;v.format=format;v.subresourceRange={aspect,0,1,0,1};ck(vkCreateImageView(d,&v,nullptr,&im.v),"image view");imgs.push_back(im);return im;
 }
 void begin(){ck(vkResetCommandBuffer(cmd,0),"reset");VkCommandBufferBeginInfo b{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};b.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;ck(vkBeginCommandBuffer(cmd,&b),"begin");}
 void submit(){ck(vkEndCommandBuffer(cmd),"end");VkSubmitInfo s{VK_STRUCTURE_TYPE_SUBMIT_INFO};s.commandBufferCount=1;s.pCommandBuffers=&cmd;ck(vkQueueSubmit(q,1,&s,VK_NULL_HANDLE),"submit");ck(vkQueueWaitIdle(q),"queue idle");}
 void barrier(){VkMemoryBarrier b{VK_STRUCTURE_TYPE_MEMORY_BARRIER};b.srcAccessMask=VK_ACCESS_MEMORY_WRITE_BIT;b.dstAccessMask=VK_ACCESS_MEMORY_READ_BIT|VK_ACCESS_MEMORY_WRITE_BIT;vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,0,1,&b,0,nullptr,0,nullptr);}
 void transition(Image im){VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};b.oldLayout=VK_IMAGE_LAYOUT_UNDEFINED;b.newLayout=VK_IMAGE_LAYOUT_GENERAL;b.srcQueueFamilyIndex=b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;b.image=im.i;b.subresourceRange={im.aspect,0,1,0,1};b.dstAccessMask=VK_ACCESS_MEMORY_READ_BIT|VK_ACCESS_MEMORY_WRITE_BIT;vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,0,0,nullptr,0,nullptr,1,&b);}
 VkShaderModule shader(const std::filesystem::path& dir,const char* e){std::ifstream f(dir/(std::string(e)+".spv"),std::ios::binary|std::ios::ate);if(!f)throw std::runtime_error(std::string("Missing SPIR-V ")+e);auto n=f.tellg();if(n<=0||n%4)throw std::runtime_error("SPIR-V length");std::vector<uint32_t> code(size_t(n)/4);f.seekg(0);f.read((char*)code.data(),n);VkShaderModuleCreateInfo s{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};s.codeSize=code.size()*4;s.pCode=code.data();VkShaderModule m;ck(vkCreateShaderModule(d,&s,nullptr,&m),"shader");modules.push_back(m);return m;}
 VkPipeline compute(const std::filesystem::path& dir,const char* e){VkComputePipelineCreateInfo c{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};c.layout=pl;c.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};c.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;c.stage.module=shader(dir,e);c.stage.pName=e;VkPipeline p;ck(vkCreateComputePipelines(d,VK_NULL_HANDLE,1,&c,nullptr,&p),e);pipes.push_back(p);return p;}
 void mark(const char* label){if(labelBegin){VkDebugUtilsLabelEXT l{VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT};l.pLabelName=label;labelBegin(cmd,&l);}}
 void end(){if(labelEnd)labelEnd(cmd);}
 void stamp(unsigned i){vkCmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,ts,i);}
 void dispatch(VkPipeline p,uint32_t n){auto g=grid(n);vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,p);vkCmdDispatch(cmd,g[0],g[1],1);}
};
int main(int argc,char**argv){try{
 if(argc==4&&std::string(argv[1])=="--compare")return compare(argv[2],argv[3]);
 auto a=args(argc,argv);App x;x.init(a.software);{std::ofstream caps(a.prefix+".capabilities.txt");caps<<"adapter="<<x.props.deviceName<<"\ntimestamp_bits="<<x.timestampBits<<"\npipeline_statistics="<<x.pipelineStats<<"\n";
 uint32_t n=0;if(vkEnumerateDeviceExtensionProperties(x.gpu,nullptr,&n,nullptr)==VK_SUCCESS){std::vector<VkExtensionProperties> ex(n);if(vkEnumerateDeviceExtensionProperties(x.gpu,nullptr,&n,ex.data())==VK_SUCCESS){for(auto&e:ex)if(std::strstr(e.extensionName,"performance")||std::strstr(e.extensionName,"debug"))caps<<e.extensionName<<"\n";}}
 }
 auto v=scene(a);
 if(v.size()*sizeof(P)>x.props.limits.maxStorageBufferRange||uint64_t(a.c.count)*32>x.props.limits.maxStorageBufferRange&&a.mode=="compute")throw std::runtime_error("Storage buffer limit for this GPU");
 auto host=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
 auto cb=x.buffer(sizeof(C),VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,host,&a.c),stage=x.buffer(v.size()*sizeof(P),VK_BUFFER_USAGE_TRANSFER_SRC_BIT,host,v.data()),pos=x.buffer(stage.n,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
 auto rec=x.buffer(a.mode=="compute"?VkDeviceSize(a.c.count)*32:32,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
 v.clear();v.shrink_to_fit();
 auto usage=VK_IMAGE_USAGE_STORAGE_BIT|VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT;
 auto depth=x.image(a.c.width,a.c.height,VK_FORMAT_R32_UINT,usage,VK_IMAGE_ASPECT_COLOR_BIT),owner=x.image(a.c.width,a.c.height,VK_FORMAT_R32_UINT,usage,VK_IMAGE_ASPECT_COLOR_BIT),out=x.image(a.c.width,a.c.height,VK_FORMAT_R32_UINT,usage,VK_IMAGE_ASPECT_COLOR_BIT);
 auto zbuf=x.image(a.c.width,a.c.height,VK_FORMAT_D32_SFLOAT,VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT,VK_IMAGE_ASPECT_DEPTH_BIT);
 x.begin();VkBufferCopy bc{0,0,pos.n};vkCmdCopyBuffer(x.cmd,stage.b,pos.b,1,&bc);x.transition(depth);x.transition(owner);x.transition(out);x.transition(zbuf);x.barrier();x.submit();
 std::array<VkDescriptorType,8> types={VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,VK_DESCRIPTOR_TYPE_STORAGE_IMAGE};
 std::array<VkDescriptorSetLayoutBinding,8> bindings{};for(unsigned i=0;i<8;i++){bindings[i].binding=i;bindings[i].descriptorType=types[i];bindings[i].descriptorCount=1;bindings[i].stageFlags=VK_SHADER_STAGE_VERTEX_BIT|VK_SHADER_STAGE_FRAGMENT_BIT|VK_SHADER_STAGE_COMPUTE_BIT;}
 VkDescriptorSetLayoutCreateInfo sl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};sl.bindingCount=8;sl.pBindings=bindings.data();ck(vkCreateDescriptorSetLayout(x.d,&sl,nullptr,&x.sl),"set layout");
 VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};pl.setLayoutCount=1;pl.pSetLayouts=&x.sl;ck(vkCreatePipelineLayout(x.d,&pl,nullptr,&x.pl),"pipeline layout");
 VkDescriptorPoolSize sizes[]={{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,1},{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,2},{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,3},{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,2}};
 VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};dp.maxSets=1;dp.poolSizeCount=4;dp.pPoolSizes=sizes;ck(vkCreateDescriptorPool(x.d,&dp,nullptr,&x.dp),"pool");
 VkDescriptorSetAllocateInfo da{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};da.descriptorPool=x.dp;da.descriptorSetCount=1;da.pSetLayouts=&x.sl;ck(vkAllocateDescriptorSets(x.d,&da,&x.set),"set");
 VkDescriptorBufferInfo bi[]={{cb.b,0,cb.n},{pos.b,0,pos.n},{rec.b,0,rec.n}};VkDescriptorImageInfo ii[]={{VK_NULL_HANDLE,depth.v,VK_IMAGE_LAYOUT_GENERAL},{VK_NULL_HANDLE,owner.v,VK_IMAGE_LAYOUT_GENERAL},{VK_NULL_HANDLE,depth.v,VK_IMAGE_LAYOUT_GENERAL},{VK_NULL_HANDLE,owner.v,VK_IMAGE_LAYOUT_GENERAL},{VK_NULL_HANDLE,out.v,VK_IMAGE_LAYOUT_GENERAL}};
 std::array<VkWriteDescriptorSet,8> writes{};for(unsigned i=0;i<8;i++){auto&w=writes[i];w.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;w.dstSet=x.set;w.dstBinding=i;w.descriptorCount=1;w.descriptorType=types[i];if(i<3)w.pBufferInfo=&bi[i];else w.pImageInfo=&ii[i-3];}vkUpdateDescriptorSets(x.d,8,writes.data(),0,nullptr);
 auto dir=std::filesystem::absolute(argv[0]).parent_path();VkPipeline prep{},dep{},own{},shade{},raster{};
 if(a.mode=="compute"){prep=x.compute(dir,"Prepare");dep=x.compute(dir,"Depth");own=x.compute(dir,"Owner");}if(a.mode!="depth")shade=x.compute(dir,"Shade");
 if(a.mode!="compute"){
  bool color=a.mode=="raster";VkAttachmentDescription at[3]{};VkAttachmentReference cr[2]={{0,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL},{1,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}};VkAttachmentReference dr{color?2u:0u,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
  for(unsigned i=0;i<(color?3u:1u);i++){at[i].format=i==dr.attachment?VK_FORMAT_D32_SFLOAT:VK_FORMAT_R32_UINT;at[i].samples=VK_SAMPLE_COUNT_1_BIT;at[i].loadOp=VK_ATTACHMENT_LOAD_OP_LOAD;at[i].storeOp=VK_ATTACHMENT_STORE_OP_STORE;at[i].stencilLoadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE;at[i].stencilStoreOp=VK_ATTACHMENT_STORE_OP_DONT_CARE;at[i].initialLayout=at[i].finalLayout=VK_IMAGE_LAYOUT_GENERAL;}
  VkSubpassDescription sp{};sp.pipelineBindPoint=VK_PIPELINE_BIND_POINT_GRAPHICS;sp.colorAttachmentCount=color?2:0;sp.pColorAttachments=color?cr:nullptr;sp.pDepthStencilAttachment=&dr;
  VkSubpassDependency deps[2]={{VK_SUBPASS_EXTERNAL,0,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT|VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT|VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,VK_ACCESS_MEMORY_WRITE_BIT,VK_ACCESS_COLOR_ATTACHMENT_READ_BIT|VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT|VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT|VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,0},{0,VK_SUBPASS_EXTERNAL,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT|VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT|VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,VK_ACCESS_MEMORY_READ_BIT|VK_ACCESS_MEMORY_WRITE_BIT,0}};
  VkRenderPassCreateInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};rp.attachmentCount=color?3:1;rp.pAttachments=at;rp.subpassCount=1;rp.pSubpasses=&sp;rp.dependencyCount=2;rp.pDependencies=deps;ck(vkCreateRenderPass(x.d,&rp,nullptr,&x.rp),"render pass");
  VkImageView views[]={color?depth.v:zbuf.v,owner.v,zbuf.v};VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};fb.renderPass=x.rp;fb.attachmentCount=rp.attachmentCount;fb.pAttachments=views;fb.width=a.c.width;fb.height=a.c.height;fb.layers=1;ck(vkCreateFramebuffer(x.d,&fb,nullptr,&x.fb),"framebuffer");
  VkPipelineShaderStageCreateInfo sh[2]{};sh[0].sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;sh[0].stage=VK_SHADER_STAGE_VERTEX_BIT;sh[0].module=x.shader(dir,"VSMain");sh[0].pName="VSMain";if(color){sh[1].sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;sh[1].stage=VK_SHADER_STAGE_FRAGMENT_BIT;sh[1].module=x.shader(dir,"PSMain");sh[1].pName="PSMain";}
  VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};ia.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
  VkViewport vp{0,0,float(a.c.width),float(a.c.height),0,1};VkRect2D rect{{0,0},{a.c.width,a.c.height}};VkPipelineViewportStateCreateInfo vs{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};vs.viewportCount=vs.scissorCount=1;vs.pViewports=&vp;vs.pScissors=&rect;
  VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};rs.polygonMode=VK_POLYGON_MODE_FILL;rs.cullMode=VK_CULL_MODE_NONE;rs.frontFace=VK_FRONT_FACE_COUNTER_CLOCKWISE;rs.lineWidth=1;
  VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};ms.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
  VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};ds.depthTestEnable=ds.depthWriteEnable=VK_TRUE;ds.depthCompareOp=VK_COMPARE_OP_GREATER_OR_EQUAL;
  VkPipelineColorBlendAttachmentState ca[2]{};ca[0].colorWriteMask=ca[1].colorWriteMask=VK_COLOR_COMPONENT_R_BIT;VkPipelineColorBlendStateCreateInfo cbp{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};cbp.attachmentCount=color?2:0;cbp.pAttachments=color?ca:nullptr;
  VkGraphicsPipelineCreateInfo gp{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};gp.stageCount=color?2:1;gp.pStages=sh;gp.pVertexInputState=&vi;gp.pInputAssemblyState=&ia;gp.pViewportState=&vs;gp.pRasterizationState=&rs;gp.pMultisampleState=&ms;gp.pDepthStencilState=&ds;gp.pColorBlendState=&cbp;gp.layout=x.pl;gp.renderPass=x.rp;ck(vkCreateGraphicsPipelines(x.d,VK_NULL_HANDLE,1,&gp,nullptr,&raster),"graphics pipeline");x.pipes.push_back(raster);
 }
 VkQueryPoolCreateInfo tq{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};tq.queryType=VK_QUERY_TYPE_TIMESTAMP;tq.queryCount=7;ck(vkCreateQueryPool(x.d,&tq,nullptr,&x.ts),"timestamp pool");if(x.pipelineStats){tq.queryType=VK_QUERY_TYPE_PIPELINE_STATISTICS;tq.queryCount=1;tq.pipelineStatistics=VK_QUERY_PIPELINE_STATISTIC_INPUT_ASSEMBLY_PRIMITIVES_BIT|VK_QUERY_PIPELINE_STATISTIC_VERTEX_SHADER_INVOCATIONS_BIT|VK_QUERY_PIPELINE_STATISTIC_CLIPPING_PRIMITIVES_BIT|VK_QUERY_PIPELINE_STATISTIC_FRAGMENT_SHADER_INVOCATIONS_BIT|VK_QUERY_PIPELINE_STATISTIC_COMPUTE_SHADER_INVOCATIONS_BIT;ck(vkCreateQueryPool(x.d,&tq,nullptr,&x.stat),"statistics pool");}
 std::ofstream csv(a.prefix+".csv");if(!csv)throw std::runtime_error("csv");header(csv);
 for(unsigned f=0;f<a.frames+a.warmup;++f){
  x.begin();vkCmdResetQueryPool(x.cmd,x.ts,0,7);if(x.stat){vkCmdResetQueryPool(x.cmd,x.stat,0,1);vkCmdBeginQuery(x.cmd,x.stat,0,0);}x.stamp(0);x.mark("Clear");
  VkClearColorValue zero{};VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};if(a.mode!="depth"){vkCmdClearColorImage(x.cmd,depth.i,VK_IMAGE_LAYOUT_GENERAL,&zero,1,&range);vkCmdClearColorImage(x.cmd,owner.i,VK_IMAGE_LAYOUT_GENERAL,&zero,1,&range);}
  if(a.mode!="compute"){VkClearDepthStencilValue z{0,0};VkImageSubresourceRange zr{VK_IMAGE_ASPECT_DEPTH_BIT,0,1,0,1};vkCmdClearDepthStencilImage(x.cmd,zbuf.i,VK_IMAGE_LAYOUT_GENERAL,&z,1,&zr);}
  x.barrier();x.end();x.stamp(1);
  if(a.mode=="compute"){
   vkCmdBindDescriptorSets(x.cmd,VK_PIPELINE_BIND_POINT_COMPUTE,x.pl,0,1,&x.set,0,nullptr);
   x.mark("GENESIS projection/setup");x.dispatch(prep,groups(a.c.count));x.barrier();x.end();x.stamp(2);
   x.mark("GENESIS depth");x.dispatch(dep,groups(uint64_t(a.c.count)*a.c.lanes));x.barrier();x.end();x.stamp(3);
   x.mark("GENESIS owner");x.dispatch(own,groups(uint64_t(a.c.count)*a.c.lanes));x.barrier();x.end();x.stamp(4);x.stamp(5);
  }else{
   x.stamp(2);x.stamp(3);x.stamp(4);x.mark(a.mode=="depth"?"VK depth-only":"VK raster visibility");
   VkRenderPassBeginInfo r{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};r.renderPass=x.rp;r.framebuffer=x.fb;r.renderArea={{0,0},{a.c.width,a.c.height}};vkCmdBeginRenderPass(x.cmd,&r,VK_SUBPASS_CONTENTS_INLINE);vkCmdBindPipeline(x.cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,raster);vkCmdBindDescriptorSets(x.cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,x.pl,0,1,&x.set,0,nullptr);vkCmdDraw(x.cmd,a.c.count*3,1,0,0);vkCmdEndRenderPass(x.cmd);x.barrier();x.end();x.stamp(5);
  }
  if(a.mode!="depth"){x.mark("Common diagnostic shade");vkCmdBindPipeline(x.cmd,VK_PIPELINE_BIND_POINT_COMPUTE,shade);vkCmdBindDescriptorSets(x.cmd,VK_PIPELINE_BIND_POINT_COMPUTE,x.pl,0,1,&x.set,0,nullptr);vkCmdDispatch(x.cmd,(a.c.width+7)/8,(a.c.height+7)/8,1);x.barrier();x.end();}
  x.stamp(6);if(x.stat)vkCmdEndQuery(x.cmd,x.stat,0);x.submit();
  std::array<uint64_t,7> t{};ck(vkGetQueryPoolResults(x.d,x.ts,0,7,sizeof(t),t.data(),8,VK_QUERY_RESULT_64_BIT|VK_QUERY_RESULT_WAIT_BIT),"timestamps");
  auto mask=x.timestampBits>=64?~uint64_t(0):(uint64_t(1)<<x.timestampBits)-1;auto t0=t[0];for(auto& u:t)u=(u-t0)&mask;
  bool valid=std::is_sorted(t.begin(),t.end());std::array<double,7> ms;ms.fill(-1);if(valid){auto m=[&](unsigned i,unsigned j){return double(t[j]-t[i])*double(x.props.limits.timestampPeriod)/1e6;};ms[0]=m(0,6);ms[6]=m(0,1);if(a.mode=="compute"){ms[1]=m(1,2);ms[2]=m(2,3);ms[3]=m(3,4);}else ms[5]=m(4,5);if(a.mode!="depth")ms[4]=m(5,6);}
  std::array<uint64_t,5> st{};if(x.stat)ck(vkGetQueryPoolResults(x.d,x.stat,0,1,sizeof(st),st.data(),sizeof(st),VK_QUERY_RESULT_64_BIT|VK_QUERY_RESULT_WAIT_BIT),"statistics");
  if(f>=a.warmup)row(csv,"Vulkan",x.props.deviceName,a,f-a.warmup,ms,st,x.pipelineStats,valid);
 }
 if(a.mode!="depth"){
  auto rb=x.buffer(VkDeviceSize(a.c.width)*a.c.height*4,VK_BUFFER_USAGE_TRANSFER_DST_BIT,host);
  x.begin();x.barrier();VkBufferImageCopy copy{};copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};copy.imageExtent={a.c.width,a.c.height,1};vkCmdCopyImageToBuffer(x.cmd,owner.i,VK_IMAGE_LAYOUT_GENERAL,rb.b,1,&copy);x.barrier();x.submit();
  void*p;ck(vkMapMemory(x.d,rb.m,0,rb.n,0,&p),"readback");std::ofstream raw(a.prefix+".owner.bin",std::ios::binary);raw.write((const char*)p,rb.n);uint64_t vis=0;for(size_t i=0;i<rb.n/4;++i){auto id=((const uint32_t*)p)[i];if(id>a.c.count)throw std::runtime_error("Owner out of range");vis+=id!=0;}vkUnmapMemory(x.d,rb.m);if(!vis)throw std::runtime_error("Empty visibility");std::cout<<"Visible pixels: "<<vis<<"\n";
 }
 std::cout<<"Completed "<<x.props.deviceName<<"\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}}
