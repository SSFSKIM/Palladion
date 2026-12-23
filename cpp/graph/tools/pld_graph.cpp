// pld-graph (C12 N3): prints a graph, its plan and an instance, and measures what planning costs on the CPU. Over N3's
// test kinds and its stand-ins for today's kinds (tests/exec_kinds.h), on the trace device: no GPU, no engine pass.
//
//   pld-graph plan [--graph 2d|3d|test] [--steps N] [--nodes N] [--class apple_tile|vulkan_core]
//                  [--answer keep|publish|read] [--ids 0|1] [--width W --height H] [--tuning name=value]...
//   pld-graph cost [--batches N]
//   pld-graph window [--batches N] [--frames N]
//   pld-graph list [--batches N] [--class apple_tile|vulkan_core]
//
// `cost` times, per graph and class, the median over batches of: building the graph (its nodes added and built, the
// order key included), its canonical shape (the walk and its hash, which only a miss of the order key pays), lowering
// it cold (no memo), the memo's hit by the shape's hash and by the order key (a frame's lookup), instantiating
// (answers keep and read), and
// on the instance's units the layer's validate and its derivation of synchronisation (gpu/src/derive.h, read-only: the
// layer's internal entry, as its own pld-gpu-handover measures it). Nanoseconds per call.
//
// `window` gives, for the temporal test kind (t.window over fill -> tint -> offset) and for today's 3D frame at 8 steps
// with t.denoise over each step's view, at windows of 0, 1 and 3, in a moving and a still scene: the graph's and the
// plan's sizes, lowering cold, N3's work per frame with the plan in the memo (the key, the lookup and the instance, with
// everything read and with everything produced), and the distinct shapes a run of frames lowers; and the closure of a
// window over a window.
//
// `list` gives what a long list port costs: N shared makers (a hash, a number and a part each; one byte component), one
// reader of them all in one compute pass, and an encode, at N of 14, 50, 100 and 300. Each step of a frame is timed on
// its own, `batches` frames of each, as median and p90: a frame whose shape was seen and whose makers are all stored, and
// one whose shape was not. The answers are LocalResolver's, so the frame loop's locks and its store are not in it.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <type_traits>
#include <vector>

#include "../../gpu/src/derive.h"
#include "../tests/exec_kinds.h"
#include "../tests/test_kinds.h"
#include "palladion/gpu/trace.h"

using namespace palladion;
using namespace palladion::graph;

