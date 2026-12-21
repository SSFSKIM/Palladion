// Native measurement for deciding whether to port the Metal imageblock path.
// No compositor, overlay, output transform or regional reuse. Same W-3d input,
// one complete step per submission on both APIs, all eight steps per row.
#include <flatbuffers/flatbuffers.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <iostream>
#include <map>
#include <stdexcept>

#include "palladion/gpu/trace.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/today.h"
#include "palladion/perf/w3d.h"
#include "palladion/render/tier1/tier1.h"
#include "palladion/render/view3d/view.h"
#include "palladion/scene/bridge.h"
#include "scratch.h"
#include "store.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using U = std::uint32_t;
using A = std::uint64_t;
using Clock = std::chrono::steady_clock;
constexpr U steps = 8;
enum Plane : U { Ow, S, Edge, Depth, Store, Ids, Planes };
constexpr const char* names[] = {"ow", "s", "edge", "depth", "samples", "ids"};
constexpr U stride[] = {8, 8, 4, 4, 0, 4};
using Bytes = std::vector<std::uint8_t>;
using Image = std::array<Bytes, Planes>;
using Digest = std::array<ir::Hash, Planes>;
using Exposure = std::array<Digest, steps>;
enum class Mode { Capture, Whole, Split };

Digest digest(const Image&, A pixels);

TEST(ViewCompareControl, AllocationOrderDoesNotHideSampleOrPickChanges) {
  Image a;
  for (U i = 0; i < Planes; ++i) a[i].resize(3 * stride[i]);
  a[Edge][0] = 1;
  a[Edge][8] = 2;
  a[Store].resize(128);
  a[Store][63] = 17;
  Image b = a;
  std::swap(b[Edge][0], b[Edge][8]);
  std::swap_ranges(b[Store].begin(), b[Store].begin() + 64, b[Store].begin() + 64);
  EXPECT_EQ(digest(a, 3), digest(b, 3));
  for (auto p : {Ow, S, Depth, Store, Ids}) {
    b[p].back() ^= 1;
    EXPECT_NE(digest(a, 3), digest(b, 3)) << names[p];
    b[p].back() ^= 1;
  }
  b[Edge][8] = 0;
  EXPECT_NE(digest(a, 3), digest(b, 3));
  b[Edge][8] = 3;
  EXPECT_THROW(digest(b, 3), std::runtime_error);
}

void require(bool ok, const std::string& why) {
  if (!ok) throw std::runtime_error(why);
}

// Same semantic order as pld-w3d --hash. Never hash unallocated capacity.
Digest digest(const Image& image, A pixels) {
  Digest out;
  for (U i = 0; i < Planes; ++i) {
    if (i == Store) continue;
    require(image[i].size() == pixels * stride[i], std::string("wrong extent: ") + names[i]);
    if (i != Edge) out[i] = ir::blake3(image[i]);
  }
  Bytes differs(pixels), records;
  for (A i = 0; i < pixels; ++i) {
    U index;
    std::memcpy(&index, image[Edge].data() + 4 * i, 4);
    if (!index) continue;
    require(A(index) * 64 <= image[Store].size(), "edge outside sample store");
    differs[i] = 1;
    const auto* p = image[Store].data() + A(index - 1) * 64;
    records.insert(records.end(), p, p + 64);
  }
  out[Edge] = ir::blake3(differs);
  out[Store] = ir::blake3(records);
  return out;
}

struct Row {
  A gpu = 0, wall = 0, peak = 0, nodes = 0, tail32 = 0;
  U retries = 0, stamps = 0;
  std::map<std::string, A> split;
  Exposure hashes{};
  void print(U width, std::string_view arm, U round) const {
    std::cout << "view3d width=" << width << " frame=17 steps=" << steps << " arm=" << arm
              << " round=" << round << " gpu_ns=" << gpu << " wall_ns=" << wall
              << " retries=" << retries << " stamps=" << stamps << " peak_bytes=" << peak;
    if (nodes) std::cout << " nodes=" << nodes << " tail32=" << tail32;
    for (auto& [name, ns] : split) std::cout << " " << name << "_ns=" << ns;
    std::cout << std::endl;
  }
};

