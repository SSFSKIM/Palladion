// The interface's free functions: names, device classes, reservations (device_class.h, gpu.h).
#include "palladion/gpu/device_class.h"
#include "palladion/gpu/gpu.h"

#include "backends.h"
#include "core.h"
#include "lives.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace palladion::gpu {

const char* className(DeviceClass c) {
    switch (c) {
        case DeviceClass::AppleTile: return "apple_tile";
        case DeviceClass::VulkanCore: return "vulkan_core";
    }
    return "unknown";
}

std::optional<DeviceClass> classNamed(const std::string& name) {
    if (name == "apple_tile") return DeviceClass::AppleTile;
    if (name == "vulkan_core") return DeviceClass::VulkanCore;
    return std::nullopt;
}

const char* backendName(Backend b) {
    switch (b) {
        case Backend::Metal: return "metal";
        case Backend::Vulkan: return "vulkan";
    }
    return "unknown";
}

std::string DeviceFacts::fingerprint() const { return std::string(backendName(backend)) + "|" + adapter + "|" + driver; }

std::optional<DeviceClass> classOf(const DeviceFacts& f) {
    if (f.backend == Backend::Metal) {
        if (f.appleGpu && f.appleFamily >= 7) return DeviceClass::AppleTile;
        return std::nullopt;
    }
    constexpr uint32_t kVulkan13 = (1u << 22) | (3u << 12);  // VK_MAKE_API_VERSION(0, 1, 3, 0), vulkan_core.h
    if (f.apiVersion >= kVulkan13 && f.requiredFeatures) return DeviceClass::VulkanCore;
    return std::nullopt;
}

const char* mutationName(Mutation m) {
    switch (m) {
        case Mutation::None: return "none";
        case Mutation::InList: return "in-list";
        case Mutation::EarlierList: return "earlier-list";
        case Mutation::Product: return "product";
        case Mutation::Carried: return "carried";
        case Mutation::Upload: return "upload";
        case Mutation::TransferWait: return "transfer-wait";
        case Mutation::QueueMemory: return "queue-memory";
        case Mutation::SharedMemory: return "shared-memory";
        case Mutation::CompletionAsVisibility: return "completion-as-visibility";
    }
    return "unknown";
}

const char* outcomeName(Outcome o) {
    switch (o) {
        case Outcome::Completed: return "completed";
        case Outcome::Failed: return "failed";
        case Outcome::Invalidated: return "invalidated";
    }
    return "unknown";
}

const char* incidentScopeName(IncidentScope s) {
    switch (s) {
        case IncidentScope::Recording: return "recording";
        case IncidentScope::Submission: return "submission";
        case IncidentScope::Unscoped: return "unscoped";
    }
    return "unknown";
}

const char* incidentSourceName(IncidentSource s) {
    switch (s) {
        case IncidentSource::Interface: return "interface";
        case IncidentSource::Validation: return "validation";
        case IncidentSource::Backend: return "backend";
        case IncidentSource::Device: return "device";
        case IncidentSource::Injected: return "injected";
    }
    return "unknown";
}

const char* incidentDomainName(IncidentDomain d) {
    switch (d) {
        case IncidentDomain::Layer: return "layer";
        case IncidentDomain::Validation: return "validation";
        case IncidentDomain::Vulkan: return "VkResult";
        case IncidentDomain::MetalCommandQueue: return "MTL4CommandQueueErrorDomain";
        case IncidentDomain::MetalCommandBuffer: return "MTLCommandBufferErrorDomain";
        case IncidentDomain::MetalOther: return "metal (another domain)";
    }
    return "unknown";
}

const char* layerRuleName(LayerRule r) {
    switch (r) {
        case LayerRule::Record: return "Record";
        case LayerRule::Pass: return "Pass";
        case LayerRule::Bump: return "Bump";
        case LayerRule::ListEnd: return "ListEnd";
        case LayerRule::Submit: return "Submit";
        case LayerRule::Pipeline: return "Pipeline";
        case LayerRule::Reclaim: return "Reclaim";
        case LayerRule::BackendRefused: return "BackendRefused";
        case LayerRule::FeedbackLate: return "FeedbackLate";
        case LayerRule::TurnLost: return "TurnLost";
        case LayerRule::TimestampsUnwritten: return "TimestampsUnwritten";
        case LayerRule::Injected: return "Injected";
    }
    return "unknown";
}

