// A minimal raw Vulkan harness for H1 (spike code): one device, one queue, buffers, a graphics pipeline with
// ordered pixel interlock and no attachments, compute pipelines, one descriptor set of storage buffers,
// timestamps.
#pragma once
#include <vulkan/vulkan.h>

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace tier0n::h1::vk {

#define H1_VK(x)                                                                                  \
  do {                                                                                            \
    VkResult r_ = (x);                                                                            \
    if (r_ != VK_SUCCESS) throw std::runtime_error(std::string(#x) + " failed: " + std::to_string(int(r_))); \
  } while (0)

struct Buffer {
  VkBuffer buf = VK_NULL_HANDLE;
  VkDeviceMemory mem = VK_NULL_HANDLE;
  void* map = nullptr;
  VkDeviceSize size = 0;
};

struct Context {
  VkInstance instance = VK_NULL_HANDLE;
  VkPhysicalDevice phys = VK_NULL_HANDLE;
  VkDevice dev = VK_NULL_HANDLE;
  VkQueue queue = VK_NULL_HANDLE;
  uint32_t qfam = 0;
  VkCommandPool pool = VK_NULL_HANDLE;
  VkPhysicalDeviceMemoryProperties memprops{};
  VkPhysicalDeviceProperties props{};
  std::string adapter, driver;
  bool validation = false;

  void init(bool validation);
  void destroy();
  enum Kind { Device, Upload, Readback };
  Buffer buffer(VkDeviceSize size, VkBufferUsageFlags usage, Kind kind);
  void free(Buffer& b);
  uint32_t memtype(uint32_t bits, VkMemoryPropertyFlags want) const;
  VkShaderModule shader(const uint32_t* code, size_t bytes);
};

}  // namespace tier0n::h1::vk