A elapsed(Clock::time_point start) {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count();
}

// Test sink in place of engine.composite. In capture mode it copies the five
// Y10 components and IDs. In timing mode only two one-word fills remain; no
// full-size read or postprocessing is charged to lists. Demand IDs in both.
void sink(Registry& r, bool capture, A edges) {
  constexpr auto bytes = gpu::SlotKind::Bytes;
  const auto part = [](const char* name) {
    Component c;
    c.name = name;
    c.kind = gpu::SlotKind::Bytes;
    c.record_bytes = 4;
    c.memory = gpu::Memory::Readback;
    return c;
  };
  std::string error;
  Form out{"test.view", {}, "exact"};
  for (U i = 0; i < (capture ? U(Ids) : 1u); ++i) out.components.push_back(part(names[i]));
  require(r.add_form(out, &error), error);
  require(r.add_form({"test.ids", {part("ids")}, "exact"}, &error), error);
  require(r.add_form({"test.absent", {Component{"empty", bytes, gpu::Format::Undefined, 0, 4}}, "exact"}, &error), error);
  Implementation i;
  i.id = "test.sink";
  i.kind = "engine.composite";
  i.forms = {out.id, "test.ids", {{kY10}, {"test.absent"}}};
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.exec.plan = [capture](std::span<const NodeShape> nodes, const PlanContext&) {
    Fragment f;
    for (U p = 0; p < (nodes.front().ids ? U(Planes) : U(Ids)); ++p) {
      if (!capture && p != Ow && p != Ids) continue;
      const auto port = p == Ids ? Port::Ids : Port::Main;
      const U component = p == Ids ? 0 : p;
      PassTemplate t;
      t.name = names[p];
      t.kind = capture ? gpu::PassKind::Copy : gpu::PassKind::Fill;
      if (capture)
        t.uses.push_back({SlotRef::input(0, 0, component, port), gpu::Access::Read, gpu::kStageCopy});
      t.uses.push_back({SlotRef::output(port, component), gpu::Access::Write, gpu::kStageCopy});
      f.passes.push_back(t);
    }
    return f;
  };
  i.exec.outputs = [capture, edges](const SizeContext& c) -> std::vector<std::vector<A>> {
    if (!capture) return {{4}, {4}};
    const A n = A(c.width) * c.height;
    return {{8*n, 8*n, 4*n, 4*n, 64*edges}, {4*n}};
  };
  i.exec.sizes = [](const SizeContext&) { return Sizes{}; };
  i.exec.record = [capture, edges](RecordContext& c) {
    const U p = c.template_index;
    if (!capture) c.list.fill(c.pass, 0, 4, 0);
    else c.list.copy(c.pass, 0, 0, p == Store ? edges * 64 : A(c.width) * c.height * stride[p]);
  };
  require(r.add_implementation(i, &error), error);
  for (auto cls : i.classes) require(r.prefer(i.kind, cls, {i.id}, &error), error);
}

void split_times(Row& row, const Instance& inst, const gpu::Recording& rec) {
  const auto& sites = inst.units.front().passes;
  std::optional<A> first;
  std::string pass;
  for (U p = 0; p < sites.size(); ++p) {
    const auto& site = sites[p];
    if (site.kind == PassSite::Kind::Timestamp) {
      ++row.stamps;
      auto stamp = rec.timestamp(p);
      require(stamp && *stamp != gpu::kTimestampNotYet, "missing pass timestamp");
      if (!first) {
        first = *stamp;
        pass.clear();
      } else {
        require(*stamp >= *first && !pass.empty(), "invalid pass bracket");
        row.split[pass == "tail args" ? "args" : pass] += *stamp - *first;
        first.reset();
      }
    } else if (first && site.kind == PassSite::Kind::Work) {
      const auto& name = inst.works.at(site.work).fragment->passes.at(site.tmpl).name;
      require(pass.empty() || pass == name, "mixed pass bracket");
      pass = name;
    }
  }
  require(!first, "open pass bracket");
}

