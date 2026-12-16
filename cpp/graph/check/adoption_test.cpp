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
    Cost row{Cost::Fs::fs(1'234'567), {}, {}};
    row.provenance = Cost::Provenance::Calibrated;
    row.swept = {{"fixed", 1, 1}};
    row.swept_run = {1, 2};
    row.provisional = Cost::Terms{Cost::Fs::fs(1'000'000'000), {}, {}};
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
    EXPECT_TRUE(w.close());
    EXPECT_TRUE(w.verdict(fit.name, row, "", chain ? std::optional<std::string_view>("") : std::nullopt));
    EXPECT_TRUE(clear_calibration_guard(raw));
    std::ifstream in(raw);
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    gzFile out = gzopen((root / file).c_str(), "wb9");
    EXPECT_NE(out, nullptr);
    if (out) {
      EXPECT_EQ(gzwrite(out, text.data(), unsigned(text.size())), int(text.size()));
      EXPECT_EQ(gzclose(out), Z_OK);
    }
    return {"other", cls, row, "fixture", file, calibration_row_digest(row), {}};
  }

  void rejects(const CalibrationRegistration& row, const std::string& why) {
    const auto result = check_calibration_adoptions({&row, 1}, root);
    ASSERT_FALSE(result.errors.empty());
    EXPECT_NE(result.errors.front().find(row.name), std::string::npos) << result.errors.front();
    EXPECT_NE(result.errors.front().find(why), std::string::npos) << result.errors.front();
  }
};

TEST_F(AdoptionFixture, ChecksTheRegisteredPriceTheStandingAndTheRunNotJustTheFilename) {
  rejects(fixture(false), "chain-owed");
  const auto row = fixture(true);
  const auto result = check_calibration_adoptions({&row, 1}, root);
  ASSERT_TRUE(result.errors.empty()) << result.errors.front();
  auto changed = row;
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
  auto missing = row;
  missing.ruling.clear();
  rejects(missing, "legacy");
  std::array rows{row, row};
  const auto twice = check_calibration_adoptions(rows, root);
  ASSERT_FALSE(twice.errors.empty());
  EXPECT_NE(twice.errors.back().find("one ruling"), std::string::npos) << twice.errors.back();
  const auto checked = fixture(true);
  fs::copy_file(root / checked.artifact_path, (root / row.artifact_path).parent_path() / (row.name + ".fixture.points.txt.gz"));
  rejects(row, "superseded");
}

}  // namespace
}  // namespace palladion::graph::check
