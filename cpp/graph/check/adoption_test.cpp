#include <gtest/gtest.h>
#include <zlib.h>

#include <array>
#include <filesystem>
#include <fstream>
#include <unistd.h>

#include "harness.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/today.h"
#include "palladion/render/regions/composite.h"
#include "kinds.h"
#include "palladion/graph/check/calibrate_io.h"
#include "palladion/graph/check/calibration_checks.h"

namespace palladion::graph::check {
namespace {

namespace fs = std::filesystem;

TEST(Adoption, EveryRegisteredCalibrationHasItsCheckedSweep) {
  Registry registry(*world());
  register_runs(registry);
  register_shutter(registry);
  register_today_kinds(registry);
  register_engine_forms(registry);
  render::regions::register_composite(registry);
  const auto result = check_calibration_adoptions(*registry.freeze(), fs::current_path());
  for (const auto& error : result.errors) ADD_FAILURE() << error;
  for (const auto& line : result.lines) std::puts(line.c_str());
  ASSERT_FALSE(result.lines.empty());
}

class AdoptionFixture : public ::testing::Test {
 protected:
  fs::path root;
  void SetUp() override {
    auto path = (fs::temp_directory_path() / "graph-adoption-XXXXXX").string();
    ASSERT_NE(::mkdtemp(path.data()), nullptr);
    root = path;
    fs::create_directories(root / "lane/calibration");
  }
  void TearDown() override { if (!root.empty()) fs::remove_all(root); }

