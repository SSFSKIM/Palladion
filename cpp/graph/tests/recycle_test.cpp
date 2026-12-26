// Recycling a shutter step's private view (C12 N3, Fragment::recyclable): graphs that declare nothing keep their
// instances byte for byte; a declared group is recycled or declined by name (Unit::recycling).
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "../check/recycle_cells.h"
#include "support.h"

namespace palladion::graph {
namespace {

using namespace test;
using gpu::DeviceClass;
using recycle::Cell;
using recycle::GpuCase;
using recycle::gpu_subset;

std::string short_hash(const std::string& s) {
  return ir::blake3({reinterpret_cast<const std::uint8_t*>(s.data()), s.size()}).hex().substr(0, 16);
}

constexpr std::uint32_t kC = gpu::kStageCompute;
constexpr gpu::Access R = gpu::Access::Read, W = gpu::Access::Write, RW = gpu::Access::ReadWrite;

// ---- The world: a shutter's views folded a step at a time -----------------------------------------------------------
//
// Today's kinds and forms with implementations of this file's own (each recording through a module of its own, as the
// trace device takes; graph-check runs no kernel of theirs):
//   engine.view3d     rv.view: "render" writes its y10.v1 whole (and its ids where demanded) and a scratch; "resolve"
//                     reads the scratch and updates the store (component 4) in place, and, judged, writes a report the
//                     judge reads (capacity "store", the store's records). Optionally cut on its own axis "pixels".
//   engine.composite  rv.fold (regional): per step k a pass "fold.k" reading view k's five components, the accumulator
//                     written at step 0 and updated after, the picture written at the last step (Options::batch: that
//                     many views a pass, the last pass what is left; Options::table: a pass before them reading every
//                     view); or rv.fold.acc (not regional): one pass per step on the Step axis, accumulating into the
//                     picture.
//   engine.out.rgba8  rv.encode: the picture into Readback bytes.
//   rv.post, rv.sep   stage 6 pointwise over a display picture: rv.post regional, rv.sep not.
//   rv.fold2          (Options::fold2) a composite kind of two list ports of views: per element k of the first a pass
//                     "fold.k" reading it, the first pass reading the second port's element 0 after it; not regional.
//                     With Options::cross, of three ports: the passes it names, none waiting on another, and one
//                     summing what they wrote.
//   rv.link.k         (Options::links) stage 6 pointwise over a display picture, of a shared kind each.
//   rv.join           (with them) pointwise over two.
/// One record call of an rv.view, as its callback saw it: the view's step parameter, its template, and the context's
/// rectangles.
struct Seen {
  std::uint32_t step = 0, tmpl = 0;
  Region region, needed;
};
/// What a reader states it reads (Executable::input_region).
using Reads = std::function<std::optional<Region>(const SizeContext&, std::uint32_t port, std::uint32_t element)>;

struct Options {
  bool declare = true;       // rv.view declares its main product recyclable (Fragment::recyclable)
  bool judged = false;       // rv.view's resolve writes a report its judge reads
  bool cut = false;          // rv.view's render is cut on its own axis "pixels" (CutAxis)
  std::uint64_t view_ps = 2'000;     // render's estimate per pixel
  bool accumulate = false;   // engine.composite is rv.fold.acc
  std::uint64_t fold_ps = 100'000;   // a fold pass's estimate per texel
  std::uint32_t batch = 1;   // rv.fold's passes read this many views each, the last one what is left
  std::vector<std::vector<std::uint32_t>> order;  // where not empty: rv.fold's passes read these elements, in place of a batch each
  bool table = false;        // rv.fold begins with a pass "table" that reads every view, whose table the others read
  bool reverse = false;      // rv.fold's step k reads element steps-1-k (its first pass waits on the last view's work)
  int skip = -1;             // rv.fold's step `skip` reads no view (with Shape::mute: the element whose product is absent)
  bool copy_read = false;    // rv.view copies its product's first component out (a copy source, kept apart on vulkan_core)
  std::uint64_t store_step = 0;  // rv.view's store (component 4) grows by this many bytes per unit of its step parameter
  bool fold2 = false;        // registers rv.fold2: a composite reading two lists of views (frame2)
  std::vector<std::vector<std::pair<std::uint32_t, std::uint32_t>>> cross;  // rv.fold2's passes, each the (port, element)s it reads
  bool halves = false;       // rv.view's render writes its product as parts 0 and 1 of 2, in one pass
  Reads reads;               // the composites' (rv.fold, rv.fold.acc, rv.fold2) Executable::input_region
  std::shared_ptr<std::vector<Seen>> seen;  // each record call of an rv.view (recorded on one thread)
  bool fuse = false;         // registers rv.fuse, a fused form of the fold and the rv.post after it
  std::uint32_t fuse_batch = 0;  // rv.fuse reads this many views a pass (0: the generic form, one pass of them all)
  Reads fuse_reads;          // the fused forms' own Executable::input_region
  std::uint32_t links = 0;   // registers rv.link.0 and on, this many (linked)
  bool links_judged = false; // each writes a report its judge reads, for a capacity of its own
  bool whole = false;        // registers rv.whole, rv.post's kind but with a port that reads whole pictures (PortDecl::other_contexts)
  bool fuse_second = false;  // registers rv.fuse2: a view and the rv.fold2 that reads it as its second port
};

/// The reason a group declines with when L4's sort stalls on the recycling rule: two groups whose batches wait on each
/// other (Options::cross), and never one group alone. Every legality reason starts "product q of node v".
constexpr const char* kStall = "no order of the unit takes every use of a view before the next view's work";

std::uint64_t pixels_of(const SizeContext& c) { return std::uint64_t(c.width) * c.height; }

NodeKind pointwise_kind(std::string id) {
  NodeKind k;
  k.id = std::move(id);
  k.stage = Stage::Frame;
  k.inputs = {port("in", display())};
  k.params = {f32("gain")};
  k.output = as_port(0);
  return k;
}

void register_world(Registry& r, const Options& o) {
  register_today_kinds(r);
  register_engine_forms(r);
  register_test_forms(r);
  register_graph_tuning(r);
  {
    Implementation i = impl("engine.view3d", "rv.view", "", {kY10, kIds, {}}, [o](std::span<const NodeShape> s, const PlanContext&) {
      Fragment f;
      f.slots = {bytes("scratch"), bytes("report", gpu::Memory::Readback), bytes("capture", gpu::Memory::Readback)};
      std::vector<UseTemplate> render{use(SlotRef::own(0), W, kC)};
      if (o.halves) {
        render.push_back(use(SlotRef::output(), W, kC, 2, false, 0));
        render.push_back(use(SlotRef::output(), W, kC, 2, false, 1));
      } else {
        render.push_back(use(SlotRef::output(), W, kC));
      }
      if (s[0].ids) render.push_back(use(SlotRef::output(Port::Ids), W, kC));
      PassTemplate p0 = pass("render", gpu::PassKind::Compute, std::move(render));
      p0.cost = Cost{Cost::Fs::fs(1'000'000'000), Cost::Fs::fs(o.cut ? o.view_ps * 1000 : 0),
                     {{"pixels", Cost::Fs::fs(o.cut ? 0 : o.view_ps * 1000)}}};
      if (o.cut) p0.cut = CutAxis{"pixels", 1, std::nullopt};
      std::vector<UseTemplate> resolve{use(SlotRef::own(0), R, kC), use(SlotRef::output(Port::Main, 4), RW, kC)};
      if (o.judged) resolve.push_back(use(SlotRef::own(1), W, kC));
      PassTemplate p1 = pass("resolve", gpu::PassKind::Compute, std::move(resolve));
      p1.cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {}};
      f.passes = {std::move(p0), std::move(p1)};
      if (o.copy_read)  // an opening pick's capture: a copy out of the product, so its first component is a copy source
        f.passes.push_back(pass("capture", gpu::PassKind::Copy,
                                {use(SlotRef::output(Port::Main, 0), R, gpu::kStageCopy), use(SlotRef::own(2), W, gpu::kStageCopy)}));
      if (o.judged) f.judged = {{"store", {1}}};
      f.capacities = {"store"};
      f.recyclable = o.declare;
      return f;
    });
    i.exec.outputs = [o](const SizeContext& c) {
      std::uint64_t store = c.learned[0].value_or(std::max<std::uint64_t>(pixels_of(c) / 16, 1)) * 64;
      if (o.store_step) store += std::uint64_t(c.nodes[0]->params[2].u) * o.store_step;
      return std::vector<std::vector<std::uint64_t>>{{0, 0, 0, 0, store}, {0}};
    };
    i.exec.sizes = [](const SizeContext& c) {
      Sizes s;
      s.slots = {pixels_of(c) * 4, 16, 16};
      s.counts = {{"pixels", pixels_of(c), std::nullopt}};
      return s;
    };
    i.exec.judge = [](std::uint32_t, std::span<const std::span<const std::byte>> words) {
      Judgement j;
      std::uint32_t demand = 0;
      if (words[0].size() >= 4) std::memcpy(&demand, words[0].data(), 4);
      if (demand) j.overflowed(0, demand);
      return j;
    };
    if (o.seen)
      i.exec.record = [seen = o.seen, inner = i.exec.record](RecordContext& c) {
        seen->push_back({c.nodes[0]->params[2].u, c.template_index, c.region, c.needed});
        inner(c);
      };
    add(r, std::move(i));
    line(r, "engine.view3d", {"rv.view"});
  }
  {
    // rv.mute: a stand-in view of a kind of its own that declares its product recyclable and never writes it (its one
    // pass writes its own scratch): a group position with no slot where its reader skips it.
    NodeKind k;
    k.id = "rv.mute";
    k.stage = Stage::Scene;
    k.scene_form = SceneForm::Spreading;
    k.params = {u32("step")};
    k.output = [](const TypeArgs&) {
      return ProductType{Domain::BackdropTriple, Structure::PerSample, Coverage::TripleW, frame_raster(true)};
    };
    r.add_kind(std::move(k));
    Implementation i = impl("rv.mute", "rv.mute", "", {kY10, "", {}}, [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.slots = {bytes("scratch")};
      PassTemplate p = pass("render", gpu::PassKind::Compute, {use(SlotRef::own(0), W, kC)});
      p.cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {}};
      f.passes = {std::move(p)};
      f.recyclable = true;
      return f;
    });
    i.exec.sizes = [](const SizeContext& c) {
      Sizes s;
      s.slots = {pixels_of(c) * 4};
      return s;
    };
    add(r, std::move(i));
    line(r, "rv.mute", {"rv.mute"});
  }
  if (!o.accumulate) {
    Implementation i = impl("engine.composite", "rv.fold", "", {"t.picture", kIds, {{kY10}, {}}},
                            [o](std::span<const NodeShape> s, const PlanContext&) {
      Fragment f;
      f.slots = {bytes("acc")};
      if (o.table) f.slots.push_back(bytes("table"));
      const std::uint32_t steps = std::max<std::uint32_t>(s[0].steps, 1);
      const bool single = s[0].inputs[0].size() == 1;
      if (o.table) {
        std::vector<UseTemplate> u;
        for (std::uint32_t k = 0; k < steps; ++k) u.push_back(use(SlotRef::input(0, std::int32_t(k)), R, kC));
        u.push_back(use(SlotRef::own(1), W, kC));
        PassTemplate p = pass("table", gpu::PassKind::Compute, std::move(u));
        p.cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {}};
        f.passes.push_back(std::move(p));
      }
      const std::uint32_t passes = o.order.empty() ? (steps + o.batch - 1) / o.batch : std::uint32_t(o.order.size());
      for (std::uint32_t k = 0; k < passes; ++k) {
        std::vector<std::uint32_t> read;
        if (!o.order.empty()) read = o.order[k];
        else
          for (std::uint32_t e = k * o.batch; e < std::min((k + 1) * o.batch, steps); ++e)
            if (int(e) != o.skip) read.push_back(single ? 0 : o.reverse ? steps - 1 - e : e);
        std::vector<UseTemplate> u;
        for (std::uint32_t e : read) u.push_back(use(SlotRef::input(0, std::int32_t(e)), R, kC));
        if (o.table) u.push_back(use(SlotRef::own(1), R, kC));
        u.push_back(use(SlotRef::own(0), k ? RW : W, kC));
        if (k + 1 == passes) u.push_back(use(SlotRef::output(), W, kC));
        if (!k && s[0].ids) {
          u.push_back(use(SlotRef::input(0, 0, SlotRef::kAll, Port::Ids), R, kC));
          u.push_back(use(SlotRef::output(Port::Ids), W, kC));
        }
        PassTemplate p = pass("fold." + std::to_string(k), gpu::PassKind::Compute, std::move(u));
        p.cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {{std::string(kTexels), Cost::Fs::fs(o.fold_ps * 1000)}}};
        f.passes.push_back(std::move(p));
      }
      return f;
    });
    i.exec.regional = true;
    i.exec.input_region = o.reads;
    i.exec.sizes = [](const SizeContext& c) {
      Sizes s;
      s.slots = {pixels_of(c) * 16};
      if (c.fragment.slots.size() > 1) s.slots.push_back(pixels_of(c) * 4);
      return s;
    };
    add(r, std::move(i));
  } else {
    Implementation i = impl("engine.composite", "rv.fold.acc", "", {"t.picture", kIds, {{kY10}, {}}},
                            [](std::span<const NodeShape> s, const PlanContext&) {
      Fragment f;
      std::vector<UseTemplate> u{use(SlotRef::input(0, SlotRef::kStep), R, kC), use(SlotRef::output(), W, kC, 0, true)};
      if (s[0].ids) {
        u.push_back(use(SlotRef::input(0, SlotRef::kStep, SlotRef::kAll, Port::Ids), R, kC));
        u.push_back(use(SlotRef::output(Port::Ids), W, kC, 0, true));
      }
      PassTemplate p = pass("fold", gpu::PassKind::Compute, std::move(u), Axis::Step);
      p.cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {}};
      f.passes = {std::move(p)};
      return f;
    });
    i.exec.input_region = o.reads;
    add(r, std::move(i));
  }
  line(r, "engine.composite", {o.accumulate ? "rv.fold.acc" : "rv.fold"});
  if (o.fold2) {
    NodeKind k = *r.kind("engine.composite");
    k.id = "rv.fold2";
    k.inputs[1] = k.inputs[0];
    k.inputs[1].name = "second";
    k.ids = false;
    if (!o.cross.empty()) k.inputs.push_back(k.inputs[1]), k.inputs[2].name = "third";
    std::vector<std::vector<std::string>> in(k.inputs.size(), {kY10});
    r.add_kind(std::move(k));
    Implementation i = impl("rv.fold2", "rv.fold2", "", {"t.picture", "", in},
                            [cross = o.cross](std::span<const NodeShape> s, const PlanContext&) {
      Fragment f;
      if (!cross.empty()) {
        std::vector<UseTemplate> sum;
        for (std::uint32_t k = 0; k < cross.size(); ++k) {
          f.slots.push_back(bytes("part." + std::to_string(k)));
          std::vector<UseTemplate> u;
          for (const auto& [port, e] : cross[k]) u.push_back(use(SlotRef::input(port, std::int32_t(e)), R, kC));
          u.push_back(use(SlotRef::own(k), W, kC));
          sum.push_back(use(SlotRef::own(k), R, kC));
          f.passes.push_back(pass("cross." + std::to_string(k), gpu::PassKind::Compute, std::move(u)));
        }
        sum.push_back(use(SlotRef::output(), W, kC));
        f.passes.push_back(pass("sum", gpu::PassKind::Compute, std::move(sum)));
        return f;
      }
      f.slots = {bytes("acc")};
      const std::uint32_t n = std::max<std::uint32_t>(std::uint32_t(s[0].inputs[0].size()), 1);
      for (std::uint32_t k = 0; k < n; ++k) {
        // The first pass reads the first port's element, then the second port's: released in that order, so reuse's
        // pool hands the second port's storage to the first port's next view.
        std::vector<UseTemplate> u{use(SlotRef::input(0, std::int32_t(k)), R, kC)};
        if (!k) u.push_back(use(SlotRef::input(1, 0), R, kC));
        u.push_back(use(SlotRef::own(0), k ? RW : W, kC));
        if (k + 1 == n) u.push_back(use(SlotRef::output(), W, kC));
        PassTemplate p = pass("fold." + std::to_string(k), gpu::PassKind::Compute, std::move(u));
        p.cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {}};
        f.passes.push_back(std::move(p));
      }
      return f;
    });
    i.exec.input_region = o.reads;
    i.exec.sizes = [](const SizeContext& c) {
      Sizes s;
      s.slots.assign(c.fragment.slots.size(), pixels_of(c) * 16);
      return s;
    };
    add(r, std::move(i));
    line(r, "rv.fold2", {"rv.fold2"});
  }
  {
    Implementation i = impl("engine.out.rgba8", "rv.encode", "", {"t.readback8", "", {{}}}, [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      PassTemplate p = pass("encode", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC)});
      p.cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {}};
      f.passes = {std::move(p)};
      return f;
    });
    add(r, std::move(i));
    line(r, "engine.out.rgba8", {"rv.encode"});
  }
  for (const bool regional : {true, false}) {
    const std::string id = regional ? "rv.post" : "rv.sep";
    r.add_kind(pointwise_kind(id));
    Implementation i = impl(id, id, "", {"t.picture", "", {{}}}, [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      PassTemplate p = pass("main", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC)});
      p.cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {{std::string(kTexels), Cost::Fs::fs(1'000'000)}}};
      f.passes = {std::move(p)};
      return f;
    });
    i.exec.regional = regional;
    add(r, std::move(i));
    line(r, id, {id});
  }
  for (std::uint32_t k = 0; k < o.links; ++k) {
    const std::string id = "rv.link." + std::to_string(k);
    NodeKind n = pointwise_kind(id);
    n.reuse = Reuse::Shared;
    r.add_kind(std::move(n));
    Implementation i = impl(id, id, "", {"t.picture", "", {{}}}, [judged = o.links_judged](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      std::vector<UseTemplate> u{use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC)};
      if (judged) {
        f.slots = {bytes("report", gpu::Memory::Readback)};
        u.push_back(use(SlotRef::own(0), W, kC));
        f.judged = {{"room", {0}}};
        f.capacities = {"room"};
      }
      PassTemplate p = pass("main", gpu::PassKind::Compute, std::move(u));
      p.cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {}};
      f.passes = {std::move(p)};
      return f;
    });
    i.exec.sizes = [](const SizeContext& c) {
      Sizes z;
      z.slots.assign(c.fragment.slots.size(), 16);
      return z;
    };
    i.exec.judge = [](std::uint32_t, std::span<const std::span<const std::byte>> words) {
      Judgement j;
      std::uint32_t demand = 0;
      if (words[0].size() >= 4) std::memcpy(&demand, words[0].data(), 4);
      if (demand) j.overflowed(0, demand);
      return j;
    };
    add(r, std::move(i));
    line(r, id, {id});
  }
  if (o.links) {
    NodeKind n = pointwise_kind("rv.join");
    n.inputs = {port("a", display()), port("b", display())};
    r.add_kind(std::move(n));
    add(r, impl("rv.join", "rv.join", "", {"t.picture", "", {{}, {}}}, [](std::span<const NodeShape>, const PlanContext&) {
          Fragment f;
          PassTemplate p = pass("main", gpu::PassKind::Compute,
                                {use(SlotRef::input(0), R, kC), use(SlotRef::input(1), R, kC), use(SlotRef::output(), W, kC)});
          p.cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {}};
          f.passes = {std::move(p)};
          return f;
        }));
    line(r, "rv.join", {"rv.join"});
  }
  if (o.whole) {
    NodeKind n = pointwise_kind("rv.whole");
    n.inputs[0].other_contexts = true;
    r.add_kind(std::move(n));
    add(r, impl("rv.whole", "rv.whole", "", {"t.picture", "", {{}}}, generic));
    line(r, "rv.whole", {"rv.whole"});
  }
  if (o.fuse)
    fused(r, "rv.fuse", {{"engine.composite", o.accumulate ? "rv.fold.acc" : "rv.fold"}, {"rv.post", "rv.post"}}, true, nullptr,
          false, false, [o](const std::string&, Executable& x) {
            x.input_region = o.fuse_reads;
            if (!o.fuse_batch) return;
            x.plan = [batch = o.fuse_batch](std::span<const NodeShape> s, const PlanContext&) {
              Fragment f;
              f.slots = {bytes("acc")};
              const std::uint32_t steps = std::uint32_t(s[0].inputs[0].size());
              for (std::uint32_t e = 0; e < steps; e += batch) {
                std::vector<UseTemplate> u;
                for (std::uint32_t k = e; k < std::min(e + batch, steps); ++k)
                  u.push_back(use(SlotRef::input(0, std::int32_t(k)), R, kC));
                u.push_back(use(SlotRef::own(0), e ? RW : W, kC));
                if (e + batch >= steps) u.push_back(use(SlotRef::output(Port::Main, SlotRef::kAll, 1), W, kC));
                f.passes.push_back(pass("fused." + std::to_string(e / batch), gpu::PassKind::Compute, std::move(u)));
              }
              return f;
            };
            x.sizes = [](const SizeContext& c) {
              Sizes z;
              z.slots = {pixels_of(c) * 16};
              return z;
            };
          });
  if (o.fuse_second)
    fused(r, "rv.fuse2", {{"engine.view3d", "rv.view"}, {"rv.fold2", "rv.fold2", 1}}, true, nullptr, false, false,
          [o](const std::string&, Executable& x) { x.input_region = o.fuse_reads; });
}

/// What a frame of the world holds besides its views and fold: after the fold, `sep` (rv.sep) and then `posts` rv.post
/// nodes, in that order, before the encode.
struct Shape {
  std::uint32_t steps = 8;
  bool ids = false;       // an ids root on the fold
  bool sep = false;
  std::uint32_t posts = 0;
  int mute = -1;          // view k is an rv.mute node (it writes no product)
  int extra_reader = -1;  // a second composite over view k alone, under an ids root
};

Graph frame(const RegistrySnapshot& r, const Shape& sh) {
  const auto section = [](const std::string& s) {
    return ir::blake3({reinterpret_cast<const std::uint8_t*>(s.data()), s.size()});
  };
  GraphBuilder b(r);
  const std::array<float, 2> size{64, 64};
  const Params fold_params{Value::f32s(std::array<float, 3>{0, 0, 0}), Value::f32s(size), Value::u32(0)};
  std::vector<Input> views, overlays;
  for (std::uint32_t k = 0; k < sh.steps; ++k) {
    views.push_back(Input::of(int(k) == sh.mute ? b.add("rv.mute", {Value::u32(k)})
                                                : b.add("engine.view3d", {Value::of(section("view")), Value::of(section("scene3")), Value::u32(k)}, {{}})));
    overlays.push_back(Input::absent());
  }
  const NodeRef fold = b.add("engine.composite", fold_params, {views, overlays});
  NodeRef last = fold;
  if (sh.sep) last = b.add("rv.sep", {Value::f32(0.5f)}, {{Input::of(last)}});
  for (std::uint32_t k = 0; k < sh.posts; ++k) last = b.add("rv.post", {Value::f32(1.0f + float(k))}, {{Input::of(last)}});
  b.picture(last);
  b.root(RootKind::Output, b.add("engine.out.rgba8", {}, {{Input::of(last)}}));
  if (sh.ids) b.root(RootKind::Ids, fold);
  if (sh.extra_reader >= 0) {
    // A separate opening pick: an ids root on a second composite over view k alone (the advisor's check_other_reader).
    b.root(RootKind::Ids, b.add("engine.composite", fold_params, {{views[std::size_t(sh.extra_reader)]}, {Input::absent()}}));
  }
  return built(b.build());
}

/// Two groups of one reader: rv.fold2 over views [A0, A1] on its first port and [B0] on its second, every view of one
/// descriptor (B0 differs from A0 by its scene section only).
Graph frame2(const RegistrySnapshot& r, bool one = false) {
  const auto section = [](const std::string& s) {
    return ir::blake3({reinterpret_cast<const std::uint8_t*>(s.data()), s.size()});
  };
  GraphBuilder b(r);
  const auto view = [&](const std::string& scene, std::uint32_t k) {
    return Input::of(b.add("engine.view3d", {Value::of(section("view")), Value::of(section(scene)), Value::u32(k)}, {{}}));
  };
  const std::array<float, 2> size{64, 64};
  const Input a0 = view("scene3", 0), a1 = view("scene3", 1), b0 = view("scene3b", 0);
  const NodeRef fold = b.add("rv.fold2", {Value::f32s(std::array<float, 3>{0, 0, 0}), Value::f32s(size), Value::u32(0)},
                            {one ? std::vector<Input>{a0} : std::vector<Input>{a0, a1}, {b0}});
  b.picture(fold);
  b.root(RootKind::Output, b.add("engine.out.rgba8", {}, {{Input::of(fold)}}));
  return built(b.build());
}

/// A fold of `steps` views, all of context 1 (graph.h), under a node of the frame's own that reads it as a whole picture.
/// `also`: each view is added in context 0 too, where nothing reads it, so that the one node they are is of context 0.
Graph frame_of_two(const RegistrySnapshot& r, std::uint32_t steps, bool also) {
  const auto section = [](const std::string& s) {
    return ir::blake3({reinterpret_cast<const std::uint8_t*>(s.data()), s.size()});
  };
  GraphBuilder b(r);
  std::vector<Input> views, overlays(steps, Input::absent());
  const auto view = [&](std::uint32_t k, std::uint32_t context) {
    return b.add("engine.view3d", {Value::of(section("view")), Value::of(section("scene3")), Value::u32(k)}, {{}}, {}, 0, context);
  };
  for (std::uint32_t k = 0; k < steps; ++k) {
    if (also) view(k, 0);
    views.push_back(Input::of(view(k, 1)));
  }
  const NodeRef fold = b.add("engine.composite", {Value::f32s(std::array<float, 3>{0, 0, 0}), Value::f32s(std::array<float, 2>{64, 64}), Value::u32(0)},
                             {views, overlays}, {}, 0, 1);
  const NodeRef whole = b.add("rv.whole", {Value::f32(1)}, {{Input::of(fold)}});
  b.picture(whole);
  b.root(RootKind::Output, b.add("engine.out.rgba8", {}, {{Input::of(whole)}}));
  return built(b.build());
}

struct RWorld {
  Registry r;
  gpu::DeviceClass cls;
  std::unique_ptr<gpu::trace::TraceDevice> td;
  std::uint32_t width = 64, height = 64;
  std::shared_ptr<const RegistrySnapshot> snap;
  std::shared_ptr<const Pipelines> warmed;

  RWorld(gpu::DeviceClass c, const Options& o) : cls(c) {
    register_world(r, o);
    td = gpu::trace::TraceDevice::create(c);
    snap = r.freeze();
    std::string e;
    warmed = Pipelines::warm(*snap, td->device(), nullptr, &e);
    if (!warmed) ADD_FAILURE() << "the pipelines were not warmed: " << e;
  }
  ResolvedPreset preset(const std::vector<std::pair<std::string, std::uint64_t>>& tuning, std::uint32_t steps) const {
    std::string e;
    std::optional<ResolvedPreset> p = preset_for(r, cls, tuning, steps, width, height, &e);
    if (!p) {
      ADD_FAILURE() << "the preset did not resolve: " << e;
      return {};
    }
    return std::move(*p);
  }
};

/// A frame of the world planned and instantiated: everything an instance points at, held.
struct Made {
  Graph graph;
  ResolvedPreset preset;
  Planned planned;
  std::unique_ptr<FixedResolver> resolver;
  InstanceContext ctx;
  Instantiated in;
};

/// A graph of the world planned and instantiated under a preset of `steps` shutter steps.
std::unique_ptr<Made> make_of(const RWorld& w, Graph graph, std::uint32_t steps,
                              const std::vector<std::pair<std::string, std::uint64_t>>& tuning,
                              const std::function<void(InstanceContext&)>& adjust = {}) {
  auto m = std::make_unique<Made>();
  m->graph = std::move(graph);
  m->preset = w.preset(tuning, steps);
  m->planned = plan_of(m->graph, m->preset, w.r);
  if (!m->planned.plan) {
    ADD_FAILURE() << m->planned.error;
    return m;
  }
  m->resolver = std::make_unique<FixedResolver>(w.td->device(), Answer::Keep);
  InstanceContext& x = m->ctx;
  x.graph = &m->graph;
  x.canonical = &m->planned.canonical;
  x.plan = m->planned.plan.get();
  x.registry = w.snap;
  x.pipelines = w.warmed;
  x.device = &w.td->device();
  x.preset = &m->preset;
  x.resolver = m->resolver.get();
  if (adjust) adjust(x);
  m->in = instantiate(x);
  return m;
}

std::unique_ptr<Made> make(const RWorld& w, const Shape& sh,
                           const std::vector<std::pair<std::string, std::uint64_t>>& tuning,
                           const std::function<void(InstanceContext&)>& adjust = {}) {
  return make_of(w, frame(*w.snap, sh), sh.steps, tuning, adjust);
}

// ---- The CPU model ----------------------------------------------------------------------------------------------
//
// The trace device runs no kernel, so the bytes are computed here: a model of every pass of a unit on the CPU, over the
// unit's physical slots (after reuse), in the unit's order. Each slot starts a run filled with poison that differs per
// run and per slot, or, carried, with what the frame held; a lifetime fill writes its pattern. A pass computes, per
// pixel of the rectangle or chunk it covers, each word it writes from its node, template, repetition and the words it
// reads at that pixel (the words it writes, too, where its template reads them), so a read of a word no pass of the
// right lifetime wrote changes the result; as the real kinds do, only an ids write reads ids (a picture does not
// depend on the ids its pass reads beside it). The frame holds, after a run, what a retry may carry of it: the slots
// it keeps, written before its cutoff. The fold keeps a count of the steps folded into each pixel: its accumulator's
// fourth word, carried into the picture's second. Nothing depends on the chunk, band or list a pass is in, so a
// recycled order and the staged one give equal words exactly when they read equal words.
using Words = std::vector<std::uint32_t>;