// A whole frame is eight independent, fresh Y10s. Keep warm pipelines,
// meshes and capacities, never a product or a prior picture.
class Lists {
  gpu::Device& d;
  TestStore meshes;
  std::shared_ptr<const RegistrySnapshot> registry;
  std::optional<ResolvedPreset> preset;
  std::shared_ptr<const Pipelines> pipelines;
  LocalCapacityTable caps;
  std::unique_ptr<regions::FrameContext> frame;
  bool capture;
  A pixels;

 public:
  Lists(gpu::Device& device, const ResourceFn& resources, const Bytes& bytes, U width, bool read)
      : d(device), meshes(d), capture(read), pixels(A(width) * (width * 9 / 16)) {
    // Only the edge-store size is shared with the capture copies. This
    // fixture refuses a miss there rather than reading a grown store short.
    const A edges = width >= 1920 ? pixels / 8 : pixels;
    Registry r;
    register_today_kinds(r);
    register_engine_forms(r);
    register_graph_tuning(r);
    register_view3d(r);
    sink(r, read, edges);
    registry = r.freeze();
    auto p = builtin_preset("preview", *registry).value();
    auto& s = *p.settings;
    s.output_width = width;
    s.output_height = width * 9 / 16;
    s.shutter_steps = steps;
    s.samples_3d = 4;
    s.view_transform = "AgX";
    s.output_transform = "sRGB";
    std::string why;
    preset = resolve_preset(p, *registry, d.deviceClass(), d.facts(), &why);
    require(bool(preset), why);
    pipelines = Pipelines::warm(*registry, d, nullptr, &why);
    require(bool(pipelines), why);
    const auto learn = [&](const char* role, A n) {
      caps.learn({"engine.view3d", view_implementation(d.deviceClass(), CountLinks::Granted),
                  role, preset->key}, n);
    };
    learn("nodes", pixels * (width >= 1920 ? 2 : 8));
    learn("edges", edges);
    learn("tail32", pixels / 8);
    learn("tail128", 1024);
    ir::Diagnostics diag;
    auto desc = scene::describe_snapshot(bytes, diag);
    require(desc && !scene::validate_description(*desc, steps).has_errors(), "invalid snapshot");
    regions::Producers data;
    data.view = std::make_shared<FrameData>(desc, s, resources, meshes);
    require(data.view->view3d.steps3d == steps, "collapsed shutter");
    frame = std::make_unique<regions::FrameContext>(desc, s, resources, data);
  }

  Row run(Mode mode, gpu::trace::TraceDevice* trace = nullptr) {
    require(capture == (mode == Mode::Capture), "wrong sink");
    Row row;
    const auto start = Clock::now();
    for (U k = 0; k < steps; ++k) step(k, mode, row, trace);
    row.wall = elapsed(start);
    return row;
  }