namespace {

struct Args {
  std::string cmd, graph = "3d", answer = "keep";
  std::uint32_t steps = 8, nodes = 200, width = 1920, height = 1080, batches = 15, frames = 24, ids = 0;
  gpu::DeviceClass cls = gpu::DeviceClass::VulkanCore;
  std::vector<std::pair<std::string, std::uint64_t>> tuning;
};

[[noreturn]] void usage(const char* why) {
  std::fprintf(stderr, "pld-graph: %s\n", why);
  std::fprintf(stderr,
               "usage: pld-graph plan [--graph 2d|3d|test] [--steps N] [--nodes N] [--class apple_tile|vulkan_core]\n"
               "                      [--answer keep|publish|read] [--ids 0|1] [--width W --height H] [--tuning name=value]...\n"
               "       pld-graph cost [--batches N]\n"
               "       pld-graph window [--batches N] [--frames N]\n"
               "       pld-graph list [--batches N] [--class apple_tile|vulkan_core]\n");
  std::exit(2);
}

Args parse(int argc, char** argv) {
  Args a;
  if (argc < 2) usage("no command");
  a.cmd = argv[1];
  if (a.cmd != "plan" && a.cmd != "cost" && a.cmd != "window" && a.cmd != "list") usage("unknown command");
  for (int i = 2; i < argc; ++i) {
    const std::string k = argv[i];
    if (i + 1 >= argc) usage(("no value for " + k).c_str());
    const std::string v = argv[++i];
    if (k == "--graph") a.graph = v;
    else if (k == "--steps") a.steps = std::uint32_t(std::stoul(v));
    else if (k == "--nodes") a.nodes = std::uint32_t(std::stoul(v));
    else if (k == "--width") a.width = std::uint32_t(std::stoul(v));
    else if (k == "--height") a.height = std::uint32_t(std::stoul(v));
    else if (k == "--batches") a.batches = std::uint32_t(std::stoul(v));
    else if (k == "--frames") a.frames = std::uint32_t(std::stoul(v));
    else if (k == "--ids") a.ids = std::uint32_t(std::stoul(v));
    else if (k == "--answer") a.answer = v;
    else if (k == "--class") {
      if (v == "apple_tile") a.cls = gpu::DeviceClass::AppleTile;
      else if (v == "vulkan_core") a.cls = gpu::DeviceClass::VulkanCore;
      else usage("unknown class");
    } else if (k == "--tuning") {
      const auto eq = v.find('=');
      if (eq == std::string::npos) usage("--tuning takes name=value");
      a.tuning.emplace_back(v.substr(0, eq), std::stoull(v.substr(eq + 1)));
    } else {
      usage(("unknown option " + k).c_str());
    }
  }
  return a;
}

Answer answer_of(const std::string& s) {
  if (s == "keep") return Answer::Keep;
  if (s == "publish") return Answer::Publish;
  if (s == "read") return Answer::Read;
  usage("unknown answer");
}

struct World {
  Registry registry;
  std::shared_ptr<const RegistrySnapshot> snapshot;  // what graphs are built and frames run against
  std::optional<Graph> graph;
  std::optional<ResolvedPreset> preset;
};

void make(World& w, const std::string& which, std::uint32_t steps, std::uint32_t nodes, gpu::DeviceClass cls,
          const std::vector<std::pair<std::string, std::uint64_t>>& tuning, std::uint32_t width, std::uint32_t height,
          bool ids = false) {
  BuildResult b;
  if (which == "test") {
    test::register_exec(w.registry);
    w.snapshot = w.registry.freeze();
    b = test::test_graph(*w.snapshot, nodes);
  } else {
    test::register_standins(w.registry);
    w.snapshot = w.registry.freeze();
    b = which == "2d" ? test::today_2d(*w.snapshot, ids) : test::today_3d(*w.snapshot, steps, ids);
  }
  if (!b.graph) {
    std::fprintf(stderr, "pld-graph: the graph did not build: %s\n", b.errors.empty() ? "?" : b.errors[0].message.c_str());
    std::exit(1);
  }
  w.graph = std::move(b.graph);
  std::string e;
  w.preset = test::preset_for(w.registry, cls, tuning, which == "3d" ? steps : 1, width, height, &e);
  if (!w.preset) {
    std::fprintf(stderr, "pld-graph: the preset did not resolve: %s\n", e.c_str());
    std::exit(1);
  }
}

std::string print_graph(const Graph& g) {
  std::string o;
  for (std::size_t i = 0; i < g.nodes().size(); ++i) {
    const Node& n = g.nodes()[i];
    o += "node " + std::to_string(i) + " " + n.kind->id + " " + n.hash.hex().substr(0, 16) +
         (n.frame ? " frame " + std::to_string(n.frame) : std::string());
    for (std::size_t p = 0; p < n.inputs.size(); ++p) {
      o += " [";
      for (std::size_t e = 0; e < n.inputs[p].size(); ++e) {
        const Input& in = n.inputs[p][e];
        o += e ? " " : "";
        o += in.from == Input::From::Absent ? "-" : in.from == Input::From::Node ? std::to_string(in.node.index)
                                                                                 : "f" + std::to_string(in.offset) +
                                                                                       (in.present ? "@" + std::to_string(in.node.index) : "");
      }
      o += "]";
    }
    o += "\n";
  }
  o += "picture " + std::to_string(g.picture_index()) + "\n";
  for (const Root& r : g.roots())
    o += std::string("root ") + (r.kind == RootKind::Output ? "output" : r.kind == RootKind::CacheWrite ? "cache" : "ids") +
         " " + std::to_string(r.node) + "\n";
  return o;
}

int plan_cmd(const Args& a) {
  World w;
  make(w, a.graph, a.steps, a.nodes, a.cls, a.tuning, a.width, a.height, a.ids != 0);
  std::printf("== graph\n%s", print_graph(*w.graph).c_str());
  const test::Planned p = test::plan_of(*w.graph, *w.preset, w.registry);
  if (!p.plan) {
    std::fprintf(stderr, "pld-graph: lowering failed: %s\n", p.error.c_str());
    return 1;
  }
  std::printf("== plan %s\n%s", p.plan->hash().hex().substr(0, 16).c_str(), p.plan->print().c_str());
  auto td = gpu::trace::TraceDevice::create(a.cls);
  test::FixedResolver resolver(td->device(), answer_of(a.answer));
  InstanceContext ctx;
  ctx.graph = &*w.graph;
  ctx.canonical = &p.canonical;
  ctx.plan = p.plan.get();
  ctx.registry = w.snapshot;
  ctx.preset = &*w.preset;
  ctx.resolver = &resolver;
  const Instantiated in = instantiate(ctx);
  if (!in.instance) {
    std::fprintf(stderr, "pld-graph: instantiation failed: %s\n", in.error.c_str());
    return 1;
  }
  std::printf("== instance (answer %s)\n%s", a.answer.c_str(), in.instance->print().c_str());
  return 0;
}

double median(std::vector<double> v) {
  std::sort(v.begin(), v.end());
  return v[v.size() / 2];
}

/// The median over `batches` of the time per call of `body`, which makes `n` calls.
double time_it(std::uint32_t batches, int n, const std::function<void(int)>& body) {
  std::vector<double> per;
  for (std::uint32_t b = 0; b < batches; ++b) {
    const auto t0 = std::chrono::steady_clock::now();
    body(n);
    const auto t1 = std::chrono::steady_clock::now();
    per.push_back(std::chrono::duration<double, std::nano>(t1 - t0).count() / n);
  }
  return median(per);
}

volatile std::uint64_t sink;

void cost_row(const char* name, const std::string& which, std::uint32_t steps, std::uint32_t nodes, gpu::DeviceClass cls,
              std::uint32_t batches) {
  World w;
  make(w, which, steps, nodes, cls, {}, 1920, 1080);
  const Graph& g = *w.graph;
  const int n = which == "test" ? 50 : 400;

  const test::Planned p = test::plan_of(g, *w.preset, w.registry);
  const std::shared_ptr<const RegistrySnapshot> snap = w.snapshot;
  if (!p.plan) {
    std::fprintf(stderr, "pld-graph: %s: lowering failed: %s\n", name, p.error.c_str());
    std::exit(1);
  }
  const double build = time_it(batches, n, [&](int k) {
    for (int i = 0; i < k; ++i)
      sink = sink + (which == "test"  ? test::test_graph(*snap, nodes)
                     : which == "2d" ? test::today_2d(*snap)
                                     : test::today_3d(*snap, steps))
                        .graph->nodes()
                        .size();
  });
  const double shape = time_it(batches, n, [&](int k) {
    for (int i = 0; i < k; ++i) sink = sink + canonical(g).shape.nodes.size();
  });
  const double cold = time_it(batches, n, [&](int k) {
    for (int i = 0; i < k; ++i) sink = sink + lower(p.canonical.shape, *w.preset, *snap).plan->nodes.size();
  });
  PlanMemo memo;
  memo.get(p.canonical.shape, *w.preset, *snap);
  const double hit = time_it(batches, n, [&](int k) {
    for (int i = 0; i < k; ++i) sink = sink + memo.get(p.canonical.shape, *w.preset, *snap).plan->nodes.size();
  });
  memo.get(g, *w.preset, *snap);
  const double order_hit = time_it(batches, n, [&](int k) {
    for (int i = 0; i < k; ++i) sink = sink + memo.get(g, *w.preset, *snap).plan->nodes.size();
  });

  auto td = gpu::trace::TraceDevice::create(cls);
  const auto instance_cost = [&](Answer answer, std::size_t* units, std::size_t* passes, std::size_t* slots,
                                 double* validate, double* derive) {
    test::FixedResolver resolver(td->device(), answer);
    InstanceContext ctx;
    ctx.graph = &g;
    ctx.canonical = &p.canonical;
    ctx.plan = p.plan.get();
    ctx.registry = w.snapshot;
    ctx.preset = &*w.preset;
    ctx.resolver = &resolver;
    Instantiated first = instantiate(ctx);
    if (!first.instance) {
      std::fprintf(stderr, "pld-graph: %s: instantiation failed: %s\n", name, first.error.c_str());
      std::exit(1);
    }
    const Instance& I = *first.instance;
    *units = I.units.size();
    *passes = *slots = 0;
    for (const Unit& u : I.units) {
      *passes += u.graph.passes.size();
      *slots += u.graph.slots.size();
    }
    const double t = time_it(batches, n, [&](int k) {
      for (int i = 0; i < k; ++i) sink = sink + instantiate(ctx).instance->units.size();
    });
    const gpu::detail::Api api = gpu::detail::apiOf(cls);
    *validate = time_it(batches, n, [&](int k) {
      for (int i = 0; i < k; ++i)
        for (const Unit& u : I.units) sink = sink + gpu::validate(u.graph).size();
    });
    *derive = time_it(batches, n, [&](int k) {
      for (int i = 0; i < k; ++i)
        for (const Unit& u : I.units) sink = sink + gpu::detail::derive(u.graph, api)->passes.size();
    });
    return t;
  };
  std::size_t ku, kp, ks, ru, rp, rs;
  double kv, kd, rv, rd;
  const double keep = instance_cost(Answer::Keep, &ku, &kp, &ks, &kv, &kd);
  const double read = instance_cost(Answer::Read, &ru, &rp, &rs, &rv, &rd);
  std::printf("%-10s %-11s %4zu nodes | build %9.0f | shape %9.0f | lower cold %9.0f | memo hit %7.0f | order hit %7.0f | "
              "keep: %zu unit %4zu passes %4zu slots inst %9.0f validate %8.0f derive %9.0f | "
              "read: %zu unit %4zu passes %4zu slots inst %9.0f validate %8.0f derive %9.0f\n",
              name, cls == gpu::DeviceClass::AppleTile ? "apple_tile" : "vulkan_core", p.canonical.shape.nodes.size(),
              build, shape, cold, hit, order_hit, ku, kp, ks, keep, kv, kd, ru, rp, rs, read, rv, rd);
}

// ---- Windows -------------------------------------------------------------------------------------------------

/// A window of `k` over a window of `j` over place "src" (as temporal_frame's): the host's t.window reads the inner
/// window's place "w1" at offsets -k..k but 0, and each inner window reads "src" at -j..j but 0.
BuildResult chained_frame(const RegistrySnapshot& r, std::int64_t f, std::uint32_t k, std::uint32_t j, const SceneFrames& scene,
                          bool still) {
  GraphBuilder b(r);
  std::map<std::int64_t, NodeRef> src, w1;
  const std::function<NodeRef(std::int64_t)> source = [&](std::int64_t g) {
    if (auto it = src.find(g); it != src.end()) return it->second;
    const std::int32_t at = std::int32_t(g - f);
    const NodeRef fill = b.add("t.fill", {Value::u32(1)}, {}, {}, at);
    const float c = still ? 0.5f : 0.1f + 0.01f * float(g);
    const NodeRef t = b.add("t.tint", {Value::f32s(std::array<float, 3>{c, 0.5f, 0.25f})}, {{Input::of(fill)}}, "tinted", at);
    return src[g] = b.add("t.offset", {Value::f32(0.5f)}, {{Input::of(t)}}, "src", at);
  };
  const auto window = [&](std::int64_t centre, std::uint32_t width, const std::string& place,
                          const std::function<NodeRef(std::int64_t)>& read, std::int32_t at, const std::string& own) {
    std::vector<Input> frames;
    for (std::int32_t o = -std::int32_t(width); o <= std::int32_t(width); ++o)
      if (o) frames.push_back(Input::frame(scene, centre, o, place, read));
    return b.add("t.window", {Value::f32(0.5f)}, {{Input::of(read(centre))}, std::move(frames)}, own, at);
  };
  const std::function<NodeRef(std::int64_t)> inner = [&](std::int64_t g) {
    if (auto it = w1.find(g); it != w1.end()) return it->second;
    return w1[g] = window(g, j, "src", source, std::int32_t(g - f), "w1");
  };
  const NodeRef host = window(f, k, "w1", inner, 0, "w2");
  b.picture(host);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(host)}}));
  return b.build();
}

