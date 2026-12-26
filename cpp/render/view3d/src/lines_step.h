// The lines of a frame whose shutter is looked up in few views (shutter.h): the passes that engine.shutter and
// engine.shutter.lookup have for them. No view has them. Each straight piece is drawn once, as large as the area that it sweeps in
// the whole shutter (ViewLines::of with `whole`), once the node knows what its tiles look up and before it makes the picture; what
// hides a piece while it passes a pixel is asked of the views at that moment (shaders/regions/shutter_lines.slang). The picture's kernels
// lay what the pixel gets of them over the light of the shutter.
//
// Known: what is transparent lies wholly before a line at a pixel or wholly behind it, and lines do not hide one another by
// what is between them.
#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "palladion/graph/exec.h"
#include "palladion/render/view3d/lines.h"
#include "shutter_step.h"

namespace palladion::render::view3d::lines_step {
using shutter_step::Address;
using shutter_step::U;

/// The pictures of the lines that are light and of those that are shown as they are: one for each quarter of the shutter, and one for all of
/// it (lines.h.slang's LINE_PARTS); and in a node whose views are given, how the draws move in them.
inline constexpr U kParts = 4;
enum Slot : U { Light, LightMore = Light + kParts, Shown, ShownMore = Shown + kParts, kSlots, Motions = kSlots, kGivenSlots = Motions + shutter_step::kViews };
enum Which : U { DrawLight, DrawShown, Refs, Mean, kPasses };  // Mean: where the pictures are given out
constexpr const char* kNames[] = {"lines.light", "lines.shown", "lines.refs", "lines.mean"};
/// Which of the surfaces' products is the lines'; none where the frame has none.
std::optional<U> product_of(const graph::NodeShape&, U port);
inline bool has(const graph::NodeShape& n, U port) { return product_of(n, port).has_value(); }

/// Where the node has what the passes read.
struct Where {
  graph::SlotRef tables, values, refs, lists, kinds;
  std::array<graph::SlotRef, 2> motions;  // of the draws in each view
  std::optional<std::array<graph::SlotRef, 2>> depths;  // of the views' samples; none where the views are given
  graph::SlotRef lines;                   // the product
  U first = 0;                            // of the slots above
  bool given_out = false;                 // the pictures of the whole shutter are the node's product (loop::kLinedPicture), and none of its slots
  graph::SlotRef picture(U s) const {
    if (!given_out) return graph::SlotRef::own(first + s);
    const U kind = s < Shown ? 0 : 1, part = s - (kind ? U(Shown) : U(Light));
    return part < kParts ? graph::SlotRef::own(first + kParts * kind + part) : graph::SlotRef::output(graph::Port::Main, 2 + 2 * kind);
  }
  graph::SlotRef mean(bool shown) const { return graph::SlotRef::output(graph::Port::Main, shown ? 3 : 1); }
  U own() const { return first + (given_out ? 2 * kParts : U(kSlots)); }  // the first of the other slots
};
void add_slots(graph::Fragment&, const Where&, bool given);
/// `reads`: what the kernels look the views up in, and the cards; their stage is set here.
graph::PassTemplate pass(Which, const Where&, std::vector<graph::UseTemplate> reads);
/// What a kernel of the picture reads of them.
void picture_uses(graph::PassTemplate&, const Where&);
void sizes(const graph::SizeContext&, const Where&, bool given, graph::Sizes&);
/// Of a node whose views are given.
void upload(const graph::CpuContext&, const Where&);
/// `pipeline`: for a drawing pass one of pipelines(), for Refs csOverlays, for Mean csLinesMean.
void record(graph::RecordContext&, Which, const Where&, gpu::Pipeline* pipeline, U flags);

inline constexpr Address kRefBytes = 96;  // shutter.slang's LinedRef, after its CardsRef
inline constexpr U kLined = 128, kCarded = 256;  // flags
/// One for each of `modules`, by the lights of the views.
std::vector<gpu::RenderPipelineDesc> pipelines(std::span<const std::shared_ptr<const gpu::ShaderModule>> modules);

}  // namespace palladion::render::view3d::lines_step
