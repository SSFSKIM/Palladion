#include "harness.h"
#include "frame_admit.h"
#include "palladion/graph/check/keep_awake.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <exception>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <tuple>
#include <type_traits>

#include "palladion/graph/instance.h"
#include "palladion/graph/plan.h"
#include "palladion/graph/preset.h"

namespace palladion::graph::check {

std::shared_ptr<const RegistrySnapshot> world() {
  static const std::shared_ptr<const RegistrySnapshot> w = [] {
    Registry r;
    register_check(r);
    return r.freeze();
  }();
  return w;
}

std::optional<Exec> make_exec(gpu::Device& device, bool kernels, std::function<void()> settle, std::string* error) {
  Exec e;
  e.device = &device;
  e.kernels = kernels;
  e.settle = std::move(settle);
  e.pipelines = Pipelines::warm(*world(), device, nullptr, error);
  if (!e.pipelines) return std::nullopt;
  return e;
}

namespace {
// Each declaration warm_declarations returns, in its order, with the id of what declares it.
template <class F>
void each_declaration(const RegistrySnapshot& registry, const gpu::Device& device, F&& f) {
  const gpu::DeviceClass cls = device.deviceClass();
  for (const auto& ip : registry.implementations()) {
    const Implementation& i = *ip;
    if (!i.runs_on(cls)) continue;
    if (!std::all_of(i.needs.begin(), i.needs.end(), [&](const Need& n) { return n.holds(device.facts()); })) continue;
    for (const PipelineDecl& d : i.exec.pipelines) f(i.id, d);
  }
  for (const FusedForm* fu : registry.fused_forms())
    if (fu->runs_on(cls))
      for (const PipelineDecl& d : fu->exec.pipelines) f(fu->id, d);
}

// What makes two declarations one pipeline to a device: everything but the label.
bool same_pipeline(const PipelineDecl& a, const PipelineDecl& b) {
  if (a.index() != b.index()) return false;
  if (const auto* x = std::get_if<gpu::ComputePipelineDesc>(&a)) {
    const auto& y = std::get<gpu::ComputePipelineDesc>(b);
    return x->module->id == y.module->id && x->entry == y.entry && x->constants == y.constants;
  }
  if (const auto* x = std::get_if<gpu::TilePipelineDesc>(&a)) {
    const auto& y = std::get<gpu::TilePipelineDesc>(b);
    return x->module->id == y.module->id && x->entry == y.entry && x->colors == y.colors && x->samples == y.samples && x->constants == y.constants && x->each == y.each;
  }
  const auto& x = std::get<gpu::RenderPipelineDesc>(a);
  const auto& y = std::get<gpu::RenderPipelineDesc>(b);
  const auto target = [](const gpu::ColorTargetDesc& c) { return std::tie(c.format, c.blend, c.src, c.dst, c.writeMask); };
  return x.module->id == y.module->id && x.vertex == y.vertex && x.fragment == y.fragment &&
         std::equal(x.colors.begin(), x.colors.end(), y.colors.begin(), y.colors.end(),
                    [&](const auto& c, const auto& e) { return target(c) == target(e); }) &&
         x.depth == y.depth && x.depthCompare == y.depthCompare && x.depthWrite == y.depthWrite && x.samples == y.samples && x.depthBias == y.depthBias && x.depthSlope == y.depthSlope && x.constants == y.constants;
}
}  // namespace

std::vector<PipelineDecl> warm_declarations(const RegistrySnapshot& registry, const gpu::Device& device) {
  std::vector<PipelineDecl> out;
  each_declaration(registry, device, [&](const std::string&, const PipelineDecl& d) { out.push_back(d); });
  return out;
}

std::vector<RepeatedPipeline> repeated_pipelines(const RegistrySnapshot& registry, const gpu::Device& device) {
  std::vector<std::pair<std::string, PipelineDecl>> seen;
  std::vector<RepeatedPipeline> out;
  each_declaration(registry, device, [&](const std::string& owner, const PipelineDecl& d) {
    const auto it = std::find_if(seen.begin(), seen.end(), [&](const auto& s) { return same_pipeline(s.second, d); });
    if (it == seen.end()) {
      seen.push_back({owner, d});
      return;
    }
    std::visit(
        [&](const auto& x) {
          using T = std::decay_t<decltype(x)>;
          if constexpr (!std::is_same_v<T, gpu::RenderPipelineDesc>)
            out.push_back({it->first, owner, x.module->id, x.entry});
          else
            out.push_back({it->first, owner, x.module->id, x.vertex + "/" + x.fragment});
        },
        d);
  });
  return out;
}

std::size_t distinct_modules(const std::vector<PipelineDecl>& decls) {
  std::set<const gpu::ShaderModule*> m;
  for (const PipelineDecl& d : decls) std::visit([&](const auto& x) { m.insert(x.module.get()); }, d);
  return m.size();
}

std::vector<RecordRange> record_ranges(std::uint32_t n, std::uint32_t threads, std::uint32_t max_groups) {
  std::vector<RecordRange> out;
  if (!threads || !max_groups) return out;
  const std::uint64_t per = std::uint64_t(threads) * max_groups;  // records in a full range
  for (std::uint64_t first = 0; first < n; first += per) {
    const std::uint32_t count = std::uint32_t(std::min<std::uint64_t>(per, n - first));
    out.push_back({std::uint32_t(first), count, (count + threads - 1) / threads});
  }
  return out;
}

const std::vector<std::uint8_t>* Outcome::find(RootKind kind, const std::string& node) const {
  for (const Capture& c : captures)
    if (c.kind == kind && (node.empty() || c.node == node)) return &c.bytes;
  return nullptr;
}

std::size_t Outcome::count(const std::string& part) const {
  return std::size_t(std::count_if(passes.begin(), passes.end(), [&](const std::string& p) { return p.find(part) != std::string::npos; }));
}

std::size_t Outcome::fills(const std::string& part) const {
  return std::size_t(std::count_if(passes.begin(), passes.end(), [&](const std::string& p) {
    return p.starts_with("lifetime-fill ") && p.find(part) != std::string::npos;
  }));
}

bool Outcome::uses(const std::string& implementation) const {
  return std::find(implementations.begin(), implementations.end(), implementation) != implementations.end();
}

std::uint64_t differing(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) {
  if (a.size() != b.size()) return std::max(a.size(), b.size()) / 4;
  std::uint64_t n = 0;
  for (std::size_t i = 0; i + 4 <= a.size(); i += 4) n += std::memcmp(a.data() + i, b.data() + i, 4) != 0;
  return n;
}
const float* floats(const std::vector<std::uint8_t>& b) { return reinterpret_cast<const float*>(b.data()); }
const std::uint32_t* words(const std::vector<std::uint8_t>& b) { return reinterpret_cast<const std::uint32_t*>(b.data()); }

namespace {

/// Threads joined when it goes, however the scope is left.
struct Joined {
  std::vector<std::thread> threads;
  Joined() = default;
  Joined(const Joined&) = delete;
  Joined& operator=(const Joined&) = delete;
  ~Joined() {
    for (std::thread& t : threads)
      if (t.joinable()) t.join();
  }
};

class Pick final : public Chooser {
 public:
  explicit Pick(std::uint32_t p) : p_(p) {}
  std::uint32_t choose(std::string_view, std::string_view, std::span<const std::string> m) override {
    return std::min<std::uint32_t>(p_, std::uint32_t(m.size() - 1));
  }