struct PlanSize {
  std::size_t nodes = 0, passes = 0, slots = 0;
};
PlanSize plan_size(const Plan& p) {
  PlanSize s;
  s.nodes = p.nodes.size();
  for (const PlanNode& n : p.nodes)
    if (!n.fragments.empty()) {
      s.passes += n.fragments[0].passes.size();
      s.slots += n.fragments[0].slots.size();
    }
  for (const PlanChain& c : p.chains) {
    s.passes += c.fragment.passes.size();
    s.slots += c.fragment.slots.size();
  }
  return s;
}

void window_row(const char* name, bool standins, std::uint32_t k, bool still, gpu::DeviceClass cls, std::uint32_t batches,
                std::uint32_t frames) {
  Registry registry;
  if (standins) test::register_standins(registry);
  else test::register_exec(registry);
  const std::shared_ptr<const RegistrySnapshot> snapshot = registry.freeze();
  const SceneFrames scene{0, 1000};
  const std::int64_t f = 500;
  const std::uint32_t steps = standins ? 8 : 1;
  const auto build = [&](std::int64_t at, const SceneFrames& sc) {
    return standins ? test::today_3d_window(*snapshot, steps, at, k, sc, still) : test::temporal_frame(*snapshot, at, k, sc, still);
  };
  BuildResult b = build(f, scene);
  if (!b.graph) {
    std::fprintf(stderr, "pld-graph: %s: the graph did not build: %s\n", name, b.errors.empty() ? "?" : b.errors[0].to_string().c_str());
    std::exit(1);
  }
  const Graph& g = *b.graph;
  std::string e;
  const std::optional<ResolvedPreset> preset = test::preset_for(registry, cls, {}, steps, 1920, 1080, &e);
  if (!preset) {
    std::fprintf(stderr, "pld-graph: %s: the preset did not resolve: %s\n", name, e.c_str());
    std::exit(1);
  }
  const test::Planned p = test::plan_of(g, *preset, registry);
  const std::shared_ptr<const RegistrySnapshot> snap = snapshot;
  if (!p.plan) {
    std::fprintf(stderr, "pld-graph: %s: lowering failed: %s\n", name, p.error.c_str());
    std::exit(1);
  }
  const int n = standins ? 100 : 400;
  const PlanSize ps = plan_size(*p.plan);
  const double cold = time_it(batches, n, [&](int c) {
    for (int i = 0; i < c; ++i) sink = sink + lower(p.canonical.shape, *preset, *snap).plan->nodes.size();
  });
  const double key = time_it(batches, n, [&](int c) {
    for (int i = 0; i < c; ++i) sink = sink + build(f, scene).graph->nodes().size();
  });
  PlanMemo memo;
  memo.get(g, *preset, *snap);
  const double lookup = time_it(batches, n, [&](int c) {
    for (int i = 0; i < c; ++i) sink = sink + memo.get(g, *preset, *snap).plan->nodes.size();
  });
  auto td = gpu::trace::TraceDevice::create(cls);
  const auto instance = [&](Answer a, std::size_t* passes, std::size_t* slots) {
    test::FixedResolver resolver(td->device(), a);
    InstanceContext ctx;
    ctx.graph = &g;
    ctx.canonical = &p.canonical;
    ctx.plan = p.plan.get();
    ctx.registry = snapshot;
    ctx.preset = &*preset;
    ctx.resolver = &resolver;
    const Instantiated first = instantiate(ctx);
    if (!first.instance) {
      std::fprintf(stderr, "pld-graph: %s: instantiation failed: %s\n", name, first.error.c_str());
      std::exit(1);
    }
    *passes = *slots = 0;
    for (const Unit& u : first.instance->units) {
      *passes += u.graph.passes.size();
      *slots += u.graph.slots.size();
    }
    return time_it(batches, n, [&](int c) {
      for (int i = 0; i < c; ++i) sink = sink + instantiate(ctx).instance->units.size();
    });
  };
  std::size_t rp, rs, kp, ks;
  const double read = instance(Answer::Read, &rp, &rs);
  const double produced = instance(Answer::Keep, &kp, &ks);
  // A run of frames over a scene of exactly that many: the shapes lowered (misses of the memo by the shape's hash).
  PlanMemo run;
  const SceneFrames short_scene{0, std::int64_t(frames)};
  for (std::int64_t at = 0; at < short_scene.count; ++at) run.get(*build(at, short_scene).graph, *preset, *snap);
  std::printf("%-22s k=%u %-6s | graph %3zu nodes | plan %3zu nodes %4zu passes %4zu slots | lower cold %9.0f | "
              "per frame: key %8.0f lookup %6.0f | read: %4zu passes %4zu slots inst %8.0f | produced: %4zu passes "
              "%4zu slots inst %8.0f | %u frames: %llu shapes, %llu order hits\n",
              name, k, still ? "still" : "moving", g.nodes().size(), ps.nodes, ps.passes, ps.slots, cold, key, lookup, rp,
              rs, read, kp, ks, produced, frames, (unsigned long long)run.misses(), (unsigned long long)run.order_hits());
}