std::uint32_t mixw(std::uint32_t h, std::uint32_t v) {
  h ^= v + 0x9E3779B9u + (h << 6) + (h >> 2);
  h *= 0x85EBCA6Bu;
  return h ^ (h >> 13);
}

struct Model {
  std::map<std::uint32_t, Words> frame;  // by slot key: what the frame holds after the last run (a retry's carry)
  std::map<std::uint32_t, Words> held;   // by slot key: every slot's words after the last run (to inspect)
  /// By product and component: what the units run so far wrote into the store, which every later one reads there.
  std::map<std::pair<const gpu::Product*, std::uint32_t>, Words> store;
  /// A negative control's seam: the template uses (of a work, by template and use) whose writes are lost, as though the
  /// use had lost its binding while the pass kept the rest.
  std::function<bool(const Work&, std::uint32_t tmpl, std::uint32_t use)> lose;
  std::uint32_t runs = 0;
  std::map<std::uint32_t, std::uint64_t> folded;  // per fold pass (a step, or a batch): the pixels it folded, over every run
  Words result;                                   // the output root's words after the last run

  /// The words per pixel the model reads and writes of a slot (0: none, such as a report): a texture's texel, an
  /// accumulator's four words, a byte slot's first word per pixel.
  static std::uint32_t per_pixel(const gpu::SlotDecl& d, std::uint64_t px) {
    if (d.kind == gpu::SlotKind::Texture) return std::uint32_t(gpu::textureBytes(d.texture) / (std::uint64_t(d.texture.width) * d.texture.height) / 4);
    if (d.bytes >= 16 * px) return 4;
    return d.bytes >= 4 * px ? 1 : 0;
  }

  /// Runs unit `ui` of `in`, its segments before `upto` (all by default; else `upto` is one past its cutoff).
  void execute(const Instance& in, std::uint32_t ui, std::uint32_t upto = ~0u) {
    const Unit& u = in.units[ui];
    const gpu::PassGraph& g = u.graph;
    ++runs;
    std::vector<Words> mem(g.slots.size());
    const auto stored = [&](std::uint32_t s) { return std::pair{u.bindings.slots[s].product.get(), u.bindings.slots[s].component}; };
    for (std::uint32_t s = 0; s < g.slots.size(); ++s) {
      const gpu::SlotDecl& d = g.slots[s];
      if (d.own == gpu::Ownership::SharedDerived && !d.produced) {
        EXPECT_TRUE(store.count(stored(s))) << u.labels.slots[s] << " is read and nothing wrote it";
        mem[s] = store[stored(s)];
        continue;
      }
      const std::uint64_t words = d.kind == gpu::SlotKind::Texture ? gpu::textureBytes(d.texture) / 4 : (d.bytes + 3) / 4;
      if (d.carried) {
        auto it = frame.find(d.key);
        EXPECT_NE(it, frame.end()) << "carried slot " << u.labels.slots[s] << " the frame does not hold";
        if (it != frame.end()) {
          mem[s] = it->second;
          mem[s].resize(words, 0xC0FFEEu);
          continue;
        }
      }
      mem[s].resize(words);
      for (std::uint64_t i = 0; i < words; ++i) mem[s][i] = mixw(mixw(0xBAD0u + runs, s), std::uint32_t(i));
    }
    std::uint32_t last_pass = std::uint32_t(g.passes.size());
    if (upto < g.segments.size()) {
      const gpu::SegmentDecl& sg = g.segments[upto];
      last_pass = g.lists[sg.firstList].firstPass;
    }
    for (std::uint32_t pi = 0; pi < last_pass; ++pi) {
      const PassSite& site = u.passes[pi];
      const gpu::PassDecl& pd = g.passes[pi];
      if (site.kind == PassSite::Kind::LifetimeFill) {
        Words& m = mem[g.uses[pd.firstUse].slot];
        std::fill(m.begin(), m.end(), site.pattern);
        continue;
      }
      if (site.kind != PassSite::Kind::Work) continue;
      const Work& work = in.works[site.work];
      const PassTemplate& tmpl = work.fragment->passes[site.tmpl];
      const std::uint64_t width = work.width, height = work.height, px = width * height;
      std::uint64_t p0 = 0, p1 = px;
      if (tmpl.cut && site.chunk.count > 1) p0 = site.chunk.begin, p1 = site.chunk.end;
      else if (site.run >= 0) p0 = std::uint64_t(site.region.y) * width, p1 = std::uint64_t(site.region.y + site.region.height) * width;
      struct Slot {
        std::uint32_t slot, per;
        bool reads, writes;
        std::uint32_t use;  // its template use
        bool ids;           // a node's ids
        std::uint64_t lo, hi;  // the pixels its writes cover: a part's (part k of n: [k px / n, (k + 1) px / n)), else all
      };
      std::vector<Slot> slots;
      for (std::uint32_t t = 0; t < tmpl.uses.size(); ++t) {
        const UseTemplate& ut = tmpl.uses[t];
        const gpu::Access acc = ut.accumulate ? (site.repetition ? RW : W) : ut.access;
        const bool ids = (ut.slot.space == SlotRef::Space::Input && ut.slot.product == Port::Ids) ||
                         (ut.slot.space == SlotRef::Space::Output && ut.slot.index == std::uint32_t(Port::Ids));
        // A part per repetition is not modelled (no kind of this world declares one): such a write covers the slot.
        const bool part = ut.parts && ut.parts != UseTemplate::kPerRepetition;
        const std::uint64_t lo = part ? ut.part * px / ut.parts : 0, hi = part ? (ut.part + 1) * px / ut.parts : px;
        for (std::uint32_t k : site.uses[t]) {
          const std::uint32_t s = g.uses[pd.firstUse + k].slot;
          slots.push_back({s, per_pixel(g.slots[s], px), acc != W, acc != R, t, ids, lo, hi});
        }
      }
      const bool fold = work.implementation == "rv.fold" || work.implementation == "rv.fold.acc";
      if (fold) folded[work.implementation == "rv.fold" ? site.tmpl : site.repetition] += p1 - p0;
      std::uint32_t steps = 0;  // the views a pass of a fold reads
      for (const UseTemplate& ut : tmpl.uses) steps += ut.slot.space == SlotRef::Space::Input && ut.slot.product == Port::Main;
      steps = std::max(steps, 1u);
      for (std::uint64_t p = p0; p < p1; ++p) {
        std::uint32_t h = mixw(mixw(mixw(0x5EEDu, work.node), site.tmpl), site.repetition), hi = h;  // hi: an ids write's
        std::uint32_t count = 0;  // the fold's: the steps folded so far into this pixel
        for (const Slot& x : slots) {
          if (!x.reads) continue;
          for (std::uint32_t w = 0; w < x.per; ++w) {
            if (!x.ids) h = mixw(h, mem[x.slot][p * x.per + w]);
            hi = mixw(hi, mem[x.slot][p * x.per + w]);
          }
          if (fold && x.per == 4 && x.writes) count = mem[x.slot][p * 4 + 3];  // the accumulator, updated
          if (fold && x.per == 2 && x.writes) count = mem[x.slot][p * 2 + 1];  // rv.fold.acc's picture, updated
        }
        for (const Slot& x : slots) {
          if (!x.writes || p < x.lo || p >= x.hi || (lose && lose(work, site.tmpl, x.use))) continue;
          for (std::uint32_t w = 0; w < x.per; ++w) {
            std::uint32_t v = mixw(mixw(x.ids ? hi : h, x.use), w);
            if (fold && x.per == 4 && w == 3) v = count + steps;
            if (fold && x.per == 2 && w == 1) {
              // The picture's second word: the accumulator's count (rv.fold's last step), or its own (rv.fold.acc).
              v = count + steps;
              for (const Slot& y : slots)
                if (y.per == 4) v = mem[y.slot][p * 4 + 3];
            }
            mem[x.slot][p * x.per + w] = v;
          }
        }
      }
    }
    for (std::uint32_t s = 0; s < g.slots.size(); ++s)
      if (g.slots[s].own == gpu::Ownership::SharedDerived && g.slots[s].produced) store[stored(s)] = mem[s];
    frame.clear();
    held.clear();
    for (std::uint32_t s = 0; s < g.slots.size(); ++s) held[g.slots[s].key] = mem[s];
    for (std::uint32_t s = 0; s < g.slots.size(); ++s)
      if (g.slots[s].kept && (upto >= g.segments.size() || u.slots[s].last_segment < std::int32_t(upto) - 1))
        frame[g.slots[s].key] = mem[s];
    result.clear();
    for (std::uint32_t s = 0; s < g.slots.size(); ++s)
      if (u.slots[s].role == SlotSite::Role::Product && g.slots[s].memory == gpu::Memory::Readback &&
          u.slots[s].node == out_node(in))
        result = mem[s];
  }

  /// The encode's node: the one engine.out.rgba8 of the instance's works.
  static std::uint32_t out_node(const Instance& in) {
    for (const Work& w : in.works)
      if (w.implementation == "rv.encode") return w.node;
    return ~0u;
  }
};


// ---- The declaration --------------------------------------------------------------------------------------------

// A main product a member declares recyclable is marked in the plan's print, so the plan's hash moves for the plans that
// use it and for no other: the views' products alone, and nothing where nothing declares.
TEST(RecycleDeclaration, ThePlanMarksTheDeclaredProductsOnly) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
    std::string printed[2];
    for (const bool declare : {false, true}) {
      Options o;
      o.declare = declare;
      RWorld w(cls, o);
      const auto m = make(w, Shape{}, {});
      ASSERT_TRUE(m->planned.plan);
      const Plan& p = *m->planned.plan;
      printed[declare] = p.print();
      std::uint32_t marked = 0;
      for (const PlanProduct& q : p.products) {
        const bool view = p.nodes[q.node].shape.kind == "engine.view3d" && q.port == Port::Main;
        EXPECT_EQ(q.recyclable, declare && view) << q.node;
        marked += q.recyclable;
      }
      EXPECT_EQ(marked, declare ? 8u : 0u);
    }
    EXPECT_EQ(printed[0].find("recyclable"), std::string::npos);
    std::size_t lines = 0;
    for (std::size_t at = printed[1].find(" recyclable\n"); at != std::string::npos; at = printed[1].find(" recyclable\n", at + 1))
      ++lines;
    EXPECT_EQ(lines, 8u) << printed[1];
    EXPECT_NE(short_hash(printed[0]), short_hash(printed[1]));
  }
}

// ---- The recycled order and storage -------------------------------------------------------------------------------

/// The frame unit (the last).
const Unit& frame_unit(const Instance& in) { return in.units.back(); }

/// The fold: the work of the composite whose list port reads every view of the frame (its first port's size).
std::uint32_t fold_node(const Plan& p, std::uint32_t steps) {
  for (std::uint32_t v = 0; v < p.nodes.size(); ++v)
    if (p.nodes[v].shape.kind == "engine.composite" && p.nodes[v].wiring[0].size() == steps) return v;
  ADD_FAILURE() << "no fold over " << steps << " views";
  return 0;
}

bool is_view_product(const Unit& u, const Plan& p, std::uint32_t s) {
  return u.slots[s].role == SlotSite::Role::Product && !u.slots[s].shadow && p.products[u.slots[s].index].form == kY10;
}

/// The last-writer check (the advisor's ordered_views, on this world): the last writer of each physical slot, by its
/// work's node, not by the slot's first logical name. Every read of a view's product by the fold at step k must find
/// view k's work the last to have written that physical slot, the fold's steps must come in order with each step's
/// rows (bands) in order and complete before the next, and every step must read all five components. With `batch`, a
/// step of the fold reads that many views, and every one of them so.
::testing::AssertionResult ordered_views(const Instance& in, const Plan& p, std::uint32_t steps, bool accumulate,
                                         std::uint32_t batch = 1) {
  const Unit& u = frame_unit(in);
  const std::uint32_t fold = fold_node(p, steps);
  const auto& views = p.nodes[fold].wiring[0];
  std::vector<std::uint32_t> writer(u.slots.size(), ~0u);
  std::uint32_t step = 0, rows = 0;
  for (std::uint32_t pi = 0; pi < u.passes.size(); ++pi) {
    const PassSite& site = u.passes[pi];
    const gpu::PassDecl& pass = u.graph.passes[pi];
    // The views this step reads, each with the components read of it.
    std::map<std::uint32_t, std::uint32_t> masks;
    for (std::uint32_t e = step * batch; e < std::min<std::size_t>((step + 1) * batch, views.size()); ++e) masks[views[e].node] = 0;
    if (site.kind == PassSite::Kind::LifetimeFill) {
      writer[u.graph.uses[pass.firstUse].slot] = ~0u;  // a fill leaves nothing any view wrote
      continue;
    }
    if (site.kind != PassSite::Kind::Work) continue;
    const Work& work = in.works[site.work];
    const bool folding = work.node == fold;
    for (std::uint32_t k = 0; k < pass.useCount; ++k) {
      const gpu::UseDecl& use = u.graph.uses[pass.firstUse + k];
      if (!is_view_product(u, p, use.slot)) continue;
      if (folding) {
        const std::uint32_t at = accumulate ? site.repetition : site.tmpl;
        if (at != step || use.access != gpu::Access::Read || !masks.count(writer[use.slot]))
          return ::testing::AssertionFailure() << "stale view at fold " << step << ", pass " << pi << " '"
                                               << u.labels.passes[pi] << "': its slot was last written by node "
                                               << std::int64_t(writer[use.slot] == ~0u ? -1 : writer[use.slot]);
        masks[writer[use.slot]] |= 1u << u.slots[use.slot].component;
      } else if (use.access != gpu::Access::Read) {
        writer[use.slot] = work.node;
      }
    }
    if (!folding) continue;
    for (const auto& [node, mask] : masks)
      if (mask != 0b11111u)
        return ::testing::AssertionFailure() << "fold " << step << " pass " << pi << " reads mask " << mask << " of node " << node;
    if (site.region.y != rows)
      return ::testing::AssertionFailure() << "fold " << step << " pass " << pi << " starts at row " << site.region.y
                                           << ", not " << rows;
    rows += site.region.height;
    if (rows == work.height) ++step, rows = 0;
  }
  if (step != (views.size() + batch - 1) / batch)
    return ::testing::AssertionFailure() << "the fold completed " << step << " steps over " << views.size() << " views";
  return ::testing::AssertionSuccess();
}

/// The physical slots holding views' products, and how many logical ones each holds (its label's " | " joins).
std::map<std::uint32_t, std::uint32_t> view_slots(const Unit& u, const Plan& p) {
  std::map<std::uint32_t, std::uint32_t> out;
  for (std::uint32_t s = 0; s < u.slots.size(); ++s)
    if (is_view_product(u, p, s)) {
      std::uint32_t n = 1;
      for (std::size_t at = u.labels.slots[s].find(" | "); at != std::string::npos; at = u.labels.slots[s].find(" | ", at + 1)) ++n;
      out[s] = n;
    }
  return out;
}

/// The device's need for one view's y10.v1 (its five slots, as the staged unit holds view `node`'s).
gpu::Reservation one_y10(const RWorld& w, const Unit& staged, const Plan& p, std::uint32_t node) {
  gpu::PassGraph g;
  for (std::uint32_t s = 0; s < staged.slots.size(); ++s)
    if (is_view_product(staged, p, s) && staged.slots[s].node == node) g.slots.push_back(staged.graph.slots[s]);
  EXPECT_EQ(g.slots.size(), 5u);
  return w.td->device().need(g);
}

// Eight views read by one fold: recycled, each view's work taken only once the view before it is folded, so one y10.v1
// serves all eight. The order passes the last-writer check, the instance prints the group, and the reservation is the
// staged one's less seven y10.v1 sets: one set and the accumulator where the staged frame holds eight sets.
TEST(RecycleApplied, EightViewsShareOneY10AndTheReservationIsComputed) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
    for (const auto& tuning : std::vector<std::vector<std::pair<std::string, std::uint64_t>>>{
             {}, {{"lists_per_frame", 4}, {"stream_steps", 1}}}) {
      const std::string where = std::string(gpu::className(cls)) + (tuning.empty() ? "" : " lists 4 stream_steps 1");
      Options staged_o;
      staged_o.declare = false;
      RWorld sw(cls, staged_o), w(cls, Options{});
      const auto staged = make(sw, Shape{}, tuning);
      const auto m = make(w, Shape{}, tuning);
      ASSERT_TRUE(staged->in.instance) << staged->in.error;
      ASSERT_TRUE(m->in.instance) << where << ": " << m->in.error;
      const Unit& su = frame_unit(*staged->in.instance);
      const Unit& u = frame_unit(*m->in.instance);
      EXPECT_EQ(su.recycling.views, 0u);
      EXPECT_EQ(su.recycling.declined, "");
      EXPECT_EQ(staged->in.instance->print().find("recycle"), std::string::npos);
      EXPECT_EQ(u.recycling.views, 8u) << where << ": " << u.recycling.declined;
      EXPECT_EQ(u.recycling.groups, 1u) << where;
      EXPECT_EQ(u.recycling.declined, "") << where;
      EXPECT_NE(m->in.instance->print().find("  recycle 8 views in 1 groups\n"), std::string::npos) << where;
      EXPECT_TRUE(ordered_views(*m->in.instance, *m->planned.plan, 8, false)) << where;
      // One physical set: five slots, each holding the eight views' components.
      const auto held = view_slots(u, *m->planned.plan);
      EXPECT_EQ(held.size(), 5u) << where;
      for (const auto& [s, n] : held) EXPECT_EQ(n, 8u) << where << ": " << u.labels.slots[s];
      EXPECT_EQ(view_slots(su, *staged->planned.plan).size(), 40u) << where;
      // The reservation: the staged one less seven sets; and no more than it.
      const gpu::Reservation y = one_y10(sw, su, *staged->planned.plan, staged->planned.plan->nodes[fold_node(*staged->planned.plan, 8)].wiring[0][0].node);
      const std::uint64_t px = std::uint64_t(w.width) * w.height;
      EXPECT_GE(y.textures, px * (8 + 8 + 4 + 4)) << where;
      EXPECT_EQ(y.scratch, (px * 4 + 255) / 256 * 256) << where;
      EXPECT_EQ(u.reservation.textures, su.reservation.textures - 7 * y.textures) << where;
      EXPECT_EQ(u.reservation.scratch, su.reservation.scratch - 7 * y.scratch) << where;
      EXPECT_EQ(u.reservation.readback, su.reservation.readback) << where;
      EXPECT_EQ(u.reservation.stream, su.reservation.stream) << where;
      EXPECT_LE(u.reservation.total(), su.reservation.total()) << where;
      // Valid, and recorded on the trace device through the checking list (a recycled slot holds no header).
      EXPECT_EQ(gpu::validate(u.graph, u.labels), "") << where;
      EXPECT_FALSE(u.no_header.empty()) << where;
      Runner run(*w.td);
      std::string e;
      const std::vector<UnitOutcome> out = run.run(*m->in.instance, m->ctx, &e);
      ASSERT_FALSE(out.empty()) << where << ": " << e;
      run.release();
    }
}