 private:
  void step(U k, Mode mode, Row& row, gpu::trace::TraceDevice* trace) {
    GraphBuilder b(*registry);
    const auto& desc = *frame->description;
    const auto v = b.add("engine.view3d", {Value::of(desc.view->hash), Value::of(desc.scene3->hash), Value::u32(k)});
    const auto pic = b.add("engine.composite",
        {Value::f32s(desc.view->background), Value::f32s(desc.view->frame_size)}, {{Input::of(v)}, {Input::absent()}});
    b.picture(pic);
    b.root(RootKind::Ids, pic);
    auto built = b.build();
    if (!built.graph) throw std::runtime_error(built.errors.front().to_string());
    const auto canon = canonical(*built.graph);
    const auto plan = lower(canon.shape, *preset, *registry);
    require(bool(plan.plan), plan.error);
    LocalResolver resolver(d, d.derivedBudget());
    resolver.policy = [](const ProductRequest&) { return Answer::Keep; };
    InstanceContext ctx;
    ctx.graph = &*built.graph;
    ctx.canonical = &canon;
    ctx.plan = plan.plan.get();
    ctx.registry = registry;
    ctx.preset = &*preset;
    ctx.resolver = &resolver;
    ctx.capacities = &caps;
    ctx.device = &d;
    ctx.frame = frame->context();
    ctx.pipelines = pipelines;
    ctx.time_each_pass = mode == Mode::Split;
    for (U attempt = 0; attempt < 8; ++attempt) {
      auto result = instantiate(ctx);
      require(bool(result.instance), result.error);
      const auto& inst = *result.instance;
      const auto& unit = inst.units.at(0);
      require(inst.units.size() == 1 && unit.judged.size() == 1, "expected one private view");
      auto a = testing::serial_admit(d, unit.reservation);
      require(bool(a.frame), a.what);
      row.peak = std::max(row.peak, a.frame->reserved());
      std::string why;
      require(prepare(inst, 0, *a.frame, ctx, &why), why);
      auto rec = d.record(a.frame, unit.graph, unit.bindings, unit.labels);
      require(record(inst, 0, *rec, d, ctx, &why), why);
      const auto& j = unit.judged.front();
      std::array<U, 26> report{};
      if (trace) {
        auto bytes = trace->bytes(*rec, j.readbacks.at(0));
        require(bytes.size() == sizeof report, "trace report extent");
        report[1] = report[5] = 16;
        std::memcpy(bytes.data(), report.data(), bytes.size());
      }
      Image image;
      if (capture) {
        for (U p = 0; p < unit.slots.size(); ++p) {
          const auto& slot = unit.slots[p];
          if (slot.role != SlotSite::Role::Product || slot.node != plan.plan->picture) continue;
          const U plane = plan.plan->products.at(slot.index).port == Port::Ids ? U(Ids) : slot.component;
          require(slot.parts == 1, "split capture plane");
          image.at(plane).resize(unit.graph.slots[p].bytes);
        }
      }
      UnitOutcome out(unit.graph.segments.size(), {false, gpu::Outcome::Completed, {}});
      U copied = 0;
      rec->onSegment([&](gpu::SegmentEvent& e) {
        const auto index = e.segment();
        out[index] = {true, e.completion().outcome, {}};
        if (e.completion().outcome != gpu::Outcome::Completed) return;
        out[index].verdict = judge(inst, 0, index, *rec);
        if (index == j.segment) {
          const auto bytes = rec->readback(j.readbacks.front());
          if (bytes.size() == sizeof report) std::memcpy(report.data(), bytes.data(), sizeof report);
        }
        if (!capture) return;
        for (U p = 0; p < unit.slots.size(); ++p) {
          const auto& slot = unit.slots[p];
          if (slot.role != SlotSite::Role::Product || slot.node != plan.plan->picture ||
              slot.last_segment != std::int32_t(index)) continue;
          const U plane = plan.plan->products[slot.index].port == Port::Ids ? U(Ids) : slot.component;
          const auto bytes = rec->readback(p);
          if (!bytes.empty() && bytes.size() == image[plane].size()) {
            if (!trace) std::memcpy(image[plane].data(), bytes.data(), bytes.size());
            copied |= 1u << plane;
          }
        }
      });
      std::vector<gpu::SegmentRef> refs;
      for (U i = 0; i < out.size(); ++i) refs.push_back({rec, i});
      const auto serial = d.submit(refs);
      require(serial != 0, rec->refusal());
      if (trace) trace->completeAll();
      auto done = d.wait(serial);
      require(done.outcome == gpu::Outcome::Completed && !d.errorCount(), done.what);
      a.frame->release();
      if (mode != Mode::Capture && !trace) {
        require(done.gpuEndNs > done.gpuStartNs, "no GPU interval");
        row.gpu += done.gpuEndNs - done.gpuStartNs;
      }
      if (mode == Mode::Split) split_times(row, inst, *rec);
      if (const auto failed = cutoff(out)) {
        const auto& verdict = out.at(*failed).verdict;
        require(verdict.retry && !verdict.reject && !verdict.stray && verdict.count, "failed list attempt");
        for (U i = 0; i < verdict.count; ++i) {
          auto [idx, demand] = verdict.demands[i];
          const auto& id = inst.capacities.at(idx);
          require(id.role != "edges" && demand != kUnmeetableDemand, "unmet " + id.role);
          caps.learn(id, demand);
          ctx.demands[id] = demand;
        }
        ++row.retries;
        continue;
      }
      require(report[1] && report[5], "missing list report");
      row.nodes += report[0] / 8;
      row.tail32 += report[10] / 2;
      if (capture) {
        require(copied == (1u << Planes) - 1, "missing capture plane");
        row.hashes[k] = digest(image, pixels);
      }
      return;
    }
    throw std::runtime_error("list retry limit");
  }
};