int window_cmd(const Args& a) {
  std::printf("nanoseconds per call, the median of %u batches; one thread; extent 1920x1080; vulkan_core; frame 500 of a "
              "scene of 1000\n",
              a.batches);
  for (const auto& [name, standins] : {std::pair{"temporal", false}, std::pair{"3d-8 denoise", true}})
    for (std::uint32_t k : {0u, 1u, 3u})
      for (bool still : {false, true}) window_row(name, standins, k, still, gpu::DeviceClass::VulkanCore, a.batches, a.frames);
  // T10's bound on the closure: a window of k over a window of j reaches k + j frames each way.
  Registry registry;
  test::register_exec(registry);
  const std::shared_ptr<const RegistrySnapshot> snapshot = registry.freeze();
  for (const auto& [k, j] : {std::pair{1u, 1u}, std::pair{3u, 3u}, std::pair{1u, 3u}})
    for (bool still : {false, true}) {
      const BuildResult b = chained_frame(*snapshot, 500, k, j, SceneFrames{0, 1000}, still);
      if (!b.graph) {
        std::fprintf(stderr, "pld-graph: chained: %s\n", b.errors.empty() ? "?" : b.errors[0].to_string().c_str());
        return 1;
      }
      std::int32_t lo = 0, hi = 0;
      for (const Node& n : b.graph->nodes()) {
        lo = std::min(lo, n.frame);
        hi = std::max(hi, n.frame);
      }
      std::printf("chained k=%u over j=%u %-6s | graph %3zu nodes | frames %d..%d\n", k, j, still ? "still" : "moving",
                  b.graph->nodes().size(), lo, hi);
    }
  return 0;
}