// The advisor's negative control: the second view's render moved before the fold's last pass of step 0 in a copy of the
// recycled pass trace (never recorded) overwrites a view before it is folded, and the last-writer check names it.
TEST(RecycleApplied, AnEarlyReuseFailsTheLastWriterCheck) {
  RWorld w(DeviceClass::AppleTile, Options{});
  const auto m = make(w, Shape{}, {{"dispatch_ns", 100'000}});
  ASSERT_TRUE(m->in.instance) << m->in.error;
  const Plan& p = *m->planned.plan;
  // The fold is a run of one cut into bands: recycled only because it is emitted a step at a time.
  ASSERT_EQ(frame_unit(*m->in.instance).recycling.views, 8u) << frame_unit(*m->in.instance).recycling.declined;
  ASSERT_FALSE(frame_unit(*m->in.instance).runs.empty());
  ASSERT_TRUE(ordered_views(*m->in.instance, p, 8, false));
  Instance copy = *m->in.instance;
  Unit& u = copy.units.back();
  const std::uint32_t fold = fold_node(p, 8), second = p.nodes[fold].wiring[0][1].node;
  std::uint32_t last = ~0u, bands = 0;
  for (std::uint32_t i = 0; i < u.passes.size(); ++i) {
    const PassSite& site = u.passes[i];
    if (site.kind != PassSite::Kind::Work) continue;
    const Work& work = copy.works[site.work];
    if (work.node == fold && site.tmpl == 0) last = i, ++bands;
    if (work.node != second || work.fragment->passes[site.tmpl].name != "render") continue;
    ASSERT_LT(last, i);
    EXPECT_GT(bands, 1u) << "the fold's step 0 is cut into bands at dispatch_ns 100 us";
    std::swap(u.passes[i], u.passes[last]);
    std::swap(u.graph.passes[i], u.graph.passes[last]);
    std::swap(u.labels.passes[i], u.labels.passes[last]);
    const ::testing::AssertionResult r = ordered_views(copy, p, 8, false);
    ASSERT_FALSE(r);
    EXPECT_NE(std::string(r.message()).find("stale view at fold 0"), std::string::npos) << r.message();
    return;
  }
  FAIL() << "no second render";
}

// An order that folds a step before its view is rendered is refused at L5: the fold's first pass moved to the front of a
// copy of the recycled unit reads a view slot nothing wrote.
TEST(RecycleApplied, AnOrderThatFoldsBeforeRenderingIsRefusedAtL5) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
    RWorld w(cls, Options{});
    const auto m = make(w, Shape{}, {});
    ASSERT_TRUE(m->in.instance) << m->in.error;
    ASSERT_EQ(frame_unit(*m->in.instance).recycling.views, 8u);
    Unit u = frame_unit(*m->in.instance);
    EXPECT_EQ(check_unit(u, cls), "");
    const std::uint32_t fold = fold_node(*m->planned.plan, 8);
    std::uint32_t at = ~0u;
    for (std::uint32_t i = 0; i < u.passes.size() && at == ~0u; ++i)
      if (u.passes[i].kind == PassSite::Kind::Work && m->in.instance->works[u.passes[i].work].node == fold) at = i;
    ASSERT_NE(at, ~0u);
    // Rotate it to the front of the unit's one list.
    std::rotate(u.passes.begin(), u.passes.begin() + at, u.passes.begin() + at + 1);
    std::rotate(u.graph.passes.begin(), u.graph.passes.begin() + at, u.graph.passes.begin() + at + 1);
    std::rotate(u.labels.passes.begin(), u.labels.passes.begin() + at, u.labels.passes.begin() + at + 1);
    const std::string e = check_unit(u, cls);
    EXPECT_NE(e.find("L5.parts"), std::string::npos) << e;
    EXPECT_NE(e.find("fold.0"), std::string::npos) << e;
  }
}

// ---- The cut view ------------------------------------------------------------------------------------------------

/// The chunks view `node`'s render is cut into in a unit.
std::uint32_t render_chunks(const Instance& in, std::uint32_t node) {
  const Unit& u = frame_unit(in);
  std::uint32_t n = 0;
  for (std::uint32_t i = 0; i < u.passes.size(); ++i)
    if (u.passes[i].kind == PassSite::Kind::Work && in.works[u.passes[i].work].node == node &&
        in.works[u.passes[i].work].fragment->passes[u.passes[i].tmpl].name == "render")
      ++n;
  return n;
}

// A view whose first Write the time rule cuts (its render on its own axis, "pixels") is recycled where the cut's chunks
// cover the axis exactly, each after the one before (the proof reuse makes of a cut whole Write): the first chunk
// declares the Write, the others ReadWrite, and the next view still finds every component written by its own chunks.
// On apple_tile at 64 by 64 under dispatch_ns 100 us, and at 4K under 1 ms, where the fold is cut into bands too.
TEST(RecycleCut, ACutViewIsRecycledWhereItsChunksCoverTheAxisExactly) {
  struct Case {
    std::uint32_t width, height;
    std::uint64_t dispatch_ns, view_ps, fold_ps;
  };
  for (const Case c : {Case{64, 64, 100'000, 50'000, 100'000}, Case{3840, 2160, 1'000'000, 2'000, 1'000}}) {
    Options o;
    o.cut = true;
    o.view_ps = c.view_ps;
    o.fold_ps = c.fold_ps;
    RWorld w(DeviceClass::AppleTile, o);
    w.width = c.width;
    w.height = c.height;
    const auto m = make(w, Shape{}, {{"dispatch_ns", c.dispatch_ns}, {"lists_per_frame", 4}});
    ASSERT_TRUE(m->in.instance) << m->in.error;
    const Plan& p = *m->planned.plan;
    const Unit& u = frame_unit(*m->in.instance);
    const std::uint32_t chunks = render_chunks(*m->in.instance, p.nodes[fold_node(p, 8)].wiring[0][0].node);
    EXPECT_GT(chunks, 1u);
    EXPECT_EQ(u.recycling.views, 8u) << u.recycling.declined;
    EXPECT_EQ(u.recycling.declined, "");
    EXPECT_TRUE(ordered_views(*m->in.instance, p, 8, false));
    EXPECT_EQ(view_slots(u, p).size(), 5u);
    std::printf("cut view on apple_tile at %ux%u, dispatch_ns %llu: render in %u chunks, recycled %u views; reservation "
                "%llu bytes\n",
                c.width, c.height, (unsigned long long)c.dispatch_ns, chunks, u.recycling.views,
                (unsigned long long)u.reservation.total());
  }
}

/// Every pixel's count of the steps folded into the fold's picture (its second word) after a model run, read from the
/// frame by the picture's slot key.
std::vector<std::uint32_t> fold_counts(const Model& m, const Instance& in, const Plan& p, std::uint32_t steps) {
  const Unit& u = frame_unit(in);
  const std::uint32_t q = *p.nodes[fold_node(p, steps)].main;
  for (std::uint32_t s = 0; s < u.slots.size(); ++s)
    if (u.slots[s].role == SlotSite::Role::Product && u.slots[s].index == q && !u.slots[s].shadow) {
      const Words& w = m.held.at(u.graph.slots[s].key);
      std::vector<std::uint32_t> out(w.size() / 2);
      for (std::size_t i = 0; i < out.size(); ++i) out[i] = w[2 * i + 1];
      return out;
    }
  ADD_FAILURE() << "no picture slot";
  return {};
}

// The cold 4K frame (8 judged views, no learned capacity) on both classes, and 320 by 180 with ids: the recycled
// reservation is the staged one's less seven y10.v1 sets, as the device places them. At 4K on apple_tile under a tight
// dispatch_ns (1 ms: the fold cut into bands, the view's render into chunks) the last-writer check holds, and the
// advisor's early-overwrite control fails it.
TEST(RecycleReservation, Cold4KIsTheStagedLessSevenY10Sets) {
  struct Case {
    DeviceClass cls;
    std::uint32_t width, height;
    bool ids;
    std::uint64_t ns;
  };
  for (const Case c : {Case{DeviceClass::AppleTile, 3840, 2160, false, 0}, Case{DeviceClass::VulkanCore, 3840, 2160, false, 0},
                       Case{DeviceClass::AppleTile, 3840, 2160, false, 1'000'000},
                       Case{DeviceClass::AppleTile, 320, 180, true, 0}, Case{DeviceClass::VulkanCore, 320, 180, true, 0}}) {
    const std::string where = std::string(gpu::className(c.cls)) + " " + std::to_string(c.width) + "x" +
                              std::to_string(c.height) + (c.ids ? " ids" : "") + (c.ns ? " dispatch_ns 1 ms" : "");
    Options o, so;
    o.judged = so.judged = true;
    o.cut = so.cut = c.ns != 0;
    o.fold_ps = so.fold_ps = 1'000;
    o.view_ps = so.view_ps = c.ns ? 2'000 : 500;  // uncut, within apple_tile's default 8 ms at 4K
    so.declare = false;
    RWorld w(c.cls, o), sw(c.cls, so);
    w.width = sw.width = c.width;
    w.height = sw.height = c.height;
    Shape sh;
    sh.ids = c.ids;
    std::vector<std::pair<std::string, std::uint64_t>> tuning{{"lists_per_frame", 4}, {"stream_steps", 1}};
    if (c.ns) tuning.push_back({"dispatch_ns", c.ns});
    const auto m = make(w, sh, tuning), staged = make(sw, sh, tuning);
    ASSERT_TRUE(m->in.instance) << where << ": " << m->in.error;
    ASSERT_TRUE(staged->in.instance) << where << ": " << staged->in.error;
    const Plan& p = *m->planned.plan;
    const Unit& u = frame_unit(*m->in.instance);
    const Unit& su = frame_unit(*staged->in.instance);
    EXPECT_EQ(u.recycling.views, 8u) << where << ": " << u.recycling.declined;
    EXPECT_EQ(view_slots(u, p).size(), 5u) << where;
    const gpu::Reservation y =
        one_y10(sw, su, *staged->planned.plan, staged->planned.plan->nodes[fold_node(*staged->planned.plan, 8)].wiring[0][0].node);
    EXPECT_EQ(u.reservation.total(), su.reservation.total() - 7 * y.total()) << where;
    EXPECT_EQ(u.reservation.textures, su.reservation.textures - 7 * y.textures) << where;
    EXPECT_EQ(u.reservation.scratch, su.reservation.scratch - 7 * y.scratch) << where;
    EXPECT_TRUE(ordered_views(*m->in.instance, p, 8, false)) << where;
    std::uint32_t chunks = render_chunks(*m->in.instance, p.nodes[fold_node(p, 8)].wiring[0][0].node);
    std::printf("cold %s, 8 judged views: staged %llu bytes, recycled %llu bytes (one y10.v1 set %llu); render in %u "
                "chunk(s)\n",
                where.c_str(), (unsigned long long)su.reservation.total(), (unsigned long long)u.reservation.total(),
                (unsigned long long)y.total(), chunks);
    if (c.ns) {
      EXPECT_GT(chunks, 1u);
      // The advisor's control at 4K: view 1's first render chunk swapped with the fold's last pass of step 0.
      Instance copy = *m->in.instance;
      Unit& cu = copy.units.back();
      const std::uint32_t fold = fold_node(p, 8), second = p.nodes[fold].wiring[0][1].node;
      std::uint32_t last = ~0u;
      bool done = false;
      for (std::uint32_t i = 0; i < cu.passes.size() && !done; ++i) {
        const PassSite& site = cu.passes[i];
        if (site.kind != PassSite::Kind::Work) continue;
        const Work& work = copy.works[site.work];
        if (work.node == fold && site.tmpl == 0) last = i;
        if (work.node != second || work.fragment->passes[site.tmpl].name != "render") continue;
        ASSERT_LT(last, i);
        std::swap(cu.passes[i], cu.passes[last]);
        std::swap(cu.graph.passes[i], cu.graph.passes[last]);
        std::swap(cu.labels.passes[i], cu.labels.passes[last]);
        const ::testing::AssertionResult r = ordered_views(copy, p, 8, false);
        EXPECT_FALSE(r) << where;
        done = true;
      }
      EXPECT_TRUE(done) << where;
    }
  }
}

// ---- Byte equality ---------------------------------------------------------------------------------------------

/// The frame of the cell declared (recycled) and not (staged), each instantiated, recorded on the trace device and run
/// on the CPU model. What it proves: on the trace device, structure and order (the recycled group, the last-writer
/// check, a valid graph that records through the checking list); on the CPU model, the bytes: the output root's words
/// equal the staged order's, word for word, and every pixel of the picture folded each step exactly once.
struct Compared {
  bool applied = false, equal = false, cut_view = false;
};
Compared compare(const Cell& c, const std::function<void(InstanceContext&)>& adjust = {}, const Reads& reads = {}) {
  Compared out;
  Options o;
  o.accumulate = c.accumulate;
  o.batch = c.batch;
  o.reads = reads;
  o.cut = c.cut;
  if (c.cut) o.view_ps = 50'000;
  Options so = o;
  so.declare = false;
  RWorld w(c.cls, o), sw(c.cls, so);
  Shape sh;
  sh.steps = c.steps;
  sh.sep = true;
  sh.posts = 2;
  sh.ids = c.ids;
  std::vector<std::pair<std::string, std::uint64_t>> tuning{{"lists_per_frame", c.lists}, {"stream_steps", c.stream}};
  tuning.push_back({"band_bytes", recycle::band_bytes(c.banded)});
  if (c.dispatch_ns) tuning.push_back({"dispatch_ns", c.dispatch_ns});
  const auto m = make(w, sh, tuning, adjust), staged = make(sw, sh, tuning, adjust);
  EXPECT_TRUE(m->in.instance) << m->in.error;
  EXPECT_TRUE(staged->in.instance) << staged->in.error;
  if (!m->in.instance || !staged->in.instance) return out;
  const Plan& p = *m->planned.plan;
  const Unit& u = frame_unit(*m->in.instance);
  // Recycled: the group applied, and its products share one y10.v1 (five physical slots, each holding every step's), or
  // a batch's.
  const std::uint32_t held = std::min(c.batch, c.steps);
  out.applied = u.recycling.views == c.steps && u.recycling.groups == 1 && u.recycling.declined.empty() &&
                u.recycling.largest == held && view_slots(u, p).size() == 5 * held;
  EXPECT_TRUE(out.applied) << u.recycling.views << " views: " << u.recycling.declined;
  EXPECT_EQ(u.recycling.declined.find(kStall), std::string::npos);
  // Banded, the two rv.post nodes are one run; whole (band_bytes 0), no run joins two stages (the time rule may still
  // cut a regional stage into a run of one, RunSite::kAlone).
  std::uint32_t joined = 0;
  for (const RunSite& x : u.runs) joined += x.works.size() > 1;
  if (c.banded) EXPECT_GT(joined, 0u) << "band_bytes makes a run of the two rv.post nodes";
  else EXPECT_EQ(joined, 0u) << "a whole cell joins stages into a run";
  EXPECT_TRUE(ordered_views(*m->in.instance, p, c.steps, c.accumulate, c.batch));
  out.cut_view = render_chunks(*m->in.instance, p.nodes[fold_node(p, c.steps)].wiring[0][0].node) > 1;
  EXPECT_EQ(gpu::validate(u.graph, u.labels), "");
  Runner run(*w.td);
  std::string e;
  const std::vector<UnitOutcome> traced = run.run(*m->in.instance, m->ctx, &e);
  EXPECT_FALSE(traced.empty()) << e;
  run.release();
  Model a, b;
  a.execute(*m->in.instance, std::uint32_t(m->in.instance->units.size() - 1));
  b.execute(*staged->in.instance, std::uint32_t(staged->in.instance->units.size() - 1));
  EXPECT_FALSE(a.result.empty());
  out.equal = !a.result.empty() && a.result == b.result;
  EXPECT_TRUE(out.equal) << "the recycled output differs from the staged one";
  const std::vector<std::uint32_t> counts = fold_counts(a, *m->in.instance, p, c.steps);
  EXPECT_EQ(std::count(counts.begin(), counts.end(), c.steps), std::ptrdiff_t(w.width * w.height))
      << "a pixel folded some step other than once";
  for (const auto& [step, n] : a.folded) EXPECT_EQ(n, std::uint64_t(w.width) * w.height) << "step " << step;
  return out;
}

// Byte equality, zero tolerance, against the same preset without the mark: 1, 2 and 8 steps; band_bytes whole and
// banded (a run of the two rv.post nodes after the fold); lists_per_frame 1 to 4; stream_steps 0 and 1; the fold
// regional (a pass per step) and accumulating (one per step on the Step axis); and on apple_tile dispatch_ns at 100 us,
// 1 ms, 8 ms and 25 ms, with the view's render light or heavy (cut on its own axis where the bound is tight).
TEST(RecycleBytes, EveryCellEqualsTheStagedOrderExactly) {
  std::uint32_t cells = 0, applied = 0, equal = 0, cut = 0;
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
    for (std::uint32_t steps : {1u, 2u, 8u})
      for (bool banded : {false, true})
        for (std::uint32_t lists : {1u, 2u, 3u, 4u})
          for (bool stream : {false, true})
            for (bool accumulate : {false, true})
              for (std::uint64_t ns : cls == DeviceClass::AppleTile ? std::vector<std::uint64_t>{100'000, 1'000'000, 8'000'000, 25'000'000}
                                                                    : std::vector<std::uint64_t>{0})
                for (bool heavy : cls == DeviceClass::AppleTile ? std::vector<bool>{false, true} : std::vector<bool>{false}) {
                  const Cell c{cls, steps, banded, lists, stream, accumulate, ns, heavy};
                  SCOPED_TRACE(c.name());
                  const Compared r = compare(c);
                  ++cells;
                  applied += r.applied;
                  equal += r.equal;
                  cut += r.cut_view;
                }
  std::printf("byte equality: %u cells, %u recycled, %u equal to the staged order, %u with the view cut\n", cells, applied,
              equal, cut);
  EXPECT_EQ(applied, cells);
  EXPECT_EQ(equal, cells);
  EXPECT_GT(cut, 0u);
}

// ---- Retry ------------------------------------------------------------------------------------------------------

/// A judged frame of the world on apple_tile: its first fit, then an overflow of view `k`'s store injected on the trace
/// device and the retry made from the outcomes; the CPU model runs the first instance through the overflowed segment and
/// the retry after it on the same frame (what was carried, as the frame held it).
struct Replayed {
  std::vector<std::uint32_t> fit, replayed;  // the output root's words: first fit, and after the retry
  std::vector<std::uint32_t> counts;         // after the retry: per pixel, the steps folded into the picture
  std::uint32_t carried_views = 0, carried_own = 0, kept_views = 0, views = 0, judged = 0;
  std::string declined;
  bool ok = false;
  // With `ids` (an ids root on the fold, the opening pick): the pick's words, first fit and after the retry; whether the
  // first fit wrote it in a segment before the overflow's, and whether the retry carries it; and the retry's works of
  // step 0's view: whether its main work writes ids, and how many shadow productions it has.
  std::vector<std::uint32_t> pick_fit, pick_replayed;
  bool pick_before = false, pick_carried = false, view0_ids = false;
  std::uint32_t view0_shadows = 0;
};

/// The segment of unit `u` pass `pi` is in.
std::uint32_t segment_of(const Unit& u, std::uint32_t pi) {
  for (std::uint32_t sg = 0; sg < u.graph.segments.size(); ++sg) {
    const gpu::SegmentDecl& d = u.graph.segments[sg];
    for (std::uint32_t l = d.firstList; l < d.firstList + d.listCount; ++l)
      if (pi >= u.graph.lists[l].firstPass && pi < u.graph.lists[l].firstPass + u.graph.lists[l].passCount) return sg;
  }
  return ~0u;
}

Replayed replay(DeviceClass cls, std::uint32_t steps, std::uint32_t k, bool banded, bool stream, std::uint64_t ns,
                bool cut, bool ids = false, int k2 = -1, std::uint32_t batch = 1, const Reads& reads = {},
                bool recycled = true) {
  Replayed out;
  Options o;
  o.batch = batch;
  o.reads = reads;
  o.judged = true;
  o.cut = cut;
  if (cut) o.view_ps = 50'000;
  RWorld w(cls, o);
  Shape sh;
  sh.steps = steps;
  sh.sep = true;
  sh.posts = 2;
  sh.ids = ids;
  std::vector<std::pair<std::string, std::uint64_t>> tuning{{"lists_per_frame", 2}, {"stream_steps", stream}};
  tuning.push_back({"band_bytes", recycle::band_bytes(banded)});
  if (ns) tuning.push_back({"dispatch_ns", ns});
  const auto m = make(w, sh, tuning);
  EXPECT_TRUE(m->in.instance) << m->in.error;
  if (!m->in.instance) return out;
  const Instance& first = *m->in.instance;
  const Plan& p = *m->planned.plan;
  const Unit& u = frame_unit(first);
  out.views = u.recycling.views;
  out.declined = u.recycling.declined;
  out.judged = std::uint32_t(u.judged.size());
  for (std::uint32_t s = 0; s < u.slots.size(); ++s) out.kept_views += is_view_product(u, p, s) && u.graph.slots[s].kept;
  // The pick's slot of a unit (its one piece), or none.
  const std::uint32_t fold = fold_node(p, steps);
  const auto pick_slot = [&](const Unit& x) {
    for (std::uint32_t s = 0; s < x.slots.size(); ++s)
      if (ids && x.slots[s].role == SlotSite::Role::Product && !x.slots[s].shadow && x.slots[s].index == *p.nodes[fold].ids)
        return s;
    return ~0u;
  };
  {
    Model fit;
    fit.execute(first, std::uint32_t(first.units.size() - 1));
    out.fit = fit.result;
    if (const std::uint32_t s = pick_slot(u); s != ~0u) out.pick_fit = fit.frame[u.graph.slots[s].key];
  }
  // The overflows: in attempt a, view over[a]'s judged point reports a demand past its store's size, and a retry
  // follows (each kept while the runner's recordings name it); the last attempt runs with none injected.
  std::vector<std::uint32_t> over{k};
  if (k2 >= 0) over.push_back(std::uint32_t(k2));
  const std::uint64_t px = std::uint64_t(w.width) * w.height;
  const std::uint32_t demand = std::uint32_t(px / 16 + 100);
  Runner run(*w.td);
  std::deque<Instantiated> made;
  std::vector<std::uint32_t> cutoffs;  // per overflowed attempt: the segment its overflow cut it at
  const Instance* cur = &first;
  for (std::uint32_t a = 0; a < over.size(); ++a) {
    const Unit& cu = frame_unit(*cur);
    const std::uint32_t view = p.nodes[fold].wiring[0][over[a]].node;
    const JudgedSegment* at = nullptr;
    for (const JudgedSegment& j : cu.judged)
      if (cur->works[j.work].node == view) at = &j;
    EXPECT_TRUE(at) << "attempt " << a;
    if (!at) return out;
    run.before = [&run, at, demand](std::uint32_t, std::uint32_t seg, gpu::Recording& rec) {
      if (seg == at->segment) run.words(rec, at->readbacks[0], gpu::BumpCounterWords{demand, 0, 0, 0});
    };
    std::string e;
    const std::vector<UnitOutcome> outcomes = run.run(*cur, m->ctx, &e);
    EXPECT_FALSE(outcomes.empty()) << e;
    if (outcomes.empty()) return out;
    EXPECT_EQ(cutoff(outcomes.back()), std::optional<std::uint32_t>(at->segment)) << "attempt " << a;
    cutoffs.push_back(at->segment);
    if (a == 0)
      if (const std::uint32_t s = pick_slot(u); s != ~0u)
        for (std::uint32_t pi = 0; pi < u.graph.passes.size(); ++pi)
          for (std::uint32_t i = u.graph.passes[pi].firstUse; i < u.graph.passes[pi].firstUse + u.graph.passes[pi].useCount; ++i)
            if (u.graph.uses[i].slot == s && u.graph.uses[i].access != gpu::Access::Read)
              out.pick_before = segment_of(u, pi) < at->segment;
    made.push_back(retry(*cur, outcomes, m->ctx));
    EXPECT_TRUE(made.back().instance) << "attempt " << a << ": " << made.back().error;
    if (!made.back().instance) return out;
    cur = &*made.back().instance;
  }
  const Instance& last = *cur;
  const Unit& r = frame_unit(last);
  if (const std::uint32_t s = pick_slot(r); s != ~0u) out.pick_carried = r.graph.slots[s].carried;
  const std::uint32_t view0 = p.nodes[fold].wiring[0][0].node;
  for (const Work& x : last.works)
    if (x.node == view0) {
      if (x.shadow) ++out.view0_shadows;
      else out.view0_ids = x.ids;
    }
  if (recycled) EXPECT_EQ(r.recycling.views, steps) << r.recycling.declined;
  else EXPECT_LE(r.recycling.views, 1u);  // a retry that carries all but one view: a group of one, recycled as any is
  EXPECT_EQ(r.recycling.declined.find(kStall), std::string::npos);
  for (std::uint32_t s = 0; s < r.slots.size(); ++s) {
    if (!r.graph.slots[s].carried) continue;
    out.carried_views += is_view_product(r, p, s);
    out.carried_own += r.slots[s].role == SlotSite::Role::Own;
  }
  if (recycled) {
    EXPECT_TRUE(ordered_views(last, p, steps, false, batch));
    EXPECT_EQ(r.recycling.largest, std::min(batch, steps));
  }
  // The last retry on the trace device, on the frame it continues, with no overflow injected: every unit must complete
  // and fit, so the replay's bytes below are those of a replay that ran.
  run.before = nullptr;
  std::string e2;
  const std::vector<UnitOutcome> again = run.run(last, m->ctx, &e2);
  EXPECT_FALSE(again.empty()) << e2;
  run.release();
  bool completed = !again.empty();
  for (const UnitOutcome& o : again) completed = completed && !cutoff(o);
  EXPECT_TRUE(completed) << "the replay was cut off on the trace device";
  if (!completed) return out;
  Model model;
  for (std::uint32_t a = 0; a < cutoffs.size(); ++a) {
    const Instance& x = a ? *made[a - 1].instance : first;
    model.execute(x, std::uint32_t(x.units.size() - 1), cutoffs[a] + 1);
  }
  model.execute(last, std::uint32_t(last.units.size() - 1));
  out.replayed = model.result;
  if (const std::uint32_t s = pick_slot(r); s != ~0u) out.pick_replayed = model.frame[r.graph.slots[s].key];
  out.counts = fold_counts(model, last, p, steps);
  out.ok = true;
  return out;
}

// Nothing of a recycled view, and nothing of the fold's accumulator, is carried into a replay: a view's slots are never
// kept, so an overflow at any step starts the fold again from step 0, and the replay's bytes are the first fit's. An
// overflow injected at each step k of 8, on both classes; on apple_tile also banded, with stream_steps, and with the view
// cut under a tight dispatch_ns. By a count, no step is folded twice into any pixel.
TEST(RecycleRetry, AnOverflowAtEachStepReplaysToTheFirstFitBytes) {
  struct Variant {
    DeviceClass cls;
    bool banded, stream;
    std::uint64_t ns;
    bool cut;
  };
  for (const Variant v : {Variant{DeviceClass::VulkanCore, false, false, 0, false},
                          Variant{DeviceClass::AppleTile, false, true, 0, false},
                          Variant{DeviceClass::AppleTile, true, false, 100'000, true},
                          Variant{DeviceClass::AppleTile, true, true, 1'000'000, false}})
    for (std::uint32_t k = 0; k < 8; ++k) {
      SCOPED_TRACE(std::string(gpu::className(v.cls)) + (v.banded ? " banded" : "") + (v.stream ? " stream_steps" : "") +
                   " dispatch_ns " + std::to_string(v.ns) + (v.cut ? " cut" : "") + ": overflow at step " +
                   std::to_string(k));
      const Replayed r = replay(v.cls, 8, k, v.banded, v.stream, v.ns, v.cut);
      ASSERT_TRUE(r.ok);
      EXPECT_EQ(r.views, 8u) << r.declined;
      EXPECT_EQ(r.declined.find(kStall), std::string::npos);
      EXPECT_EQ(r.judged, 8u);
      EXPECT_EQ(r.kept_views, 0u) << "a recycled view's slot is kept";
      EXPECT_EQ(r.carried_views, 0u) << "a recycled view is carried into the replay";
      EXPECT_EQ(r.carried_own, 0u) << "an own slot (the accumulator) is carried into the replay";
      ASSERT_FALSE(r.fit.empty());
      EXPECT_TRUE(r.replayed == r.fit) << "the replay's bytes differ from the first fit's";
      EXPECT_EQ(std::count(r.counts.begin(), r.counts.end(), 8u), std::ptrdiff_t(r.counts.size()))
          << "a pixel folded a step twice, or missed one";
    }
}

// A restart that carries the opening pick (the fold's ids, written at step 0 in a segment before the overflow's): no work
// that runs reads view 0's ids, so view 0 is drafted plain (its fragment without ids, and no shadow production), as a
// retry's ids demand follows only readers that run (#414); after one retry and after a second, which no longer finds
// view 0's ids carried (the first retry, reading none, kept none). After one retry the pick is carried exactly when the
// first fit wrote it before the overflow's segment; either way the replay's bytes, the picture's and the pick's, are the
// first fit's.
TEST(RecycleRetry, ACarriedPickDraftsStepZerosViewWithoutIds) {
  std::uint32_t carried[2] = {0, 0};  // per number of retries: the cases whose last retry carries the pick
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
    for (std::uint32_t k = 1; k < 8; ++k)
      for (const int k2 : {-1, int(k == 7 ? 6 : k + 1)}) {
        const bool stream = cls == DeviceClass::AppleTile;
        SCOPED_TRACE(std::string(gpu::className(cls)) + (stream ? " stream_steps" : "") + ": overflow at step " +
                     std::to_string(k) + (k2 < 0 ? "" : ", then at step " + std::to_string(k2)));
        const Replayed r = replay(cls, 8, k, false, stream, 0, false, true, k2);
        ASSERT_TRUE(r.ok);
        EXPECT_EQ(r.views, 8u) << r.declined;
        ASSERT_FALSE(r.fit.empty());
        EXPECT_TRUE(r.replayed == r.fit) << "the replay's picture differs from the first fit's";
        ASSERT_FALSE(r.pick_fit.empty());
        EXPECT_TRUE(r.pick_replayed == r.pick_fit) << "the replay's pick differs from the first fit's";
        if (k2 < 0) EXPECT_EQ(r.pick_carried, r.pick_before);
        if (!r.pick_carried) continue;
        ++carried[k2 < 0 ? 0 : 1];
        EXPECT_FALSE(r.view0_ids) << "step 0's view is drafted with ids that nothing running reads";
        EXPECT_EQ(r.view0_shadows, 0u) << "step 0's view has a shadow production for ids that nothing running reads";
      }
  EXPECT_GT(carried[0], 0u) << "no single overflow came after the pick";
  EXPECT_GT(carried[1], 0u) << "no second overflow found the pick carried";
}

// With the ids demanded (an ids root on the fold), the fold is its ids variant, which reads view 0's ids at step 0:
// recycled all the same, and its bytes (the ids' too, in the frame's words) the staged order's.
TEST(RecycleBytes, WithIdsEveryCellEqualsTheStagedOrder) {
  std::uint32_t cells = 0;
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
    for (std::uint32_t steps : {1u, 2u, 8u})
      for (bool banded : {false, true})
        for (bool stream : {false, true})
          for (std::uint64_t ns : cls == DeviceClass::AppleTile ? std::vector<std::uint64_t>{100'000, 25'000'000} : std::vector<std::uint64_t>{0}) {
            const Cell c{cls, steps, banded, 3, stream, false, ns, ns == 100'000, true};
            SCOPED_TRACE(c.name());
            const Compared r = compare(c);
            EXPECT_TRUE(r.applied && r.equal);
            ++cells;
          }
  EXPECT_EQ(cells, 36u);
}

// ---- Timing and the per-lifetime fill ------------------------------------------------------------------------------

// time_each_dispatch (the advisor's timed recycled-against-staged pair rests on it) keeps the group: a stamp pair around
// every dispatch, the order and the bytes as without it. The per-lifetime fill (graph-check's) fills each lifetime of
// the recycled store with its own pattern before its first use, and the bytes are still the staged order's. On the trace
// device and the CPU model, alone and together.
TEST(RecycleTiming, TimeEachDispatchAndTheLifetimeFillKeepTheGroupAndItsBytes) {
  for (const Cell c : {Cell{DeviceClass::VulkanCore, 8, false, 4, false, false, 0, false},
                       Cell{DeviceClass::VulkanCore, 8, true, 4, true, false, 0, false},
                       Cell{DeviceClass::AppleTile, 8, true, 4, true, false, 100'000, true},
                       Cell{DeviceClass::AppleTile, 8, false, 4, false, true, 1'000'000, false},
                       Cell{DeviceClass::AppleTile, 2, true, 4, false, false, 8'000'000, true}})
    for (const int mode : {1, 2, 3}) {
      SCOPED_TRACE(c.name() + (mode & 1 ? " time_each_dispatch" : "") + (mode & 2 ? " lifetime_fill" : ""));
      const Compared r = compare(c, [mode](InstanceContext& x) {
        x.time_each_dispatch = mode & 1;
        if (mode & 2) x.lifetime_fill = 7;
      });
      EXPECT_TRUE(r.applied);
      EXPECT_TRUE(r.equal);
      // The stamps bracket each dispatch; the fills reach the recycled store's every lifetime after the first.
      Options o;
      o.cut = c.cut;
      if (c.cut) o.view_ps = 50'000;
      RWorld w(c.cls, o);
      Shape sh;
      sh.steps = c.steps;
      sh.sep = true;
      sh.posts = 2;
      std::vector<std::pair<std::string, std::uint64_t>> tuning{{"lists_per_frame", c.lists}, {"stream_steps", c.stream}};
      tuning.push_back({"band_bytes", recycle::band_bytes(c.banded)});
      if (c.dispatch_ns) tuning.push_back({"dispatch_ns", c.dispatch_ns});
      const auto m = make(w, sh, tuning, [mode](InstanceContext& x) {
        x.time_each_dispatch = mode & 1;
        if (mode & 2) x.lifetime_fill = 7;
      });
      ASSERT_TRUE(m->in.instance) << m->in.error;
      const Unit& u = frame_unit(*m->in.instance);
      std::uint32_t stamps = 0, dispatches = 0, store_fills = 0;
      for (std::uint32_t i = 0; i < u.passes.size(); ++i) {
        const gpu::PassKind k = u.graph.passes[i].kind;
        stamps += k == gpu::PassKind::Timestamp;
        dispatches += u.passes[i].kind == PassSite::Kind::Work && k != gpu::PassKind::Copy && k != gpu::PassKind::Fill;
        if (u.passes[i].kind == PassSite::Kind::LifetimeFill) {
          const std::uint32_t s = u.graph.uses[u.graph.passes[i].firstUse].slot;
          store_fills += is_view_product(u, *m->planned.plan, s) && u.slots[s].component == 4;
        }
      }
      EXPECT_EQ(stamps, mode & 1 ? 2 * dispatches : 0u);
      EXPECT_EQ(store_fills, mode & 2 ? c.steps : 0u);
    }
}

// ---- The real-GPU subset ---------------------------------------------------------------------------------------
//
// The cells graph-check's recycle arm runs on a GPU, recycled against staged, byte for byte, over real kernels
// (recycle_cells.h, one list for both). Here they run on the trace device and the CPU model, so the list is checked to
// hold what the span line needs: 8 steps, banded, a cut view on apple_tile, stream_steps 0 and 1, and an overflow at
// the first step and at the last.
TEST(RecycleGpuSubset, TheNamedCellsPassOnTheTraceDeviceAndTheCpuModel) {
  bool banded = false, cut = false, stream[2] = {}, first = false, last = false;
  for (const GpuCase& g : gpu_subset()) {
    const Cell& c = g.cell;
    SCOPED_TRACE(c.name() + " overflow " + std::to_string(g.overflow));
    EXPECT_EQ(c.steps, 8u);
    banded |= c.banded;
    cut |= c.cut && c.cls == DeviceClass::AppleTile && c.dispatch_ns == 100'000;
    stream[c.stream] = true;
    first |= g.overflow == 0;
    last |= g.overflow == 7;
    if (g.overflow < 0) {
      const Compared r = compare(c);
      EXPECT_TRUE(r.applied && r.equal);
      if (c.cut && c.dispatch_ns == 100'000) EXPECT_TRUE(r.cut_view);
    } else {
      const Replayed r = replay(c.cls, 8, std::uint32_t(g.overflow), c.banded, c.stream, c.dispatch_ns, c.cut);
      ASSERT_TRUE(r.ok);
      EXPECT_EQ(r.views, 8u);
      EXPECT_EQ(r.declined.find(kStall), std::string::npos);
      EXPECT_TRUE(r.replayed == r.fit);
    }
  }
  EXPECT_TRUE(banded && cut && stream[0] && stream[1] && first && last);
}

// The same of the cells whose fold reads several views a pass (batch_cells): one batch of 8 with what it reads stated,
// as graph-check's needed arm runs it.
TEST(RecycleGpuSubset, TheBatchCellsPassOnTheTraceDeviceAndTheCpuModel) {
  std::map<std::pair<DeviceClass, std::uint32_t>, std::uint32_t> ran;  // (class, batch) -> cells
  const Reads part = [](const SizeContext&, std::uint32_t, std::uint32_t e) { return Region{e, 2 * e, 8, 16 + e}; };
  for (const GpuCase& g : recycle::batch_cells()) {
    const Cell& c = g.cell;
    SCOPED_TRACE(c.name() + " overflow " + std::to_string(g.overflow));
    EXPECT_EQ(c.steps, 8u);
    ++ran[{c.cls, c.batch}];
    const Reads reads = c.batch < c.steps ? Reads() : part;
    if (g.overflow < 0) {
      const Compared r = compare(c, {}, reads);
      EXPECT_TRUE(r.applied && r.equal);
    } else {
      EXPECT_GE(std::uint32_t(g.overflow), c.steps - c.batch) << "an overflow in the last batch";
      const Replayed r = replay(c.cls, 8, std::uint32_t(g.overflow), c.banded, c.stream, c.dispatch_ns, c.cut, false, -1, c.batch, reads);
      ASSERT_TRUE(r.ok);
      EXPECT_EQ(r.views, 8u);
      EXPECT_TRUE(r.replayed == r.fit);
    }
  }
  EXPECT_EQ(ran.size(), 4u);
  for (const auto& [at, n] : ran) EXPECT_EQ(n, 2u);
}

// ---- Declined, by name -------------------------------------------------------------------------------------------

// A second reader of the fourth view keeps every view of the group to itself: no view's slot holds another's, and the
// instance names the reader count.
TEST(RecycleDeclined, AnExtraReaderKeepsEveryView) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
    RWorld w(cls, Options{});
    Shape sh;
    sh.extra_reader = 3;
    const auto m = make(w, sh, {});
    ASSERT_TRUE(m->in.instance) << m->in.error;
    const Unit& u = frame_unit(*m->in.instance);
    EXPECT_EQ(u.recycling.views, 0u);
    EXPECT_NE(u.recycling.declined.find("has 2 readers, not one"), std::string::npos) << u.recycling.declined;
    EXPECT_NE(u.recycling.declined.find("a group of 8"), std::string::npos) << u.recycling.declined;
    EXPECT_NE(m->in.instance->print().find("  recycle declined: "), std::string::npos);
    const auto held = view_slots(u, *m->planned.plan);
    EXPECT_EQ(held.size(), 40u);
    for (const auto& [s, n] : held) EXPECT_EQ(n, 1u) << u.labels.slots[s];
  }
}

// What a reader states it needs of a view is said from its own context's data, and an equal view may be kept as another
// context's: such a group is declined, though every other condition holds. With views of the reader's context it is recycled.
TEST(RecycleDeclined, AViewOfAnotherContextThanItsReaderKeepsItsStorage) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
    for (const bool also : {false, true}) {
      SCOPED_TRACE(std::string(gpu::className(cls)) + (also ? ", of context 0" : ", of the reader's"));
      Options o;
      o.whole = true;
      RWorld w(cls, o);
      const int other = 0;
      const auto m = make_of(w, frame_of_two(*w.snap, 8, also), 8, {}, [&](InstanceContext& c) { c.contexts = {{.frame = &other}}; });
      ASSERT_TRUE(m->in.instance) << m->in.error;
      std::uint32_t views = 0;
      std::string declined;
      for (const Unit& u : m->in.instance->units) views += u.recycling.views, declined += u.recycling.declined;
      EXPECT_EQ(views, also ? 0u : 8u) << declined;
      if (also) EXPECT_NE(declined.find("it is of another context than its reader"), std::string::npos) << declined;
      else EXPECT_EQ(declined, "");
    }
}

// A reader that is a stage of a run of several (band_bytes joins the fold with the two rv.post nodes after it) cannot be
// emitted a step at a time: its bands interleave its steps. The group declines by name, the sort forms no cycle (the
// instance is made and valid), and every view keeps its own storage.
TEST(RecycleDeclined, AReaderThatCannotBeTransposedDeclinesWithoutACycle) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
    RWorld w(cls, Options{});
    Shape sh;
    sh.posts = 2;
    const auto m = make(w, sh, {{"band_bytes", 1 << 14}});
    ASSERT_TRUE(m->in.instance) << m->in.error;
    const Unit& u = frame_unit(*m->in.instance);
    ASSERT_FALSE(u.runs.empty());
    EXPECT_EQ(u.recycling.views, 0u);
    EXPECT_NE(u.recycling.declined.find("its reader is a stage of a run of 3 stages"), std::string::npos)
        << u.recycling.declined;
    EXPECT_EQ(gpu::validate(u.graph, u.labels), "");
    EXPECT_EQ(view_slots(u, *m->planned.plan).size(), 40u);
    // Its bytes are the staged result's, on the CPU model.
    Options so;
    so.declare = false;
    RWorld sw(cls, so);
    const auto staged = make(sw, sh, {{"band_bytes", 1 << 14}});
    ASSERT_TRUE(staged->in.instance) << staged->in.error;
    Model a, b;
    a.execute(*m->in.instance, std::uint32_t(m->in.instance->units.size() - 1));
    b.execute(*staged->in.instance, std::uint32_t(staged->in.instance->units.size() - 1));
    ASSERT_FALSE(a.result.empty());
    EXPECT_TRUE(a.result == b.result);
  }
}

// A reader that reads its steps in reverse (step k reads view 7-k) holds every view at once: its first pass waits on the
// last view's work, so the group is one batch. Stating nothing, it declines by a legality reason, naming the product and the later work it waits on,
// never by the sort's stall; the unit is staged, valid, with the staged bytes. (Recycling it in the reader's order of
// consumption is out of scope.)
TEST(RecycleDeclined, AReverseReaderDeclinesByALegalityReasonNotAStall) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
    for (std::uint64_t ns : cls == DeviceClass::AppleTile ? std::vector<std::uint64_t>{100'000, 25'000'000} : std::vector<std::uint64_t>{0}) {
      SCOPED_TRACE(std::string(gpu::className(cls)) + " dispatch_ns " + std::to_string(ns));
      Options o, so;
      o.reverse = so.reverse = true;
      so.declare = false;
      RWorld w(cls, o), sw(cls, so);
      std::vector<std::pair<std::string, std::uint64_t>> tuning{{"lists_per_frame", 2}};
      if (ns) tuning.push_back({"dispatch_ns", ns});
      const auto m = make(w, Shape{}, tuning), staged = make(sw, Shape{}, tuning);
      ASSERT_TRUE(m->in.instance) << m->in.error;
      ASSERT_TRUE(staged->in.instance) << staged->in.error;
      const Unit& u = frame_unit(*m->in.instance);
      EXPECT_EQ(u.recycling.views, 0u);
      EXPECT_EQ(u.recycling.declined.find(kStall), std::string::npos) << u.recycling.declined;
      EXPECT_NE(u.recycling.declined.find(": product "), std::string::npos) << u.recycling.declined;
      EXPECT_NE(u.recycling.declined.find("waits on the work of product"), std::string::npos) << u.recycling.declined;
      EXPECT_EQ(gpu::validate(u.graph, u.labels), "");
      EXPECT_EQ(view_slots(u, *m->planned.plan).size(), 40u);
      Model a, b;
      a.execute(*m->in.instance, std::uint32_t(m->in.instance->units.size() - 1));
      b.execute(*staged->in.instance, std::uint32_t(staged->in.instance->units.size() - 1));
      ASSERT_FALSE(a.result.empty());
      EXPECT_TRUE(a.result == b.result);
    }
}

// A view read at the copy stage is a copy's source, which reuse keeps to itself on vulkan_core (#343): the group
// declines by name there, before its order or retention changes, with the staged bytes. On apple_tile it is recycled.
TEST(RecycleDeclined, ACopySourceOnVulkanDeclinesByNameBeforeAnythingChanges) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
    SCOPED_TRACE(gpu::className(cls));
    Options o, so;
    o.copy_read = so.copy_read = true;
    o.judged = so.judged = true;
    so.declare = false;
    RWorld w(cls, o), sw(cls, so);
    const std::vector<std::pair<std::string, std::uint64_t>> tuning{{"lists_per_frame", 2}, {"stream_steps", 1}};
    const auto m = make(w, Shape{}, tuning), staged = make(sw, Shape{}, tuning);
    ASSERT_TRUE(m->in.instance) << m->in.error;
    ASSERT_TRUE(staged->in.instance) << staged->in.error;
    const Unit& u = frame_unit(*m->in.instance);
    const Unit& su = frame_unit(*staged->in.instance);
    const Plan& p = *m->planned.plan;
    if (cls == DeviceClass::AppleTile) {
      EXPECT_EQ(u.recycling.views, 8u) << u.recycling.declined;
      EXPECT_EQ(view_slots(u, p).size(), 5u);
      continue;
    }
    EXPECT_EQ(u.recycling.views, 0u);
    EXPECT_NE(u.recycling.declined.find("read by a copy"), std::string::npos) << u.recycling.declined;
    EXPECT_EQ(u.recycling.declined.find(kStall), std::string::npos);
    EXPECT_EQ(view_slots(u, p).size(), 40u);
    // Nothing changed: the staged order, slots and retention, the same reservation.
    EXPECT_EQ(u.labels.passes, su.labels.passes);
    ASSERT_EQ(u.graph.slots.size(), su.graph.slots.size());
    for (std::size_t s = 0; s < u.graph.slots.size(); ++s) EXPECT_EQ(u.graph.slots[s].kept, su.graph.slots[s].kept) << s;
    EXPECT_EQ(u.reservation.total(), su.reservation.total());
    Model a, b;
    a.execute(*m->in.instance, std::uint32_t(m->in.instance->units.size() - 1));
    b.execute(*staged->in.instance, std::uint32_t(staged->in.instance->units.size() - 1));
    ASSERT_FALSE(a.result.empty());
    EXPECT_TRUE(a.result == b.result);
  }
}

// Warm: the views read from the store (an earlier frame published them), so no unit holds a view's work. A plan that
// marks a product recyclable is refused with `timed` all the same, typed Defect: the refusal reads the plan, not the
// resolver's answers.
TEST(RecycleDeclined, TimedIsRefusedWarmToo) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
    SCOPED_TRACE(gpu::className(cls));
    RWorld w(cls, Options{});
    const Graph g = frame(*w.snap, Shape{});
    const ResolvedPreset cold = w.preset({}, 8), timed = w.preset({{"timed", 1}}, 8);
    const Planned pc = plan_of(g, cold, w.r), pt = plan_of(g, timed, w.r);
    ASSERT_TRUE(pc.plan && pt.plan);
    FixedResolver res(w.td->device(), Answer::Publish);
    InstanceContext x;
    x.graph = &g;
    x.registry = w.snap;
    x.pipelines = w.warmed;
    x.device = &w.td->device();
    x.resolver = &res;
    x.canonical = &pc.canonical;
    x.plan = pc.plan.get();
    x.preset = &cold;
    const Instantiated published = instantiate(x);
    ASSERT_TRUE(published.instance) << published.error;
    Runner run(*w.td);
    std::string e;
    ASSERT_FALSE(run.run(*published.instance, x, &e).empty()) << e;
    run.release();
    res.answer = Answer::Read;
    x.canonical = &pt.canonical;
    x.plan = pt.plan.get();
    x.preset = &timed;
    const Instantiated warm = instantiate(x);
    EXPECT_FALSE(warm.instance) << "a marked plan accepted with timed, warm";
    ASSERT_TRUE(warm.refusal);
    EXPECT_EQ(warm.refusal->kind, Refusal::Kind::Defect);
    EXPECT_NE(warm.error.find("`timed`"), std::string::npos) << warm.error;
  }
}

