// L8's oracle arm (graph-check's Runs case; runs_arm in arms.h): runs of regional nodes lowered by bands, each against
// the whole-extent lowering of the same graph (band_bytes 0), byte for byte on each executor, and the structure the
// lagged schedule promises (every row of every stage computed once, the last band carrying each stage to the frame's
// end) on every device, the trace device included.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <iterator>

#include "arms.h"
#include "kinds.h"
#include "palladion/graph/check/dispatch_timing.h"
#include "take.h"

namespace palladion::graph::check {

namespace {

using Tuning = std::vector<std::pair<std::string, std::uint64_t>>;

std::uint32_t stage_bytes(const std::string& kind) { return kind.find(".h16") != std::string::npos ? 8 : 16; }

std::uint32_t stage_reach(const RunStage& s) { return s.kind == "g.run.filter" ? s.radius : 0; }

Params stage_params(const RunStage& s, std::uint32_t seed) {
  if (s.kind == "g.run.filter") return {Value::enumeration(s.radius)};
  if (s.kind == "g.run.rec") return {};
  // The pointwise ranges of the fusion arm's links (link_params reads the operation from the name's head).
  std::string as = s.kind.substr(std::string("g.run").size());
  as = "g" + as;
  return {Value::f32s(link_params(as.rfind("g.cpu", 0) == 0 ? "g.mad.f32" : as, seed))};
}

std::string size_name(std::uint32_t w, std::uint32_t h) { return std::to_string(w) + "x" + std::to_string(h); }

const std::vector<std::uint8_t>* only_picture(const Outcome& o, const Run& r) {
  const std::vector<std::uint8_t>* found = nullptr;
  std::size_t n = 0;
  for (const Capture& c : o.captures)
    if (c.kind == RootKind::Output) ++n, found = &c.bytes;
  if (n != 1 || found->size() != std::size_t(r.width) * r.height * 16) {
    ADD_FAILURE() << r.name << ": " << n << " pictures captured, not one of " << r.width << "x" << r.height;
    return nullptr;
  }
  return found;
}

}  // namespace

const std::vector<RunChain>& run_chains() {
  static const std::vector<RunChain> c = {
      {"filter2.mad16", {{"g.run.filter", 2}, {"g.run.mad.h16"}}},
      {"mad32.filter3.over32", {{"g.run.mad.f32"}, {"g.run.filter", 3}, {"g.run.over.f32"}}},
      {"filter1.lerp16.filter2.mad16", {{"g.run.filter", 1}, {"g.run.lerp.h16"}, {"g.run.filter", 2}, {"g.run.mad.h16"}}},
      {"over32.filter4.filter1.lerp32", {{"g.run.over.f32"}, {"g.run.filter", 4}, {"g.run.filter", 1}, {"g.run.lerp.f32"}}},
      // The shared tint's product is published (the harness's resolver answers Publish): its unit runs the run's head
      // by rows, and the frame's unit reads it whole.
      {"published", {{"g.run.filter", 1}, {"g.run.mad.h16.shared"}, {"g.run.filter", 2}, {"g.run.mad.f32"}}, true},
      {"cpu", {{"g.run.filter", 1}, {"g.run.cpu"}, {"g.run.filter", 1}, {"g.run.over.h16"}}},
      // A stage reading a Records table made outside the run (g.rec.table): whole, from one slot, in every band.
      {"records", {{"g.run.filter", 1}, {"g.run.rec"}, {"g.run.filter", 2}}},
  };
  return c;
}

std::uint64_t run_row_bytes(const RunChain& ch, std::uint32_t width) {
  std::uint64_t b = 0;
  for (const RunStage& s : ch.stages) b += std::uint64_t(width) * stage_bytes(s.kind);
  return b;
}

std::uint32_t run_reach(const RunChain& ch) {
  std::uint32_t r = 0;
  for (std::size_t k = 1; k < ch.stages.size(); ++k) r += stage_reach(ch.stages[k]);
  return r;
}

Run run_of(const RunChain& ch, std::string name, std::uint32_t width, std::uint32_t height, Tuning tuning) {
  Run r;
  r.name = std::move(name);
  r.width = width;
  r.height = height;
  r.tuning = std::move(tuning);
  r.build = [ch](const RegistrySnapshot& reg) {
    GraphBuilder b(reg);
    NodeRef last = b.add("g.source", {Value::u32(7)});
    std::uint32_t seed = 11;
    for (const RunStage& s : ch.stages) {
      if (s.kind == "g.run.rec") {
        const std::array<float, 8> p = link_params("g.mad.f32", seed++);
        const NodeRef table = b.add("g.rec.table", {Value::f32s(p)});
        last = b.add(s.kind, {}, {{Input::of(last)}, {Input::of(table)}});
        continue;
      }
      last = b.add(s.kind, stage_params(s, seed++), {{Input::of(last)}});
    }
    b.picture(last);
    b.root(RootKind::Output, b.add("g.encode", {}, {{Input::of(last)}}));
    return b.build();
  };
  return r;
}

Exec runs_exec(const Exec& base, std::string* error, std::optional<std::uint64_t> texel_ps, RunCosts costs,
               std::optional<Cost> candidate) {
  Registry reg(*(base.registry ? base.registry : world()));
  register_runs(reg, texel_ps, costs, std::move(candidate));
  Exec ex = base;
  ex.registry = reg.freeze();
  ex.pipelines = Pipelines::warm(*ex.registry, *base.device, base.pipelines.get(), error);
  return ex;
}

std::vector<RunConfig> run_configs(const RunChain& ch, std::uint32_t width, std::uint32_t height, bool one_row) {
  const std::uint64_t row = run_row_bytes(ch, width);
  const auto forced = [&](std::string why, std::uint32_t rows) {
    const std::uint32_t bands = (height + rows - 1) / rows;
    return RunConfig{why + "bands" + std::to_string(bands) + ".rows" + std::to_string(rows), {{"band_bytes", rows * row}},
                     rows, bands};
  };
  std::vector<RunConfig> out{{"default", {}, 0, 0}};
  // The band height that gives at most n bands; the name says the count it gives (at 1440p, 23 rows give 63).
  for (std::uint32_t n : {1u, 2u, 7u, 64u}) out.push_back(forced("", std::max<std::uint32_t>(1, (height + n - 1) / n)));
  if (one_row) out.push_back({"onerow.bands" + std::to_string(height), {{"band_bytes", 1}}, 1, height});
  if (const std::uint32_t reach = run_reach(ch); reach >= 2) out.push_back(forced("pastband.", reach - 1));
  return out;
}

namespace {

std::uint64_t tuned_band_bytes(const RunConfig& cfg) {
  for (const auto& [name, value] : cfg.tuning)
    if (name == "band_bytes") return value;
  return 0;
}

/// Stage k's rows in band j of `f`, as instance.h's L8 states them: [j * rows, (j + 1) * rows) less its lag, the last
/// band to the raster's end, clipped at the raster ({0, 0}: no pass).
std::pair<std::uint32_t, std::uint32_t> expected_rows(const RunFigure& f, std::size_t k, std::uint32_t j) {
  const std::int64_t lag = f.lags[k], a = std::int64_t(j) * f.band_rows - lag;
  const std::int64_t b = j + 1 == f.bands ? std::int64_t(f.height) : std::int64_t(j + 1) * f.band_rows - lag;
  const std::int64_t lo = std::max<std::int64_t>(a, 0), hi = std::min<std::int64_t>(b, f.height);
  return hi > lo ? std::pair{std::uint32_t(lo), std::uint32_t(hi)} : std::pair{0u, 0u};
}

}  // namespace

std::string run_structure(const Outcome& o, const RunChain& ch, const RunConfig& cfg, std::uint32_t width,
                          std::uint32_t height) {
  if (o.runs.empty()) return "no run was lowered by bands";
  std::vector<std::string> kinds;
  const std::uint64_t budget = tuned_band_bytes(cfg);
  bool timed = false;  // the time rule bound some run's bands below the bytes rule
  for (std::size_t fi = 0; fi < o.runs.size(); ++fi) {
    const RunFigure& f = o.runs[fi];
    const std::string at = "run " + std::to_string(fi) + ": ";
    kinds.insert(kinds.end(), f.kinds.begin(), f.kinds.end());
    if (f.width != width || f.height != height) return at + "a run of another raster";
    if (!f.band_rows || f.bands != (f.height + f.band_rows - 1) / f.band_rows) return at + "bands that do not cover the raster";
    // The band height from this run's own rows (each unit's run divides band_bytes by its own stages' row bytes),
    // clamped by the time rule: no taller than the most rows one dispatch of any stage may compute within dispatch_ns.
    if (budget) {
      std::uint64_t row = 0;
      for (const std::string& k : f.kinds) row += std::uint64_t(width) * stage_bytes(k);
      const std::uint64_t by_bytes = std::clamp<std::uint64_t>(budget / std::max<std::uint64_t>(row, 1), 1, height);
      std::uint64_t rows = by_bytes;
      if (f.cut_rows.size() != f.kinds.size()) return at + "not one time rule a stage";
      for (std::uint32_t c : f.cut_rows) rows = std::min<std::uint64_t>(rows, std::max<std::uint32_t>(c, 1));
      timed |= rows < by_bytes;
      if (f.band_rows != rows)
        return at + "bands of " + std::to_string(f.band_rows) + " rows, not " + std::to_string(rows) + " (band_bytes " +
               std::to_string(budget) + " over " + std::to_string(row) + " bytes a row" +
               (rows < by_bytes ? ", clamped by the time rule" : "") + ")";
    }
    // Each stage's passes against the schedule: per band whose rows are not empty, in band order, contiguous full-width
    // slices covering exactly those rows, each as tall as the stage's time rule allows (the last band, which carries the
    // lag, may be cut again; a band the rule takes whole is one slice); none for an empty one.
    for (std::size_t k = 0; k < f.rects.size(); ++k) {
      if (k >= f.cut_rows.size()) return at + "stage " + std::to_string(k) + ": no time rule";
      const std::uint32_t most = f.cut_rows[k] ? f.cut_rows[k] : height;
      std::size_t next = 0;
      for (std::uint32_t j = 0; j < f.bands; ++j) {
        const auto [lo, hi] = expected_rows(f, k, j);
        const std::string where = at + "stage " + std::to_string(k) + " band " + std::to_string(j) + ": ";
        if (hi == lo) {
          if (next < f.rects[k].size() && f.rects[k][next].band == j) return where + "a pass on an empty band";
          continue;
        }
        if (next == f.rects[k].size() || f.rects[k][next].band != j) return where + "no pass where rows [" +
                                                                               std::to_string(lo) + ", " + std::to_string(hi) + ") are due";
        for (std::uint32_t y = lo; y < hi;) {
          if (next == f.rects[k].size() || f.rects[k][next].band != j)
            return where + "rows [" + std::to_string(y) + ", " + std::to_string(hi) + ") not covered";
          const RunFigure::Rect& r = f.rects[k][next++];
          if (r.x != 0 || r.width != width || r.y != y || r.height != std::min(most, hi - y))
            return where + "rectangle (" + std::to_string(r.x) + ", " + std::to_string(r.y) + ") " +
                   std::to_string(r.width) + "x" + std::to_string(r.height) + ", not the full-width slice of rows [" +
                   std::to_string(y) + ", " + std::to_string(hi) + ") the time rule's " + std::to_string(most) +
                   " rows make (the fewest that fit)";
          y += r.height;
        }
        if (next < f.rects[k].size() && f.rects[k][next].band == j) return where + "passes beyond its rows";
      }
      if (next != f.rects[k].size()) return at + "stage " + std::to_string(k) + ": passes beyond the schedule";
      if (f.covered[k] != std::uint64_t(width) * height)
        return at + "stage " + std::to_string(k) + " covers " + std::to_string(f.covered[k]) + " pixels, not " +
               std::to_string(std::uint64_t(width) * height);
    }
  }
  std::vector<std::string> want;
  for (const RunStage& s : ch.stages) want.push_back(s.kind);
  if (kinds != want) return "the runs' stages are not the chain's, in order";
  if (ch.published) {
    // The published product's unit runs the chain's head through it; the frame's unit, the rest.
    if (o.runs.size() != 2 || !o.runs[0].producer || o.runs[1].producer || o.runs[0].stages != 2)
      return "not two runs, the first two stages in the Producer unit and the rest in the frame's";
  } else {
    if (o.runs.size() != 1 || o.runs[0].producer) return "not one run, in the frame's unit";
    // The configuration's band count is the bytes rule's; where the time rule binds, the clamp above checks the bands.
    if (cfg.bands && !timed && o.runs[0].bands != cfg.bands)
      return std::to_string(o.runs[0].bands) + " bands, not " + std::to_string(cfg.bands);
    if (cfg.name.rfind("pastband.", 0) == 0 && o.runs[0].lags.back() <= o.runs[0].band_rows)
      return "the reaches do not sum past one band";
  }
  return {};
}

namespace {

/// The time-cut arms' per-tap figure for the regional stages (PLACEHOLDER form, raised): 20 ns a tap, so the time rule
/// cuts the costliest regional stage at the arm's bound (cut_bound_ns) while g.source and g.encode (0.5 ns) stay whole.
constexpr std::uint64_t kHeavyTexelPs = 20'000;

/// A stage's per-pixel figure in picoseconds under register_runs(texel_ps): `texel_ps` a tap, one tap a pixel for the
/// pointwise stages and filter_taps(radius) for g.run.filter.
std::uint64_t stage_pixel_ps(const RunStage& s, std::uint64_t texel_ps) {
  return s.kind == "g.run.filter" ? filter_taps(s.radius) * texel_ps : texel_ps;
}

/// The placeholder's estimate, in ns, of one row of the chain's costliest stage at `texel_ps` a tap (its finest chunk),
/// and of one whole non-regional pass (g.source, g.encode: the placeholder's 0.5 ns a texel) at this size.
std::uint64_t costliest_row_ns(const RunChain& ch, std::uint32_t width, std::uint64_t texel_ps) {
  std::uint64_t most = 0;
  for (const RunStage& s : ch.stages) most = std::max(most, stage_pixel_ps(s, texel_ps));
  return (placeholder_cost().fixed.value() / 1000 + std::uint64_t(width) * most) / 1000;
}
std::uint64_t whole_non_regional_ns(std::uint32_t width, std::uint32_t height) {
  const Cost c = placeholder_cost();
  return (c.fixed.value() + std::uint64_t(width) * height * c.counts.at(0).price.value()) / 1'000'000;
}

/// The bound the time-cut arms run at, derived from the estimates: room for two rows of the chain's costliest stage at
/// kHeavyTexelPs, so every raised stage can be cut, and at least twice a whole non-regional pass, so those (which cannot
/// be cut) stay whole. 0 where that is above apple_tile's ceiling on dispatch_ns (the arm then fails by name).
std::uint64_t cut_bound_ns(const RunChain& ch, std::uint32_t width, std::uint32_t height) {
  const std::uint64_t bound = std::max(2 * costliest_row_ns(ch, width, kHeavyTexelPs), 2 * whole_non_regional_ns(width, height));
  return bound <= kDispatchNsCeiling ? bound : 0;
}

/// The structure of a time-cut lowering: every stage of every run covers the raster once, no rectangle is taller than
/// its stage's time rule, a band is no taller than any stage's, and some stage is cut (more than one band). With
/// `alone`, every run is a run of one node.
std::string cut_structure(const Outcome& o, std::uint32_t width, std::uint32_t height, bool alone) {
  if (o.runs.empty()) return "nothing was cut";
  bool cut = false;
  for (std::size_t fi = 0; fi < o.runs.size(); ++fi) {
    const RunFigure& f = o.runs[fi];
    const std::string at = "run " + std::to_string(fi) + ": ";
    if (alone && (!f.alone || f.stages != 1)) return at + "not a run of one node at band_bytes 0";
    if (f.width != width || f.height != height) return at + "a run of another raster";
    cut |= f.bands > 1;
    for (std::size_t k = 0; k < f.rects.size(); ++k) {
      if (f.covered[k] != std::uint64_t(width) * height)
        return at + "stage " + std::to_string(k) + " covers " + std::to_string(f.covered[k]) + " pixels";
      if (f.band_rows > f.cut_rows[k]) return at + "bands taller than stage " + std::to_string(k) + "'s time rule";
      for (const RunFigure::Rect& r : f.rects[k])
        if (r.height > f.cut_rows[k]) return at + "a rectangle of " + std::to_string(r.height) + " rows past the time rule";
    }
  }
  return cut ? std::string() : "no run was cut into more than one band";
}

}  // namespace

void runs_cut_arm(const Exec& ex, const Exec& heavy, const RunChain& ch, std::uint32_t w, std::uint32_t h,
                  const std::vector<std::uint8_t>* oracle, const std::string& oracle_name) {
  const std::uint64_t bound = cut_bound_ns(ch, w, h);
  ASSERT_NE(bound, 0u) << ch.name << "." << size_name(w, h) << ": two rows of its costliest stage, or two whole "
                       << "non-regional passes, are above dispatch_ns's ceiling of " << kDispatchNsCeiling << " ns";
  for (const bool alone : {true, false}) {
    std::vector<std::pair<std::string, std::uint64_t>> tuning{{"dispatch_ns", bound}};
    if (alone) tuning.push_back({"band_bytes", 0});
    const Run r = run_of(ch, "runs." + ch.name + "." + size_name(w, h) + (alone ? ".cut.alone" : ".cut.banded") +
                                 ".dispatch" + std::to_string(bound),
                         w, h, tuning);
    const Outcome o = execute(heavy, r);
    EXPECT_EQ(o.error, "") << r.name;
    if (!o.error.empty()) continue;
    EXPECT_EQ(cut_structure(o, w, h, alone), "") << r.name;
    const std::vector<std::uint8_t>* cut = only_picture(o, r);
    if (ex.kernels && oracle && cut) EXPECT_EQ(differing(*cut, *oracle), 0u) << r.name << " against " << oracle_name;
  }
  // Below one row of the costliest stage, on apple_tile, no cut can hold it: each row of that stage is an over-bound
  // chunk, counted, and reported by name with its finest chunk's estimate. Only where that row is above a whole
  // non-regional pass. Inspected, not recorded. (The row is within apple_tile's hard ceiling here: cut_bound_ns holds
  // two of them within dispatch_ns's tuning ceiling, which is no higher, so the refusal above it is the unit tests'.)
  const std::uint64_t row = costliest_row_ns(ch, w, kHeavyTexelPs);
  if (heavy.device->deviceClass() != gpu::DeviceClass::AppleTile || row <= whole_non_regional_ns(w, h) + 1) return;
  Run r = run_of(ch, "runs." + ch.name + "." + size_name(w, h) + ".below_one_row.dispatch" + std::to_string(row - 1), w,
                 h, {{"dispatch_ns", row - 1}});
  std::uint32_t over = 0;
  std::vector<std::string> reports;
  r.inspect_only = [&](const Instance& I) {
    over = I.over_bound_chunks;
    reports = I.reports;
  };
  const Outcome o = execute(heavy, r);
  ASSERT_EQ(o.error, "") << r.name;
  EXPECT_GE(over, h) << r.name << ": every row of the costliest stage is an over-bound chunk";
  const std::string named = "estimated at " + std::to_string(row) + " ns, above dispatch_ns " + std::to_string(row - 1);
  bool reported = false;
  for (const std::string& line : reports)
    reported |= line.rfind("over-bound chunk: kind 'g.run.filter'", 0) == 0 && line.find(named) != std::string::npos;
  EXPECT_TRUE(reported) << r.name << ": no report names g.run.filter's row, " << named;
}

Outcome reference_run(const Exec& reference, const RunChain& ch, std::uint32_t width, std::uint32_t height,
                      const std::string& name) {
  Run r = run_of(ch, name, width, height, {{"band_bytes", 0}});
  r.time_each_dispatch = true;
  // The oracle's execution is one take (take.h): its brackets read through the shared validator inside it, one whose
  // frames waited for room is void and re-taken (its intervals judge the ceiling), and a failed one is the outcome's
  // error by name.
  struct Timed {
    Outcome o;
    std::vector<DispatchTime> times;
  };
  // Unvalidated, every interval is required (each judges the ceiling): a stamp the device did not answer fails the take
  // inside it, by the count rule, so a wait cannot void it into a clean retake. Validated, nothing is judged.
  const bool required = reference.device->facts().timestamps && !reference.device->validationState().on();
  Taken<Timed> taken = take<Timed>(r.name + " (oracle)", [&](std::uint64_t& waits) {
    Timed x;
    std::string error;
    r.waited = [&](const gpu::Device& d, const Instance& I, std::uint32_t ui, const gpu::Recording& rec) {
      const DispatchTimes t = dispatch_times(d, I, ui, rec, r.name);
      if (!t.error.empty() && error.empty()) error = t.error;
      if (required && error.empty()) error = unanswered_error(t, r.name);
      x.times.insert(x.times.end(), t.dispatches.begin(), t.dispatches.end());
    };
    x.o = execute(reference, r);
    waits = x.o.room_waits;
    if (!x.o.error.empty()) error = x.o.error;
    if (!error.empty()) return Measured<Timed>::failed(error);
    return Measured<Timed>::ok(std::move(x));
  });
  if (!taken.value) {
    Outcome failed;
    failed.error = taken.error;
    return failed;
  }
  if (taken.voided)
    std::printf("%s: %u oracle execution(s) voided (their frames waited for room), re-taken\n", r.name.c_str(),
                taken.voided);
  Outcome o = std::move(taken.value->o);
  const std::vector<DispatchTime> times = std::move(taken.value->times);
  EXPECT_TRUE(o.runs.empty()) << r.name << ": the whole-extent oracle lowered " << o.runs.size() << " run(s)";
  EXPECT_EQ(o.time_cuts, 0u) << r.name << ": the whole-extent oracle was cut by the time rule";
  const gpu::Device& d = *reference.device;
  if (!d.facts().timestamps) {
    std::printf("%s: oracle dispatches not timed: the device reports no timestamps\n", r.name.c_str());
    return o;
  }
  const bool judged = !d.validationState().on();
  const DispatchTime* longest = nullptr;
  for (const DispatchTime& t : times) {
    if (!t.measured_ns) {
      // Unvalidated, every oracle dispatch is judged against the ceiling, so one without an interval fails by name;
      // validated, it is reported and nothing is judged.
      if (judged)
        ADD_FAILURE() << r.name << " " << t.label << ": an oracle dispatch has no interval (a stamp not answered), so "
                      << "the ceiling cannot be judged";
      else
        std::printf("%s: oracle dispatch %s not timed: a stamp not answered\n", r.name.c_str(), t.label.c_str());
      continue;
    }
    if (!longest || *t.measured_ns > *longest->measured_ns) longest = &t;
    if (judged && *t.measured_ns > kDispatchNsCeiling)
      ADD_FAILURE() << r.name << " " << t.label << ": an oracle dispatch measured " << *t.measured_ns
                    << " ns, above dispatch_ns's ceiling of " << kDispatchNsCeiling << " ns";
  }
  if (longest)
    std::printf("%s: longest oracle dispatch %s, %.3f ms of the %.0f ms ceiling (%s)\n", r.name.c_str(),
                longest->label.c_str(), double(*longest->measured_ns) / 1e6, double(kDispatchNsCeiling) / 1e6,
                judged ? "unvalidated: judged" : "validated: recorded, not judged");
  else
    ADD_FAILURE() << r.name << ": no oracle dispatch was timed";
  return o;
}

void runs_arm(const Exec& base, const std::vector<std::pair<std::uint32_t, std::uint32_t>>& sizes) {
  std::string error;
  const Exec ex = runs_exec(base, &error);
  ASSERT_TRUE(ex.pipelines) << error;
  // The whole-extent oracle, over the reference fixture: the same kernels, never cut (kinds.cpp, RunCosts).
  const Exec reference = runs_exec(base, &error, 500, RunCosts::Reference);
  ASSERT_TRUE(reference.pipelines) << error;
  // The bound on one dispatch: the same kernels whose regional stages declare a raised estimate, so the time rule
  // cuts them (runs_cut_arm), against the same oracle.
  const Exec heavy = runs_exec(base, &error, kHeavyTexelPs);
  ASSERT_TRUE(heavy.pipelines) << error;
  for (std::size_t si = 0; si < sizes.size(); ++si) {
    const auto [w, h] = sizes[si];
    bool sixty_four = false;
    for (std::size_t ci = 0; ci < run_chains().size(); ++ci) {
      const RunChain& ch = run_chains()[ci];
      const std::string base_name = "runs." + ch.name + "." + size_name(w, h);
      const Run whole_run = run_of(ch, base_name + ".whole", w, h, {{"band_bytes", 0}});
      const Outcome whole = reference_run(reference, ch, w, h, whole_run.name);
      ASSERT_EQ(whole.error, "") << whole_run.name;
      const std::vector<std::uint8_t>* oracle = only_picture(whole, whole_run);
      for (const RunConfig& cfg : run_configs(ch, w, h, si == 0 || ci == 0)) {
        const Run r = run_of(ch, base_name + "." + cfg.name, w, h, cfg.tuning);
        const Outcome o = execute(ex, r);
        EXPECT_EQ(o.error, "") << r.name;
        if (!o.error.empty()) continue;
        EXPECT_EQ(run_structure(o, ch, cfg, w, h), "") << r.name;
        sixty_four |= !ch.published && o.runs.size() == 1 && o.runs[0].bands == 64;
        const std::vector<std::uint8_t>* banded = only_picture(o, r);
        if (ex.kernels && oracle && banded) EXPECT_EQ(differing(*banded, *oracle), 0u) << r.name << " against " << whole_run.name;
      }
      runs_cut_arm(ex, heavy, ch, w, h, oracle, whole_run.name);
    }
    // The 64-band endpoint, wherever a band height gives exactly 64 bands of this raster.
    const std::uint32_t rows64 = (h + 63) / 64;
    if ((h + rows64 - 1) / rows64 == 64) EXPECT_TRUE(sixty_four) << size_name(w, h) << ": no run of 64 bands";
  }
}

void runs_captures(const Exec& base, std::vector<std::vector<std::uint8_t>>* captures) {
  std::string error;
  const Exec ex = runs_exec(base, &error);
  ASSERT_TRUE(ex.pipelines) << error;
  for (const RunChain& ch : run_chains()) {
    if (ch.stages.size() < 4) continue;
    const std::vector<std::pair<std::string, std::uint64_t>> lowerings{{"whole", 0}, {"bands7", 19 * run_row_bytes(ch, 128)}};
    for (const auto& [name, budget] : lowerings) {
      const Run r = run_of(ch, "runs." + ch.name + ".128x128." + name, 128, 128, {{"band_bytes", budget}});
      const Outcome o = execute(ex, r);
      EXPECT_EQ(o.error, "") << r.name;
      const std::vector<std::uint8_t>* b = only_picture(o, r);
      if (!b) continue;
      const RunConfig cfg{name, {{"band_bytes", budget}}, 19, 7};
      if (budget) EXPECT_EQ(run_structure(o, ch, cfg, 128, 128), "") << r.name;
      if (captures) captures->push_back(*b);
    }
  }
}

std::string chain_handover_line(const std::string& name, const ChainMeasurement& timing) {
  const auto& samples = timing.handovers_ns;
  std::string line = name + " hand-over samples=" + std::to_string(samples.size());
  if (samples.empty()) line += " median_ns=na min_ns=na max_ns=na";
  else {
    const auto [lo, hi] = std::minmax_element(samples.begin(), samples.end());
    const std::uint64_t ps = median_of_ns(samples);
    line += " median_ns=" + std::to_string(ps / 1000) + (ps % 1000 ? ".5" : ".0") +
            " min_ns=" + std::to_string(*lo) + " max_ns=" + std::to_string(*hi);
  }
  return line + " max_commits=" + std::to_string(timing.max_commits) + " (reported, not judged)";
}

RunJudgement judge_chain(const Exec& ex, const RunChain& ch, std::string name, std::uint32_t width,
                         std::uint32_t height, const RunJudgeOptions& options, ChainMeasurement* calibration) {
  Run r = run_of(ch, std::move(name), width, height, {{"band_bytes", 0}, {"timed", 1}});
  r.empty_bracket = true;
  // The ordinary arm brackets every stage. During calibration two filter pairs, the hand-over and
  // empty pairs, and one last commit for the encode fit even on the four-stage chains.
  static_assert(2 * (2 + 1 + 1) + 1 <= kCalibrationMaxCommits);
  r.bracket_only = [calibration](const Work& w) {
    return calibration ? w.implementation == "g.run.filter" : w.implementation.rfind("g.run.", 0) == 0;
  };
  if (calibration) r.awake = calibration->awake;
  // Each execution is one take (take.h): run_times reads every bracket through the shared validator inside it, one
  // whose frames waited for room is void and re-taken, and a failed one fails the chain by name. Its hand-overs and
  // commits are kept with the take and reach `calibration` only once the take is accepted.
  struct Execution {
    std::vector<RunTime> runs;
    std::vector<std::uint64_t> handovers;
    std::uint32_t max_commits = 0;
  };
  std::vector<std::vector<RunTime>> executions;
  std::uint32_t voided = 0;
  for (std::size_t i = 0; i < kTimingWarmups + kTimingRepeats; ++i) {
    Taken<Execution> t = take<Execution>(r.name + " execution " + std::to_string(i), [&](std::uint64_t& waits) {
      Execution x;
      std::string error;
      r.waited = [&](const gpu::Device& d, const Instance& I, std::uint32_t ui, const gpu::Recording& rec) {
        const RunTimes rt = run_times(d, I, ui, rec, r.name, RunGranularity::Node);
        if (!rt.error.empty() && error.empty()) error = rt.error;
        // run_times refuses every individual submission above kCalibrationMaxCommits before reading it.
        for (const auto count : rt.commits) {
          EXPECT_LE(count, kCalibrationMaxCommits) << r.name;
          x.max_commits = std::max(x.max_commits, count);
        }
        if (rt.handover_ns) x.handovers.push_back(*rt.handover_ns);
        x.runs.insert(x.runs.end(), rt.runs.begin(), rt.runs.end());
      };
      const Outcome o = execute(ex, r);
      waits = o.room_waits;
      if (!o.error.empty()) error = o.error;
      if (!error.empty()) return Measured<Execution>::failed(error);
      return Measured<Execution>::ok(std::move(x));
    });
    if (!t.value) {
      RunJudgement failure;
      failure.error = t.error;
      return failure;
    }
    voided += t.voided;
    if (calibration) {
      calibration->max_commits = std::max(calibration->max_commits, t.value->max_commits);
      calibration->handovers_ns.insert(calibration->handovers_ns.end(), t.value->handovers.begin(),
                                       t.value->handovers.end());
    }
    executions.push_back(std::move(t.value->runs));
  }
  RunJudgement j = judge_runs(*ex.device, r.name, executions, RunGranularity::Node, options);
  if (voided)
    j.lines.push_back(r.name + ": " + std::to_string(voided) +
                      " execution(s) voided (their frames waited for room), re-taken");
  return j;
}

void timestamps_arm(const Exec& base, const std::vector<std::pair<std::uint32_t, std::uint32_t>>& sizes,
                    TimingPlacement placement) {
  std::string error;
  const Exec ex = runs_exec(base, &error);
  ASSERT_TRUE(ex.pipelines) << error;
  if (!ex.device->facts().timestamps) {
    // Vacuous, and said so by name: nothing is timed or judged.
    for (const std::string& line : judge_dispatches(*ex.device, "timestamps against estimates", {}).lines)
      std::printf("%s\n", line.c_str());
    for (const std::string& line : judge_runs(*ex.device, "runs against estimates", {}).lines) std::printf("%s\n", line.c_str());
    return;
  }
  RunJudgeOptions judge_options;
  judge_options.calibrated_bracket_ns = filter_bracket_ns(ex.device->deviceClass());
  if (placement == TimingPlacement::GraphCost) judge_options.print_only = "graph-cost: an unguarded job";
  std::size_t compared = 0, unanswered = 0, bracketed = 0;
  bool failed = false;
  for (const auto [w, h] : sizes)
    for (const RunChain& ch : run_chains()) {
      // (b): every dispatch on its own (dispatch_timing.h): a multi-pass node's passes, and a chunked one's chunks, each
      // against the bound; the run executed once to warm and then kTimingRepeats times to judge on medians.
      {
        Run r = run_of(ch, "estimates." + ch.name + "." + size_name(w, h), w, h, {{"band_bytes", 0}});
        r.time_each_dispatch = true;
        r.count_dispatches = true;
        r.recorded = std::make_shared<std::vector<std::vector<std::uint32_t>>>();
        // Each execution is one take (take.h): dispatch_times reads every bracket through the shared validator inside
        // it, one whose frames waited for room is void and re-taken, and a failed one fails the arm by name.
        std::vector<std::vector<DispatchTime>> executions;
        std::uint32_t voided = 0;
        for (std::size_t e = 0; e < kTimingWarmups + kTimingRepeats; ++e) {
          Taken<std::vector<DispatchTime>> t = take<std::vector<DispatchTime>>(
              r.name + " execution " + std::to_string(e), [&](std::uint64_t& waits) {
                std::vector<DispatchTime> x;
                std::string error;
                r.waited = [&](const gpu::Device& d, const Instance& I, std::uint32_t ui, const gpu::Recording& rec) {
                  const DispatchTimes dt = dispatch_times(d, I, ui, rec, r.name, {}, &(*r.recorded)[ui]);
                  if (!dt.error.empty() && error.empty()) error = dt.error;
                  // Every interval is required: a lost stamp fails the take here, by the count rule, never voided.
                  if (error.empty()) error = unanswered_error(dt, r.name);
                  x.insert(x.end(), dt.dispatches.begin(), dt.dispatches.end());
                };
                const Outcome o = execute(ex, r);
                waits = o.room_waits;
                if (!o.error.empty()) error = r.name + ": " + o.error;
                if (!error.empty()) return Measured<std::vector<DispatchTime>>::failed(error);
                return Measured<std::vector<DispatchTime>>::ok(std::move(x));
              });
          if (!t.value) {
            ADD_FAILURE() << t.error;
            failed = true;
            break;
          }
          voided += t.voided;
          executions.push_back(std::move(*t.value));
        }
        if (voided)
          std::printf("%s: %u execution(s) voided (their frames waited for room), re-taken\n", r.name.c_str(), voided);
        if (executions.size() == kTimingWarmups + kTimingRepeats) {  // else its take's error failed the arm above
          const DispatchJudgement j = judge_dispatches(*ex.device, r.name, executions);
          for (const std::string& line : j.lines) std::printf("%s\n", line.c_str());
          EXPECT_EQ(j.error, "");
          for (const std::string& f : j.bound_failures) ADD_FAILURE() << f;
          compared += j.compared;
          unanswered += j.unanswered;
          bracketed += j.bracketed;
        }
      }
      // (a): each stage's chunks as production records them, bracketed once (`timed`) beside the empty pair, in
      // executions of their own; judged against the summed estimates (judge_runs).
      {
        const RunJudgement j = judge_chain(ex, ch, "runs." + ch.name + "." + size_name(w, h), w, h, judge_options);
        for (const std::string& line : j.lines) std::printf("%s\n", line.c_str());
        EXPECT_EQ(j.error, "");
        failed |= !j.error.empty();
        for (const std::string& f : j.envelope_failures) ADD_FAILURE() << f;
        compared += j.compared;
        unanswered += j.unanswered;
        bracketed += j.bracketed;
      }
    }
  // Brackets left unanswered would leave the later dispatches uncompared: an error of the arm, not a pass.
  if (unanswered)
    ADD_FAILURE() << "the device did not answer " << unanswered << " of " << bracketed
                  << " brackets; lower the dispatch count";
  else if (!failed)  // a failed take or chain has failed the arm by name already
    EXPECT_GT(compared, 0u) << "no dispatch was timed";
}

}  // namespace palladion::graph::check