// ---- A long list port ------------------------------------------------------------------------------------------

constexpr std::uint64_t kLayerBytes = 64 << 10;

/// The kinds of `list`: t.layer (shared; `content`, `scale`, `part`; one byte component, a table of records) and
/// t.layers, which reads a list of them in one compute pass and asks for each one's address as it records. Its shape
/// parameter `variant` changes which reads name the indirect stage as well, so one N has many shapes of one size.
/// t.sheet and t.sheets are the same two typed as overlays, for the builder's rules on coverage.
void register_list_kinds(Registry& r) {
  const ProductType table{Domain::Data, Structure::Records, Coverage::None, test::frame_raster()};
  const ProductType overlay{Domain::SrgbEncoded, Structure::PerPixel, Coverage::Overlay, test::frame_raster()};
  Component c;
  c.name = "bytes";
  c.kind = gpu::SlotKind::Bytes;
  c.record_bytes = 4;
  c.memory = gpu::Memory::Scratch;
  r.add_form({"t.layer.v1", {c}, "exact", false});
  for (const bool cover : {false, true}) {
    const ProductType& t = cover ? overlay : table;
    NodeKind maker;
    maker.id = cover ? "t.sheet" : "t.layer";
    maker.stage = cover ? Stage::Layer : Stage::Data;
    ParamDecl content;
    content.name = "content";
    content.type = ParamType::Hash;
    maker.params = {content, test::f32("scale"), test::u32("part")};
    maker.output = fixed(t);
    maker.reuse = Reuse::Shared;
    r.add_kind(maker);
    Implementation m = test::impl(maker.id, maker.id, "", {"t.layer.v1", "", {}}, test::generic);
    m.exec.outputs = [](const SizeContext&) { return std::vector<std::vector<std::uint64_t>>{{kLayerBytes}}; };
    test::add(r, std::move(m));
    test::line(r, maker.id, {maker.id});

    NodeKind reader;
    reader.id = cover ? "t.sheets" : "t.layers";
    reader.stage = Stage::Frame;
    if (cover) reader.conversion = Conversion::Composite;
    PortDecl layers = test::port("layers", t);
    layers.list = true;
    reader.inputs = {layers};
    ParamDecl variant = test::u32("variant");
    variant.shape = true;
    reader.params = {variant};
    reader.output = fixed(test::display());
    r.add_kind(reader);
    Implementation x = test::impl(reader.id, reader.id, "", {"t.rgba16", "", {}},
                                  [](std::span<const NodeShape> s, const PlanContext&) {
                                    std::vector<UseTemplate> uses;
                                    const std::uint32_t bits = s[0].param("variant")->u;
                                    for (std::uint32_t e = 0; e < s[0].inputs[0].size(); ++e)
                                      uses.push_back(test::use(SlotRef::input(0, std::int32_t(e)), gpu::Access::Read,
                                                               gpu::kStageCompute | (e < 32 && (bits >> e & 1) ? gpu::kStageIndirect : 0u)));
                                    uses.push_back(test::use(SlotRef::output(), gpu::Access::Write, gpu::kStageCompute));
                                    Fragment f;
                                    f.passes.push_back(test::pass("read", gpu::PassKind::Compute, std::move(uses)));
                                    return f;
                                  });
    x.exec.record = [](RecordContext& rc) {
      gpu::PassEncoder* e = rc.open();
      if (!e) return;
      std::uint64_t sum = 0;
      for (const std::vector<std::uint32_t>& u : rc.uses)
        for (const std::uint32_t i : u) sum += e->address(i);
      sink = sink + sum;
      e->dispatch(rc.pipelines[0], nullptr, 0, 1);
      e->end();
    };
    test::add(r, std::move(x));
    test::line(r, reader.id, {reader.id});
  }
}

