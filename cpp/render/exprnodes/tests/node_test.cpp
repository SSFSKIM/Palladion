// engine.expr_surface on the trace device (no GPU: nothing a kernel computes is checked here; that is the identity
// harness's, pld-exprnodes-check): both evaluators' registration (D18), a frame's many surfaces in two nodes (D23), the
// table that a node packs, the declared uses, the cut (D21), reuse across frames, the counts, and the refusals by name.
#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <cstring>
#include <mutex>
#include <set>
#include <tuple>

#include "fixtures.h"
#include "palladion/gpu/testkit.h"
#include "palladion/gpu/trace.h"
#include "palladion/render/expr/columns.h"
#include "palladion/render/expr/tape.h"

namespace palladion::render::exprnodes::test {
namespace {

using namespace graph;
using gpu::DeviceClass;

constexpr DeviceClass kClasses[] = {DeviceClass::AppleTile, DeviceClass::VulkanCore};
const char* name(DeviceClass c) { return c == DeviceClass::AppleTile ? "apple_tile" : "vulkan_core"; }

/// A frame of `cases`, each standing at `x`, its package opened over them.
struct World {
  Resources res;
  std::shared_ptr<const scene::FrameDescription> d;
  std::shared_ptr<const Package> pkg;
  explicit World(const std::vector<SurfaceCase>& cases, float x = 0) {
    std::vector<scene::Draw3> draws;
    for (const SurfaceCase& c : cases) {
      draws.push_back(kernel_draw(c, res, leaf_count_of(c)));
      draws.back().model[0].at[0] = x;
    }
    d = frame_of(std::move(draws));
    pkg = Package::open(res.fn(), surfaces_of(std::span(&d, 1)));
  }
};

/// The graph passes the expression node recorded in `u`.
std::vector<std::uint32_t> expr_passes(const Unit& u) {
  std::vector<std::uint32_t> out;
  for (std::uint32_t p = 0; p < u.labels.passes.size(); ++p)
    if (u.labels.passes[p].starts_with("engine.expr_surface#")) out.push_back(p);
  return out;
}

TEST(ExprNode, TapeIsRegisteredWithTheEngineAndKernelThroughThePackageHook) {
  const auto orders = two_orders();
  World w({orders[0], orders[1]});
  const auto tape = tape_registry();
  const Implementation* t = tape->implementation(kKind, kTapeImplementation);
  ASSERT_NE(t, nullptr);
  EXPECT_EQ(t->group_id(), "tape");
  EXPECT_EQ(t->classes, (std::vector<DeviceClass>{DeviceClass::AppleTile, DeviceClass::VulkanCore}));
  EXPECT_EQ(t->forms.main, kForm);
  EXPECT_EQ(t->forms.ids, "");
  EXPECT_FALSE(t->exec.regional) << "a Records writer declares no regional";
  for (const auto& m : t->exec.modules) EXPECT_TRUE(m->noContract) << m->id;
  EXPECT_EQ(tape->implementation(kKind, kKernelImplementation), nullptr) << "the engine's snapshot holds no kernels";

  const auto kernel = kernel_registry(w.pkg);
  const Implementation* k = kernel->implementation(kKind, kKernelImplementation);
  ASSERT_NE(k, nullptr);
  EXPECT_EQ(k->group_id(), "kernel");
  EXPECT_EQ(k->exec.modules.size(), 1 + w.pkg->structures().size());  // the fused module, then the kernels
  for (std::size_t i = 1; i < k->exec.modules.size(); ++i)
    EXPECT_EQ(k->exec.modules[i]->id.rfind("exprnodes.kernel.", 0), 0u) << k->exec.modules[i]->id;
  EXPECT_NE(tape->content_hash(), kernel->content_hash());

  for (DeviceClass c : kClasses) {
    SCOPED_TRACE(name(c));
    std::string e;
    const auto group = [&](const char* preset, const RegistrySnapshot& reg) -> std::string {
      const auto p = builtin_preset(preset, reg);
      if (!p) return "no preset";
      const auto r = resolve_preset(*p, reg, c, gpu::trace::factsFor(c), &e);
      return r ? std::string(r->group(kKind)) : "unresolved";
    };
    EXPECT_EQ(group("preview", *tape), "tape") << e;
    EXPECT_EQ(group("preview", *kernel), "tape") << e;
    EXPECT_EQ(group("master-1080p", *kernel), "kernel") << e;
    // A preset whose evaluator is the kernel fails to resolve against a snapshot without the package's group, by name.
    EXPECT_EQ(group("master-1080p", *tape), "unresolved");
    EXPECT_NE(e.find("kernel"), std::string::npos) << e;
  }
}

// A preset resolves a group for every implemented kind, whatever the scene holds, so a package with no expression
// surface needs a `kernel` group too, or no master preset would resolve for it. Its group has no emitted kernel, is one
// snapshot for every such package, and still refuses a surface by name.
TEST(ExprNode, APackageWithNoSurfaceHasAnEmptyKernelGroupThatEveryBuiltInPresetResolves) {
  World w({two_orders()[0]});
  const auto empty = [&] { return Package::open(w.res.fn(), {}); };
  const auto reg = kernel_registry(empty());
  const Implementation* k = reg->implementation(kKind, kKernelImplementation);
  ASSERT_NE(k, nullptr);
  EXPECT_EQ(k->group_id(), kKernelGroup);
  EXPECT_EQ(k->exec.modules.size(), 1u) << "the fused module alone";
  EXPECT_EQ(kernel_registry(empty())->content_hash(), reg->content_hash()) << "the same for every such package";
  EXPECT_NE(kernel_registry(w.pkg)->content_hash(), reg->content_hash());
  for (DeviceClass c : kClasses)
    for (const std::string& preset : builtin_preset_names()) {
      SCOPED_TRACE(std::string(name(c)) + ", " + preset);
      std::string e;
      const auto p = builtin_preset(preset, *reg);
      ASSERT_TRUE(p);
      const auto r = resolve_preset(*p, *reg, c, gpu::trace::factsFor(c), &e);
      ASSERT_TRUE(r) << e;
      EXPECT_EQ(r->group(kKind), preset.starts_with("master") ? "kernel" : "tape");
    }
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::AppleTile);
  FrameSetup f(*dev, reg, w.d, w.pkg);
  ASSERT_TRUE(f.error.empty()) << f.error;
  const Instantiated in = instantiate(f.ic);
  ASSERT_FALSE(in.instance);
  EXPECT_NE(in.error.find("holds no kernel of structure"), std::string::npos) << in.error;
}

// D23: a frame of many small surfaces has two nodes, each today's three passes with one Stream region: a dispatch a pass,
// but one for each kernel in the Kernel evaluator's evaluate pass. The region says of every surface where its own inputs
// lie, and holds each tape or constant block once.
TEST(ExprNode, ManySmallSurfacesShareTwoNodes) {
  const auto orders = two_orders();
  const auto ops = op_surfaces();
  std::vector<SurfaceCase> cases;  // twelve of each of four kernels, two of which have a leaf
  for (std::uint32_t i = 0; i < 12; ++i)
    for (const SurfaceCase* kind : {&orders[0], &ops[0], &orders[1], &ops[1]}) {
      SurfaceCase& c = cases.emplace_back(*kind);
      c.u = 2 + i, c.v = 2 + i % 3;
      c.domain[0] = -float(i);
      for (float& leaf : c.leaves) leaf += float(i);
    }
  World w(cases);
  for (DeviceClass c : kClasses)
    for (Evaluator ev : {Evaluator::Tape, Evaluator::Kernel}) {
      SCOPED_TRACE(std::string(name(c)) + (ev == Evaluator::Tape ? " tape" : " kernel"));
      auto dev = gpu::trace::TraceDevice::running(c);
      std::map<std::uint32_t, std::pair<Pass, std::uint32_t>> dispatches;  // per pass of the unit
      Options o;
      o.observe = [&](Pass p, const Options::Dispatched& d) {
        EXPECT_EQ(d.bytes, sizeof(ExprPush));
        dispatches[d.site].first = p, ++dispatches[d.site].second;
      };
      FrameSetup f(*dev, ev == Evaluator::Tape ? tape_registry(o) : kernel_registry(w.pkg, o), w.d, w.pkg);
      ASSERT_TRUE(f.error.empty()) << f.error;
      const Instantiated in = instantiate(f.ic);
      ASSERT_TRUE(in.instance) << in.error;
      ASSERT_EQ(in.instance->units.size(), 1u);
      const Unit& u = in.instance->units[0];
      const auto passes = expr_passes(u);
      ASSERT_EQ(passes.size(), 2u * 3u) << in.instance->print();
      for (std::size_t k = 0; k < passes.size(); ++k) {
        const gpu::PassDecl& p = u.graph.passes[passes[k]];
        EXPECT_EQ(p.kind, gpu::PassKind::Compute);
        ASSERT_EQ(p.useCount, 2u);
        const gpu::UseDecl &input = u.graph.uses[p.firstUse], &out = u.graph.uses[p.firstUse + 1];
        EXPECT_EQ(input.access, gpu::Access::Read);
        EXPECT_EQ(u.graph.slots[input.slot].memory, gpu::Memory::Stream);
        EXPECT_EQ(out.access, k % 3 == 0 ? gpu::Access::Write : gpu::Access::ReadWrite);
        EXPECT_EQ(u.parts[p.firstUse + 1].parts, 0) << "a whole write";
      }
      auto a = dev->admit(dev->frameBudget(), u.reservation);
      ASSERT_TRUE(a.frame) << a.what;
      std::string error;
      regions::ProducerCounts n;
      {
        regions::CounterScope scope(&n);
        ASSERT_TRUE(prepare(*in.instance, 0, *a.frame, f.ic, &error)) << error;
      }
      std::size_t nodes = 0;
      std::uint64_t bytes = 0;
      const std::string prefix = std::string(kKind) + "#";
      for (std::uint32_t s = 0; s < u.graph.slots.size(); ++s) {
        const gpu::SlotDecl& sd = u.graph.slots[s];
        if (sd.memory != gpu::Memory::Stream) continue;
        ++nodes, bytes += sd.bytes;
        const std::string& label = u.labels.slots[s];
        ASSERT_TRUE(label.starts_with(prefix)) << label;
        const Node& node = f.graph->nodes()[f.canon->graph_node.at(std::stoul(label.substr(prefix.size())))];
        const FrameData::Prepared* g = f.data->find(node.params[0].hash);
        ASSERT_NE(g, nullptr);
        ASSERT_EQ(g->entries.size(), cases.size() / 2);
        std::vector<std::uint32_t> packed(sd.bytes / 4);
        std::memcpy(packed.data(), a.frame->stream(sd.key, sd.bytes).bytes.data(), sd.bytes);
        std::size_t needed = g->entries.size() * sizeof(Record) / 4;
        std::set<const Surface*> packed_once;
        for (std::size_t i = 0; i < g->entries.size(); ++i) {
          const scene::Kernel& k = *g->entries[i].kernel;
          const Surface* lowered = w.pkg->find(k.kernel, k.outputs);
          ASSERT_NE(lowered, nullptr);
          Record r;
          std::memcpy(&r, packed.data() + i * sizeof r / 4, sizeof r);
          EXPECT_EQ(r.job, job_record(k, g->entries[i].layout, g->entries[i].offset));
          ASSERT_LE(r.leaves + k.params.size(), packed.size());
          EXPECT_TRUE(k.params.empty() || !std::memcmp(packed.data() + r.leaves, k.params.data(), 4 * k.params.size()));
          const std::vector<std::uint32_t>& aux = ev == Evaluator::Tape ? lowered->tape : lowered->constants;
          ASSERT_LE(r.aux + aux.size(), packed.size());
          EXPECT_TRUE(std::equal(aux.begin(), aux.end(), packed.begin() + r.aux));
          needed += k.params.size() + (packed_once.insert(lowered).second ? aux.size() : 0);
        }
        EXPECT_EQ(packed.size(), needed);
      }
      EXPECT_EQ(nodes, 2u);
      EXPECT_EQ(ev == Evaluator::Tape ? n.tape_evaluations : n.kernel_evaluations, cases.size());
      EXPECT_EQ(ev == Evaluator::Tape ? n.kernel_evaluations : n.tape_evaluations, 0u);
      EXPECT_EQ(n.expr_stream_bytes, bytes);
      EXPECT_GT(n.expr_prepare_ns, 0u);
      auto rec = dev->record(a.frame, u.graph, u.bindings, u.labels);
      ASSERT_EQ(rec->state(), gpu::RecordingState::Recording) << rec->refusal();
      ASSERT_TRUE(record(*in.instance, 0, *rec, *dev, f.ic, &error)) << error;
      EXPECT_EQ(dispatches.size(), passes.size());
      for (const auto& [site, made] : dispatches)
        EXPECT_EQ(made.second, made.first == Pass::Evaluate && ev == Evaluator::Kernel ? 2u : 1u);
      gpu::Serial last = 0;
      for (std::uint32_t s = 0; s < u.graph.segments.size(); ++s) {
        const gpu::SegmentRef seg{rec, s};
        last = dev->submit({&seg, 1});
        EXPECT_NE(last, 0u) << rec->refusal();
      }
      if (last) EXPECT_EQ(dev->wait(last).outcome, gpu::Outcome::Completed);
      a.frame->release();
    }
}

// The aux region holds what the evaluator reads: the tape (Tape), the hoisted constants (Kernel), by (resource,
// ordered outputs): the two orders of one graph have their own lowerings.
TEST(ExprNode, EachOrderOfOneGraphHasItsOwnLoweringAndAuxiliaryData) {
  const auto orders = two_orders();
  World w({orders[0], orders[1]});
  ASSERT_EQ(w.pkg->surfaces().size(), 2u);
  const Surface& a = w.pkg->surfaces()[0];
  const Surface& b = w.pkg->surfaces()[1];
  EXPECT_EQ(a.key.kernel, b.key.kernel) << "one graph, one resource";
  EXPECT_NE(a.key.outputs, b.key.outputs);
  EXPECT_NE(a.tape, b.tape);
  // The hoisted constants are the graph's, the same set in either order; the structure key holds the order, so each
  // order has its own kernel.
  EXPECT_EQ(a.constants, b.constants);
  EXPECT_NE(a.structure, b.structure);
  for (const Surface* s : {&a, &b}) {
    std::string e;
    auto l = expr::lower(orders[0].graph, s->key.outputs, 2, e);
    ASSERT_TRUE(l) << e;
    auto t = expr::compile_tape(*l, e);
    ASSERT_TRUE(t) << e;
    EXPECT_EQ(s->tape, t->words);
    std::vector<std::uint32_t> bits;
    for (float c : l->constants) bits.push_back(std::bit_cast<std::uint32_t>(c));
    EXPECT_EQ(s->constants, bits);
    EXPECT_EQ(s->structure, l->structure);
  }
}

// The tables that surfaces read along themselves lie in the region once, whoever reads them, and each surface's headers
// say where, counted from its own words. Another component is other samples and the same kernel.
TEST(ExprNode, SurfacesShareTheTablesThatTheyRead) {
  std::vector<SurfaceCase> cases;
  const auto coarse = wave_table(17), fine = wave_table(400);
  for (std::uint32_t i = 0; i < 6; ++i) {
    pe::Builder b;
    const auto x = b.param(0), y = b.param(1);
    const auto z = b.sampled(i % 2 ? coarse : fine, 0, x * double(i + 1), i / 2 % 2);
    cases.push_back(make_case("reader", std::move(b), {x.id, y.id, z.id}, 4, 4, {-1, 1, 0, 1}, {}));
  }
  World w(cases);
  EXPECT_EQ(w.pkg->structures().size(), 1u);
  std::map<const std::vector<std::uint32_t>*, int> columns;
  for (const Surface& s : w.pkg->surfaces()) {
    ASSERT_EQ(s.columns.size(), 1u) << s.error;
    ++columns[s.columns[0].get()];
  }
  EXPECT_EQ(columns.size(), 4u);
  for (Evaluator ev : {Evaluator::Tape, Evaluator::Kernel}) {
    SCOPED_TRACE(ev == Evaluator::Tape ? "tape" : "kernel");
    auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
    FrameSetup f(*dev, ev == Evaluator::Tape ? tape_registry() : kernel_registry(w.pkg), w.d, w.pkg);
    ASSERT_TRUE(f.error.empty()) << f.error;
    const Instantiated in = instantiate(f.ic);
    ASSERT_TRUE(in.instance) << in.error;
    const Unit& u = in.instance->units[0];
    auto a = dev->admit(dev->frameBudget(), u.reservation);
    ASSERT_TRUE(a.frame) << a.what;
    std::string error;
    ASSERT_TRUE(prepare(*in.instance, 0, *a.frame, f.ic, &error)) << error;
    for (const gpu::SlotDecl& sd : u.graph.slots) {
      if (sd.memory != gpu::Memory::Stream) continue;
      std::vector<std::uint32_t> packed(sd.bytes / 4);
      std::memcpy(packed.data(), a.frame->stream(sd.key, sd.bytes).bytes.data(), sd.bytes);
      const auto& entries = f.data->groups()[0].entries;
      std::size_t needed = entries.size() * sizeof(Record) / 4 + 2 * 2 * (17 + 400);  // two components, value and slope
      for (std::size_t i = 0; i < entries.size(); ++i) {
        Record r;
        std::memcpy(&r, packed.data() + i * sizeof r / 4, sizeof r);
        const Surface& s = *entries[i].surface;
        const std::vector<std::uint32_t>& own = ev == Evaluator::Tape ? s.tape : s.constants;
        needed += own.size();
        const std::uint32_t* header = &packed[r.aux + (ev == Evaluator::Tape ? s.tape_headers : s.headers)];
        const std::vector<std::uint32_t>& samples = *s.columns[0];
        EXPECT_EQ(header[1], (samples.size() / 2) | expr::kCurve);
        ASSERT_LE(r.aux + std::size_t(header[0]) + samples.size(), packed.size());
        EXPECT_TRUE(std::equal(samples.begin(), samples.end(), packed.begin() + r.aux + header[0]));
      }
      EXPECT_EQ(packed.size(), needed);
    }
    a.frame->release();
  }
}

// D21 and D23: every unit of every pass is dispatched once, however the passes are cut: at the finest chunk, by chunks that
// straddle a step's main and seam units, its steps and the surfaces, uncut, and uncut past kFold (the fold: x = kFold,
// y = 2, the second row partly filled). A chunk is one dispatch, or in the Kernel evaluator's evaluate pass one for each
// kernel it reaches, and every dispatch names exactly the records whose units it holds. The flags pass's units go on
// with those of the folded surfaces' lines: a dispatch of their own, counted from their first, which names every record.
TEST(ExprNode, EveryUnitIsDispatchedOnce) {
  std::vector<SurfaceCase> small = many_surfaces();
  std::erase_if(small, [](const SurfaceCase& c) { return c.leaves.empty(); });  // so that they are one node
  const std::vector<SurfaceCase> large = {seam_case("folded", 1024, 520, {0, 1, 0, 1}, {0.0f, 0.4f, 1.3f, 2.9f},
                                                    [](auto u, auto v, auto t, auto) { return torus(u, v, t); })};
  struct Case {
    const char* name;
    const std::vector<SurfaceCase>* surfaces;
    std::uint32_t chunk;  // units a chunk (0: uncut)
  };
  for (const Case& k : {Case{"finest", &small, 1}, {"by 3", &small, 3}, {"by 7", &small, 7}, {"uncut", &small, 0},
                        {"folded", &large, 0}}) {
    World w(*k.surfaces);
    for (DeviceClass cls : kClasses)
      for (Evaluator ev : {Evaluator::Tape, Evaluator::Kernel}) {
        SCOPED_TRACE(std::string(k.name) + " " + name(cls) + (ev == Evaluator::Tape ? " tape" : " kernel"));
        auto dev = gpu::trace::TraceDevice::running(cls);
        // Cut: one microsecond a unit, dispatch_ns the chunk's units in microseconds. Uncut: a picosecond a unit, so no
        // class's default bound cuts the axis.
        Coefficients unit;
        for (auto& price : unit.group_fs) price = Coefficients::Fs::fs(k.chunk ? 1'000'000'000 : 1'000);
        Options o;
        o.coefficients = unit;
        std::mutex lock;  // the observer is told on the recording threads
        std::map<std::pair<int, std::uint64_t>, std::vector<Options::Dispatched>> chunks;  // by pass and first unit
        o.observe = [&](Pass p, const Options::Dispatched& d) {
          std::lock_guard<std::mutex> g(lock);
          chunks[{int(p), d.chunk.begin}].push_back(d);
        };
        std::vector<std::pair<std::string, std::uint64_t>> tuning;
        if (k.chunk) tuning.push_back({"dispatch_ns", std::uint64_t(k.chunk) * 1000});
        FrameSetup f(*dev, ev == Evaluator::Tape ? tape_registry(o) : kernel_registry(w.pkg, o), w.d, w.pkg, 4,
                     Answer::Keep, {}, tuning);
        ASSERT_TRUE(f.error.empty()) << f.error;
        const Products got = run_frame(f);
        ASSERT_TRUE(got.error.empty()) << got.error;
        ASSERT_EQ(f.data->groups().size(), 1u);
        const FrameData::Prepared& g = f.data->groups()[0];
        std::size_t folded = 0;
        for (int p = 0; p < 3; ++p) {
          const int axis = p ? 1 : 0;
          const std::uint64_t surfaces = g.units[axis], whole = surfaces + (Pass(p) == Pass::Flags ? g.fold_units : 0);
          const auto first = [&](std::uint32_t i) {
            return i < g.records.size() ? std::uint64_t(g.records[i].first[axis]) : surfaces;
          };
          std::uint64_t next = 0;  // every unit before it was dispatched once
          for (const auto& [at, calls] : chunks) {
            if (at.first != p) continue;
            ASSERT_EQ(at.second, next) << "pass " << p;
            const std::uint64_t end = k.chunk ? std::min<std::uint64_t>(whole, next + k.chunk) : whole;
            std::set<std::uint32_t> kernels;
            for (const Options::Dispatched& d : calls) {
              const ExprPush& q = d.push;
              if (next >= surfaces) {  // the folds' units
                ++folded;
                EXPECT_EQ(surfaces + q.unit_base, next);
                EXPECT_EQ(q.first, 0u);
                EXPECT_EQ(q.count, g.records.size());
                next = surfaces + q.unit_end;
                continue;
              }
              ASSERT_EQ(q.unit_base, next);
              ASSERT_LT(q.unit_base, q.unit_end);
              next = q.unit_end;
              const std::uint32_t units = q.unit_end - q.unit_base;
              EXPECT_EQ(d.x, std::min(units, kFold));
              EXPECT_EQ(d.y, (units + kFold - 1) / kFold);
              EXPECT_LE(first(q.first), q.unit_base);
              EXPECT_GT(first(q.first + 1), q.unit_base);
              EXPECT_LT(first(q.first + q.count - 1), q.unit_end);
              EXPECT_GE(first(q.first + q.count), q.unit_end);
              if (p || ev == Evaluator::Tape) continue;
              const std::uint32_t kernel = g.entries[q.first].surface->kernel;
              EXPECT_TRUE(kernels.insert(kernel).second) << "two dispatches of one kernel";
              for (std::uint32_t i = q.first; i < q.first + q.count; ++i) EXPECT_EQ(g.entries[i].surface->kernel, kernel);
            }
            if (p || ev == Evaluator::Tape) EXPECT_EQ(calls.size(), at.second < surfaces && end > surfaces ? 2u : 1u);
            EXPECT_EQ(next, end) << "pass " << p;
          }
          EXPECT_EQ(next, whole) << "pass " << p;
        }
        EXPECT_EQ(folded > 0, k.surfaces == &small);  // many_surfaces holds folded ones
        EXPECT_EQ(chunks.begin()->second[0].y, k.surfaces == &large ? 2u : 1u);
      }
  }
}

// A surface that only moves keeps its product, and a leaf that changes evaluates again only the surfaces with leaves.
TEST(ExprNode, OnlyWhatChangedIsEvaluatedAgain) {
  const auto orders = two_orders();
  const auto ops = op_surfaces();
  const std::vector<SurfaceCase> cases = {orders[0], ops[0], orders[1], ops[1], ops[2]};
  std::vector<SurfaceCase> later = cases;
  later[2].leaves[0] += 1;
  const World still(cases), moved(cases, 3), changed(later, 3);
  ASSERT_NE(still.d->scene3->hash, moved.d->scene3->hash);
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
  LocalResolver store(*dev, dev->derivedBudget());
  store.policy = [](const ProductRequest&) { return Answer::Publish; };
  const auto reg = tape_registry();
  for (const auto& [what, w, evaluated] : {std::tuple{"first", &still, 5u}, {"again", &still, 0u}, {"moved", &moved, 0u},
                                           {"a leaf changed", &changed, 2u}}) {
    SCOPED_TRACE(what);
    FrameSetup f(*dev, reg, w->d, w->pkg, 1, Answer::Publish, {}, {}, &store);
    ASSERT_TRUE(f.error.empty()) << f.error;
    regions::ProducerCounts n;
    regions::CounterScope scope(&n);
    const Products got = run_frame(f);
    ASSERT_TRUE(got.error.empty()) << got.error;
    EXPECT_EQ(n.tape_evaluations, evaluated);
    EXPECT_EQ(n.expr_stream_bytes > 0, evaluated > 0);
  }
}

/// The first error of instantiating a frame of `cases` whose description is `d`, on a trace device.
std::string refusal(const std::shared_ptr<const scene::FrameDescription>& d, const World& w, std::uint32_t steps = 1,
                    std::vector<std::pair<std::string, std::uint64_t>> tuning = {}) {
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::AppleTile);
  FrameSetup f(*dev, tape_registry(), d, w.pkg, steps, Answer::Keep, {}, std::move(tuning));
  if (!f.error.empty()) return f.error;
  const Instantiated in = instantiate(f.ic);
  return in.instance ? std::string() : in.error;
}

