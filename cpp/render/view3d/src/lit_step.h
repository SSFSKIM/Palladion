// What engine.lit3d's kernels read beside engine.view3d's (shaders/view3d/lit.slang), for view.cpp, whose passes they are.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "palladion/graph/exec.h"
#include "palladion/render/view3d/view.h"

namespace palladion::render::view3d::lit_step {

enum Port : std::uint32_t { Formulas, Seen, Shares, AllRound };
/// What a pass that shades reads of the ports after the first.
void uses(graph::PassTemplate&, const graph::NodeShape&);

/// Why its list of shares is not the frame's, or "".
std::string refusal(const graph::SizeContext&, const FrameData&);
/// Why a view of the frame is engine.lit3d's to draw and not engine.view3d's, or "".
std::string needed(const FrameData&);

/// The camera, the lamps and, where the frame has it, the light from all round of one step, with the table that a rectangle
/// and that light need, `bytes` in all, in memory that the CPU fills.
std::uint64_t bytes(const FrameData&);
/// The camera of `step` for a view of this width, in the light of step `light`.
void put(const FrameData&, std::uint32_t step, std::uint32_t light, std::uint32_t width, std::byte* to);
/// lit.slang's Lit, which a pass with `uses` writes before the view's Shaded.
inline constexpr std::uint32_t kHeadWords = 16;  // of 8 bytes
std::vector<std::uint64_t> head(const graph::RecordContext&, const gpu::PassEncoder&, const FrameData&, std::uint64_t camera);

}  // namespace palladion::render::view3d::lit_step
