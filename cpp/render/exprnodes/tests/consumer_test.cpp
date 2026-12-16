// The consumer comparison for apple_tile's calibrated fix-up and flags rows (cost.cpp, coefficients()): every frame the
// node's own checks plan on apple_tile, at the class's default bound, under the provisional row (old) and the table
// (new), with each pass template's chunk count side by side. A line a frame, evaluator and pass is printed; the test
// asserts what the rows may change (only fix-up's and flags' cuts, never evaluate's) and prints every change.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <set>

#include "calibrate_sweep.h"
#include "fixtures.h"
#include "palladion/gpu/trace.h"
#include "palladion/render/exprnodes/cost.h"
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

TEST(ExprConsumers, TheCalibratedRowsChangeOnlyFixupAndFlagsCutsOnAppleTile) {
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

// The calibration design reads its cap and tiny shapes from the provisional rows (design_rows): the runs it would make
// under the table instead, by name, beside the design's own; the design the default makes is the provisional one.
TEST(ExprConsumers, TheCalibrationDesignReadsTheProvisionalRows) {
  auto dev = gpu::trace::TraceDevice::running(gpu::DeviceClass::AppleTile);
  const auto provisional = [](gpu::DeviceClass, Evaluator ev) { return provisional_coefficients(ev); };
  const CalDesign old_d = calibration_design(*dev, {Evaluator::Tape, Evaluator::Kernel}, provisional);
  const CalDesign new_d = calibration_design(*dev, {Evaluator::Tape, Evaluator::Kernel}, coefficients);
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
    if (!new_runs.count(n)) std::printf("consumer design run=\"%s\" provisional=admitted table=dropped\n", n.c_str());
  for (const std::string& n : new_runs)
    if (!old_runs.count(n)) std::printf("consumer design run=\"%s\" provisional=dropped table=admitted\n", n.c_str());
  std::printf("consumer design provisional_runs=%zu table_runs=%zu manifest_changed=%s\n", old_runs.size(), new_runs.size(),
              old_d.manifest == new_d.manifest ? "no" : "yes");
  for (std::size_t i = 0; i < std::max(old_d.manifest.size(), new_d.manifest.size()); ++i) {
    const std::string o = i < old_d.manifest.size() ? old_d.manifest[i] : "", n = i < new_d.manifest.size() ? new_d.manifest[i] : "";
    if (o != n) std::printf("consumer design manifest provisional=\"%s\" table=\"%s\"\n", o.c_str(), n.c_str());
  }
}

// The timed sweep's fit mode admits and preflights its points by the provisional rows, judge by the table: on tape
// 2 x 65,536, one step, a 769-unit flags chunk is over fit's 6 ms admission by the provisional rows (the guard fit's
// forced chunk sizes rely on), and far under it by the table, past the sitting's swept seam scan.
TEST(ExprConsumers, TheFitSweepIsAdmittedByTheProvisionalRows) {
  for (Evaluator ev : {Evaluator::Tape, Evaluator::Kernel}) {
    EXPECT_EQ(sweep_admission_rows(true, gpu::DeviceClass::AppleTile, ev), provisional_coefficients(ev));
    EXPECT_EQ(sweep_admission_rows(false, gpu::DeviceClass::AppleTile, ev), coefficients(gpu::DeviceClass::AppleTile, ev));
  }
  const StreamsLayout l = streams_layout(2, 65536, 1);
  const auto counts = counts_of(l, 10);
  const std::uint64_t fit = single_ps(Pass::Flags, sweep_admission_rows(true, gpu::DeviceClass::AppleTile, Evaluator::Tape), counts, l, 769),
                      judge = single_ps(Pass::Flags, sweep_admission_rows(false, gpu::DeviceClass::AppleTile, Evaluator::Tape), counts, l, 769);
  std::printf("consumer fit-admission grid=2x65536 units=769 pass=flags fit_ms=%.3f judge_ms=%.3f\n", double(fit) / 1e9,
              double(judge) / 1e9);
  EXPECT_GT(fit, 6'000'000'000ull);
  EXPECT_LT(judge, 6'000'000'000ull);
}

}  // namespace
}  // namespace palladion::render::exprnodes::test
