// The adapter's standing proof (D4), shared by adapter_test.cpp and pld-overlay2d-strips: per logical step of the
// preset, before the node's merge of equal hashes, at a matched wide-tile width w,
//   the adapter's strips for described step k, built at width w, against
//   overlay_lists(to_snapshot(d))'s strips for that logical step at width w (broadcast where the bridge collapsed steps),
// by StripBuffer::same_content, except that the paints' entities are compared at the opening step only where the bridge
// collapsed steps (it keeps the first step's entities).
// Or the two display lists alone (compare_lists), bit for bit, with the entities under the same rule: the builder is one
// function of a list and a width, given alike to both sides (what overlay2d's purity tests hold of it), so equal lists
// are equal strips at every width, at a fraction of the time, which strips take nearly all of.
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

/// Today's display lists of `d`: overlay_lists over its snapshot. Returns why it refuses them (empty: it does not).
inline std::string todays_lists(const scene::FrameDescription& d, int width, int height, const Resources& resources,
                                tier0::OverlayLists& out) {
  const std::vector<std::uint8_t> snap_bytes = scene::to_snapshot(d);
  const schema::FrameSnapshot& snap = *flatbuffers::GetRoot<schema::FrameSnapshot>(snap_bytes.data());
  try {
    tier0::overlay_lists(snap, width, height,
                         [&](const schema::Hash256& h) -> std::span<const std::uint8_t> {
                           ir::Hash k;
                           std::memcpy(k.bytes.data(), h.bytes()->data(), 32);
                           return resources ? resources(k) : std::span<const std::uint8_t>{};
                         },
                         tier0::kFlattenTolerance, out);
  } catch (const std::exception& e) {
    return e.what();
  }
  return "";
}

/// Where two display lists differ, bit for bit ("" where they do not); `entities`: theirs too.
inline std::string lists_differ(const tier0::DisplayList& a, const tier0::DisplayList& b, bool entities) {
  const auto same = []<typename T>(const T& x, const T& y) {
    return std::memcmp(&x, &y, sizeof(T)) == 0;
  };
  if (a.width != b.width || a.height != b.height) return "size";
  if (a.draws.size() != b.draws.size())
    return "draws " + std::to_string(a.draws.size()) + " vs " + std::to_string(b.draws.size());
  for (std::size_t i = 0; i < a.draws.size(); ++i) {
    const tier0::Draw &x = a.draws[i], &y = b.draws[i];
    const std::string at = "draw " + std::to_string(i) + "'s ";
    if (!same(x.transform, y.transform)) return at + "transform";
    if (!same(x.color, y.color)) return at + "colour";
    if (x.rule != y.rule) return at + "fill rule";
    if (entities && x.entity != y.entity) return at + "entity";
    const std::vector<curve::Point> &p = x.path->points(), &q = y.path->points();
    if (x.path->verbs() != y.path->verbs() || p.size() != q.size()) return at + "path";
    if (!p.empty() && std::memcmp(p.data(), q.data(), p.size() * sizeof(curve::Point)) != 0) return at + "points";
  }
  return "";
}

/// Compares one description's display lists under `logical_steps` (the preset's shutter steps) at width x height,
/// adding to `r`, as compare_strips compares its strips. A frame whose overlay holds still has one described step,
/// every logical step's: it is compared once and counted for each.
inline void compare_lists(const scene::FrameDescription& d, std::uint32_t logical_steps, int width, int height,
                          const Resources& resources, PathCache& cache, StripsResult& r, const std::string& label,
                          const std::function<void(StepList&)>& perturb = {}) {
  if (d.overlay.empty()) return;
  tier0::OverlayLists today;
  const std::string refused = todays_lists(d, width, height, resources, today);
  const bool collapsed = today.steps.size() == 1 && d.overlay.size() > 1;
  const std::uint32_t described = std::uint32_t(d.overlay.size()), counts = described == 1 ? logical_steps : 1;
  for (std::uint32_t k = 0; k < (described == 1 ? 1 : logical_steps); ++k) {
    r.steps += counts;
    std::string why;
    StepList mine;
    try {
      if (k >= described) throw std::out_of_range("the description has " + std::to_string(described) + " steps");
      display_list(*d.overlay[k], k, d.view->frame_size, width, height, resources, cache, tier0::kFlattenTolerance, mine);
      if (perturb) perturb(mine);  // a negative control's change to the adapter's side only
    } catch (const std::exception& e) {
      why = e.what();
    }
    if (!why.empty() && !refused.empty()) {
      r.both_refused += counts;
      continue;
    }
    if (!why.empty() || !refused.empty()) {
      r.refused += counts;
      why = "refused by one side only (adapter: '" + why + "', oracle: '" + refused + "')";
    } else if (today.steps.size() != 1 && (today.steps.size() != logical_steps || described == 1)) {
      why = "the snapshot has " + std::to_string(today.steps.size()) + " steps, the description " +
            std::to_string(described);
    } else {
      why = lists_differ(mine.list, today.steps[today.steps.size() == 1 ? 0 : k], !(collapsed && k > 0));
    }
    if (why.empty()) continue;
    r.differing += counts;
    if (r.first.empty()) r.first = label + " step " + std::to_string(k) + ": " + why;
  }
}

/// Compares one description under `logical_steps` (the preset's shutter steps) at width x height and wide-tile width
/// `wide_w`, adding to `r`. `resources` gives PathData bytes by hash. `builder` builds both sides.
inline void compare_strips(const scene::FrameDescription& d, std::uint32_t logical_steps, int width, int height,
                           const Resources& resources, int wide_w, tier0::Mode mode, tier0::StripBuilder& builder,
                           PathCache& cache, StripsResult& r, const std::string& label,
                           const std::function<void(tier0::DisplayList&)>& perturb = {}) {
  if (d.overlay.empty()) return;
  tier0::OverlayLists lists;  // the oracle: today's path
  std::string oracle_error = todays_lists(d, width, height, resources, lists);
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