struct Shot {
  perf::w3d::Workload scene;
  Bytes snapshot = scene.snapshot(17);
  ResourceFn resources = [this](const ir::Hash& h) -> std::span<const std::uint8_t> {
    return scene.resources().at(h);
  };
};

TEST(ViewCompareControl, AllEightStepsCapturedAndBracketedOnAppleTrace) {
  Shot shot;
  auto trace = gpu::trace::TraceDevice::create(gpu::DeviceClass::AppleTile);
  Lists check(trace->device(), shot.resources, shot.snapshot, 320, true);
  check.run(Mode::Capture, trace.get());
  Lists timing(trace->device(), shot.resources, shot.snapshot, 320, false);
  EXPECT_EQ(timing.run(Mode::Whole, trace.get()).stamps, 0u);
  const auto row = timing.run(Mode::Split, trace.get());
  for (auto name : {"opaque", "build", "resolve", "args", "tail"}) EXPECT_GT(row.split.at(name), 0u);
  EXPECT_EQ(row.stamps, 2 * steps * row.split.size());
  EXPECT_EQ(trace->device().errorCount(), 0u);
}

// Software-only smoke before the mini sitting. Trace cannot show a
// missing draw, an unpopulated store, or a repeated opening image.
TEST(ViewCompareSoftware, Capture) {
  gpu::DeviceOptions options;
  options.backend = gpu::Backend::Vulkan;
  options.validation = true;
  options.adapter = "llvmpipe";
  std::string why;
  auto d = gpu::Device::create(options, &why);
  ASSERT_TRUE(d) << why;
  Shot shot;
  Lists lists(*d, shot.resources, shot.snapshot, 320, true);
  const auto row = lists.run(Mode::Capture);
  EXPECT_GT(row.nodes, 0u);
  EXPECT_GT(row.tail32, 0u);
  for (U k = 0; k < steps; ++k) {
    EXPECT_NE(row.hashes[k][Store], ir::blake3({}));
    if (k) EXPECT_NE(row.hashes[k], row.hashes[k - 1]);
  }
  EXPECT_EQ(d->errorCount(), 0u);
}