// A group position whose product has no slot here (its producer writes no product, and the reader skips its element):
// first in the group, it would leave the rule no previous product to wait on; last, it would be counted recycled. The
// group declines by that product's name, before any member is taken, with the staged bytes.
TEST(RecycleDeclined, AGroupWithAMissingProductDeclinesByItsName) {
  for (const int at : {7, 0})
    for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
      SCOPED_TRACE(std::string(gpu::className(cls)) + " missing product at step " + std::to_string(at));
      Options o, so;
      o.skip = so.skip = at;
      so.declare = false;
      RWorld w(cls, o), sw(cls, so);
      Shape sh;
      sh.mute = at;
      const auto m = make(w, sh, {}), staged = make(sw, sh, {});
      ASSERT_TRUE(m->in.instance) << m->in.error;
      ASSERT_TRUE(staged->in.instance) << staged->in.error;
      const Unit& u = frame_unit(*m->in.instance);
      EXPECT_EQ(u.recycling.views, 0u);
      EXPECT_NE(u.recycling.declined.find("(rv.mute): "), std::string::npos) << u.recycling.declined;
      EXPECT_EQ(u.recycling.declined.find(kStall), std::string::npos);
      Model a, b;
      a.execute(*m->in.instance, std::uint32_t(m->in.instance->units.size() - 1));
      b.execute(*staged->in.instance, std::uint32_t(staged->in.instance->units.size() - 1));
      ASSERT_FALSE(a.result.empty());
      EXPECT_TRUE(a.result == b.result);
    }
}

// Today's stand-in view writes its y10.v1 a band at a time (a Write of part 0 of 1 per band, never a whole Write): declared
// recyclable, it declines by name and is staged as before.
TEST(RecycleDeclined, AViewWhoseFirstWriteIsAPartDeclinesByName) {
  World w(true, DeviceClass::AppleTile, ExecOptions{.wrap = [](const std::string& id, Executable& x) {
    if (id == "standin.abuf")
      x.plan = [inner = x.plan](std::span<const NodeShape> s, const PlanContext& c) {
        Fragment f = inner(s, c);
        f.recyclable = true;
        return f;
      };
  }});
  const Graph g = built(today_3d(*w.snapshot(), 8));
  const ResolvedPreset pr = w.preset({{"lists_per_frame", 4}, {"stream_steps", 1}}, 8);
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  const Instantiated in = instantiate(w.context(g, p.canonical, *p.plan, pr, res));
  ASSERT_TRUE(in.instance) << in.error;
  const Unit& u = in.instance->units.back();
  EXPECT_EQ(u.recycling.views, 0u);
  EXPECT_NE(u.recycling.declined.find("is not a whole Write"), std::string::npos) << u.recycling.declined;
  EXPECT_NE(u.recycling.declined.find("resolve"), std::string::npos) << u.recycling.declined;
}

// Two groups of one descriptor read by one reader (frame2): reuse pools a recycled product's storage by descriptor and
// component, not by group, so once rv.fold2's first pass has read A0 and B0, A1 takes the storage released last, B0's.
// Each group still holds one view at a time: both are recycled, no component spreads over more physical slots than
// there are groups, and the bytes are the staged order's.
TEST(RecycleApplied, TwoGroupsOfOneDescriptorShareReusesPool) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
    SCOPED_TRACE(gpu::className(cls));
    Options o, so;
    o.fold2 = so.fold2 = true;
    so.declare = false;
    RWorld w(cls, o), sw(cls, so);
    const auto m = make_of(w, frame2(*w.snap), 2, {}), staged = make_of(sw, frame2(*sw.snap), 2, {});
    ASSERT_TRUE(m->in.instance) << m->in.error;
    ASSERT_TRUE(staged->in.instance) << staged->in.error;
    const Unit& u = frame_unit(*m->in.instance);
    EXPECT_EQ(u.recycling.views, 3u) << u.recycling.declined;
    EXPECT_EQ(u.recycling.groups, 2u);
    EXPECT_EQ(u.recycling.declined, "");
    std::map<std::uint32_t, std::set<std::uint32_t>> per_component;  // component -> its physical slots
    std::uint32_t logical = 0;
    for (const auto& [s, n] : view_slots(u, *m->planned.plan)) {
      per_component[u.slots[s].component].insert(s);
      logical += n;
    }
    EXPECT_EQ(logical, 15u);
    EXPECT_EQ(per_component.size(), 5u);
    for (const auto& [c, slots] : per_component) EXPECT_LE(slots.size(), 2u) << "component " << c;
    EXPECT_EQ(gpu::validate(u.graph, u.labels), "");
    Model a, b;
    a.execute(*m->in.instance, std::uint32_t(m->in.instance->units.size() - 1));
    b.execute(*staged->in.instance, std::uint32_t(staged->in.instance->units.size() - 1));
    ASSERT_FALSE(a.result.empty());
    EXPECT_TRUE(a.result == b.result);
  }
}

// A view that writes its product as two halves in one pass (parts 0 and 1 of 2, coalesced into one use whose parts
// cover each slot exactly: one whole Write, UsePart::more) begins each lifetime as one writing it whole does: recycled,
// in the last-writer check's order, and its bytes the staged order's.
TEST(RecycleApplied, AFirstWriteOfPartsThatCoverTheSlotIsAWholeWrite) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
    SCOPED_TRACE(gpu::className(cls));
    Options o, so;
    o.halves = so.halves = true;
    so.declare = false;
    RWorld w(cls, o), sw(cls, so);
    const auto m = make(w, Shape{}, {}), staged = make(sw, Shape{}, {});
    ASSERT_TRUE(m->in.instance) << m->in.error;
    ASSERT_TRUE(staged->in.instance) << staged->in.error;
    const Unit& u = frame_unit(*m->in.instance);
    EXPECT_EQ(u.recycling.views, 8u) << u.recycling.declined;
    EXPECT_EQ(u.recycling.declined, "");
    EXPECT_TRUE(ordered_views(*m->in.instance, *m->planned.plan, 8, false));
    EXPECT_EQ(view_slots(u, *m->planned.plan).size(), 5u);
    Model a, b;
    a.execute(*m->in.instance, std::uint32_t(m->in.instance->units.size() - 1));
    b.execute(*staged->in.instance, std::uint32_t(staged->in.instance->units.size() - 1));
    ASSERT_FALSE(a.result.empty());
    EXPECT_TRUE(a.result == b.result);
    // The negative control: the first half's write lost (render's use 1, part 0 of 2) while the second's stays, the
    // recycled frame no longer equals the staged one: each half writes its own part, not the slot.
    Model lost;
    lost.lose = [](const Work& x, std::uint32_t tmpl, std::uint32_t use) {
      return x.implementation == "rv.view" && tmpl == 0 && use == 1;
    };
    lost.execute(*m->in.instance, std::uint32_t(m->in.instance->units.size() - 1));
    ASSERT_FALSE(lost.result.empty());
    EXPECT_FALSE(lost.result == b.result) << "a lost half's write leaves the bytes equal: the model writes whole slots";
  }
}

// Views whose products are laid out differently (rv.view's store grows with its step): reuse shares storage only between
// slots of one descriptor (reuse_descriptor), so the group declines by that, by name and before the order or retention
// changes, and the frame is staged as before, its bytes the staged order's.
TEST(RecycleDeclined, MismatchedByteSizesDeclineByName) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
    SCOPED_TRACE(gpu::className(cls));
    Options o, so;
    o.store_step = so.store_step = 64;
    so.declare = false;
    RWorld w(cls, o), sw(cls, so);
    const auto m = make(w, Shape{}, {}), staged = make(sw, Shape{}, {});
    ASSERT_TRUE(m->in.instance) << m->in.error;
    ASSERT_TRUE(staged->in.instance) << staged->in.error;
    const Unit& u = frame_unit(*m->in.instance);
    EXPECT_EQ(u.recycling.views, 0u);
    EXPECT_NE(u.recycling.declined.find("is laid out unlike"), std::string::npos) << u.recycling.declined;
    EXPECT_NE(u.recycling.declined.find("its component 4"), std::string::npos) << u.recycling.declined;
    EXPECT_EQ(u.recycling.declined.find(kStall), std::string::npos);
    const auto held = view_slots(u, *m->planned.plan);
    EXPECT_EQ(held.size(), 40u);
    for (const auto& [s, n] : held) EXPECT_EQ(n, 1u) << u.labels.slots[s];
    Model a, b;
    a.execute(*m->in.instance, std::uint32_t(m->in.instance->units.size() - 1));
    b.execute(*staged->in.instance, std::uint32_t(staged->in.instance->units.size() - 1));
    ASSERT_FALSE(a.result.empty());
    EXPECT_TRUE(a.result == b.result);
  }
}

// `timed` orders a unit by program order, which bypasses L4's recycling rule: with a declared product it is refused by
// name, typed Defect, never staged in its place.
TEST(RecycleDeclined, TimedWithADeclaredProductIsRefusedByName) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
    RWorld w(cls, Options{});
    const auto m = make(w, Shape{}, {{"timed", 1}});
    ASSERT_FALSE(m->in.instance);
    ASSERT_TRUE(m->in.refusal);
    EXPECT_EQ(m->in.refusal->kind, Refusal::Kind::Defect);
    EXPECT_NE(m->in.error.find("`timed`"), std::string::npos) << m->in.error;
    EXPECT_NE(m->in.error.find("recyclable"), std::string::npos) << m->in.error;
    // The same preset over the same graph declaring nothing is timed as before.
    Options o;
    o.declare = false;
    RWorld u(cls, o);
    EXPECT_TRUE(make(u, Shape{}, {{"timed", 1}})->in.instance);
  }
}

// ---- What is needed of a view ------------------------------------------------------------------------------------
//
// A reader that states what it reads of an input (Executable::input_region) has that rectangle handed to the input's
// producer (RecordContext::needed) where the input is a recycled product whose ids nothing reads; everything else is
// needed whole, and Unit::needed says why.

using Verdict = NeededInput::Verdict;
constexpr Region kWhole{0, 0, 64, 64};

/// Element 0 whole, element 1 with no answer, element 2 empty, every other a rectangle of its own.
std::optional<Region> of_element(std::uint32_t e) {
  if (e == 0) return kWhole;
  if (e == 1) return std::nullopt;
  if (e == 2) return Region{};
  return Region{e, 2 * e, 8, 16 + e};
}

/// The print without the lines that say what is needed.
std::string without_needed(const std::string& print) {
  std::string out;
  for (std::size_t at = 0; at < print.size();) {
    const std::size_t end = std::min(print.find('\n', at), print.size() - 1) + 1;
    if (print.compare(at, 9, "  needed ") != 0) out += print.substr(at, end - at);
    at = end;
  }
  return out;
}

/// Every pass of a unit is handed the whole of its work's raster, but those of the views the unit granted: the
/// rectangle its data names. And no granted view's slot is kept or carried.
void sites_follow_the_data(const Instance& in, const Plan& p, const Unit& u) {
  std::map<std::uint32_t, Region> granted;  // node -> its rectangle
  for (const NeededInput& x : u.needed)
    if (x.verdict == Verdict::Granted) granted[p.products[x.product].node] = x.region;
  for (const PassSite& site : u.passes) {
    if (site.kind != PassSite::Kind::Work) continue;
    const Work& w = in.works[site.work];
    const auto it = granted.find(w.node);
    EXPECT_EQ(site.needed, it != granted.end() ? it->second : (Region{0, 0, w.width, w.height})) << "node " << w.node;
  }
  // By the slots the granted views' own passes write: a slot reuse merged names its first user alone.
  std::map<std::uint32_t, std::set<std::uint32_t>> held;  // granted node -> the slots of its product
  for (std::uint32_t i = 0; i < u.passes.size(); ++i) {
    if (u.passes[i].kind != PassSite::Kind::Work || !granted.count(in.works[u.passes[i].work].node)) continue;
    for (std::uint32_t k = u.graph.passes[i].firstUse; k < u.graph.passes[i].firstUse + u.graph.passes[i].useCount; ++k) {
      const std::uint32_t s = u.graph.uses[k].slot;
      if (u.graph.uses[k].access == gpu::Access::Read || !is_view_product(u, p, s)) continue;
      held[in.works[u.passes[i].work].node].insert(s);
      EXPECT_FALSE(u.graph.slots[s].kept || u.graph.slots[s].carried) << u.labels.slots[s];
    }
  }
  EXPECT_EQ(held.size(), granted.size());
  for (const auto& [node, slots] : held) EXPECT_EQ(slots.size(), 5u) << "node " << node;
}

// Each view's record callback sees what the fold states of its element, on every pass it records: the whole for an
// element answered whole or not at all, an empty rectangle, a part. Its `region` and `chunk` stay the whole raster's,
// cut or not, on both folds; and the instance is the one with nothing stated but for the lines that say so.
TEST(RecycleNeeded, AViewsRecordSeesTheRectangleItsReaderStates) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
    for (const bool accumulate : {false, true})
      for (const bool cut : {false, true}) {
        if (cut && cls != DeviceClass::AppleTile) continue;
        SCOPED_TRACE(std::string(gpu::className(cls)) + (accumulate ? " fold.acc" : " fold") + (cut ? " cut" : ""));
        Options o, plain;
        o.accumulate = plain.accumulate = accumulate;
        o.cut = plain.cut = cut;
        if (cut) o.view_ps = plain.view_ps = 50'000;
        o.seen = std::make_shared<std::vector<Seen>>();
        std::multiset<std::pair<std::uint32_t, std::uint32_t>> asked;
        o.reads = [&asked](const SizeContext& c, std::uint32_t port, std::uint32_t e) {
          EXPECT_EQ(c.nodes[0]->kind->id, "engine.composite");
          EXPECT_EQ(c.width, 64u);
          asked.insert({port, e});
          return of_element(e);
        };
        RWorld w(cls, o), pw(cls, plain);
        std::vector<std::pair<std::string, std::uint64_t>> tuning{{"lists_per_frame", 2}};
        if (cut) tuning.push_back({"dispatch_ns", 100'000});
        const auto m = make(w, Shape{}, tuning), without = make(pw, Shape{}, tuning);
        ASSERT_TRUE(m->in.instance) << m->in.error;
        ASSERT_TRUE(without->in.instance) << without->in.error;
        const Unit& u = frame_unit(*m->in.instance);
        const Plan& p = *m->planned.plan;
        ASSERT_EQ(u.recycling.views, 8u) << u.recycling.declined;
        ASSERT_EQ(u.needed.size(), 8u);
        for (std::uint32_t e = 0; e < 8; ++e) {
          const NeededInput& x = u.needed[e];
          EXPECT_EQ(asked.count({0, e}), 1u) << "element " << e;
          EXPECT_EQ(m->in.instance->works[x.reader].node, fold_node(p, 8));
          EXPECT_EQ(x.port, 0u);
          EXPECT_EQ(x.element, e);
          EXPECT_EQ(p.products[x.product].node, p.nodes[fold_node(p, 8)].wiring[0][e].node);
          EXPECT_EQ(x.verdict, e < 2 ? Verdict::AnsweredWhole : Verdict::Granted) << e;
          EXPECT_EQ(x.region, e < 2 ? Region{} : *of_element(e)) << e;
          EXPECT_EQ(x.why, e < 2 ? "its reader answered the whole of it" : "") << e;
        }
        EXPECT_EQ(asked.size(), 8u);
        sites_follow_the_data(*m->in.instance, p, u);
        // Recorded: every view, each of its passes.
        Runner run(*w.td);
        std::string err;
        ASSERT_FALSE(run.run(*m->in.instance, m->ctx, &err).empty()) << err;
        run.release();
        std::map<std::uint32_t, std::set<std::uint32_t>> templates;
        for (const Seen& x : *o.seen) {
          templates[x.step].insert(x.tmpl);
          EXPECT_EQ(x.region, kWhole);
          EXPECT_EQ(x.needed, of_element(x.step).value_or(kWhole)) << "view " << x.step << " template " << x.tmpl;
        }
        ASSERT_EQ(templates.size(), 8u);
        for (const auto& [step, t] : templates) EXPECT_EQ(t.size(), 2u) << "view " << step;
        EXPECT_EQ(o.seen->size() > 16, cut) << o.seen->size();
        // The print: a line per input, and nothing else moved; the plan says nothing of it.
        const std::string print = m->in.instance->print();
        const std::string head = "  needed product " + std::to_string(u.needed[3].product) + " by node " +
                                 std::to_string(fold_node(p, 8)) + " port 0 element 3: ";
        EXPECT_NE(print.find(head + "8x19 at (3, 6)\n"), std::string::npos) << print;
        EXPECT_NE(print.find(" element 1: whole, answered whole: its reader answered the whole of it\n"), std::string::npos);
        EXPECT_NE(print.find(" element 2: 0x0 at (0, 0)\n"), std::string::npos);
        EXPECT_EQ(without_needed(print), without->in.instance->print());
        EXPECT_EQ(p.print(), without->planned.plan->print());
        EXPECT_EQ(p.hash(), without->planned.plan->hash());
      }
}

/// A frame whose composites state by_element(): its instance made, its data consistent with its sites and its print,
/// and otherwise the instance with nothing stated. `asked` counts the callback's calls.
struct Stated {
  std::unique_ptr<Made> made;
  std::uint32_t asked = 0;
  const Unit& unit() const { return frame_unit(*made->in.instance); }
  std::uint32_t count(Verdict v) const {
    const std::vector<NeededInput>& n = unit().needed;
    return std::uint32_t(std::count_if(n.begin(), n.end(), [v](const NeededInput& x) { return x.verdict == v; }));
  }
  bool all(Verdict v, const std::string& why) const {
    for (const NeededInput& x : unit().needed)
      if (x.verdict != v || x.why.find(why) == std::string::npos) {
        ADD_FAILURE() << "element " << x.element << ": " << name(x.verdict) << ": " << x.why;
        return false;
      }
    return !unit().needed.empty();
  }
};
struct Declining {  // the worlds are held by what is made from them
  std::unique_ptr<RWorld> w, plain;
  Stated s;
};
std::unique_ptr<Declining> stated(DeviceClass cls, Options o, const Shape& sh,
                                  const std::vector<std::pair<std::string, std::uint64_t>>& tuning,
                                  const std::function<void(InstanceContext&)>& adjust = {}) {
  auto d = std::make_unique<Declining>();
  d->plain = std::make_unique<RWorld>(cls, o);
  o.reads = [n = &d->s.asked](const SizeContext&, std::uint32_t, std::uint32_t e) { return ++*n, of_element(e); };
  d->w = std::make_unique<RWorld>(cls, o);
  d->s.made = make(*d->w, sh, tuning, adjust);
  const auto without = make(*d->plain, sh, tuning, adjust);
  EXPECT_TRUE(d->s.made->in.instance) << d->s.made->in.error;
  EXPECT_TRUE(without->in.instance) << without->in.error;
  if (!d->s.made->in.instance || !without->in.instance) return nullptr;
  const Instance& in = *d->s.made->in.instance;
  EXPECT_EQ(without_needed(in.print()), without->in.instance->print());
  EXPECT_EQ(d->s.made->planned.plan->hash(), without->planned.plan->hash());
  for (const Unit& u : in.units) {
    sites_follow_the_data(in, *d->s.made->planned.plan, u);
    for (const NeededInput& x : u.needed)
      if (x.verdict != Verdict::Granted) {
        EXPECT_EQ(x.region, Region{});
        EXPECT_NE(in.print().find(": whole, " + std::string(name(x.verdict)) + ": " + x.why + "\n"), std::string::npos);
      }
  }
  return d;
}

// Where the group is not recycled every view is needed whole, the reader is not asked, and the reason is recycling's
// own: from its checks of the products and runs, and of the emitted passes (of the order: RecycleBatches).
TEST(RecycleNeeded, AViewOfADeclinedGroupIsNeededWholeForRecyclingsReason) {
  struct Case {
    const char* name;
    std::function<void(Options&, Shape&, std::vector<std::pair<std::string, std::uint64_t>>&)> set;
    std::string why;
    bool apple = true;
  };
  const std::vector<Case> cases{
      {"a second reader", [](Options&, Shape& s, auto&) { s.extra_reader = 3; }, "has 2 readers, not one"},
      {"a reader in a run of several", [](Options&, Shape& s, auto& t) { s.posts = 2, t.push_back({"band_bytes", 1 << 14}); },
       "its reader is a stage of a run of 3 stages"},
      {"a fused reader", [](Options& o, Shape& s, auto&) { o.fuse = true, s.posts = 1; }, "its reader is in fused form 'rv.fuse'"},
      {"a copy's source", [](Options& o, Shape&, auto&) { o.copy_read = true; }, "read by a copy", false},
      {"unlike layouts", [](Options& o, Shape&, auto&) { o.store_step = 64; }, "is laid out unlike"},
  };
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
    for (const Case& c : cases) {
      if (cls == DeviceClass::AppleTile && !c.apple) continue;
      SCOPED_TRACE(std::string(gpu::className(cls)) + ": " + c.name);
      Options o;
      Shape sh;
      std::vector<std::pair<std::string, std::uint64_t>> tuning;
      c.set(o, sh, tuning);
      const auto d = stated(cls, o, sh, tuning);
      ASSERT_TRUE(d);
      EXPECT_EQ(d->s.unit().recycling.views, 0u);
      EXPECT_EQ(d->s.unit().needed.size(), 8u);
      EXPECT_TRUE(d->s.all(Verdict::NotRecycled, c.why));
      EXPECT_EQ(d->s.asked, 0u);
      // The reader is the fold itself, also inside a fused form, whose work is named by its last link.
      for (const NeededInput& x : d->s.unit().needed) {
        EXPECT_EQ(x.node, fold_node(*d->s.made->planned.plan, 8));
        EXPECT_NE(d->s.made->in.instance->print().find("  needed product " + std::to_string(x.product) + " by node " +
                                                       std::to_string(x.node) + " port 0 element "),
                  std::string::npos);
      }
      // Each view's reason is its own where it has one.
      for (const NeededInput& x : d->s.unit().needed)
        if (d->s.unit().recycling.declined.find("product " + std::to_string(x.product) + " of node") != std::string::npos)
          EXPECT_EQ(x.why.rfind("product " + std::to_string(x.product) + " of ", 0), 0u) << x.why;
    }
  // With reuse off nothing would share storage, so nothing is recycled.
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
    const auto d = stated(cls, Options{}, Shape{}, {}, [](InstanceContext& x) { x.reuse_scratch = false; });
    ASSERT_TRUE(d);
    EXPECT_TRUE(d->s.all(Verdict::NotRecycled, "reuse is off"));
    EXPECT_EQ(d->s.asked, 0u);
  }
}

