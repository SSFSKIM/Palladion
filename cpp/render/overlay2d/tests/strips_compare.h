// The adapter's standing proof (D4), shared by adapter_test.cpp and pld-overlay2d-strips: per logical step of the
// preset, before the node's merge of equal hashes, at a matched wide-tile width w,
//   the adapter's strips for described step k, built at width w, against
//   overlay_lists(to_snapshot(d))'s strips for that logical step at width w (broadcast where the bridge collapsed steps),
// by StripBuffer::same_content, except that the paints' entities are compared at the opening step only where the bridge
// collapsed steps (it keeps the first step's entities).
#pragma once
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#include "palladion/ir/schema.h"
#include "palladion/render/overlay2d/adapter.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/strips.h"
#include "palladion/scene/bridge.h"

namespace palladion::render::overlay2d::test {

struct StripsResult {
  std::uint64_t steps = 0;      // logical steps compared
  std::uint64_t differing = 0;  // of them, differing
  std::uint64_t refused = 0;    // refused by one side only (a difference too)
  std::uint64_t both_refused = 0;
  std::string first;            // the first difference, described
};

inline bool same_but_entities(const tier0::StripBuffer& a, const tier0::StripBuffer& b) {
  if (a.paints.size() != b.paints.size()) return false;
  for (std::size_t i = 0; i < a.paints.size(); ++i) {
    tier0::Paint x = a.paints[i], y = b.paints[i];
    x.entity = y.entity = 0;
    if (!(x == y)) return false;
  }
  tier0::StripBuffer x = a, y = b;
  x.paints.clear();
  y.paints.clear();
  return x.same_content(y);
}

inline std::string where_differs(const tier0::StripBuffer& a, const tier0::StripBuffer& b) {
  const auto field = [](const char* n, std::size_t x, std::size_t y) {
    return std::string(n) + " " + std::to_string(x) + " vs " + std::to_string(y);
  };
  if (a.width != b.width || a.height != b.height || a.wide_w != b.wide_w) return "geometry";
  if (a.tiles != b.tiles) return field("tiles", a.tiles.size(), b.tiles.size());
  if (a.commands != b.commands) return field("commands", a.commands.size(), b.commands.size());
  if (a.data != b.data) return field("data", a.data.size(), b.data.size());
  if (a.paints != b.paints) return field("paints", a.paints.size(), b.paints.size());
  if (a.simple != b.simple || a.complex != b.complex) return "lists";
  return "other fields";
}

/// Compares one description under `logical_steps` (the preset's shutter steps) at width x height and wide-tile width
/// `wide_w`, adding to `r`. `resources` gives PathData bytes by hash. `builder` builds both sides.
inline void compare_strips(const scene::FrameDescription& d, std::uint32_t logical_steps, int width, int height,
                           const Resources& resources, int wide_w, tier0::Mode mode, tier0::StripBuilder& builder,
                           PathCache& cache, StripsResult& r, const std::string& label,
                           const std::function<void(tier0::DisplayList&)>& perturb = {}) {
  if (d.overlay.empty()) return;
  // The oracle: today's path.
  const std::vector<std::uint8_t> snap_bytes = scene::to_snapshot(d);
  const schema::FrameSnapshot& snap = *flatbuffers::GetRoot<schema::FrameSnapshot>(snap_bytes.data());
  tier0::OverlayLists lists;
  std::string oracle_error;
  try {
    tier0::overlay_lists(snap, width, height,
                         [&](const schema::Hash256& h) -> std::span<const std::uint8_t> {
                           ir::Hash k;
                           std::memcpy(k.bytes.data(), h.bytes()->data(), 32);
                           return resources ? resources(k) : std::span<const std::uint8_t>{};
                         },
                         tier0::kFlattenTolerance, lists);
  } catch (const std::exception& e) {
    oracle_error = e.what();
  }
  tier0::Config cfg;
  cfg.mode = mode;
  cfg.wide_w = wide_w;
  const bool collapsed = lists.steps.size() == 1 && d.overlay.size() > 1;
  std::vector<tier0::StripBuffer> oracle(lists.steps.size());
  if (oracle_error.empty()) {
    try {
      for (std::size_t k = 0; k < lists.steps.size(); ++k) builder.build(lists.steps[k], cfg, oracle[k]);
    } catch (const std::exception& e) {
      oracle_error = e.what();
    }
  }
  for (std::uint32_t k = 0; k < logical_steps; ++k) {
    ++r.steps;
    const std::uint32_t dk = d.overlay.size() == 1 ? 0 : k;
    std::string adapter_error;
    tier0::StripBuffer mine;
    try {
      StepList list;
      display_list(*d.overlay[dk], dk, d.view->frame_size, width, height, resources, cache, tier0::kFlattenTolerance, list);
      if (perturb) perturb(list.list);  // a negative control's change to the adapter's side only
      builder.build(list.list, cfg, mine);
    } catch (const std::exception& e) {
      adapter_error = e.what();
    }
    const std::string at = label + " step " + std::to_string(k) + " w" + std::to_string(wide_w);
    if (!adapter_error.empty() || !oracle_error.empty()) {
      if (!adapter_error.empty() && !oracle_error.empty()) {
        ++r.both_refused;
      } else {
        ++r.refused;
        ++r.differing;
        if (r.first.empty())
          r.first = at + ": refused by one side only (adapter: '" + adapter_error + "', oracle: '" + oracle_error + "')";
      }
      continue;
    }
    if (oracle.size() != 1 && oracle.size() != logical_steps) {
      ++r.differing;
      if (r.first.empty()) r.first = at + ": the snapshot has " + std::to_string(oracle.size()) + " steps";
      continue;
    }
    const tier0::StripBuffer& theirs = oracle[oracle.size() == 1 ? 0 : k];
    const bool equal = collapsed && k > 0 ? same_but_entities(mine, theirs) : mine.same_content(theirs);
    if (!equal) {
      ++r.differing;
      if (r.first.empty()) r.first = at + ": " + where_differs(mine, theirs);
    }
  }
}

}  // namespace palladion::render::overlay2d::test
