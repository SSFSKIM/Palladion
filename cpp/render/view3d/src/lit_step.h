// What engine.lit3d's kernels read beside engine.view3d's (shaders/view3d/lit.slang), for view.cpp, whose passes they are.
#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/graph/exec.h"
#include "palladion/graph/graph.h"
#include "palladion/render/view3d/view.h"

namespace palladion::render::view3d::lit_step {

enum Port : std::uint32_t { Formulas, Seen, Shares, AllRound, Mirrored, Front, FrontShares, FrontAround, Clear, Thrown, Materials };
inline constexpr char kMaterialsPort[] = "materials";
/// Of a kind that reads what a package's shaders make of see-through fragments (lit.h, kThroughMaterials), that port; or 0.
std::uint32_t through_port(std::string_view kind);
/// And the port of a kind that has the light of its cards that stand in light: the places of cells, those of pixels, and the shares of
/// the first and then of the second, a product for each of share_nodes; or 0.
std::uint32_t sheets_port(std::string_view kind);
/// What a pass that lights those cards reads of it.
void sheet_uses(graph::PassTemplate&, const graph::NodeShape&);
/// Whether a kind makes them.
bool makes_through(std::string_view kind);
inline std::string_view kind_of(const graph::NodeShape& n) { return n.kind; }
inline std::string_view kind_of(const graph::Node& n) { return n.kind->id; }
/// What a pass that shades from the opaque surfaces reads of the ports from the second to the fifth, and of the last two.
void uses(graph::PassTemplate&, const graph::NodeShape&);
/// And what one that shades transparent fragments reads of the rest, at `stage`.
void front_uses(graph::PassTemplate&, const graph::NodeShape&, std::uint32_t stage);

/// Why its list of shares is not the frame's, or "".
std::string refusal(const graph::SizeContext&, const FrameData&);
/// Why a view of the frame is engine.lit3d's to draw and not engine.view3d's, or "".
std::string needed(const FrameData&);
/// Whether engine.view3d draws the frame's lamps by whole_lamps.slang, on a Mac: it then has `bytes`, written by `put`, after
/// its records, of which these are the places of the lamps and of the table, 0 where there is none; the lamps' and 1 where what is
/// mirrored of the light from all round lies after the table.
bool whole(const FrameData&);
struct WholeAt {
  std::uint32_t lamps = 0, lobes = 0, reach = 0;
};
WholeAt whole_at(const FrameData&, std::uint64_t records);

/// The camera, the lamps and, where the frame has it, the light from all round of one step, with the table that a rectangle
/// and that light need, `bytes` in all, in memory that the CPU fills.
std::uint64_t bytes(const FrameData&);
/// The prefix alone, for a step reusing another step's lamp values but not its
/// (large) lobe table, light from all round or reach.
std::uint64_t camera_lamps_bytes(const FrameData&);
void put_camera_lamps(const FrameData&, std::uint32_t step, std::uint32_t light, std::uint32_t width, std::byte* to, std::optional<std::uint32_t> stand = {});
/// The camera of `step` for a view of this width, in the light of step `light`. `stand`: with the lamps where they are at that step instead,
/// as strong as at `light`.
void put(const FrameData&, std::uint32_t step, std::uint32_t light, std::uint32_t width, std::byte* to, std::optional<std::uint32_t> stand = {});
/// How many of those bytes come before which lamps light what, which is last (shaders/light/reach.slang); 0 where every one lights all.
std::uint64_t reach_at(const FrameData&);
/// And before the light from all round as it is mirrored: another AroundLight than the matte parts', or that one.
std::uint64_t glints_at(const FrameData&);
/// lamps_of.slang's Lit, which a pass with `uses` and `front_uses` writes before the view's Shaded, and before it, where the
/// node has any product in Front, its Front, and before that a Lit for each class where it makes looks of such: so many
/// words of 8 bytes.
inline constexpr std::uint32_t kLitWords = 72, kFrontWords = 76;
template <class Node>
std::uint32_t head_words(const Node& n) { return kLitWords + (n.inputs.size() <= Front || n.inputs[Front].empty() ? 0 : kFrontWords + (makes_through(kind_of(n)) ? 2 * kLitWords : 0)); }
std::vector<std::uint64_t> head(const graph::RecordContext&, const gpu::PassEncoder&, const FrameData&, std::uint64_t camera);
/// The Lit alone, of a kernel that lights places of its own: `shares` of those places, a node of lamps each, or none: all arrives.
/// `sent`: a handle to the grid of what the scene's surfaces send on (sent_grid.h), where they do.
std::vector<std::uint64_t> head_of_places(const FrameData&, std::uint64_t camera, std::span<const std::uint64_t> shares, std::uint64_t sent);

}  // namespace palladion::render::view3d::lit_step
