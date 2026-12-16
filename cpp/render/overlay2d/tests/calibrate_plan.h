// The stamp-free calibration sitting's plan (pld-overlay2d-sweep's Overlay2dSweep, N3's graph/check/calibrate.h), and
// what the CPU knows of it before any device runs: each point's frame, its cut, and the run-sum charged columns the
// fit reads (RunTime::columns), computed here the way the instance charges them (PassCut::charged at the dispatches
// each chunk records). pld_overlay2d_test's Overlay2dCalibratePlan cases check the plan on them: every growing shape
// tiles fixed content, the one-dispatch K = 1 runs exist on both lists at several depths, and the columns have full
// rank, so each term the fit calls Calibrated varies independently over the sitting.
//
// A group is one workgroup's tiles: 64 pixel columns by one 4-row tile row at every wide-tile width (64 / wide_w
// tiles), so a frame of 64 gw x 4 r pixels holds gw x r groups, laid row by row. A uniform pattern puts the same work
// in every group, so a growing shape (chunk content fixed, the frame K chunks of it) is a frame of K x g groups cut
// at g groups (the sweep's fixture: 1 ns a group, dispatch_ns = g), each chunk the same content, recording one
// dispatch where the pattern lies in one list.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "palladion/graph/check/calibrate.h"
#include "palladion/graph/check/calibrate_io.h"
#include "palladion/graph/exec.h"
#include "palladion/graph/instance.h"
#include "palladion/render/overlay2d/cost.h"
#include "palladion/render/overlay2d/adapter.h"
#include "palladion/render/overlay2d/node.h"
#include "palladion/render/tier0/thread_pool.h"
#include "sweep_patterns.h"

