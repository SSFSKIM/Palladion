// The nodes of light from key instants (kept.h says what each is), for who puts a key's or a frame's graph together (keys.h).
#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/graph/registry.h"
#include "palladion/render/kept/kept.h"
#include "palladion/render/kept/there.h"
#include "palladion/render/shadows/shadows.h"

namespace palladion::render::kept {

/// engine.light_key's product, by pixel, 4 x 4 of them after one another (there.slang, pixelIn).
///   lamps  16 bytes: its first surface's depth and normal as engine.surfaces has them, 0 where nothing is lit there; and what
///          arrives of the first two nodes' lamps, ten bits each; then 16 more for each four nodes past those (stride_of)
///   round  16 bytes, packAround and packOpens; nothing where the key has no light from all round
enum KeyComponent : std::uint32_t { KeyLamps, KeyRound };

/// By `surfaces`, an instant's view, the light that arrives there: `shares`, products in kLampSharesForm in the order of nodes_of, and
/// `round`, in sky's kKeyForm, kKnottedForm or kAroundForm.
graph::NodeRef add_key(graph::GraphBuilder&, graph::NodeRef surfaces, std::span<const graph::NodeRef> shares, std::optional<graph::NodeRef> round);

/// A tile is marked where at least `seeds` of its pixels differ by more than `differs`, and what lies between marked ones within
/// `reach` tiles is marked too. By how far apart the two keys are: see reach_of.
/// At each instant between them so many `places` of a tile that nothing has marked ask each lamp by one ray (between.slang).
struct SpanRules {
  std::uint32_t reach = 1, seeds = 2, places = 1;
  float differs = .05f;
};
/// Tiles, for keys so many sixtieths of a second apart: 4, 2 and 1 at 16, 8 and 4 (study 16, section 4).
constexpr std::uint32_t reach_of(double sixtieths) { return sixtieths > 12 ? 4 : sixtieths > 6 ? 2 : 1; }
/// The span between `other` and the instant `mine` describes, in whose picture (`surfaces`) it is told; `light` is that one's own
/// light and `others_light` the other's. `copies`: that picture's engine.copies, where it has some. Its context holds `keys`: both, the
/// other first, and then the instants between at which it asks, at most kMostBetween; of each of those `scenes` has what is in its lamps'
/// way, by view3d::share_nodes.
inline constexpr std::uint32_t kMostBetween = 4;
graph::NodeRef add_span(graph::GraphBuilder&, const scene::FrameDescription& mine, graph::NodeRef surfaces, const FrameData& keys, graph::NodeRef others_light, graph::NodeRef light,
                        std::optional<graph::NodeRef> copies, std::span<const std::vector<shadows::CastScenes>> scenes, const SpanRules&);

struct ReadRules {
  bool lamps = true, round = false;  // which of the light is asked for
  float apart = .03f;                // by as much as this two keys may not differ
  float fine = .04f;                 // nor the knots about a pixel (cpp/render/sky)
};
/// The kept light of the view of `d` at `step` over `surfaces`, from `keys`; `lights` are theirs, and `spans` by level, none where
/// one key alone answers. Its context holds the same FrameData.
graph::NodeRef add_kept(graph::GraphBuilder&, const scene::FrameDescription& d, graph::NodeRef surfaces, std::uint32_t step, const FrameData& keys, std::span<const graph::NodeRef> lights,
                        std::span<const std::optional<graph::NodeRef>> spans, std::optional<graph::NodeRef> copies, const ReadRules&);

/// The three kinds and their implementations, for Vulkan. After the forms of surfaces, shares, the sky's and the rows.
void register_kept(graph::Registry&);

}  // namespace palladion::render::kept