TEST(ExprNode, ItsRefusalsAreByName) {
  const auto orders = two_orders();
  World w({orders[0]});
  ASSERT_EQ(refusal(w.d, w), "");
  // Leaves of neither one step nor the frame's shutter steps.
  {
    SurfaceCase c = orders[0];
    c.leaves = {0.1f, 0.2f, 0.3f};
    World x({c});
    const std::string e = refusal(x.d, x, 2);
    EXPECT_NE(e.find("its leaves hold 3 steps, neither 1"), std::string::npos) << e;
  }
  // A grid below 2 x 2, among surfaces that are sound.
  {
    SurfaceCase c = orders[0];
    c.v = 1;
    World x({orders[0], c, orders[1]});
    const std::string e = refusal(x.d, x);
    EXPECT_NE(e.find("at least 2 x 2"), std::string::npos) << e;
  }
  // A surface the package did not lower when it opened.
  {
    World x({orders[0]});
    x.pkg = Package::open(x.res.fn(), {});
    const std::string e = refusal(x.d, x);
    EXPECT_NE(e.find("was not lowered when the package opened"), std::string::npos) << e;
  }
  // Leaves of no step, and of more than abi.h's steps a dispatch: refused by name in sizes, not as a zero-sized product.
  {
    SurfaceCase c = orders[0];
    ASSERT_GT(leaf_count_of(c), 0u);
    c.leaves.clear();
    World x({c});
    const std::string e = refusal(x.d, x);
    EXPECT_NE(e.find("its leaves hold 0 steps, outside 1 to abi.h's 65535"), std::string::npos) << e;
  }
  {
    SurfaceCase c = orders[0];
    c.u = c.v = 2;
    c.leaves = leaves_at(leaf_count_of(c), std::vector<float>(65536, 0.25f));
    World x({c});
    const std::string e = refusal(x.d, x);
    EXPECT_NE(e.find("its leaves hold 65536 steps, outside 1 to abi.h's 65535"), std::string::npos) << e;
  }
  // A product past slot_bytes_limit.
  {
    const std::string e = refusal(w.d, w, 1, {{"slot_bytes_limit", 4096}});
    EXPECT_NE(e.find("the streams need"), std::string::npos) << e;
  }
}

