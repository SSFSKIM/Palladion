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
#include <map>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <tuple>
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

/// Which row a calibration fits: the boundary cut's two (ResolveForm::Boundary; the sitting's, a row a list, each fitted
/// from its own template's runs into an artifact of its own), or the fused form's one (an earlier sitting's, which the
/// refit still reads: the rehearsal's and 130048's).
enum class Row : std::uint8_t { Fused, Simple, Complex };
inline const char* row_name(Row r) { return r == Row::Fused ? "fused" : r == Row::Simple ? "simple" : "complex"; }
inline bool row_complex(Row r) { return r == Row::Complex; }
inline const char* row_pass(Row r) {
  return r == Row::Fused ? kResolvePass : r == Row::Simple ? kResolveSimplePass : kResolveComplexPass;
}
inline constexpr Row kListRows[] = {Row::Simple, Row::Complex};

/// The terms each row fits ("row"): the fixed term, the group term and its counts. A list row's are its own list's
/// data words and depths, and no commands term (the coordinator's ruling of 2026-12-16: with the depth terms present
/// its price was zero; the no-depth comparison keeps it). The fused row's are an earlier sitting's (cost.cpp's).
inline std::vector<std::string> calibration_terms(Row r = Row::Fused) {
  switch (r) {
    case Row::Fused: return {"fixed", "unit", kCommands, kDataWords, kDepthThreadCommands, kDepthThreadDataWords};
    case Row::Simple: return {"fixed", "unit", kSimpleDataWords, kSimpleDepthThreadCommands, kSimpleDepthThreadDataWords};
    case Row::Complex:
      return {"fixed",
              "unit",
              kComplexDataWords,
              kComplexBoundBlends,
              kComplexBoundCuts,
              kComplexDepthThreadCommands,
              kComplexDepthThreadDataWords,
              kComplexDepthThreadBoundCuts};
  }
  return {};
}
/// The row's commands count: the list's, or both lists' for the fused row.
inline const char* commands_count(Row r) {
  return r == Row::Fused ? kCommands : r == Row::Simple ? kSimpleCommands : kComplexCommands;
}
/// The no-depth comparison ("no-depth", printed beside the row, never offered): the fixed and group terms, the commands
/// and the data words, so that commands stand in for depth there (the ruling keeps the term in it).
inline std::vector<std::string> no_depth_terms(Row r = Row::Fused) {
  std::vector<std::string> t = calibration_terms(r);
  return {t[0], t[1], commands_count(r), t[2]};
}
/// The row's terms with the commands term beside them: the with-commands fit the ruling asks for whenever a row is
/// first fitted on another device class (a non-zero commands price there with the depth terms present goes to the
/// coordinator before that class's row is offered). Fitted on request (pld-overlay2d-refit --with-commands) and printed
/// at the sitting; in no artifact's specs. The complex row's eight terms and the commands term would be nine, past the
/// eight the exact program admits: its comparison leaves out the deepest thread's bound cuts, so the commands term is
/// read beside the commands and data-word depths, as the ruling read it.
inline std::vector<std::string> with_commands_terms(Row r) {
  std::vector<std::string> t = calibration_terms(r);
  if (r == Row::Fused) return t;
  std::erase(t, std::string(kComplexDepthThreadBoundCuts));
  t.insert(t.begin() + 2, commands_count(r));
  return t;
}
/// One calibration spec, shared by the sitting (pld-overlay2d-sweep), the plan's synthetic recovery and any refit of a
/// sitting's points: `terms`, the resolve's declared dispatches under `form` (one for the fused form and the boundary
/// cut; a sitting of the two-dispatch form, as 130048 was, refits under Separate's two), the run id.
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

