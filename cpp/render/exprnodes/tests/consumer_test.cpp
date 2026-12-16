// The consumer comparison for sitting 125436's apple_tile fix-up and flags rows (cost.cpp, sitting_125436_rows: a record,
// withdrawn as Calibrated rows with the fused form): every frame the node's own checks plan on apple_tile, at the
// class's default bound, under the provisional row (old) and the record's figures (new, priced as Provisional: they
// carry no swept ranges), with each pass template's chunk count side by side. A line a frame, evaluator and pass is
// printed; the test asserts what the rows may change (only fix-up's and flags' cuts, never evaluate's) and prints every
// change.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <set>

#include "calibrate_fit.h"
#include "calibrate_sweep.h"
#include "fixtures.h"
#include "palladion/gpu/trace.h"
#include "palladion/render/exprnodes/cost.h"
#include "palladion/render/exprnodes/node.h"
#include "palladion/render/exprnodes/package.h"

namespace palladion::render::exprnodes::test {
namespace {

/// Per pass template of the frame's expression works, its dispatch sites (a chunk's: one for evaluate, main and seam
/// for fix-up and flags), or an error.
struct Chunks {
  std::uint32_t by_pass[3] = {0, 0, 0};
  std::string error;
};

Chunks chunks_of(gpu::Device& dev, std::shared_ptr<const graph::RegistrySnapshot> reg,
                 std::shared_ptr<const scene::FrameDescription> d, std::shared_ptr<const Package> pkg, const Resources& res,
                 std::uint32_t steps) {
  Chunks c;
  FrameSetup f(dev, std::move(reg), std::move(d), std::move(pkg), res, steps);
  if (!f.error.empty()) {
    c.error = f.error;
    return c;
  }
  const graph::Instantiated in = graph::instantiate(f.ic);
  if (!in.instance) {
    c.error = in.error;
    return c;
  }
  for (const graph::Unit& u : in.instance->units)
    for (const graph::PassSite& s : u.passes) {
      if (s.kind != graph::PassSite::Kind::Work) continue;
      const graph::Work& w = in.instance->works[s.work];
      if (w.implementation != kTapeImplementation && w.implementation != kKernelImplementation) continue;
      if (s.tmpl < 3 && s.repetition == 0) ++c.by_pass[s.tmpl];
    }
  return c;
}

const char* kPass[] = {"evaluate", "fixup", "flags"};

/// A record's figures as a lowering may price them: Provisional on every pass (a Calibrated Cost carries swept ranges).
Coefficients priced(Coefficients c) {
  for (auto& p : c.provenance) p = graph::Cost::Provenance::Provisional;
  return c;
}

TEST(ExprConsumers, TheSittingsRowsChangeOnlyFixupAndFlagsCutsOnAppleTile) {
  auto dev = gpu::trace::TraceDevice::running(gpu::DeviceClass::AppleTile);
  struct Frame {
    std::string name;
    std::shared_ptr<const scene::FrameDescription> d;
    std::shared_ptr<const Package> pkg;
    std::shared_ptr<Resources> res;
    std::uint32_t steps = 1;
  };
  std::vector<Frame> frames;
  // The corpus (the checks' fixtures), each surface alone at its own steps.
  for (SurfaceCase& c : corpus_cases()) {
    auto res = std::make_shared<Resources>();
    auto d = frame_of({kernel_draw(c, *res, leaf_count_of(c))});
    auto pkg = Package::open(res->fn(), surfaces_of(std::span(&d, 1)));
    ASSERT_TRUE(pkg) << c.name;
    const std::uint32_t steps = steps_of(c);
    frames.push_back({c.name, d, pkg, res, steps});
  }
  // The calibration design's frames (its fix-up and flags grids to 2 x 4,096 at up to 8 steps; its rows' surfaces),
  // here at the class's default bound rather than the design's own.
  const CalDesign design = calibration_design(*dev, {Evaluator::Tape});
  ASSERT_EQ(design.error, "");
  for (const CalRun& r : design.runs)
    frames.push_back({r.name, r.frame, design.sets[r.set].pkg, design.sets[r.set].res, r.steps});

  std::uint32_t compared = 0, changed = 0;
  for (const Frame& fr : frames)
    for (Evaluator ev : {Evaluator::Tape, Evaluator::Kernel}) {
      Options old_o, new_o;
      old_o.coefficients = provisional_coefficients(ev);
      new_o.coefficients = priced(sitting_125436_rows(ev));
      const auto reg_of = [&](const Options& o) {
        return ev == Evaluator::Tape ? tape_registry(o) : kernel_registry(fr.pkg, o);
      };
      const Chunks old_c = chunks_of(*dev, reg_of(old_o), fr.d, fr.pkg, *fr.res, fr.steps);
      const Chunks new_c = chunks_of(*dev, reg_of(new_o), fr.d, fr.pkg, *fr.res, fr.steps);
      ASSERT_EQ(old_c.error, new_c.error) << fr.name;
      if (!old_c.error.empty()) {
        std::printf("consumer frame=\"%s\" evaluator=%s steps=%u refused=\"%s\" (both sides)\n", fr.name.c_str(),
                    ev == Evaluator::Tape ? "tape" : "kernel", fr.steps, old_c.error.c_str());
        continue;
      }
      for (int p = 0; p < 3; ++p) {
        ++compared;
        const bool differs = old_c.by_pass[p] != new_c.by_pass[p];
        changed += differs ? 1 : 0;
        std::printf("consumer frame=\"%s\" evaluator=%s steps=%u pass=%s old_chunks=%u new_chunks=%u%s\n",
                    fr.name.c_str(), ev == Evaluator::Tape ? "tape" : "kernel", fr.steps, kPass[p], old_c.by_pass[p],
                    new_c.by_pass[p], differs ? " CHANGED" : "");
        if (p == 0) EXPECT_EQ(old_c.by_pass[p], new_c.by_pass[p]) << fr.name << ": evaluate's row did not change";
      }
    }
  std::printf("consumer compared=%u changed=%u\n", compared, changed);
}

// The calibration design reads its cap and tiny shapes from its own rows (design_rows: the provisional rows, apple_tile's
// seam scan at the design's price): the runs it would make under the provisional rows alone instead, by name, beside
// the design's own; the design the default makes is design_rows'.
TEST(ExprConsumers, TheCalibrationDesignReadsItsOwnRows) {
  auto dev = gpu::trace::TraceDevice::running(gpu::DeviceClass::AppleTile);
  const auto provisional = [](gpu::DeviceClass, Evaluator ev) { return provisional_coefficients(ev); };
  const CalDesign old_d = calibration_design(*dev, {Evaluator::Tape, Evaluator::Kernel}, design_rows);
  const CalDesign new_d = calibration_design(*dev, {Evaluator::Tape, Evaluator::Kernel}, provisional);
  const CalDesign made = calibration_design(*dev, {Evaluator::Tape, Evaluator::Kernel});
  ASSERT_EQ(made.error, "");
  EXPECT_EQ(made.manifest, old_d.manifest);
  ASSERT_EQ(made.runs.size(), old_d.runs.size());
  for (std::size_t i = 0; i < made.runs.size(); ++i) EXPECT_EQ(made.runs[i].name, old_d.runs[i].name);
  ASSERT_EQ(old_d.error, "");
  ASSERT_EQ(new_d.error, "");
  std::set<std::string> old_runs, new_runs;
  for (const CalRun& r : old_d.runs) old_runs.insert(r.name);
  for (const CalRun& r : new_d.runs) new_runs.insert(r.name);
  for (const std::string& n : old_runs)
    if (!new_runs.count(n)) std::printf("consumer design run=\"%s\" design=admitted provisional=dropped\n", n.c_str());
  for (const std::string& n : new_runs)
    if (!old_runs.count(n)) std::printf("consumer design run=\"%s\" design=dropped provisional=admitted\n", n.c_str());
  std::printf("consumer design design_runs=%zu provisional_runs=%zu manifest_changed=%s\n", old_runs.size(), new_runs.size(),
              old_d.manifest == new_d.manifest ? "no" : "yes");
  for (std::size_t i = 0; i < std::max(old_d.manifest.size(), new_d.manifest.size()); ++i) {
    const std::string o = i < old_d.manifest.size() ? old_d.manifest[i] : "", n = i < new_d.manifest.size() ? new_d.manifest[i] : "";
    if (o != n) std::printf("consumer design manifest design=\"%s\" provisional=\"%s\"\n", o.c_str(), n.c_str());
  }
}

// The design's own admission price of apple_tile's seam scan (kDesignAppleScanPs, the coordinator's option b): 100 ps
// in apple_tile's design, 2 ns in vulkan_core's, and production at the provisional 2 ns on both classes.
TEST(ExprConsumers, OnlyTheDesignPricesAppleTilesSeamScanAt100ps) {
  for (Evaluator ev : {Evaluator::Tape, Evaluator::Kernel}) {
    EXPECT_EQ(design_rows(gpu::DeviceClass::AppleTile, ev).scan_fs.value(), 100'000u);
    EXPECT_EQ(design_rows(gpu::DeviceClass::VulkanCore, ev).scan_fs.value(), 2'000'000u);
    EXPECT_EQ(provisional_coefficients(ev).scan_fs.value(), 2'000'000u);
    for (gpu::DeviceClass cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore})
      EXPECT_EQ(coefficients(cls, ev).scan_fs.value(), 2'000'000u);
    Coefficients rest = design_rows(gpu::DeviceClass::AppleTile, ev);
    rest.scan_fs = provisional_coefficients(ev).scan_fs;
    EXPECT_EQ(rest, provisional_coefficients(ev)) << "the design differs from the provisional rows in the scan alone";
  }
}

// The timed sweep's fit mode admits and preflights its points by the design's rows, judge by the table: on tape
// 2 x 65,536, one step, a 769-unit flags chunk (49 million seam-scan words) is under fit's 6 ms admission at the design's
// 100 ps a word, and over it at the table's provisional 2 ns.
TEST(ExprConsumers, TheFitSweepIsAdmittedByTheDesignsRows) {
  for (Evaluator ev : {Evaluator::Tape, Evaluator::Kernel}) {
    EXPECT_EQ(sweep_admission_rows(true, gpu::DeviceClass::AppleTile, ev), design_rows(gpu::DeviceClass::AppleTile, ev));
    EXPECT_EQ(sweep_admission_rows(false, gpu::DeviceClass::AppleTile, ev), coefficients(gpu::DeviceClass::AppleTile, ev));
  }
  const StreamsLayout l = streams_layout(2, 65536, 1);
  const auto counts = counts_of(l, 10);
  const std::uint64_t fit = single_ps(Pass::Flags, sweep_admission_rows(true, gpu::DeviceClass::AppleTile, Evaluator::Tape), counts, l, 769),
                      judge = single_ps(Pass::Flags, sweep_admission_rows(false, gpu::DeviceClass::AppleTile, Evaluator::Tape), counts, l, 769);
  std::printf("consumer fit-admission grid=2x65536 units=769 pass=flags fit_ms=%.3f judge_ms=%.3f\n", double(fit) / 1e9,
              double(judge) / 1e9);
  EXPECT_LT(fit, 6'000'000'000ull);
  EXPECT_GT(judge, 6'000'000'000ull);
}

// The lowered plan's charge at the sitting's tight points (the coordinator's check, 2026-12-16): for each Calibrated
// fix-up and flags row of sitting 125436's record (sitting_125436_rows), every point that determines its fixed term
// (fixed_determination) is priced as the planner prices it: the point's frame instantiated on trace apple_tile under the
// record's figures in the form the sitting measured (Form::Separate, declared 6 a chunk), its work's PassCut for the
// pass, and the point's own chunks (their units, from the artifact) charged at the dispatches each recorded (one
// dispatch's figure, the fixed term again for each further one: the charge the fused form makes exactly, declared
// equal to recorded). That charge is at most the measured time (the point's target: median less min(empty median, B) a
// bracket) times the headroom (1.10), the whole-chunk bound (2: the single check proved fix-up's and flags' fixed term
// at twice its stage-1 figure) and N3's tightness (1 + kTightWithin). The charge at the declared 6 (PassCut::at) is
// printed beside it: the over-charge the fused form removes. Runs on a sitting's six artifacts, named by
// PLD_EXPRNODES_SITTING (a directory); skipped without it.
TEST(ExprConsumers, TheLoweredPlanChargesTheSittingsTightPointsWithinTheirBound) {
  const char* dir = std::getenv("PLD_EXPRNODES_SITTING");
  if (!dir || !*dir) GTEST_SKIP() << "PLD_EXPRNODES_SITTING names no sitting's artifacts";
  std::vector<std::string> paths;
  for (Evaluator ev : {Evaluator::Tape, Evaluator::Kernel})
    for (Pass p : {Pass::Evaluate, Pass::Fixup, Pass::Flags})
      paths.push_back(std::string(dir) + "/" + calibration_artifact_file(calibration_fit_name(ev, p)));
  std::string error;
  const std::vector<SittingFit> fits = refit_sitting(paths, &error);
  ASSERT_EQ(error, "");
  auto dev = gpu::trace::TraceDevice::running(gpu::DeviceClass::AppleTile);
  const double bound = 2.0 * 1.10 * (1 + graph::check::kTightWithin);
  std::size_t judged = 0, over = 0;
  for (const SittingFit& f : fits) {
    if (f.pass == Pass::Evaluate) continue;
    const Coefficients table = sitting_125436_rows(f.ev);
    if (table.provenance[int(f.pass)] != graph::Cost::Provenance::Calibrated) continue;
    Options o;
    o.form = Form::Separate;
    o.coefficients = priced(table);
    ASSERT_FALSE(f.c.refused) << f.name << ": " << f.c.refusal;
    const FixedDetermination d = fixed_determination(f.name, f.art.points, f.c);
    ASSERT_GT(d.points.size(), 0u) << f.name;
    const CalDesign design = calibration_design(*dev, {f.ev});
    ASSERT_EQ(design.error, "");
    for (const FixedDetermination::Point& pt : d.points) {
      // The artifact's point (at the pass it entered at: its larger target) and the design's run of the same name.
      const graph::check::SweepPoint* q = nullptr;
      for (const graph::check::SweepPoint& x : f.art.points)
        if (x.shape == pt.shape && x.chunks == pt.chunks && (!q || x.median_ps > q->median_ps)) q = &x;
      ASSERT_NE(q, nullptr) << pt.shape;
      const std::string run = pt.shape.substr(0, pt.shape.rfind('.')) + ".K" + std::to_string(pt.chunks);
      const CalRun* r = nullptr;
      for (const CalRun& x : design.runs)
        if (x.name == run) r = &x;
      ASSERT_NE(r, nullptr) << run;
      const CalSet& set = design.sets[r->set];
      const auto reg = f.ev == Evaluator::Tape ? tape_registry(o) : kernel_registry(set.pkg, o);
      FrameSetup fs(*dev, reg, r->frame, set.pkg, *set.res, r->steps);
      ASSERT_EQ(fs.error, "") << run;
      const graph::Instantiated in = graph::instantiate(fs.ic);
      ASSERT_TRUE(in.instance) << run << ": " << in.error;
      const graph::PassCut* cut = nullptr;
      for (const graph::Work& w : in.instance->works)
        if ((w.implementation == kTapeImplementation || w.implementation == kKernelImplementation) && int(f.pass) < int(w.cuts.size()))
          cut = &w.cuts[int(f.pass)];
      ASSERT_NE(cut, nullptr) << run;
      std::size_t unit_at = 0;
      while (unit_at < q->columns.size() && q->columns[unit_at].first != "unit") ++unit_at;
      ASSERT_LT(unit_at, q->columns.size());
      double charge_ps = 0, at_recorded_ps = 0;
      std::string units;
      for (std::size_t k = 0; k < q->chunk_columns.size(); ++k) {
        const std::uint64_t u = q->chunk_columns[k][unit_at];
        charge_ps += double(cut->at(u));
        // The same chunk charged at the dispatches it recorded (one dispatch's figure, the fixed term again for each
        // further one; these passes have no per-dispatch count): what an exact charge would give. Printed only.
        const std::uint32_t rec = k < q->chunk_dispatches.size() ? q->chunk_dispatches[k] : cut->dispatches;
        at_recorded_ps += double(cut->single(u)) + double(rec > 0 ? rec - 1 : 0) * double(cut->fixed.value()) / 1000;
        units += (units.empty() ? "" : ",") + std::to_string(u);
      }
      const double ratio_declared = pt.target_ps > 0 ? charge_ps / pt.target_ps : 0;
      const double ratio = pt.target_ps > 0 ? at_recorded_ps / pt.target_ps : 0;
      ++judged, over += ratio > bound;
      std::printf("consumer plan-charge fit=%s point=\"%s\" K=%u chunk_units=%s recorded_dispatches=%s declared_dispatches=%u "
                  "fixed_share=%.1f%% target_ns=%.0f at_declared_ns=%.0f ratio_at_declared=%.3f bound=%.3f%s "
                  "at_recorded_ns=%.0f ratio=%.3f\n",
                  f.name.c_str(), pt.shape.c_str(), pt.chunks, units.c_str(),
                  [&] {
                    std::string d;
                    for (std::uint32_t n : q->chunk_dispatches) d += (d.empty() ? "" : ",") + std::to_string(n);
                    return d;
                  }().c_str(),
                  cut->dispatches, 100 * pt.share, pt.target_ps / 1000, charge_ps / 1000, ratio_declared, bound,
                  ratio > bound ? " OVER" : "", at_recorded_ps / 1000, ratio);
      EXPECT_LE(ratio, bound) << f.name << " " << pt.shape << " K=" << pt.chunks
                              << ": the exact charge is past the measured time's bound";
    }
  }
  std::printf("consumer plan-charge judged=%zu over=%zu\n", judged, over);
  EXPECT_GT(judged, 0u);
}

}  // namespace
}  // namespace palladion::render::exprnodes::test