// Tier1 reuses its Y10 storage at the next record. Read this view only
// after its submission completed, and never return a failed attempt.
struct LegacyCapture {
  rhi::Device& d;
  std::array<rhi::Buffer*, Planes> buffers{};
  ~LegacyCapture() {
    for (auto* b : buffers) if (b) d.destroy(b);
  }
  void record(rhi::CommandEncoder& e, const tier1::Resolved3D& y) {
    rhi::Texture* tex[] = {y.ow, y.s, y.edge, y.depth, nullptr, y.entity};
    for (U i = 0; i < Planes; ++i) {
      const auto row = y.width * stride[i];
      require(row % 256 == 0, "unaligned readback width");
      const A n = i == Store ? y.store->desc.size : A(row) * y.height;
      buffers[i] = d.createBuffer({n, rhi::kBufReadback | rhi::kBufCopyDst, "compare"});
      require(buffers[i] != nullptr, "legacy readback allocation");
      if (i == Store) e.copyBufferToBuffer(y.store, 0, buffers[i], 0, n);
      else e.copyTextureToBuffer(tex[i], buffers[i], 0, row);
    }
  }
  Digest read(A pixels) {
    Image image;
    for (U i = 0; i < Planes; ++i) {
      const auto* p = static_cast<const std::uint8_t*>(d.mapRead(buffers[i]));
      require(p != nullptr, "legacy readback failed");
      image[i].assign(p, p + buffers[i]->desc.size);
    }
    return digest(image, pixels);
  }
};

struct Timer final : tier1::PassTimer {
  struct Pair { tier1::Phase phase; U first, last; };
  std::vector<Pair> pairs;
  void begin(rhi::CommandEncoder& e, tier1::Phase phase) override {
    pairs.push_back({phase, e.writeTimestamp(), ~0u});
  }
  void end(rhi::CommandEncoder& e, tier1::Phase phase) override {
    require(pairs.back().phase == phase, "legacy bracket order");
    pairs.back().last = e.writeTimestamp();
  }
  void add(rhi::Device& d, rhi::SubmitSerial serial, Row& row) {
    std::vector<A> ns(2 + 2 * pairs.size());
    require(d.readTimestamps(serial, ns) && ns.back() > ns.front(), "missing legacy interval");
    row.gpu += ns.back() - ns.front();
    row.stamps += U(ns.size());
    for (const auto& p : pairs) {
      require(ns.at(p.last) >= ns.at(p.first), "negative pass time");
      const char* name = p.phase == tier1::Phase::Opaque ? "opaque" :
                         p.phase == tier1::Phase::Build ? "build" : "resolve";
      row.split[name] += ns[p.last] - ns[p.first];
    }
  }
};

class Legacy {
  rhi::Device& d;
  tier1::Tier1Pass pass;
  tier1::PreparedPtr prepared;
  A pixels;

 public:
  Legacy(rhi::Device& device, Shot& shot, U width, std::string_view form)
      : d(device), pass(d, width, width * 9 / 16, 1, {}, form),
        prepared(pass.prepare(*flatbuffers::GetRoot<schema::FrameSnapshot>(shot.snapshot.data()),
                              steps, shot.resources)), pixels(A(width) * (width * 9 / 16)) {
    require(pass.steps_3d(*prepared) == steps, "collapsed legacy shutter");
  }

  Row run(Mode mode) {
    Row row;
    const auto start = Clock::now();
    for (;;) {
      pass.begin(0, *prepared);
      for (U k = 0; k < steps; ++k) {
        LegacyCapture capture{d};
        Timer timer;
        auto* e = d.beginCommands();
        if (mode != Mode::Capture) e->writeTimestamp();
        if (!k) pass.prepass(*e, *prepared);
        const auto& y = pass.record(*e, 0, *prepared, k, mode == Mode::Split ? &timer : nullptr);
        if (mode != Mode::Capture) e->writeTimestamp();
        else capture.record(*e, y);
        const auto serial = d.submit(e);
        d.wait(serial);
        if (mode == Mode::Capture) row.hashes[k] = capture.read(pixels);
        else timer.add(d, serial, row);
      }
      const auto usage = pass.check(0);
      require(!d.errorCount(), "legacy device error");
      row.peak = std::max(row.peak, pass.device_bytes());
      if (!usage.overflow) break;
      require(++row.retries < 12, "legacy retry limit");
    }
    row.wall = elapsed(start);
    return row;
  }
};

