#include "vk.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace tier0n::h1::vk {

void Context::init(bool want_validation) {
  VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
  app.pApplicationName = "h1vk";
  app.apiVersion = VK_API_VERSION_1_3;
  std::vector<const char*> layers;
  if (want_validation) {
    uint32_t n = 0;
    vkEnumerateInstanceLayerProperties(&n, nullptr);
    std::vector<VkLayerProperties> lp(n);
    vkEnumerateInstanceLayerProperties(&n, lp.data());
    for (auto& l : lp)
      if (!std::strcmp(l.layerName, "VK_LAYER_KHRONOS_validation")) layers.push_back("VK_LAYER_KHRONOS_validation");
    validation = !layers.empty();
  }
  VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
  ici.pApplicationInfo = &app;
  ici.enabledLayerCount = uint32_t(layers.size());
  ici.ppEnabledLayerNames = layers.data();
  H1_VK(vkCreateInstance(&ici, nullptr, &instance));
  uint32_t n = 0;
  vkEnumeratePhysicalDevices(instance, &n, nullptr);
  if (!n) throw std::runtime_error("no Vulkan device");
  std::vector<VkPhysicalDevice> pds(n);
  vkEnumeratePhysicalDevices(instance, &n, pds.data());
  phys = pds[0];
  for (auto pd : pds) {
    VkPhysicalDeviceProperties p;
    vkGetPhysicalDeviceProperties(pd, &p);
    if (p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) {
      phys = pd;
      break;
    }
  }
  vkGetPhysicalDeviceProperties(phys, &props);
  vkGetPhysicalDeviceMemoryProperties(phys, &memprops);
  adapter = props.deviceName;
  {
    VkPhysicalDeviceDriverProperties dp{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
    VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    p2.pNext = &dp;
    vkGetPhysicalDeviceProperties2(phys, &p2);
    driver = dp.driverInfo;
  }
  uint32_t nq = 0;
  vkGetPhysicalDeviceQueueFamilyProperties(phys, &nq, nullptr);
  std::vector<VkQueueFamilyProperties> qf(nq);
  vkGetPhysicalDeviceQueueFamilyProperties(phys, &nq, qf.data());
  qfam = ~0u;
  for (uint32_t i = 0; i < nq; ++i)
    if ((qf[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && (qf[i].queueFlags & VK_QUEUE_COMPUTE_BIT) && qf[i].timestampValidBits) {
      qfam = i;
      break;
    }
  if (qfam == ~0u) throw std::runtime_error("no graphics+compute queue with timestamps");
  // features
  VkPhysicalDeviceFragmentShaderInterlockFeaturesEXT il{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADER_INTERLOCK_FEATURES_EXT};
  VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
  f13.pNext = &il;
  VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
  f2.pNext = &f13;
  vkGetPhysicalDeviceFeatures2(phys, &f2);
  if (!il.fragmentShaderPixelInterlock) throw std::runtime_error("no fragmentShaderPixelInterlock");
  if (!f2.features.shaderFloat64) throw std::runtime_error("no shaderFloat64");
  if (!f2.features.fragmentStoresAndAtomics) throw std::runtime_error("no fragmentStoresAndAtomics");
  if (!f13.dynamicRendering) throw std::runtime_error("no dynamicRendering");
  VkPhysicalDeviceFragmentShaderInterlockFeaturesEXT ile{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADER_INTERLOCK_FEATURES_EXT};
  ile.fragmentShaderPixelInterlock = VK_TRUE;
  VkPhysicalDeviceVulkan13Features f13e{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
  f13e.dynamicRendering = VK_TRUE;
  f13e.synchronization2 = f13.synchronization2;
  f13e.pNext = &ile;
  VkPhysicalDeviceFeatures2 fe{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
  fe.pNext = &f13e;
  fe.features.shaderFloat64 = VK_TRUE;
  fe.features.fragmentStoresAndAtomics = VK_TRUE;
  fe.features.shaderInt64 = f2.features.shaderInt64;
  const char* exts[] = {VK_EXT_FRAGMENT_SHADER_INTERLOCK_EXTENSION_NAME};
  float prio = 1.f;
  VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
  qci.queueFamilyIndex = qfam;
  qci.queueCount = 1;
  qci.pQueuePriorities = &prio;
  VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
  dci.pNext = &fe;
  dci.queueCreateInfoCount = 1;
  dci.pQueueCreateInfos = &qci;
  dci.enabledExtensionCount = 1;
  dci.ppEnabledExtensionNames = exts;
  H1_VK(vkCreateDevice(phys, &dci, nullptr, &dev));
  vkGetDeviceQueue(dev, qfam, 0, &queue);
  VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
  pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  pci.queueFamilyIndex = qfam;
  H1_VK(vkCreateCommandPool(dev, &pci, nullptr, &pool));
}

void Context::destroy() {
  if (dev) {
    vkDeviceWaitIdle(dev);
    vkDestroyCommandPool(dev, pool, nullptr);
    vkDestroyDevice(dev, nullptr);
  }
  if (instance) vkDestroyInstance(instance, nullptr);
  dev = VK_NULL_HANDLE;
  instance = VK_NULL_HANDLE;
}

uint32_t Context::memtype(uint32_t bits, VkMemoryPropertyFlags want) const {
  for (uint32_t i = 0; i < memprops.memoryTypeCount; ++i)
    if ((bits & (1u << i)) && (memprops.memoryTypes[i].propertyFlags & want) == want) return i;
  throw std::runtime_error("no memory type");
}

Buffer Context::buffer(VkDeviceSize size, VkBufferUsageFlags usage, Kind kind) {
  const bool host = kind != Device;
  Buffer b;
  b.size = size < 256 ? 256 : size;
  VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
  bci.size = b.size;
  bci.usage = usage;
  H1_VK(vkCreateBuffer(dev, &bci, nullptr, &b.buf));
  VkMemoryRequirements mr;
  vkGetBufferMemoryRequirements(dev, b.buf, &mr);
  VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  mai.allocationSize = mr.size;
  const VkMemoryPropertyFlags hc = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
  if (kind == Device) mai.memoryTypeIndex = memtype(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  else if (kind == Readback) {
    try {
      mai.memoryTypeIndex = memtype(mr.memoryTypeBits, hc | VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
    } catch (const std::exception&) {
      mai.memoryTypeIndex = memtype(mr.memoryTypeBits, hc);
    }
  } else {  // upload: host memory the CPU writes (write-combined where offered), not device-local
    mai.memoryTypeIndex = ~0u;
    for (uint32_t i = 0; i < memprops.memoryTypeCount; ++i) {
      VkMemoryPropertyFlags f = memprops.memoryTypes[i].propertyFlags;
      if ((mr.memoryTypeBits & (1u << i)) && (f & hc) == hc && !(f & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) {
        mai.memoryTypeIndex = i;
        break;
      }
    }
    if (mai.memoryTypeIndex == ~0u) mai.memoryTypeIndex = memtype(mr.memoryTypeBits, hc);
  }
  H1_VK(vkAllocateMemory(dev, &mai, nullptr, &b.mem));
  H1_VK(vkBindBufferMemory(dev, b.buf, b.mem, 0));
  if (host) H1_VK(vkMapMemory(dev, b.mem, 0, VK_WHOLE_SIZE, 0, &b.map));
  return b;
}

void Context::free(Buffer& b) {
  if (b.buf) {
    vkDestroyBuffer(dev, b.buf, nullptr);
    vkFreeMemory(dev, b.mem, nullptr);
  }
  b = Buffer{};
}

VkShaderModule Context::shader(const uint32_t* code, size_t bytes) {
  VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
  ci.codeSize = bytes;
  ci.pCode = code;
  VkShaderModule m;
  H1_VK(vkCreateShaderModule(dev, &ci, nullptr, &m));
  return m;
}

}  // namespace tier0n::h1::vk