/// A list row's fallback ("fallback"): its terms without the one term the sweep can fail to show, published where the
/// full row does not pass (publishable_fit: the full row where it passes with every term priced, else the fallback
/// where it passes). The complex row drops its deepest thread's bound cuts (the coordinator's ruling of 2026-12-19); the
/// simple row drops its deepest thread's data words (ruling of 2026-12-21: a term of at most 2 words a chunk, which a
/// sitting whose tiny points carry the mini's slow latency mode does not show; the fixed term then charges it). Fixed
/// here before any sitting, never chosen from one. None for the fused row.
inline constexpr char kFallbackFit[] = "fallback";
inline std::vector<std::string> fallback_terms(Row r) {
  if (r == Row::Fused) return {};
  std::vector<std::string> t = calibration_terms(r);
  std::erase(t, std::string(r == Row::Complex ? kComplexDepthThreadBoundCuts : kSimpleDepthThreadDataWords));
  return t;
}
/// Every fit of one row's artifact, by name, for the run and the class: "row" (the row's terms), "fallback" where the
/// row has one (fallback_terms) and "no-depth" (its comparison). The sitting writes them into the row's artifact and the
/// refit (pld-overlay2d-refit) rebuilds them through this one function, so a refit refuses a spec the sitting did not
/// use. `form` and `row` go together: the boundary cut's sitting writes a Simple and a Complex artifact; an earlier
/// sitting's (Fused or Separate) the Fused one.
inline std::vector<graph::check::NamedSpec> overlay_calibration_specs(const std::string& run_id,
                                                                      gpu::DeviceClass device_class,
                                                                      ResolveForm form = ResolveForm::Fused,
                                                                      Row row = Row::Fused) {
  std::vector<graph::check::NamedSpec> out{
      {"row", overlay_calibration_spec(run_id, device_class, calibration_terms(row), form)}};
  if (const std::vector<std::string> f = fallback_terms(row); !f.empty())
    out.push_back({kFallbackFit, overlay_calibration_spec(run_id, device_class, f, form)});
  out.push_back({"no-depth", overlay_calibration_spec(run_id, device_class, no_depth_terms(row), form)});
  return out;
}
/// The publishable fit of a row's specs, by the ruling's preference: "row" where `passes("row")`, else "fallback" where
/// the specs hold one and it passes, else "row" (which then does not pass). `passes` is the sitting's sweep verdict at
/// the sitting and the numerical outcome at the refit, so both choose by one rule.
/// The fits a row's sitting may publish, declared to its artifact's writer before it measures (the candidates of
/// CalibrationArtifactWriter::open): "row" and, where the specs hold one, "fallback". The verdict names the chosen one.
inline std::vector<std::string> publishable_candidates(const std::vector<graph::check::NamedSpec>& specs) {
  std::vector<std::string> out{"row"};
  for (const graph::check::NamedSpec& n : specs)
    if (n.name == kFallbackFit) out.push_back(n.name);
  return out;
}
template <class Passes>
std::string publishable_fit(const std::vector<graph::check::NamedSpec>& specs, Passes passes) {
  if (passes(std::string("row"))) return "row";
  for (const graph::check::NamedSpec& n : specs)
    if (n.name == kFallbackFit && passes(n.name)) return n.name;
  return "row";
}
/// The row a set of specs fits, by its "row" spec's terms (an artifact names no row of its own): none where they are
/// no row's.
inline std::optional<Row> row_of_specs(const std::vector<graph::check::NamedSpec>& specs) {
  for (const graph::check::NamedSpec& n : specs)
    if (n.name == "row")
      for (Row r : {Row::Fused, Row::Simple, Row::Complex})
        if (n.spec.terms == calibration_terms(r)) return r;
  return std::nullopt;
}

