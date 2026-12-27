// One Vulkan pipeline as the last device that made it left it: a VkPipelineCache of its own, from and into a file of its
// own (src/cache_file.h: whole, by its digest, or none). Any number of devices and processes keep theirs in one folder
// beside each other, and nothing is written but what is new. This layer's and cpp/rhi's.
//
// NVIDIA's driver packs what it gives. Once some 30 MB of pipelines have come out of a process it packs with a dictionary that it
// drew from them, up to 2 MB, which it puts into each one's data from then on. It holds one dictionary in a process, the first that it
// draws or is given: a pipeline packed by another it accepts without a word, doesn't find, and compiles again. So the devices of
// a folder share one: the first to be drawn is kept beside the pipelines (dictionary.seed), each process gives it to its driver before
// all else, and a pipeline packed by another is neither written nor offered. A file has the dictionary's 2 MB by reference to that one.
#pragma once
#include <vulkan/vulkan.h>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace palladion::gpu {

// This device and driver's folder under `under`, made here. Without it nothing is kept, and each file says so by itself.
std::string keptFolder(const std::string& under, const VkPhysicalDeviceProperties& props);

class KeptPipeline {
public:
    // `folder`: as keptFolder gave it. Empty: nothing is kept, and the pipeline is made with `otherwise`.
    // `code`: the SPIR-V, or a digest of it. `what`: all else that the pipeline is made from. A driver looks for the
    // pipeline by itself in the data it is given, so two that shared a name would only miss each other's.
    KeptPipeline(VkDevice dev, const std::string& folder, std::span<const uint8_t> code, const std::string& what,
                 VkPipelineCache otherwise = VK_NULL_HANDLE);
    ~KeptPipeline();
    KeptPipeline(const KeptPipeline&) = delete;
    KeptPipeline& operator=(const KeptPipeline&) = delete;

    VkPipelineCache cache() const { return cache_; }  // to make the pipeline with
    // The pipeline is there: writes what the driver has of it now, or marks the file as used where that is what it had.
    void made() const;

    size_t offered() const { return found_.size(); }  // the bytes that the driver was given
    size_t held() const { return held_; }             // what its cache had of them
    bool refused() const;                             // it was given some and took none

private:
    VkDevice dev_;
    VkPipelineCache cache_;
    std::string folder_, path_;
    std::vector<char> found_;
    size_t held_ = 0;
};

}  // namespace palladion::gpu