// A view whose producer does not declare it recyclable (engine.view3d's default, stored) is named, never silent.
TEST(RecycleNeeded, AViewNotDeclaredRecyclableSaysSo) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
    Options o;
    o.declare = false;
    const auto d = stated(cls, o, Shape{}, {});
    ASSERT_TRUE(d);
    EXPECT_EQ(d->s.count(Verdict::NotRecyclable), 8u);
    EXPECT_TRUE(d->s.all(Verdict::NotRecyclable, "does not declare it recyclable"));
    EXPECT_EQ(d->s.asked, 0u);
    // Also where the store holds it: published, then read.
    for (const Answer a : {Answer::Publish, Answer::Read}) {
      SCOPED_TRACE(name(a));
      d->s.made->resolver->answer = a;
      const Instantiated in = instantiate(d->s.made->ctx);
      ASSERT_TRUE(in.instance) << in.error;
      std::uint32_t said = 0;
      for (const Unit& u : in.instance->units)
        for (const NeededInput& x : u.needed) said += x.verdict == Verdict::NotRecyclable;
      EXPECT_EQ(said, 8u);
      EXPECT_EQ(in.instance->print().find("produced elsewhere"), std::string::npos);
      Runner run(*d->w->td);
      std::string e;
      ASSERT_FALSE(run.run(*in.instance, d->s.made->ctx, &e).empty()) << e;
      run.release();
    }
  }
}

// A reader that states nothing leaves every view needed whole, and the instance says nothing of it.
TEST(RecycleNeeded, AReaderThatStatesNothingIsSilent) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
    Options o;
    o.seen = std::make_shared<std::vector<Seen>>();
    RWorld w(cls, o);
    const auto m = make(w, Shape{}, {});
    ASSERT_TRUE(m->in.instance) << m->in.error;
    EXPECT_EQ(frame_unit(*m->in.instance).recycling.views, 8u);
    EXPECT_TRUE(frame_unit(*m->in.instance).needed.empty());
    EXPECT_EQ(m->in.instance->print().find("needed"), std::string::npos);
    Runner run(*w.td);
    std::string e;
    ASSERT_FALSE(run.run(*m->in.instance, m->ctx, &e).empty()) << e;
    run.release();
    EXPECT_EQ(o.seen->size(), 16u);
    for (const Seen& x : *o.seen) EXPECT_EQ(x.needed, kWhole);
  }
}

// Ids are read whole and written from the same work, so the view whose ids are demanded (step 0's, under an ids root on
// the fold) is needed whole although it is recycled; the others are granted.
TEST(RecycleNeeded, AViewWhoseIdsAreDemandedIsNeededWhole) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
    SCOPED_TRACE(gpu::className(cls));
    Options o;
    o.seen = std::make_shared<std::vector<Seen>>();
    o.reads = [](const SizeContext&, std::uint32_t, std::uint32_t e) { return Region{e, 0, 8, 8}; };
    RWorld w(cls, o);
    Shape sh;
    sh.ids = true;
    const auto m = make(w, sh, {});
    ASSERT_TRUE(m->in.instance) << m->in.error;
    const Unit& u = frame_unit(*m->in.instance);
    ASSERT_EQ(u.recycling.views, 8u) << u.recycling.declined;
    ASSERT_EQ(u.needed.size(), 8u);
    for (const NeededInput& x : u.needed) {
      EXPECT_EQ(x.verdict, x.element ? Verdict::Granted : Verdict::IdsDemanded) << x.element;
      EXPECT_EQ(x.why, x.element ? "" : "its producer writes its ids too");
    }
    EXPECT_NE(m->in.instance->print().find(" element 0: whole, ids demanded: its producer writes its ids too\n"), std::string::npos);
    sites_follow_the_data(*m->in.instance, *m->planned.plan, u);
    Runner run(*w.td);
    std::string e;
    ASSERT_FALSE(run.run(*m->in.instance, m->ctx, &e).empty()) << e;
    run.release();
    for (const Seen& x : *o.seen) EXPECT_EQ(x.needed, x.step ? (Region{x.step, 0, 8, 8}) : kWhole) << x.step;
  }
}

// A view the resolver has published or read is stored for others, whatever this reader needs of it: no work of the
// fold's unit produces it, its own unit's record sees the whole, and the instance says how it is stored. The views it
// keeps beside it are a group of their own, recycled and granted. One the fold's unit hosts is stored like any other,
// though a work of that unit does produce it.
TEST(RecycleNeeded, AViewTheStoreHoldsIsNeededWhole) {
  for (const auto& [cls, own] : {std::pair{DeviceClass::VulkanCore, true}, std::pair{DeviceClass::VulkanCore, false},
                                 std::pair{DeviceClass::AppleTile, true}, std::pair{DeviceClass::AppleTile, false}}) {
    SCOPED_TRACE(std::string(gpu::className(cls)) + (own ? "" : ", hosted"));
    Options o;
    o.reads = [](const SizeContext&, std::uint32_t, std::uint32_t e) { return Region{e, 0, 8, 8}; };
    o.seen = std::make_shared<std::vector<Seen>>();
    RWorld w(cls, o);
    const auto m = make(w, Shape{}, {});
    ASSERT_TRUE(m->in.instance) << m->in.error;
    const Plan& p = *m->planned.plan;
    const std::uint32_t view3 = p.nodes[fold_node(p, 8)].wiring[0][3].node;
    ASSERT_TRUE(m->in.instance->answers[*p.nodes[view3].main].asked);
    const ir::Hash stored = m->in.instance->answers[*p.nodes[view3].main].key;
    Answer answer = Answer::Publish;
    m->resolver->by = [&](const ProductRequest& r) { return r.key == stored ? answer : Answer::Keep; };
    m->resolver->own_unit = [own = own](const ProductRequest&) { return own; };
    for (const Answer a : {Answer::Publish, Answer::Read}) {
      SCOPED_TRACE(name(a));
      answer = a;
      o.seen->clear();
      const Instantiated in = instantiate(m->ctx);
      ASSERT_TRUE(in.instance) << in.error;
      ASSERT_EQ(in.instance->units.size(), a == Answer::Publish && own ? 2u : 1u);
      const Unit& u = frame_unit(*in.instance);
      EXPECT_EQ(u.recycling.views, 7u) << u.recycling.declined;
      EXPECT_EQ(u.recycling.declined.empty(), own || a == Answer::Read) << u.recycling.declined;
      ASSERT_EQ(u.needed.size(), 8u);
      for (const NeededInput& x : u.needed) {
        EXPECT_EQ(x.verdict, x.element == 3 ? Verdict::ProducedElsewhere : Verdict::Granted) << x.element;
        if (x.element == 3) EXPECT_EQ(x.why, "it is stored shared (" + std::string(name(a)) + ")");
      }
      for (const Unit& v : in.instance->units) sites_follow_the_data(*in.instance, p, v);
      Runner run(*w.td);
      std::string e;
      ASSERT_FALSE(run.run(*in.instance, m->ctx, &e).empty()) << e;
      run.release();
      std::set<std::uint32_t> recorded;
      for (const Seen& x : *o.seen) {
        recorded.insert(x.step);
        EXPECT_EQ(x.needed, x.step == 3 ? kWhole : (Region{x.step, 0, 8, 8})) << x.step;
      }
      EXPECT_EQ(recorded.size(), a == Answer::Publish ? 8u : 7u);
    }
  }
}

// A reader of two list ports states each on its own; an element of one is never the other's.
TEST(RecycleNeeded, EachPortOfAReaderIsAskedOnItsOwn) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
    Options o;
    o.fold2 = true;
    o.reads = [](const SizeContext&, std::uint32_t port, std::uint32_t e) { return Region{port, e, 4, 4}; };
    RWorld w(cls, o);
    const auto m = make_of(w, frame2(*w.snap), 2, {});
    ASSERT_TRUE(m->in.instance) << m->in.error;
    const Unit& u = frame_unit(*m->in.instance);
    ASSERT_EQ(u.needed.size(), 3u);
    for (const NeededInput& x : u.needed) {
      EXPECT_EQ(x.verdict, Verdict::Granted);
      EXPECT_EQ(x.region, (Region{x.port, x.element, 4, 4}));
    }
    sites_follow_the_data(*m->in.instance, *m->planned.plan, u);
  }
}

// A rectangle that is not inside the view's raster is the reader's defect, refused by name; so is an empty one whose
// origin is outside, and one whose far edge wraps. One that ends on the raster's edge is inside.
TEST(RecycleNeeded, ARectangleOutsideTheRasterIsRefusedByName) {
  struct Case {
    Region region;
    const char* said;  // null: inside
  };
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
    for (const Case& c : {Case{{57, 0, 8, 64}, "8x64 at (57, 0)"}, Case{{0, 1, 64, 64}, "64x64 at (0, 1)"},
                          Case{{65, 0, 0, 0}, "0x0 at (65, 0)"}, Case{{~0u, 0, 2, 1}, "2x1 at (4294967295, 0)"},
                          Case{{56, 48, 8, 16}, nullptr}, Case{{64, 64, 0, 0}, nullptr}}) {
      Options o;
      o.reads = [r = c.region](const SizeContext&, std::uint32_t, std::uint32_t e) {
        return e == 5 ? std::optional<Region>(r) : std::nullopt;
      };
      RWorld w(cls, o);
      const auto m = make(w, Shape{}, {});
      if (!c.said) {
        ASSERT_TRUE(m->in.instance) << m->in.error;
        EXPECT_EQ(frame_unit(*m->in.instance).needed[5].region, c.region);
        continue;
      }
      SCOPED_TRACE(c.said);
      ASSERT_FALSE(m->in.instance);
      ASSERT_TRUE(m->in.refusal);
      EXPECT_EQ(m->in.refusal->kind, Refusal::Kind::Defect);
      EXPECT_EQ(m->in.refusal->node, fold_node(*m->planned.plan, 8));
      for (const std::string& part : {std::string("needed: "), std::string(c.said), std::string("element 5 of its port 0"),
                                     std::string("implementation 'rv.fold'"), std::string("not inside the 64x64 raster of product")})
        EXPECT_NE(m->in.error.find(part), std::string::npos) << part << " in: " << m->in.error;
    }
}

// A retry is a new instance and decides again. The first overflows at view 4 with the opening pick demanded, so view 0 is
// needed whole; the retry carries the pick, no work of it reads view 0's ids, and view 0 is granted like the rest. No
// view of either is kept or carried, and the first instance's decision stands.
TEST(RecycleNeeded, ARetryDecidesAgainAndCarriesNothingGranted) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
    SCOPED_TRACE(gpu::className(cls));
    Options o;
    o.judged = true;
    o.seen = std::make_shared<std::vector<Seen>>();
    o.reads = [](const SizeContext&, std::uint32_t, std::uint32_t e) { return Region{e, 0, 8, 8}; };
    RWorld w(cls, o);
    Shape sh;
    sh.ids = true;
    const auto m = make(w, sh, {{"lists_per_frame", 2}, {"stream_steps", 1}});
    ASSERT_TRUE(m->in.instance) << m->in.error;
    const Instance& first = *m->in.instance;
    const Plan& p = *m->planned.plan;
    const Unit& u = frame_unit(first);
    ASSERT_GT(u.graph.segments.size(), 1u);
    ASSERT_EQ(u.needed.size(), 8u);
    EXPECT_EQ(u.needed[0].verdict, Verdict::IdsDemanded);
    sites_follow_the_data(first, p, u);
    const std::string before = first.print();
    const JudgedSegment* at = nullptr;
    for (const JudgedSegment& j : u.judged)
      if (first.works[j.work].node == p.nodes[fold_node(p, 8)].wiring[0][4].node) at = &j;
    ASSERT_TRUE(at);
    Runner run(*w.td);
    run.before = [&](std::uint32_t, std::uint32_t seg, gpu::Recording& rec) {
      if (seg == at->segment) run.words(rec, at->readbacks[0], gpu::BumpCounterWords{64 * 64 / 16 + 100, 0, 0, 0});
    };
    std::string e;
    const std::vector<UnitOutcome> outcomes = run.run(first, m->ctx, &e);
    ASSERT_FALSE(outcomes.empty()) << e;
    ASSERT_EQ(cutoff(outcomes.back()), std::optional<std::uint32_t>(at->segment));
    const Instantiated again = retry(first, outcomes, m->ctx);
    ASSERT_TRUE(again.instance) << again.error;
    const Unit& r = frame_unit(*again.instance);
    EXPECT_EQ(r.recycling.views, 8u) << r.recycling.declined;
    ASSERT_EQ(r.needed.size(), 8u);
    for (const NeededInput& x : r.needed) {
      EXPECT_EQ(x.verdict, Verdict::Granted) << x.element << ": " << x.why;
      EXPECT_EQ(x.region, (Region{x.element, 0, 8, 8}));
    }
    sites_follow_the_data(*again.instance, p, r);
    EXPECT_EQ(first.print(), before);
    run.before = nullptr;
    o.seen->clear();
    ASSERT_FALSE(run.run(*again.instance, m->ctx, &e).empty()) << e;
    run.release();
    EXPECT_EQ(o.seen->size(), 16u);
    for (const Seen& x : *o.seen) EXPECT_EQ(x.needed, (Region{x.step, 0, 8, 8})) << x.step;
  }
}

// The per-lifetime fill (InstanceContext::lifetime_fill) under a grant, structurally (graph-check's needed arm holds its
// bytes): every slot of a recycled view, textures too, is filled before the first Write of each view's lifetime, before
// a cut Write's first chunk and between no two of them; the integer texture with 0, every other with a finite value of
// its own per lifetime and per fill; a texture by a clear, for which its slot alone gains the target usage. Off, there
// is none and no slot gains it.
TEST(RecycleNeeded, TheFillReachesEveryLifetimeOfEverySlotOfAView) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
    for (const bool cut : {false, true})
      for (const bool state : {false, true}) {
        std::map<std::uint32_t, std::set<std::uint32_t>> values;  // per component: every value a fill gave it
        for (const std::uint32_t fill : {0u, 1u, 2u}) {
          SCOPED_TRACE(std::string(gpu::className(cls)) + (cut ? " cut" : "") + (state ? " granted" : " nothing stated") +
                       " fill " + std::to_string(fill));
          Options o;
          o.cut = cut;
          if (cut) o.view_ps = 50'000;
          if (state) o.reads = [](const SizeContext&, std::uint32_t, std::uint32_t e) { return of_element(e); };
          RWorld w(cls, o);
          std::vector<std::pair<std::string, std::uint64_t>> tuning{{"lists_per_frame", 2}};
          if (cut) tuning.push_back({"dispatch_ns", 100'000});
          const auto m = make(w, Shape{}, tuning, [fill](InstanceContext& x) { x.lifetime_fill = fill; });
          ASSERT_TRUE(m->in.instance) << m->in.error;
          const Instance& in = *m->in.instance;
          const Unit& u = frame_unit(in);
          const Plan& p = *m->planned.plan;
          ASSERT_EQ(u.recycling.views, 8u) << u.recycling.declined;
          sites_follow_the_data(in, p, u);
          const auto held = view_slots(u, p);
          ASSERT_EQ(held.size(), 5u);
          for (const auto& [s, n] : held) {
            SCOPED_TRACE(u.labels.slots[s]);
            const gpu::SlotDecl& d = u.graph.slots[s];
            const std::uint32_t c = u.slots[s].component;
            const bool texture = d.kind == gpu::SlotKind::Texture;
            EXPECT_EQ(texture, c != 4);
            EXPECT_EQ((d.texture.usage & gpu::kTexColorTarget) != 0, texture && fill);
            // The slot's uses in order: a fill, then its view's own passes, then the fold's reads, eight times.
            std::uint32_t views = 0;
            bool filled = false;
            for (std::uint32_t i = 0; i < u.passes.size(); ++i)
              for (std::uint32_t k = u.graph.passes[i].firstUse; k < u.graph.passes[i].firstUse + u.graph.passes[i].useCount; ++k) {
                if (u.graph.uses[k].slot != s) continue;
                const PassSite& site = u.passes[i];
                if (site.kind == PassSite::Kind::LifetimeFill) {
                  EXPECT_FALSE(filled) << "two fills before one lifetime, at pass " << i;
                  filled = true;
                  ASSERT_LT(views, 8u);
                  EXPECT_EQ(u.graph.passes[i].useCount, 1u);
                  EXPECT_EQ(u.graph.passes[i].kind, texture ? gpu::PassKind::Render : gpu::PassKind::Fill);
                  EXPECT_EQ(u.graph.uses[k].access, W);
                  EXPECT_EQ(u.graph.uses[k].stages, std::uint32_t(texture ? gpu::kStageColorTarget : gpu::kStageCopy));
                  float v = 0;
                  std::memcpy(&v, &site.pattern, 4);
                  if (c == 2) EXPECT_EQ(site.pattern, 0u) << "an integer texture's fill is an index a kernel may follow";
                  else if (texture) EXPECT_TRUE(v >= 1024 && v < 2048) << v;
                  else EXPECT_EQ(site.pattern, lifetime_fill_pattern(fill, views));
                  if (c != 2) EXPECT_TRUE(values[c].insert(site.pattern).second) << "a value given twice: " << site.pattern;
                  continue;
                }
                ASSERT_EQ(site.kind, PassSite::Kind::Work);
                const Work& work = in.works[site.work];
                const bool first = work.implementation == "rv.view" && work.fragment->passes[site.tmpl].name == "render" &&
                                   site.chunk.index == 0;
                EXPECT_EQ(filled, fill && first) << u.labels.passes[i] << ": filled just before it, or not where it begins "
                                                    "a lifetime";
                filled = false;
                if (!first) continue;
                EXPECT_EQ(u.graph.uses[k].access, W);
                EXPECT_EQ(work.node, p.nodes[fold_node(p, 8)].wiring[0][views].node);
                ++views;
              }
            EXPECT_EQ(views, 8u);
            EXPECT_FALSE(filled);
          }
          if (!fill)
            for (const PassSite& x : u.passes) EXPECT_NE(x.kind, PassSite::Kind::LifetimeFill);
          EXPECT_EQ(gpu::validate(u.graph, u.labels), "");
          EXPECT_EQ(check_unit(u, cls), "");
          const gpu::Reservation need = w.td->device().need(u.graph);
          EXPECT_EQ(u.reservation.textures, need.textures);
          EXPECT_EQ(u.reservation.scratch, need.scratch);
          Runner run(*w.td);
          std::string e;
          const std::vector<UnitOutcome> out = run.run(in, m->ctx, &e);
          ASSERT_FALSE(out.empty()) << e;
          for (const UnitOutcome& x : out) EXPECT_FALSE(cutoff(x));
          run.release();
        }
      }
}

// A granted view alone in its slots (one step: no lifetime before it, none after) is filled all the same, since what it
// leaves unwritten is whatever the memory held; of a view needed whole, alone in its slots, only the textures (every
// frame-local texture is: nothing else fills one), and not its byte component, which the layer's poison reaches.
TEST(RecycleNeeded, TheFillReachesAGrantedViewWithOneLifetime) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
    for (const bool part : {false, true}) {
      SCOPED_TRACE(std::string(gpu::className(cls)) + (part ? " granted" : " needed whole"));
      Options o;
      o.reads = [part](const SizeContext&, std::uint32_t, std::uint32_t) { return part ? Region{1, 2, 8, 8} : kWhole; };
      RWorld w(cls, o);
      Shape sh;
      sh.steps = 1;
      const auto m = make(w, sh, {}, [](InstanceContext& x) { x.lifetime_fill = 1; });
      ASSERT_TRUE(m->in.instance) << m->in.error;
      const Unit& u = frame_unit(*m->in.instance);
      ASSERT_EQ(u.needed.size(), 1u);
      EXPECT_EQ(u.needed[0].verdict, part ? Verdict::Granted : Verdict::AnsweredWhole) << u.needed[0].why;
      std::set<std::uint32_t> filled;
      for (std::uint32_t i = 0; i < u.passes.size(); ++i)
        if (u.passes[i].kind == PassSite::Kind::LifetimeFill) {
          const std::uint32_t s = u.graph.uses[u.graph.passes[i].firstUse].slot;
          if (is_view_product(u, *m->planned.plan, s)) EXPECT_TRUE(filled.insert(u.slots[s].component).second);
          else EXPECT_TRUE(textures_to_fill(u).contains(s)) << u.labels.slots[s];
        }
      EXPECT_EQ(filled, part ? (std::set<std::uint32_t>{0, 1, 2, 3, 4}) : (std::set<std::uint32_t>{0, 1, 2, 3}));
      Runner run(*w.td);
      std::string e;
      ASSERT_FALSE(run.run(*m->in.instance, m->ctx, &e).empty()) << e;
      run.release();
    }
}

// What a texture is cleared to: 0 for the integer format; else finite, exact in the format, and different for every
// lifetime and every fill over the ranges its declaration names.
TEST(RecycleNeeded, AFillsTexelIsSafeInAnIntegerAndDistinctInTheRest) {
  using F = gpu::Format;
  for (const F f : {F::R8Unorm, F::RG8Unorm, F::RGBA8Unorm, F::BGRA8Unorm, F::R16Unorm, F::RG16Unorm, F::R16Float,
                    F::RG16Float, F::RGBA16Float, F::R32Uint, F::R32Float, F::RG32Float, F::RGBA32Float, F::Depth32Float}) {
    const bool wide = f == F::R16Float || f == F::RG16Float || f == F::RGBA16Float || f == F::R32Float || f == F::RG32Float ||
                      f == F::RGBA32Float;
    std::set<float> seen;
    std::size_t n = 0;
    for (std::uint32_t fill = 1; fill < (wide ? 16u : 4u); ++fill)
      for (std::uint32_t k = 0; k < 64; ++k) {
        const float v = lifetime_fill_texel(fill, k, f);
        if (f == F::R32Uint) {
          EXPECT_EQ(v, 0.0f);
          continue;
        }
        EXPECT_TRUE(wide ? v >= 1024 && v < 2048 && v == float(int(v)) : v > 0 && v <= 1) << int(f) << ": " << v;
        seen.insert(v);
        ++n;
      }
    EXPECT_EQ(seen.size(), n) << "format " << int(f);
  }
}

/// Everything a unit records, beside its print: each slot's declaration (a texture's usage, which no print shows), each
/// use, pass, list and segment, what each pass is handed, and the reservation.
std::string recorded(const Unit& u) {
  std::string o;
  const auto put = [&](std::initializer_list<std::uint64_t> v) {
    for (std::uint64_t x : v) o += std::to_string(x) + " ";
    o += "\n";
  };
  for (const gpu::SlotDecl& d : u.graph.slots)
    put({std::uint64_t(d.own), std::uint64_t(d.kind), std::uint64_t(d.memory), d.key, d.carried, d.kept, d.produced, d.bytes,
         std::uint64_t(d.texture.format), d.texture.width, d.texture.height, d.texture.layers, d.texture.levels,
         d.texture.samples, d.texture.usage});
  for (const gpu::UseDecl& x : u.graph.uses) put({x.slot, std::uint64_t(x.access), x.stages});
  for (const gpu::PassDecl& x : u.graph.passes) put({std::uint64_t(x.kind), x.firstUse, x.useCount, x.flags});
  for (const gpu::ListDecl& x : u.graph.lists) put({x.firstPass, x.passCount});
  for (const gpu::SegmentDecl& x : u.graph.segments) put({x.firstList, x.listCount});
  for (const PassSite& x : u.passes)
    put({std::uint64_t(x.kind), x.work, x.tmpl, x.repetition, x.count, x.region.x, x.region.y, x.region.width,
         x.region.height, x.chunk.begin, x.chunk.end, x.chunk.index, x.chunk.count, x.needed.x, x.needed.y, x.needed.width,
         x.needed.height, x.pattern});
  put({u.reservation.scratch, u.reservation.stream, u.reservation.readback, u.reservation.textures});
  return o;
}

/// The plan's hash, and the hashes of the instance's print and of what its frame unit records (`recorded`), of frames
/// whose fold states what it reads, with the per-lifetime fill off (InstanceContext::lifetime_fill). Pinned at
/// 25e7b850f, before the fill reached a texture or a granted view. The instance of "reverse" was pinned again when a
/// group that is one batch came to be recycled for a grant (Recycling): its print says so and what is granted, and the
/// granted views' passes are handed their rectangles; its order, slots and reservation did not move.
// Re-pinned when engine.view3d gained its list of surfaces, and when `abreast_bytes` joined the tuning that a plan prints:
// the plans' hashes, not the instances', moved.
TEST(RecycleNeeded, WithTheFillOffInstancesWithAGrantArePinned) {
  struct Case {
    std::string name;
    std::function<void(Options&, Shape&)> set;
    std::vector<std::pair<std::string, std::uint64_t>> tuning;
  };
  const std::vector<Case> cases{
      {"granted", [](Options&, Shape&) {}, {}},
      {"granted lists", [](Options&, Shape&) {}, {{"lists_per_frame", 4}, {"stream_steps", 1}}},
      {"acc ids", [](Options& o, Shape& s) { o.accumulate = true, s.ids = true; }, {}},
      {"judged ids", [](Options& o, Shape& s) { o.judged = true, s.ids = true; }, {{"lists_per_frame", 2}}},
      {"cut", [](Options& o, Shape&) { o.cut = true, o.view_ps = 50'000; }, {{"dispatch_ns", 100'000}}},
      {"undeclared", [](Options& o, Shape&) { o.declare = false; }, {}},
      {"reverse", [](Options& o, Shape&) { o.reverse = true; }, {}},
      {"nothing stated", [](Options& o, Shape&) { o.reads = nullptr; }, {}},
  };
  std::vector<std::string> got;
  for (const Case& c : cases)
    for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
      Options o;
      o.reads = [](const SizeContext&, std::uint32_t, std::uint32_t e) { return of_element(e); };
      Shape sh;
      c.set(o, sh);
      RWorld w(cls, o);
      const auto m = make(w, sh, c.tuning);
      ASSERT_TRUE(m->in.instance) << m->in.error;
      got.push_back(c.name + " " + gpu::className(cls) + " " + m->planned.plan->hash().hex().substr(0, 16) + " " +
                    short_hash(m->in.instance->print()) + " " + short_hash(recorded(frame_unit(*m->in.instance))));
    }
  const std::vector<std::string> pinned{
      "granted vulkan_core 325339339d375d8d 1979e3e30f91f704 064a35210ffced36",
      "granted apple_tile 6f5e3291b2b37a3e 1979e3e30f91f704 064a35210ffced36",
      "granted lists vulkan_core a8c2162f115a0c3d d1550f35a1dd8972 4c7d81cbd3b3185a",
      "granted lists apple_tile d7f3c6f8f4a91401 d1550f35a1dd8972 4c7d81cbd3b3185a",
      "acc ids vulkan_core 196ce753e1bf7662 5dc0ff21d3d5861d 3a7e1597bf1d01b7",
      "acc ids apple_tile c9a53d9bb0cc4843 5dc0ff21d3d5861d 3a7e1597bf1d01b7",
      "judged ids vulkan_core 186e8c6f9c3a4564 b713594fe74548bf 4558f9d0c308e1da",
      "judged ids apple_tile 2b24703c64b3099b b713594fe74548bf 4558f9d0c308e1da",
      "cut vulkan_core 53eae53205c72e0a 908fa813fdda4246 c4b57063eed7e9d7",
      "cut apple_tile 1b01ce8a68d81aa3 908fa813fdda4246 c4b57063eed7e9d7",
      "undeclared vulkan_core 72ad489395ef15ad 335fd0e8d8291fc5 653e1a160d35f1e3",
      "undeclared apple_tile b009ce42692a3f84 335fd0e8d8291fc5 653e1a160d35f1e3",
      "reverse vulkan_core 7cf32f1edde86097 479402091606bdbf ddb871a9f916d164",
      "reverse apple_tile 4dadb4b19f8f7851 479402091606bdbf ddb871a9f916d164",
      "nothing stated vulkan_core 325339339d375d8d 0b02309d4b04e59e 45df77e15194594f",
      "nothing stated apple_tile 6f5e3291b2b37a3e 0b02309d4b04e59e 45df77e15194594f",
  };
  EXPECT_EQ(got, pinned);
}

// ---- Several views a pass (Recycling, batches) -----------------------------------------------------------------------
//
// A fold whose passes read several views each takes its group in batches: storage is shared from batch to batch, and what
// its reader states is granted inside one.

/// A rectangle of its own for every element, none of them the whole.
std::optional<Region> part_of(const SizeContext&, std::uint32_t, std::uint32_t e) { return Region{e, 2 * e, 8, 16 + e}; }
std::optional<Region> whole_of(const SizeContext&, std::uint32_t, std::uint32_t) { return kWhole; }