uint64_t textureBytes(const TextureDesc& t) {
    uint64_t texel = 4;
    switch (t.format) {
        case Format::Undefined: texel = 0; break;
        case Format::R8Unorm: texel = 1; break;
        case Format::RG8Unorm:
        case Format::R16Unorm:
        case Format::R16Float: texel = 2; break;
        case Format::RG16Unorm:
        case Format::RG16Float:
        case Format::RGBA8Unorm:
        case Format::RGBA8UnormSrgb:
        case Format::BGRA8Unorm:
        case Format::R32Uint:
        case Format::R32Float:
        case Format::Depth32Float: texel = 4; break;
        case Format::RGBA16Float:
        case Format::RG32Uint:
        case Format::RG32Float: texel = 8; break;
        case Format::RGBA32Uint:
        case Format::RGBA32Float: texel = 16; break;
    }
    uint64_t bytes = 0, w = t.width, h = t.height;
    for (uint32_t l = 0; l < std::max(1u, t.levels); ++l) {
        bytes += w * h * texel;
        w = std::max<uint64_t>(1, w / 2), h = std::max<uint64_t>(1, h / 2);
    }
    return bytes * std::max(1u, t.layers) * std::max(1u, t.samples);
}

const char* detail::formatName(Format f) {
    switch (f) {
        case Format::Undefined: return "Undefined";
        case Format::R8Unorm: return "R8Unorm";
        case Format::RG8Unorm: return "RG8Unorm";
        case Format::RGBA8Unorm: return "RGBA8Unorm";
        case Format::RGBA8UnormSrgb: return "RGBA8UnormSrgb";
        case Format::BGRA8Unorm: return "BGRA8Unorm";
        case Format::R16Unorm: return "R16Unorm";
        case Format::RG16Unorm: return "RG16Unorm";
        case Format::R16Float: return "R16Float";
        case Format::RG16Float: return "RG16Float";
        case Format::RGBA16Float: return "RGBA16Float";
        case Format::R32Uint: return "R32Uint";
        case Format::RG32Uint: return "RG32Uint";
        case Format::RGBA32Uint: return "RGBA32Uint";
        case Format::R32Float: return "R32Float";
        case Format::RG32Float: return "RG32Float";
        case Format::RGBA32Float: return "RGBA32Float";
        case Format::Depth32Float: return "Depth32Float";
    }
    return "an unknown format";
}

namespace {
// "colour target, sampled", "depth target, transient", ...: the use bits, named.
std::string useName(uint32_t usage) {
    static const std::pair<uint32_t, const char*> kNames[] = {
        {kTexColorTarget, "colour target"}, {kTexDepthTarget, "depth target"}, {kTexSampled, "sampled"},
        {kTexStorage, "storage"},           {kTexCopySrc, "copy source"},      {kTexCopyDst, "copy destination"},
        {kTexTransient, "transient"}};
    std::string s;
    uint32_t named = 0;
    for (auto [bit, name] : kNames)
        if (usage & bit) s += (s.empty() ? "" : ", ") + std::string(name), named |= bit;
    if (usage & ~named) s += (s.empty() ? "" : ", ") + std::string("unknown use bits");
    return s.empty() ? "no use" : s;
}
}  // namespace

