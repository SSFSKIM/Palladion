// engine.strands.body of strands that a test makes: through a package's table, engine.rows and the graph, and read back.
#pragma once
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "palladion/gpu/testkit.h"
#include "palladion/graph/graph.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/plan.h"
#include "palladion/graph/preset.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/strands/strands.h"
#include "store.h"
#include "table_build.h"

namespace palladion::render::strands::testing {
namespace tk = gpu::testkit;
using U = std::uint32_t;
using scene::Lines;

/// Three numbers to a row's place, its colour (linear) and, at a strand's first row, the way out of the ground; a row's full width.
struct Strands {
  U each = 0;
  std::vector<float> places, widths, colors, ground;  // `colors` and `ground` may be empty
  float roughness = .3f, specular = 1, tilt = .035f;
  std::array<float, 3> base{1, 1, 1};
  U rows() const { return U(places.size() / 3); }
};
struct PointNear { U lets, cells, open[2]; };
struct Answer { U a, b, c; };
struct Body {
  abi::BodyHead head{};
  std::vector<U> list;
  std::vector<PointNear> near;
  std::vector<Answer> answers;     // kWays of each active cell
  std::vector<std::uint16_t> cells;  // halves, four to a texel
  std::vector<std::byte> look;
  std::uint64_t room_entries = 0;
};
struct Time { std::string name; double ms; };  // under 0: not known

inline float half(std::uint16_t h) {
  const int e = h >> 10 & 31, m = h & 1023;
  const float v = e == 31 ? INFINITY : e ? std::ldexp(float(m + 1024), e - 25) : std::ldexp(float(m), -24);
  return h & 0x8000 ? -v : v;
}
/// Texel `c` of a cell of a volume (strands.h.slang's texelOf).
inline float cell_at(const Body& b, U volume, U level, std::array<U, 3> at, int c) {
  const U side = abi::kGrid >> level, top = level == 0 ? 0 : level == 1 ? abi::kVolumeHeight : abi::kVolumeHeight + abi::kVolumeHeight / 4;
  const std::size_t x = at[2] % abi::kSlices * side + at[0], y = at[2] / abi::kSlices * side + at[1] + volume * abi::kLevelsHeight + top;
  return half(b.cells[4 * (y * abi::kVolumeWidth + x) + std::size_t(c)]);
}
inline std::array<double, 3> way_of(U k, U n) {
  const double z = 1 - (2. * k + 1) / n, a = 2.399963230 * k, s = std::sqrt(std::max(1 - z * z, 0.));
  return {s * std::cos(a), s * std::sin(a), z};
}

inline constexpr char kRead[] = "check.strands", kReadForm[] = "check.strands.v1";
/// A frame that is the product's bytes, read back. Its parameters: how many cells and how many points it has.
inline void register_reader(graph::Registry& r) {
  using namespace graph;
  std::string why;
  NodeKind k;
  k.id = kRead, k.stage = Stage::Frame;
  PortDecl in;
  in.name = "body", in.domain = Domain::Data, in.structure = Structure::PerPixel;
  k.inputs = {in};
  for (const char* name : {"cells", "points"}) {
    ParamDecl p;
    p.name = name, p.type = ParamType::U32;
    k.params.push_back(p);
  }
  k.output = fixed(ProductType{Domain::DisplayLinear, Structure::PerPixel, Coverage::None, {}});
  ASSERT_TRUE(r.add_kind(std::move(k), &why)) << why;
  std::vector<Component> parts;
  for (const char* name : {"head", "list", "near", "answers", "look", "cells"}) {
    Component c;
    c.name = name, c.kind = gpu::SlotKind::Bytes, c.record_bytes = 4, c.memory = gpu::Memory::Readback;
    parts.push_back(c);
  }
  ASSERT_TRUE(r.add_form({kReadForm, parts, ""}, &why)) << why;
  static constexpr auto bytes = [](const Node& n) {
    const std::uint64_t cells = n.params[0].u, points = n.params[1].u;
    return std::vector<std::uint64_t>{sizeof(abi::BodyHead), 4 * cells, 16 * points, 12 * cells * abi::kWays, abi::kLookBytes, 8ull * abi::kVolumeWidth * abi::kLevelsHeight * abi::kCellVolumes};
  };
  Implementation i;
  i.kind = i.id = i.group = kRead;
  i.classes = {gpu::DeviceClass::VulkanCore};
  i.forms = {kReadForm, "", {{kBodyForm}}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    for (U c = 0; c <= BodyCells; ++c) {
      PassTemplate p;
      p.name = "read", p.kind = gpu::PassKind::Copy;
      p.uses = {{SlotRef::input(0, 0, c), gpu::Access::Read, gpu::kStageCopy}, {SlotRef::output(graph::Port::Main, c), gpu::Access::Write, gpu::kStageCopy}};
      f.passes.push_back(p);
    }
    return f;
  };
  i.exec.outputs = [](const SizeContext& s) { return std::vector<std::vector<std::uint64_t>>{bytes(*s.nodes.front())}; };
  i.exec.record = [](RecordContext& c) { c.list.copy(c.pass, 0, 0, bytes(*c.nodes.front())[c.template_index], 0, c.template_index == BodyCells ? 8 * abi::kVolumeWidth : 0); };
  ASSERT_TRUE(r.add_implementation(i, &why)) << why;
  ASSERT_TRUE(r.prefer(kRead, gpu::DeviceClass::VulkanCore, {kRead}, &why)) << why;
}

struct World {
  std::unique_ptr<gpu::Device> dev;
  std::shared_ptr<const graph::RegistrySnapshot> reg;
  std::shared_ptr<const graph::Pipelines> pipelines;
  std::shared_ptr<const rows::Package> package;
  std::vector<Time> times;  // of the last try, by pass, where `timed`
  bool timed = false;
  double whole = 0;  // ms, all of it on the card, where `timed`
  U tries = 0;

