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

}  // namespace palladion::gpu::detail
