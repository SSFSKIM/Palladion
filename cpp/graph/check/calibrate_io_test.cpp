// A sitting's artifact (palladion/graph/check/calibrate_io.h) on the CPU: written to a file, it reads back to the same
// SweepPoints, bit for bit, and its refit (refit_calibration through the filter's specs, calibrate_filter_fit.h) to the
// sitting's CostCalibration, for a Calibrated fit and a refused one; a rebuilt spec that is not the recorded one and an
// ineligible point are refused by name; an artifact that is incomplete, foreign or self-contradicting does not read.
#include "palladion/graph/check/calibrate_io.h"

#include <gtest/gtest.h>

#include <fcntl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#include <bit>
#include <csignal>
#include <cmath>
#include <cstdio>
#include <cerrno>
#include <filesystem>
#include <functional>
#include <fstream>
#include <string>
#include <tuple>
#include <vector>

#include "calibrate_filter_fit.h"
#include "calibrate_io_decision.h"

namespace palladion::graph::check {
namespace {

constexpr std::uint64_t kB = 6'000;  // ns
// ps a unit: every chunk's pixels a multiple of 20, so every median is whole nanoseconds.
constexpr double kFixed = 4'000'000, kTaps = 50, kTexels = 250, kDepth = 140'000;

std::uint64_t taps_of(std::uint32_t r) { return (2 * std::uint64_t(r) + 1) * (2 * std::uint64_t(r) + 1) + 1; }

/// A point of the filter's sweep: K equal chunks of width x rows at `radius`, exact against the truth plus kB.
SweepPoint filter_point(const std::string& shape, bool growing, std::uint32_t width, std::uint32_t rows,
                        std::uint32_t radius, std::uint32_t k, std::uint32_t pass) {
  SweepPoint p;
  p.shape = shape;
  p.growing = growing;
  p.chunks = k;
  p.pass = pass;
  p.eligible = true;
  p.device_class = gpu::DeviceClass::AppleTile;
  p.device = "apple_tile hardware, validation off";
  p.executor = "hardware";
  p.timestamps = true;
  p.per_dispatch_columns = {"fixed", "depth"};
  p.declared_dispatches = 1;
  const std::uint64_t px = std::uint64_t(width) * rows;
  const std::vector<std::uint64_t> c{1, rows, taps_of(radius) * px, px, taps_of(radius)};
  p.chunk_columns.assign(k, c);
  p.chunk_dispatches.assign(k, 1);
  p.extent = std::uint64_t(k) * rows;
  p.chunk_units = rows;
  p.columns = {{"fixed", k}, {"unit", k * c[1]}, {"taps", k * c[2]}, {"texels", k * c[3]}, {"depth", k * c[4]}};
  const double ps = k * (kFixed + kTaps * double(c[2]) + kTexels * double(c[3]) + kDepth * double(c[4]));
  p.estimate_ps = std::uint64_t(ps);
  const std::uint64_t ns = std::uint64_t(std::llround(ps / 1000.0)) + kB;
  for (std::uint32_t i = 0; i < kTimingRepeats; ++i) p.samples_ns.push_back(ns + (i % 3));
  p.median_ps = median_of_ns(p.samples_ns);
  p.empty_samples_ns.assign(kTimingRepeats, kB);
  p.empty_median_ps = median_of_ns(p.empty_samples_ns);
  return p;
}

/// A sweep in the form calibrate_filter.h measures (its earlier defaults: 80 x 2 at K 1, 4, 12, 36), 108 points over two passes.
std::vector<SweepPoint> filter_sweep() {
  std::vector<SweepPoint> out;
  for (std::uint32_t pass = 0; pass < 2; ++pass)
    for (std::uint32_t r : {1u, 2u, 4u}) {
      for (const auto [w, rows] : {std::pair{80u, 2u}, {1920u, 16u}, {2560u, 8u}})
        for (std::uint32_t k : {1u, 4u, 12u, 36u})
          out.push_back(filter_point("grow." + std::to_string(w) + "x" + std::to_string(rows) + ".r" + std::to_string(r),
                                     true, w, rows, r, k, pass));
      for (const auto [w, h] : {std::pair{2560u, 1440u}, {3840u, 2160u}})
        for (std::uint32_t k : {4u, 12u, 36u})
          out.push_back(filter_point("split." + std::to_string(w) + "x" + std::to_string(h) + ".r" + std::to_string(r),
                                     false, w, h / k, r, k, pass));
    }
  return out;
}

auto fields(const SweepPoint& p) {
  return std::tie(p.shape, p.growing, p.granularity, p.extent, p.chunk_units, p.chunks, p.pass, p.columns,
                  p.per_dispatch_columns, p.chunk_dispatches, p.declared_dispatches, p.chunk_columns, p.brackets,
                  p.estimate_ps, p.calibrated, p.samples_ns, p.median_ps, p.empty_samples_ns, p.empty_median_ps, p.eligible,
                  p.device_class, p.device, p.refusal, p.executor, p.validated, p.timestamps);
}

void expect_same_points(const std::vector<SweepPoint>& a, const std::vector<SweepPoint>& b) {
  ASSERT_EQ(a.size(), b.size());
  for (std::size_t i = 0; i < a.size(); ++i) EXPECT_TRUE(fields(a[i]) == fields(b[i])) << "point " << i << " differs";
}

bool same_double(double a, double b) { return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b); }

void expect_same_fit(const CostCalibration& a, const CostCalibration& b) {
  ASSERT_EQ(a.fit.size(), b.fit.size());
  for (std::size_t i = 0; i < a.fit.size(); ++i) {
    const TermFit &x = a.fit[i], &y = b.fit[i];
    EXPECT_TRUE(x.name == y.name && same_double(x.fitted_ps, y.fitted_ps) && x.envelope_fs == y.envelope_fs &&
                x.fitted == y.fitted && x.calibrated == y.calibrated && x.raised_from_ps.has_value() == y.raised_from_ps.has_value() &&
                (!x.raised_from_ps || same_double(*x.raised_from_ps, *y.raised_from_ps)) && x.note == y.note &&
                x.run_min == y.run_min && x.run_max == y.run_max && same_double(x.chunk_min, y.chunk_min) &&
                same_double(x.chunk_max, y.chunk_max))
        << "term " << x.name;
  }
  EXPECT_EQ(a.envelope, b.envelope);
  EXPECT_EQ(a.points, b.points);
  EXPECT_EQ(a.varied, b.varied);
  EXPECT_EQ(a.passes, b.passes);
  EXPECT_EQ(a.run_id, b.run_id);
  EXPECT_EQ(a.provenance, b.provenance);
  EXPECT_EQ(a.refusal, b.refusal);
  EXPECT_EQ(a.refused, b.refused);
  EXPECT_EQ(a.lines, b.lines);
  EXPECT_EQ(a.bracket_ns, b.bracket_ns);
  EXPECT_EQ(a.bracket_source, b.bracket_source);
  EXPECT_EQ(a.empty_median_ns, b.empty_median_ns);
  ASSERT_EQ(a.intercepts.size(), b.intercepts.size());
  for (std::size_t i = 0; i < a.intercepts.size(); ++i) {
    const BracketReading &x = a.intercepts[i], &y = b.intercepts[i];
    EXPECT_TRUE(x.shape == y.shape && x.pass == y.pass && x.granularity == y.granularity && x.ks == y.ks &&
                same_double(x.intercept_ns, y.intercept_ns) && same_double(x.se_ns, y.se_ns) && x.qualified == y.qualified &&
                x.why == y.why)
        << "reading " << i;
  }
  EXPECT_EQ(a.single_forms, b.single_forms);
  EXPECT_TRUE(same_double(a.slack, b.slack));
}

constexpr const char* kRun = "gate-run 7";  // a space: escaped

/// A file of this test's own, removed at its end.
struct TempFile {
  explicit TempFile(const std::string& tag = "artifact")
      : path((std::filesystem::temp_directory_path() /
              ("pld-calibrate-io-" + std::to_string(::getpid()) + "-" +
               ::testing::UnitTest::GetInstance()->current_test_info()->name() + "-" + tag + ".txt"))
                 .string()) {}
  TempFile(const TempFile&) = delete;
  TempFile& operator=(const TempFile&) = delete;
  ~TempFile() { std::remove(path.c_str()); }
  std::string path;
};

void checked_sweep(const TempFile& file, const std::vector<NamedSpec>& specs, const std::vector<SweepPoint>& points,
                   std::optional<std::string_view> chain = "", std::string_view sweep_error = "") {
  CalibrationArtifactWriter writer;
  ASSERT_TRUE(writer.open(file.path, specs));
  for (const auto& p : points) ASSERT_TRUE(writer.add(p));
  ASSERT_TRUE(writer.close());
  const auto fit = calibrate_cost(points, specs.front().spec);
  if (fit.provenance == Cost::Provenance::Calibrated) {
    ASSERT_TRUE(writer.verdict(specs.front().name, fit.envelope, sweep_error, chain));
    ASSERT_TRUE(clear_calibration_guard(file.path));
  }
}

std::string contents(const TempFile& f) {
  std::ifstream in(f.path);
  return {std::istreambuf_iterator<char>(in), {}};
}

std::pair<int, std::string> run_refit(const std::string& path, const char* mode = nullptr, bool refusal_only = false) {
  const TempFile output("command-output");
  const int fd = ::open(output.path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
  if (fd < 0) return {-1, "cannot capture refit output"};
  const char* args[5] = {PLD_GRAPH_CALIBRATE_REFIT};
  int argc = 1;
  if (mode) args[argc++] = mode;
  if (refusal_only) args[argc++] = "--refusal-only";
  args[argc] = path.c_str();
  const pid_t pid = ::fork();
  if (pid == 0) {
    if (::dup2(fd, STDOUT_FILENO) < 0 || ::dup2(fd, STDERR_FILENO) < 0) ::_exit(126);
    if (fd > STDERR_FILENO) ::close(fd);
    ::execv(args[0], const_cast<char* const*>(args));
    ::_exit(127);
  }
  ::close(fd);
  if (pid < 0) return {-1, "cannot fork refit"};
  int rc = 0;
  while (::waitpid(pid, &rc, 0) < 0)
    if (errno != EINTR) return {-1, "cannot wait for refit"};
  return {WIFEXITED(rc) ? WEXITSTATUS(rc) : -1, contents(output)};
}

void expect_status(const TempFile& f, CalibrationState expected, int code, const std::string& label) {
  const auto status = calibration_status(f.path);
  EXPECT_EQ(status.state, expected) << status.reason;
  const auto [rc, line] = run_refit(f.path, "--status");
  EXPECT_EQ(rc, code) << line;
  EXPECT_TRUE(line.starts_with("status=" + label + " reason=")) << line;
  EXPECT_EQ(line.find('\n'), line.size() - 1) << line;
}

std::string legacy(std::string s, int version) {
  s.replace(0, s.find('\n'), "palladion-calibration-artifact " + std::to_string(version));
  if (const auto publish = s.find(" publish="); publish != std::string::npos)
    s.erase(publish, s.find('\n', publish) - publish);
  const auto at = s.find("pending run_id=");
  s.erase(at, s.find('\n', at) + 1 - at);
  return s;
}

CalibrationArtifact written_and_read(const std::vector<SweepPoint>& points) {
  const TempFile f;
  std::string error;
  const std::vector<NamedSpec> specs = calibrate_filter_specs(kRun, gpu::DeviceClass::AppleTile);
  checked_sweep(f, specs, points);
  const std::optional<CalibrationArtifact> a = read_calibration_artifact(f.path, &error);
  if (!a) {
    ADD_FAILURE() << error;
    return {};
  }
  return *a;
}

/// The artifact written and read back holds the same specs and points, and its refit is the sitting's fit.
void round_trip(const std::vector<SweepPoint>& points) {
  const CalibrationArtifact a = written_and_read(points);
  EXPECT_EQ(a.run_id, kRun);
  EXPECT_EQ(a.device_class, gpu::DeviceClass::AppleTile);
  const std::vector<NamedSpec> specs = calibrate_filter_specs(kRun, gpu::DeviceClass::AppleTile);
  ASSERT_EQ(a.specs.size(), specs.size());
  for (std::size_t i = 0; i < specs.size(); ++i) {
    EXPECT_EQ(a.specs[i].name, specs[i].name);
    EXPECT_EQ(calibration_spec_mismatch(a.specs[i].spec, specs[i].spec), "");
  }
  expect_same_points(points, a.points);
  EXPECT_EQ(format_calibration_artifact(a.specs, a.points), format_calibration_artifact(specs, points));
  const auto sitting = fit_filter_points(points, kRun, gpu::DeviceClass::AppleTile);
  const auto refit = refit_filter_artifact(a);
  ASSERT_EQ(sitting.size(), refit.size());
  for (std::size_t i = 0; i < sitting.size(); ++i) {
    EXPECT_EQ(sitting[i].first, refit[i].first);
    expect_same_fit(sitting[i].second, refit[i].second);
  }
}

TEST(CalibrateIo, TightChargesIncludeTheBandEdgeAndRejectExcessByName) {
  // At the band's edge, a 10% headroom and 1% rounding of the point's charge are both legitimate.
  TightCharge p{0, 1'000'000, 1'000'000 * (1 + kTightWithin), 1'116'555'000, 0.10L};
  std::string line;
  EXPECT_EQ(check_filter_charge("edge", p, p.envelope_fs, line), "") << line;
  EXPECT_NE(line.find("bound="), std::string::npos) << line;
  EXPECT_NE(line.find("rounding="), std::string::npos) << line;
  // The plan overshoots the allowed product. Point rounding is computed from the row, never from the plan.
  auto error = check_filter_charge("above", p, 1'200'000'000, line);
  EXPECT_NE(error.find("above"), std::string::npos) << error;
  EXPECT_NE(error.find("factor=lowered plan/row"), std::string::npos) << error;
  EXPECT_EQ(error.find("factor=rounding"), std::string::npos) << error;
  // A cut a single fs cheaper could still round to the same ps, but fails the independent equality.
  error = check_filter_charge("wrong cut", p, p.envelope_fs - 1, line);
  EXPECT_NE(error.find("wrong cut"), std::string::npos) << error;
  EXPECT_NE(error.find("1116554999"), std::string::npos) << error;
}

// A comment must never release a row. The two verdicts bind the sweep's exact bytes and the actual prices lowered.
// The original tape.fixup verdict's digest, not one obtained by running this writer.
// Replay the notes where they appeared, since they too are inside the sealed bytes.
TEST(CalibrateIo, SingleCandidateKeepsTheRecordedV3Seal) {
  const auto original = read_calibration_artifact(PLD_GRAPH_CALIBRATE_SINGLE_V3);
  ASSERT_TRUE(original);
  ASSERT_EQ(original->specs.size(), 1u);
  ASSERT_EQ(original->sweep_digest, "blake3:4561414fc736be279a46cda4def53c52e4a78052889189e47a0f3542eda1eb02");
  for (bool implicit : {true, false}) {
    const TempFile file;
    CalibrationArtifactWriter writer;
    ASSERT_TRUE(implicit ? writer.open(file.path, original->specs)
                         : writer.open(file.path, original->specs, {"tape.fixup"}, nullptr));
    std::ifstream source(PLD_GRAPH_CALIBRATE_SINGLE_V3);
    std::size_t index = 0;
    for (std::string line; std::getline(source, line);) {
      if (line.starts_with("# note ")) ASSERT_TRUE(writer.note(line.substr(7)));
      if (line.starts_with("point ")) ASSERT_TRUE(writer.add(original->points.at(index++)));
    }
    ASSERT_TRUE(writer.close());
    const auto replay = read_calibration_artifact(file.path);
    ASSERT_TRUE(replay);
    EXPECT_EQ(replay->sweep_digest, original->sweep_digest);
  }
}

// In v3 an empty name is still a name: publish=, name= and fit= all have the same empty value.
TEST(CalibrateIo, EmptySingletonNameStillRoundTripsInV3) {
  const std::vector<NamedSpec> specs{{"", calibrate_filter_specs(kRun, gpu::DeviceClass::AppleTile).front().spec}};
  const auto points = filter_sweep();
  const auto seal = format_calibration_artifact(specs, points);
  ASSERT_NE(seal.find(" publish=\nspec name= hash="), std::string::npos);
  std::string error;
  EXPECT_TRUE(parse_calibration_artifact(seal, &error)) << error;
  const auto fit = calibrate_cost(points, specs.front().spec);
  ASSERT_EQ(fit.provenance, Cost::Provenance::Calibrated);
  const TempFile file;
  CalibrationArtifactWriter w;
  ASSERT_TRUE(w.open(file.path, specs, &error)) << error;
  for (const auto& p : points) ASSERT_TRUE(w.add(p));
  ASSERT_TRUE(w.close());
  EXPECT_EQ(contents(file), seal);
  ASSERT_TRUE(w.verdict("", fit.envelope, "", "", &error)) << error;
  EXPECT_NE(contents(file).find(" fit= row="), std::string::npos);
  ASSERT_TRUE(clear_calibration_guard(file.path, false, &error)) << error;
  const auto a = read_calibration_artifact(file.path, &error);
  ASSERT_TRUE(a) << error;
  EXPECT_EQ(a->candidates, (std::vector<std::string>{""}));
  EXPECT_EQ(a->row_name, "");
  EXPECT_EQ(a->status.state, CalibrationState::Calibrated);
  EXPECT_EQ(refit_calibration(*a, specs.front().spec).provenance, Cost::Provenance::Calibrated);
}

TEST(CalibrateIo, NonFrontCandidateOwnsTheVerdictDigestAndBothClearances) {
  const TempFile file;
  auto specs = calibrate_filter_specs(kRun, gpu::DeviceClass::AppleTile);
  std::swap(specs[0], specs[1]);
  specs[0].name = "first";
  specs[1].name = "second, fit";
  specs.push_back({"other", specs[1].spec});
  const auto points = filter_sweep();
  const auto fit = calibrate_cost(points, specs[1].spec);
  ASSERT_EQ(fit.provenance, Cost::Provenance::Calibrated);
  CalibrationArtifactWriter w;
  std::string error;
  ASSERT_TRUE(w.open(file.path, specs, {"first", "second, fit"}, &error)) << error;
  for (const auto& p : points) ASSERT_TRUE(w.add(p));
  ASSERT_TRUE(w.close());
  const auto seal = contents(file);
  EXPECT_NE(seal.find(" publish=first candidates=first,second%2C%20fit\n"), std::string::npos);
  EXPECT_FALSE(w.verdict("other", fit.envelope, "", "", &error));
  EXPECT_NE(error.find("other"), std::string::npos) << error;
  EXPECT_EQ(contents(file), seal);
  ASSERT_TRUE(w.verdict("second, fit", fit.envelope, "", "", &error)) << error;
  const auto verdicts = contents(file);
  EXPECT_FALSE(w.verdict("first", fit.envelope, "", "", &error));
  EXPECT_NE(error.find("second verdict"), std::string::npos) << error;
  EXPECT_EQ(contents(file), verdicts);
  expect_status(file, CalibrationState::Pending, 4, "pending");
  ASSERT_TRUE(clear_calibration_guard(file.path, false, &error)) << error;
  expect_status(file, CalibrationState::Calibrated, 0, "calibrated");
  const auto a = read_calibration_artifact(file.path);
  ASSERT_TRUE(a);
  EXPECT_TRUE(a->sweep_cleared && a->chain_cleared);
  EXPECT_EQ(a->row_name, "second, fit");
  EXPECT_EQ(a->row_digest, calibration_row_digest(fit.envelope));
  EXPECT_EQ(refit_calibration(*a, specs[1].spec).provenance, Cost::Provenance::Calibrated);
  EXPECT_EQ(refit_calibration(*a, "first", specs[0].spec).provenance, Cost::Provenance::Provisional);
  auto changed = *a;
  changed.row_digest = calibration_row_digest(Cost{});
  EXPECT_NE(refit_calibration(changed, specs[1].spec).refusal.find("row digest"), std::string::npos);

  changed = *a;
  changed.row_name = "other";  // same terms, same row digest, but never declared as a candidate
  EXPECT_TRUE(refit_calibration(changed, specs[2].spec).refused);

  const auto reject = [&](std::string text, const std::string& expected) {
    std::ofstream(file.path) << text;
    const auto status = calibration_status(file.path);
    EXPECT_EQ(status.state, CalibrationState::Unreadable) << status.reason;
    EXPECT_NE(status.reason.find(expected), std::string::npos) << status.reason;
    EXPECT_FALSE(clear_calibration_guard(file.path));
    EXPECT_EQ(contents(file), text);
  };
  const std::string field = "fit=second%2C%20fit";
  auto forged = verdicts;
  // Keep the verdicts in agreement: only membership in the sealed list rules this spec out.
  ASSERT_NE(forged.find(field), forged.rfind(field));
  forged.replace(forged.rfind(field), field.size(), "fit=other");
  forged.replace(forged.find(field), field.size(), "fit=other");
  reject(forged, "verdict does not name a unique publishable fit: other");
  forged = verdicts;
  reject(forged.replace(forged.rfind(field), field.size(), "fit=first"), "another fit");
  reject(verdicts + verdicts.substr(seal.size()), "second verdict");
  forged = seal;
  reject(forged.replace(forged.find("candidates=") + 11, 5, "missing"), "missing");
  forged = verdicts;
  reject(forged.replace(forged.find("candidates=") + 11, 5, "other"), "sweep digest");
  // A separately cleared chain has to name this same selection, too.
  const auto chain = verdicts.substr(verdicts.find("chain-verdict "));
  ASSERT_TRUE(w.open(file.path, specs, {"first", "second, fit"}, &error)) << error;
  for (const auto& p : points) ASSERT_TRUE(w.add(p));
  ASSERT_TRUE(w.close());
  ASSERT_TRUE(w.verdict("second, fit", fit.envelope, "", std::nullopt));
  ASSERT_TRUE(clear_calibration_guard(file.path));
  expect_status(file, CalibrationState::ChainOwed, 6, "chain-owed");
  std::ofstream(file.path, std::ios::app) << chain;
  ASSERT_TRUE(clear_calibration_guard(file.path, true, &error)) << error;
  expect_status(file, CalibrationState::Calibrated, 0, "calibrated");

  // The compatibility field does not implicitly add the front spec to an explicit set.
  ASSERT_TRUE(w.open(file.path, specs, {"second, fit", "other"}, &error)) << error;
  for (const auto& p : points) ASSERT_TRUE(w.add(p));
  ASSERT_TRUE(w.close());
  EXPECT_FALSE(w.verdict("first", fit.envelope, "", "", &error));
  EXPECT_NE(error.find("first"), std::string::npos) << error;
  ASSERT_TRUE(w.verdict("other", fit.envelope, "", "", &error)) << error;
  ASSERT_TRUE(clear_calibration_guard(file.path));
  expect_status(file, CalibrationState::Calibrated, 0, "calibrated");
}

TEST(CalibrateIo, InvalidCandidateSetsDoNotTruncateTheArtifact) {
  const TempFile file;
  std::ofstream(file.path) << "existing";
  const auto specs = calibrate_filter_specs(kRun, gpu::DeviceClass::AppleTile);
  CalibrationArtifactWriter w;
  std::string error;
  EXPECT_FALSE(w.open(file.path, specs, {specs.front().name, "absent"}, &error));
  EXPECT_NE(error.find("absent"), std::string::npos) << error;
  EXPECT_FALSE(w.open(file.path, specs, {specs.front().name, specs.front().name}, &error));
  EXPECT_FALSE(w.open(file.path, specs, {}, &error));
  EXPECT_NE(error.find("no candidate fit"), std::string::npos) << error;
  EXPECT_FALSE(w.open(file.path, specs, {specs.back().name}, &error));
  auto unnamed = specs;
  unnamed.front().name.clear();
  EXPECT_FALSE(w.open(file.path, unnamed, {"", specs.back().name}, &error));
  EXPECT_NE(error.find("empty candidate fit name"), std::string::npos) << error;
  EXPECT_EQ(contents(file), "existing");
}

TEST(CalibrateIo, SealedSweepAwaitsItsIndependentRowVerdict) {
  const TempFile file;
  const auto specs = calibrate_filter_specs(kRun, gpu::DeviceClass::AppleTile);
  const auto points = filter_sweep();
  CalibrationArtifactWriter writer;
  ASSERT_TRUE(writer.open(file.path, specs));
  for (const auto& p : points) ASSERT_TRUE(writer.add(p));
  ASSERT_TRUE(writer.close());
  const auto seal = contents(file);
  ASSERT_TRUE(seal.starts_with("palladion-calibration-artifact 3\n"));
  ASSERT_TRUE(append_calibration_note(file.path, "calibrate-filter row verdict: passed"));
  expect_status(file, CalibrationState::Pending, 4, "pending");
  const auto row = [&] {
    const auto artifact = read_calibration_artifact(file.path);
    EXPECT_TRUE(artifact);
    if (!artifact) return CostCalibration{};
    const auto fit = refit_calibration(*artifact, specs.front().name, specs.front().spec);
    EXPECT_EQ(fit.provenance, refit_filter_artifact(*artifact).front().second.provenance);
    return fit;
  };
  const auto pending = row();
  ASSERT_FALSE(pending.refused);
  EXPECT_EQ(pending.provenance, Cost::Provenance::Provisional);
  EXPECT_NE(pending.refusal.find("pending"), std::string::npos);
  EXPECT_FALSE(pending.fit.empty());
  const auto fit = calibrate_cost(points, specs.front().spec);
  ASSERT_TRUE(writer.verdict(specs.front().name, fit.envelope, "", ""));
  const auto whole = contents(file);  // the binary has finished but its wrapper has not read the guard
  expect_status(file, CalibrationState::Pending, 4, "pending");
  ASSERT_EQ(run_refit(file.path, "--guard-clear").first, 0);
  expect_status(file, CalibrationState::Calibrated, 0, "calibrated");
  EXPECT_EQ(row().provenance, Cost::Provenance::Calibrated);
  const auto v = whole.find("\nverdict ");
  const auto c = whole.find("\nchain-verdict ");
  ASSERT_NE(v, std::string::npos);
  ASSERT_NE(c, std::string::npos);
  const auto pair = whole.substr(v + 1);
  const auto chain = whole.substr(c + 1);
  EXPECT_NE(pair.find("covers=overcharge,chain "), std::string::npos);
  const auto bad = [&](const std::string& text, const std::string& says) {
    std::string error;
    EXPECT_FALSE(parse_calibration_artifact(text, &error));
    EXPECT_NE(error.find(says), std::string::npos) << error;
  };
  const auto edit = [](std::string s, const std::string& field) {
    const auto at = s.find(field) + field.size();
    s.at(at) = s.at(at) == 'a' ? 'b' : 'a';
    return s;
  };
  const auto sweep = whole.substr(0, c + 1);
  auto comparison_pair = pair;
  for (auto at = comparison_pair.find(" fit="); at != std::string::npos; at = comparison_pair.find(" fit=", at + 1))
    comparison_pair.replace(at + 5, specs.front().name.size(), specs.back().name);
  bad(seal + comparison_pair, "publishable fit");
  std::ofstream(file.path) << seal + comparison_pair;
  expect_status(file, CalibrationState::Unreadable, 2, "unreadable");
  bad(sweep + edit(chain, "digest=blake3:"), "sweep digest");
  bad(sweep + edit(chain, "row=blake3:"), "row digest");
  bad(sweep + edit(chain, "run_id="), "run id");
  bad(sweep + edit(chain, "digest="), "unknown digest");
  bad(sweep + chain + chain, "second chain-verdict");
  bad(seal + pair + pair, "second verdict");
  bad(seal + chain, "before the sweep verdict");
  bad(whole + whole, "concatenated");
  bad(whole.substr(0, whole.size() - 1), "unterminated");
  bad(seal.substr(0, seal.find("pending run_id=")) + pair, "before the end");
  bad(seal.substr(0, seal.find("pending run_id=")) + "end points=108\n", "pending");
  bad(legacy(seal, 2) + pair, "version 3");
  bad(edit(seal, "# ") + pair, "sweep digest");
  auto changed = points;
  changed.front().estimate_ps++;
  bad(format_calibration_artifact(specs, changed) + pair, "sweep digest");
  std::ofstream(file.path) << sweep;
  expect_status(file, CalibrationState::Pending, 4, "pending");
  EXPECT_EQ(row().provenance, Cost::Provenance::Provisional);
  ASSERT_TRUE(writer.open(file.path, specs));
  for (const auto& p : points) ASSERT_TRUE(writer.add(p));
  ASSERT_TRUE(writer.close());
  ASSERT_TRUE(writer.verdict(specs.front().name, fit.envelope, "", std::nullopt));
  expect_status(file, CalibrationState::Pending, 4, "pending");
  ASSERT_EQ(run_refit(file.path, "--guard-clear").first, 0);
  expect_status(file, CalibrationState::ChainOwed, 6, "chain-owed");
  EXPECT_NE(contents(file).find("covers=overcharge "), std::string::npos);
  EXPECT_NE(run_refit(file.path, "--guard-clear-chain").first, 0);
  std::ofstream(file.path, std::ios::app) << chain;
  expect_status(file, CalibrationState::Pending, 4, "pending");
  EXPECT_EQ(row().provenance, Cost::Provenance::Provisional);
  EXPECT_NE(run_refit(file.path, "--guard-clear").first, 0);
  ASSERT_EQ(run_refit(file.path, "--guard-clear-chain").first, 0);
  expect_status(file, CalibrationState::Calibrated, 0, "calibrated");
  EXPECT_NE(run_refit(file.path, "--guard-clear-chain").first, 0);
  std::ofstream(file.path, std::ios::app) << "refused when=after rule=R1 found=another%20job\n";
  expect_status(file, CalibrationState::Refused, 3, "refused");
  EXPECT_TRUE(row().refused);
  checked_sweep(file, specs, points, std::nullopt, "overcharge");
  expect_status(file, CalibrationState::Refused, 3, "refused");
  EXPECT_EQ(row().provenance, Cost::Provenance::Provisional);
  for (int version : {1, 2}) {
    std::ofstream(file.path) << legacy(seal, version);
    expect_status(file, CalibrationState::Legacy, 5, "legacy");
  }
  std::ofstream(file.path) << whole.substr(0, whole.size() - 2);
  expect_status(file, CalibrationState::Unreadable, 2, "unreadable");
}

// The reader's key is the single source of dimensions; adding a type or a value before Count
// grows the product. The structured bindings also force a decision about each new dimension.
template <std::size_t I = 0, class Visit>
void each_key(verdict::Key& key, const Visit& visit) {
  if constexpr (I == std::tuple_size_v<verdict::Key>) {
    visit(key);
  } else {
    using T = std::tuple_element_t<I, verdict::Key>;
    for (int n = 0; n < int(T::Count); ++n) {
      std::get<I>(key) = T(n);
      each_key<I + 1>(key, visit);
    }
  }
}

TEST(CalibrateIo, OnlyOneCellOfTheDecisionMatrixReleasesACheckedRow) {
  using namespace verdict;
  using S = CalibrationState;
  Key key{};
  std::size_t tested = 0, accepted = 0;
  each_key(key, [&](const Key& input) {
    const auto [version, seal, sweep, coverage, chain, fit, digests, guard, sweep_clear, chain_clear] = input;
    const auto actual = decide(input, {});
    ++tested;
    accepted += actual.state == S::Calibrated;
    // Generate the legal record histories independently. Every other combination is unreadable.
    S expected = S::Unreadable;
    bool numerical = false;
    const bool none = coverage == Coverage::None && chain == Chain::Absent;
    const bool guarded = guard == Guard::Refused;
    const bool checked = sweep_clear == SweepClear::Present;
    const bool chain_checked = chain_clear == ChainClear::Present;
    const bool no_clear = !checked && !chain_checked;
    if (digests == Digests::Match && fit == Fit::Publishable && chain != Chain::Mismatch) {
      if (version != Version::V3 && no_clear && seal == Seal::Sealed && none && (!guarded || version == Version::V2)) {
        expected = S::Legacy;
        numerical = !guarded && (sweep == Sweep::Absent || sweep == Sweep::Pass);
      }
      if (version == Version::V3 && no_clear && sweep == Sweep::Absent && none) {
        if (seal == Seal::Prefix && !guarded) expected = S::Pending;
        if (seal == Seal::Sealed) expected = guarded ? S::Refused : S::Pending;
      }
      if (version == Version::V3 && seal == Seal::Sealed && (sweep == Sweep::Pass || sweep == Sweep::Fail) &&
          (!chain_checked || (checked && chain != Chain::Absent)) &&
          (coverage == Coverage::Both || (coverage == Coverage::Overcharge && chain == Chain::Absent))) {
        if (guarded) expected = S::Refused;
        else if (!checked || (chain != Chain::Absent && !chain_checked)) expected = S::Pending;
        else if (sweep == Sweep::Fail || chain == Chain::Fail) expected = S::Refused;
        else if (chain == Chain::Absent) expected = S::ChainOwed;
        else if (chain == Chain::Pass) expected = S::Calibrated;
        numerical = expected == S::Calibrated;
      }
    }
    EXPECT_EQ(actual.state, expected) << ::testing::PrintToString(input);
    EXPECT_EQ(actual.allow_numerical_claim, numerical) << ::testing::PrintToString(input);
  });
  EXPECT_EQ(accepted, 1u);
  std::printf("verdict decision table: %zu combinations, %zu calibrated\n", tested, accepted);
}

TEST(CalibrateIo, OnlyAValidUnsealedPrefixIsPendingAndItCannotRefit) {
  const auto specs = calibrate_filter_specs(kRun, gpu::DeviceClass::AppleTile);
  const auto whole = format_calibration_artifact(specs, filter_sweep());
  const TempFile f("sitting's sweep");
  for (const auto stop : {"# A calibration", "run run_id=", "spec name=", "point index=0 ", "point index=1 ", "pending run_id=", "end points="}) {
    std::ofstream(f.path) << whole.substr(0, whole.find(stop));
    expect_status(f, CalibrationState::Pending, 4, "pending");
    EXPECT_FALSE(read_calibration_artifact(f.path));
  }
  std::ofstream(f.path) << whole.substr(0, whole.find("point index=1 ")) << "point index=wrong\n";
  expect_status(f, CalibrationState::Unreadable, 2, "unreadable");
}

TEST(CalibrateIo, GuardClearIsBoundToTheSweepAndRefusesUnsealedDuplicateOrVoidedArtifacts) {
  const TempFile file;
  const auto specs = calibrate_filter_specs(kRun, gpu::DeviceClass::AppleTile);
  const auto points = filter_sweep();
  CalibrationArtifactWriter writer;
  ASSERT_TRUE(writer.open(file.path, specs));
  const auto denied = [&](const std::string& reason) {
    const auto before = contents(file);
    const auto [rc, text] = run_refit(file.path, "--guard-clear");
    EXPECT_NE(rc, 0);
    EXPECT_NE(text.find(reason), std::string::npos) << text;
    EXPECT_EQ(contents(file), before);
  };
  denied("not sealed");
  for (const auto& point : points) ASSERT_TRUE(writer.add(point));
  ASSERT_TRUE(writer.close());
  const auto fit = calibrate_cost(points, specs.front().spec);
  ASSERT_TRUE(writer.verdict(specs.front().name, fit.envelope, "", ""));
  const auto unchecked = contents(file);
  expect_status(file, CalibrationState::Pending, 4, "pending");
  EXPECT_NE(calibration_status(file.path).reason.find("guard"), std::string::npos);
  EXPECT_NE(run_refit(file.path).second.find("role=row provenance=provisional"), std::string::npos);
  std::ofstream(file.path, std::ios::app) << "refused when=after rule=R1 found=busy\n";
  denied("marked refused");
  expect_status(file, CalibrationState::Refused, 3, "refused");
  std::ofstream(file.path) << unchecked;
  ASSERT_EQ(run_refit(file.path, "--guard-clear").first, 0);
  expect_status(file, CalibrationState::Calibrated, 0, "calibrated");
  denied("already guard-cleared");
  auto clears = contents(file).substr(unchecked.size());
  ASSERT_NE(clears.find("guard-clear scope=chain "), std::string::npos);
  std::ofstream(file.path) << unchecked << clears.substr(0, clears.find("guard-clear scope=chain "));
  expect_status(file, CalibrationState::Pending, 4, "pending");
  std::ofstream(file.path) << unchecked << clears.substr(0, clears.size() - 1);
  expect_status(file, CalibrationState::Unreadable, 2, "unreadable");
  for (const std::string field : {"digest=blake3:", "verdict=blake3:"}) {
    auto modified = clears;
    const auto off = modified.rfind(field);
    ASSERT_NE(off, std::string::npos);
    auto& digit = modified.at(off + field.size());
    digit = digit == '1' ? '2' : '1';
    std::ofstream(file.path) << unchecked << modified;
    expect_status(file, CalibrationState::Unreadable, 2, "unreadable");
  }
}

TEST(CalibrateIo, AChainReceiptCannotClearAnotherExecutionOfTheSameRow) {
  const TempFile file, attempt("attempt");
  const auto specs = calibrate_filter_specs(kRun, gpu::DeviceClass::AppleTile);
  const auto points = filter_sweep();
  checked_sweep(file, specs, points, std::nullopt);
  const auto base = contents(file);
  const auto run = [&] {
    checked_sweep(attempt, specs, points);
    const auto text = contents(attempt);
    const auto at = text.find("chain-verdict ");
    return text.substr(at, text.find('\n', at) + 1 - at);
  };
  const auto first = run();
  std::ofstream(file.path, std::ios::app) << first;
  ASSERT_EQ(run_refit(file.path, "--guard-clear-chain").first, 0);
  const auto receipt = contents(file).substr(base.size() + first.size());
  const auto second = run();
  EXPECT_NE(first, second);
  std::ofstream(file.path) << base << second << receipt;
  expect_status(file, CalibrationState::Unreadable, 2, "unreadable");
  EXPECT_NE(calibration_status(file.path).reason.find("attempt mismatch"), std::string::npos);
  std::ofstream(file.path) << base << second;
  expect_status(file, CalibrationState::Pending, 4, "pending");
  EXPECT_NE(run_refit(file.path, "--guard-clear-chain", true).first, 0);
  ASSERT_EQ(run_refit(file.path, "--guard-clear-chain").first, 0);
  expect_status(file, CalibrationState::Calibrated, 0, "calibrated");
  auto missing = second;
  const auto at = missing.find(" attempt=");
  ASSERT_NE(at, std::string::npos);
  const auto end = missing.find(' ', at + 1);
  const auto id = missing.substr(at, end - at);
  ASSERT_EQ(id.size(), std::string_view(" attempt=").size() + 32);
  auto old = contents(file);
  const auto clear = old.find("guard-clear scope=chain ");
  ASSERT_NE(clear, std::string::npos);
  const auto clear_id = old.find(id, clear);
  ASSERT_NE(clear_id, std::string::npos);
  old.at(clear_id + id.size() - 1) = old.at(clear_id + id.size() - 1) == '1' ? '2' : '1';
  std::ofstream(file.path) << old;
  expect_status(file, CalibrationState::Unreadable, 2, "unreadable");
  missing.erase(at, end - at);
  std::ofstream(file.path) << base << missing;
  expect_status(file, CalibrationState::Unreadable, 2, "unreadable");
}

TEST(CalibrateIo, FailedJobCanClearOnlyARecordedRefusal) {
  const TempFile file;
  const auto specs = calibrate_filter_specs(kRun, gpu::DeviceClass::AppleTile);
  const auto points = filter_sweep();
  for (const auto& failure : {std::string("overcharge"), std::string("chain"), std::string()}) {
    CalibrationArtifactWriter writer;
    ASSERT_TRUE(writer.open(file.path, specs));
    for (const auto& point : points) ASSERT_TRUE(writer.add(point));
    ASSERT_TRUE(writer.close());
    const auto fit = calibrate_cost(points, specs.front().spec);
    ASSERT_TRUE(writer.verdict(specs.front().name, fit.envelope, failure == "overcharge" ? "excess charge" : "",
                               failure == "chain" ? "underestimate" : ""));
    const auto before = contents(file);
    const auto [rc, result] = run_refit(file.path, "--guard-clear", true);
    if (failure.empty()) {
      EXPECT_NE(rc, 0);
      EXPECT_EQ(contents(file), before);
      expect_status(file, CalibrationState::Pending, 4, "pending");
    } else {
      EXPECT_EQ(rc, 0) << result;
      expect_status(file, CalibrationState::Refused, 3, "refused");
      const auto output = run_refit(file.path).second;
      EXPECT_NE(output.find(failure == "overcharge" ? "excess charge" : "underestimate"), std::string::npos);
      EXPECT_EQ(output.find("role=row provenance=calibrated"), std::string::npos);
      const auto written = contents(file);
      EXPECT_EQ(written.find("\nguard-clear "), std::string::npos);
      const bool failed_chain = failure == "chain";
      const auto receipt = written.substr(before.size());
      EXPECT_NE(receipt.find(failed_chain ? "guard-refusal scope=chain attempt=" : "guard-refusal scope=sweep digest="),
                std::string::npos);
      EXPECT_NE(run_refit(file.path, "--guard-clear").first, 0);
      if (!failed_chain) {
        // Retaining the passing chain and any clearance it has must not release another sweep of the same bytes.
        const TempFile other("other");
        checked_sweep(other, specs, points, std::nullopt);
        const auto chain = written.find("\nchain-verdict ");
        ASSERT_NE(chain, std::string::npos);
        std::ofstream append(other.path, std::ios::app);
        append << written.substr(chain, written.find('\n', chain + 1) - chain + 1);
        if (const auto clear = written.find("\nguard-clear scope=chain "); clear != std::string::npos)
          append << written.substr(clear);
        append.close();
        expect_status(other, CalibrationState::Pending, 4, "pending");
      }
    }
  }
}

TEST(CalibrateIo, LegacyStatusKeepsTheGuardAndLegacyNotesCanOnlyWithholdNumericalRefits) {
  const auto specs = calibrate_filter_specs(kRun, gpu::DeviceClass::AppleTile);
  const auto whole = format_calibration_artifact(specs, filter_sweep());
  const TempFile file;
  for (int version : {1, 2}) {
    const auto old = legacy(whole, version);
    const std::string pending = "# note calibrate-filter row verdict: pending\n";
    const std::string passed = "# note calibrate-filter row verdict: passed\n";
    const std::string failed = "# note calibrate-filter row verdict: failed\n";
    const std::string failure = "# note calibrate-filter row failed: pass 1 FAIL (a)\n";
    for (const auto& notes : {pending, pending + failed, failure, pending + failure + passed, pending + passed}) {
      std::ofstream(file.path) << old << notes;
      expect_status(file, CalibrationState::Legacy, 5, "legacy");
      const auto a = read_calibration_artifact(file.path);
      ASSERT_TRUE(a);
      const auto expected = notes == pending + passed ? Cost::Provenance::Calibrated : Cost::Provenance::Provisional;
      EXPECT_EQ(refit_calibration(*a, specs.front().name, specs.front().spec).provenance, expected) << notes;
      ::testing::internal::CaptureStdout();
      const auto fits = refit_filter_artifact(*a);
      ::testing::internal::GetCapturedStdout();
      EXPECT_EQ(fits.front().second.provenance, expected) << notes;
    }
  }
  std::ofstream(file.path) << legacy(whole, 2) << "refused when=after rule=R2 found=second%20job\n";
  expect_status(file, CalibrationState::Legacy, 5, "legacy");
  EXPECT_NE(calibration_status(file.path).reason.find("R2: second job"), std::string::npos);
  const auto a = read_calibration_artifact(file.path);
  ASSERT_TRUE(a && a->refused);
  EXPECT_TRUE(refit_calibration(*a, specs.front().name, specs.front().spec).refused);
}

TEST(CalibrateIo, AFailedProductionChainWithholdsTheRowButNotTheSitting) {
  const TempFile file;
  checked_sweep(file, calibrate_filter_specs(kRun, gpu::DeviceClass::AppleTile), filter_sweep(),
                "production-chain filter2.mad16 2560x1440 pass 1 FAIL (a)");
  ASSERT_TRUE(append_calibration_note(file.path, "calibrate-filter row verdict: passed"));
  expect_status(file, CalibrationState::Refused, 3, "refused");
  const auto artifact = read_calibration_artifact(file.path);
  ASSERT_TRUE(artifact);
  const auto& a = *artifact;
  const auto fits = refit_filter_artifact(a);
  ASSERT_FALSE(fits.empty());
  const auto& row = fits.front().second;
  EXPECT_FALSE(row.refused);
  EXPECT_EQ(row.provenance, Cost::Provenance::Provisional);
  EXPECT_EQ(row.envelope.provenance, Cost::Provenance::Provisional);
  EXPECT_NE(row.refusal.find("filter2.mad16"), std::string::npos) << row.refusal;
  for (const auto& t : row.fit) EXPECT_FALSE(t.calibrated);
  for (const auto& l : row.lines) EXPECT_EQ(l.find(": Calibrated"), std::string::npos) << l;
}

TEST(CalibrateIo, ACalibratedSittingsArtifactRefitsToTheSameCalibration) {
  const std::vector<SweepPoint> points = filter_sweep();
  ASSERT_EQ(points.size(), 108u);
  const auto fits = fit_filter_points(points, kRun, gpu::DeviceClass::AppleTile);
  ASSERT_EQ(fits.front().first, "fixed+taps+texels+depth");
  ASSERT_EQ(fits.front().second.provenance, Cost::Provenance::Calibrated) << fits.front().second.refusal;
  round_trip(points);
}

// The comparison (fixed+taps+texels) shares the row's numerical fit but never yields a Cost: on a full-rank sweep the
// row is Calibrated, and the comparison, fitted on every term, is neither Calibrated nor names a Cost in its lines.
TEST(CalibrateIo, AFullRankComparisonIsNeverACost) {
  const auto fits = fit_filter_points(filter_sweep(), kRun, gpu::DeviceClass::AppleTile);
  ASSERT_EQ(fits.size(), 2u);
  EXPECT_EQ(fits[0].second.provenance, Cost::Provenance::Calibrated) << fits[0].second.refusal;
  const CostCalibration& c = fits[1].second;
  ASSERT_EQ(fits[1].first, std::string(kFilterComparisonFit));
  ASSERT_FALSE(c.refused) << c.refusal;
  ASSERT_EQ(c.fit.size(), 3u);
  for (const TermFit& f : c.fit) {
    EXPECT_TRUE(f.fitted) << f.name << ": full rank";
    EXPECT_FALSE(f.calibrated) << f.name;
  }
  EXPECT_NE(c.provenance, Cost::Provenance::Calibrated);
  EXPECT_NE(c.envelope.provenance, Cost::Provenance::Calibrated);
  EXPECT_EQ(c.envelope.fixed.value(), 0u);
  EXPECT_TRUE(c.envelope.counts.empty());
  EXPECT_EQ(c.refusal, "a comparison, not a Cost");
  for (const std::string& l : c.lines) {
    EXPECT_EQ(l.find("Calibrated"), std::string::npos) << l;
    EXPECT_EQ(l.find("the Cost's comment"), std::string::npos) << l;
  }
  std::string lines;
  for (const std::string& l : c.lines) lines += l + "\n";
  EXPECT_NE(lines.find(": a comparison inside the swept ranges ("), std::string::npos) << lines;
  EXPECT_NE(lines.find(": not a Cost: fitted on the stamp-free form"), std::string::npos) << lines;
}

TEST(CalibrateIo, ARefusedSittingsArtifactRefitsToTheSameRefusal) {
  std::vector<SweepPoint> points = filter_sweep();
  points[5].refusal = "grow K=4: execution 0: submission 0 makes 13 commits";
  points[5].median_ps.reset();
  points[5].empty_median_ps.reset();
  points[5].samples_ns.clear();
  points[5].empty_samples_ns.clear();
  const auto fits = fit_filter_points(points, kRun, gpu::DeviceClass::AppleTile);
  ASSERT_TRUE(fits.front().second.refused);
  round_trip(points);
}

// A validated (or trace) point is recorded as measured, ineligible; its refit is refused by calibrate_cost, by name.
TEST(CalibrateIo, AnIneligiblePointsArtifactIsRefusedByName) {
  std::vector<SweepPoint> points = filter_sweep();
  points[3].eligible = false;
  points[3].validated = true;
  points[3].device = "apple_tile hardware, validation=on; 100% x:y\nz";  // every escaped byte
  points[7].eligible = false;
  points[7].executor = "trace";
  round_trip(points);
  const CalibrationArtifact a = written_and_read(points);
  for (const auto& [name, c] : refit_filter_artifact(a)) {
    EXPECT_TRUE(c.refused) << name;
    EXPECT_EQ(c.provenance, Cost::Provenance::Provisional) << name;
    EXPECT_NE(c.refusal.find("ineligible timings (apple_tile hardware, validation=on"), std::string::npos) << c.refusal;
  }
  // An artifact whose point says it is eligible beside facts that say otherwise does not read.
  points[3].eligible = true;
  std::string error;
  EXPECT_FALSE(parse_calibration_artifact(
      format_calibration_artifact(calibrate_filter_specs(kRun, gpu::DeviceClass::AppleTile), points), &error));
  EXPECT_NE(error.find("says it is eligible, but was measured on 'hardware', validated"), std::string::npos) << error;
}

// A spec rebuilt otherwise than recorded (here other terms, a lane's spec function changed since the sitting) is
// refused by name, and nothing is fitted.
TEST(CalibrateIo, ASpecThatIsNotTheRecordedOneIsRefusedByName) {
  const CalibrationArtifact a = written_and_read(filter_sweep());
  ASSERT_EQ(a.specs.size(), 2u);
  CalibrationSpec rebuilt = a.specs.front().spec;
  rebuilt.terms = {"fixed", "texels"};
  rebuilt.headroom = 0.2;
  const CostCalibration c = refit_calibration(a, "fixed+taps+texels+depth", rebuilt);
  EXPECT_TRUE(c.refused);
  EXPECT_EQ(c.provenance, Cost::Provenance::Provisional);
  EXPECT_NE(c.refusal.find("refit refused: the spec fixed+taps+texels+depth rebuilt for run gate-run 7 is not the recorded one "
                           "(terms recorded fixed,taps,texels,depth, rebuilt fixed,texels; headroom recorded"),
            std::string::npos)
      << c.refusal;
  EXPECT_NE(refit_calibration(a, "fixed+taps+texels+bands", rebuilt).refusal.find("no spec named fixed+taps+texels+bands"),
            std::string::npos);
  // Without an explicit candidate list the old unnamed overload still rejects a multi-spec sweep.
  EXPECT_NE(refit_calibration(a, rebuilt).refusal.find("records 2 specs"), std::string::npos);
  const auto pending = parse_calibration_artifact(format_calibration_artifact(a.specs, a.points));
  ASSERT_TRUE(pending);
  EXPECT_NE(refit_calibration(*pending, rebuilt).refusal.find("records 2 specs"), std::string::npos);
  // The single-spec form, as a lane with one spec writes and refits it.
  const TempFile f;
  checked_sweep(f, {{"fit", a.specs.back().spec}}, a.points);
  const std::optional<CalibrationArtifact> one = read_calibration_artifact(f.path);
  ASSERT_TRUE(one);
  EXPECT_EQ(one->specs.front().name, "fit");
  expect_same_fit(refit_calibration(*one, a.specs.back().spec), calibrate_cost(a.points, a.specs.back().spec));
}

// An artifact handed to refit_calibration directly, its points changed after it was read (a point marked eligible
// though validated, trace, or without timestamps), is refused by name as the reader refuses it.
TEST(CalibrateIo, RefitRefusesAPointWhoseFactsContradictItsEligibility) {
  CalibrationArtifact a = written_and_read(filter_sweep());
  ASSERT_EQ(a.specs.size(), 2u);
  ASSERT_EQ(refit_calibration(a, a.specs[0].name, a.specs[0].spec).provenance, Cost::Provenance::Calibrated);
  for (const auto& change : std::vector<std::function<void(SweepPoint&)>>{
           [](SweepPoint& p) { p.validated = true; }, [](SweepPoint& p) { p.executor = "trace"; },
           [](SweepPoint& p) { p.timestamps = false; }}) {
    CalibrationArtifact m = a;
    change(m.points[3]);
    const CostCalibration c = refit_calibration(m, m.specs[0].name, m.specs[0].spec);
    EXPECT_TRUE(c.refused);
    EXPECT_EQ(c.provenance, Cost::Provenance::Provisional);
    EXPECT_NE(c.refusal.find("refit refused: point 3 (grow.80x2.r1) says it is eligible, but was measured on"), std::string::npos)
        << c.refusal;
  }
}

// The filter's refit refuses an artifact that names no device class (its specs would check no point's class).
TEST(CalibrateIo, TheFilterRefitRefusesAnArtifactWithNoClass) {
  const TempFile f;
  const std::vector<SweepPoint> points = filter_sweep();
  ASSERT_TRUE(write_calibration_artifact(f.path, calibrate_filter_specs(kRun, std::nullopt), points));
  const std::optional<CalibrationArtifact> a = read_calibration_artifact(f.path);
  ASSERT_TRUE(a);
  const auto fits = refit_filter_artifact(*a);
  ASSERT_EQ(fits.size(), 2u);
  for (const auto& [name, c] : fits) {
    EXPECT_TRUE(c.refused) << name;
    EXPECT_NE(c.refusal.find("refit refused: the artifact names no device class"), std::string::npos) << c.refusal;
  }
}

// The recorded fits and the rebuilt ones match one to one: a recorded fit this build no longer fits, or one recorded
// twice, is refused by name (so graph-calibrate-refit exits 1).
TEST(CalibrateIo, TheFilterRefitMatchesItsFitsOneToOne) {
  const TempFile f;
  const std::vector<SweepPoint> points = filter_sweep();
  std::vector<NamedSpec> specs = calibrate_filter_specs(kRun, gpu::DeviceClass::AppleTile);
  specs.push_back({"fixed+taps+unit", specs[0].spec});
  ASSERT_TRUE(write_calibration_artifact(f.path, specs, points));
  std::optional<CalibrationArtifact> a = read_calibration_artifact(f.path);
  ASSERT_TRUE(a);
  auto fits = refit_filter_artifact(*a);
  ASSERT_EQ(fits.size(), 3u);
  EXPECT_EQ(fits[2].first, "fixed+taps+unit");
  EXPECT_NE(fits[2].second.refusal.find("refit refused: the recorded fit fixed+taps+unit is not one this build fits"),
            std::string::npos)
      << fits[2].second.refusal;
  specs.back() = specs[0];
  ASSERT_TRUE(write_calibration_artifact(f.path, specs, points));
  a = read_calibration_artifact(f.path);
  ASSERT_TRUE(a);
  fits = refit_filter_artifact(*a);
  ASSERT_GE(fits.size(), 1u);
  EXPECT_NE(fits[0].second.refusal.find("refit refused: the fit fixed+taps+texels+depth is recorded 2 times"), std::string::npos)
      << fits[0].second.refusal;
}

// A write that fails is sticky: no later point is written and the end line never is, so a short artifact never reads
// as complete. (The failure: the process's file size limit, lifted again before the next point.)
TEST(CalibrateIo, AFailedWriteLeavesTheArtifactIncomplete) {
  const TempFile f;
  const std::vector<SweepPoint> points = filter_sweep();
  CalibrationArtifactWriter w;
  ASSERT_TRUE(w.open(f.path, calibrate_filter_specs(kRun, gpu::DeviceClass::AppleTile)));
  ASSERT_TRUE(w.add(points[0]));
  rlimit was{};
  ASSERT_EQ(::getrlimit(RLIMIT_FSIZE, &was), 0);
  const auto old = std::signal(SIGXFSZ, SIG_IGN);
  rlimit small = was;
  small.rlim_cur = 1024;
  ASSERT_EQ(::setrlimit(RLIMIT_FSIZE, &small), 0);
  std::string e;
  const bool written = w.add(points[1], &e);
  ASSERT_EQ(::setrlimit(RLIMIT_FSIZE, &was), 0);
  std::signal(SIGXFSZ, old);
  EXPECT_FALSE(written);
  EXPECT_FALSE(w.add(points[2], &e));
  EXPECT_NE(e.find("an earlier write failed"), std::string::npos) << e;
  EXPECT_FALSE(w.close(&e));
  EXPECT_FALSE(read_calibration_artifact(f.path));
  // An open that is refused opens nothing, so the failure stays the writer's answer.
  EXPECT_FALSE(w.open(f.path + ".missing/artifact.txt", calibrate_filter_specs(kRun, gpu::DeviceClass::AppleTile), &e));
  EXPECT_TRUE(w.failed());
  // The failure was that artifact's: the same writer opened on a new one writes it whole.
  const TempFile g;
  ASSERT_TRUE(w.open(g.path, calibrate_filter_specs(kRun, gpu::DeviceClass::AppleTile), &e)) << e;
  EXPECT_FALSE(w.failed());
  for (const SweepPoint& p : points) ASSERT_TRUE(w.add(p, &e)) << e;
  ASSERT_TRUE(w.close(&e)) << e;
  EXPECT_TRUE(read_calibration_artifact(g.path));
}

// Every field a point can carry, at values the filter's sweep never shows: a Pass-granularity mixed run, two
// per-dispatch columns, several brackets, no device class, empty lists.
TEST(CalibrateIo, EveryFieldOfAPointReadsBack) {
  SweepPoint p = filter_point("mixed=run, odd:name;", false, 64, 4, 2, 3, 1);
  p.granularity = RunGranularity::Pass;
  p.chunk_units = 0;
  p.per_dispatch_columns = {"fixed", "bands"};
  p.columns.push_back({"bands", 9});
  p.chunk_dispatches = {1, 2, 3};
  p.declared_dispatches = 3;
  p.brackets = 2;
  p.calibrated = true;
  p.device_class.reset();
  p.device = "";
  SweepPoint q;
  q.refusal = "not measured";
  q.executor = "translated";
  round_trip({p, q, filter_point("grow.80x2.r1", true, 80, 2, 1, 1, 0)});
}

// graph-calibrate-refit, the command a refit runs: its output is the sitting's fit lines; a spec that is not this
// build's exits 1, an artifact that does not read 2.
TEST(CalibrateIo, TheRefitCommandPrintsTheSittingsFit) {
  const std::vector<SweepPoint> points = filter_sweep();
  const TempFile f("sitting's sweep");
  checked_sweep(f, calibrate_filter_specs(kRun, gpu::DeviceClass::AppleTile), points);
  ::testing::internal::CaptureStdout();
  fit_filter_points(points, kRun, gpu::DeviceClass::AppleTile);
  const std::string sitting = ::testing::internal::GetCapturedStdout();
  const auto [rc, text] = run_refit(f.path);
  EXPECT_EQ(rc, 0) << text;
  EXPECT_EQ(text, "calibrate-filter refit run=gate-run 7 class=apple_tile points=108 specs=2\n" + sitting);
  std::vector<NamedSpec> other = calibrate_filter_specs(kRun, gpu::DeviceClass::AppleTile);
  other[1].spec.terms = {"fixed", "texels"};
  ASSERT_TRUE(write_calibration_artifact(f.path, other, points));
  const auto [rc1, text1] = run_refit(f.path);
  EXPECT_EQ(rc1, 1) << text1;
  EXPECT_NE(text1.find("calibrate-filter fit=fixed+taps+texels (comparison, not a Cost) calibrate gate-run 7: refit refused: the "
                       "spec fixed+taps+texels rebuilt for run gate-run 7 is not the recorded one (terms recorded fixed,texels, "
                       "rebuilt fixed,taps,texels)"),
            std::string::npos)
      << text1;
  // An artifact of the earlier specs (fixed+taps+texels and fixed+taps, as the sitting 20261215-135200 recorded): its
  // fixed+taps+texels refits as the comparison, its fixed+taps is refused one to one, and the row, not recorded, is
  // refused by name; the refit exits 1.
  std::vector<NamedSpec> earlier = calibrate_filter_specs(kRun, gpu::DeviceClass::AppleTile);
  earlier[0] = earlier[1];
  earlier[1].name = "fixed+taps";
  earlier[1].spec.terms = {"fixed", "taps"};
  ASSERT_TRUE(write_calibration_artifact(f.path, earlier, points));
  const auto [rc3, text3] = run_refit(f.path);
  EXPECT_EQ(rc3, 1) << text3;
  EXPECT_NE(text3.find("calibrate-filter fit=fixed+taps+texels+depth role=row provenance=provisional"), std::string::npos) << text3;
  EXPECT_NE(text3.find("refit refused: no spec named fixed+taps+texels+depth"), std::string::npos) << text3;
  EXPECT_NE(text3.find("calibrate-filter fit=fixed+taps+texels role=comparison, not a Cost provenance=not a Cost"), std::string::npos)
      << text3;
  EXPECT_NE(text3.find("refit refused: the recorded fit fixed+taps is not one this build fits"), std::string::npos) << text3;
  // A note (the sitting's warm-up and cold arm) reads back, after the end line too, and the refit prints it.
  {
    CalibrationArtifactWriter w;
    ASSERT_TRUE(w.open(f.path, calibrate_filter_specs(kRun, gpu::DeviceClass::AppleTile)));
    ASSERT_TRUE(w.note("calibrate-filter warmup settled after 2 rounds"));
    for (const SweepPoint& p : points) ASSERT_TRUE(w.add(p));
    ASSERT_TRUE(w.close());
    const auto spec = calibrate_filter_specs(kRun, gpu::DeviceClass::AppleTile).front();
    ASSERT_TRUE(w.verdict(spec.name, calibrate_cost(points, spec.spec).envelope, "", ""));
    ASSERT_TRUE(clear_calibration_guard(f.path));
  }
  ASSERT_TRUE(append_calibration_note(f.path, "calibrate-filter cold first_ns=5"));
  const std::optional<CalibrationArtifact> noted = read_calibration_artifact(f.path);
  ASSERT_TRUE(noted);
  EXPECT_EQ(noted->notes, (std::vector<std::string>{"calibrate-filter warmup settled after 2 rounds", "calibrate-filter cold first_ns=5"}));
  const auto [rc4, text4] = run_refit(f.path);
  EXPECT_EQ(rc4, 0) << text4;
  EXPECT_NE(text4.find("calibrate-filter refit note calibrate-filter warmup settled after 2 rounds\n"
                       "calibrate-filter refit note calibrate-filter cold first_ns=5\n"),
            std::string::npos)
      << text4;
  // The refit's checklist for the row: B's readings, the row, each term's swept range, the tight points, the slack.
  for (const std::string& said :
       {"fixed+taps+texels+depth (row) calibrate gate-run 7: B = ", "fixed+taps+texels+depth (row) calibrate gate-run 7: (ii) ",
        "fixed+taps+texels+depth (row) calibrate gate-run 7: term depth: ",
        "fixed+taps+texels+depth (row) calibrate gate-run 7: swept range depth: 10 to 82 a dispatch",
        "fixed+taps+texels+depth (row) calibrate gate-run 7: swept range taps: ", "fixed+taps+texels+depth (row) calibrate gate-run 7: tight ",
        "fixed+taps+texels+depth (row) calibrate gate-run 7: slack ", "overcharge ", "estimate/target=", "fit/target=",
        "headroom=", "rounding=", "tight_limit=", "bound=",

        "fixed+taps+texels+depth (row) calibrate gate-run 7: Calibrated inside the swept ranges",
        "fixed+taps+texels+depth role=row provenance=calibrated", "fixed+taps+texels role=comparison, not a Cost"})
    EXPECT_NE(text4.find(said), std::string::npos) << said << "\n" << text4;
  std::ofstream(f.path) << "palladion-calibration-artifact 1\n";
  const auto [rc2, text2] = run_refit(f.path);
  EXPECT_EQ(rc2, 2) << text2;
  EXPECT_NE(text2.find("no end line after 0 points"), std::string::npos) << text2;
}

TEST(CalibrateIo, AnIncompleteForeignOrAlteredArtifactDoesNotRead) {
  const std::string text = format_calibration_artifact(calibrate_filter_specs(kRun, gpu::DeviceClass::AppleTile), filter_sweep());
  std::string error;
  const auto refused = [&](const std::string& t, const std::string& says) {
    EXPECT_FALSE(parse_calibration_artifact(t, &error)) << says;
    EXPECT_NE(error.find(says), std::string::npos) << error;
  };
  refused(text.substr(0, text.rfind("end points=")), "no end line after 108 points");
  refused("palladion-calibration-artifact 4\n", "not a version-1, version-2 or version-3 calibration artifact");
  std::string t = text;
  t.replace(t.find(" refusal="), 9, " colour=red refusal=");
  refused(t, "an unknown field colour");
  t = text;
  t.replace(t.find(" brackets=1"), 11, "");
  refused(t, "no field brackets");
  t = text;
  t.replace(t.find("dispatches=1 headroom"), 12, "dispatches=2");
  refused(t, "the spec fixed+taps+texels+depth's hash is not its fields'");
  t = text;
  t.replace(t.find("point index=4 run_id=gate-run%207"), 33, "point index=4 run_id=gate-run%208");
  refused(t, "point 4 (grow.1920x16.r1) was measured in run 'gate-run 8', not the artifact's 'gate-run 7'");
}


// A version-1 artifact still reads, and
// refits to exactly what its version-2 form refits to, on the library and through the command.
TEST(CalibrateIo, AVersionOneArtifactStillReadsAndRefitsIdentically) {
  const std::vector<SweepPoint> points = filter_sweep();
  const std::vector<NamedSpec> specs = calibrate_filter_specs(kRun, gpu::DeviceClass::AppleTile);
  const std::string v2 = legacy(format_calibration_artifact(specs, points), 2);
  ASSERT_EQ(v2.rfind("palladion-calibration-artifact 2\n", 0), 0u) << v2.substr(0, 40);
  const std::string v1 = "palladion-calibration-artifact 1\n" + v2.substr(v2.find('\n') + 1);
  std::string error;
  const std::optional<CalibrationArtifact> a1 = parse_calibration_artifact(v1, &error);
  ASSERT_TRUE(a1) << error;
  EXPECT_EQ(a1->version, 1);
  EXPECT_FALSE(a1->refused);
  expect_same_points(points, a1->points);
  const auto sitting = fit_filter_points(points, kRun, gpu::DeviceClass::AppleTile);
  const auto refit = refit_filter_artifact(*a1);
  ASSERT_EQ(sitting.size(), refit.size());
  for (std::size_t i = 0; i < sitting.size(); ++i) {
    EXPECT_EQ(sitting[i].first, refit[i].first);
    expect_same_fit(sitting[i].second, refit[i].second);
  }
  const TempFile f1("v1"), f2("v2");
  std::ofstream(f1.path) << v1;
  std::ofstream(f2.path) << v2;
  const auto [rc1, text1] = run_refit(f1.path);
  const auto [rc2, text2] = run_refit(f2.path);
  EXPECT_EQ(rc1, 0) << text1;
  EXPECT_EQ(rc2, 0) << text2;
  EXPECT_EQ(text1, text2);
}

TEST(CalibrateIo, PreflightRefusesBeforeTheFirstPoint) {
  const auto specs = calibrate_filter_specs(kRun, gpu::DeviceClass::AppleTile);
  std::string error;
  const auto a = parse_calibration_artifact(format_calibration_artifact(specs, {}) +
      "refused when=after rule=preflight found=work-spread\n", &error);
  ASSERT_TRUE(a) << error;
  ASSERT_TRUE(a->refused);
  EXPECT_EQ(a->refused->found, "work-spread");
  EXPECT_TRUE(a->points.empty());
  EXPECT_TRUE(refit_calibration(*a, specs.front().name, specs.front().spec).refused);
}

// A run the GPU-quiet guard refused after it measured (cpp/graph/check/gpu_quiet.sh) carries one `refused` line after
// its end line; it reads, with the refusal, from version 2; no refit fits it, and the command exits 3 naming the
// rule and what was found.
TEST(CalibrateIo, ARefusedArtifactReadsButNeverFits) {
  const std::vector<SweepPoint> points = filter_sweep();
  const std::vector<NamedSpec> specs = calibrate_filter_specs(kRun, gpu::DeviceClass::AppleTile);
  const std::string text = format_calibration_artifact(specs, points);
  const ArtifactRefusal why{"after", "R2", "pid 4242 ~/ck/build/release/bin/graph-check"};
  const std::string line = calibration_refused_line(why);
  EXPECT_EQ(line, "refused when=after rule=R2 found=pid%204242%20~/ck/build/release/bin/graph-check\n");
  std::string error;
  const std::optional<CalibrationArtifact> a = parse_calibration_artifact(text + line, &error);
  ASSERT_TRUE(a) << error;
  EXPECT_EQ(a->version, 3);
  ASSERT_TRUE(a->refused);
  EXPECT_EQ(a->refused->when, "after");
  EXPECT_EQ(a->refused->rule, "R2");
  EXPECT_EQ(a->refused->found, why.found);
  expect_same_points(points, a->points);
  const CostCalibration c = refit_calibration(*a, specs.front().name, specs.front().spec);
  EXPECT_TRUE(c.refused);
  EXPECT_EQ(c.provenance, Cost::Provenance::Provisional);
  EXPECT_NE(c.refusal.find("refit refused: the run was refused by the GPU-quiet guard after it measured: R2: " + why.found),
            std::string::npos)
      << c.refusal;
  for (const auto& [name, fit] : refit_filter_artifact(*a)) EXPECT_TRUE(fit.refused) << name;

  const TempFile f;
  for (const auto& base : {legacy(text, 2), text}) {
    std::ofstream(f.path) << base + line;
    const auto [rc, said] = run_refit(f.path);
    EXPECT_EQ(rc, 3) << said;
    EXPECT_NE(said.find("refused when=after rule=R2 found=" + why.found), std::string::npos) << said;
    EXPECT_EQ(said.find("calibrate-filter fit="), std::string::npos) << said;
  }
  // A malformed refused line (a rule no AFTER read refuses on) does not read: 2, not 3.
  std::ofstream(f.path) << text + "refused when=after rule=R3 found=x\n";
  EXPECT_EQ(run_refit(f.path).first, 2);

  const auto refused = [&](const std::string& t, const std::string& says) {
    EXPECT_FALSE(parse_calibration_artifact(t, &error)) << says;
    EXPECT_NE(error.find(says), std::string::npos) << error;
  };
  const std::string v1 = legacy(text, 1);
  refused(v1 + line, "a refused line in a version-1 artifact");
  const std::size_t end = text.rfind("end points=");
  refused(text.substr(0, end) + line + text.substr(end), "a refused line before the end line");
  refused(text + line + line, "a second refused line");
  refused(text + "refused when=before rule=R2 found=x\n", "the field when=before does not read");
  refused(text + "refused when=after rule=2 found=x\n", "the field rule=2 does not read");
  refused(text + "refused when=after rule=R3 found=x\n", "the field rule=R3 does not read");  // only R1 or R2 void a run after
  refused(text + "refused when=after rule=R12 found=x\n", "the field rule=R12 does not read");
  refused(text + "refused when=after rule=R1\n", "no field found");
  refused(text + line + "point index=0\n", "a line after the refused line");
}

}  // namespace
}  // namespace palladion::graph::check
