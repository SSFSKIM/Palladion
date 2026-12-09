// Pass variants and the render preset (C1 FD8, contract Y4).
//
// A pass id has one or more registered variants, each stating the backends it runs on and the capabilities it needs.
// A preset holds, per pass id and backend, an ordered preference list of variant ids. Resolving the preset against a
// device takes, for each pass, the first variant of its list the device supports, and fails when none is: there is no
// fallback outside the list, and nothing else (run-time progress, timing) chooses a variant. The resolved variant ids
// are in the ResolvedPreset table, whose canonical hash is the preset key (FD6), so two renders that resolved
// differently never share a frame-cache entry.
//
// How a child adds a pass variant and its preset line: in its own code, one function the renderer calls when it builds
// its registry, e.g.
//   void registerTier1Variants(rhi::VariantRegistry& r) {
//       r.add({"tier1.transparency", "abuf_px_cs", rhi::kBackendVulkan | rhi::kBackendMetal});
//       r.add({"tier1.transparency", "tile", rhi::kBackendMetal, rhi::kCapTileMemory});
//       r.prefer("tier1.transparency", schema::Backend::Vulkan, {"abuf_px_cs"});
//       r.prefer("tier1.transparency", schema::Backend::Metal, {"tile", "abuf_px_cs"});
//   }
// add() registers the variant; prefer() is the pass's line in the built-in presets (builtinPreset; "shared" excepted). A preset read from
// elsewhere carries its own lines. Registration is explicit (no static initialisers: a static library drops them).
#pragma once

#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/ir/hash.h"
#include "palladion/ir/schema.h"
#include "palladion/rhi/rhi.h"

namespace palladion::rhi {

// The backends a variant runs on, as a mask.
enum BackendMask : uint32_t { kBackendVulkan = 1u << 0, kBackendMetal = 1u << 1 };
uint32_t backendMask(Backend);
uint32_t backendMask(schema::Backend);

// Device capabilities a variant may need beyond its backend (Caps), as a mask.
enum Capability : uint32_t {
    kCapTileMemory = 1u << 0,         // Caps::tileMemory
    kCapPostDepthCoverage = 1u << 1,  // Caps::postDepthCoverage
    kCapTimestamps = 1u << 2,         // Caps::timestamps
};
uint32_t capabilities(const Caps&);

struct PassVariant {
    std::string pass;     // e.g. "tier1.transparency"
    std::string variant;  // e.g. "tile"; unique per pass
    uint32_t backends = kBackendVulkan | kBackendMetal;
    uint32_t needs = 0;   // Capability bits
};

class VariantRegistry {
public:
    // Registers a variant. False (and nothing registered) for an empty id, no backend, or an id already registered.
    bool add(PassVariant);
    // The built-in presets' preference list for (pass, backend), in order. False (and nothing recorded) when the pass
    // already has a line for that backend, the list is empty, or a listed variant is not registered for the pass or
    // does not run on that backend.
    bool prefer(std::string_view pass, schema::Backend, std::initializer_list<std::string_view> variants);

    const PassVariant* find(std::string_view pass, std::string_view variant) const;
    // Every registered pass id, sorted.
    std::vector<std::string> passes() const;
    const std::vector<PassVariant>& variants() const { return variants_; }
    const std::vector<schema::PassPreferenceT>& preferences() const { return preferences_; }
    // Whether `device` runs the variant: its backend and every capability it needs.
    static bool supports(const Caps& device, const PassVariant&);

private:
    std::vector<PassVariant> variants_;
    std::vector<schema::PassPreferenceT> preferences_;
};

// The built-in presets: "preview" (1920x1080, tape), "master-1080p" (1920x1080, kernel), "master-4k" (3840x2160,
// kernel), each with the registry's preference lines; "shared" (preview's settings), which ignores the registry's
// lines and pins each pass to one variant registered for every backend (the first that needs no capability, else the
// first), on both backends: a fixture that reaches the renderer by preset name renders the same implementation on
// both, and a device that cannot run that variant fails to resolve rather than switching to another. All 4x, one
// shutter step, AgX to sRGB, Tier 0 hybrid64. Tuning: three frames in flight, the copy queue
// (DeviceOptions::copyQueue, where the device has one), one worker thread per core (worker_threads 0).
std::vector<std::string> builtinPresetNames();
std::optional<schema::PresetT> builtinPreset(std::string_view name, const VariantRegistry&);

struct ResolvedPreset {
    schema::ResolvedPresetT table;  // variants sorted by pass, one per registered pass
    std::vector<uint8_t> buffer;    // the table as a finished FlatBuffer (root ResolvedPreset)
    ir::Hash key;                   // the preset key: canonical hash of the table
    // The variant resolved for `pass` ("" for a pass the registry does not hold).
    std::string_view variant(std::string_view pass) const;
};

// Resolves `preset` for `device`: for each registered pass, the first variant of the preset's list for the device's
// backend that the device supports. Fails, with the reason in `error`, when a pass has no list for the backend or no
// supported variant in it, a list names a pass or variant the registry does not hold or one that does not run on the
// list's backend, a (pass, backend) has two lists, the settings are missing, or the device cannot render the preset's
// 3D sample count.
std::optional<ResolvedPreset> resolvePreset(const schema::PresetT&, const VariantRegistry&, const Caps& device,
                                            std::string* error = nullptr);

}  // namespace palladion::rhi
