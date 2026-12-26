// A record and its reader in little, for what frames share with the frames beside them (graph/neighbours.h): the record is a
// frame's 3D as it is seen, dimmer by its set, and the reader's picture is the mean of the frame's own and the records.
#pragma once
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/graph/neighbours.h"
#include "palladion/graph/registry.h"
#include "palladion/graph/today.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/regions/composite.h"
#include "palladion/shaders/pld_loop_neighbours_check_shaders.h"

namespace palladion::render::source::test {

inline constexpr char kReader[] = "t.share";
inline constexpr char kRecordForm[] = "t.record.v1";  // a picture, that a job of several frames makes ahead of them

namespace share {
using namespace graph;
using U = std::uint32_t;

struct alignas(8) Push {
  U width, height, set, count;
  std::uint64_t shown, picture, records[5];
};

inline Sizes sizes(const SizeContext& c) {
  Sizes s;
  s.counts = {{loop::kPixelsCount, std::uint64_t(c.width) * c.height, c.width}};
  return s;
}
inline Fragment plan(std::span<const NodeShape> shapes, const PlanContext&) {
  PassTemplate p;
  p.name = shapes.front().kind;
  for (U port = 0; port < shapes.front().inputs.size(); ++port)
    for (std::size_t e = 0; e < shapes.front().inputs[port].size(); ++e)
      p.uses.push_back({SlotRef::input(port, std::int32_t(e)), gpu::Access::Read, gpu::kStageCompute});
  p.uses.push_back({SlotRef::output(), gpu::Access::Write, gpu::kStageCompute});
  p.cost.emplace();
  p.cost->fixed = Cost::Fs::fs(50'000'000'000ull);
  p.cost->dispatches = 1;
  p.cost->provenance = Cost::Provenance::Provisional;
  Fragment f;
  f.passes.push_back(std::move(p));
  return f;
}
inline void record(RecordContext& c) {
  auto* e = c.open();
  if (!e) return;
  const Node& n = *c.nodes.front();
  Push p{c.width, c.height, n.params.empty() ? 0 : n.params[0].u, 0, e->handle(c.uses[0][0]), e->handle(c.uses.back()[0]), {}};
  for (std::size_t k = 1; k + 1 < c.uses.size(); ++k) p.records[p.count++] = e->handle(c.uses[k][0]);
  e->dispatch(c.pipelines[0], &p, sizeof p, (c.width + 7) / 8, (c.height + 7) / 8);
  e->end();
}
}  // namespace share

/// `base` with both, which a preset draws once shares() has named them in it.
inline std::shared_ptr<const graph::RegistrySnapshot> add_shares(const graph::RegistrySnapshot& base) {
  using namespace share;
  Registry r(base);
  std::string why;
  const auto require = [&](bool ok) {
    if (!ok) throw std::logic_error(why);
  };
  const PortDecl picture = r.kind(output_kind_id(OutputKind::Rgba8))->inputs.front();
  const auto port = [&](const char* name, bool list, bool others) {
    PortDecl p = picture;
    p.name = name, p.list = list, p.other_frames = others;
    return p;
  };
  const auto add = [&](std::string id, const char* entry, std::vector<PortDecl> inputs, std::vector<ParamDecl> params, Reuse reuse) {
    NodeKind k;
    k.id = id, k.stage = Stage::Frame, k.inputs = std::move(inputs), k.params = std::move(params), k.reuse = reuse;
    k.output = r.kind("engine.composite")->output;
    Implementation i;
    i.kind = i.id = id;
    i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
    i.forms = {id == kRecord ? kRecordForm : regions::kPicture, "", std::vector<std::vector<std::string>>(k.inputs.size(), {regions::kPicture})};
    for (std::size_t p = 1; p < k.inputs.size(); ++p) i.forms.inputs[p] = {kRecordForm};
    const auto module = loop::check::neighbours_check();
    i.exec.modules = {module};
    i.exec.pipelines = {gpu::ComputePipelineDesc{module, entry, i.id}};
    i.exec.plan = plan, i.exec.sizes = sizes, i.exec.record = record;
    require(r.add_kind(std::move(k), &why));
    require(r.add_implementation(i, &why));
    for (const auto cls : i.classes) require(r.leave_out(id, cls, &why));
  };
  Form form = *r.form(regions::kPicture);
  form.id = kRecordForm, form.ahead = true;
  require(r.add_form(form, &why));
  add(kRecord, "csRecord", {port("shown", false, false)}, {{"set", ParamType::U32, 1}}, Reuse::Shared);
  add(kReader, "csShare", {port("shown", false, false), port("own", true, false), port("others", true, true)}, {}, Reuse::Frame);
  return r.freeze();
}

inline void shares(schema::PresetT& p) {
  for (auto& line : p.class_preferences)
    if (line->node == graph::kRecord || line->node == kReader) line->implementations = {line->node};
}

/// `picture` under the reader of `seen`'s record.
inline graph::NodeRef share_of(graph::GraphBuilder& b, graph::NodeRef seen, graph::NodeRef picture) {
  using namespace graph;
  const NodeRef record = b.add(kRecord, {Value::u32(0)}, {{Input::of(seen)}}, kRecordPlace);
  return b.add(kReader, {}, {{Input::of(picture)}, {Input::of(record)}, {}}, "shared.light");
}

/// The frame's picture under its reader, where it has 3D. A step for the whole shutter: with more, the first one's.
inline graph::NodeRef shared(graph::GraphBuilder& b, const scene::FrameDescription& d, std::span<const graph::Input> view, graph::NodeRef picture) {
  using namespace graph;
  if (view.empty() || view[0].from == Input::From::Absent) return picture;
  const NodeRef seen = b.add("engine.composite", {Value::f32s(d.view->background), Value::f32s(d.view->frame_size), Value::u32(std::uint32_t(d.view->look))},
                             {{view[0]}, {Input::absent()}});
  return share_of(b, seen, picture);
}

}  // namespace palladion::render::source::test
