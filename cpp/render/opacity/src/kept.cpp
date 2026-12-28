#include "palladion/render/opacity/kept.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <optional>
#include <stdexcept>

#include "palladion/render/opacity/opacity.h"
#include "palladion/render/opacity/rounds.h"
#include "palladion/render/package/node.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/view3d/takes.h"
#include "palladion/render/view3d/view.h"
#include "palladion/scene/moments.h"
#include "palladion/shaders/pld_opacity_shaders.h"

namespace palladion::render::opacity {
namespace {
using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;
using enum gpu::Access;

// opacity/kept.slang's and rays/kept_places.slang's.
struct PlacesPush {
  Bytes asks;
  U draw, instance, at, cells, shift, triangles, count, across, moment, pad;
};
struct KeepPush {
  Bytes words, to;
  U count, across;
};
static_assert(sizeof(PlacesPush) == shaders::push::kept::gPlaces::size && sizeof(KeepPush) == shaders::push::kept::gKeep::size);
struct Row {
  U at = 0, cells = 0, shift = 0, triangles = 1, copies = 1, rows = 1, first[kKeptScenes] = {};
};
static_assert(sizeof(Row) == 36);

constexpr U kThreads = 64, kMostGroups = 32768;
constexpr char kPlaces[] = "opacity.places", kKeep[] = "opacity.keep", kRows[] = "opacity.kept rows", kClear[] = "opacity.clear";
enum Slot : U { Rows, Words, kOwn };  // and then Asked's
enum Param : U { kView, kScene, kFirstScene };

/// What a frame's node asks. The same from its description and its casters wherever it is made.
struct Plan {
  struct Asked {
    U draw = 0, instance = 0;
    Places places;
    Bytes at = 0;  // of all places
  };
  std::vector<U> head;  // by draw where its row begins, in words; then the rows
  std::vector<Asked> asked;
  Bytes places = 0, entries = 1;  // of all; and the most of one shader
  U moment = 0;
  std::vector<const rays::Casters*> scenes;  // the first alone is asked about
  Bytes begins() const { return (head.size() * sizeof(U) + 15) / 16 * 16; }
  Bytes bytes() const { return begins() + (places + 3) / 4 * 4; }
};

U triangles_of(const scene::Draw3& d, U i, const view3d::FrameData& view) {
  switch (d.kind) {
    case scene::Draw3::Kind::Mesh: return view.mesh(i).index_count / 3;
    case scene::Draw3::Kind::Shape: return d.shape->triangles;
    default: return 2 * (std::max(d.kernel.u_samples, 1u) - 1) * (std::max(d.kernel.v_samples, 1u) - 1);
  }
}

Plan plan_of(const Node& n, const void* frame) {
  const auto& context = regions::FrameContext::from(frame).producers;
  if (!context.view || !context.rays || !context.shaders) throw std::invalid_argument("opacity: the frame's data has no view, casters or shaders to ask");
  const scene::FrameDescription& d = *context.view->source;
  const scene::Scene3& s = *d.scene3;
  Plan p;
  p.moment = scene::scene3_steps(d) > 1 ? rays::kMoments / 2 : 0;
  std::array<const rays::Casters*, kKeptScenes> scenes{};
  for (U k = 0; k < kKeptScenes; ++k)
    if (const ir::Hash& key = n.params[kFirstScene + k].hash; key != ir::Hash{}) scenes[k] = &context.rays->casters(key);
  if (!scenes[0]) throw std::invalid_argument("opacity: a node of no structure");
  p.scenes = {scenes[0]};
  // Which instance a draw stands in then, or if in none, in the last.
  const rays::Casters& all = *scenes[0];
  std::map<U, U> stands;
  for (const bool any : {true, false})
    for (U k = 0; k < all.placed.size(); ++k) {
      if (!any && !(all.placed[k].index >> 24 >> p.moment & 1)) continue;
      for (U i = all.placed[k].index & 0xffffffu; i != ~0u; i = i < all.next.size() ? all.next[i] : ~0u)
        if (scene::shader_fades(s.draw(i))) stands[i] = k;
    }
  // Copies of one table stand by one another in every structure, and a row at one place of each such run.
  const auto run_of = [&](const rays::Casters& in, U draw) -> const rays::CopiesOf* {
    const rays::CopiesOf* found = nullptr;
    for (const rays::CopiesOf& c : in.copies)
      if ((c.index & 0xffffffu) == draw && (!found || (c.index >> 24 >> p.moment & 1))) found = &c;
    return found;
  };
  p.head.assign(s.draw_count, 0);
  struct One {
    U draw, instance, triangles, rows;
    std::size_t row, code;
  };
  std::vector<One> ones;
  std::vector<ir::Hash> codes;
  std::vector<Row> rows;
  s.each_draw([&](U i, const scene::Draw3& w) {
    if (!scene::shader_fades(w)) return;
    One o{i, 0, triangles_of(w, i, *context.view), 1, rows.size(), 0};
    Row r;
    if (w.copied) {
      const rays::CopiesOf* run = run_of(all, i);
      if (!run) return;
      o.instance = run->first, o.rows = r.rows = std::max(run->rows, 1u);
      for (U k = 0; k < kKeptScenes; ++k) {
        if (!scenes[k]) continue;
        const rays::CopiesOf* its = run_of(*scenes[k], i);
        if (!its) continue;
        U first = ~0u;
        for (const rays::CopiesOf& c : scenes[k]->copies)
          if (scenes[k]->works[c.work]->hash == all.works[run->work]->hash) first = std::min(first, c.first);
        r.first[k] = first;
      }
    } else if (const auto at = stands.find(i); at != stands.end()) {
      o.instance = at->second;
    } else {
      return;
    }
    p.head[i] = U(p.head.size() + rows.size() * (sizeof(Row) / sizeof(U)));
    const bool view_has = w.kind == scene::Draw3::Kind::Mesh || context.view->view3d.list->surface(i);
    if (says(w, context.shaders->package()) && o.triangles && view_has) {
      o.code = std::size_t(std::ranges::find(codes, w.shader->program) - codes.begin());
      if (o.code == codes.size()) codes.push_back(w.shader->program);
      ones.push_back(o);
    } else {
      r.at = view3d::takes(w.material.base_color[3]);
    }
    rows.push_back(r);
  });
  // The lists of all shaders are as long as the longest: so each shader has as many places as the others.
  std::vector<Bytes> left(codes.size(), codes.empty() ? 0 : kMostPlaces / codes.size()), many(codes.size()), of(codes.size());
  for (const One& o : ones) ++many[o.code];
  std::ranges::stable_sort(ones, {}, [](const One& o) { return std::pair(Bytes(o.triangles) * o.rows, o.draw); });
  for (const One& o : ones) {
    const Places places = Places::of(std::max<Bytes>(left[o.code] / many[o.code]--, 1), o.triangles, o.rows);
    left[o.code] -= std::min(left[o.code], places.count()), of[o.code] += places.count();
    Row& r = rows[o.row];
    r.cells = places.cells, r.shift = places.shift, r.triangles = places.triangles, r.copies = places.copies;
    r.at = U(p.places);
    p.asked.push_back({o.draw, o.instance, places, p.places});
    p.places += places.count();
  }
  for (const Bytes b : of) p.entries = std::max(p.entries, b);
  p.head.resize(p.head.size() + rows.size() * (sizeof(Row) / sizeof(U)));
  for (Row& r : rows)
    if (r.cells) r.at += U(p.begins());
  if (!rows.empty()) std::memcpy(p.head.data() + s.draw_count, rows.data(), std::span(rows).size_bytes());
  return p;
}

struct Impl {
  std::shared_ptr<const Asked> asked;
  U places = 0, keep = 0;  // pipelines

