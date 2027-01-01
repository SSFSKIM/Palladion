// engine.copies: which copies of a frame's things (scene::Copied, package.fbs Copies) its picture can show, worked out on
// the GPU from the rows' values (engine.rows): one compacted list for all steps of the shutter, in the order of the draws
// and of their rows. A Data-stage node. A cross-lane contract: its terms enter the kind's hash.
//
//   Input `rows`: the products of engine.rows (rows.v1) that FrameData names, in Copies::works' order.
//   Input `boxes`: engine.form_boxes of each group of posed meshes that has copied ones (shapes/groups.h), in the groups' order.
//   Input `forms`: engine.copy_forms, where the frame has it.
//   Parameters, values: `view`, `scene3`, their hashes; `width`, `height`, and `margin`: the pixels past the picture's edges
//   that something is still asked for, or kEverywhere, where what is out of sight is listed too.
//   Output, form copies.v1, in bytes, by CopiesLayout: an indirect draw's four words for each of four kinds (opaque ones,
//   those with holes, those that fade, glass), and twice more (abi::kCopiesFacing); the chunks (shaders/view3d/shade.slang) of each kind
//   from chunk Copies::first_chunk on, each an abi::Chunk whose place is one of these; and for every step the place of every copy that is shown,
//   an abi::Place; and, where copies have colours or a finish of their own, an abi::Look for each place; and where one of them
//   wears a package's shader, CopyHead::own_stride words for each place: its draw, and then the numbers of the row that the
//   shader is called with (scene::Copied::params), as the table has them. How many places there are is word kCopiesShown.
//
// A copy is left out where at no step any sample of the picture lies in its box. So the list is a view's own: another
// camera's picture, a lamp's or a mirror's, asks for a list of its own. The box of a mesh whose points are made for the frame is its
// form's (eval::RowForms), over the whole shutter; and a copy's chunks lead to that form's points (abi::Chunk::points).
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "palladion/eval/tables.h"
#include "palladion/graph/graph.h"
#include "palladion/graph/registry.h"
#include "palladion/render/view3d/abi.h"
#include "palladion/render/view3d/view.h"

namespace palladion::render::view3d {

inline constexpr char kCopies[] = "engine.copies", kCopiesForm[] = "copies.v1";
/// The most rows that one frame's copied draws may have together, in units of 64.
inline constexpr std::uint32_t kMostCopyUnits = 65536;
/// The margin of a list that leaves no copy out for where it lies: a view that draws a lamp's shadows from its own list needs what throws them.
inline constexpr std::uint32_t kEverywhere = UINT32_MAX;

struct Copies {
  /// What the node works out for this view of the frame. Throws std::invalid_argument for copies that it cannot draw.
  static std::shared_ptr<const Copies> of(std::shared_ptr<const FrameData> view, std::uint32_t margin);

  /// The one that a recording's frame holds of this view (regions::Producers::copies). Throws std::invalid_argument where there is none.
  static const Copies& of_frame(const void* frame, const FrameData& view);
  /// Where in the product the places of one of the shutter's steps are, in bytes.
  std::uint64_t places_of(std::uint32_t step) const {
    return 4 * std::uint64_t(head.places_at) + std::uint64_t(step < steps ? step : steps - 1) * head.places * sizeof(abi::Place);
  }

  /// What copied.slang reads the places by: those of a view at step `now`, and at up to eight others.
  abi::CopiedPlaces seen_at(std::uint32_t now, std::span<const std::uint32_t> then, bool between = false) const;

  std::shared_ptr<const FrameData> view;
  std::uint32_t margin = 0, steps = 1;
  std::vector<std::shared_ptr<const eval::RowWork>> works;  // each once, in the order of the draws (rows::copies_works_of)
  struct Draw {
    abi::CopyDraw draw;   // without its addresses
    std::uint32_t work;   // whose rows
    std::uint32_t values = UINT32_MAX;  // of which work the parts of its look are that each copy has its own of
    std::uint32_t boxes = UINT32_MAX, box = 0;  // of what is posed for the frame: which of the inputs has its forms' boxes, and which box there is the first one's
    std::uint64_t forms_from = 0;               // where its copies have words of their own (shapes/form.h), the first of them
    bool worded = false;
  };
  std::vector<Draw> draws;  // by kind and then as in the scene
  abi::CopyHead head;
  std::vector<abi::CopyStep> places;  // draw after draw, each at every step
  std::uint32_t chunks() const { return head.first_chunk[4]; }  // the most there may be
  std::uint64_t bytes() const { return 4 * (std::uint64_t(head.places_at)) + std::uint64_t(steps) * head.places * sizeof(abi::Place) + (looks ? head.places * sizeof(abi::Look) : 0) + (4 * std::uint64_t(head.places) * head.own_stride + 15) / 16 * 16; }
  std::vector<abi::CopyParam> params;  // draw after draw, in the order of scene::Copied::params
  std::uint32_t boxes = 0;       // how many of the scene's posed groups have copied members: the elements of the second input
  bool formed = false;           // whether the frame has a table of forms, the third input
  bool looks = false;  // whether some copies have their own
};

/// The node for a view of a description that copies something, of a picture of this size, with the tables' values that it reads.
graph::NodeRef add_copies(graph::GraphBuilder&, const scene::FrameDescription&, std::uint32_t width, std::uint32_t height, std::uint32_t margin);
/// Declares the kind and its form.
void register_copies_kind(graph::Registry&);
void register_copies(graph::Registry&);
/// What a view's list of surfaces is made of: engine.expr_surface's products, one for each group, then engine.lines', the maps of
/// the views that surfaces and shaders show (pictures/map.h, scene::FrameDescription::maps) and engine.copies'.
std::vector<std::string> surface_forms();
void ensure_surface_forms(graph::Registry&);

}  // namespace palladion::render::view3d
