// What the nodes of nodes.cpp and clusters.cpp are put together from.
#pragma once
#include <algorithm>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "palladion/render/rays/rays.h"
#include "palladion/render/regions/context.h"

namespace palladion::render::rays {

using namespace graph;
void register_kinds(Registry&);     // casters.cpp
void register_clusters(Registry&);  // clusters.cpp

using enum gpu::Access;
inline constexpr auto kBuild = gpu::PassKind::BuildStructures;
inline constexpr std::uint32_t kOn = gpu::kStageStructure;

inline constexpr std::uint32_t kGroup = 64;

inline std::uint64_t up(std::uint64_t v, std::uint64_t to) { return (v + to - 1) / to * to; }

inline const FrameData& data_of(const void* frame) {
  const auto& data = regions::FrameContext::from(frame).producers.rays;
  if (!data) throw std::invalid_argument("rays: the frame context holds no casters (rays::FrameData)");
  return *data;
}

// What the device says a structure takes; throws where it cannot be built, by the device's reason.
inline gpu::StructureSizes measured(const gpu::Device* device, const gpu::StructureDesc& d) {
  if (!device) throw std::invalid_argument("rays: a structure's size is the device's to say, and the instance has none");
  const gpu::StructureSizes z = device->structureSizes(d);
  if (!z.refusal.empty()) throw std::invalid_argument("rays: " + z.refusal);
  return z;
}

// `f` as sizes: what it throws refuses the frame, by name.
template <class F>
Sizes sized(F&& f) {
  Sizes s;
  try {
    f(s);
  } catch (const std::exception& e) {
    s.error = e.what();
  }
  return s;
}
// As output sizes. A node that cannot be sized is laid out at the least a slot holds: its refusal is `sizes`' to give.
template <class F>
std::vector<std::vector<std::uint64_t>> laid_out(F&& f) {
  try {
    return {{f()}};
  } catch (const std::exception&) {
    return {{256}};
  }
}

inline SlotTemplate scratch() { return {"scratch"}; }
inline UseTemplate use(SlotRef s, gpu::Access a, std::uint32_t stage = kOn) { return {s, a, stage}; }
inline PassTemplate pass(const char* name, gpu::PassKind kind, std::vector<UseTemplate> uses, std::uint32_t flags = 0) {
  PassTemplate p;
  p.name = name;
  p.kind = kind;
  p.flags = flags;
  p.uses = std::move(uses);
  return p;
}

// A Mac holds each dispatch to a time of its own (Cost): per counted unit, before any was measured there, more than ten
// times what an L4 takes (0.7 ns an instance placed).
inline std::optional<Cost> cost(gpu::DeviceClass c, const char* count, std::uint32_t dispatches = 1) {
  if (c != gpu::DeviceClass::AppleTile) return std::nullopt;
  return Cost{Cost::Fs::fs(20'000'000'000), {}, {{count, Cost::Fs::fs(10'000'000)}}, dispatches};
}

inline Need rays() {
  return {"rays", [](const gpu::DeviceFacts& f) { return f.rays.enabled; }};
}

inline void add(Registry& r, Implementation i) {
  if (i.classes.empty()) i.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};
  if (i.needs.empty()) i.needs = {rays()};
  std::string error;
  if (!r.add_implementation(std::move(i), &error)) throw std::logic_error("rays: " + error);
}

}  // namespace palladion::render::rays
