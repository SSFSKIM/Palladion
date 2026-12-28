#include "palladion/gpu/kept_pipeline.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <system_error>

#include "cache_file.h"

namespace palladion::gpu {

std::string keptFolder(const std::string& under, const VkPhysicalDeviceProperties& props) {
    char uuid[2 * VK_UUID_SIZE + 1];
    for (int i = 0; i < VK_UUID_SIZE; ++i) std::snprintf(uuid + 2 * i, 3, "%02x", props.pipelineCacheUUID[i]);
    std::string dir = under + "/vulkan-" + std::to_string(props.vendorID) + "-" + std::to_string(props.deviceID) + "-" + uuid;
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

KeptPipeline::KeptPipeline(VkDevice dev, const std::string& folder, std::span<const uint8_t> code, const std::string& what,
                           VkPipelineCache otherwise)
    : dev_(dev), cache_(otherwise) {
    if (folder.empty()) return;
    path_ = folder + "/" + detail::cacheNameOf(code, what) + ".bin";
    found_ = detail::readCacheFile(path_);
    VkPipelineCacheCreateInfo pci{};
    pci.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;
    pci.initialDataSize = found_.size(), pci.pInitialData = found_.empty() ? nullptr : found_.data();
    if (vkCreatePipelineCache(dev_, &pci, nullptr, &cache_) != VK_SUCCESS) {
        pci.initialDataSize = 0, pci.pInitialData = nullptr;  // a stale or foreign file: start empty
        if (vkCreatePipelineCache(dev_, &pci, nullptr, &cache_) != VK_SUCCESS) cache_ = VK_NULL_HANDLE;
    }
    if (cache_ && !found_.empty()) vkGetPipelineCacheData(dev_, cache_, &held_, nullptr);
}

KeptPipeline::~KeptPipeline() {
    if (!path_.empty()) vkDestroyPipelineCache(dev_, cache_, nullptr);
}

// A driver may succeed on data it finds incompatible and start empty all the same: then it holds its header alone.
bool KeptPipeline::refused() const { return !found_.empty() && held_ <= sizeof(VkPipelineCacheHeaderVersionOne); }

void KeptPipeline::made() const {
    size_t size = 0;
    if (path_.empty() || !cache_ || vkGetPipelineCacheData(dev_, cache_, &size, nullptr) != VK_SUCCESS ||
        size <= sizeof(VkPipelineCacheHeaderVersionOne))
        return;
    std::vector<char> data(size);
    if (vkGetPipelineCacheData(dev_, cache_, &size, data.data()) != VK_SUCCESS) return;
    data.resize(size);
    if (data != found_) {
        detail::writeCacheFile(path_, data);
        return;
    }
    std::error_code ec;
    const auto now = std::filesystem::file_time_type::clock::now();
    if (now - std::filesystem::last_write_time(path_, ec) > std::chrono::hours(1) && !ec)
        std::filesystem::last_write_time(path_, now, ec);
}

}  // namespace palladion::gpu