// A mismatch is an identity finding, not licence to treat two paths as
// equivalent. Keep its plane/step and the independent timings in one log.
void compare(U width, const char* pair, const Exposure& reference, const Exposure& next) {
  U changed = 0;
  for (U k = 0; k < steps; ++k) {
    for (U p = 0; p < Planes; ++p) {
      if (reference[k][p] == next[k][p]) continue;
      ++changed;
      std::cout << "different width=" << width << " pair=" << pair << " step=" << k << " plane=" << names[p]
                << " first=" << reference[k][p].hex() << " second=" << next[k][p].hex() << "\n";
    }
  }
  std::cout << "identity width=" << width << " pair=" << pair << " differing_plane_steps=" << changed
            << " equal=" << (changed ? "no" : "yes") << std::endl;
}

void native(bool validate) {
  gpu::DeviceOptions options;
  options.validation = validate;
  options.submissionTiming = !validate;
  options.backend = gpu::Backend::Metal;
  std::string error;
  auto d = gpu::Device::create(options, &error);
  require(d && d->deviceClass() == gpu::DeviceClass::AppleTile && d->validationState().on() == validate,
          "expected Metal with requested validation: " + error);
  rhi::DeviceOptions old;
  old.validation = validate;
  auto legacy = rhi::createDevice(rhi::Backend::Metal, old);
  require(legacy && legacy->caps().adapter == d->facts().adapter && legacy->caps().validation == validate,
          "expected the same Metal adapter and validation");
  Shot shot;
  for (U width : {1920u, 3840u}) {
    std::cout << "view3d width=" << width << " validation=" << validate << std::endl;
    Legacy tile(*legacy, shot, width, tier1::kTile);
    Legacy old_lists(*legacy, shot, width, tier1::kAbufPxCs);
    {
      Lists lists(*d, shot.resources, shot.snapshot, width, true);
      const auto baseline = old_lists.run(Mode::Capture);
      const auto candidate = lists.run(Mode::Capture);
      const auto local = tile.run(Mode::Capture);
      require(baseline.hashes.front() != baseline.hashes.back(), "stationary legacy control");
      require(candidate.nodes && candidate.tail32, "missing lists or tail work");
      compare(width, "old_tile:new_lists", local.hashes, candidate.hashes);
      compare(width, "old_lists:new_lists", baseline.hashes, candidate.hashes);
      compare(width, "old_lists:old_tile", baseline.hashes, local.hashes);
    }
    if (validate) continue;
    Lists lists(*d, shot.resources, shot.snapshot, width, false);
    // Same device conditions per block. Each whole row has no inner
    // timestamps. Separate split rows include every tail page and arguments.
    for (U i = 0; i < 8; ++i) {
      for (U j = 0; j < 3; ++j) {
        const U arm = (i + (i % 2 ? 2 - j : j)) % 3;
        auto row = arm == 0 ? tile.run(Mode::Whole) :
                   arm == 1 ? lists.run(Mode::Whole) : old_lists.run(Mode::Whole);
        if (i >= 2) row.print(width, arm == 0 ? "old_tile" : arm == 1 ? "new_lists" : "old_lists", i - 2);
      }
    }
    for (U round = 0; round < 3; ++round) {
      auto row = lists.run(Mode::Split);
      require(row.split.contains("build") && row.split.contains("resolve") &&
              row.split.contains("args") && row.split.contains("tail"), "missing pass time");
      row.split["resolve_total"] = row.split.at("resolve") + row.split.at("args") + row.split.at("tail");
      row.print(width, "new_lists_split", round);
      old_lists.run(Mode::Split).print(width, "old_lists_split", round);
    }
  }
  require(!d->errorCount() && !legacy->errorCount(), "device errors during comparison");
}

TEST(ViewCompareMetal, Validate) { native(true); }
TEST(ViewCompareMetal, Measure) { native(false); }
}  // namespace
}  // namespace palladion::render::view3d
