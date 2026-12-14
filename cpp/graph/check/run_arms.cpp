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

namespace palladion::graph::check {

namespace {

using Tuning = std::vector<std::pair<std::string, std::uint64_t>>;

std::uint32_t stage_bytes(const std::string& kind) { return kind.find(".h16") != std::string::npos ? 8 : 16; }

std::uint32_t stage_reach(const RunStage& s) { return s.kind == "g.run.filter" ? s.radius : 0; }

Params stage_params(const RunStage& s, std::uint32_t seed) {
  if (s.kind == "g.run.filter") return {Value::u32(s.radius)};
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
    for (const RunStage& s : ch.stages) last = b.add(s.kind, stage_params(s, seed++), {{Input::of(last)}});
    b.picture(last);
    b.root(RootKind::Output, b.add("g.encode", {}, {{Input::of(last)}}));
    return b.build();
  };
  return r;
}

std::vector<RunConfig> run_configs(const RunChain& ch, std::uint32_t width, std::uint32_t height, bool one_row) {
  const std::uint64_t row = run_row_bytes(ch, width);
  std::vector<RunConfig> out{{"default", {}, 0}};
  for (std::uint32_t n : {1u, 2u, 7u, 64u}) {
    const std::uint32_t rows = std::max<std::uint32_t>(1, (height + n - 1) / n);
    out.push_back({"n" + std::to_string(n), {{"band_bytes", rows * row}}, rows});
  }
  if (one_row) out.push_back({"onerow", {{"band_bytes", 1}}, 1});
  if (const std::uint32_t reach = run_reach(ch); reach >= 2)
    out.push_back({"pastband", {{"band_bytes", (reach - 1) * row}}, reach - 1});
  return out;
}

std::string run_structure(const Outcome& o, const RunChain& ch, const RunConfig& cfg, std::uint32_t width,
                          std::uint32_t height) {
  if (o.runs.empty()) return "no run was lowered by bands";
  std::uint32_t stages = 0;
  for (const RunFigure& f : o.runs) {
    stages += f.stages;
    if (f.width != width || f.height != height) return "a run of another raster";
    if (!f.band_rows || f.bands != (f.height + f.band_rows - 1) / f.band_rows) return "bands that do not cover the raster";
    for (std::size_t k = 0; k < f.covered.size(); ++k)
      if (f.covered[k] != std::uint64_t(width) * height)
        return "stage " + std::to_string(k) + " covers " + std::to_string(f.covered[k]) + " pixels, not " +
               std::to_string(std::uint64_t(width) * height) + " (each row once, the last band to the frame's end)";
  }
  if (stages != ch.stages.size()) return std::to_string(stages) + " stages in runs, not " + std::to_string(ch.stages.size());
  const bool producer = std::any_of(o.runs.begin(), o.runs.end(), [](const RunFigure& f) { return f.producer; });
  if (producer != ch.published) return ch.published ? "no run in a Producer unit" : "a run in a Producer unit";
  if (!ch.published && cfg.rows) {
    const RunFigure& f = o.runs.front();
    if (f.band_rows != std::min(cfg.rows, height))
      return "bands of " + std::to_string(f.band_rows) + " rows, not " + std::to_string(cfg.rows);
    if (cfg.name == "pastband" && f.lags.back() <= f.band_rows) return "the reaches do not sum past one band";
  }
  return {};
}

void runs_arm(const Exec& ex, const std::vector<std::pair<std::uint32_t, std::uint32_t>>& sizes) {
  for (std::size_t si = 0; si < sizes.size(); ++si) {
    const auto [w, h] = sizes[si];
    for (std::size_t ci = 0; ci < run_chains().size(); ++ci) {
      const RunChain& ch = run_chains()[ci];
      const std::string base = "runs." + ch.name + "." + size_name(w, h);
      const Run whole_run = run_of(ch, base + ".whole", w, h, {{"band_bytes", 0}});
      const Outcome whole = execute(ex, whole_run);
      ASSERT_EQ(whole.error, "") << whole_run.name;
      EXPECT_TRUE(whole.runs.empty()) << whole_run.name << ": band_bytes 0 lowers no run";
      const std::vector<std::uint8_t>* oracle = only_picture(whole, whole_run);
      for (const RunConfig& cfg : run_configs(ch, w, h, si == 0 || ci == 0)) {
        const Run r = run_of(ch, base + "." + cfg.name, w, h, cfg.tuning);
        const Outcome o = execute(ex, r);
        EXPECT_EQ(o.error, "") << r.name;
        if (!o.error.empty()) continue;
        EXPECT_EQ(run_structure(o, ch, cfg, w, h), "") << r.name;
        const std::vector<std::uint8_t>* banded = only_picture(o, r);
        if (ex.kernels && oracle && banded) EXPECT_EQ(differing(*banded, *oracle), 0u) << r.name << " against " << whole_run.name;
      }
    }
  }
}

std::vector<Run> run_acceptance_runs() {
  std::vector<Run> out;
  for (const RunChain& ch : run_chains()) {
    if (ch.stages.size() < 4) continue;
    out.push_back(run_of(ch, "runs." + ch.name + ".128x128.whole", 128, 128, {{"band_bytes", 0}}));
    out.push_back(run_of(ch, "runs." + ch.name + ".128x128.n7", 128, 128, {{"band_bytes", 19 * run_row_bytes(ch, 128)}}));
  }
  return out;
}

}  // namespace palladion::graph::check