/// The counts a row's sweep fixture names at 0 ps (every count any of its fits reads), so a run's columns carry them.
inline std::vector<std::string> calibration_counts(Row r = Row::Fused) {
  if (r == Row::Fused) {
    const auto t = calibration_terms(r);
    return {t.begin() + 2, t.end()};
  }
  const auto t = calibration_terms(r);  // and the commands count, which the with-commands comparison reads
  std::vector<std::string> out{commands_count(r)};
  out.insert(out.end(), t.begin() + 2, t.end());
  return out;
}
/// The columns a row's CPU point sums, in order: "fixed", "unit", then calibration_counts.
inline std::vector<std::string> column_names(Row r = Row::Fused) {
  std::vector<std::string> c{"fixed", "unit"};
  for (const std::string& n : calibration_counts(r)) c.push_back(n);
  return c;
}
/// The per-dispatch columns of a row's points: the fixed term and its depths (cost.h's *depth_thread* counts).
inline std::vector<std::string> per_dispatch_columns(Row r = Row::Fused) {
  std::vector<std::string> out{"fixed"};
  for (const std::string& t : calibration_terms(r))
    if (t.find("depth_thread") != std::string::npos) out.push_back(t);
  return out;
}

/// A row's sweep fixture Cost (a STAND-IN never taken by production): 1 ns a group, so dispatch_ns = g cuts chunks of g
/// groups; the row's counts at 0 ps, so they are charged columns and price nothing; one dispatch (the form sets it).
inline constexpr std::uint64_t kSweepUnitPs = 1000;
inline graph::Cost sweep_cost(Row r = Row::Fused) {
  graph::Cost c;
  c.unit = graph::Cost::Fs::fs(kSweepUnitPs * 1000);
  c.dispatches = 1;
  for (const std::string& n : calibration_counts(r)) c.counts.push_back({n, graph::Cost::Fs::fs(0)});
  return c;
}