namespace palladion::render::overlay2d::test {

/// The terms the sitting fits: apple_tile's row (cost.cpp), the fixed term and the group term with its four counts.
inline const std::vector<std::string>& calibration_terms() {
  static const std::vector<std::string> t{"fixed", "unit", kCommands, kDataWords, kDepthThreadCommands,
                                          kDepthThreadDataWords};
  return t;
}
/// The overlay's one calibration spec, shared by the sitting (pld-overlay2d-sweep), the plan's synthetic recovery and
/// any refit of a sitting's points: apple_tile's terms (or `terms`), the resolve's declared dispatches under `form` (the
/// fused form's one; a sitting of the two-dispatch form, as 130048 was, refits under Separate's two), the run id.
inline graph::check::CalibrationSpec overlay_calibration_spec(const std::string& run_id, gpu::DeviceClass device_class,
                                                              std::vector<std::string> terms = calibration_terms(),
                                                              ResolveForm form = ResolveForm::Fused) {
  graph::check::CalibrationSpec spec;
  spec.terms = std::move(terms);
  spec.dispatches = form_dispatches(form);  // the resolve's Cost::dispatches under the form the sitting measured
  spec.run_id = run_id;
  spec.device_class = device_class;
  return spec;
}

/// Every fit of the overlay's sitting, by name, for the run and the class: "row" (apple_tile's terms) and "no-depth"
/// (the same without the depth terms, printed beside it). The sitting writes them into its artifact and the refit
/// (pld-overlay2d-refit) rebuilds them through this one function, so a refit refuses a spec the sitting did not use.
inline std::vector<graph::check::NamedSpec> overlay_calibration_specs(const std::string& run_id,
                                                                      gpu::DeviceClass device_class,
                                                                      ResolveForm form = ResolveForm::Fused) {
  return {{"row", overlay_calibration_spec(run_id, device_class, calibration_terms(), form)},
          {"no-depth", overlay_calibration_spec(run_id, device_class, {"fixed", "unit", kCommands, kDataWords}, form)}};
}

/// The counts the fixture Cost names at 0 ps (the terms past "fixed" and "unit"), so a run's columns carry them.
inline std::vector<std::string> calibration_counts() {
  const auto& t = calibration_terms();
  return {t.begin() + 2, t.end()};
}

/// The sweep's fixture Cost (both classes, a STAND-IN never taken by production): 1 ns a group, so dispatch_ns = g
/// cuts chunks of g groups; production's counts at 0 ps, so they are charged columns and price nothing; the form's
/// dispatches (the node sets them whatever the row says).
inline constexpr std::uint64_t kSweepUnitPs = 1000;
inline graph::Cost sweep_cost() {
  graph::Cost c;
  c.unit = graph::Cost::Fs::fs(kSweepUnitPs * 1000);
  c.dispatches = form_dispatches(ResolveForm::Fused);
  for (const std::string& n : calibration_counts()) c.counts.push_back({n, graph::Cost::Fs::fs(0)});
  return c;
}

struct CalPoint {
  std::string shape;    // the sweep shape (calibrate.h's SweepPoint::shape): a growing shape's points differ in K alone
  std::string kind;     // grow, split, mixed, mixed-whole, dot
  std::string pattern;  // sweep_patterns.h
  std::uint32_t n = 1;
  int wide_w = 64;
  std::uint32_t width = 0, height = 0;  // pixels
  std::uint64_t chunk_groups = 0;       // the cut: dispatch_ns at the fixture's 1 ns a group
  std::uint32_t k = 0;                  // a tiled shape's K (its chunks); 0: as the frame's groups give
  /// Its intercept at K -> 0 is a reading of B (calibrate.h's growing shape): only shapes whose K = 12 run is short
  /// (well under a millisecond), so timing noise of a percent or two moves it by less than B's factor of 2.
  bool growing = false;
};

/// A growing shape: g groups a chunk, gw groups across (g a multiple of gw), at each K.
struct Grow {
  const char* pattern;
  std::uint32_t n;
  int wide_w;
  std::uint32_t g, gw;
  std::vector<std::uint32_t> ks;
  bool reads_b = false;  // CalPoint::growing
};

inline std::string shape_name(const std::string& kind, const std::string& pattern, std::uint32_t n, int wide_w,
                              const std::string& rest) {
  return kind + "." + pattern + ".n" + std::to_string(n) + ".w" + std::to_string(wide_w) + "." + rest;
}

/// The sitting, one pass over it (the sweep runs it PLD_OVERLAY2D_SWEEP_PASSES times, 2 by default). Chunk sizes keep
/// each chunk well under 6 ms at the mini's per-group times (run 20261215-035603-...-64775: solid 0.04 / 0.09 / 0.3 us a
/// group at n 1 / 8 / 32, stripes 0.13 / 1.6 / 4.3, crossing about 3 and 9 over its band at n 8 and 32); the sweep
/// checks each growing shape's K = 1 run (one chunk) against the cap before its larger K.
inline std::vector<CalPoint> calibration_plan() {
  const std::vector<std::uint32_t> k3{1, 4, 12}, big{1, 2, 4};  // big: the frame grows K x 8,192 groups
  const std::vector<Grow> grows{
      // Tiny chunks, the shapes that read B (K = 12 runs of tens to a few hundred us), on both lists; where the fixed
      // term is most of a run (single charges it once, a run once a dispatch: with large chunks alone the envelope
      // prices it at 0).
      {"solid", 1, 64, 1, 1, k3, true},
      {"solid", 1, 64, 64, 8, k3, true},
      {"solid", 8, 64, 4, 4, k3, true},
      {"stripes", 8, 64, 2, 2, k3, true},
      {"crossing_full", 8, 64, 4, 4, k3, true},
      // Groups alone, and the fixed term against them (g up to 32,768).
      {"solid", 1, 64, 1024, 32, k3},
      {"solid", 1, 64, 8192, 64, big},
      {"solid", 1, 64, 32768, 128, {1, 2, 3}},  // a 4K frame's groups (32,400) in one chunk
      // Commands against their depth: at width 8 a group holds 8 tiles, so 8 times the commands at the same depth.
      {"solid", 8, 64, 256, 16, k3},
      {"solid", 8, 8, 256, 16, k3},
      {"solid", 32, 64, 256, 16, k3},
      {"solid", 32, 8, 256, 16, k3},
      {"solid", 48, 8, 256, 16, k3},  // past production's deepest group (W-math and the scenes: 37 commands)
      // Data words against their depth (stripes read 64 words a group a layer per thread's 2), and the volume terms.
      {"stripes", 1, 64, 1024, 32, k3},
      {"stripes", 8, 64, 256, 16, k3},
      {"stripes", 8, 8, 256, 16, k3},
      {"stripes", 32, 64, 128, 16, k3},
      {"stripes", 32, 8, 128, 16, k3},
      {"stripes", 48, 64, 96, 16, k3},
      // The fragment split and merge path at several depths (crossing_full: every tile of the frame).
      {"crossing_full", 4, 64, 64, 8, k3},
      {"crossing_full", 8, 64, 64, 8, k3},
      {"crossing_full", 8, 8, 64, 8, k3},
      {"crossing_full", 32, 64, 32, 8, k3},
      {"crossing_full", 32, 8, 32, 8, k3},
      // Groups nearly alone with a command in every tile: few words a group (a covered column's 2 a tile).
      {"sparse", 1, 64, 1024, 32, k3},
      {"sparse", 1, 8, 1024, 32, k3},
  };
  std::vector<CalPoint> out;
  for (const Grow& s : grows)
    for (std::uint32_t k : s.ks) {
      CalPoint p;
      p.kind = s.reads_b ? "grow" : "tiled";
      p.pattern = s.pattern;
      p.n = s.n;
      p.wide_w = s.wide_w;
      p.shape = shape_name(p.kind, s.pattern, s.n, s.wide_w, "g" + std::to_string(s.g));
      p.width = 64 * s.gw;
      p.height = 4 * (k * s.g / s.gw);
      p.chunk_groups = s.g;
      p.k = k;
      p.growing = s.reads_b;
      out.push_back(p);
    }
  const auto fixed_frame = [&](const std::string& kind, const char* pattern, std::uint32_t n, int wide_w, std::uint32_t w,
                               std::uint32_t h, std::uint64_t g, const std::string& shape) {
    CalPoint p;
    p.kind = kind;
    p.pattern = pattern;
    p.n = n;
    p.wide_w = wide_w;
    p.shape = shape;
    p.width = w;
    p.height = h;
    p.chunk_groups = g;
    out.push_back(p);
  };
  // One chunk of 64 groups (a frame 512 x 32) at every depth from 1 to 48, on each list (solid: the simple list, no
  // data word; crossing_full and stripes: the complex list, 2 words a thread a layer), so the depth terms are read
  // apart from the fixed one at one volume; and shallow single chunks of many sizes, the fixed term against the groups.
  const auto one_chunk = [&](const std::string& kind, const char* pattern, std::uint32_t n, std::uint32_t g, std::uint32_t gw) {
    CalPoint p;
    p.kind = kind;
    p.pattern = pattern;
    p.n = n;
    p.wide_w = 64;
    p.shape = shape_name(kind, pattern, n, 64, "g" + std::to_string(g));
    p.width = 64 * gw;
    p.height = 4 * (g / gw);
    p.chunk_groups = g;
    p.k = 1;
    out.push_back(p);
  };
  for (std::uint32_t n : {1u, 2u, 4u, 16u, 48u}) one_chunk("depth", "solid", n, 64, 8);
  for (std::uint32_t n : {2u, 16u, 48u}) one_chunk("depth", "crossing_full", n, 64, 8);
  for (std::uint32_t n : {4u, 16u, 48u}) one_chunk("depth", "stripes", n, 64, 8);
  for (std::uint32_t g : {4u, 16u, 256u, 4096u}) one_chunk("shallow", "solid", 1, g, std::min(g, 64u));
  // A fixed total split K ways: only the fixed and per-dispatch terms grow with K.
  for (std::uint32_t k : {4u, 16u, 64u}) {
    fixed_frame("split", "solid", 1, 64, 1920, 1024, 7680 / k, shape_name("split", "solid", 1, 64, "1920x1024"));
    fixed_frame("split", "stripes", 8, 64, 640, 384, 960 / k, shape_name("split", "stripes", 8, 64, "640x384"));
  }
  // Both lists: stripes over the top two fifths, fills below, cut so a chunk crosses the boundary (two dispatches in
  // its record call), and whole (K = 1, one chunk of two dispatches: single's whole-chunk form).
  for (std::uint32_t n : {8u, 32u})
    for (int wide_w : {64, 8}) {
      const std::string shape = shape_name("mixed", "mixed", n, wide_w, "640x360");
      fixed_frame("mixed", "mixed", n, wide_w, 640, 360, 300, shape);
      fixed_frame("mixed-whole", "mixed", n, wide_w, 640, 360, 1u << 20, shape);
    }
  // One pixel in a corner: every other group empty.
  for (int wide_w : {64, 8})
    for (std::uint64_t g : {100u, 900u})  // nine chunks, and the frame whole
      fixed_frame("dot", "dot", 1, wide_w, 640, 360, g, shape_name("dot", "dot", 1, wide_w, "640x360"));
  return out;
}

/// What the CPU knows of a point: its frame's work, its chunks, and their charged columns.
struct CpuPoint {
  std::string error;
  Work work;
  std::uint64_t extent = 0;  // groups
  std::uint32_t chunks = 0;
  std::vector<std::uint32_t> chunk_dispatches;            // per chunk, the list ranges its record call dispatches
  std::vector<std::vector<std::uint64_t>> chunk_columns;  // per chunk, its charged columns at its dispatches
  std::vector<std::vector<std::uint64_t>> chunk_single;   // per chunk, at one dispatch (what PassCut::single charges)
  std::vector<std::uint64_t> run;                         // the run's sums, in calibration_terms' order
};

/// The point's frame built as the node builds its section (its display list, then its strips), cut at chunk_groups, and charged as PassCut does
/// with the fixture's counts (per unit the worst group's, every count here having one), each chunk at the dispatches it
/// records under `form` (fused: one; separate: one per list it reaches).
inline CpuPoint cpu_point(const CalPoint& p, ResolveForm form = ResolveForm::Fused) {
  CpuPoint out;
  try {
    // As pld-overlay2d-strips builds a section: the step's display list, then its strips at the point's width.
    const auto d = pattern(p.pattern, p.n, p.width, p.height);
    static tier0::ThreadPool pool(0);
    static tier0::StripBuilder builder(pool);
    StepList list;
    PathCache cache;
    display_list(*d->overlay[0], 0, d->view->frame_size, int(p.width), int(p.height),
                 [](const ir::Hash&) { return std::span<const std::uint8_t>{}; }, cache, tier0::kFlattenTolerance, list);
    tier0::Config cfg;
    cfg.wide_w = p.wide_w;
    tier0::StripBuffer strips;
    builder.build(list.list, cfg, strips);
    out.work = work_of(strips);
  } catch (const std::exception& e) {
    return out.error = e.what(), out;
  }
  out.extent = std::uint64_t(out.work.simple.groups) + out.work.complex.groups;
  const std::vector<graph::Count> counts = overlay2d::counts(out.work);
  graph::PassCut c;
  c.axis = graph::PassCut::Axis::Own;
  c.extent = out.extent;
  c.estimated = true;
  c.dispatches = form_dispatches(form);
  for (const std::string& name : calibration_counts()) {
    const auto it = std::find_if(counts.begin(), counts.end(), [&](const graph::Count& x) { return x.name == name; });
    if (it == counts.end() || !it->worst) return out.error = "no count " + name + " with a worst unit", out;
    c.terms.push_back({graph::Cost::Fs::fs(0), it->total, *it->worst, it->per_dispatch});
  }
  const std::uint64_t g = std::min<std::uint64_t>(std::max<std::uint64_t>(p.chunk_groups, 1), std::max<std::uint64_t>(out.extent, 1));
  out.run.assign(calibration_terms().size(), 0);
  for (std::uint64_t b = 0; b < out.extent; b += g) {
    const std::uint64_t e = std::min(out.extent, b + g);
    const auto ranges = chunk_ranges(out.work, b, e);
    const std::uint32_t n = form == ResolveForm::Fused ? (ranges.empty() ? 0u : 1u) : std::uint32_t(ranges.size());
    out.chunk_dispatches.push_back(n);
    out.chunk_columns.push_back(c.charged(e - b, n));
    out.chunk_single.push_back(c.charged(e - b, 1));
    for (std::size_t i = 0; i < out.run.size(); ++i) out.run[i] += out.chunk_columns.back()[i];
    ++out.chunks;
  }
  return out;
}

/// The numeric rank of `rows` (each a point's columns), its columns scaled to their largest value, by Gaussian
/// elimination with partial pivoting; a pivot under `tol` counts as zero.
inline std::size_t column_rank(const std::vector<std::vector<std::uint64_t>>& rows, double tol = 1e-9) {
  if (rows.empty()) return 0;
  const std::size_t m = rows.size(), n = rows[0].size();
  std::vector<double> scale(n, 0);
  for (const auto& r : rows)
    for (std::size_t j = 0; j < n; ++j) scale[j] = std::max(scale[j], double(r[j]));
  std::vector<std::vector<double>> a(m, std::vector<double>(n));
  for (std::size_t i = 0; i < m; ++i)
    for (std::size_t j = 0; j < n; ++j) a[i][j] = scale[j] > 0 ? double(rows[i][j]) / scale[j] : 0;
  std::size_t rank = 0;
  for (std::size_t j = 0; j < n && rank < m; ++j) {
    std::size_t piv = rank;
    for (std::size_t i = rank; i < m; ++i)
      if (std::fabs(a[i][j]) > std::fabs(a[piv][j])) piv = i;
    if (std::fabs(a[piv][j]) < tol) continue;
    std::swap(a[piv], a[rank]);
    for (std::size_t i = 0; i < m; ++i) {
      if (i == rank) continue;
      const double f = a[i][j] / a[rank][j];
      for (std::size_t k = j; k < n; ++k) a[i][k] -= f * a[rank][k];
    }
    ++rank;
  }
  return rank;
}

}  // namespace palladion::render::overlay2d::test