std::string msaaRefusal(const DeviceFacts& f, const TextureDesc& d) {
    if (d.samples <= 1) return {};
    const std::string asked = "a " + std::to_string(d.samples) + "x " + detail::formatName(d.format) + " texture used as " +
                              useName(d.usage);
    const uint32_t* mask = nullptr;
    const char* fact = nullptr;
    const uint32_t sampledColor = kTexColorTarget | kTexSampled, sampledDepth = kTexDepthTarget | kTexSampled;
    if (d.format == Format::Depth32Float && (d.usage == kTexDepthTarget || d.usage == (kTexDepthTarget | kTexTransient)))
        mask = &f.msaa.targetDepth32Float, fact = "targetDepth32Float";
    else if (d.format == Format::Depth32Float && d.usage == sampledDepth)
        mask = &f.msaa.sampledTargetDepth32Float, fact = "sampledTargetDepth32Float";
    else if (d.format == Format::RGBA16Float && d.usage == sampledColor)
        mask = &f.msaa.sampledTargetRGBA16Float, fact = "sampledTargetRGBA16Float";
    else if (d.format == Format::R32Uint && d.usage == sampledColor)
        mask = &f.msaa.sampledTargetR32Uint, fact = "sampledTargetR32Uint";
    else if (d.format == Format::RGBA32Uint && d.usage == (kTexColorTarget | kTexTransient))
        mask = &f.msaa.transientTargetRGBA32Uint, fact = "transientTargetRGBA32Uint";
    if (!mask) return asked + ": no fact of DeviceFacts::msaa states it";
    // Each fact states one level of one layer (Vulkan forbids a multisampled mip chain; no fact queried an array).
    if (std::max(1u, d.levels) > 1 || std::max(1u, d.layers) > 1)
        return asked + ", of " + std::to_string(std::max(1u, d.levels)) + " levels and " +
               std::to_string(std::max(1u, d.layers)) + " layers: DeviceFacts::msaa." + fact +
               " states one level of one layer";
    // Bit n is 2^n samples, so a power of two is its own bit; any other count is in no mask.
    if ((d.samples & (d.samples - 1)) == 0 && (*mask & d.samples)) return {};
    return asked + ": DeviceFacts::msaa." + fact + " lacks " + std::to_string(d.samples) + "x";
}

std::string tileRefusal(const DeviceFacts& f, const PassGraph& g, uint32_t pass) {
    const PassDecl& p = g.passes[pass];
    if (p.kind != PassKind::Render || !p.tileWidth) return {};
    if (!f.tile.pixelBytes16x16) return "it has a tile stage, and the device has no tile kernels (DeviceFacts::tile)";
    const bool wide = p.tileWidth == 32;
    const uint32_t most = wide ? f.tile.pixelBytes32x16 : f.tile.pixelBytes16x16;
    uint64_t bytes = 0;
    for (uint32_t i = p.firstUse; i < p.firstUse + p.useCount; ++i) {
        const UseDecl& u = g.uses[i];
        if (!(u.stages & kStageColorTarget)) continue;
        TextureDesc one;
        one.format = g.slots[u.slot].texture.format, one.width = one.height = 1;
        const uint32_t samples = std::max(1u, g.slots[u.slot].texture.samples);
        if (samples != 4)
            return "it has a tile stage and a colour attachment of " + std::to_string(samples) +
                   " samples: what a tile holds was measured at 4 (DeviceFacts::tile)";
        bytes += textureBytes(one) * samples;
    }
    if (bytes <= most) return {};
    return "its colour attachments hold " + std::to_string(bytes) + " bytes of a pixel, more than the " +
           std::to_string(most) + " a tile of " + (wide ? "32 x 16" : "16 x 16") +
           " was measured to hold (DeviceFacts::tile)";
}

std::string rayRefusal(const DeviceFacts& f) {
    if (f.rays.enabled) return {};
    return f.rays.supported ? "the device was not opened for rays (DeviceOptions::rays)"
                            : "the device has no ray queries (DeviceFacts::rays.supported)";
}

uint64_t slotBytes(const SlotDecl& s, DeviceClass c) {
    if (s.kind != SlotKind::Texture) return s.bytes;
    if ((s.texture.usage & kTexTransient) && c == DeviceClass::AppleTile) return 0;
    return textureBytes(s.texture);
}

Reservation needOf(const PassGraph& g, DeviceClass c) {
    Reservation r;
    for (const SlotDecl& s : g.slots) {
        if (s.own != Ownership::FrameLocal || s.carried) continue;  // a carried slot is memory the frame already holds
        const uint64_t b0 = slotBytes(s, c);
        const uint64_t b = b0 ? detail::alignUp(b0) : 0;  // as a frame places it
        if (s.kind == SlotKind::Texture) r.textures += b;
        else if (s.memory == Memory::Stream) r.stream += b;
        else if (s.memory == Memory::Readback) r.readback += b;
        else r.scratch += b;
    }
    return r;
}

