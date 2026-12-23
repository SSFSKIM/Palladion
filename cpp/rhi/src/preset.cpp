// Pass variants and the render preset (C1 FD8).
#include "palladion/rhi/preset.h"

#include "palladion/ir/look.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <memory>
#include <set>
#include <utility>

namespace palladion::rhi {

uint32_t backendMask(Backend b) { return b == Backend::Metal ? kBackendMetal : kBackendVulkan; }
uint32_t backendMask(schema::Backend b) { return b == schema::Backend::Metal ? kBackendMetal : kBackendVulkan; }

uint32_t capabilities(const Caps& c) {
    return (c.tileMemory ? kCapTileMemory : 0u) | (c.postDepthCoverage ? kCapPostDepthCoverage : 0u) |
           (c.timestamps ? kCapTimestamps : 0u);
}

bool VariantRegistry::supports(const Caps& device, const PassVariant& v) {
    return (v.backends & backendMask(device.backend)) && (v.needs & ~capabilities(device)) == 0;
}

bool VariantRegistry::add(PassVariant v) {
    if (v.pass.empty() || v.variant.empty() || !(v.backends & (kBackendVulkan | kBackendMetal)) ||
        find(v.pass, v.variant))
        return false;
    variants_.push_back(std::move(v));
    return true;
}

const PassVariant* VariantRegistry::find(std::string_view pass, std::string_view variant) const {
    for (const PassVariant& v : variants_)
        if (v.pass == pass && v.variant == variant) return &v;
    return nullptr;
}

bool VariantRegistry::prefer(std::string_view pass, schema::Backend backend,
                             std::initializer_list<std::string_view> variants) {
    if (variants.size() == 0) return false;
    for (const schema::PassPreferenceT& p : preferences_)
        if (p.pass == pass && p.backend == backend) return false;
    schema::PassPreferenceT line;
    line.pass = pass;
    line.backend = backend;
    for (std::string_view id : variants) {
        const PassVariant* v = find(pass, id);
        if (!v || !(v->backends & backendMask(backend))) return false;
        line.variants.emplace_back(id);
    }
    preferences_.push_back(std::move(line));
    return true;
}

std::vector<std::string> VariantRegistry::passes() const {
    std::set<std::string> s;
    for (const PassVariant& v : variants_) s.insert(v.pass);
    return {s.begin(), s.end()};
}

std::vector<std::string> builtinPresetNames() { return {"preview", "master-1080p", "master-4k", "shared"}; }

std::optional<schema::PresetT> builtinPreset(std::string_view name, const VariantRegistry& registry) {
    struct Builtin {
        std::string_view name;
        uint32_t width, height;
        schema::ExprEvaluator evaluator;
    };
    static constexpr Builtin kBuiltins[] = {
        {"preview", 1920, 1080, schema::ExprEvaluator::Tape},
        {"master-1080p", 1920, 1080, schema::ExprEvaluator::Kernel},
        {"master-4k", 3840, 2160, schema::ExprEvaluator::Kernel},
        {"shared", 1920, 1080, schema::ExprEvaluator::Tape},
    };
    for (const Builtin& b : kBuiltins) {
        if (b.name != name) continue;
        schema::PresetT p;
        p.name = name;
        p.settings = std::make_unique<schema::PresetSettingsT>();
        p.settings->output_width = b.width;
        p.settings->output_height = b.height;
        p.settings->samples_3d = 4;
        p.settings->shutter_steps = 1;
        p.settings->view_transform = ir::look_view_transform(ir::kDefaultLook);
        p.settings->output_transform = "sRGB";
        p.settings->expr_evaluator = b.evaluator;
        p.settings->tier0_mode = schema::Tier0Mode::Hybrid64;
        if (name == "shared") {
            // One variant per pass, the same on both backends' lines: the first registered for every backend that
            // needs no capability, else the first registered for every backend. A device that cannot run it fails to
            // resolve rather than switching to another variant, so both backends render one implementation. A pass
            // with no variant for every backend has no line, and fails to resolve too.
            constexpr uint32_t kEvery = kBackendVulkan | kBackendMetal;
            for (const std::string& pass : registry.passes()) {
                const PassVariant* pick = nullptr;
                for (const PassVariant& v : registry.variants())
                    if (v.pass == pass && (v.backends & kEvery) == kEvery && (!pick || (pick->needs && !v.needs)))
                        pick = &v;
                if (!pick) continue;
                for (const schema::Backend backend : {schema::Backend::Vulkan, schema::Backend::Metal}) {
                    auto line = std::make_unique<schema::PassPreferenceT>();
                    line->pass = pass;
                    line->backend = backend;
                    line->variants = {pick->variant};
                    p.preferences.push_back(std::move(line));
                }
            }
        } else {
            for (const schema::PassPreferenceT& line : registry.preferences())
                p.preferences.push_back(std::make_unique<schema::PassPreferenceT>(line));
        }
        p.tuning = std::make_unique<schema::TuningT>();
        p.tuning->frames_in_flight = 3;
        p.tuning->copy_queue = true;
        p.tuning->worker_threads = 0;
        return p;
    }
    return std::nullopt;
}

std::string_view ResolvedPreset::variant(std::string_view pass) const {
    for (const auto& v : table.variants)
        if (v->pass == pass) return v->variant;
    return {};
}

namespace {

const char* backendName(schema::Backend b) { return b == schema::Backend::Metal ? "Metal" : "Vulkan"; }

template <class... A>
std::optional<ResolvedPreset> fail(std::string* error, const char* fmt, A... a) {
    if (error) {
        char m[512];
        std::snprintf(m, sizeof m, fmt, a...);
        *error = m;
    }
    return std::nullopt;
}

}  // namespace

std::optional<ResolvedPreset> resolvePreset(const schema::PresetT& preset, const VariantRegistry& registry,
                                            const Caps& device, std::string* error) {
    const char* name = preset.name.c_str();
    if (!preset.settings) return fail(error, "preset '%s' has no settings", name);
    const uint32_t samples = preset.settings->samples_3d;
    if (samples == 0 || samples > 31 || !(device.sampleCounts & samples) || (samples & (samples - 1)))
        return fail(error, "preset '%s': the device cannot render %u samples per pixel", name, samples);
    const schema::Backend backend = device.backend == Backend::Metal ? schema::Backend::Metal : schema::Backend::Vulkan;

    // Every line must name what the registry holds, for its own backend, once per (pass, backend).
    std::map<std::string, const schema::PassPreferenceT*> lines;  // this backend's, by pass
    std::set<std::pair<std::string, schema::Backend>> seen;
    for (const auto& line : preset.preferences) {
        if (!seen.insert({line->pass, line->backend}).second)
            return fail(error, "preset '%s': pass '%s' has two %s lists", name, line->pass.c_str(),
                        backendName(line->backend));
        for (const std::string& id : line->variants) {
            const PassVariant* v = registry.find(line->pass, id);
            if (!v)
                return fail(error, "preset '%s': pass '%s' has no variant '%s'", name, line->pass.c_str(), id.c_str());
            if (!(v->backends & backendMask(line->backend)))
                return fail(error, "preset '%s': variant '%s' of pass '%s' does not run on %s", name, id.c_str(),
                            line->pass.c_str(), backendName(line->backend));
        }
        if (line->backend == backend) lines[line->pass] = line.get();
    }

    ResolvedPreset out;
    out.table.name = preset.name;
    out.table.settings = std::make_unique<schema::PresetSettingsT>(*preset.settings);
    out.table.backend = backend;
    if (preset.tuning) out.table.tuning = std::make_unique<schema::TuningT>(*preset.tuning);
    for (const std::string& pass : registry.passes()) {  // sorted
        auto it = lines.find(pass);
        if (it == lines.end())
            return fail(error, "preset '%s' has no %s list for pass '%s'%s", name, backendName(backend), pass.c_str(),
                        preset.name == "shared" ? " (no variant of the pass is registered for every backend)" : "");
        const std::string* chosen = nullptr;
        for (const std::string& id : it->second->variants)
            if (VariantRegistry::supports(device, *registry.find(pass, id))) {
                chosen = &id;
                break;
            }
        if (!chosen)
            return fail(error, "preset '%s': the device supports no variant on the %s list of pass '%s'%s", name,
                        backendName(backend), pass.c_str(),
                        preset.name == "shared" ? " (its shared-source variant needs a capability this device lacks, "
                                                  "and 'shared' never switches to another variant)"
                                                : "");
        auto v = std::make_unique<schema::ResolvedVariantT>();
        v->pass = pass;
        v->variant = *chosen;
        out.table.variants.push_back(std::move(v));
    }

    flatbuffers::FlatBufferBuilder fbb;
    fbb.Finish(schema::ResolvedPreset::Pack(fbb, &out.table));
    out.buffer.assign(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
    out.key = ir::canonical_hash(*flatbuffers::GetRoot<schema::ResolvedPreset>(out.buffer.data()));
    return out;
}

}  // namespace palladion::rhi