namespace palladion::render::overlay2d::test {

/// The judge's bound at run level (judge_runs' runs over production's chunks): a run whose median is at or under the
/// bound bounds every chunk in it, and passes. Over it, its mean chunk, (median - subtracted) / chunks, decides: above
/// the bound some chunk must be (a certain breach, failed by name); at or under it the per-chunk bound rests on the
/// row's single check (a Calibrated row's K = 1 runs; the cut keeps single at or under the bound), and passes, said.
/// `subtracted_ps`: B where the row is Calibrated, else the sitting's empty-bracket median (judge_runs' subtraction).
enum class RunBound : std::uint8_t { Within, BySingleCheck, Breach };
struct RunBoundVerdict {
  RunBound verdict = RunBound::Within;
  std::uint64_t mean_chunk_ps = 0;  // over the bound only
};
inline RunBoundVerdict run_bound(std::uint64_t median_ps, std::uint64_t subtracted_ps, std::uint32_t chunks,
                                 std::uint64_t bound_ps) {
  RunBoundVerdict v;
  if (!bound_ps || median_ps <= bound_ps) return v;
  const std::uint64_t net = median_ps > subtracted_ps ? median_ps - subtracted_ps : 0;
  v.mean_chunk_ps = net / std::max<std::uint32_t>(chunks, 1);
  v.verdict = v.mean_chunk_ps > bound_ps ? RunBound::Breach : RunBound::BySingleCheck;
  return v;
}

/// The sitting's warm-up (coordinator's ruling after N3's mini sitting, whose first twelve points of pass 0 ran 1.3 to
/// 2.5x slower than the same points in pass 1): before the first measured point the device runs the sweep's heaviest
/// point, a round at a time, until two successive rounds' medians agree within kWarmUpAgreement of the earlier one, or
/// kWarmUpMaxRounds rounds have run (then it is said, by name: unsettled). A round that gives no median (its point
/// refused) agrees with nothing.
inline constexpr std::uint32_t kWarmUpMaxRounds = 16;
inline constexpr double kWarmUpAgreement = 0.02;
struct WarmUp {
  std::vector<std::optional<double>> medians_ps;  // each round's, in order
  bool settled = false;
};
inline bool warm_rounds_agree(const std::optional<double>& earlier, const std::optional<double>& later,
                              double agreement = kWarmUpAgreement) {
  return earlier && later && *earlier > 0 && std::abs(*later - *earlier) <= agreement * *earlier;
}
/// `round` runs one round and gives its median; `said` hears each round as it ends (its index from 0, and the state).
inline WarmUp warm_up(const std::function<std::optional<double>()>& round,
                      const std::function<void(std::uint32_t, const WarmUp&)>& said = {},
                      std::uint32_t max_rounds = kWarmUpMaxRounds, double agreement = kWarmUpAgreement) {
  WarmUp w;
  for (std::uint32_t r = 0; r < max_rounds && !w.settled; ++r) {
    w.medians_ps.push_back(round());
    const std::size_t n = w.medians_ps.size();
    w.settled = n >= 2 && warm_rounds_agree(w.medians_ps[n - 2], w.medians_ps[n - 1], agreement);
    if (said) said(r, w);
  }
  return w;
}

}  // namespace palladion::render::overlay2d::test