// A dispatch lasts at least as long as its deepest thread (kDepth): a tape deep enough that one dispatch alone is past
// apple_tile's hard ceiling (hard_dispatch_ns) is refused at its finest chunk by name, under the table's own row; the
// same surface under Kernel, whose depth is cheap, is admitted.
TEST(ExprNode, ADeepTapeIsRefusedAtItsFinestChunk) {
  using E = pe::Builder::E;
  pe::Builder b;
  const E u = b.param(0), v = b.param(1);
  // 20,000 trips of an invariant update: about 40,000 tape instructions a sample, about 34 ms of depth at 850 ns.
  const E z = b.loop(20'000, {u}, [&](E, std::span<const E>) -> std::vector<E> { return {v}; })[0];
  World w({make_case("deep tape", std::move(b), {u.id, v.id, z.id}, 8, 8, {0, 1, 0, 1}, {0.0f})});
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::AppleTile);
  {
    FrameSetup f(*dev, tape_registry(), w.d, w.pkg, 1, Answer::Keep, {}, {});
    ASSERT_TRUE(f.error.empty()) << f.error;
    const Instantiated in = instantiate(f.ic);
    ASSERT_FALSE(in.instance);
    ASSERT_TRUE(in.refusal) << in.error;
    EXPECT_EQ(in.refusal->kind, Refusal::Kind::DispatchBound) << in.error;
    EXPECT_EQ(in.refusal->pass, 0u);  // the evaluate pass
    EXPECT_GT(in.refusal->estimate_ps, in.refusal->bound_ps);
    EXPECT_NE(in.error.find(kKind), std::string::npos) << in.error;
  }
  {
    FrameSetup f(*dev, kernel_registry(w.pkg), w.d, w.pkg, 1, Answer::Keep, {}, {});
    ASSERT_TRUE(f.error.empty()) << f.error;
    const Instantiated in = instantiate(f.ic);
    EXPECT_TRUE(in.instance) << in.error;
  }
}