BuildResult list_graph(const RegistrySnapshot& r, std::uint32_t n, std::uint32_t variant, bool cover = false) {
  GraphBuilder b(r);
  std::vector<Input> layers;
  layers.reserve(n);
  for (std::uint32_t i = 0; i < n; ++i) {
    ir::Hash content;
    content.bytes[0] = std::uint8_t(i), content.bytes[1] = std::uint8_t(i >> 8), content.bytes[31] = 7;
    layers.push_back(Input::of(b.add(cover ? "t.sheet" : "t.layer", {Value::of(content), Value::f32(1.5f), Value::u32(i % 4)})));
  }
  const NodeRef p = b.add(cover ? "t.sheets" : "t.layers", {Value::u32(variant)}, {std::move(layers)});
  b.picture(p);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(p)}}));
  return b.build();
}

/// Samples of one step, in nanoseconds.
struct Samples {
  std::vector<double> ns;
  template <class F>
  auto time(F&& f) {
    const auto t0 = std::chrono::steady_clock::now();
    if constexpr (std::is_void_v<decltype(f())>) {
      f();
      ns.push_back(std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count());
    } else {
      auto r = f();
      ns.push_back(std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count());
      return r;
    }
  }
  double at(double q) const {
    std::vector<double> v = ns;
    std::sort(v.begin(), v.end());
    return v[std::min(v.size() - 1, std::size_t(q * double(v.size())))];
  }
};

