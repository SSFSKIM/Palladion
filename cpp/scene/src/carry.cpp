// D19 at open (the plan's D19): which nodes are under the view group, which of them are read nodes,
// and whether the decision holds for the package. What validation promises is checked here, not
// assumed (D19's fourth trap): over the live reads, a World or box read of the group or of a node
// under it that is not framed at the group or below, a box read of a node that holds the group, and
// a read whose channel N1 has no rule for; and a node under the group of a kind outside validation's
// allow-list. Any of them turns the decision off for the package (D3: unknown means sound), and the
// package then runs as at M3b. A package holding one cannot be opened today (the evaluator's
// preparation refuses it first), so the fall-back is shown by OpenOptions::unknown_read.
#include <string>

#include "program.h"

namespace palladion::scene::detail {

namespace {

using C = S::ReadChannel;

/// Validation's allow-list under the view group (validate.cpp check_view_group): groups, 2D draws,
/// trackers, definitions and layout containers, Screen content all.
bool allowed_under_group(const eval::NodePrep& p) {
  switch (p.kind) {
    case S::NodeKind::Group:
    case S::NodeKind::Path2D:
    case S::NodeKind::Text:
    case S::NodeKind::Equation:
    case S::NodeKind::Glyph:
    case S::NodeKind::Tracker:
    case S::NodeKind::GradientStop:
    case S::NodeKind::StopList:
    case S::NodeKind::ColorScale:
    case S::NodeKind::LinearGradient:
    case S::NodeKind::RadialGradient:
    case S::NodeKind::SoftPicture:
    case S::NodeKind::ImagePaint:
    case S::NodeKind::Shader:
    case S::NodeKind::Inside:
    case S::NodeKind::ShaderValue:
    case S::NodeKind::FieldPaint:
    case S::NodeKind::FieldSet:
    case S::NodeKind::Form:
    case S::NodeKind::FormLamp:
    case S::NodeKind::FormPaint:
    case S::NodeKind::FormLight:
    case S::NodeKind::RestMesh:
    case S::NodeKind::Edge:
    case S::NodeKind::EdgePlace:
    case S::NodeKind::Table:
    case S::NodeKind::SampledField:
    case S::NodeKind::Wind:
    case S::NodeKind::Pin:
    case S::NodeKind::Vent:
    case S::NodeKind::Bake:
    case S::NodeKind::Footage:
    case S::NodeKind::Rig:
    case S::NodeKind::FlexContainer:
    case S::NodeKind::GridContainer:
      return p.embedding == S::Embedding::Screen;
    case S::NodeKind::Copies:
      return p.embedding == S::Embedding::Screen && p.flat_copies();
    default:
      return false;
  }
}

}  // namespace

Carry carry_of(const EvalImpl& e, const OpenOptions& options) {
  Carry c;
  const std::size_t count = e.nodes.size();
  c.group = e.view_group;
  if (c.group == eval::kWorldFrame || c.group >= count) return c;  // no view group: nothing to carry
  c.under.assign(count, 0);
  c.read_node.assign(count, 0);
  std::vector<char> above(count, 0);  // the group's ancestors (validation's "holds the group")
  for (std::int32_t a = e.nodes[c.group].parent; a >= 0; a = e.nodes[std::size_t(a)].parent) above[std::size_t(a)] = 1;
  for (std::uint32_t i = 0; i < count; ++i) c.under[i] = e.nodes[i].in_view;  // strictly below the group
  auto off = [&](OpenCounts::Carry why, std::string what) {
    if (c.off != OpenCounts::Carry::On) return;  // the first reason found is the one named
    c.off = why;
    c.why = std::move(what);
  };
  c.off = OpenCounts::Carry::On;
  if (options.every_step_varies) off(OpenCounts::Carry::EveryStep, "every step is treated as varying (D5's oracle mode)");
  if (options.carry_off) off(OpenCounts::Carry::Switched, "turned off by OpenOptions::carry_off");
  if (!e.layers.empty()) off(OpenCounts::Carry::Layers, "node " + std::to_string(e.layers[0].node) + " stands before the camera in ways of its own");
  for (std::uint32_t i = 0; i < count; ++i)
    if (c.under[i] && !allowed_under_group(e.nodes[i]))
      off(OpenCounts::Carry::KindUnderGroup,
          "node " + std::to_string(i) + " under the view group is of a kind or embedding outside validation's allow-list");
  // The live reads (those a step takes in a frame; a captured read is taken at a clip's start by the
  // evaluator's own computations, in a scene of its own, never a worker's).
  std::vector<char> live(e.read_entries.size(), 0);
  for (const eval::EvalStep& step : e.order)
    for (std::uint32_t r : step.reads)
      if (r < live.size()) live[r] = 1;
  for (std::uint32_t r = 0; r < live.size(); ++r) {
    if (!live[r]) continue;
    const EvalImpl::ReadEntry& x = e.read_entries[r];
    const std::string at = "read " + std::to_string(r) + " (of node " + std::to_string(x.node) + ")";
    const bool test_unknown = options.unknown_read >= 0 && std::uint32_t(options.unknown_read) == r;
    const bool known = !test_unknown && (x.channel == C::Property || x.channel == C::World ||
                                         x.channel == C::AnchorBox || x.channel == C::PointsBox || x.channel == C::Seen || x.channel == C::PlaceIn);
    if (!known) {
      off(OpenCounts::Carry::UnknownChannel, at + ": a channel N1 has no rule for");
      continue;
    }
    // A Seen read takes the group's own world, which is always exact, and a node's own properties; a PlaceIn read what
    // lies below the group.
    if (x.channel == C::Property || x.channel == C::Seen || x.channel == C::PlaceIn || x.node >= count) continue;
    const bool box = x.channel != C::World;
    if (box && above[x.node]) {
      off(OpenCounts::Carry::BoxAboveGroup, at + ": a box read of a node that holds the view group");
      continue;
    }
    if (x.node != c.group && !c.under[x.node]) continue;
    const std::uint32_t f = x.frame;
    if (f != eval::kWorldFrame && f < count && (f == c.group || c.under[f])) continue;
    off(OpenCounts::Carry::ReadNotFramed, at + ": a World or box read under the view group not framed at the group or "
                                               "below it");
  }
  if (c.off != OpenCounts::Carry::On) return c;
  // Every world read under the group needs exact values all the way up to it.
  const auto mark = [&](std::uint32_t i) {
    for (std::int32_t m = std::int32_t(i); m >= 0 && std::uint32_t(m) != c.group && !c.read_node[std::size_t(m)];
         m = e.nodes[std::size_t(m)].parent)
      c.read_node[std::size_t(m)] = 1;
  };
  for (std::uint32_t i = 0; i < count; ++i) {
    const eval::NodePrep& p = e.nodes[i];
    if (c.under[i] && (p.samples_curve() || p.clipped_curve || p.lattice)) mark(i);  // E3, W4, W5
    if (p.space_lines && p.space_lines->maker != eval::kNone) {
      const auto frame = e.pkg->composition()->nodes()->Get(p.space_lines->maker)->kind_as_Shader()->frame();
      if (frame < count && c.under[frame]) mark(frame);  // W9: the maker's frame, not the line's own
    }
  }
  return c;
}

}  // namespace palladion::scene::detail

namespace palladion::scene {

const char* carry_name(OpenCounts::Carry c) {
  switch (c) {
    case OpenCounts::Carry::NoViewGroup: return "no_view_group";
    case OpenCounts::Carry::On: return "on";
    case OpenCounts::Carry::EveryStep: return "every_step";
    case OpenCounts::Carry::Switched: return "switched_off";
    case OpenCounts::Carry::ReadNotFramed: return "read_not_framed";
    case OpenCounts::Carry::BoxAboveGroup: return "box_above_group";
    case OpenCounts::Carry::KindUnderGroup: return "kind_under_group";
    case OpenCounts::Carry::UnknownChannel: return "unknown_channel";
    case OpenCounts::Carry::Layers: return "layers";
  }
  return "unknown";
}

}  // namespace palladion::scene