// Batches of 1, 2, 3 (the last one shorter), 4 and 8 of 8 views, the 8 with what is read stated: the group is recycled,
// each step of the fold finds its own views' work the last to have written their slots, a batch's storage serves all the
// views, and the bytes are the staged order's. Banded and whole, on 1 and 4 lists, with stream_steps 0 and 1; and on
// apple_tile under a bound that cuts the fold into bands and the view into chunks.
TEST(RecycleBatches, EveryBatchEqualsTheStagedOrderExactly) {
  std::uint32_t cells = 0;
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
    for (std::uint32_t batch : {1u, 2u, 3u, 4u, 8u})
      for (bool banded : {false, true})
        for (std::uint32_t lists : {1u, 4u})
          for (bool stream : {false, true})
            for (std::uint64_t ns : cls == DeviceClass::AppleTile ? std::vector<std::uint64_t>{100'000, 8'000'000} : std::vector<std::uint64_t>{0})
              for (bool stated : {false, true}) {
                if (batch == 8 && !stated) continue;
                Cell c{cls, 8, banded, lists, stream, false, ns, ns == 100'000};
                c.batch = batch;
                SCOPED_TRACE(c.name() + (stated ? " stated" : ""));
                const Compared r = compare(c, {}, stated ? Reads(part_of) : Reads());
                EXPECT_TRUE(r.applied && r.equal);
                ++cells;
              }
  EXPECT_EQ(cells, 216u);
}

// The reservation holds the largest batch: the staged one's less the rest of the eight y10.v1 sets. The print says how
// the group went, and only where a batch holds several.
TEST(RecycleBatches, TheReservationHoldsTheLargestBatch) {
  struct Case {
    std::uint32_t batch;
    const char* sizes;
  };
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
    for (const Case c : {Case{1, nullptr}, Case{2, "2, 2, 2, 2"}, Case{3, "3, 3, 2"}, Case{4, "4, 4"}, Case{8, "8"}}) {
      SCOPED_TRACE(std::string(gpu::className(cls)) + " batch " + std::to_string(c.batch));
      Options o, so;
      o.batch = so.batch = c.batch;
      o.reads = so.reads = part_of;
      so.declare = false;
      RWorld w(cls, o), sw(cls, so);
      const auto m = make(w, Shape{}, {}), staged = make(sw, Shape{}, {});
      ASSERT_TRUE(m->in.instance) << m->in.error;
      ASSERT_TRUE(staged->in.instance) << staged->in.error;
      const Unit& u = frame_unit(*m->in.instance);
      const Unit& su = frame_unit(*staged->in.instance);
      const Plan& sp = *staged->planned.plan;
      EXPECT_EQ(u.recycling.views, 8u) << u.recycling.declined;
      EXPECT_EQ(u.recycling.groups, 1u);
      EXPECT_EQ(u.recycling.largest, c.batch);
      const gpu::Reservation y = one_y10(sw, su, sp, sp.nodes[fold_node(sp, 8)].wiring[0][0].node);
      EXPECT_EQ(u.reservation.textures, su.reservation.textures - (8 - c.batch) * y.textures);
      EXPECT_EQ(u.reservation.scratch, su.reservation.scratch - (8 - c.batch) * y.scratch);
      const std::string print = m->in.instance->print();
      if (c.sizes) EXPECT_NE(print.find("  recycle batches: a group of 8 read by "), std::string::npos) << print;
      if (c.sizes) EXPECT_NE(u.recycling.batches.find(std::string(" in batches of ") + c.sizes + ": product "), std::string::npos) << u.recycling.batches;
      else EXPECT_EQ(print.find("recycle batches"), std::string::npos);
      if (c.sizes) EXPECT_NE(u.recycling.batches.find(": its use by "), std::string::npos) << u.recycling.batches;
      EXPECT_EQ(u.recycling.batches.empty(), !c.sizes);
    }
}

// The batches follow what the passes wait on, not how many views each reads: a pass that reads views 0 and 2 holds view
// 1 with them, though the pass that read view 1 waited on neither.
TEST(RecycleBatches, ABatchHoldsEveryViewBetweenTwoReadTogether) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
    SCOPED_TRACE(gpu::className(cls));
    Options o, so;
    o.order = so.order = {{1}, {0, 2}, {3}, {4, 5}, {6}, {7}};
    so.declare = false;
    RWorld w(cls, o), sw(cls, so);
    const auto m = make(w, Shape{}, {}), staged = make(sw, Shape{}, {});
    ASSERT_TRUE(m->in.instance) << m->in.error;
    ASSERT_TRUE(staged->in.instance) << staged->in.error;
    const Unit& u = frame_unit(*m->in.instance);
    const Plan& p = *m->planned.plan;
    EXPECT_EQ(u.recycling.views, 8u) << u.recycling.declined;
    EXPECT_NE(u.recycling.batches.find(" in batches of 3, 1, 2, 1, 1: product " +
                                       std::to_string(*p.nodes[p.nodes[fold_node(p, 8)].wiring[0][0].node].main) + " of "),
              std::string::npos)
        << u.recycling.batches;
    EXPECT_EQ(view_slots(u, p).size(), 15u);
    EXPECT_EQ(gpu::validate(u.graph, u.labels), "");
    Model a, b;
    a.execute(*m->in.instance, std::uint32_t(m->in.instance->units.size() - 1));
    b.execute(*staged->in.instance, std::uint32_t(staged->in.instance->units.size() - 1));
    ASSERT_FALSE(a.result.empty());
    EXPECT_TRUE(a.result == b.result);
  }
}

// What a fold states is granted whatever its batches: a batch of 8 grants each view what batches of one do, a last batch
// shorter than the rest included, and each view's record sees it.
TEST(RecycleBatches, EveryBatchGrantsWhatBatchesOfOneDo) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
    std::vector<std::tuple<std::uint32_t, Verdict, Region, std::string>> one;
    for (std::uint32_t batch : {1u, 2u, 3u, 4u, 8u}) {
      SCOPED_TRACE(std::string(gpu::className(cls)) + " batch " + std::to_string(batch));
      Options o;
      o.batch = batch;
      o.seen = std::make_shared<std::vector<Seen>>();
      std::multiset<std::uint32_t> asked;
      o.reads = [&asked](const SizeContext&, std::uint32_t, std::uint32_t e) { return asked.insert(e), of_element(e); };
      RWorld w(cls, o);
      const auto m = make(w, Shape{}, {{"lists_per_frame", 2}});
      ASSERT_TRUE(m->in.instance) << m->in.error;
      const Unit& u = frame_unit(*m->in.instance);
      EXPECT_EQ(u.recycling.views, 8u) << u.recycling.declined;
      EXPECT_EQ(asked, (std::multiset<std::uint32_t>{0, 1, 2, 3, 4, 5, 6, 7})) << "each input is asked for once";
      std::vector<std::tuple<std::uint32_t, Verdict, Region, std::string>> got;
      for (const NeededInput& x : u.needed) got.push_back({x.element, x.verdict, x.region, x.why});
      if (batch == 1) one = got;
      EXPECT_EQ(got.size(), 8u);
      EXPECT_TRUE(got == one);
      for (const NeededInput& x : u.needed) EXPECT_EQ(x.verdict, x.element < 2 ? Verdict::AnsweredWhole : Verdict::Granted);
      sites_follow_the_data(*m->in.instance, *m->planned.plan, u);
      Runner run(*w.td);
      std::string e;
      ASSERT_FALSE(run.run(*m->in.instance, m->ctx, &e).empty()) << e;
      run.release();
      EXPECT_EQ(o.seen->size(), 16u);
      for (const Seen& x : *o.seen) EXPECT_EQ(x.needed, of_element(x.step).value_or(kWhole)) << x.step;
    }
  }
}

// A group that is one batch of several views shares no storage and could keep nothing for a retry, so it is recycled only
// for a grant. A fold of all 8 views, one that reads them in reverse, and one whose first pass writes a table of them
// are each one batch, named by the use that holds it together: recycled where a rectangle smaller than the whole is
// stated of one view, and staged as before where nothing is, where every view is answered whole, and where the only
// smaller one is of a view whose ids are demanded, which is needed whole and not asked for.
TEST(RecycleBatches, OneBatchIsRecycledOnlyForAGrant) {
  struct Case {
    std::string name;
    std::function<void(Options&)> set;
    std::string by;  // the pass that waits
  };
  const std::vector<Case> cases{{"batch 8", [](Options& o) { o.batch = 8; }, "fold.0"},
                                {"reverse", [](Options& o) { o.reverse = true; }, "fold."},
                                {"a table", [](Options& o) { o.table = true; }, "table"},
                                {"a table, batch 4", [](Options& o) { o.table = true, o.batch = 4; }, "table"}};
  struct Stating {
    const char* name;
    Reads reads;
    bool ids, recycled;
  };
  const std::vector<Stating> statings{
      {"nothing stated", {}, false, false},
      {"all whole", whole_of, false, false},
      {"none answered", [](const SizeContext&, std::uint32_t, std::uint32_t) { return std::optional<Region>(); }, false, false},
      {"one part", [](const SizeContext&, std::uint32_t, std::uint32_t e) { return e == 5 ? Region{0, 0, 64, 63} : kWhole; }, false, true},
      {"a part of view 0 with ids demanded",
       [](const SizeContext&, std::uint32_t, std::uint32_t e) {
         EXPECT_NE(e, 0u) << "asked of a view whose ids are demanded";
         return e ? kWhole : Region{1, 1, 8, 8};
       }, true, false},
  };
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
    for (const Case& c : cases)
      for (const Stating& st : statings) {
        SCOPED_TRACE(std::string(gpu::className(cls)) + ": " + c.name + ", " + st.name);
        Options o;
        c.set(o);
        o.reads = st.reads;
        Options so = o, silent = o;
        so.declare = false;
        silent.reads = {};
        RWorld w(cls, o), sw(cls, so), qw(cls, silent);
        Shape sh;
        sh.ids = st.ids;
        const std::vector<std::pair<std::string, std::uint64_t>> tuning{{"lists_per_frame", 2}};
        const auto m = make(w, sh, tuning), staged = make(sw, sh, tuning), quiet = make(qw, sh, tuning);
        ASSERT_TRUE(m->in.instance) << m->in.error;
        ASSERT_TRUE(staged->in.instance) << staged->in.error;
        ASSERT_TRUE(quiet->in.instance) << quiet->in.error;
        const Unit& u = frame_unit(*m->in.instance);
        EXPECT_EQ(view_slots(u, *m->planned.plan).size(), 40u);
        const std::string& said = st.recycled ? u.recycling.batches : u.recycling.declined;
        EXPECT_EQ(u.recycling.declined.find(kStall), std::string::npos);
        EXPECT_NE(said.find(c.by), std::string::npos) << said;
        EXPECT_NE(said.find(" waits on the work of product "), std::string::npos) << said;
        if (st.recycled) {
          EXPECT_EQ(u.recycling.views, 8u) << u.recycling.declined;
          EXPECT_EQ(u.recycling.largest, 8u);
          EXPECT_NE(said.find(" in batches of 8: "), std::string::npos) << said;
          EXPECT_EQ(u.recycling.declined, "");
          for (const NeededInput& x : u.needed) EXPECT_EQ(x.verdict, x.element == 5 ? Verdict::Granted : Verdict::AnsweredWhole);
        } else {
          EXPECT_EQ(u.recycling.views, 0u);
          EXPECT_EQ(u.recycling.batches, "");
          // As where nothing is stated, but for the lines that say what is needed.
          EXPECT_EQ(without_needed(m->in.instance->print()), quiet->in.instance->print());
          for (const NeededInput& x : u.needed) {
            EXPECT_EQ(x.verdict, Verdict::NotRecycled);
            EXPECT_NE(x.why.find("waits on the work of product"), std::string::npos) << x.why;
          }
        }
        EXPECT_EQ(u.needed.size(), st.reads ? 8u : 0u);
        sites_follow_the_data(*m->in.instance, *m->planned.plan, u);
        EXPECT_EQ(gpu::validate(u.graph, u.labels), "");
        Model a, b;
        a.execute(*m->in.instance, std::uint32_t(m->in.instance->units.size() - 1));
        b.execute(*staged->in.instance, std::uint32_t(staged->in.instance->units.size() - 1));
        ASSERT_FALSE(a.result.empty());
        EXPECT_TRUE(a.result == b.result);
      }
}

// A rectangle outside the raster is refused by name where the group is one batch too, though it is asked for earlier;
// also where a fused form states it, by the fold it stands in for, whose input it is.
TEST(RecycleBatches, ARectangleOutsideTheRasterIsRefusedInOneBatchToo) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
    for (const bool fuse : {false, true}) {
      Options o;
      o.batch = 8;
      o.fuse = fuse;
      o.reads = o.fuse_reads = [](const SizeContext&, std::uint32_t, std::uint32_t e) { return e == 5 ? Region{57, 0, 8, 64} : kWhole; };
      RWorld w(cls, o);
      Shape sh;
      sh.posts = fuse;
      const auto m = make(w, sh, {});
      ASSERT_FALSE(m->in.instance);
      ASSERT_TRUE(m->in.refusal);
      EXPECT_EQ(m->in.refusal->kind, Refusal::Kind::Defect);
      EXPECT_EQ(m->in.refusal->node, fold_node(*m->planned.plan, 8));
      EXPECT_NE(m->in.error.find(fuse ? "implementation 'rv.fuse'" : "implementation 'rv.fold'"), std::string::npos) << m->in.error;
      EXPECT_NE(m->in.error.find("8x64 at (57, 0) of element 5 of its port 0"), std::string::npos) << m->in.error;
    }
}

// An overflow at each step, over each batch: nothing of a recycled view is kept or carried, whatever its batch, and the
// replay's bytes are the first fit's.
TEST(RecycleBatches, AnOverflowAtEachStepReplaysToTheFirstFitBytes) {
  struct Variant {
    DeviceClass cls;
    bool banded, stream;
    std::uint64_t ns;
    bool cut;
  };
  for (const Variant v : {Variant{DeviceClass::VulkanCore, false, false, 0, false}, Variant{DeviceClass::AppleTile, true, true, 100'000, true}})
    for (std::uint32_t batch : {2u, 3u, 4u, 8u})
      for (std::uint32_t k = 0; k < 8; ++k) {
        SCOPED_TRACE(std::string(gpu::className(v.cls)) + " batch " + std::to_string(batch) + ": overflow at step " + std::to_string(k));
        const Replayed r = replay(v.cls, 8, k, v.banded, v.stream, v.ns, v.cut, false, -1, batch, part_of);
        ASSERT_TRUE(r.ok);
        EXPECT_EQ(r.views, 8u) << r.declined;
        EXPECT_EQ(r.kept_views, 0u) << "a recycled view's slot is kept";
        EXPECT_EQ(r.carried_views, 0u) << "a recycled view is carried into the replay";
        ASSERT_FALSE(r.fit.empty());
        EXPECT_TRUE(r.replayed == r.fit) << "the replay's bytes differ from the first fit's";
        EXPECT_EQ(std::count(r.counts.begin(), r.counts.end(), 8u), std::ptrdiff_t(r.counts.size()))
            << "a pixel folded a step twice, or missed one";
      }
}

// One batch whose reader answers whole for every view stays as it is where nothing is stated: its views are kept, and a
// retry carries those drawn before the overflow.
TEST(RecycleBatches, OneBatchWithNothingToGrantCarriesItsViewsOnARetry) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
    std::uint32_t carried = 0;
    for (std::uint32_t k = 0; k < 8; ++k) {
      SCOPED_TRACE(std::string(gpu::className(cls)) + ": overflow at step " + std::to_string(k));
      const Replayed quiet = replay(cls, 8, k, false, false, 0, false, false, -1, 8, {}, false);
      const Replayed whole = replay(cls, 8, k, false, false, 0, false, false, -1, 8, whole_of, false);
      ASSERT_TRUE(quiet.ok && whole.ok);
      EXPECT_EQ(whole.views, 0u);
      EXPECT_GT(whole.kept_views, 0u);
      EXPECT_EQ(whole.kept_views, quiet.kept_views);
      EXPECT_EQ(whole.carried_views, quiet.carried_views);
      EXPECT_TRUE(whole.replayed == whole.fit);
      carried += whole.carried_views;
    }
    EXPECT_GT(carried, 0u) << "no retry carried a view";
  }
}

/// A frame of rv.fold2 under Options::cross: its three ports' views, `n` of each.
Graph frame_cross(const RegistrySnapshot& r, const std::array<std::uint32_t, 3>& n) {
  const auto section = [](const std::string& s) {
    return ir::blake3({reinterpret_cast<const std::uint8_t*>(s.data()), s.size()});
  };
  GraphBuilder b(r);
  std::vector<std::vector<Input>> in(3);
  for (std::uint32_t p = 0; p < 3; ++p)
    for (std::uint32_t k = 0; k < n[p]; ++k)
      in[p].push_back(Input::of(b.add("engine.view3d", {Value::of(section("view")), Value::of(section("scene" + std::to_string(p))), Value::u32(k)}, {{}})));
  const NodeRef fold = b.add("rv.fold2", {Value::f32s(std::array<float, 3>{0, 0, 0}), Value::f32s(std::array<float, 2>{64, 64}), Value::u32(0)}, in);
  b.picture(fold);
  b.root(RootKind::Output, b.add("engine.out.rgba8", {}, {{Input::of(fold)}}));
  return built(b.build());
}

// Two groups of one reader whose batches wait on each other, so no order keeps the rule for both: the one that holds
// several views at a time gives way, and the other keeps its recycling and its grants, as when the first could not be
// recycled at all. Two that go a view at a time both decline. Beside them a group read in one pass gates nothing, and
// keeps its grant; and a rectangle it states outside the raster is refused, whatever the others do.
TEST(RecycleBatches, GroupsThatWaitOnEachOtherGiveWayByName) {
  struct Case {
    const char* name;
    std::vector<std::vector<std::pair<std::uint32_t, std::uint32_t>>> passes;
    std::array<std::uint32_t, 3> views;
    std::uint32_t recycled, groups;
    std::set<std::uint32_t> ports;  // those granted
  };
  const std::vector<Case> cases{
      {"a batch of two against one at a time", {{{0, 0}, {1, 2}}, {{0, 1}, {1, 0}, {1, 1}}, {{2, 0}, {2, 1}}}, {2, 3, 2}, 4, 2, {0, 2}},
      {"one at a time against one at a time", {{{0, 0}, {1, 1}}, {{0, 1}, {1, 0}}, {{2, 0}, {2, 1}}}, {2, 2, 2}, 2, 1, {2}},
  };
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
    for (const Case& c : cases)
      for (const bool outside : {false, true}) {
        SCOPED_TRACE(std::string(gpu::className(cls)) + ": " + c.name + (outside ? ", a rectangle outside" : ""));
        Options o;
        o.fold2 = true;
        o.cross = c.passes;
        o.reads = [outside](const SizeContext&, std::uint32_t port, std::uint32_t e) {
          return outside && port == 2 && e ? Region{57, 0, 8, 64} : Region{port, e, 4, 4};
        };
        Options so = o;
        so.declare = false;
        RWorld w(cls, o), sw(cls, so);
        const auto m = make_of(w, frame_cross(*w.snap, c.views), 3, {}), staged = make_of(sw, frame_cross(*sw.snap, c.views), 3, {});
        ASSERT_TRUE(staged->in.instance) << staged->in.error;
        if (outside) {
          ASSERT_FALSE(m->in.instance);
          EXPECT_NE(m->in.error.find("8x64 at (57, 0) of element 1 of its port 2"), std::string::npos) << m->in.error;
          continue;
        }
        ASSERT_TRUE(m->in.instance) << m->in.error;
        const Unit& u = frame_unit(*m->in.instance);
        EXPECT_EQ(u.recycling.views, c.recycled) << u.recycling.declined;
        EXPECT_EQ(u.recycling.groups, c.groups);
        EXPECT_NE(u.recycling.declined.find(kStall), std::string::npos) << u.recycling.declined;
        std::set<std::pair<std::uint32_t, std::uint32_t>> said;
        for (const NeededInput& x : u.needed) {
          EXPECT_TRUE(said.insert({x.port, x.element}).second);
          EXPECT_LT(x.element, c.views[x.port]);
          EXPECT_EQ(x.region, c.ports.count(x.port) ? (Region{x.port, x.element, 4, 4}) : Region{});
          EXPECT_EQ(x.verdict, c.ports.count(x.port) ? Verdict::Granted : Verdict::NotRecycled) << x.port << ":" << x.element;
          if (!c.ports.count(x.port)) EXPECT_EQ(x.why, kStall);
        }
        EXPECT_EQ(said.size(), c.views[0] + c.views[1] + c.views[2]) << "an input with no verdict";
        sites_follow_the_data(*m->in.instance, *m->planned.plan, u);
        EXPECT_EQ(gpu::validate(u.graph, u.labels), "");
        Model a, b;
        a.execute(*m->in.instance, std::uint32_t(m->in.instance->units.size() - 1));
        b.execute(*staged->in.instance, std::uint32_t(staged->in.instance->units.size() - 1));
        ASSERT_FALSE(a.result.empty());
        EXPECT_TRUE(a.result == b.result);
      }
}

// The per-lifetime fill inside a batch: every slot of every view that shares its storage or is granted less than the whole
// is filled just before its view's first Write, once. Batches of 4 put two views in a slot, so all are; of 8, one, so
// only the granted are, and of the others the four textures.
TEST(RecycleBatches, TheFillReachesEveryLifetimeInsideABatch) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
    for (std::uint32_t batch : {4u, 8u}) {
      SCOPED_TRACE(std::string(gpu::className(cls)) + " batch " + std::to_string(batch));
      Options o;
      o.batch = batch;
      o.reads = [](const SizeContext&, std::uint32_t, std::uint32_t e) { return of_element(e); };
      RWorld w(cls, o);
      const auto m = make(w, Shape{}, {{"lists_per_frame", 2}}, [](InstanceContext& x) { x.lifetime_fill = 1; });
      ASSERT_TRUE(m->in.instance) << m->in.error;
      const Instance& in = *m->in.instance;
      const Unit& u = frame_unit(in);
      const Plan& p = *m->planned.plan;
      ASSERT_EQ(u.recycling.views, 8u) << u.recycling.declined;
      const auto& views = p.nodes[fold_node(p, 8)].wiring[0];
      std::map<std::uint32_t, std::uint32_t> element;  // a view's node -> its element
      for (std::uint32_t e = 0; e < 8; ++e) element[views[e].node] = e;
      std::set<std::uint32_t> pending;                 // slots filled and not written since
      std::map<std::uint32_t, std::uint32_t> filled;   // element -> its slots filled before their first Write
      std::set<std::pair<std::uint32_t, std::uint32_t>> begun;  // (element, component)
      for (std::uint32_t i = 0; i < u.passes.size(); ++i) {
        const PassSite& site = u.passes[i];
        for (std::uint32_t k = u.graph.passes[i].firstUse; k < u.graph.passes[i].firstUse + u.graph.passes[i].useCount; ++k) {
          const std::uint32_t s = u.graph.uses[k].slot;
          if (!is_view_product(u, p, s)) continue;
          if (site.kind == PassSite::Kind::LifetimeFill) {
            EXPECT_TRUE(pending.insert(s).second) << "two fills before one lifetime, at pass " << i;
            continue;
          }
          const auto at = element.find(in.works[site.work].node);
          if (at == element.end()) {
            EXPECT_FALSE(pending.count(s)) << "the fold reads a fill, at pass " << i;
            continue;
          }
          if (begun.insert({at->second, u.slots[s].component}).second) filled[at->second] += std::uint32_t(pending.erase(s));
          else EXPECT_FALSE(pending.count(s)) << "a fill inside a lifetime, at pass " << i;
        }
      }
      EXPECT_TRUE(pending.empty());
      for (std::uint32_t e = 0; e < 8; ++e) EXPECT_EQ(filled[e], batch == 8 && e < 2 ? 4u : 5u) << "view " << e;
      EXPECT_EQ(gpu::validate(u.graph, u.labels), "");
      Runner run(*w.td);
      std::string e;
      ASSERT_FALSE(run.run(in, m->ctx, &e).empty()) << e;
      run.release();
    }
}

// A fused form over the fold that states what its own passes read of the views keeps the grant the fold alone has: it is
// asked, not the member it stands in for, and its batches are its own passes'. One pass of all 8 views is one batch, for
// the grant; two of 4 share storage too, and do so where every answer is the whole.
TEST(RecycleFused, AFormThatStatesWhatItReadsKeepsTheFoldsGrant) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
    for (std::uint32_t batch : {0u, 4u, 8u})
      for (const bool parts : {true, false}) {
        SCOPED_TRACE(std::string(gpu::className(cls)) + " batch " + std::to_string(batch) + (parts ? "" : ", all whole"));
        Options o;
        o.fuse = true;
        o.fuse_batch = batch;
        o.fuse_reads = parts ? Reads(part_of) : Reads(whole_of);
        if (batch)  // the generic form stands in for a member that states nothing
          o.reads = [](const SizeContext&, std::uint32_t, std::uint32_t) -> std::optional<Region> {
            ADD_FAILURE() << "the member a form stands in for is asked";
            return std::nullopt;
          };
        Options so = o, alone = o;
        so.declare = false;
        alone.fuse = false;
        alone.reads = o.fuse_reads;
        RWorld w(cls, o), sw(cls, so), aw(cls, alone);
        Shape sh;
        sh.posts = 1;
        const std::vector<std::pair<std::string, std::uint64_t>> tuning{{"band_bytes", 0}};
        const auto m = make(w, sh, tuning), staged = make(sw, sh, tuning), fold = make(aw, sh, tuning);
        ASSERT_TRUE(m->in.instance) << m->in.error;
        ASSERT_TRUE(staged->in.instance) << staged->in.error;
        ASSERT_TRUE(fold->in.instance) << fold->in.error;
        const Instance& in = *m->in.instance;
        const Unit& u = frame_unit(in);
        const Unit& au = frame_unit(*fold->in.instance);
        const std::uint32_t held = batch == 4 ? 4 : 8;
        const bool recycled = held < 8 || parts;
        EXPECT_EQ(u.recycling.views, recycled ? 8u : 0u) << u.recycling.declined;
        EXPECT_EQ(u.recycling.largest, recycled ? held : 1u);
        EXPECT_EQ(view_slots(u, *m->planned.plan).size(), 5 * held);
        ASSERT_EQ(u.needed.size(), 8u);
        ASSERT_EQ(au.needed.size(), 8u);
        for (std::uint32_t e = 0; e < 8; ++e) {
          EXPECT_GE(in.works[u.needed[e].reader].chain, 0) << "the fold is not fused";
          EXPECT_EQ(u.needed[e].node, fold_node(*m->planned.plan, 8));
          EXPECT_EQ(u.needed[e].element, e);
          EXPECT_EQ(u.needed[e].region, au.needed[e].region);
          EXPECT_EQ(u.needed[e].verdict, parts ? Verdict::Granted : recycled ? Verdict::AnsweredWhole : Verdict::NotRecycled);
        }
        sites_follow_the_data(in, *m->planned.plan, u);
        EXPECT_EQ(gpu::validate(u.graph, u.labels), "");
        Runner run(*w.td);
        std::string e;
        ASSERT_FALSE(run.run(in, m->ctx, &e).empty()) << e;
        run.release();
        Model a, b;
        a.execute(in, std::uint32_t(in.units.size() - 1));
        b.execute(*staged->in.instance, std::uint32_t(staged->in.instance->units.size() - 1));
        ASSERT_FALSE(a.result.empty());
        EXPECT_TRUE(a.result == b.result);
      }
}

// A form speaks for its first link's inputs alone: a view a later link reads is staged as under a form that states
// nothing, and it is not asked for it.
TEST(RecycleFused, AFormIsNotAskedForALaterLinksInputs) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
    SCOPED_TRACE(gpu::className(cls));
    Options o;
    o.fold2 = o.fuse_second = true;
    o.reads = part_of;
    o.fuse_reads = [](const SizeContext&, std::uint32_t, std::uint32_t) -> std::optional<Region> {
      ADD_FAILURE() << "asked for an input of a later link";
      return Region{0, 0, 1, 1};
    };
    RWorld w(cls, o);
    const auto m = make_of(w, frame2(*w.snap, true), 1, {});  // a list port joins a chain at one step alone
    ASSERT_TRUE(m->in.instance) << m->in.error;
    const Unit& u = frame_unit(*m->in.instance);
    ASSERT_EQ(m->planned.plan->chains.size(), 1u);
    EXPECT_EQ(u.recycling.views, 0u);
    EXPECT_NE(u.recycling.declined.find("its reader is in fused form 'rv.fuse2'"), std::string::npos) << u.recycling.declined;
    ASSERT_EQ(u.needed.size(), 1u);
    EXPECT_EQ(u.needed[0].verdict, Verdict::NotRecycled) << u.needed[0].why;
  }
}

// ---- Graphs that declare nothing ----------------------------------------------------------------------------------

