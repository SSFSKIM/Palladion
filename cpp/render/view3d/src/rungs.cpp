#include "palladion/render/view3d/rungs.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>

#include "palladion/graph/graph.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/rows/layout.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/shapes/form.h"
#include "palladion/render/shapes/groups.h"
#include "palladion/shaders/pld_view3d_shaders.h"

namespace palladion::render::view3d {
namespace {

using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;
constexpr U kFold = 32768, kRows = 64;  // copy_rungs.slang's
static_assert(sizeof(abi::RungPush) == shaders::push::copy_rungs::gPush::size);
static_assert(shapes::kRungs == 3 && shapes::kFormBits == 28);

const FrameData& view_of(const void* frame) {
  const auto& v = regions::FrameContext::from(frame).producers.view;
  if (!v) throw std::invalid_argument("engine.copy_rungs: the frame context holds no view");
  return *v;
}

/// Whether a lamp's shadows have hard edges, however far they fall.
bool hard(const scene::Lamp& l) {
  return l.casts_shadows && (l.kind == schema::LightKind::Directional ? l.angular_size < 1 / 512.f : std::max(l.width, l.height) <= 0);
}

Fragment plan(const NodeShape& node) {
  constexpr U cs = gpu::kStageCompute;
  Fragment f;
  PassTemplate p;
  p.name = "copies.rungs";
  p.uses = {{SlotRef::output(Port::Main), gpu::Access::Write, cs}};
  if (!node.inputs[1].empty()) p.uses.push_back({SlotRef::input(1, 0), gpu::Access::Read, cs});
  for (U k = 0; k < node.inputs[0].size(); ++k) p.uses.push_back({SlotRef::input(0, std::int32_t(k)), gpu::Access::Read, cs});  // last
  // Provisional: engine.copies' fixed term and a sixth of what a unit of it takes at eight steps.
  p.cost = Cost{Cost::Fs::fs(25'000'000'000), Cost::Fs::fs(8'000'000), {}};
  p.cut = CutAxis{"units", 1, std::nullopt};
  f.slots = {{"draws", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
  p.uses.insert(p.uses.begin(), {SlotRef::own(0), gpu::Access::Read, cs});
  p.table = 0;
  f.passes.push_back(std::move(p));
  return f;
}

Sizes sizes(const SizeContext& c) {
  Sizes s;
  try {
    const Rungs all = Rungs::of(view_of(c.frame));
    if (c.nodes.front()->inputs[0].size() != all.works.size()) s.error = "engine.copy_rungs: the frame's rows are not the node's inputs";
    s.counts = {{"units", std::max(all.units, 1u), std::nullopt}};
    s.slots = {std::max<Bytes>(all.draws.size(), 1) * sizeof(abi::RungDraw)};
  } catch (const std::exception& e) {
    s.error = e.what();
  }
  return s;
}

void record(RecordContext& c) {
  const Rungs all = Rungs::of(view_of(c.frame));
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const TableRow row = c.table(*e);
  if (row.bytes.empty()) return;  // the recording is refused
  const bool formed = c.uses.size() > 2 + all.works.size();
  const auto rows_at = [&](U work) { return e->address(c.uses[c.uses.size() - all.works.size() + work][0]); };
  for (std::size_t i = 0; i < all.draws.size(); ++i) {
    const Rungs::Draw& d = all.draws[i];
    abi::RungDraw to = d.draw;
    if (d.work != UINT32_MAX) {
      const rows::Layout l = rows::layout_of(*all.works[d.work]);
      to.which = rows_at(d.work) + 4 * l.which_of(l.steps / 2), to.matrices = rows_at(d.work) + 4 * l.matrices_of(l.steps / 2);
    }
    if (formed && d.forms != UINT64_MAX) to.forms = e->address(c.uses[2][0]) + 4 * d.forms;
    std::memcpy(row.bytes.data() + i * sizeof to, &to, sizeof to);
  }
  const abi::RungPush push{row.address, e->address(c.uses[1][0]), all.per_metre, all.flat, all.most, U(all.draws.size()), U(c.chunk.begin), std::min(U(c.chunk.end), all.units), all.focal, 0};
  if (push.base < push.end) {
    const U n = push.end - push.base;
    e->dispatch(c.pipelines[0], &push, sizeof push, std::min(n, kFold), (n + kFold - 1) / kFold);
  }
  e->end();
}

}  // namespace

Rungs Rungs::of(const FrameData& view) {
  Rungs out;
  const scene::FrameDescription& f = *view.source;
  const scene::Scene3& s = *f.scene3;
  out.works = shapes::coarser_works(s);
  const scene::CameraStep& cam = f.view->steps.at(f.view->steps.size() / 2);
  const scene::Mat4& w = cam.view_from_world;  // which may be larger or smaller, too
  const double height = f.picture_height, aspect = double(view.width) / view.height;
  if (cam.projection == schema::Projection::Perspective) {
    const double t = std::tan(double(cam.vertical_fov) / 2), across = t * (aspect + 2 * std::abs(cam.shift[0])), up = t * (1 + 2 * std::abs(cam.shift[1]));
    // Towards the picture's corner a metre across the way to it is more pixels than in the middle, by the square of the way's length there.
    out.focal = float(height / (2 * t));
    out.per_metre = float(height / (2 * t) * (1 + across * across + up * up));
  } else {
    out.flat = float(height / cam.ortho_height);
  }
  if (std::ranges::any_of(s.lamps, hard)) out.most = kMostOffHard;
  const std::vector<shapes::FormWords> words = shapes::copy_words(f), stated = shapes::forms_table(s);
  for (const shapes::FormWords& at : words) {
    const scene::Draw3& draw = s.draw(at.draw);
    Draw d{};
    d.draw.rows = at.rows, d.draw.first_unit = out.units, d.draw.first = U(at.first);
    if (const shapes::FormWords* of = shapes::words_of(stated, at.draw)) d.forms = of->first;
    if (scene::coarsens(draw)) {
      d.work = U(std::ranges::find(out.works, draw.copied->places->hash, [](const auto& x) { return x->hash; }) - out.works.begin());
      d.draw.child = draw.copied->child;
      const scene::Mat4 space = scene::seen_from(draw.model.at(draw.model.size() / 2), s.origin), &below = draw.copied->below.at(draw.copied->below.size() / 2);
      const PackedMesh& mesh = view.mesh(at.draw);
      std::array<double, 3> middle, half;
      for (int k = 0; k < 3; ++k) middle[k] = (double(mesh.bounds.lo[k]) + mesh.bounds.hi[k]) / 2, half[k] = (double(mesh.bounds.hi[k]) - mesh.bounds.lo[k]) / 2;
      for (int r = 0; r < 3; ++r) {
        double m = below[12 + r];
        double at = w[12 + r], side = 0;
        for (int k = 0; k < 3; ++k) {
          double to = 0;
          for (int j = 0; j < 3; ++j) to += double(w[4 * j + r]) * space[4 * k + j];
          at += double(w[4 * k + r]) * space[12 + k];
          d.draw.space[3 * r + k] = float(to), d.draw.below[3 * r + k] = below[4 * k + r];
          m += double(below[4 * k + r]) * middle[k], side += std::abs(double(below[4 * k + r])) * half[k];
        }
        d.draw.at[r] = float(at), d.draw.middle[r] = float(m), d.draw.half[r] = draw.copied->thins ? float(side) : 0;
      }
      double most = 0;
      for (int c = 0; c < 4; ++c) {  // the other four are as far
        double l = 0;
        for (int r = 0; r < 3; ++r) {
          const double x = below[r] * half[0] + (c & 1 ? -1.0 : 1.0) * below[4 + r] * half[1] + (c & 2 ? -1.0 : 1.0) * below[8 + r] * half[2];
          l += x * x;
        }
        most = std::max(most, l);
      }
      d.draw.reach = float(std::sqrt(most) * (1 + 1e-6));
      for (std::size_t k = 0; k < shapes::kRungs; ++k) d.draw.far[k] = mesh.rungs[k].count ? mesh.rungs[k].far : std::numeric_limits<float>::infinity();
    }
    out.units += (at.rows + kRows - 1) / kRows, out.words += at.rows;
    out.draws.push_back(d);
  }
  return out;
}

void register_rungs_kind(Registry& r) {
  NodeKind k;
  k.id = shapes::kRungKind;
  k.stage = Stage::Data;
  k.conversion = Conversion::None;
  k.scene_form = SceneForm::None;
  PortDecl data;
  data.domain = Domain::Data, data.structure = Structure::Records, data.list = true;
  k.inputs = {data, data};
  k.inputs[0].name = "rows", k.inputs[1].name = "forms";  // the last: one or none
  const auto param = [](std::string name, ParamType type) {
    ParamDecl p;
    p.name = std::move(name), p.type = type;
    return p;
  };
  k.params = {param("view", ParamType::Hash), param("scene3", ParamType::Hash), param("height", ParamType::U32)};
  k.output = fixed(ProductType{Domain::Data, Structure::Records, graph::Coverage::None, {}});
  k.ids = false;
  k.reuse = Reuse::Shared;
  k.stochastic = false;
  k.frame_cache = false;
  shapes::ensure_table_form(r);
  std::string error;
  if (!r.add_kind(std::move(k), &error)) throw std::logic_error("copy_rungs: " + error);
}

void register_rungs(Registry& r) {
  const auto module = shaders::copy_rungs();
  Implementation i;
  i.kind = shapes::kRungKind, i.id = "copy_rungs", i.group = "copies";
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {shapes::kTableForm, "", {{rows::kForm}, {shapes::kTableForm}}};
  i.exec.modules = {module};
  i.exec.pipelines = {gpu::ComputePipelineDesc{module, "copyRungs", "copies.rungs"}};
  i.exec.plan = [](std::span<const NodeShape> nodes, const PlanContext&) { return plan(nodes.front()); };
  i.exec.sizes = sizes;
  i.exec.outputs = [](const SizeContext& c) {
    Bytes words = 1;  // what `sizes` refuses is laid out at one word, so that its refusal is the one it names
    try {
      words = std::max<Bytes>(words, Rungs::of(view_of(c.frame)).words);
    } catch (const std::exception&) {
    }
    return std::vector<std::vector<Bytes>>{{words * sizeof(U)}};
  };
  i.exec.record = record;
  std::string error;
  if (!r.add_implementation(std::move(i), &error)) throw std::logic_error("copy_rungs: " + error);
  for (const auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore})
    if (!r.prefer(shapes::kRungKind, cls, {"copy_rungs"}, &error)) throw std::logic_error("copy_rungs: " + error);
}

}  // namespace palladion::render::view3d