// D21: N3's lowering reads the declaration. A fixture row whose whole pass is over dispatch_ns is cut into the fewest
// chunks within it, each recorded as one dispatch of its units; one whose finest chunk is over it is lowered there, a
// unit a chunk, and reported; past apple_tile's hard ceiling it is refused with a typed DispatchBound naming the
// evaluate pass.
TEST(ExprNode, TheLoweringReadsTheDeclaration) {
  const auto orders = two_orders();
  World w({orders[0]});  // 24 x 16, one step: 6 groups, and one seam group
  const StreamsLayout l = streams_layout(24, 16, 1);
  ASSERT_EQ(extent(Pass::Evaluate, l), 6u);
  ASSERT_EQ(extent(Pass::Fixup, l), 7u);
  const std::vector<std::pair<std::string, std::uint64_t>> tuning = {{"dispatch_ns", 1000}};
  for (DeviceClass cls : kClasses) {
    SCOPED_TRACE(name(cls));
    auto dev = gpu::trace::TraceDevice::running(cls);
    {
      // 100 ns a dispatch, 150 ns a unit, and the bound holds one dispatch (N3's PassCut::single: one fixed term):
      // every pass holds 6 units a chunk, so evaluate's 6 units are 1 chunk and fix-up's and flags' 7 are 2 each.
      Options o;
      Coefficients c;
      for (int p = 0; p < 3; ++p) c.dispatch_fs[p] = Coefficients::Fs::fs(100'000'000), c.group_fs[p] = Coefficients::Fs::fs(150'000'000);
      o.coefficients = c;
      std::map<int, std::uint64_t> units;
      o.observe = [&](Pass p, const Options::Dispatched& d) { units[int(p)] += d.push.unit_end - d.push.unit_base; };
      FrameSetup f(*dev, tape_registry(o), w.d, w.pkg, 1, Answer::Keep, {}, tuning);
      ASSERT_TRUE(f.error.empty()) << f.error;
      const Instantiated in = instantiate(f.ic);
      ASSERT_TRUE(in.instance) << in.error;
      EXPECT_EQ(expr_passes(in.instance->units[0]).size(), 1u + 2u + 2u) << in.instance->print();
      (void)run_frame(f);
      EXPECT_EQ(units[0], 6u);
      EXPECT_EQ(units[1], 7u);
      EXPECT_EQ(units[2], 7u);
    }
    // One evaluate unit over the bound: under the class's hard ceiling each unit is an over-bound chunk of its own,
    // counted and reported; past the ceiling apple_tile refuses the frame by name, and vulkan_core, which has none, does
    // not.
    const std::uint64_t ceiling_ps = hard_dispatch_ns(DeviceClass::AppleTile) * 1000;
    for (const std::uint64_t unit_ps : {std::uint64_t(2'000'000), ceiling_ps + 1'000'000}) {
      const bool past = unit_ps > ceiling_ps;
      SCOPED_TRACE(past ? "past the ceiling" : "over the bound");
      Options o;
      Coefficients c;
      c.group_fs[0] = Coefficients::Fs::fs(unit_ps * 1000);
      o.coefficients = c;
      FrameSetup f(*dev, tape_registry(o), w.d, w.pkg, 1, Answer::Keep, {}, tuning);
      ASSERT_TRUE(f.error.empty()) << f.error;
      const Instantiated in = instantiate(f.ic);
      if (past && cls == DeviceClass::AppleTile) {
        ASSERT_FALSE(in.instance);
        ASSERT_TRUE(in.refusal);
        EXPECT_EQ(in.refusal->kind, Refusal::Kind::DispatchBound) << in.error;
        EXPECT_EQ(in.refusal->pass, 0u);  // the evaluate pass
        EXPECT_EQ(in.refusal->estimate_ps, unit_ps);
        EXPECT_EQ(in.refusal->bound_ps, ceiling_ps);
        EXPECT_NE(in.error.find("expr.evaluate"), std::string::npos) << in.error;
      } else {
        ASSERT_TRUE(in.instance) << in.error;
        EXPECT_EQ(in.instance->over_bound_chunks, 6u) << "evaluate's six units";
        bool reported = false;
        for (const std::string& r : in.instance->reports) reported |= r.find("expr.evaluate") != std::string::npos;
        EXPECT_TRUE(reported);
      }
    }
  }
}