  /// What the device counted as errors.
  std::string said() const {
    std::string all;
    for (const auto& e : dev->errors(0).incidents) all += "\n  " + e.text;
    return all;
  }
  bool open(std::string* why) {
    gpu::DeviceOptions o = tk::options();
    o.submissionTiming = timed;
    if (timed) o.validation = false;
    dev = tk::open(o, why);
    return bool(dev);
  }

  /// The product of `s`; `rounds` as add_body has them.
  void make(const Strands& s, Body& out, U rounds = 0) {
    std::string why;
    eval::test::Rows built;
    const U rows = s.rows(), t = built.table(rows);
    std::vector<U> looks{1};
    built.constants(t, "place", eval::test::Kind::Place, 3, s.places), built.constants(t, "width", eval::test::Kind::Number, 1, s.widths);
    Lines l;
    if (!s.colors.empty()) looks.push_back(U(looks.size() + 1)), built.constants(t, "color", eval::test::Kind::Light, 3, s.colors), l.values[Lines::Color] = U(looks.size() - 1), l.color_width = 3;
    if (!s.ground.empty()) looks.push_back(U(looks.size() + 1)), built.constants(t, "ground", eval::test::Kind::Place, 3, s.ground), l.values[Lines::Ground] = U(looks.size() - 1);
    const auto file = eval::test::build(built);
    ASSERT_TRUE(file);
    const ir::Container& c = *file->container;
    const eval::PackageResources resources{[&c](U i) { return c.resource(i); }, U(c.resources.size())};
    auto opened = eval::RowTables::open(*c.package(), eval::package_graph(*c.package(), resources), resources, why);
    ASSERT_TRUE(opened) << why;
    const auto tables = std::make_shared<const eval::RowTables>(std::move(*opened));
    const U place[] = {0};
    const std::shared_ptr<const eval::RowAsk> asks[] = {std::make_shared<const eval::RowAsk>(tables->keeping(t, place, 0)), std::make_shared<const eval::RowAsk>(tables->keeping(t, looks))};
    const eval::RowTables::Instant now[] = {{0, {}}};
    l.places = std::make_shared<const eval::RowWork>(eval::RowTables::work(tables, asks[0], now)), l.looks = std::make_shared<const eval::RowWork>(eval::RowTables::work(tables, asks[1], now));
    l.values[Lines::Place] = 0, l.values[Lines::Width] = 0;
    l.rows = rows, l.strand = s.each, l.width = 1, l.in_space = true, l.domain = schema::RadiometricDomain::SceneReferred;
    l.base_color = s.base, l.roughness = s.roughness, l.specular = s.specular, l.scale_tilt = s.tilt, l.pose.resize(1);

    if (!reg) {
      graph::Registry r;
      graph::register_graph_tuning(r);
      rows::register_kind(r);
      package = rows::Package::open(asks);
      rows::add_rows(r, package);
      register_body(r);
      ASSERT_NO_FATAL_FAILURE(register_reader(r));
      reg = r.freeze();
      pipelines = graph::Pipelines::warm(*reg, *dev, nullptr, &why);
      ASSERT_TRUE(pipelines) << why;
    }
    auto p = graph::builtin_preset("master-1080p", *reg);
    ASSERT_TRUE(p);
    p->settings->shutter_steps = 1, p->settings->output_width = 16, p->settings->output_height = 8;
    const auto preset = graph::resolve_preset(*p, *reg, dev->deviceClass(), dev->facts(), &why);
    ASSERT_TRUE(preset) << why;
    view3d::TestStore store(*dev);
    const std::vector<std::shared_ptr<const eval::RowWork>> works{l.places, l.looks};
    auto residents = std::make_shared<rows::Residents>(works, nullptr);
    if (!residents->requests().empty()) residents->found(store.request(residents->requests()), 0);
    scene::DescriptionBuilder db;
    scene::View v;
    v.frame_size = {64, 36}, v.steps.assign(1, scene::CameraStep{});
    db.view(v), db.lines(l);
    regions::Producers producers;
    producers.rows = std::make_shared<const rows::FrameData>(rows::FrameData{package, works, residents});
    const regions::FrameContext ctx(db.finish(), *p->settings, {}, producers);

    graph::LocalCapacityTable capacities;
    U cells = 1;
    for (tries = 1; tries <= 3; ++tries) {
      graph::GraphBuilder b(*reg);
      const auto node = add_body(b, l, rounds);
      b.picture(b.add(kRead, {graph::Value::u32(cells), graph::Value::u32(rows)}, {{graph::Input::of(node)}}));
      auto graph = b.build();
      ASSERT_TRUE(graph.graph) << graph.errors.at(0).to_string();
      const graph::Canonical canon = graph::canonical(*graph.graph);
      const auto lowered = graph::lower(canon.shape, *preset, *reg);
      ASSERT_TRUE(lowered.plan) << lowered.error;
      graph::LocalResolver resolver(*dev, dev->derivedBudget());
      resolver.policy = [](const graph::ProductRequest&) { return graph::Answer::Keep; };
      graph::InstanceContext ic;
      ic.graph = &*graph.graph, ic.canonical = &canon, ic.plan = lowered.plan.get(), ic.registry = reg, ic.preset = &*preset;
      ic.resolver = &resolver, ic.pipelines = pipelines, ic.device = dev.get(), ic.capacities = &capacities, ic.count_dispatches = true, ic.time_each_pass = timed;
      if (!timed) ic.lifetime_fill = 0xA5A5A5A5u;
      ic.frame = ctx.context();
      const graph::Instantiated in = graph::instantiate(ic);
      ASSERT_TRUE(in.instance) << in.error;
      std::optional<U> more;
      times.clear();
      for (U n = 0; n < in.instance->units.size() && !more; ++n) ASSERT_NO_FATAL_FAILURE(run(*in.instance, n, ic, capacities, more, out));
      if (!more) return;
      cells = *more;
    }
    FAIL() << "it never had room enough";
  }

