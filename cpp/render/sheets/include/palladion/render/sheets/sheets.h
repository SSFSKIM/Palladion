// The light that keeps its way through a view's thin sheets (scene::lets_straight): a painted window's colours on the floor, the lighter
// ground behind a curtain. A lamp's own rays find a sheet opaque, and what it scatters evenly is its own look (light/lamps.slang, asSheet); this
// is laid into the shadow, by rays that go to a sheet and from there to the lamp (shaders/view3d/passed.slang).
//
//   kPassed  in view3d::kMirrorForm: what a white matte surface at the view's opaque ones would send of that light, and in the fourth number how much of
//            it is on a sheet's far side. Inputs: the frame's surfaces given as a formula; those opaque surfaces; what engine.thrown gave,
//            where the frame has it, which is added; the structure of all that the view shows; and the rows that copies have looks from.
//            engine.lit3d adds it to its lamps' light, and engine.clear to what a way finds in the view. Asks for rays: Vulkan alone so far.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/graph/registry.h"
#include "palladion/render/rays/rays.h"
#include "palladion/scene/description.h"

namespace palladion::render::sheets {

inline constexpr char kPassed[] = "engine.passed";
/// `rays`: for each pixel and lamp that a sheet stands before; `shares`: how often neighbours share what theirs found, each time twice as far apart.
struct PassedQuality {
  std::uint32_t rays, shares;
};
/// A film's, the quicker one, and a measure for tests: many rays and nothing shared.
inline constexpr PassedQuality kPassedQualities[] = {{4, 4}, {2, 4}, {1024, 0}};
std::string passed_group(const PassedQuality&);  // "4.4"

/// For shaders that follow such light, three words a draw: the lamps that it isn't in the way of, a bit each, and whether light keeps its way through it.
std::vector<std::uint32_t> let_by(const scene::Scene3&);
/// GGX's alpha of a sheet's lobe for that light; no more than kTurnsNone turns none of it aside.
float lobe_width(const scene::Draw3&);
inline constexpr float kTurnsNone = .002f;

/// A frame's sheets through which light keeps its way.
struct Sheets final {
  std::vector<std::uint32_t> all;  // their draws, ascending
  std::shared_ptr<const rays::Casters> seen;  // all that a view shows

  /// Null where there are none or no lamp throws a shadow. `bytes`: as rays::Casters::Choice has it; `seen`: the frame's where another has it.
  static std::shared_ptr<const Sheets> of(const std::shared_ptr<const scene::FrameDescription>&, const std::function<std::size_t(const ir::Hash&)>& bytes,
                                          std::shared_ptr<const rays::Casters> seen = {});
  /// Of all that a view shows but the sky's picture, which stands nowhere.
  static std::shared_ptr<const rays::Casters> shown(const std::shared_ptr<const scene::FrameDescription>&, const std::function<std::size_t(const ir::Hash&)>& bytes);
  /// graph::TodayRoots::thrown; `thrown`: what engine.thrown gave, or nothing.
  graph::NodeRef add(graph::GraphBuilder&, const scene::FrameDescription&, const std::vector<graph::Input>& formulas, graph::NodeRef drawn, const std::vector<graph::Input>& thrown,
                     std::uint32_t step, std::uint32_t light) const;
};

/// After register_lit_kind and register_rays. `quick`: what is chosen where nothing else is said is the quicker one.
void register_sheets(graph::Registry&, bool quick = false);

}  // namespace palladion::render::sheets