  CalibrationRegistration fixture(bool chain) {
    const auto cls = gpu::DeviceClass::AppleTile;
    const auto raw = (root / "fixture.txt").string();
    const auto file = "lane/calibration/other.fixture.points.txt.gz";
    CalibrationSpec spec;
    spec.terms = {"fixed"};
    spec.run_id = "fixture";
    spec.device_class = cls;
    const NamedSpec fit{"fit", spec};
    CalibrationArtifactWriter w;
    EXPECT_TRUE(w.open(raw, {&fit, 1}));
    std::vector<SweepPoint> points;
    for (std::uint32_t pass : {0u, 1u})
      for (std::uint32_t k : {1u, 2u, 4u, 8u}) {
        SweepPoint point;
        point.shape = "fixture";
        point.growing = point.eligible = point.timestamps = true;
        point.executor = "hardware";
        point.device_class = cls;
        point.pass = pass;
        point.chunks = k;
        point.extent = k;
        point.chunk_units = point.declared_dispatches = 1;
        point.columns = {{"fixed", k}, {"unit", k}};
        point.per_dispatch_columns = {"fixed"};
        point.chunk_dispatches.assign(k, 1);
        point.chunk_columns.assign(k, {1, 1});
        point.samples_ns.assign(kTimingRepeats, 6000 + 4000 * k);
        point.median_ps = median_of_ns(point.samples_ns);
        point.empty_samples_ns.assign(kTimingRepeats, 6000);
        point.empty_median_ps = median_of_ns(point.empty_samples_ns);
        EXPECT_TRUE(w.add(point));
        points.push_back(point);
      }
    EXPECT_TRUE(w.close());
    auto result = calibrate_named_cost(points, fit);
    EXPECT_EQ(result.provenance, Cost::Provenance::Calibrated) << result.refusal;
    Cost row = result.envelope;
    row.swept = {{"fixed", 1, 1}};
    row.swept_run = {1, 8};
    row.provisional = Cost::Terms{Cost::Fs::fs(1'000'000'000), {}, {}};
    PassCut cut;
    cut.fixed = row.fixed;
    PlanCharges prices;
    for (const auto& charge : result.charges)
      prices[charge.input] = points[charge.input].chunks * cut.at_fs(1);
    const auto proof = check_calibration_row(result, prices);
    EXPECT_TRUE(w.verdict(fit.name, proof, chain ? std::optional<std::string_view>("") : std::nullopt));
    EXPECT_TRUE(clear_calibration_guard(raw));
    std::ifstream in(raw);
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    gzFile out = gzopen((root / file).c_str(), "wb9");
    EXPECT_NE(out, nullptr);
    if (out) {
      EXPECT_EQ(gzwrite(out, text.data(), unsigned(text.size())), int(text.size()));
      EXPECT_EQ(gzclose(out), Z_OK);
    }
    return {"other", cls, row, "fixture", file, calibration_row_digest(row), {}, calibration_range_digest(row)};
  }

  void rejects(const CalibrationRegistration& row, const std::string& why) {
    const auto result = check_calibration_adoptions({&row, 1}, root);
    ASSERT_FALSE(result.errors.empty());
    EXPECT_NE(result.errors.front().find(row.name), std::string::npos) << result.errors.front();
    EXPECT_NE(result.errors.front().find(why), std::string::npos) << result.errors.front();
  }
};

TEST_F(AdoptionFixture, AStagedRowKeepsItsBoundsForTheChainButProductionIsProvisional) {
  auto pending = fixture(false);
  pending.row.provenance = Cost::Provenance::Provisional;
  EXPECT_TRUE(check_calibration_adoptions({&pending, 1}, root).errors.empty());
  const auto cost = pending.production_cost();
  EXPECT_EQ(cost.provenance, Cost::Provenance::Provisional);
  EXPECT_TRUE(cost.swept.empty());
  EXPECT_FALSE(cost.swept_run);
  EXPECT_FALSE(cost.provisional);
  EXPECT_EQ(calibration_row_digest(cost), pending.row_digest);
  EXPECT_EQ(calibration_range_digest(pending.row), pending.range_digest);
}

TEST_F(AdoptionFixture, ChecksTheRegisteredPriceTheStandingAndTheRunNotJustTheFilename) {
  rejects(fixture(false), "chain-owed");
  const auto row = fixture(true);
  const auto result = check_calibration_adoptions({&row, 1}, root);
  ASSERT_TRUE(result.errors.empty()) << result.errors.front();
  auto changed = row;
  changed.row.swept.front().max++;
  rejects(changed, "range");
  changed = row;
  changed.row.swept_run->max++;
  rejects(changed, "range");
  changed = row;
  changed.row.provisional->fixed = Cost::Fs::fs(1);
  rejects(changed, "fallback");
  changed = row;
  changed.row.fixed = Cost::Fs::fs(row.row.fixed.value() + 1);
  rejects(changed, "digest");
  changed.row_digest = calibration_row_digest(changed.row);
  rejects(changed, "digest");
  changed = row;
  changed.run_id = "different";
  changed.artifact_path = "lane/calibration/other.different.points.txt.gz";
  fs::copy_file(root / row.artifact_path, root / changed.artifact_path);
  rejects(changed, "run id does not match");
  changed = row;
  changed.ruling = "e4, 2026-12-16";
  rejects(changed, "legacy v2");
}

TEST_F(AdoptionFixture, ARulingDoesNotSurviveANewCheckedArtifactForItsRow) {
  Registry registry(*world());
  register_runs(registry);
  const auto* implementation = registry.implementation("g.run.filter", "g.run.filter");
  ASSERT_NE(implementation, nullptr);
  ASSERT_EQ(implementation->exec.calibrations.size(), 1u);
  const auto row = implementation->exec.calibrations.front();
  ASSERT_EQ(row.ruling, "e4, 2026-12-16");
  fs::create_directories((root / row.artifact_path).parent_path());
  fs::copy_file(fs::current_path() / row.artifact_path, root / row.artifact_path);
  auto wider = row;
  wider.row.swept[2].max++;
  wider.range_digest = calibration_range_digest(wider.row);
  rejects(wider, "range");
  auto missing = row;
  missing.ruling.clear();
  rejects(missing, "legacy");
  std::array rows{row, row};
  const auto twice = check_calibration_adoptions(rows, root);
  ASSERT_FALSE(twice.errors.empty());
  EXPECT_NE(twice.errors.back().find("one ruling"), std::string::npos) << twice.errors.back();
  // A self-consistent old record, but under a spec this build no longer uses. It must fail
  // the rebuilt-spec check, not just the eventually different digest.
  const auto file = root / row.artifact_path;
  auto old = read_calibration_artifact(file.string());
  ASSERT_TRUE(old);
  old->specs.front().spec.headroom = 0.12;
  auto text = format_calibration_artifact(old->specs, old->points);
  text.replace(0, text.find('\n'), "palladion-calibration-artifact 2");
  const auto publish = text.find(" publish=");
  text.erase(publish, text.find('\n', publish) - publish);
  const auto pending = text.find("pending run_id=");
  text.erase(pending, text.find('\n', pending) + 1 - pending);
  gzFile changed = gzopen(file.c_str(), "wb9");
  ASSERT_NE(changed, nullptr);
  ASSERT_EQ(gzwrite(changed, text.data(), unsigned(text.size())), int(text.size()));
  ASSERT_EQ(gzclose(changed), Z_OK);
  rejects(row, "headroom recorded");
  fs::copy_file(fs::current_path() / row.artifact_path, file, fs::copy_options::overwrite_existing);
  const auto checked = fixture(true);
  fs::copy_file(root / checked.artifact_path, (root / row.artifact_path).parent_path() / (row.name + ".fixture.points.txt.gz"));
  rejects(row, "superseded");
}

}  // namespace
}  // namespace palladion::graph::check