 private:
  void run(const graph::Instance& instance, U n, const graph::InstanceContext& ic, graph::LocalCapacityTable& capacities, std::optional<U>& more, Body& out) {
    std::string why;
    const graph::Unit& u = instance.units[n];
    auto a = dev->admit(dev->frameBudget(), u.reservation);
    ASSERT_TRUE(a.frame) << a.what;
    ASSERT_TRUE(graph::prepare(instance, n, *a.frame, ic, &why)) << why;
    auto rec = dev->record(a.frame, u.graph, u.bindings, u.labels);
    ASSERT_TRUE(graph::record(instance, n, *rec, *dev, ic, &why)) << why;
    rec->onSegment([&, raw = rec.get()](gpu::SegmentEvent& event) {
      for (const auto& j : u.judged)
        if (j.segment == event.segment()) {
          const graph::Verdict verdict = graph::judge(instance, n, event.segment(), *raw);
          EXPECT_FALSE(verdict.broken_fit) << verdict.broken_fit->what;
          for (const auto& [i, demand] : verdict.demands) {
            capacities.learn(instance.capacities.at(i), demand);
            if (instance.capacities.at(i).role == "cells") more = U(demand);
          }
          if (verdict.retry && !more) more = 1;
        }
      std::vector<std::span<const std::byte>> read;
      for (U s = 0; s < u.graph.slots.size(); ++s)
        if (u.graph.slots[s].memory == gpu::Memory::Readback && u.slots[s].role == graph::SlotSite::Role::Product) read.push_back(raw->readback(s));
      if (read.size() != BodyCells + 1 || std::ranges::any_of(read, [](const auto& b) { return b.empty(); })) return;
      const auto take = [&](U k, auto& to) { to.resize(read[k].size() / sizeof to[0]), std::memcpy(to.data(), read[k].data(), to.size() * sizeof to[0]); };
      std::memcpy(&out.head, read[BodyHeadOf].data(), sizeof out.head);
      take(BodyList, out.list), take(BodyNear, out.near), take(BodyAnswers, out.answers), take(BodyLook, out.look), take(BodyCells, out.cells);
    });
    gpu::Serial last = 0;
    std::vector<gpu::Serial> serials;
    for (U s = 0; s < u.graph.segments.size(); ++s) {
      const gpu::SegmentRef seg{rec, s};
      last = dev->submit({&seg, 1});
      serials.push_back(last);
      ASSERT_NE(last, 0u) << rec->refusal() << said();
    }
    const gpu::Completion done = dev->wait(last);
    ASSERT_EQ(done.outcome, gpu::Outcome::Completed) << done.what << said();
    whole = 0;
    if (timed)
      for (const gpu::Serial n : serials)
        if (const gpu::Completion one = dev->wait(n); one.gpuEndNs > one.gpuStartNs) whole += double(one.gpuEndNs - one.gpuStartNs) * 1e-6;
    dev->wait(dev->mark());
    if (timed && !more) read_times(u, *rec);
    a.frame->release();
    dev->reclaim();
  }
  /// A list of commands has only so many timestamps, so of the passes that come again and again some have none.
  void read_times(const graph::Unit& unit, gpu::Recording& rec) {
    std::optional<U> open;
    std::string name;
    for (U p = 0; p < unit.passes.size(); ++p) {
      if (unit.passes[p].kind != graph::PassSite::Kind::Timestamp) {
        if (open && unit.passes[p].kind == graph::PassSite::Kind::Work) name = unit.labels.passes.at(p);
      } else if (!open) {
        open = p;
      } else {
        const auto from = rec.timestamp(*open), to = rec.timestamp(p);
        const bool read = from && to && *from != gpu::kTimestampNotYet && *to != gpu::kTimestampNotYet;
        times.push_back({name, read ? double(*to - *from) * 1e-6 : -1});
        open.reset();
      }
    }
  }
};

}  // namespace palladion::render::strands::testing