[[noreturn]] void list_failed(const std::string& what) {
  std::fprintf(stderr, "pld-graph: list: %s\n", what.c_str());
  std::exit(1);
}

int list_cmd(const Args& a) {
  const std::vector<std::uint32_t> counts{14, 50, 100, 300};
  // Per step, its samples at each N, in the order the steps were first timed.
  std::vector<std::pair<std::string, std::vector<Samples>>> table;
  const auto row = [&](const std::string& name, std::size_t c) -> Samples& {
    for (auto& [n, s] : table)
      if (n == name) return s[c];
    table.emplace_back(name, std::vector<Samples>(counts.size()));
    return table.back().second[c];
  };
  const gpu::detail::Api api = gpu::detail::apiOf(a.cls);
  for (std::size_t c = 0; c < counts.size(); ++c) {
    const std::uint32_t n = counts[c];
    Registry registry;
    test::register_exec(registry);
    register_list_kinds(registry);
    const std::shared_ptr<const RegistrySnapshot> snap = registry.freeze();
    std::string e;
    const std::optional<ResolvedPreset> preset = test::preset_for(registry, a.cls, {}, 1, 1920, 1080, &e);
    if (!preset) list_failed("the preset did not resolve: " + e);
    auto td = gpu::trace::TraceDevice::create(a.cls);
    gpu::Device& dev = td->device();
    const std::shared_ptr<const Pipelines> warmed = Pipelines::warm(*snap, dev, nullptr, &e);
    if (!warmed) list_failed("the pipelines were not warmed: " + e);
    LocalResolver stored(dev, dev.derivedBudget()), empty(dev, dev.derivedBudget());
    PlanMemo memo;

    const auto context = [&](const Graph& g, const ShapedPlan& p, Resolver& r) {
      InstanceContext x;
      x.graph = &g;
      x.canonical = p.canonical.get();
      x.plan = p.plan.get();
      x.registry = snap;
      x.pipelines = warmed;
      x.device = &dev;
      x.preset = &*preset;
      x.resolver = &r;
      return x;
    };
    // One frame, each step timed on its own into the rows named `pre` + the step.
    const auto frame = [&](const std::string& pre, std::uint32_t layers, std::uint32_t variant, bool keep) {
      double sum = 0;
      const auto step = [&](const char* name, auto&& f) {
        Samples one;
        const auto done = [&] {
          sum += one.ns[0];
          if (keep) row(pre + name, c).ns.push_back(one.ns[0]);
        };
        if constexpr (std::is_void_v<decltype(f())>) {
          one.time(f);
          done();
        } else {
          auto r = one.time(f);
          done();
          return r;
        }
      };
      BuildResult b = step("build the graph, hashes and keys", [&] { return list_graph(*snap, layers, variant); });
      if (!b.graph) list_failed("the graph did not build: " + (b.errors.empty() ? "?" : b.errors[0].to_string()));
      const ShapedPlan p = step("find or lower the plan", [&] { return memo.get(*b.graph, *preset, *snap); });
      if (!p.plan) list_failed("lowering failed: " + p.error);
      const InstanceContext ctx = context(*b.graph, p, stored);
      Instantiated in = step("make the instance, every layer read", [&] { return instantiate(ctx); });
      if (!in.instance) list_failed("instantiation failed: " + in.error);
      const Instance& inst = *in.instance;
      if (inst.units.size() != 1) list_failed("the layers were not all read");
      const Unit& u = inst.units[0];
      std::shared_ptr<gpu::Frame> f = step("admit and prepare", [&] {
        gpu::Admission adm = dev.admit(dev.frameBudget(), u.reservation);
        if (!adm.frame) list_failed("not admitted: " + adm.what);
        if (!prepare(inst, 0, *adm.frame, ctx, &e)) list_failed(e);
        return adm.frame;
      });
      std::shared_ptr<gpu::Recording> rec = step("layer: open the recording", [&] { return dev.record(f, u.graph, u.bindings, u.labels); });
      if (rec->state() == gpu::RecordingState::Refused) list_failed("refused: " + rec->refusal());
      step("record the passes", [&] {
        if (!record(inst, 0, *rec, dev, ctx, &e)) list_failed(e);
      });
      std::vector<gpu::Serial> serials;
      step("submit", [&] {
        for (std::uint32_t s = 0; s < u.graph.segments.size(); ++s) {
          gpu::SegmentRef ref{rec, s};
          serials.push_back(dev.submit(std::span<const gpu::SegmentRef>(&ref, 1)));
          if (!serials.back()) list_failed("not submitted: " + rec->refusal());
        }
      });
      for (const gpu::Serial s : serials) td->complete(s, false, "");
      step("let go of it all", [&] {
        f->release();
        rec.reset(), f.reset(), in = {}, b = {};
      });
      if (keep) row(pre + "whole frame", c).ns.push_back(sum);
    };

    // Every layer made and stored, N + 1 of them, by one frame that publishes them.
    {
      const BuildResult b = list_graph(*snap, n + 1, 0);
      if (!b.graph) list_failed("the graph did not build: " + (b.errors.empty() ? "?" : b.errors[0].to_string()));
      const ShapedPlan p = memo.get(*b.graph, *preset, *snap);
      if (!p.plan) list_failed("lowering failed: " + p.error);
      const InstanceContext ctx = context(*b.graph, p, stored);
      const Instantiated in = instantiate(ctx);
      if (!in.instance) list_failed("instantiation failed: " + in.error);
      test::Runner run(*td);
      if (run.run(*in.instance, ctx, &e).empty()) list_failed("the layers were not made: " + e);
      run.release();
    }
    // A frame of a shape and a derivation seen before, all stored; its first is not counted.
    for (std::uint32_t i = 0; i <= a.batches; ++i) frame("seen: ", n, 0, i > 0);
    // A frame with one layer more, of a shape neither the plan's memo, the instance's check nor the layer has met, after
    // one of N that they have.
    for (std::uint32_t i = 0; i < std::min(a.batches, 1000u); ++i) {
      frame("", n, 0, false);
      frame("new: ", n + 1, i + 1, true);
    }

    // Alone: what a step above holds, and the answers and rules a steady frame does not meet.
    const BuildResult b = list_graph(*snap, n, 0);
    const Graph& g = *b.graph;
    const ShapedPlan p = memo.get(g, *preset, *snap);
    const InstanceContext reads = context(g, p, stored), publishes = context(g, p, empty);
    const Instantiated in = instantiate(reads);
    const Unit& u = in.instance->units[0];
    (void)instantiate(publishes);  // makes the empty products, which every later one finds and publishes into
    for (std::uint32_t i = 0; i < a.batches; ++i) {
      const Instantiated made = row("alone: make the instance, every layer published from its own unit", c).time([&] { return instantiate(publishes); });
      if (!made.instance || made.instance->units.size() != n + 1) list_failed("the layers were not all published");
      const Canonical shape = row("alone: canonical shape", c).time([&] { return canonical(g); });
      row("alone: lower", c).time([&] { return lower(shape.shape, *preset, *snap); });
      row("alone: layer: shape hash", c).time([&] { sink = sink + gpu::shapeOf(u.graph).lo; });
      row("alone: layer: validate", c).time([&] { sink = sink + gpu::validate(u.graph).size(); });
      row("alone: layer: derive, validate in it", c).time([&] { return gpu::detail::derive(u.graph, api); });
      row("alone: build, the layers typed as overlays", c).time([&] {
        BuildResult o = list_graph(*snap, n, 0, true);
        if (!o.graph) list_failed("the overlays did not build: " + (o.errors.empty() ? "?" : o.errors[0].to_string()));
        return o;
      });
    }
    if (dev.errorCount()) list_failed("the layer counted an error");
  }
  std::printf("microseconds, median (p90) of %u frames (of the new shapes: at most 1000); one thread; extent 1920x1080; %s\n",
              a.batches, a.cls == gpu::DeviceClass::AppleTile ? "apple_tile" : "vulkan_core");
  std::printf("per layer: the slope from 100 to 300; growth: its exponent there, 1 for a cost that follows N\n");
  std::printf("%-68s", "step");
  for (std::uint32_t n : counts) std::printf(" | %17s", ("N = " + std::to_string(n)).c_str());
  std::printf(" | %9s | %6s\n", "per layer", "growth");
  for (const auto& [name, s] : table) {
    std::printf("%-68s", name.c_str());
    for (const Samples& x : s) std::printf(" | %8.2f (%6.2f)", x.at(0.5) / 1000, x.at(0.9) / 1000);
    const double lo = s[2].at(0.5) / 1000, hi = s[3].at(0.5) / 1000;
    std::printf(" | %9.3f | %6.2f\n", (hi - lo) / 200, std::log(hi / lo) / std::log(3.0));
  }
  return 0;
}

int cost_cmd(const Args& a) {
  std::printf("nanoseconds per call, the median of %u batches; one thread; extent 1920x1080\n", a.batches);
  for (gpu::DeviceClass c : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) {
    cost_row("today-2d", "2d", 1, 0, c, a.batches);
    cost_row("today-3d-8", "3d", 8, 0, c, a.batches);
    cost_row("test-200", "test", 0, 200, c, a.batches);
  }
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  const Args a = parse(argc, argv);
  return a.cmd == "plan" ? plan_cmd(a) : a.cmd == "window" ? window_cmd(a) : a.cmd == "list" ? list_cmd(a) : cost_cmd(a);
}