struct CalPoint {
  std::string shape;    // the sweep shape (calibrate.h's SweepPoint::shape): a growing shape's points differ in K alone
  std::string kind;     // grow, split, mixed, mixed-whole, dot
  std::string pattern;  // sweep_patterns.h
  std::uint32_t n = 1;
  std::uint32_t n2 = 0;  // a second depth (sweep_patterns.h's pattern: mixed's complex part, stripes' fills; 0: none)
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
  std::uint32_t n2 = 0;  // CalPoint::n2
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
      // Small complex chunks at depth 8: not growing (their K = 12 runs pass a millisecond at the mini's depth figures,
      // and a long shape's noisy intercept qualifies low: B is the least qualifying reading, which the complex row's
      // fixed term then absorbs, 1.7x on a noisy synthetic seed); the complex list's B is read from crossing at n 2.
      {"stripes", 8, 64, 2, 2, k3},
      {"crossing_full", 8, 64, 4, 4, k3},
      // The boundary cut's rows read the per-dispatch terms from one list's points alone (the fused row read them across
      // both): tiny chunks of each list at depths apart, and of each list's data-word depth apart from its commands
      // (simple: stripes at n 1, two words a thread; complex: shallow crossing, deep stripes, and stripes under fills).
      // The deep ones are not growing: their K = 12 runs pass a millisecond, and a long shape's intercept, noisy, would
      // drag B low (B is the least qualifying reading), which the fixed term then absorbs.
      {"stripes", 1, 64, 4, 4, k3, true},
      {"crossing_full", 2, 64, 1, 1, k3, true},
      {"crossing_full", 2, 64, 4, 4, k3, true},
      {"stripes", 32, 64, 2, 2, k3},
      {"stripes", 8, 64, 2, 2, k3, false, 24},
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
      // Opaque stripe layers (Fragments::applyMask's opaque path, production's commonest: every fragment a mask, then
      // reuse, a free one or a merge): KF blends and a cut every application, one colour reused or sixteen merging.
      {"crossing_full_opaque", 8, 64, 64, 8, k3},
      {"stripes_opaque", 8, 64, 256, 16, k3},
      // The complex group term apart from the bound's cuts (every full-tile pattern grows its cuts with its groups, so
      // the group term read collinear with them, uncentred VIF 13.5): one complex 4 x 4 sub-tile a wide tile, a
      // sixteenth of crossing_full's complex pixels, at three group counts and two depths (VIF 2.6 with them).
      {"crossing_sparse", 2, 64, 256, 16, k3},
      {"crossing_sparse", 2, 64, 4096, 64, big},
      {"crossing_sparse", 8, 64, 1024, 32, k3},
      // The complex list's groups against its words: shallow complex groups (crossing at n 2, few words a group), at
      // both widths; and its depth commands against its depth words (stripes under translucent fills).
      {"crossing_full", 2, 64, 1024, 32, k3},
      {"crossing_full", 2, 16, 1024, 32, k3},
      {"crossing_full", 2, 8, 1024, 32, k3},
      {"crossing_full", 2, 64, 4096, 64, big},
      {"stripes", 4, 64, 256, 16, k3, false, 28},
      {"stripes", 16, 8, 128, 16, k3, false, 32},
      // Groups nearly alone with a command in every tile: few words a group (a covered column's 2 a tile).
      {"sparse", 1, 64, 1024, 32, k3},
      {"sparse", 1, 8, 1024, 32, k3},
      // Tiny chunks of crossing_sparse that read B, as the shapes at the top: its large chunks alone spread the fixed
      // term across noisy synthetic seeds (sd 0.186; 0.087 with these). Last, so the noise the earlier points draw is
      // unchanged.
      {"crossing_sparse", 2, 64, 1, 1, k3, true},
      {"crossing_sparse", 2, 64, 4, 4, k3, true},
  };
  std::vector<CalPoint> out;
  for (const Grow& s : grows)
    for (std::uint32_t k : s.ks) {
      CalPoint p;
      p.kind = s.reads_b ? "grow" : "tiled";
      p.pattern = s.pattern;
      p.n = s.n;
      p.n2 = s.n2;
      p.wide_w = s.wide_w;
      p.shape = shape_name(p.kind, s.pattern, s.n, s.wide_w,
                           (s.n2 ? "f" + std::to_string(s.n2) + "." : std::string()) + "g" + std::to_string(s.g));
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
  for (std::uint32_t n : {2u, 16u, 48u}) one_chunk("depth", "crossing_full_opaque", n, 64, 8);
  for (std::uint32_t n : {4u, 16u, 48u}) one_chunk("depth", "stripes_opaque", n, 64, 8);
  for (std::uint32_t g : {4u, 16u, 256u, 4096u}) one_chunk("shallow", "solid", 1, g, std::min(g, 64u));
  // A fixed total split K ways: only the fixed and per-dispatch terms grow with K.
  for (std::uint32_t k : {4u, 16u, 64u}) {
    fixed_frame("split", "solid", 1, 64, 1920, 1024, 7680 / k, shape_name("split", "solid", 1, 64, "1920x1024"));
    fixed_frame("split", "stripes", 8, 64, 640, 384, 960 / k, shape_name("split", "stripes", 8, 64, "640x384"));
  }
  // Both lists: stripes over the top two fifths, fills below, cut at 300 groups, and whole (K = 1). Under the boundary
  // cut each list is its own pass and its own point (the cut at 300 is each list's own); under the fused form a chunk
  // crossed the boundary.
  for (std::uint32_t n : {8u, 32u})
    for (int wide_w : {64, 8}) {
      const std::string shape = shape_name("mixed", "mixed", n, wide_w, "640x360");
      fixed_frame("mixed", "mixed", n, wide_w, 640, 360, 300, shape);
      fixed_frame("mixed-whole", "mixed", n, wide_w, 640, 360, 1u << 20, shape);
    }
  // Both lists at depths set apart (the coordinator's condition on the boundary cut's sitting: each list's depth counts
  // swept over their own range, independently of the other's, so a mixed frame's two points do not always move
  // together): fills n_s deep below stripes n_c deep (n_c >= 8 keeps the band complex), whole.
  for (const auto& [ns, nc] : {std::pair<std::uint32_t, std::uint32_t>{1, 8}, {8, 32}, {32, 8}, {48, 8}, {2, 48}}) {
    CalPoint p;
    p.kind = "mixed-whole";
    p.pattern = "mixed";
    p.n = ns;
    p.n2 = nc;
    p.wide_w = 64;
    p.shape = shape_name("mixed", "mixed", ns, 64, "c" + std::to_string(nc) + ".640x360");
    p.width = 640;
    p.height = 360;
    p.chunk_groups = 1u << 20;
    out.push_back(p);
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
  std::uint64_t extent = 0;  // groups (of the row's list, for a list row)
  std::uint32_t chunks = 0;
  std::vector<std::uint32_t> chunk_dispatches;            // per chunk, the dispatches its record call makes
  std::vector<std::vector<std::uint64_t>> chunk_columns;  // per chunk, its charged columns at its dispatches
  std::vector<std::vector<std::uint64_t>> chunk_single;   // per chunk, at one dispatch (what PassCut::single charges)
  std::vector<std::uint64_t> run;                         // the run's sums, in column_names(row)'s order
};

/// A point's frame (the sweep's pattern at its size), as the sweep and the plan charge build it.
inline std::shared_ptr<const scene::FrameDescription> point_frame(const CalPoint& p) {
  return pattern(p.pattern, p.n, p.width, p.height, p.n2);
}

/// The work of the point's frame, its section built as the node builds it (its display list, then its strips at the
/// point's width). Built once a process for each frame: the plan's rows and forms, and every sitting drawn over it, ask
/// for the same frames, and the build is nearly all of what they cost. Not for more than one thread (one builder).
inline const Work& point_work(const CalPoint& p) {
  using Key = std::tuple<std::string, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, int>;
  static std::map<Key, Work> built;
  const Key key{p.pattern, p.n, p.n2, p.width, p.height, p.wide_w};
  if (const auto it = built.find(key); it != built.end()) return it->second;
  const auto d = point_frame(p);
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
  return built[key] = work_of(strips);
}

/// The point's frame (point_work) cut at chunk_groups, and charged as PassCut does with the row's fixture counts (per
/// unit the worst group's, every count here having one). The fused row: the fused pass over both lists, each chunk at
/// the dispatches it records under `form` (fused: one; separate: one per list it reaches). A list row: that list's own
/// pass (the boundary cut), each chunk one dispatch; a list with no group has no chunk (the complementary set's lowering
/// emits none).
inline CpuPoint cpu_point(const CalPoint& p, ResolveForm form = ResolveForm::Fused, Row row = Row::Fused) {
  CpuPoint out;
  try {
    out.work = point_work(p);
  } catch (const std::exception& e) {
    return out.error = e.what(), out;
  }
  const bool fused_axis = row == Row::Fused;
  out.extent = fused_axis ? std::uint64_t(out.work.simple.groups) + out.work.complex.groups
                          : (row_complex(row) ? out.work.complex.groups : out.work.simple.groups);
  const std::vector<graph::Count> counts = overlay2d::counts(out.work);
  graph::PassCut c;
  c.axis = graph::PassCut::Axis::Own;
  c.extent = out.extent;
  c.estimated = true;
  c.dispatches = fused_axis ? form_dispatches(form) : 1;
  for (const std::string& name : calibration_counts(row)) {
    const auto it = std::find_if(counts.begin(), counts.end(), [&](const graph::Count& x) { return x.name == name; });
    if (it == counts.end() || !it->worst) return out.error = "no count " + name + " with a worst unit", out;
    c.terms.push_back({graph::Cost::Fs::fs(0), it->total, *it->worst, it->per_dispatch});
  }
  const std::uint64_t g = std::min<std::uint64_t>(std::max<std::uint64_t>(p.chunk_groups, 1), std::max<std::uint64_t>(out.extent, 1));
  out.run.assign(column_names(row).size(), 0);
  const auto add = [&](std::uint64_t units, std::uint32_t n) {
    out.chunk_dispatches.push_back(n);
    out.chunk_columns.push_back(c.charged(units, n));
    out.chunk_single.push_back(c.charged(units, 1));
    for (std::size_t i = 0; i < out.run.size(); ++i) out.run[i] += out.chunk_columns.back()[i];
    ++out.chunks;
  };
  for (std::uint64_t b = 0; b < out.extent; b += g) {
    const std::uint64_t e = std::min(out.extent, b + g);
    if (!fused_axis) {
      add(e - b, 1);
      continue;
    }
    const auto ranges = chunk_ranges(out.work, b, e);
    add(e - b, form == ResolveForm::Fused ? (ranges.empty() ? 0u : 1u) : std::uint32_t(ranges.size()));
  }
  return out;
}

/// The rows a plan point gives a sitting of `form`: the boundary cut's list rows whose list holds groups in its frame
/// (each a point of its own), or the fused row.
inline std::vector<Row> point_rows(const CpuPoint& c, ResolveForm form) {
  if (form != ResolveForm::Boundary) return {Row::Fused};
  std::vector<Row> out;
  if (c.work.simple.groups) out.push_back(Row::Simple);
  if (c.work.complex.groups) out.push_back(Row::Complex);
  return out;
}

/// A sitting's point: a plan point under one row, its shape the plan's qualified by a list row's name (row_shape: the
/// sitting's pairing keys points by shape and K across both artifacts, where a mixed frame's two points share both).
struct SitPoint {
  std::size_t plan = 0;  // the plan point's index
  Row row = Row::Fused;
  std::string shape;
  CpuPoint cpu;
};
inline std::string row_shape(const std::string& shape, Row row) {
  return row == Row::Fused ? shape : shape + "/" + row_name(row);
}

/// Every point a sitting of `form` measures, in the plan's order (a mixed frame's simple point before its complex
/// one); `error` names the first plan point the CPU could not build.
inline std::vector<SitPoint> sitting_points(const std::vector<CalPoint>& plan, ResolveForm form, std::string* error) {
  std::vector<SitPoint> out;
  for (std::size_t i = 0; i < plan.size(); ++i) {
    const CpuPoint base = cpu_point(plan[i], form == ResolveForm::Boundary ? ResolveForm::Fused : form);
    if (!base.error.empty()) return *error = plan[i].shape + ": " + base.error, std::vector<SitPoint>{};
    for (Row r : point_rows(base, form)) {
      SitPoint s{i, r, row_shape(plan[i].shape, r), r == Row::Fused ? base : cpu_point(plan[i], form, r)};
      if (!s.cpu.error.empty()) return *error = s.shape + ": " + s.cpu.error, std::vector<SitPoint>{};
      out.push_back(std::move(s));
    }
  }
  return out;
}

/// The plan's swept range of each of a row's columns (column_names), as calibrate_cost derives a fit's swept ranges from
/// the sitting's points: the least and largest of the column over every chunk of the row's points, each at one dispatch
/// (a per-dispatch column a dispatch, a volume column a chunk). By name; empty with `error` set where the plan does not
/// build.
inline std::map<std::string, std::pair<std::uint64_t, std::uint64_t>> plan_swept(Row r, std::string* error) {
  std::map<std::string, std::pair<std::uint64_t, std::uint64_t>> out;
  const std::vector<SitPoint> sits =
      sitting_points(calibration_plan(), r == Row::Fused ? ResolveForm::Fused : ResolveForm::Boundary, error);
  const std::vector<std::string> names = column_names(r);
  for (const SitPoint& s : sits) {
    if (s.row != r) continue;
    for (const std::vector<std::uint64_t>& chunk : s.cpu.chunk_single)
      for (std::size_t j = 0; j < names.size() && j < chunk.size(); ++j) {
        const auto [it, fresh] = out.try_emplace(names[j], chunk[j], chunk[j]);
        if (!fresh) it->second = {std::min(it->second.first, chunk[j]), std::max(it->second.second, chunk[j])};
      }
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