Reservation leastOf(const PassGraph& g, DeviceClass c) {
    Reservation r = needOf(g, c);
    std::vector<uint32_t> first(g.slots.size(), ~0u), last(g.slots.size(), 0);
    for (uint32_t p = 0; p < g.passes.size(); ++p)
        for (uint32_t i = g.passes[p].firstUse; i < g.passes[p].firstUse + g.passes[p].useCount && i < g.uses.size(); ++i)
            if (const uint32_t s = g.uses[i].slot; s < g.slots.size()) first[s] = std::min(first[s], p), last[s] = p;
    std::vector<int64_t> change[2];
    for (auto& v : change) v.assign(g.passes.size() + 1, 0);
    for (size_t s = 0; s < g.slots.size(); ++s) {
        const SlotDecl& d = g.slots[s];
        if (!detail::shares(d) || first[s] == ~0u) continue;
        const uint64_t b0 = slotBytes(d, c), b = b0 ? detail::alignUp(b0) : 0;
        const bool texture = d.kind == SlotKind::Texture;
        (texture ? r.textures : r.scratch) -= b;
        change[texture][first[s]] += int64_t(b), change[texture][last[s] + 1] -= int64_t(b);
    }
    for (int k = 0; k < 2; ++k) {
        int64_t now = 0, most = 0;
        for (int64_t x : change[k]) most = std::max(most, now += x);
        (k ? r.textures : r.scratch) += uint64_t(most);
    }
    return r;
}

namespace {

// PALLADION_GPU_FILL_SLOTS (gpu.h, fillOf): a tool outside the process says which slots take another pattern, and reads which there were.
// None where the file doesn't say it.
std::function<uint32_t(const std::string&)> fillsNamedIn(const std::string& path, uint32_t rest) {
    struct Asked {
        std::mutex m;
        std::set<std::string> named, filled;
        std::ofstream to;
        uint32_t pattern = 0;
    };
    auto asked = std::make_shared<Asked>();
    std::ifstream from(path);
    std::string line;
    char* end = nullptr;
    if (!std::getline(from, line) || (asked->pattern = uint32_t(std::strtoul(line.c_str(), &end, 0)), end == line.c_str() || *end)) return {};
    asked->to.open(path + ".filled", std::ios::app);
    if (!asked->to) return {};
    while (std::getline(from, line)) asked->named.insert(line);
    return [asked, rest](const std::string& slot) {
        const std::lock_guard<std::mutex> l(asked->m);
        if (asked->filled.insert(slot).second) asked->to << slot << std::endl;
        return asked->named.contains(slot) ? asked->pattern : rest;
    };
}

}  // namespace

std::unique_ptr<Device> Device::create(const DeviceOptions& given, std::string* error) {
    DeviceOptions options = given;
    if (const char* v = std::getenv("PALLADION_GPU_FILL_LIVES"); v && *v) options.fillLives = uint32_t(std::strtoul(v, nullptr, 0));
    if (const char* v = options.fillLives && !options.fillOf ? std::getenv("PALLADION_GPU_FILL_SLOTS") : nullptr; v && *v) {
        options.fillOf = fillsNamedIn(v, *options.fillLives), options.shareMemory = false;
        if (!options.fillOf) {
            if (error) *error = std::string("PALLADION_GPU_FILL_SLOTS: '") + v + "' can't be read, begins with no pattern, or has no place beside it for the names of what is filled";
            return nullptr;
        }
    }
    if (const char* v = std::getenv("PALLADION_GPU_SHARE_MEMORY"); v && *v && !options.fillOf) options.shareMemory = *v != '0';
    if (std::string why = detail::mutationRefusal(options); !why.empty()) {
        if (error) *error = why;
        return nullptr;
    }
#ifdef __APPLE__
    const Backend backend = options.backend.value_or(Backend::Metal);
#else
    const Backend backend = options.backend.value_or(Backend::Vulkan);
#endif
    std::unique_ptr<detail::BackendImpl> impl;
    if (backend == Backend::Vulkan) {
        impl = detail::makeVulkanBackend(options, error);
    } else {
#ifdef __APPLE__
        impl = detail::makeMetalBackend(options, error);
#else
        if (error) *error = "Metal is macOS's";
#endif
    }
    if (!impl) return nullptr;
    return detail::makeDevice(std::move(impl), options, error);
}

}  // namespace palladion::gpu
