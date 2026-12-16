// K equal chunks of one pass (chunk_runs.h).
#include "chunk_runs.h"

#include <algorithm>
#include <chrono>
#include <thread>

#include "kinds.h"
#include "palladion/graph/registry.h"

namespace palladion::graph::check {

ChunkKernels chunk_kernels(const Exec& base, const RunStage& stage, std::uint32_t max_chunks, std::string* error,
                           RunCosts costs) {
  ChunkKernels k;
  k.stage = stage;
  k.max_chunks = std::max<std::uint32_t>(max_chunks, 1);
  k.taps = stage.kind == "g.run.filter" ? filter_taps(stage.radius) : 1;
  // A chunk's variable estimate (rows x width x taps x texel_ps) is twice the whole passes' (width x chunks x rows x
  // 500 ps) at max_chunks, so the bound that holds one chunk holds g.source and g.encode whole.
  const std::uint64_t whole_ps = placeholder_cost().counts.at(0).price.value() / 1000;
  k.texel_ps = (2 * std::uint64_t(k.max_chunks) * whole_ps + k.taps - 1) / k.taps;
  k.exec = runs_exec(base, error, k.texel_ps, costs);
  return k;
}

std::uint64_t chunk_bound_ns(const ChunkKernels& k, std::uint32_t width, std::uint32_t rows) {
  const unsigned __int128 ps =
      (unsigned __int128)placeholder_cost().fixed.value() / 1000 + (unsigned __int128)rows * width * k.taps * k.texel_ps;
  const unsigned __int128 ns = (ps + 999) / 1000;  // at(rows) within it; at(rows + 1) is a whole row above it
  return ns > kDispatchNsCeiling ? 0 : std::uint64_t(ns);
}

std::uint32_t chunk_rows_ceiling(const ChunkKernels& k, std::uint32_t width) {
  const std::uint64_t per_row = std::uint64_t(width) * k.taps * k.texel_ps;
  const std::uint64_t room = kDispatchNsCeiling * 1000 - placeholder_cost().fixed.value() / 1000;
  return per_row ? std::uint32_t(std::min<std::uint64_t>(room / per_row, 1u << 20)) : 0;
}

Run chunk_run(const ChunkKernels& k, const ChunkRun& c, const std::string& name, ChunkBrackets b, std::string* error) {
  Run r;
  r.name = name;
  if (c.chunks == 0 || c.rows == 0 || c.width == 0 || c.chunks > k.max_chunks) {
    if (error) *error = name + ": " + std::to_string(c.chunks) + " chunks, not 1 to " + std::to_string(k.max_chunks);
    return r;
  }
  const std::uint64_t bound = chunk_bound_ns(k, c.width, c.rows);
  if (!bound) {
    if (error)
      *error = name + ": a chunk of " + std::to_string(c.width) + "x" + std::to_string(c.rows) + " is above dispatch_ns's ceiling of " +
               std::to_string(kDispatchNsCeiling / 1'000'000) + " ms " +
               "at this kernel's figure (at most " + std::to_string(chunk_rows_ceiling(k, c.width)) + " rows)";
    return r;
  }
  std::vector<std::pair<std::string, std::uint64_t>> tuning{{"band_bytes", 0}, {"dispatch_ns", bound}};
  if (b == ChunkBrackets::Once) tuning.push_back({"timed", 1});
  r = run_of(RunChain{name, {k.stage}}, name, c.width, c.height(), std::move(tuning));
  r.time_each_dispatch = b == ChunkBrackets::Each;
  r.time_each_pass = b == ChunkBrackets::PerPass;
  return r;
}

RunGranularity granularity_of(ChunkBrackets b) { return b == ChunkBrackets::PerPass ? RunGranularity::Pass : RunGranularity::Node; }

std::string chunk_structure(const Outcome& o, const ChunkRun& c) {
  if (o.units != 1) return std::to_string(o.units) + " units, not one";
  // One chunk: the stage whole, which the time rule does not cut, so no run of one node is lowered.
  if (c.chunks == 1 && o.runs.empty()) return o.time_cuts ? "a cut where the stage is whole" : "";
  if (o.runs.size() != 1) return std::to_string(o.runs.size()) + " runs, not the stage alone";
  const RunFigure& f = o.runs[0];
  if (!f.alone || f.stages != 1) return "the stage is not a run of one node";
  if (f.bands != c.chunks || f.band_rows != c.rows)
    return std::to_string(f.bands) + " chunks of " + std::to_string(f.band_rows) + " rows, not " +
           std::to_string(c.chunks) + " of " + std::to_string(c.rows);
  if (f.rects.size() != 1 || f.rects[0].size() != c.chunks) return "not one dispatch a chunk";
  for (const RunFigure::Rect& r : f.rects[0])
    if (r.x != 0 || r.width != c.width || r.height != c.rows) return "a chunk not full-width of " + std::to_string(c.rows) + " rows";
  return {};
}

std::vector<StampSite> stamp_sites(const Unit& u) {
  std::vector<StampSite> out(u.passes.size());
  const gpu::PassGraph& g = u.graph;
  for (std::uint32_t s = 0; s < g.segments.size(); ++s) {
    std::int32_t n = 0;
    const gpu::SegmentDecl& sd = g.segments[s];
    for (std::uint32_t l = sd.firstList; l < sd.firstList + sd.listCount && l < g.lists.size(); ++l)
      for (std::uint32_t p = g.lists[l].firstPass; p < g.lists[l].firstPass + g.lists[l].passCount && p < out.size(); ++p) {
        out[p].segment = s;
        if (u.passes[p].kind == PassSite::Kind::Timestamp) out[p].ordinal = n++;
      }
  }
  return out;
}

std::vector<std::uint32_t> segment_stamps(const Unit& u) {
  std::vector<std::uint32_t> out(u.graph.segments.size(), 0);
  const std::vector<StampSite> sites = stamp_sites(u);
  for (std::size_t p = 0; p < sites.size(); ++p)
    if (sites[p].ordinal >= 0 && sites[p].segment < out.size()) ++out[sites[p].segment];
  return out;
}

std::optional<std::uint64_t> stamp_ns(const gpu::Recording& rec, std::uint32_t pass) {
  for (int tries = 0; tries < 200; ++tries) {
    const std::optional<std::uint64_t> v = rec.timestamp(pass);
    if (!v || *v != gpu::kTimestampNotYet) return v;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  return std::nullopt;
}

ChunkTiming time_chunks(const ChunkKernels& k, const ChunkRun& c, const std::string& name) {
  ChunkTiming t;
  std::string e;
  Run r = chunk_run(k, c, name, ChunkBrackets::Once, &e);
  if (!r.build) {
    t.error = e;
    return t;
  }
  bool seen = false;
  r.waited = [&](const gpu::Device&, const Instance& I, std::uint32_t, const gpu::Recording& rec) {
    const Unit& u = I.units.back();
    const std::vector<StampSite> sites = stamp_sites(u);
    t.stamps = segment_stamps(u);
    // The stage's passes, the K chunks: all between one opening stamp and the next stamp.
    std::optional<std::uint32_t> open, close;
    std::uint32_t inside = 0, chunks = 0;
    for (std::uint32_t p = 0; p < u.passes.size(); ++p) {
      const PassSite& ps = u.passes[p];
      if (ps.kind != PassSite::Kind::Work || ps.work >= I.works.size() || I.works[ps.work].implementation != k.stage.kind)
        continue;
      ++chunks;
      if (!open) {
        for (std::uint32_t q = p; q-- > 0;)
          if (u.passes[q].kind == PassSite::Kind::Timestamp) {
            open = q;
            break;
          }
        for (std::uint32_t q = p + 1; q < u.passes.size(); ++q)
          if (u.passes[q].kind == PassSite::Kind::Timestamp) {
            close = q;
            break;
          }
      }
      if (open && close && p > *open && p < *close) ++inside;
    }
    seen = true;
    if (!open || !close) {
      t.error = name + ": the chunks have no bracket of their own";
      return;
    }
    if (chunks != c.chunks || inside != chunks || sites[*open].segment != sites[*close].segment) {
      t.error = name + ": " + std::to_string(inside) + " of " + std::to_string(chunks) + " chunk dispatches inside one bracket, not " +
                std::to_string(c.chunks);
      return;
    }
    t.segment = sites[*open].segment;
    t.open_stamp = std::uint32_t(sites[*open].ordinal);
    const std::optional<std::uint64_t> a = stamp_ns(rec, *open), z = stamp_ns(rec, *close);
    if (a && z && *z >= *a) t.bracket_ns = *z - *a;
  };
  t.outcome = execute(k.exec, r);
  if (!t.outcome.error.empty()) {
    t.error = t.outcome.error;
    return t;
  }
  if (!seen) t.error = name + ": no unit was waited";
  if (t.error.empty()) {
    const std::string s = chunk_structure(t.outcome, c);
    if (!s.empty()) t.error = name + ": " + s;
  }
  return t;
}

}  // namespace palladion::graph::check