/// The plan's and the instance print's hashes of graphs whose views are declared recyclable (or not) and whose reader
/// states nothing of what it reads (Executable::input_region): recycled, declined, with ids, judged, cut and read from two
/// ports, on both classes. Pinned at 679c4a19c, before a reader could state it.
// Re-pinned when engine.view3d gained its list of surfaces, and when `abreast_bytes` joined the tuning that a plan prints:
// the plans' hashes, not the instances', moved.
TEST(RecycleUndeclared, PlansAndInstancesWithNoStatedReadsArePinned) {
  struct Case {
    std::string name;
    std::function<void(Options&, Shape&)> set;
    std::vector<std::pair<std::string, std::uint64_t>> tuning;
  };
  const std::vector<Case> cases{
      {"recycled", [](Options&, Shape&) {}, {}},
      {"recycled lists", [](Options&, Shape&) {}, {{"lists_per_frame", 4}, {"stream_steps", 1}}},
      {"undeclared", [](Options& o, Shape&) { o.declare = false; }, {}},
      {"acc ids", [](Options& o, Shape& s) { o.accumulate = true, s.ids = true; }, {}},
      {"judged ids", [](Options& o, Shape& s) { o.judged = true, s.ids = true; }, {{"lists_per_frame", 2}}},
      {"cut", [](Options& o, Shape&) { o.cut = true, o.view_ps = 50'000; }, {{"dispatch_ns", 100'000}}},
      {"run", [](Options&, Shape& s) { s.posts = 2; }, {{"band_bytes", 1 << 14}}},
      {"extra reader", [](Options&, Shape& s) { s.extra_reader = 3; }, {}},
      {"reverse", [](Options& o, Shape&) { o.reverse = true; }, {}},
      {"unlike", [](Options& o, Shape&) { o.store_step = 64; }, {}},
      {"copy", [](Options& o, Shape&) { o.copy_read = true; }, {}},
  };
  std::vector<std::string> got;
  for (const Case& c : cases)
    for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
      Options o;
      Shape sh;
      c.set(o, sh);
      RWorld w(cls, o);
      const auto m = make(w, sh, c.tuning);
      ASSERT_TRUE(m->in.instance) << m->in.error;
      got.push_back(c.name + " " + gpu::className(cls) + " " + m->planned.plan->hash().hex().substr(0, 16) + " " +
                    short_hash(m->in.instance->print()));
    }
  const std::vector<std::string> pinned{
    "recycled vulkan_core 325339339d375d8d 0b02309d4b04e59e",
    "recycled apple_tile 6f5e3291b2b37a3e 0b02309d4b04e59e",
    "recycled lists vulkan_core a8c2162f115a0c3d a61e6cbb5a5d7b17",
    "recycled lists apple_tile d7f3c6f8f4a91401 a61e6cbb5a5d7b17",
    "undeclared vulkan_core 72ad489395ef15ad cc121efd78c3d9b3",
    "undeclared apple_tile b009ce42692a3f84 cc121efd78c3d9b3",
    "acc ids vulkan_core 196ce753e1bf7662 bb297a2f27264158",
    "acc ids apple_tile c9a53d9bb0cc4843 bb297a2f27264158",
    "judged ids vulkan_core 186e8c6f9c3a4564 880ea2c50e58064b",
    "judged ids apple_tile 2b24703c64b3099b 880ea2c50e58064b",
    "cut vulkan_core 53eae53205c72e0a af6f586a9e718735",
    "cut apple_tile 1b01ce8a68d81aa3 af6f586a9e718735",
    "run vulkan_core 61901e0e1e1d8713 3b5fa579728680b4",
    "run apple_tile 1f2dd47b9efb5d86 3b5fa579728680b4",
    "extra reader vulkan_core a33657b572e5e052 d0d05711aaeee0cc",
    "extra reader apple_tile 1c1b040939546206 d0d05711aaeee0cc",
    "reverse vulkan_core 7cf32f1edde86097 7db93f7a4af92c76",
    "reverse apple_tile 4dadb4b19f8f7851 7db93f7a4af92c76",
    "unlike vulkan_core 325339339d375d8d f40cb6444d990779",
    "unlike apple_tile 6f5e3291b2b37a3e f40cb6444d990779",
    "copy vulkan_core d3ec92d45b32bc64 41b62d379f8c7e7b",
    "copy apple_tile 2c307ab4a621e615 3da944668157c631",
  };
  EXPECT_EQ(got, pinned);
}


/// The instance print's hash of graphs that declare nothing, over the stand-ins and the test kinds, on both classes and
/// under the tunings that move the order (lists, stream_steps, band_bytes, dispatch_ns): pinned at bbbb9e64d, before a
/// fragment could declare its main product recyclable. The print holds every slot, pass and list in order, so an equal
/// hash is an equal order, reuse and reservation.
TEST(RecycleUndeclared, InstancePrintsArePinned) {
  struct Case {
    std::string name;
    bool standins;
    std::function<Graph(const RegistrySnapshot&)> make;
    std::uint32_t steps;
  };
  const std::vector<Case> cases{
      {"3d8", true, [](const RegistrySnapshot& r) { return built(today_3d(r, 8)); }, 8},
      {"3d2ids", true, [](const RegistrySnapshot& r) { return built(today_3d(r, 2, true)); }, 2},
      {"3d1", true, [](const RegistrySnapshot& r) { return built(today_3d(r, 1)); }, 1},
      {"three", false, [](const RegistrySnapshot& r) { return three_segments(r); }, 1},
  };
  const std::vector<std::vector<std::pair<std::string, std::uint64_t>>> tunings{
      {},
      {{"lists_per_frame", 4}, {"stream_steps", 1}},
      {{"band_bytes", 1 << 16}, {"lists_per_frame", 2}},
      {{"dispatch_ns", 100'000}},
  };
  std::vector<std::string> got;
  for (const Case& c : cases)
    for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
      for (std::size_t t = 0; t < tunings.size(); ++t) {
        World w(c.standins, cls);
        const Graph g = c.make(*w.snapshot());
        const ResolvedPreset pr = w.preset(tunings[t], c.steps);
        const Planned p = plan_of(g, pr, w.r);
        ASSERT_TRUE(p.plan) << p.error;
        FixedResolver res(w.td->device(), Answer::Keep);
        const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
        const Instantiated in = instantiate(ctx);
        const std::string print = in.instance ? in.instance->print() : "refused: " + in.error;
        got.push_back(c.name + " " + gpu::className(cls) + " " + std::to_string(t) + " " + short_hash(print));
      }
  // Re-pinned when a Readback root stopped being kept (graph's L4: it lies in the unit's last segment, and its owner
  // holds it there): each print's only change is " kept" gone from its output root's slot line.
  const std::vector<std::string> pinned{
    "3d8 vulkan_core 0 c3271fc628d36117",
    "3d8 vulkan_core 1 3e16c5f8bd920636",
    "3d8 vulkan_core 2 97ed7c342b6f3f34",
    "3d8 vulkan_core 3 c3271fc628d36117",
    "3d8 apple_tile 0 3624d502160b644f",
    "3d8 apple_tile 1 4844ad997da1c9f2",
    "3d8 apple_tile 2 3624d502160b644f",
    "3d8 apple_tile 3 3624d502160b644f",
    "3d2ids vulkan_core 0 e7a34b7f10451b98",
    "3d2ids vulkan_core 1 8f391b46bdcce48d",
    "3d2ids vulkan_core 2 e7a34b7f10451b98",
    "3d2ids vulkan_core 3 e7a34b7f10451b98",
    "3d2ids apple_tile 0 c8d98bbb6fb72911",
    "3d2ids apple_tile 1 6c34e9b9a6f213e4",
    "3d2ids apple_tile 2 c8d98bbb6fb72911",
    "3d2ids apple_tile 3 c8d98bbb6fb72911",
    "3d1 vulkan_core 0 281b4ddc0452fb07",
    "3d1 vulkan_core 1 c48d2ff770c8b492",
    "3d1 vulkan_core 2 2dd67dc0e0c67b3d",
    "3d1 vulkan_core 3 281b4ddc0452fb07",
    "3d1 apple_tile 0 ea6c61a9ab33ff58",
    "3d1 apple_tile 1 69811dfd3c92ea8b",
    "3d1 apple_tile 2 2f537ed8e95e55fa",
    "3d1 apple_tile 3 ea6c61a9ab33ff58",
    "three vulkan_core 0 8cb172f02beef364",
    "three vulkan_core 1 5eebae0e5ed44b7b",
    "three vulkan_core 2 604cb90bffec971a",
    "three vulkan_core 3 8cb172f02beef364",
    "three apple_tile 0 3182d3a100099a4f",
    "three apple_tile 1 2459d3494ec54de3",
    "three apple_tile 2 3182d3a100099a4f",
    "three apple_tile 3 3182d3a100099a4f",
  };
  EXPECT_EQ(got, pinned);
}

// ---- Products the frame's unit hosts (Resolution::own_unit) ---------------------------------------------------------

enum class How : std::uint8_t { Kept, Separate, Hosted };

/// The frame `sh` of `w`, the views at `elements` of its fold kept, published each from a unit of its own, or hosted.
std::unique_ptr<Made> make_how(const RWorld& w, const Shape& sh, How how, const std::set<std::uint32_t>& elements,
                               const std::vector<std::pair<std::string, std::uint64_t>>& tuning = {},
                               const std::function<void(InstanceContext&)>& adjust = {}) {
  auto m = make(w, sh, tuning, adjust);
  if (!m->in.instance || how == How::Kept) return m;
  std::set<ir::Hash> keys;
  const Plan& p = *m->planned.plan;
  for (const std::uint32_t e : elements) keys.insert(m->in.instance->answers[*p.nodes[p.nodes[fold_node(p, sh.steps)].wiring[0][e].node].main].key);
  m->resolver->by = [keys](const ProductRequest& r) { return keys.count(r.key) ? Answer::Publish : Answer::Keep; };
  m->resolver->own_unit = [how](const ProductRequest&) { return how == How::Separate; };
  m->in = instantiate(m->ctx);
  return m;
}

/// The plan's products of the views at `elements`, ascending: what a unit that hosts them lists.
std::vector<std::uint32_t> products_of(const Plan& p, std::uint32_t steps, const std::set<std::uint32_t>& elements) {
  std::vector<std::uint32_t> out;
  for (const std::uint32_t e : elements) out.push_back(*p.nodes[p.nodes[fold_node(p, steps)].wiring[0][e].node].main);
  std::ranges::sort(out);
  return out;
}

const std::set<std::uint32_t> kEveryView{0, 1, 2, 3, 4, 5, 6, 7};

/// The products unit `u` writes into the store, by its slots.
std::set<std::uint32_t> written_products(const Unit& u) {
  std::set<std::uint32_t> out;
  for (std::uint32_t s = 0; s < u.slots.size(); ++s)
    if (u.graph.slots[s].own == gpu::Ownership::SharedDerived && u.graph.slots[s].produced) out.insert(u.slots[s].index);
  return out;
}

// What a unit publishes it names, and only that: a producer its one product, which is what it is made for; the frame's
// unit those it hosts, whose slots it writes, and each answer the unit that writes it. Unless the resolver says
// otherwise a published product has a unit of its own, and no print of such an instance names a host.
TEST(Hosted, EveryUnitNamesTheProductsItWrites) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
    SCOPED_TRACE(gpu::className(cls));
    EXPECT_TRUE(Resolution{}.own_unit);
    EXPECT_FALSE(Resolution{}.trusted);
    RWorld w(cls, Options{});
    const std::set<std::uint32_t> some{1, 4};
    const auto separate = make_how(w, Shape{}, How::Separate, some), hosted = make_how(w, Shape{}, How::Hosted, some);
    ASSERT_TRUE(separate->in.instance) << separate->in.error;
    ASSERT_TRUE(hosted->in.instance) << hosted->in.error;
    const Instance &a = *separate->in.instance, &b = *hosted->in.instance;
    const std::vector<std::uint32_t> products = products_of(*separate->planned.plan, 8, some);
    ASSERT_EQ(a.units.size(), 3u);
    for (std::uint32_t ui = 0; ui < a.units.size(); ++ui) {
      const Unit& u = a.units[ui];
      if (u.kind == Unit::Kind::Frame) {
        EXPECT_FALSE(u.product);
        EXPECT_TRUE(u.products.empty());
        EXPECT_EQ(u.after, (std::vector<std::uint32_t>{0, 1}));
        continue;
      }
      ASSERT_TRUE(u.product);
      EXPECT_EQ(u.products, std::vector<std::uint32_t>{*u.product});
      EXPECT_EQ(written_products(u), std::set<std::uint32_t>{*u.product});
      EXPECT_EQ(a.answers[*u.product].unit, std::optional<std::uint32_t>(ui));
      EXPECT_FALSE(a.hosts(*u.product));
    }
    EXPECT_EQ(a.print().find("hosts"), std::string::npos);
    ASSERT_EQ(b.units.size(), 1u);
    const Unit& u = b.units[0];
    EXPECT_FALSE(u.product);
    EXPECT_EQ(u.products, products);
    EXPECT_EQ(written_products(u), (std::set<std::uint32_t>(products.begin(), products.end())));
    EXPECT_TRUE(u.after.empty());
    for (const std::uint32_t q : products) {
      EXPECT_EQ(b.answers[q].unit, std::optional<std::uint32_t>(0));
      EXPECT_TRUE(b.hosts(q));
      EXPECT_EQ(b.answers[q].key, a.answers[q].key);
    }
    EXPECT_NE(b.print().find("unit 0 frame hosts products " + std::to_string(products[0]) + " " + std::to_string(products[1])),
              std::string::npos)
        << b.print();
  }
}

// A frame gives the same picture and the same ids, and its published views the same words, whether it keeps them,
// publishes each from a unit of its own or hosts them: every view or some, folded one or four at a time or accumulated,
// cut, banded, judged, with a reader that states what it reads, with every lifetime filled; and a later frame that reads
// them gives that picture too. With the ids demanded a hosted view is drawn once, where one published from its own unit
// is drawn again here for its ids.
TEST(Hosted, EqualsTheSeparateAndTheKept) {
  struct Case {
    const char* name;
    Options o;
    std::vector<std::pair<std::string, std::uint64_t>> tuning;
  };
  std::vector<Case> cases{{"plain", {}, {}}};
  cases.push_back({"accumulated", {}, {{"stream_steps", 1}}});
  cases.back().o.accumulate = true;
  cases.push_back({"four a pass", {}, {{"lists_per_frame", 4}}});
  cases.back().o.batch = 4;
  cases.push_back({"judged", {}, {{"lists_per_frame", 2}}});
  cases.back().o.judged = true;
  cases.push_back({"cut and banded", {}, {{"band_bytes", recycle::band_bytes(true)}, {"dispatch_ns", 100'000}}});
  cases.back().o.cut = true, cases.back().o.view_ps = 50'000;
  cases.push_back({"stated reads", {}, {}});
  cases.back().o.reads = [](const SizeContext&, std::uint32_t, std::uint32_t e) { return Region{e, 0, 8, 8}; };
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
    for (const Case& c : cases)
      for (const bool ids : {false, true})
        for (const std::set<std::uint32_t>& elements : {kEveryView, std::set<std::uint32_t>{0}, std::set<std::uint32_t>{2, 5, 6}})
          for (const std::uint32_t fill : {0u, 1u}) {
            SCOPED_TRACE(std::string(gpu::className(cls)) + ", " + c.name + (ids ? ", ids" : "") + ", " +
                         std::to_string(elements.size()) + " views, fill " + std::to_string(fill));
            RWorld w(cls, c.o);
            Shape sh;
            sh.ids = ids, sh.sep = true, sh.posts = 2;
            const auto ids_words = [&](const Made& m, const Model& model) -> Words {
              const Unit& u = frame_unit(*m.in.instance);
              const std::optional<std::uint32_t> q = m.planned.plan->nodes[fold_node(*m.planned.plan, 8)].ids;
              for (std::uint32_t s = 0; q && s < u.slots.size(); ++s)
                if (u.slots[s].role == SlotSite::Role::Product && !u.slots[s].shadow && u.slots[s].index == *q)
                  return model.held.at(u.graph.slots[s].key);
              return {};
            };
            const auto views_drawn = [&](const Made& m) {
              std::size_t n = 0;
              for (const Unit& u : m.in.instance->units)
                for (const std::uint32_t x : u.works) n += m.in.instance->works[x].implementation == "rv.view";
              return n;
            };
            Words picture, pick;
            std::map<std::pair<ir::Hash, std::uint32_t>, Words> stored;  // by product key and component, the separate frame's
            for (const How how : {How::Kept, How::Separate, How::Hosted}) {
              SCOPED_TRACE(how == How::Kept ? "kept" : how == How::Separate ? "separate" : "hosted");
              const auto m = make_how(w, sh, how, elements, c.tuning, [&](InstanceContext& x) { x.lifetime_fill = fill; });
              ASSERT_TRUE(m->in.instance) << m->in.error;
              const Instance& I = *m->in.instance;
              ASSERT_EQ(I.units.size(), how == How::Separate ? 1 + elements.size() : 1u);
              const Unit& u = frame_unit(I);
              EXPECT_EQ(gpu::validate(u.graph, u.labels), "");
              EXPECT_EQ(check_unit(u, cls), "");
              EXPECT_EQ(u.products, how == How::Hosted ? products_of(*m->planned.plan, 8, elements) : std::vector<std::uint32_t>{});
              if (how == How::Hosted) EXPECT_EQ(u.graph.segments.size(), 1u);
              EXPECT_EQ(views_drawn(*m), 8u + (how == How::Separate && ids && elements.count(0)));
              Model model;
              for (std::uint32_t ui = 0; ui < I.units.size(); ++ui) model.execute(I, ui);
              ASSERT_FALSE(model.result.empty());
              if (how == How::Kept) picture = model.result, pick = ids_words(*m, model);
              EXPECT_EQ(model.result, picture);
              EXPECT_EQ(ids_words(*m, model), pick);
              EXPECT_EQ(pick.empty(), !ids);
              if (how != How::Kept) {
                std::size_t compared = 0;
                for (const ProductAnswer& a : I.answers) {
                  if (!a.asked || a.answer != Answer::Publish) continue;
                  for (std::uint32_t k = 0; k < a.product->components(); ++k) {
                    const Words& words = model.store.at({a.product.get(), k});
                    if (how == How::Separate) stored[{a.key, k}] = words;
                    EXPECT_EQ(words, stored.at({a.key, k})) << "component " << k;
                    ++compared;
                  }
                }
                EXPECT_EQ(compared, 5 * elements.size());
              }
              Runner run(*w.td);
              std::string e;
              const std::vector<UnitOutcome> out = run.run(I, m->ctx, &e);
              ASSERT_FALSE(out.empty()) << e;
              for (const UnitOutcome& o : out) EXPECT_FALSE(cutoff(o));
              run.release();
              if (how != How::Hosted) continue;
              // The next frame reads what this one hosted.
              for (const std::uint32_t q : u.products) EXPECT_EQ(I.answers[q].product->state(), gpu::ProductState::Complete);
              m->resolver->by = [inner = m->resolver->by](const ProductRequest& r) {
                return inner(r) == Answer::Publish ? Answer::Read : Answer::Keep;
              };
              const Instantiated later = instantiate(m->ctx);
              ASSERT_TRUE(later.instance) << later.error;
              ASSERT_EQ(later.instance->units.size(), 1u);
              EXPECT_TRUE(later.instance->units[0].products.empty());
              EXPECT_EQ(check_reads(*later.instance, 0), "");
              for (const std::uint32_t q : u.products) EXPECT_EQ(later.instance->answers[q].product, I.answers[q].product);
              model.execute(*later.instance, 0);
              EXPECT_EQ(model.result, picture);
              ASSERT_FALSE(run.run(*later.instance, m->ctx, &e).empty()) << e;
              run.release();
            }
          }
}

// A product the frame's unit hosts is memory of the store's: no slot of the frame shares it, whatever its lifetime, and
// the frame is charged none of it. A unit that hosts eight views is charged what one that recycles them is, less the one
// view that one holds.
TEST(Hosted, EightViewsAreChargedTheRecycledUnitsBytesLessOneView) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
    for (const bool judged : {false, true}) {
      SCOPED_TRACE(std::string(gpu::className(cls)) + (judged ? ", judged" : ""));
      Options o;
      o.judged = judged;
      RWorld w(cls, o);
      const auto recycled = make_how(w, Shape{}, How::Kept, {}), hosted = make_how(w, Shape{}, How::Hosted, kEveryView);
      ASSERT_TRUE(recycled->in.instance) << recycled->in.error;
      ASSERT_TRUE(hosted->in.instance) << hosted->in.error;
      const Plan& p = *hosted->planned.plan;
      const Unit &r = frame_unit(*recycled->in.instance), &u = frame_unit(*hosted->in.instance);
      ASSERT_EQ(r.recycling.views, 8u) << r.recycling.declined;
      EXPECT_EQ(u.recycling.views, 0u);
      gpu::PassGraph view;  // the one view the recycled unit holds
      for (const auto& [s, n] : view_slots(r, p)) view.slots.push_back(r.graph.slots[s]);
      ASSERT_EQ(view.slots.size(), 5u);
      const gpu::Reservation one = w.td->device().need(view);
      EXPECT_GT(one.textures, 0u);
      EXPECT_EQ(u.reservation.textures, r.reservation.textures - one.textures);
      EXPECT_EQ(u.reservation.scratch, r.reservation.scratch - one.scratch);
      EXPECT_EQ(u.reservation.total(), r.reservation.total() - one.total());
      // Forty slots of the store, each its own product's component; and the views' scratch is one slot.
      std::set<std::pair<const gpu::Product*, std::uint32_t>> bound;
      std::uint32_t scratch = 0;
      for (std::uint32_t s = 0; s < u.slots.size(); ++s) {
        const gpu::SlotDecl& d = u.graph.slots[s];
        if (is_view_product(u, p, s)) {
          EXPECT_EQ(d.own, gpu::Ownership::SharedDerived);
          EXPECT_EQ(u.labels.slots[s].find(" | "), std::string::npos) << u.labels.slots[s];
          EXPECT_TRUE(bound.insert({u.bindings.slots[s].product.get(), u.bindings.slots[s].component}).second);
        } else {
          EXPECT_EQ(u.bindings.slots[s].product, nullptr) << u.labels.slots[s];
        }
        scratch += d.own == gpu::Ownership::FrameLocal && u.labels.slots[s].find(".scratch") != std::string::npos;
      }
      EXPECT_EQ(bound.size(), 40u);
      EXPECT_EQ(scratch, 1u);
    }
}

/// Runs `m`'s instance on the trace device and retries it until every unit fits, the judge of the view at element k
/// reporting `demand[k]` records while its store holds fewer. How many retries it took (none past eight).
struct Attempts {
  std::uint32_t retries = 0;
  std::vector<Instantiated> made;  // each retry's
  std::vector<std::vector<UnitOutcome>> outcomes;
  bool fits = false;
};
Attempts until_it_fits(const RWorld& w, Made& m, const std::array<std::uint32_t, 8>& demand, Model* model = nullptr) {
  Attempts out;
  out.made.reserve(9);
  const Plan& p = *m.planned.plan;
  std::map<std::uint32_t, std::uint32_t> element;
  for (std::uint32_t e = 0; e < 8; ++e) element[p.nodes[fold_node(p, 8)].wiring[0][e].node] = e;
  Runner run(*w.td);
  const Instance* cur = &*m.in.instance;
  for (;;) {
    run.pipelined = cur->units.size() > 1;  // a reader is in flight when its producer is judged
    run.before = [&](std::uint32_t ui, std::uint32_t seg, gpu::Recording& rec) {
      for (const JudgedSegment& j : cur->units[ui].judged) {
        if (j.segment != seg) continue;
        const Work& x = cur->works[j.work];
        const auto it = cur->demands.find(cur->capacities[x.capacities[0]]);
        const std::uint64_t holds = it == cur->demands.end() ? w.width * w.height / 16 : it->second;
        const std::uint32_t want = demand[element.at(x.node)];
        run.words(rec, j.readbacks[0], gpu::BumpCounterWords{want > holds ? want : 0, 0, 0, 0});
      }
    };
    std::string e;
    out.outcomes.push_back(run.run(*cur, m.ctx, &e));
    EXPECT_FALSE(out.outcomes.back().empty()) << e;
    if (out.outcomes.back().empty()) return out;
    out.fits = std::ranges::none_of(out.outcomes.back(), [](const UnitOutcome& o) { return bool(cutoff(o)); });
    if (model)
      for (std::uint32_t ui = 0; ui < cur->units.size(); ++ui) {
        const auto cut = cutoff(out.outcomes.back()[ui]);
        model->execute(*cur, ui, cut ? *cut + 1 : ~0u);
      }
    if (out.fits || out.retries == 8) break;
    out.made.push_back(retry(*cur, out.outcomes.back(), m.ctx));
    EXPECT_TRUE(out.made.back().instance) << out.made.back().error;
    if (!out.made.back().instance) return out;
    ++out.retries;
    cur = &*out.made.back().instance;
  }
  run.release();
  return out;
}

// Eight hosted views whose demands rise one after the other need one retry: the unit is one segment, so its one verdict
// carries the most any of them asked for. It rejects all eight, which fail; the retry makes them again in the same
// unit, on the same frame, in products made anew, and carries nothing. Its picture is that of a frame that fitted at
// once.
TEST(Hosted, EightViewsWithRisingDemandsNeedOneRetry) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
    for (const bool ids : {false, true}) {
      SCOPED_TRACE(std::string(gpu::className(cls)) + (ids ? ", ids" : ""));
      Options o;
      o.judged = true;
      RWorld w(cls, o);
      Shape sh;
      sh.ids = ids;
      const std::array<std::uint32_t, 8> demand{300, 400, 500, 600, 700, 800, 900, 1000};
      const auto m = make_how(w, sh, How::Hosted, kEveryView);
      ASSERT_TRUE(m->in.instance) << m->in.error;
      const Instance& first = *m->in.instance;
      EXPECT_EQ(first.units[0].graph.segments.size(), 1u);
      EXPECT_EQ(first.units[0].judged.size(), 8u);
      // As the store does: a view an attempt completed is read, not made again.
      m->resolver->by = [&, inner = m->resolver->by](const ProductRequest& r) {
        const std::shared_ptr<gpu::Product> held = m->resolver->find(r.key);
        return inner(r) == Answer::Publish && held && held->state() == gpu::ProductState::Complete ? Answer::Read : inner(r);
      };
      Model model;
      const Attempts a = until_it_fits(w, *m, demand, &model);
      EXPECT_TRUE(a.fits);
      ASSERT_EQ(a.retries, 1u);
      const graph::Verdict& v = a.outcomes[0][0][0].verdict;
      EXPECT_TRUE(v.retry && v.reject);
      const Instance& second = *a.made[0].instance;
      ASSERT_EQ(second.units.size(), 1u);
      const Unit& u = second.units[0];
      EXPECT_EQ(u.continues, std::optional<std::uint32_t>(0));
      EXPECT_EQ(u.products, first.units[0].products);
      EXPECT_EQ(second.demands.begin()->second, 1000u);
      for (const gpu::SlotDecl& d : u.graph.slots) EXPECT_FALSE(d.carried);
      for (const std::uint32_t q : u.products) {
        EXPECT_NE(second.answers[q].product, first.answers[q].product);
        EXPECT_EQ(first.answers[q].product->state(), gpu::ProductState::Failed);
        EXPECT_EQ(second.answers[q].product->state(), gpu::ProductState::Complete);
      }
      const auto kept = make_how(w, sh, How::Kept, {});
      ASSERT_TRUE(kept->in.instance) << kept->in.error;
      Model once;
      once.execute(*kept->in.instance, 0);
      EXPECT_EQ(model.result, once.result);
    }
}

// A retry may host what an earlier attempt did not. After an attempt that kept its views in segments of their own and was
// cut off at the fourth's, the frame's unit carries what the attempt left, hosts the views it makes again, and passes the
// carry on through a second overflow, which rejects those views alone. After one that published each view from its own
// unit, it hosts the one that failed and reads the rest. Either way the picture is that of a frame that fitted at once.
TEST(Hosted, ARetryMayHostWhatTheAttemptBeforeDidNot) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
    for (const bool ids : {false, true})
      for (const How before : {How::Kept, How::Separate}) {
        SCOPED_TRACE(std::string(gpu::className(cls)) + (ids ? ", ids" : "") + (before == How::Kept ? ", kept" : ", separate") + " before");
        Options o;
        o.judged = true, o.declare = false;  // a kept view is carried, not made again as a recycled one is
        RWorld w(cls, o);
        Shape sh;
        sh.ids = ids;
        const auto fit = make_how(w, sh, How::Kept, {});
        ASSERT_TRUE(fit->in.instance) << fit->in.error;
        Model once;
        once.execute(*fit->in.instance, 0);
        const auto m = make_how(w, sh, before, kEveryView);
        ASSERT_TRUE(m->in.instance) << m->in.error;
        const Instance& first = *m->in.instance;
        std::set<ir::Hash> keys;
        for (const std::uint32_t q : products_of(*m->planned.plan, 8, kEveryView)) keys.insert(first.answers[q].key);
        m->resolver->by = [&](const ProductRequest& r) {
          if (!keys.count(r.key)) return Answer::Keep;
          const std::shared_ptr<gpu::Product> p = m->resolver->find(r.key);
          return p && p->state() == gpu::ProductState::Complete ? Answer::Read : Answer::Publish;
        };
        m->resolver->own_unit = [](const ProductRequest&) { return false; };
        std::array<std::uint32_t, 8> demand{};
        demand[3] = 500;
        if (before == How::Kept) demand[6] = 700;  // seen only once the retry comes to it
        Model model;
        const Attempts a = until_it_fits(w, *m, demand, &model);
        EXPECT_TRUE(a.fits);
        ASSERT_EQ(a.retries, before == How::Kept ? 2u : 1u);
        for (const Instantiated& x : a.made) {
          const Instance& I = *x.instance;
          ASSERT_EQ(I.units.size(), 1u);
          const Unit& u = I.units[0];
          EXPECT_EQ(check_unit(u, cls), "");
          EXPECT_EQ(u.graph.segments.size(), 1u);
          if (before == How::Separate) {
            EXPECT_EQ(u.products, products_of(*m->planned.plan, 8, {3}));
            continue;
          }
          EXPECT_EQ(u.products, a.made[0].instance->units[0].products);
          EXPECT_FALSE(u.products.empty());
          EXPECT_LT(u.products.size(), 8u) << "a view carried is hosted";
          std::set<std::uint32_t> carry[2];
          const Unit& v = a.made[0].instance->units[0];
          for (const Unit* y : {&v, &u})
            for (const gpu::SlotDecl& d : y->graph.slots)
              if (d.carried) carry[y == &u].insert(d.key);
          EXPECT_FALSE(carry[1].empty());
          if (&u != &v) EXPECT_EQ(carry[0], carry[1]) << "what the first retry carried the second carries";
        }
        EXPECT_EQ(model.result, once.result);
      }
}

// A product a rejected frame hosted is read by no other frame. One described while it is being produced is told to read
// it, and is refused when it would be recorded; described again, it is told to make the product itself, or, once the
// first frame's retry has made it, to read that one.
TEST(Hosted, ARejectedFramesProductsAreNeverRead) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
    SCOPED_TRACE(gpu::className(cls));
    Options o;
    o.judged = true;
    RWorld w(cls, o);
    LocalResolver store(w.td->device(), w.td->device().derivedBudget());
    store.own_unit = [](const ProductRequest&) { return false; };
    const auto m = make(w, Shape{}, {}, [&](InstanceContext& x) { x.resolver = &store; });
    ASSERT_TRUE(m->in.instance) << m->in.error;
    const Instance& first = *m->in.instance;
    ASSERT_EQ(first.units.size(), 1u);
    const std::vector<std::uint32_t> views = products_of(*m->planned.plan, 8, kEveryView);
    ASSERT_TRUE(std::ranges::includes(first.units[0].products, views));
    // Described again before it is recorded, the frame publishes into the same products, hosted as before.
    const Instantiated twice = instantiate(m->ctx);
    ASSERT_TRUE(twice.instance) << twice.error;
    ASSERT_EQ(twice.instance->units.size(), 1u);
    EXPECT_EQ(twice.instance->units[0].products, first.units[0].products);
    for (const std::uint32_t q : views) EXPECT_EQ(twice.instance->answers[q].product, first.answers[q].product);
    Instantiated during;
    Runner run(*w.td);
    run.before = [&](std::uint32_t, std::uint32_t, gpu::Recording& rec) {
      during = instantiate(m->ctx);
      run.words(rec, first.units[0].judged[3].readbacks[0], gpu::BumpCounterWords{500, 0, 0, 0});
    };
    std::string e;
    const std::vector<UnitOutcome> out = run.run(first, m->ctx, &e);
    ASSERT_FALSE(out.empty()) << e;
    ASSERT_TRUE(out[0][0].verdict.reject);
    ASSERT_TRUE(during.instance) << during.error;
    const std::uint32_t root = *m->planned.plan->nodes[m->planned.plan->picture].main;
    std::uint32_t read = 0;
    for (const std::uint32_t q : first.units[0].products) {
      const ProductAnswer& a = during.instance->answers[q];
      EXPECT_EQ(first.answers[q].product->state(), gpu::ProductState::Failed);
      if (!a.asked) continue;  // under one it reads
      EXPECT_EQ(a.answer, Answer::Read) << (q == root ? "the picture" : "a view");
      EXPECT_EQ(a.product, first.answers[q].product);
      ++read;
    }
    EXPECT_GT(read, 0u);
    EXPECT_NE(check_reads(*during.instance, 0).find("which is failed"), std::string::npos) << check_reads(*during.instance, 0);
    const Instantiated again = retry(first, out, m->ctx);
    ASSERT_TRUE(again.instance) << again.error;
    EXPECT_EQ(again.instance->units[0].products, first.units[0].products);
    for (const std::uint32_t q : first.units[0].products) {
      EXPECT_EQ(again.instance->answers[q].answer, Answer::Publish);
      EXPECT_NE(again.instance->answers[q].product, first.answers[q].product);
    }
    run.before = nullptr;
    ASSERT_FALSE(run.run(*again.instance, m->ctx, &e).empty()) << e;
    const Instantiated later = instantiate(m->ctx);
    ASSERT_TRUE(later.instance) << later.error;
    EXPECT_EQ(check_reads(*later.instance, 0), "");
    EXPECT_TRUE(later.instance->units[0].products.empty());
    run.release();
  }
}