  Fragment plan(std::span<const NodeShape> nodes, const PlanContext&) const {
    constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
    const NodeShape& n = nodes.front();
    const SlotRef out = SlotRef::output(), words = SlotRef::own(Words), work = SlotRef::own(kOwn + Asked::Work);
    Fragment f;
    f.cpu = true;
    f.slots = {{"kept rows", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"kept words"}};
    for (SlotTemplate& s : Asked::slots()) f.slots.push_back(std::move(s));
    f.passes.push_back({kRows, gpu::PassKind::Copy, 0, Axis::None, {{SlotRef::own(Rows), Read, copy}, {out, Write, copy}}, {}, {}});
    f.passes.push_back({kClear, gpu::PassKind::Fill, 0, Axis::None, {{words, Write, copy}}, {}, {}});
    for (PassTemplate& p : asked->begin(n)) f.passes.push_back(std::move(p));
    f.passes.push_back({kPlaces, gpu::PassKind::Compute, 0, Axis::None, {{work, ReadWrite, cs}}, Cost{Cost::Fs::fs(5'000'000), {}, {{"kept places", Cost::Fs::fs(200'000)}}}, {}});
    f.passes.push_back(asked->groups()), f.passes.push_back(asked->answers(n, words));
    f.passes.push_back({kKeep, gpu::PassKind::Compute, 0, Axis::None, {{words, Read, cs}, {out, ReadWrite, cs}}, Cost{Cost::Fs::fs(5'000'000), {}, {{"kept places", Cost::Fs::fs(60'000)}}}, {}});
    return f;
  }
  Sizes sizes(const SizeContext& c) const {
    Sizes s;
    try {
      const Plan p = plan_of(*c.nodes.front(), c.frame);
      s.slots = {p.head.size() * sizeof(U), std::max<Bytes>((p.places + 3) / 4 * 4, 4) * sizeof(U)};
      asked->sizes(c, {p.scenes, p.entries}, s);
      s.counts.push_back({"kept places", std::max<Bytes>(p.places, 1), std::nullopt});
    } catch (const std::invalid_argument& e) {
      s.error = e.what();
    }
    return s;
  }
  void cpu(const CpuContext& c) const {
    const Plan p = plan_of(*c.nodes.front(), c.frame);
    std::memcpy(c.stream[Rows].data(), p.head.data(), p.head.size() * sizeof(U));
    asked->put(c, {p.scenes, p.entries}, 0);
  }
  void record(RecordContext& c) const {
    const Plan p = plan_of(*c.nodes.front(), c.frame);
    const Asked::Room room{p.scenes, p.entries};
    const std::string& name = c.tmpl.name;
    if (name == kRows) return void(c.list.copy(c.pass, 0, 0, p.head.size() * sizeof(U)));
    if (name == kClear) return void(c.list.fill(c.pass, 0, c.sizes.slots[Words], 0));
    if (name == "opacity.groups") return asked->record_groups(c, room);
    if (name == "opacity.answers") return asked->record_answers(c, room, 0);
    const auto wide = [](Bytes groups) { return U(std::min<Bytes>(groups, kMostGroups)); };
    if (name == kPlaces) {
      auto* e = c.open();
      if (!e) return;
      for (const Plan::Asked& a : p.asked) {
        const Bytes groups = (a.places.count() + kThreads - 1) / kThreads;
        const PlacesPush push{e->address(c.uses[0][0]), a.draw, a.instance, U(a.at), a.places.cells, a.places.shift, a.places.triangles, U(a.places.count()), wide(groups) * kThreads, p.moment, 0};
        e->dispatch(c.pipelines[places], &push, sizeof push, wide(groups), U((groups + kMostGroups - 1) / kMostGroups));
      }
      return e->end();
    }
    if (name == kKeep) {
      auto* e = c.open();
      if (!e) return;
      const Bytes words = (p.places + 3) / 4, groups = (words + kThreads - 1) / kThreads;
      const KeepPush push{e->address(c.uses[0][0]), e->address(c.uses[1][0]) + p.begins(), U(words), wide(groups) * kThreads};
      if (groups) e->dispatch(c.pipelines[keep], &push, sizeof push, wide(groups), U((groups + kMostGroups - 1) / kMostGroups));
      return e->end();
    }
    asked->record_begin(c, room, c.template_index - 2);
  }
};
}  // namespace

Places Places::of(std::uint64_t part, U triangles, U copies) {
  Places p;
  p.triangles = std::max(triangles, 1u), p.copies = std::max(copies, 1u), part = std::max<std::uint64_t>(part, 1);
  if (const std::uint64_t each = std::uint64_t(p.triangles) * p.copies; each <= part) {
    p.cells = std::clamp(U(std::sqrt(double(part) / double(each))), 1u, kMostCells);
    while (p.cells > 1 && p.count() > part) --p.cells;
    return p;
  }
  // Fewer copies first, down to a few; then triangles that stand for those by them.
  p.copies = std::max(std::min(p.copies, 16u), U(std::min<std::uint64_t>(p.copies, part / p.triangles)));
  while (p.triangles > 1 && p.count() > part) ++p.shift, p.triangles = ((std::max(triangles, 1u) - 1) >> p.shift) + 1;
  p.copies = U(std::min<std::uint64_t>(p.copies, std::max<std::uint64_t>(part / p.triangles, 1)));
  return p;
}

void ensure_kept_form(Registry& r) {
  if (r.form(kKeptForm)) return;
  Component c;
  c.name = "places", c.kind = gpu::SlotKind::Bytes, c.record_bytes = 4;
  std::string error;
  if (!r.add_form({kKeptForm, {c}, ""}, &error)) throw std::logic_error("opacity: " + error);
}

void add_kept(Registry& r, std::shared_ptr<const package::Package> package, gpu::DeviceClass cls) {
  if (!package || std::ranges::none_of(package->shaders(), [](const package::Shader& s) { return s.opacity != nullptr; })) return;
  ensure_kept_form(r);
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("opacity::add_kept: " + error); };
  NodeKind k;
  k.id = kKept, k.stage = Stage::Data, k.conversion = Conversion::None, k.scene_form = SceneForm::None;
  for (const char* name : {"opacity surfaces", "opacity rows", "opacity textures"}) {
    PortDecl p;
    p.name = name, p.list = true;
    if (std::string_view(name) != "opacity textures") p.structure = Structure::Records;
    k.inputs.push_back(p);
  }
  for (const char* name : {"view", "scene", "all", "moving", "still"}) {
    ParamDecl p;
    p.name = name, p.type = ParamType::Hash;
    k.params.push_back(p);
  }
  k.output = fixed(ProductType{Domain::Data, Structure::Records, Coverage::None, {}});
  k.ids = false, k.reuse = Reuse::Shared, k.stochastic = false, k.frame_cache = false;
  require(r.add_kind(std::move(k), &error));

  auto all = std::make_shared<Impl>();
  Implementation i;
  i.kind = kKept, i.id = "kept", i.classes = {cls};
  i.forms = {kKeptForm, "", {{}, {rows::kForm}, package::texel_forms()}};
  const auto module = shaders::kept();
  i.exec.modules = {module};
  i.exec.pipelines = {gpu::ComputePipelineDesc{module, "csPlaces", kPlaces}, gpu::ComputePipelineDesc{module, "csKeep", kKeep}};
  all->places = 0, all->keep = 1;
  all->asked = std::make_shared<const Asked>(std::move(package), i.exec, cls, U(kOwn), Asked::Ports{0, 1, 2});
  const std::shared_ptr<const Impl> s = std::move(all);
  i.exec.plan = [s](std::span<const NodeShape> nodes, const PlanContext& pc) { return s->plan(nodes, pc); };
  i.exec.sizes = [s](const SizeContext& c) { return s->sizes(c); };
  i.exec.outputs = [](const SizeContext& c) {
    try {
      return std::vector<std::vector<Bytes>>{{std::max<Bytes>(plan_of(*c.nodes.front(), c.frame).bytes(), 16)}};
    } catch (const std::invalid_argument&) {  // which `sizes` names
      return std::vector<std::vector<Bytes>>{{16}};
    }
  };
  i.exec.cpu = [s](const CpuContext& c) { s->cpu(c); };
  i.exec.record = [s](RecordContext& c) { s->record(c); };
  i.exec.fits = [s](const FitContext& c) {
    if (!c.frame || !regions::FrameContext::from(c.frame).producers.rays) return true;
    try {
      const Plan p = plan_of(*c.nodes.front(), c.frame);
      return s->asked->fits(c, {p.scenes, p.entries});
    } catch (const std::invalid_argument&) {
      return true;
    }
  };
  require(r.add_implementation(std::move(i), &error));
  require(r.prefer(kKept, cls, {"kept"}, &error));
}

NodeRef add_kept_node(GraphBuilder& b, const scene::FrameDescription& d, std::span<const std::shared_ptr<const rays::Casters>> scenes) {
  if (scenes.empty() || scenes.size() > kKeptScenes || !scenes[0]) throw std::invalid_argument("opacity: a node of no structure, or of too many");
  std::array<std::shared_ptr<const rays::Casters>, kKeptScenes> all;
  std::ranges::copy(scenes, all.begin());
  Inputs says = add_inputs(b, d);
  return b.add(kKept, params_of(d, all), {std::move(says.surfaces), std::move(says.rows), std::move(says.textures)});
}

}  // namespace palladion::render::opacity
