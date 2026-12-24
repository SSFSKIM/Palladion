// AD3: a read of one finished, static layout tree. Run the build through layout
// in memory; nothing is baked beyond that stage, published or looked up by path.
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "palladion/daemon/core/jobs.h"
#include "palladion/daemon/ipc/frame.h"
#include "palladion/daemon/jobs/build.h"
#include "palladion/daemon/wire/measure_generated.h"
#include "hang_report.h"

namespace palladion::daemon::jobs {
namespace {

namespace W = palladion::daemon::wire;
namespace S = palladion::schema;

// PackageBuild::from_wire has checked the composition and parent indices. Only
// the scene's group above the tree and contributors to a leaf (e.g. the paths
// under a Group) have no slots. No pose, track or second root to choose between.
void check_tree(const S::ScenePackage& pkg, std::uint32_t root) {
  const auto& c = *pkg.composition();
  const auto any = [](const auto* v) { return v && v->size(); };
  bool fonts = true;  // the only outside bytes that a layout reads
  for (std::uint32_t i = 0; pkg.blobs() && i < pkg.blobs()->size(); ++i)
    if (const auto* role = pkg.blobs()->Get(i)->role(); !role || role->string_view() != "font") fonts = false;
  if (!fonts || any(c.tracks()) || any(c.layout_poses()) ||
      any(c.reads()) || any(c.narrations()) || any(c.generated()) || any(c.sounds()))
    throw JobError("layout_boxes takes a static layout tree without animation, reads or assets");
  if (c.expr() && c.expr()->nodes())
    for (const auto* e : *c.expr()->nodes())
      if (e->op() == S::ExprOp::Time)
        throw JobError("layout_boxes needs constant layout inputs");

  const auto* nodes = c.nodes();
  const auto container = [](const S::Node& n) { return n.kind_as_FlexContainer() || n.kind_as_GridContainer(); };
  if (!nodes || root >= nodes->size() || !container(*nodes->Get(root)))
    throw JobError("layout_boxes needs a flex or grid root as its first node");
  // Bound recursive walks before the library's own MAX_LAYOUT_DEPTH check,
  // including the Group subtrees measured by the stage before that call.
  std::vector<unsigned> depth(nodes->size());
  for (std::uint32_t i = 0; i < nodes->size(); ++i) {
    const auto& node = *nodes->Get(i);
    if (node.avoid()) throw JobError("layout_boxes does not take avoidance placements");
    if (i <= root) {
      if (node.parent() != std::int32_t(i) - 1 || (i < root && !node.kind_as_Group()))
        throw JobError("layout_boxes expects only scene groups above the layout root");
      continue;
    }
    if (node.parent() < std::int32_t(root)) throw JobError("layout_boxes expects one layout tree");
    const auto parent = std::uint32_t(node.parent());
    depth[i] = depth[parent] + 1;
    if (depth[i] > 64) throw JobError("layout_boxes takes trees at most 64 levels deep");
    if (container(*nodes->Get(parent))) {
      if (node.layout_item() && !node.layout_item()->in_flow())
        throw JobError("layout_boxes takes only items in the flow");
    } else if (container(node)) {
      throw JobError("layout_boxes expects nested containers to be items of their parent container");
    }
    if (!container(node) && !node.kind_as_Group() && !node.kind_as_Path2D() && !node.kind_as_Text() &&
        !node.kind_as_Equation() && !node.kind_as_Glyph() && !node.kind_as_Tracker())
      throw JobError("layout_boxes takes only layout items and their geometry");
  }
}

std::vector<W::MeasuredBox> measure(ir::PackageBuild& build, const flatbuffers::Vector<std::uint32_t>& nodes,
                                    ir::Diagnostics& d, std::vector<W::LayoutInk>& ink, const std::filesystem::path& blobs) {
  LayoutMeasurement measurement;
  auto& root = measurement.root;
  root.node = nodes.Get(0);
  check_tree(build.view(), root.node);
  if (!ir::validate_stage(build, d) || !typeset_stage(build, d, blobs) || !glyph_stage(build, d) ||
      !ir::solve_stage(build, d) || !ir::resolve_stage(build, d) || !layout_stage(build, d, &measurement) || d.has_errors())
    return {};

  const auto& pkg = build.object();
  if (!root.min || !pkg.baked || pkg.baked->layout.size() + 1 != nodes.size())
    throw JobError("layout_boxes needs the root and every item of the layout exactly once");
  // Layout writes in flow order, not necessarily source order. Consume each
  // box exactly once; this also excludes a Group item's unslotted descendants.
  std::vector<const S::LayoutBoxT*> by_node(pkg.composition->nodes.size());
  by_node[root.node] = &root;
  for (const auto& box : pkg.baked->layout) by_node[box->node] = box.get();
  std::vector<W::MeasuredBox> boxes;
  boxes.reserve(nodes.size());
  for (const auto i : nodes) {
    if (i >= by_node.size() || !by_node[i])
      throw JobError("layout_boxes: repeated or unplaced node " + std::to_string(i));
    const S::LayoutBoxT& b = *std::exchange(by_node[i], nullptr);
    boxes.emplace_back(b.min->x(), b.min->y(), b.max->x(), b.max->y(), b.origin->x(), b.origin->y(), b.baseline);
  }
  for (const auto& b : measurement.text_ink) ink.emplace_back(b.node, b.x0, b.y0, b.x1, b.y1);
  return boxes;
}

JobReply layout_boxes(const JobRequest& q) {
  if (q.resources.size() != 1) throw JobError("layout_boxes takes one wire container as its only resource");
  const auto* nodes = flatbuffers::GetRoot<W::LayoutRequest>(q.payload.data())->nodes();
  if (!nodes || !nodes->size()) throw JobError("layout_boxes needs a root node");
  constexpr auto budget = ipc::kMaxMessageBytes - 1024;  // allow for the Result envelope
  if (nodes->size() > budget / sizeof(W::MeasuredBox)) throw JobError("layout_boxes reply would exceed one frame");

  ir::Diagnostics d;
  std::vector<W::MeasuredBox> boxes;
  std::vector<W::LayoutInk> ink;
  const detail::HangReport hang(q.hung);
  if (auto build = ir::PackageBuild::from_wire(q.resources[0], d)) boxes = measure(*build, *nodes, d, ink, q.roots.blobs);
  flatbuffers::FlatBufferBuilder fbb;
  std::vector<std::string> diagnostics;
  for (const auto& x : d.items()) diagnostics.push_back(x.to_json());
  fbb.Finish(W::CreateLayoutReply(fbb, fbb.CreateVectorOfStructs(boxes), fbb.CreateVectorOfStrings(diagnostics),
                                  fbb.CreateVectorOfStructs(ink)));
  if (fbb.GetSize() > budget) throw JobError("layout_boxes reply would exceed one frame");
  JobReply reply;
  reply.payload.assign(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
  return reply;
}

void register_layout_boxes(JobRegistry& registry) {
  registry.add_flatbuffer<W::LayoutRequest>("layout_boxes", Replay::Yes, layout_boxes, Lane::Processor);
}

}  // namespace

PALLADION_DAEMON_JOBS(register_layout_boxes);

}  // namespace palladion::daemon::jobs
