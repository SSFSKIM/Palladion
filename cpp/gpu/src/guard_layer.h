// What DeviceOptions::guard asks of the Vulkan validation layer, decided before an instance is made. The guard is the
// layer's to do, and a layer that does not know a setting ignores it: the device would open, check nothing and look clean.
#pragma once

#include <cstdint>
#include <string>

namespace palladion::gpu::detail {

constexpr uint32_t layerVersion(uint32_t major, uint32_t minor, uint32_t patch) { return major << 22 | minor << 12 | patch; }
// The oldest layer the guard's cases have passed on (Guard.*), which is deps.lock's.
constexpr uint32_t kGuardLayer = layerVersion(1, 4, 363);

// Why the guard cannot be had from this layer (`version`: VkLayerProperties::specVersion), or empty.
inline std::string guardLayerRefusal(uint32_t version, bool takesSettings, bool reports) {
    const auto text = [](uint32_t v) {
        return std::to_string(v >> 22 & 0x7F) + "." + std::to_string(v >> 12 & 0x3FF) + "." + std::to_string(v & 0xFFF);
    };
    const std::string head = "DeviceOptions::guard: the Khronos validation layer found is " + text(version);
    if (version < kGuardLayer) return head + ", and the guard needs " + text(kGuardLayer) + " or later";
    if (!takesSettings) return head + " and takes no settings (VK_EXT_layer_settings), which turn the guard's checks on";
    if (!reports) return head + " and the instance has no VK_EXT_debug_utils, by which its reports arrive";
    return {};
}

// The files the guard needs the process to be allowed. The layer makes 512 fences for a device at its first submission,
// each an open file on a GPU driver, and where it cannot it crashes. So a device open counts them for every guarded device
// alive (`devices`, itself among them), whether or not their fences are among the files already open, and leaves room
// for what the devices and the process open beside them.
constexpr uint64_t kGuardFences = 512, kGuardSpareFiles = 256;
constexpr uint64_t guardFiles(uint64_t open, uint64_t devices) { return open + devices * kGuardFences + kGuardSpareFiles; }

// What becomes of the process's limit on open files: raised to `need` where the hard limit lets it, never lowered.
struct FileLimit {
    uint64_t soft = 0;
    std::string refusal;  // not empty: the hard limit cannot hold it
};
inline FileLimit guardFileLimit(uint64_t need, uint64_t soft, uint64_t hard) {
    if (need <= soft) return {soft, {}};
    if (need <= hard) return {need, {}};
    return {soft, "DeviceOptions::guard: the validation layer's fences need the process to be allowed " +
                      std::to_string(need) + " open files, and its hard limit (RLIMIT_NOFILE) is " + std::to_string(hard)};
}

}  // namespace palladion::gpu::detail
