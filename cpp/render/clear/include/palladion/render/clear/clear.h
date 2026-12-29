// What is seen in a view's clear solids (scene::Clear): glass, water, ice, gems. From each of their nearest surfaces rays go on, at every
// face both ways, mirrored and bent, the strongest first and as many as the preset allows (shaders/view3d/clear.slang); an end
// that the view shows has its light from there, any other is lit where it was met, and what is left over is the light that
// comes to the solid from outside. The solids are engine.lit3d's to draw, as see-through things that hide all behind them: their
// silhouettes, fades and what lies before them are its lists'. To lamps a clear solid is opaque, and to light from all sides a veil (rays.h,
// Casters::Choice::veils). A `thin` one bends nothing and is a film like any other.
//
//   kClear   in view3d::kMirrorForm: a colour for each surface of an engine.surfaces.front of kFrontClear. Inputs: the frame's surfaces given as
//            a formula; those front surfaces; the view's opaque surfaces, its lamps' shares, the light from all round and what they mirror
//            of it, where the frame has them; the structure of all that the view shows; and the rows that copies have looks from.
//            Asks for rays: Vulkan alone so far.
//   kThrown  the light that lamps send through them onto the view's opaque surfaces, in the same form (shaders/view3d/thrown.slang): what a
//            white matte one there would send of it. Inputs: the formulas, those surfaces, and the same structure. engine.lit3d adds it to its lamps'
//            light, and engine.clear to what a way finds in the view. What a solid's first face mirrors onto things is left out.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/graph/registry.h"
#include "palladion/ir/resource_fn.h"
#include "palladion/render/rays/rays.h"
#include "palladion/scene/description.h"

namespace palladion::render::clear {

inline constexpr char kClear[] = "engine.clear";

/// `faces`: rays for a pixel's first place at most; `places`: for each of its others. A pixel asks at `more` more of its places, 2 or 4, where its
/// neighbours' ways end elsewhere than its own does, or everywhere with `all`. A way that brings less than `least` thousandths is left to the
/// solid's fill, and one that brings less than `shared` hundredths is followed by one of four neighbours for all of them. With 1 of `between` one pixel of
/// four is followed first, and of the others those alone whose neighbours' ways differ, or say by more than `straight` hundredths of a pixel where theirs ends;
/// with 2 the view is read there as wide as neighbours' ways end apart.
struct ClearQuality {
  std::uint32_t faces, places, more, all, least = 20, shared = 20, between = 3, straight = 50;
};
/// A film's; the quicker one, a little softer in what is seen in a gem; and a still picture's.
inline constexpr ClearQuality kClearQualities[] = {{24, 12, 2, 0}, {12, 12, 2, 0}, {24, 24, 4, 1, 20, 20, 2}};
std::string clear_group(const ClearQuality&);  // "24.12.2.0.20.20.3.50"

inline constexpr char kThrown[] = "engine.thrown";
/// `cells`: rays from a lamp, to a side of the square over what a solid fills of its light, each from `parts` squared places of the lamp; fewer
/// where a frame has many of both.
struct ThrownQuality {
  std::uint32_t cells, parts;
};
/// A film's, the quicker one, and that of water that covers the picture, whose net of light is fine.
inline constexpr ThrownQuality kThrownQualities[] = {{64, 2}, {32, 2}, {256, 1}};
std::string thrown_group(const ThrownQuality&);  // "64.2"

/// A frame's clear solids.
struct Solids final {
  struct One {
    std::uint32_t draw = 0, triangles = 0;
    float ior = 1, depth = 1;  // of a body whose record states none, its mean thickness as it stands
    std::uint32_t rank = 0;    // where several hold a place that of the highest counts: what flows (scene::Shape::slides) gives way to all else, whose skins are true where its own is only near; then the smaller by its box, the later of two alike
    /// Rays meet it a hair smaller than it is, some hundredths of a millimetre: where it stands on a table, face on face, there is then air between the
    /// two, and which of them comes first is not left to rounding. What flows wets what it lies on, and is met as it is.
    rays::Casters::Drawn drawn{};
  };
  std::vector<One> all;   // by their draws
  bool dull = false;      // some have faces that aren't polished
  bool throws = false;    // some stand in a lamp's light
  bool whole = true;      // none fades
  std::shared_ptr<const rays::Casters> seen;  // all that a view shows

  /// Null where there are none. `resources` gives a mesh's content; `bytes` its length, as rays::Casters::Choice has it. Throws
  /// std::invalid_argument for more than kMost.
  static constexpr std::uint32_t kMost = 1023;
  static std::shared_ptr<const Solids> of(const std::shared_ptr<const scene::FrameDescription>&, const ir::ResourceFn& resources,
                                          const std::function<std::size_t(const ir::Hash&)>& bytes);
  /// graph::TodayRoots::clear.
  graph::NodeRef add(graph::GraphBuilder&, const scene::FrameDescription&, const std::vector<graph::Input>& formulas, graph::NodeRef front, graph::NodeRef drawn,
                     const std::vector<graph::Input>& shares, const std::vector<graph::Input>& around, const std::vector<graph::Input>& mirrored, const std::vector<graph::Input>& thrown,
                     std::uint32_t step, std::uint32_t light, bool whole) const;
  /// graph::TodayRoots::thrown.
  graph::NodeRef add_thrown(graph::GraphBuilder&, const scene::FrameDescription&, const std::vector<graph::Input>& formulas, graph::NodeRef drawn, std::uint32_t step, std::uint32_t light) const;
};

/// After register_lit_kind, register_rays and register_sky. `quick`: what is chosen where nothing else is said is the quicker one of each.
void register_clear(graph::Registry&, bool quick = false);

}  // namespace palladion::render::clear
