// Vulkan 1.3 -> 1.1 (Android).  Dipasang paksa (-include) ke semua file renderer.
#pragma once
#include <vulkan/vulkan.h>

VkResult uc11_CreateImage(VkDevice, const VkImageCreateInfo*, const VkAllocationCallbacks*, VkImage*);
void uc11_DestroyImage(VkDevice, VkImage, const VkAllocationCallbacks*);
VkResult uc11_CreateImageView(VkDevice, const VkImageViewCreateInfo*, const VkAllocationCallbacks*, VkImageView*);
void uc11_DestroyImageView(VkDevice, VkImageView, const VkAllocationCallbacks*);
void uc11_DestroyDevice(VkDevice, const VkAllocationCallbacks*);
VkResult uc11_CreateGraphicsPipelines(VkDevice, VkPipelineCache, uint32_t, const VkGraphicsPipelineCreateInfo*, const VkAllocationCallbacks*, VkPipeline*);
void uc11_CmdBeginRendering(VkCommandBuffer, const VkRenderingInfo*);
void uc11_CmdEndRendering(VkCommandBuffer);
void uc11_CmdPipelineBarrier2(VkCommandBuffer, const VkDependencyInfo*);
VkResult uc11_QueueSubmit2(VkQueue, uint32_t, const VkSubmitInfo2*, VkFence);
void uc11_CmdWriteTimestamp2(VkCommandBuffer, VkPipelineStageFlags2, VkQueryPool, uint32_t);

// Tanpa VK_EXT_extended_dynamic_state: cull dan depth sudah dipanggang ke pipeline.
inline void uc11_CmdSetCullMode(VkCommandBuffer, VkCullModeFlags) {}
inline void uc11_CmdSetDepthTestEnable(VkCommandBuffer, VkBool32) {}
inline void uc11_CmdSetDepthWriteEnable(VkCommandBuffer, VkBool32) {}
inline void uc11_CmdSetDepthCompareOp(VkCommandBuffer, VkCompareOp) {}

#ifndef UC_VK11_IMPL
#define vkCmdSetCullMode uc11_CmdSetCullMode
#define vkCmdSetDepthTestEnable uc11_CmdSetDepthTestEnable
#define vkCmdSetDepthWriteEnable uc11_CmdSetDepthWriteEnable
#define vkCmdSetDepthCompareOp uc11_CmdSetDepthCompareOp
#define vkCreateImage uc11_CreateImage
#define vkDestroyImage uc11_DestroyImage
#define vkCreateImageView uc11_CreateImageView
#define vkDestroyImageView uc11_DestroyImageView
#define vkDestroyDevice uc11_DestroyDevice
#define vkCreateGraphicsPipelines uc11_CreateGraphicsPipelines
#define vkCmdBeginRendering uc11_CmdBeginRendering
#define vkCmdEndRendering uc11_CmdEndRendering
#define vkCmdPipelineBarrier2 uc11_CmdPipelineBarrier2
#define vkQueueSubmit2 uc11_QueueSubmit2
#define vkCmdWriteTimestamp2 uc11_CmdWriteTimestamp2
#endif