// N3's guard over provisional figures: on apple_tile the plan lists the three expression passes as provisional, and
// no compute pass of the frame without a Cost.
TEST(ExprNode, ThePlanListsTheThreePassesAsProvisionalOnAppleTile) {
  World w({two_orders()[0]});
  for (Evaluator ev : {Evaluator::Tape, Evaluator::Kernel}) {
    auto dev = gpu::trace::TraceDevice::running(DeviceClass::AppleTile);
    FrameSetup f(*dev, ev == Evaluator::Tape ? tape_registry() : kernel_registry(w.pkg), w.d, w.pkg);
    ASSERT_TRUE(f.error.empty()) << f.error;
    std::set<std::string> provisional;
    for (const ProvisionalCost& c : f.plan->provisional_costs()) {
      EXPECT_FALSE(c.no_cost) << c.implementation << " " << c.name;
      if (!c.no_cost) provisional.insert(c.name);
    }
    EXPECT_EQ(provisional, (std::set<std::string>{"expr.evaluate", "expr.fixup", "expr.flags"}));
  }
}

// N3's check of every declared Cost, on both classes, over the engine's registry with the Tape evaluator and a package's
// with the Kernel evaluator.
TEST(ExprNode, EveryDeclaredCostPassesN3sCheck) {
  World w({two_orders()[0]});
  for (const auto& reg : {tape_registry(), kernel_registry(w.pkg)})
    for (DeviceClass cls : kClasses) {
      std::string all;
      for (const std::string& found : check_declared_costs(*reg, cls)) all += found + "; ";
      EXPECT_EQ(all, "") << name(cls);
    }
}

}  // namespace
}  // namespace palladion::render::exprnodes::test
