#pragma once
#include <vulkan/vulkan.h>
#include <cstdint>
#include "compute_contract.h"
namespace m3d::vkcompute {
// Caller owns resources, descriptor writes, pipeline specialization and queue lifetime.
// All buffers must be on the same queue family; input copies precede this call.
inline bool recordTrace(VkCommandBuffer cmd,VkPipeline pipeline,VkPipelineLayout layout,VkDescriptorSet set,VkBuffer hits,VkDeviceSize hitBytes,const Params& p,uint32_t groupSize,const VkPhysicalDeviceLimits& limits){
 if(!cmd||!pipeline||!layout||!set||!hits||!p.rayCount||!groupSize||hitBytes<VkDeviceSize(p.rayCount)*sizeof(Hit))return false;
 if(groupSize>limits.maxComputeWorkGroupSize[0]||groupSize>limits.maxComputeWorkGroupInvocations)return false;
 uint64_t groups=(uint64_t(p.rayCount)+groupSize-1)/groupSize;
 if(groups>limits.maxComputeWorkGroupCount[0])return false;
 VkMemoryBarrier input{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
 input.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT|VK_ACCESS_HOST_WRITE_BIT|VK_ACCESS_SHADER_WRITE_BIT;
 input.dstAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT;
 vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT|VK_PIPELINE_STAGE_HOST_BIT|VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,1,&input,0,nullptr,0,nullptr);
 vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline);
 vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,layout,0,1,&set,0,nullptr);
 vkCmdPushConstants(cmd,layout,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(Params),&p);
 vkCmdDispatch(cmd,uint32_t(groups),1,1);
 VkBufferMemoryBarrier output{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
 output.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;
 output.dstAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_TRANSFER_READ_BIT|VK_ACCESS_HOST_READ_BIT;
 output.srcQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;output.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
 output.buffer=hits;output.offset=0;output.size=hitBytes;
 vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_TRANSFER_BIT|VK_PIPELINE_STAGE_HOST_BIT,0,0,nullptr,1,&output,0,nullptr);
 return true;
}
} // Wait for fence before CPU reads; invalidate noncoherent mapped memory.
