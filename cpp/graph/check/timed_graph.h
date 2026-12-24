// A small graph written by hand and timed on the GPU between two timestamps (C12): graph-cost's kernels and shader-cost's
// shaders (cpp/render/package/tests/shader_cost.cpp).
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "frame_admit.h"
#include "palladion/gpu/gpu.h"
#include "take.h"

namespace palladion::graph::check {

inline constexpr std::uint32_t kTex = gpu::kTexSampled | gpu::kTexStorage | gpu::kTexCopyDst | gpu::kTexCopySrc;

/// A graph of one list and one segment, slots keyed by their index.
struct Graph {
  gpu::PassGraph g;
  std::uint32_t texture(gpu::Format f, std::uint32_t w, std::uint32_t h) {
    gpu::SlotDecl s;
    s.kind = gpu::SlotKind::Texture;
    s.texture = {f, w, h, 1, 1, 1, kTex};
    return add(s);
  }
  std::uint32_t bytes(std::uint64_t n, gpu::Memory m = gpu::Memory::Scratch) {
    gpu::SlotDecl s;
    s.memory = m;
    s.bytes = n;
    return add(s);
  }
  std::uint32_t add(gpu::SlotDecl s) {
    s.key = std::uint32_t(g.slots.size() + 1);
    g.slots.push_back(s);
    return std::uint32_t(g.slots.size() - 1);
  }
  std::uint32_t pass(gpu::PassKind k, std::vector<gpu::UseDecl> uses, std::uint32_t flags = 0) {
    gpu::PassDecl p;
    p.kind = k;
    p.firstUse = std::uint32_t(g.uses.size());
    p.useCount = std::uint32_t(uses.size());
    p.flags = flags;
    g.uses.insert(g.uses.end(), uses.begin(), uses.end());
    g.passes.push_back(p);
    return std::uint32_t(g.passes.size() - 1);
  }
  gpu::PassGraph done() {
    g.lists = {{0, std::uint32_t(g.passes.size())}};
    g.segments = {{0, 1}};
    return g;
  }
};

/// Records a pass of the graph: the case's own calls. Timestamps and copies are recorded by `time_graph`.
using Recorder = std::function<void(gpu::List&, std::uint32_t pass, gpu::PassEncoder* e)>;

/// Runs the graph once: the nanoseconds between its first and last Timestamp pass, judged (take.h, stampInterval), or why there are none. `waits`: the rounds its admission and placement waited for room.
inline Measured<double> time_graph_once(gpu::Device& d, const gpu::PassGraph& g, const Recorder& rec,
                                 const std::function<void(gpu::Frame&)>& stream, std::uint64_t& waits) {
  using M = Measured<double>;
  Admitted adm = admitWaiting(d, d.frameBudget(), d.need(g), "the cost graph");
  waits = adm.waits;
  if (!adm.frame) return M::failed(adm.error);
  std::shared_ptr<gpu::Frame> f = adm.frame;
  std::shared_ptr<gpu::Recording> r;
  struct LetGo {
    std::shared_ptr<gpu::Recording>& r;
    std::shared_ptr<gpu::Frame>& f;
    ~LetGo() {
      r.reset();
      if (f) f->release();
    }
  } let_go{r, f};
  if (stream) stream(*f);
  const Readmit again{&d.frameBudget(), d.need(g), nullptr, stream};
  Recorded recorded = recordWaiting(d, f, g, {}, {}, "the cost graph", &again);
  waits += recorded.waits;
  if (!recorded.rec) return M::failed(recorded.error);
  r = std::move(recorded.rec);
  gpu::List* l = r->list(0);
  std::vector<std::uint32_t> stamps;
  for (std::uint32_t p = 0; p < g.passes.size(); ++p) {
    switch (g.passes[p].kind) {
      case gpu::PassKind::Timestamp:
        l->timestamp(p);
        stamps.push_back(p);
        break;
      case gpu::PassKind::Copy: rec(*l, p, nullptr); break;
      default: {
        gpu::PassEncoder* e = l->compute(p);
        if (!e) break;
        rec(*l, p, e);
        e->end();
      }
    }
  }
  if (!l->end()) return M::failed("the cost graph's list did not end: " + r->refusal());
  if (stamps.size() < 2) return M::failed("the cost graph has fewer than two Timestamp passes");
  const gpu::SegmentRef ref{r, 0};
  // A refused submission has no serial (0): nothing to wait for, and the refusal named.
  const gpu::Serial serial = d.submit({&ref, 1});
  if (!serial) return M::failed("the cost graph's segment was not submitted: " + r->refusal());
  try {
    d.wait(serial);
  } catch (const gpu::SubmissionFailed& e) {
    return M::failed(std::string("the cost graph's segment failed: ") + e.what());
  }
  const Measured<std::uint64_t> t = stampInterval("the cost graph", BracketKind::Work, r->timestamp(stamps.front()),
                                                  r->timestamp(stamps.back()), gpu::kTimestampNotYet);
  if (!t.value) return M::failed(t.error);
  return M::ok(double(*t.value));
}

/// One timed sample of the graph (take.h).
inline Taken<double> time_graph(gpu::Device& d, const gpu::PassGraph& g, const Recorder& rec,
                         const std::function<void(gpu::Frame&)>& stream = {}) {
  return take<double>("a timed graph", [&](std::uint64_t& waits) {
    return time_graph_once(d, g, rec, stream, waits);
  });
}

}  // namespace palladion::graph::check