 private:
  std::uint32_t p_;
};

std::optional<ResolvedPreset> preset(const RegistrySnapshot& r, const gpu::Device& d, const Run& run, std::string* error) {
  std::optional<schema::PresetT> p = builtin_preset("preview", r);
  if (!p) {
    *error = "no built-in preset 'preview'";
    return std::nullopt;
  }
  p->settings->output_width = run.width;
  p->settings->output_height = run.height;
  p->settings->shutter_steps = run.shutter_steps;
  for (const auto& [name, value] : run.tuning) {
    auto e = std::make_unique<schema::TuningEntryT>();
    e->name = name;
    e->value = value;
    p->tuning->entries.push_back(std::move(e));
  }
  return resolve_preset(*p, r, d.deviceClass(), d.facts(), error);
}

}  // namespace

std::uint64_t modelled_dependencies(const gpu::PassGraph& g) {
  std::vector<char> unseen(g.slots.size(), 0), reads(g.slots.size(), 0);
  for (std::size_t s = 0; s < g.slots.size(); ++s)
    unseen[s] = g.slots[s].own == gpu::Ownership::SharedDerived && !g.slots[s].produced;
  std::uint64_t n = 0;
  for (const gpu::PassDecl& p : g.passes) {
    bool need = false;
    for (std::uint32_t i = p.firstUse; i < p.firstUse + p.useCount; ++i) {
      const gpu::UseDecl& u = g.uses[i];
      const bool rd = u.access != gpu::Access::Write, wr = u.access != gpu::Access::Read;
      need |= (rd && unseen[u.slot]) || (wr && (unseen[u.slot] || reads[u.slot]));
    }
    if (need) {
      ++n;
      for (std::uint32_t i = p.firstUse; i < p.firstUse + p.useCount; ++i) unseen[g.uses[i].slot] = reads[g.uses[i].slot] = 0;
    }
    for (std::uint32_t i = p.firstUse; i < p.firstUse + p.useCount; ++i) {
      const gpu::UseDecl& u = g.uses[i];
      if (u.access != gpu::Access::Read) unseen[u.slot] = 1;
      if (u.access != gpu::Access::Write) reads[u.slot] = 1;
    }
  }
  return n;
}

Outcome execute(const Exec& ex, const Run& run) {
  Outcome out;
  gpu::Device& dev = *ex.device;
  const std::shared_ptr<const RegistrySnapshot> snapshot = ex.registry ? ex.registry : world();
  const RegistrySnapshot& r = *snapshot;
  const std::uint64_t errors_before = dev.errorCount();
  const auto fail = [&](std::string m) {
    out.error = run.name + ": " + std::move(m);
    out.errors = dev.errorCount() - errors_before;
    return out;
  };
  BuildResult b = run.build(r);
  if (!b.graph) return fail("the graph did not build: " + (b.errors.empty() ? std::string() : b.errors[0].to_string()));
  const Graph& graph = *b.graph;
  std::string e;
  std::optional<ResolvedPreset> pr = preset(r, dev, run, &e);
  if (!pr) return fail("the preset did not resolve: " + e);
  const Canonical canon = canonical(graph);
  const Lowered lowered = lower(canon.shape, *pr, r);
  if (!lowered.plan) return fail("not lowered: " + lowered.error);
  const Plan& plan = *lowered.plan;

  LocalResolver fresh(dev, dev.derivedBudget());
  fresh.policy = ex.policy, fresh.own_unit = ex.own_unit;
  Pick chooser(run.pick);
  CheckFrame frame_data{run.width, run.height};
  InstanceContext ctx;
  ctx.graph = &graph;
  ctx.canonical = &canon;
  ctx.plan = &plan;
  ctx.registry = snapshot;
  ctx.pipelines = ex.pipelines;
  ctx.device = &dev;  // each unit reserves the device's own need for its graph
  ctx.preset = &*pr;
  ctx.resolver = ex.store ? ex.store : &fresh;
  for (std::uint32_t q = 0; q < plan.products.size(); ++q)
    if (plan.products[q].storage == Storage::Shared &&
        std::ranges::find(run.only, plan.nodes[plan.products[q].node].shape.kind) != run.only.end())
      ctx.only.push_back(q);
  if (ctx.only.empty() && !run.only.empty()) return fail("the plan stores no product of the kinds it is to make alone");
  ctx.chooser = &chooser;
  ctx.frame = &frame_data;
  ctx.reuse_scratch = ex.reuse_scratch && run.reuse_scratch;
  ctx.placed_by_lifetime = ex.placed_by_lifetime;
  ctx.time_each_dispatch = run.time_each_dispatch;
  ctx.lifetime_fill = ex.lifetime_fill;
  ctx.time_each_pass = run.time_each_pass;
  ctx.empty_bracket = run.empty_bracket || run.awake;
  ctx.handover_bracket = run.awake != nullptr;
  ctx.bracket_only = run.bracket_only;
  ctx.count_dispatches = run.count_dispatches;
  // The counts land per unit and pass; the vectors are sized once the instance is made, before anything is recorded.
  std::vector<std::vector<std::uint32_t>>* counts = run.recorded.get();
  if (counts) {
    counts->clear();
    ctx.recorded_dispatches = [counts](std::uint32_t u, std::uint32_t p, std::uint64_t n) {
      if (u < counts->size() && p < (*counts)[u].size()) (*counts)[u][p] = std::uint32_t(n);
    };
  }
  Instantiated inst = instantiate(ctx);
  if (counts && inst.instance) {
    counts->resize(inst.instance->units.size());
    for (std::size_t u = 0; u < counts->size(); ++u) (*counts)[u].assign(inst.instance->units[u].passes.size(), 0);
  }
  if (!inst.instance) {
    out.refusal = inst.refusal;
    if (inst.refusal && inst.refusal->node < plan.nodes.size()) out.refused_kind = plan.nodes[inst.refusal->node].shape.kind;
    return fail("not instantiated: " + inst.error);
  }
  const Instance& I = *inst.instance;
  if (run.inspect_only) {
    run.inspect_only(I);
    return out;
  }
  for (std::uint32_t c : I.chains) out.chains.push_back(plan.chains[c].id);
  for (const Work& w : I.works)
    for (const PassCut& c : w.cuts) out.time_cuts += c.axis != PassCut::Axis::None && c.most < c.extent;
  for (const Work& w : I.works) {
    out.implementations.push_back(w.implementation);
    out.kinds.push_back(w.chain >= 0 ? std::string() : plan.nodes[w.node].shape.kind);
  }
  out.units = std::uint32_t(I.units.size());
  std::uint64_t gpu_start = 0, gpu_end = 0;

  // The roots this run reads back: per Output and Ids root, its product's pieces in the frame unit.
  struct Want {
    RootKind kind;
    std::string node;
    std::vector<std::uint32_t> slots;  // in part order
  };
  for (std::uint32_t ui = 0; ui < I.units.size(); ++ui) {
    const Unit& u = I.units[ui];
    const bool frame_unit = u.kind == Unit::Kind::Frame;
    std::vector<Want> wants;
    out.dependencies += modelled_dependencies(u.graph);
    out.all_passes += u.graph.passes.size();
    for (std::uint32_t ri = 0; ri < u.runs.size(); ++ri) {
      const RunSite& x = u.runs[ri];
      RunFigure f;
      f.unit = ui;
      f.producer = u.kind == Unit::Kind::Producer;
      f.stages = std::uint32_t(x.works.size());
      f.width = x.width, f.height = x.height, f.band_rows = x.band_rows, f.bands = x.bands;
      f.reaches = x.reaches, f.lags = x.lags;
      f.cut_rows = x.cut_rows;
      f.alone = x.run == RunSite::kAlone;
      for (std::uint32_t w : x.works) f.kinds.push_back(plan.nodes[I.works[w].node].shape.kind);
      f.covered.assign(x.works.size(), 0);
      f.rects.resize(x.works.size());
      for (const PassSite& ps : u.passes) {
        if (ps.kind != PassSite::Kind::Work || ps.run != std::int32_t(ri)) continue;
        ++f.passes;
        const auto k = std::find(x.works.begin(), x.works.end(), ps.work);
        if (k == x.works.end()) continue;
        const std::size_t st = std::size_t(k - x.works.begin());
        f.covered[st] += std::uint64_t(ps.region.width) * ps.region.height;
        f.rects[st].push_back({ps.band, ps.region.x, ps.region.y, ps.region.width, ps.region.height});
      }
      for (std::uint32_t q : x.order) {
        std::size_t k = 0;
        while (k < x.works.size() && plan.nodes[I.works[x.works[k]].node].main != q) ++k;
        if (k + 1 >= x.works.size()) continue;
        // After band j's passes of stage k, before stage k + 1's: rows [the earliest stage k + 1 still reads, the end
        // of what stage k has written) are live.
        const std::uint32_t reach = x.reaches[k + 1];
        std::uint64_t ring_rows = 0, written = 0;
        for (std::uint32_t j = 0; j < x.bands; ++j) {
          for (const RunFigure::Rect& r : f.rects[k])
            if (r.band == j) written = std::max<std::uint64_t>(written, std::uint64_t(r.y) + r.height);
          std::uint64_t need = x.height;
          for (const RunFigure::Rect& r : f.rects[k + 1])
            if (r.band >= j) need = std::min<std::uint64_t>(need, r.y >= reach ? r.y - reach : 0);
          if (written > need) ring_rows = std::max(ring_rows, written - need);
        }
        ring_rows = std::min<std::uint64_t>(ring_rows, x.height);
        ++f.elided;
        for (std::uint32_t s = 0; s < u.slots.size(); ++s) {
          const SlotSite& site = u.slots[s];
          if (site.role != SlotSite::Role::Product || site.shadow || site.index != q) continue;
          const gpu::SlotDecl& d = u.graph.slots[s];
          const std::uint64_t b = d.kind == gpu::SlotKind::Texture ? gpu::textureBytes(d.texture) : d.bytes;
          f.elided_bytes += b;
          f.ring_bytes += x.height ? b / x.height * ring_rows : 0;
        }
      }
      out.runs.push_back(std::move(f));
    }
    if (frame_unit) {
      out.passes = u.labels.passes;
      for (std::size_t s = 0; s < u.slots.size(); ++s) {
        if (u.slots[s].role != SlotSite::Role::Own) continue;
        out.own_textures += u.graph.slots[s].kind == gpu::SlotKind::Texture;
        out.own_byte_slots += u.graph.slots[s].kind == gpu::SlotKind::Bytes;
      }
      out.lists = std::uint32_t(u.graph.lists.size());
      out.segments = std::uint32_t(u.graph.segments.size());
      for (const gpu::PassDecl& p : u.graph.passes) out.no_address += (p.flags & gpu::kPassNoAddress) != 0;
      for (const Root& root : plan.roots) {
        if (root.kind == RootKind::CacheWrite || I.only) continue;
        const std::optional<std::uint32_t> q = root.kind == RootKind::Ids ? plan.nodes[root.node].ids : plan.nodes[root.node].main;
        if (!q) return fail("a root has no product");
        Want w{root.kind, plan.nodes[root.node].shape.kind, {}};
        std::vector<std::pair<std::pair<std::uint32_t, std::uint32_t>, std::uint32_t>> found;
        for (std::uint32_t s = 0; s < u.slots.size(); ++s) {
          const SlotSite& site = u.slots[s];
          if (site.role == SlotSite::Role::Product && !site.shadow && site.index == *q) found.push_back({{site.component, site.part}, s});
        }
        std::sort(found.begin(), found.end());
        for (const auto& f : found) {
          if (u.graph.slots[f.second].memory != gpu::Memory::Readback) return fail("a root's slot is not in Readback memory");
          w.slots.push_back(f.second);
        }
        if (w.slots.empty()) return fail("a root has no slot in the frame unit");
        wants.push_back(std::move(w));
      }
    }

    // The instance's reservation: Device::need of its graph (InstanceContext::device).
    // A Wait waits for room and retries (frame_admit.h); a timed reading that spans the wait is the caller's to refuse (take.h).
    Admitted adm = admitWaiting(dev, dev.frameBudget(), u.reservation, "unit " + std::to_string(ui));
    out.room_waits += adm.waits;
    if (!adm.frame) return fail(adm.error);
    std::shared_ptr<gpu::Frame> frame = adm.frame;
    // Every exit below lets the frame and the recording go, after whatever was submitted has completed: the instance and
    // the Pipelines set (ctx.pipelines, held by `ex`) outlive the wait on every submission made from them (N2's rule).
    // An exception between the recording and its wait (an allocation, a thread not started) takes the same path, through
    // `settled` below, in this order: the recording threads joined (their scope is inside), every submission completed,
    // then the recording and the frame let go.
    std::shared_ptr<gpu::Recording> rec;
    gpu::Serial last = 0;
    std::vector<gpu::Serial> serials;  // this unit's submissions, whose waited Completions carry the GPU intervals
    bool finished = false;
    const auto finish = [&](std::string m) {
      finished = true;
      if (rec && rec->state() == gpu::RecordingState::Recording) rec->drop();
      if (ex.settle) ex.settle();
      else if (last) {
        try {
          dev.wait(dev.mark());
        } catch (const gpu::SubmissionFailed&) {
        }
      }
      rec.reset();
      if (frame) frame->release();
      frame.reset();
      return m.empty() ? std::string() : "unit " + std::to_string(ui) + ": " + m;
    };
    struct Settled {
      std::function<void()> run;
      ~Settled() { run(); }
    } settled{[&] {
      if (!finished) finish({});
    }};
    if (run.awake && u.graph.segments.size() != 1)
      return fail(finish("keep-awake requires one measured submission per unit"));
    {
      // A stream region's or a placement's Wait waits and retries; a LoansEnd ends the frame and readmits it without
      // loans, prepared again (frame_admit.h, prepareWaiting, recordWaiting): `frame` is then the readmitted one.
      const PrepareUnit unit{&I, ui, &ctx};
      const Readmit again{&dev.frameBudget(), u.reservation, &unit, {}};
      const Prepared p = prepareWaiting(dev, frame, unit, "unit " + std::to_string(ui), &again);
      out.room_waits += p.waits;
      if (!p.prepared) return fail(finish(p.error));
      Recorded r = recordWaiting(dev, frame, u.graph, u.bindings, u.labels, "unit " + std::to_string(ui), &again);
      out.room_waits += r.waits;
      if (!r.rec) return fail(finish(r.error));
      rec = std::move(r.rec);
    }

    // The hook copies each wanted slot's bytes once readable (the segment holding its last write, or a later one).
    struct Taken {
      std::mutex m;
      std::uint32_t segments = 0;
      std::vector<std::vector<std::vector<std::uint8_t>>> bytes;  // per want, per slot
    };
    auto taken = std::make_shared<Taken>();
    taken->bytes.resize(wants.size());
    for (std::size_t k = 0; k < wants.size(); ++k) taken->bytes[k].resize(wants[k].slots.size());
    gpu::Recording* raw = rec.get();
    rec->onSegment([taken, raw, wants](gpu::SegmentEvent& ev) {
      std::lock_guard<std::mutex> l(taken->m);
      // No interval here: the hook's completion carries none (the core fills a submission's interval after its hooks
      // have run), so the GPU time is read from each submission's waited Completion below.
      ++taken->segments;
      for (std::size_t k = 0; k < wants.size(); ++k)
        for (std::size_t s = 0; s < wants[k].slots.size(); ++s) {
          if (!taken->bytes[k][s].empty()) continue;
          std::span<const std::byte> b = raw->readback(wants[k].slots[s]);
          taken->bytes[k][s].assign(reinterpret_cast<const std::uint8_t*>(b.data()),
                                    reinterpret_cast<const std::uint8_t*>(b.data()) + b.size());
        }
    });

    for (std::uint32_t s = 0; s < u.graph.segments.size(); ++s) {
      const gpu::SegmentDecl& sd = u.graph.segments[s];
      std::vector<std::string> errs(sd.listCount);
      // Each list by instance.h's record_list (the Recording role), on a thread of its own when asked.
      const auto record_one = [&](std::uint32_t l, std::string& err) {
        std::string x;
        if (!record_list(I, ui, l, *rec, dev, ctx, &x)) err = x.empty() ? "list " + std::to_string(l) + " was refused" : x;
      };
      const auto recording_began = std::chrono::steady_clock::now();
      if (run.threads && sd.listCount > 1) {
        // Every started worker is joined on every exit, a failure to start a later one included (a joinable thread
        // destroyed unjoined would end the process before `settled` could drain the recording); a worker's exception
        // is caught on its thread and handed to this one as its list's error.
        Joined workers;
        workers.threads.reserve(sd.listCount);
        for (std::uint32_t l = 0; l < sd.listCount; ++l)
          workers.threads.emplace_back([&, l] {
            try {
              record_one(sd.firstList + l, errs[l]);
            } catch (const std::exception& x) {
              errs[l] = "list " + std::to_string(sd.firstList + l) + " threw: " + x.what();
            } catch (...) {
              errs[l] = "list " + std::to_string(sd.firstList + l) + " threw";
            }
          });
      } else {
        for (std::uint32_t l = 0; l < sd.listCount; ++l) record_one(sd.firstList + l, errs[l]);
      }
      out.record_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - recording_began).count();
      for (const std::string& x : errs)
        if (!x.empty()) return fail(finish(x));
      const gpu::SegmentRef ref{rec, s};
      // The filler is admitted and recorded while this unit's frame is held (frame_admit.h, HeldOthers).
      const gpu::Serial serial =
          run.awake ? run.awake->execute({&ref, 1}, HeldOthers{1, frame->reserved()}, e, &out.room_waits)
                    : dev.submit({&ref, 1});
      if (!serial && run.awake) return fail(finish(e));
      if (!serial) return fail(finish("segment " + std::to_string(s) + " was not submitted: " + rec->refusal()));
      last = serial;
      serials.push_back(serial);
    }
    std::string waited;
    if (!run.awake) {
      try {
        if (ex.settle) ex.settle();
        else dev.wait(last);
      } catch (const gpu::SubmissionFailed& f) {
        waited = std::string("submission ") + gpu::outcomeName(f.outcome) + ": " + f.what();
      }
    }
    if (!waited.empty()) return fail(finish(waited));
    if (run.waited) run.waited(dev, I, ui, *rec);
    // With `timed`: each bracket's interval, from its two Timestamp passes (gpu.h, Recording::timestamp), and the
    // estimates of the Work passes between them. A timestamp the device has not answered yet is asked again, briefly.
    {
      std::optional<std::size_t> open;
      TimedNode t;
      const auto stamp = [&](std::uint32_t p) -> std::optional<std::uint64_t> {
        for (int tries = 0; tries < 200; ++tries) {
          const std::optional<std::uint64_t> v = rec->timestamp(p);
          if (!v || *v != gpu::kTimestampNotYet) return v;
          std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return std::nullopt;
      };
      std::optional<std::uint64_t> began;
      for (std::uint32_t p = 0; p < u.passes.size(); ++p) {
        const PassSite& ps = u.passes[p];
        if (ps.kind == PassSite::Kind::Timestamp) {
          if (!open) {
            open = p;
            t = TimedNode{};
            t.unit = ui;
            began = stamp(p);
          } else {
            const std::optional<std::uint64_t> ended = stamp(p);
            if (began && ended && *ended >= *began) t.measured_ns = *ended - *began;
            out.timed.push_back(t);
            open.reset();
          }
          continue;
        }
        if (!open || ps.kind != PassSite::Kind::Work) continue;
        if (t.label.empty()) t.label = u.labels.passes[p];
        ++t.passes;
        if (ps.estimated) ++t.estimated, t.estimate_ps += ps.estimate_ps;
      }
    }
    // Each submission's GPU interval (DeviceOptions::submissionTiming) from the Completion its wait returns, by serial:
    // all have completed, so each wait returns at once.
    for (const gpu::Serial sv : serials) {
      gpu::Completion c;
      try {
        c = ex.completion ? ex.completion(sv) : dev.wait(sv);
      } catch (const gpu::SubmissionFailed& f) {
        return fail(finish(std::string("submission ") + gpu::outcomeName(f.outcome) + ": " + f.what()));
      }
      if (c.gpuEndNs > c.gpuStartNs) {
        ++out.segments_timed;
        out.gpu_ns += c.gpuEndNs - c.gpuStartNs;
        if (!gpu_start || c.gpuStartNs < gpu_start) gpu_start = c.gpuStartNs;
        gpu_end = std::max(gpu_end, c.gpuEndNs);
      }
    }
    {
      std::lock_guard<std::mutex> l(taken->m);
      out.segments_run += taken->segments;
      for (std::size_t k = 0; k < wants.size(); ++k) {
        Capture c{wants[k].kind, wants[k].node, {}};
        for (const auto& part : taken->bytes[k]) {
          if (part.empty()) return fail(finish("a root's bytes were never readable"));
          c.bytes.insert(c.bytes.end(), part.begin(), part.end());
        }
        out.captures.push_back(std::move(c));
      }
    }
    finish({});
  }
  out.gpu_span_ns = gpu_end > gpu_start ? gpu_end - gpu_start : 0;
  out.errors = dev.errorCount() - errors_before;
  if (out.errors) out.error = run.name + ": " + std::to_string(out.errors) + " backend error(s)";
  return out;
}

}  // namespace palladion::graph::check
