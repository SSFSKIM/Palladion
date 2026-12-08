#include "closedform_render.h"

#include <flatbuffers/flatbuffers.h>

namespace palladion::render::frame::testing {

namespace S = palladion::schema;

const rhi::VariantRegistry& registry() {
  static const rhi::VariantRegistry r = [] {
    rhi::VariantRegistry x;
    tier1::registerTier1Variants(x);
    return x;
  }();
  return r;
}

rhi::ResolvedPreset resolve(std::span<const std::uint8_t> bytes, const rhi::Caps& device, std::string_view transparency) {
  flatbuffers::Verifier v(bytes.data(), bytes.size());
  if (!v.VerifyBuffer<S::Preset>(nullptr)) throw std::runtime_error("the preset does not verify");
  S::PresetT p;
  flatbuffers::GetRoot<S::Preset>(bytes.data())->UnPackTo(&p);
  p.preferences.clear();
  for (const S::PassPreferenceT& pref : registry().preferences()) {
    auto line = std::make_unique<S::PassPreferenceT>(pref);
    const S::Backend mine = device.backend == rhi::Backend::Metal ? S::Backend::Metal : S::Backend::Vulkan;
    if (!transparency.empty() && line->pass == tier1::kTransparencyPass && line->backend == mine) line->variants = {std::string(transparency)};
    p.preferences.push_back(std::move(line));
  }
  std::string error;
  std::optional<rhi::ResolvedPreset> r = rhi::resolvePreset(p, registry(), device, &error);
  if (!r) throw std::runtime_error("the preset does not resolve: " + error);
  return std::move(*r);
}

reference::closedform::Rendered render(rhi::Device& device, const reference::closedform::RenderInput& in, FrameOptions options,
                                       std::string_view transparency) {
  if (options.worker_threads < 0) options.worker_threads = 4;
  FrameRenderer r(device, resolve(in.preset, device.caps(), transparency), options);
  const auto& resources = in.resources;
  FrameInput fi;
  fi.snapshot = in.snapshot;
  fi.resources = [&resources](const ir::Hash& h) -> std::span<const std::uint8_t> {
    auto it = resources.find(h);
    return it == resources.end() ? std::span<const std::uint8_t>() : std::span<const std::uint8_t>(it->second);
  };
  fi.entity = true;
  const FrameOutput out = r.render(fi);
  CpuFrame f = r.read(out);
  reference::closedform::Rendered rendered;
  rendered.width = f.width;
  rendered.height = f.height;
  rendered.rgba8 = std::move(f.rgba8);
  rendered.entity = std::move(f.entity);
  return rendered;
}

}  // namespace palladion::render::frame::testing
