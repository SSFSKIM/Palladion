// The native seam of the Vulkan backend (C1 FD7): what a pass written against Vulkan itself needs from the RHI.
// A pass reaches it through CommandEncoder::beginNativePass and nothing else.
//
// A native pass records on its encoder's own command buffer, between interface passes, after the barrier its
// declaration (NativePassDesc) derived; the backend's barriers after it wait for every stage it declared. It creates
// its own pipelines and pass-local objects with Vulkan and reaches what it shares with the rest of the renderer
// through RHI objects, whose Vulkan handles it gets here. Rules:
//  * a declared texture stays in the layout imageLayout() gives for the whole pass (layouts are the backend's);
//  * ordering between its own commands is its own business;
//  * what it creates and the GPU uses is destroyed only after that use (releaseLater).
// Errors it detects count towards Device::errorCount (reportError).
#pragma once
#include <vulkan/vulkan.h>

#include <functional>

#include "palladion/rhi/rhi.h"

namespace palladion::rhi::vulkan {

VkInstance instance(Device&);
VkPhysicalDevice physicalDevice(Device&);
VkDevice device(Device&);
uint32_t queueFamily(Device&);       // of the queue native passes run on
VkPipelineCache pipelineCache(Device&);  // the device's (DeviceOptions::pipelineCache), or VK_NULL_HANDLE

VkImage image(Texture*);                         // the root texture's image (a view shares it)
VkImageView imageView(Texture*);                 // the texture's or the view's
VkImageSubresourceRange subresources(Texture*);  // the texture's or the view's mips and layers
// The layout a declared texture is in inside the open native pass.
VkImageLayout imageLayout(Texture*);
VkBuffer buffer(Buffer*);
VkDescriptorSet descriptorSet(BindGroup*);
VkDescriptorSetLayout descriptorSetLayout(BindGroupLayout*);
VkShaderModule shaderModule(ShaderModule*);

// The open native pass's command buffer (VK_NULL_HANDLE once it has ended).
VkCommandBuffer commandBuffer(NativePass*);

// Runs `destroy` once every submission made so far has completed.
void releaseLater(Device&, std::function<void()> destroy);
// Counts an error towards Device::errorCount.
void reportError(Device&, const char* message);

}  // namespace palladion::rhi::vulkan