// ---- Which products the frame's unit hosts (instance.h, L4) ---------------------------------------------------------

/// The fold of `steps` views > (`post`: rv.post >) rv.link.0 > ... > the last link > rv.sep, or, `join`, rv.join over the last two links; and
/// the encode. Every link and view is of a shared kind; the fold is not.
Graph linked(const RegistrySnapshot& r, std::uint32_t links, bool join = false, std::uint32_t steps = 2, bool ids = false, bool post = false) {
  const auto section = [](const std::string& s) {
    return ir::blake3({reinterpret_cast<const std::uint8_t*>(s.data()), s.size()});
  };
  GraphBuilder b(r);
  std::vector<Input> views, overlays(steps, Input::absent());
  for (std::uint32_t k = 0; k < steps; ++k)
    views.push_back(Input::of(b.add("engine.view3d", {Value::of(section("view")), Value::of(section("scene3")), Value::u32(k)}, {{}})));
  const Params fold_params{Value::f32s(std::array<float, 3>{0, 0, 0}), Value::f32s(std::array<float, 2>{64, 64}), Value::u32(0)};
  const NodeRef fold = b.add("engine.composite", fold_params, {views, overlays});
  std::vector<NodeRef> at{post ? b.add("rv.post", {Value::f32(1.0f)}, {{Input::of(fold)}}) : fold};
  for (std::uint32_t k = 0; k < links; ++k)
    at.push_back(b.add("rv.link." + std::to_string(k), {Value::f32(1.0f + float(k))}, {{Input::of(at.back())}}));
  const NodeRef last = join ? b.add("rv.join", {Value::f32(0.5f)}, {{Input::of(at[links - 1])}, {Input::of(at[links])}})
                            : b.add("rv.sep", {Value::f32(0.5f)}, {{Input::of(at.back())}});
  b.picture(last);
  b.root(RootKind::Output, b.add("engine.out.rgba8", {}, {{Input::of(last)}}));
  if (ids) b.root(RootKind::Ids, fold);
  return built(b.build());
}

/// What the resolver answers for a kind; for a kind not named, Keep.
struct Wish {
  Answer answer = Answer::Keep;
  bool own_unit = false;
  bool trusted = true;
};
using Wishes = std::map<std::string, Wish>;
const Wish kPermitted{Answer::Publish, false}, kOwnUnit{Answer::Publish, true}, kReadTrusted{Answer::Read, false, true},
    kReadUntrusted{Answer::Read, false, false};

std::string kind_of(const Made& m, const ProductRequest& r) {
  return m.planned.plan->nodes[std::stoul(r.label.substr(r.label.find('@') + 1))].shape.kind;
}
Instantiated answered(Made& m, const Wishes& wishes) {
  const auto of = [&m, wishes](const ProductRequest& r) {
    const auto it = wishes.find(kind_of(m, r));
    return it == wishes.end() ? Wish{} : it->second;
  };
  m.resolver->by = [of](const ProductRequest& r) { return of(r).answer; };
  m.resolver->own_unit = [of](const ProductRequest& r) { return of(r).own_unit; };
  m.resolver->trusted = [of](const ProductRequest& r) { return of(r).trusted; };
  return instantiate(m.ctx);
}

std::string link(std::uint32_t k) { return "rv.link." + std::to_string(k); }
std::uint32_t product_of(const Made& m, const std::string& kind) {
  const Plan& p = *m.planned.plan;
  for (std::uint32_t v = 0; v < p.nodes.size(); ++v)
    if (p.nodes[v].shape.kind == kind) return *p.nodes[v].main;
  ADD_FAILURE() << "no node of kind " << kind;
  return 0;
}

/// Each unit's products by their kinds, "a | b c": what the frame's own hosts comes last.
std::string units_of(const Made& m, const Instance& in) {
  std::string out;
  for (const Unit& u : in.units) {
    if (&u != &in.units[0]) out += " | ";
    for (std::size_t k = 0; k < u.products.size(); ++k)
      out += (k ? " " : "") + m.planned.plan->nodes[m.planned.plan->products[u.products[k]].node].shape.kind;
    EXPECT_EQ(u.products.size() == 1 && u.kind == Unit::Kind::Producer, u.product.has_value());
  }
  return out;
}

/// Why the product was not hosted (Instance::reports), or "".
std::string apart_for(const Instance& in, std::uint32_t q) {
  const std::string head = "hosting: product " + std::to_string(q) + " of ", mid = " has a unit of its own: ";
  std::string out;
  for (const std::string& r : in.reports) {
    if (r.rfind(head, 0) != 0) continue;
    EXPECT_EQ(out, "") << "told twice: " << r;
    const std::size_t at = r.find(mid);
    EXPECT_NE(at, std::string::npos) << r;
    out = r.substr(at + mid.size());
  }
  return out;
}

/// What a frame leaves: its picture's words, and those of each product it published by its key and component.
struct Left {
  Words picture;
  std::map<std::pair<ir::Hash, std::uint32_t>, Words> stored;
};
void leave(const Instance& in, const Model& model, Left& out) {
  if (!model.result.empty()) out.picture = model.result;
  for (const ProductAnswer& a : in.answers)
    if (a.asked && a.answer == Answer::Publish)
      for (std::uint32_t k = 0; k < a.product->components(); ++k)
        if (const auto it = model.store.find({a.product.get(), k}); it != model.store.end()) out.stored[{a.key, k}] = it->second;
}

/// Runs the instance on the trace device and in the model, every unit of it completing.
Left run_through(RWorld& w, const Made& m, const Instance& in, Model& model) {
  for (std::uint32_t ui = 0; ui < in.units.size(); ++ui) {
    const Unit& u = in.units[ui];
    EXPECT_EQ(gpu::validate(u.graph, u.labels), "");
    EXPECT_EQ(check_unit(u, w.cls), "");
    if (u.kind == Unit::Kind::Frame && !u.products.empty()) EXPECT_EQ(u.graph.segments.size(), 1u);
    model.execute(in, ui);
  }
  Left out;
  leave(in, model, out);
  Runner run(*w.td);
  run.pipelined = in.units.size() > 1;
  std::string e;
  const std::vector<UnitOutcome> done = run.run(in, m.ctx, &e);
  EXPECT_FALSE(done.empty()) << e;
  for (const UnitOutcome& o : done) EXPECT_FALSE(cutoff(o));
  run.release();
  return out;
}

const gpu::DeviceClass kBoth[] = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};

// A product one of the instance's own units reads has a unit of its own, for that unit comes before the frame's; and
// then so has what that one reads, down the chain, while what no such unit reads stays hosted. Whatever the split, the
// frame's picture, what it publishes and the keys are the same.
TEST(HostingChoice, WhatASeparateUnitNeedsHasAUnitToo) {
  for (const DeviceClass cls : kBoth) {
    SCOPED_TRACE(gpu::className(cls));
    Options o;
    o.links = 5;
    RWorld w(cls, o);
    const auto m = make_of(w, linked(*w.snap, 5), 2, {});
    ASSERT_TRUE(m->planned.plan);
    Wishes all;
    for (std::uint32_t k = 0; k < 5; ++k) all[link(k)] = kPermitted;
    struct Row {
      int own;  // the link the resolver gives a unit of its own; -1 none, -2 every one kept
      std::string units;
    };
    Left want;
    for (const Row& row : {Row{-2, ""}, Row{-1, "rv.link.0 rv.link.1 rv.link.2 rv.link.3 rv.link.4"},
                           Row{4, "rv.link.0 | rv.link.1 | rv.link.2 | rv.link.3 | rv.link.4 | "},
                           Row{2, "rv.link.0 | rv.link.1 | rv.link.2 | rv.link.3 rv.link.4"},
                           Row{0, "rv.link.0 | rv.link.1 rv.link.2 rv.link.3 rv.link.4"}}) {
      SCOPED_TRACE("own unit: " + std::to_string(row.own));
      const auto n = make_of(w, linked(*w.snap, 5), 2, {});  // a store of its own
      Wishes wishes = row.own == -2 ? Wishes{} : all;
      if (row.own >= 0) wishes[link(row.own)] = kOwnUnit;
      const Instantiated in = answered(*n, wishes);
      ASSERT_TRUE(in.instance) << in.error;
      EXPECT_EQ(units_of(*n, *in.instance), row.units);
      for (int k = 0; k < 5; ++k) {
        const std::uint32_t q = product_of(*n, link(k));
        EXPECT_EQ(in.instance->hosts(q), row.own != -2 && k > row.own);
        EXPECT_EQ(apart_for(*in.instance, q),
                  k < row.own ? "the unit of product " + std::to_string(product_of(*n, link(k + 1))) + " of node " +
                                    std::to_string(n->planned.plan->products[product_of(*n, link(k + 1))].node) + " (" + link(k + 1) + ") reads it"
                              : "");
      }
      EXPECT_EQ(in.instance->reports.size(), std::size_t(std::max(row.own, 0)));
      Model model;
      const Left left = run_through(w, *n, *in.instance, model);
      ASSERT_FALSE(left.picture.empty());
      if (row.own == -2) want.picture = left.picture;
      if (row.own == -1) want.stored = left.stored;
      EXPECT_EQ(left.picture, want.picture);
      EXPECT_EQ(left.stored, want.stored);
      EXPECT_EQ(left.stored.size(), row.own == -2 ? 0u : 5u);
    }
  }
}

// q is made from p. Frame A is told to publish p; frame B, described then, to read it and publish q; and A, going on, to
// read q. Were p in A's frame unit and q in a unit of B's, each would wait for the other. Neither product is trusted when
// it is read, so neither frame hosts: p's unit, then q's, then the two frames, with the words a frame alone gives. A
// frame that reads p once it is trusted hosts q.
TEST(HostingChoice, TwoFramesThatReadEachOthersProductsHostNeither) {
  for (const DeviceClass cls : kBoth) {
    SCOPED_TRACE(gpu::className(cls));
    Options o;
    o.links = 2;
    RWorld w(cls, o);
    const auto alone = make_of(w, linked(*w.snap, 2, true), 2, {});
    const Instantiated one = answered(*alone, {{link(0), kPermitted}, {link(1), kPermitted}});
    ASSERT_TRUE(one.instance) << one.error;
    EXPECT_EQ(units_of(*alone, *one.instance), "rv.link.0 rv.link.1");
    Model by_itself;
    const Left want = run_through(w, *alone, *one.instance, by_itself);

    const auto m = make_of(w, linked(*w.snap, 2, true), 2, {});
    Instantiated b;
    bool in_b = false;
    m->resolver->by = [&](const ProductRequest& r) {
      const bool p = kind_of(*m, r) == link(0);
      if (kind_of(*m, r) != link(0) && kind_of(*m, r) != link(1)) return Answer::Keep;
      if (in_b) return p ? Answer::Read : Answer::Publish;
      if (p) return Answer::Publish;
      in_b = true;
      b = instantiate(m->ctx);
      in_b = false;
      return Answer::Read;
    };
    m->resolver->own_unit = [](const ProductRequest&) { return false; };
    const Instantiated a = instantiate(m->ctx);
    ASSERT_TRUE(a.instance) << a.error;
    ASSERT_TRUE(b.instance) << b.error;
    EXPECT_EQ(units_of(*m, *a.instance), "rv.link.0 | ");
    EXPECT_EQ(units_of(*m, *b.instance), "rv.link.1 | ");
    const std::uint32_t p = product_of(*m, link(0)), q = product_of(*m, link(1));
    const auto untrusted = [&](std::uint32_t x) {
      const std::uint32_t v = m->planned.plan->products[x].node;
      return "the instance reads product " + std::to_string(x) + " of node " + std::to_string(v) + " (" +
             m->planned.plan->nodes[v].shape.kind + "), which is not trusted yet (Resolution::trusted)";
    };
    EXPECT_EQ(apart_for(*a.instance, p), untrusted(q));
    EXPECT_EQ(apart_for(*b.instance, q), untrusted(p));
    // The one order there is: a unit at a time.
    Model model;
    Left left_a, left_b;
    const auto step = [&](const Instance& in, std::uint32_t ui) {
      Instance only = in;
      only.units = {in.units[ui]};
      EXPECT_EQ(check_reads(only, 0), "");
      model.execute(only, 0);
      Runner run(*w.td);
      std::string e;
      EXPECT_FALSE(run.run(only, m->ctx, &e).empty()) << e;
      run.release();
    };
    step(*a.instance, 0), step(*b.instance, 0);
    step(*a.instance, 1), leave(*a.instance, model, left_a);
    step(*b.instance, 1), leave(*b.instance, model, left_b);
    EXPECT_EQ(left_a.picture, want.picture);
    EXPECT_EQ(left_b.picture, want.picture);
    left_a.stored.merge(left_b.stored);
    EXPECT_EQ(left_a.stored, want.stored);

    const auto late = make_of(w, linked(*w.snap, 2, true), 2, {});
    Model after;
    const Instantiated first = answered(*late, {{link(0), kPermitted}});
    ASSERT_TRUE(first.instance) << first.error;
    run_through(w, *late, *first.instance, after);
    for (const bool trusted : {false, true}) {
      const Instantiated reads = answered(*late, {{link(0), trusted ? kReadTrusted : kReadUntrusted}, {link(1), kPermitted}});
      ASSERT_TRUE(reads.instance) << reads.error;
      EXPECT_EQ(units_of(*late, *reads.instance), trusted ? "rv.link.1" : "rv.link.1 | ");
      if (trusted) EXPECT_EQ(run_through(w, *late, *reads.instance, after).picture, want.picture);
    }
  }
}

// One verdict holds sixteen capacities, and a unit that hosts has one. A frame whose own works could report more hosts
// nothing, whichever of them are published: a kept one's capacity counts, and so does one of a view drawn again for its
// ids alone. At sixteen everything is hosted.
TEST(HostingChoice, AFrameOfMoreCapacitiesThanAVerdictHoldsHostsNothing) {
  constexpr std::uint32_t kMost = kMaxCapacitiesPerSegment;
  const std::string why = "the frame's unit, one segment where it hosts, could report " + std::to_string(kMost + 1) +
                          " capacities, past the " + std::to_string(kMost) + " a verdict holds (kMaxCapacitiesPerSegment)";
  for (const DeviceClass cls : kBoth) {
    SCOPED_TRACE(gpu::className(cls));
    Options o;
    o.links = kMost + 1, o.links_judged = true, o.fuse = true;
    RWorld w(cls, o);
    for (const std::uint32_t links : {kMost, kMost + 1})
      for (const bool one_kept : {false, true}) {
        SCOPED_TRACE(std::to_string(links) + " links" + (one_kept ? ", one kept" : ""));
        Wishes wishes, own;
        for (std::uint32_t k = one_kept; k < links; ++k) wishes[link(k)] = kPermitted, own[link(k)] = kOwnUnit;
        const auto frame = [&] { return linked(*w.snap, links, false, 2, false, true); };  // a match under them
        const auto m = make_of(w, frame(), 2, {}), s = make_of(w, frame(), 2, {});
        const Instantiated in = answered(*m, wishes), separate = answered(*s, own);
        ASSERT_TRUE(in.instance) << in.error;
        ASSERT_TRUE(separate.instance) << separate.error;
        const bool fits = links == kMost;
        const Instance& I = *in.instance;
        ASSERT_EQ(I.units.size(), fits ? 1 : wishes.size() + 1);
        EXPECT_EQ(I.chains.size(), 1u);
        EXPECT_EQ(I.units.back().products.size(), fits ? wishes.size() : 0u);
        for (const auto& [kind, wish] : wishes) EXPECT_EQ(apart_for(I, product_of(*m, kind)), fits ? "" : why) << kind;
        if (!fits) {  // the very instance separate units give, but for what it reports
          Instance quiet = I;
          EXPECT_EQ(quiet.reports.size(), wishes.size());
          quiet.reports.clear();
          EXPECT_EQ(quiet.print(), separate.instance->print());
          EXPECT_EQ(quiet.capacities, separate.instance->capacities);
          EXPECT_EQ(quiet.settled, separate.instance->settled);
          EXPECT_EQ(quiet.works.size(), separate.instance->works.size());
        }
        Model a, b;
        const Left left = run_through(w, *m, I, a), want = run_through(w, *s, *separate.instance, b);
        EXPECT_EQ(left.picture, want.picture);
        EXPECT_EQ(left.stored, want.stored);
        EXPECT_EQ(left.stored.size(), wishes.size());
      }
    // Sixteen links and the views read: the frame draws a view only for its ids, which adds the views' capacity.
    Options v = o;
    v.judged = true;
    RWorld x(cls, v);
    for (const bool ids : {false, true}) {
      const auto m = make_of(x, linked(*x.snap, kMost, false, 2, ids), 2, {});
      Wishes wishes{{"engine.view3d", kReadTrusted}};
      for (std::uint32_t k = 0; k < kMost; ++k) wishes[link(k)] = kPermitted;
      const Instantiated in = answered(*m, wishes);
      ASSERT_TRUE(in.instance) << in.error;
      EXPECT_EQ(in.instance->units.size(), ids ? kMost + 1 : 1u);
      EXPECT_EQ(apart_for(*in.instance, product_of(*m, link(0))), ids ? why : "");
    }
    // One link fewer fits with the ids, and the works are those of the frame that keeps its links: each made once.
    const auto one = [&](Wish links) {
      const auto m = make_of(x, linked(*x.snap, kMost - 1, false, 2, true), 2, {});
      Wishes wishes{{"engine.view3d", kReadTrusted}};
      for (std::uint32_t k = 0; k + 1 < kMost; ++k) wishes[link(k)] = links;
      return answered(*m, wishes);
    };
    const Instantiated kept = one({}), hosts = one(kPermitted);
    ASSERT_TRUE(kept.instance) << kept.error;
    ASSERT_TRUE(hosts.instance) << hosts.error;
    ASSERT_EQ(hosts.instance->units.size(), 1u);
    EXPECT_EQ(hosts.instance->units[0].products.size(), kMost - 1);
    EXPECT_EQ(hosts.instance->works.size(), kept.instance->works.size());
    EXPECT_EQ(hosts.instance->capacities, kept.instance->capacities);
  }
}

// A retry chooses again. Eight hosted views, one of which overflows and all of which are rejected; meanwhile another
// frame made the first of them. Where the retry reads it trusted it hosts the seven, and where it does not, each has a
// unit of its own, on a frame of its own. The picture is that of a frame that fitted at once.
TEST(HostingChoice, ARetryHostsOnlyByWhatItReads) {
  for (const DeviceClass cls : kBoth)
    for (const bool trusted : {false, true}) {
      SCOPED_TRACE(std::string(gpu::className(cls)) + (trusted ? ", trusted" : ", not trusted"));
      Options o;
      o.judged = true;
      RWorld w(cls, o);
      const auto kept = make_how(w, Shape{}, How::Kept, {});
      ASSERT_TRUE(kept->in.instance) << kept->in.error;
      Model once;
      once.execute(*kept->in.instance, 0);
      const auto m = make_how(w, Shape{}, How::Hosted, kEveryView);
      ASSERT_TRUE(m->in.instance) << m->in.error;
      const std::uint32_t first = *products_of(*m->planned.plan, 8, {0}).begin();
      const ir::Hash key = m->in.instance->answers[first].key;
      Model model;
      const auto hosting = m->resolver->by;
      const auto permits = m->resolver->own_unit;
      bool nested = false;
      Instantiated other;
      m->resolver->by = [&](const ProductRequest& r) {
        if (nested) return r.key == key ? Answer::Publish : Answer::Keep;
        if (r.key != key) return hosting(r);
        if (!other.instance) {
          nested = true;
          other = instantiate(m->ctx);
          nested = false;
          EXPECT_TRUE(other.instance) << other.error;
          if (other.instance) run_through(w, *m, *other.instance, model);
        }
        return Answer::Read;
      };
      m->resolver->trusted = [&](const ProductRequest&) { return trusted; };
      const Attempts a = until_it_fits(w, *m, {0, 0, 0, 500, 0, 0, 0, 0}, &model);
      EXPECT_TRUE(a.fits);
      ASSERT_EQ(a.retries, 1u);
      const Instance& I = *a.made[0].instance;
      ASSERT_EQ(I.units.size(), trusted ? 1u : 8u);
      EXPECT_EQ(I.units.back().products, trusted ? products_of(*m->planned.plan, 8, {1, 2, 3, 4, 5, 6, 7}) : std::vector<std::uint32_t>{});
      for (const Unit& u : I.units) {
        EXPECT_EQ(u.continues, u.kind == Unit::Kind::Frame ? std::optional<std::uint32_t>(0) : std::nullopt);
        for (const gpu::SlotDecl& d : u.graph.slots) EXPECT_FALSE(d.carried);
      }
      EXPECT_EQ(apart_for(I, products_of(*m->planned.plan, 8, {3})[0]).find("which is not trusted yet") != std::string::npos, !trusted);
      EXPECT_EQ(model.result, once.result);
    }
}

// A retry's units carry each its own, so a unit made by the choice may come to nodes the frame's did not, and leave some
// it did. After a frame that kept everything and carries the first link, the second has a unit of its own (the third's
// reads it), which draws the first again and is the first to ask for the views. After a unit of the second link's own,
// which carries the first link, the frame's walk asks for the views under it, and then no unit comes to them: they were
// promised, so each is made. Either way every published product has a unit and the picture is the same.
TEST(HostingChoice, ARetrysUnitsComeToWhatTheirCarriesLeave) {
  for (const DeviceClass cls : kBoth)
    for (const bool separate : {false, true}) {
      SCOPED_TRACE(std::string(gpu::className(cls)) + (separate ? ", from its own unit" : ", from the frame's"));
      Options o;
      o.links = 3, o.links_judged = true;  // the views are recycled, so no attempt leaves one to carry
      RWorld w(cls, o);
      const auto alone = make_of(w, linked(*w.snap, 3, true), 2, {});
      ASSERT_TRUE(alone->in.instance) << alone->in.error;
      Model once;
      const Left want = run_through(w, *alone, *alone->in.instance, once);
      const auto m = make_of(w, linked(*w.snap, 3, true), 2, {});
      const Instantiated one = answered(*m, separate ? Wishes{{link(1), kOwnUnit}} : Wishes{});
      ASSERT_TRUE(one.instance) << one.error;
      const Instance& I = *one.instance;
      ASSERT_EQ(I.units.size(), separate ? 2u : 1u);
      // The second link overflows, in the segment after the first link's.
      Runner run(*w.td);
      run.pipelined = true;
      std::optional<std::uint32_t> cut;
      run.before = [&](std::uint32_t ui, std::uint32_t seg, gpu::Recording& rec) {
        if (ui) return;
        for (const JudgedSegment& j : I.units[0].judged)
          if (j.segment == seg && I.works[j.work].implementation == link(1)) {
            cut = seg;
            run.words(rec, j.readbacks[0], gpu::BumpCounterWords{5, 0, 0, 0});
          }
      };
      std::string e;
      const std::vector<UnitOutcome> out = run.run(I, m->ctx, &e);
      ASSERT_FALSE(out.empty()) << e;
      ASSERT_TRUE(cut);
      EXPECT_GT(*cut, 0u);
      Model model;
      model.execute(I, 0, *cut + 1);
      const auto carried_words = model.frame;
      const Wishes wishes{{link(1), kPermitted}, {link(2), kOwnUnit}, {"engine.view3d", kPermitted}};
      const auto of = [&](const ProductRequest& r) {
        const auto it = wishes.find(kind_of(*m, r));
        return it == wishes.end() ? Wish{} : it->second;
      };
      m->resolver->by = [&](const ProductRequest& r) { return of(r).answer; };
      m->resolver->own_unit = [&](const ProductRequest& r) { return of(r).own_unit; };
      m->resolver->asked.clear();
      const Instantiated rt = retry(I, out, m->ctx);
      ASSERT_TRUE(rt.instance) << rt.error;
      EXPECT_EQ(units_of(*m, *rt.instance), "engine.view3d | engine.view3d | rv.link.1 | rv.link.2 | ");
      std::set<ir::Hash> asked;
      for (const ProductRequest& r : m->resolver->asked) EXPECT_TRUE(asked.insert(r.key).second) << r.label << " asked twice";
      EXPECT_EQ(asked.size(), 4u);
      for (const ProductAnswer& a : rt.instance->answers)
        if (a.asked && a.answer == Answer::Publish) EXPECT_TRUE(a.unit);
      std::uint32_t untouched = 0;
      for (const std::string& r : rt.instance->reports) untouched += r.find("the frame's unit does not come to it") != std::string::npos;
      EXPECT_EQ(untouched, separate ? 2u : 0u);
      // What an earlier walk came to and the last did not (the first link, which the second's unit carries) is no work.
      std::set<std::uint32_t> held;
      for (const Unit& u : rt.instance->units) held.insert(u.works.begin(), u.works.end());
      EXPECT_EQ(rt.instance->works.size(), held.size());
      for (std::uint32_t ui = 0; ui < rt.instance->units.size(); ++ui) {
        const Unit& u = rt.instance->units[ui];
        EXPECT_EQ(check_unit(u, cls), "");
        EXPECT_EQ(u.continues.has_value(), u.kind == Unit::Kind::Frame || (separate && u.product == product_of(*m, link(1))));
        if (u.continues == std::optional<std::uint32_t>(0)) model.frame = carried_words;
        model.execute(*rt.instance, ui);
      }
      EXPECT_EQ(model.result, want.picture);
      run.before = nullptr;
      const std::vector<UnitOutcome> done = run.run(*rt.instance, m->ctx, &e);
      ASSERT_FALSE(done.empty()) << e;
      for (const UnitOutcome& x : done) EXPECT_FALSE(cutoff(x));
      run.release();
    }
}

}  // namespace
}  // namespace palladion::graph
