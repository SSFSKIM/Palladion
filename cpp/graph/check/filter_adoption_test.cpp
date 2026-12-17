// Ruling (B) is evidence for this installed row only. Delete the exception with its replacement.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>
#include <string_view>

#include "calibrate_filter_fit.h"
#include "harness.h"
#include "palladion/ir/hash.h"

namespace palladion::graph::check {
namespace {

struct Registration {
  std::string_view name;
  gpu::DeviceClass device_class;
  std::string_view run_id, artifact_path, artifact_digest, row_digest, range_digest, ruling;
};

constexpr Registration ruled[] = {
    {"g.run.filter", gpu::DeviceClass::AppleTile, "20261216-124225-c12-n3-gate-cal-2b2cd1a-30891",
     "cpp/graph/check/calibration/g.run.filter.20261216-124225-c12-n3-gate-cal-2b2cd1a-30891.points.txt",
     "blake3:549e59559db7ca5b25dce30214145d3e499492cfcad919e0965eca99f0b279c0",
     "blake3:e6d859e441b8308c708e7ec5db5c54678ea05e1c01289dbbe12db27fff4fa30a",
     "blake3:c2931bafccacec2c42bf568825f695d3a19c6b70cc2ccfb3439739ed1e622813", "e4, 2026-12-16"}};
static_assert(std::size(ruled) == 1);
constexpr auto& row = ruled[0];
static_assert(row.name == "g.run.filter" && row.device_class == gpu::DeviceClass::AppleTile &&
              row.run_id == "20261216-124225-c12-n3-gate-cal-2b2cd1a-30891" && row.ruling == "e4, 2026-12-16");

std::string digest(std::string_view bytes) {
  return "blake3:" + ir::blake3({reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()}).hex();
}

// The sweep records the measured columns, not the out-of-range fallback. Pin both using
// ranges-v1; this filter's term names are plain ASCII identifiers requiring no escaping.
std::string range_digest(const Cost& cost) {
  std::string text = "ranges-v1 " + std::to_string(cost.swept_run->min) + " " + std::to_string(cost.swept_run->max);
  auto ranges = cost.swept;
  std::ranges::sort(ranges, {}, &Cost::Range::term);
  for (const auto& r : ranges)
    text += " " + r.term + ":" + std::to_string(r.min) + ":" + std::to_string(r.max);
  Cost fallback;
  fallback.fixed = cost.provisional->fixed;
  fallback.unit = cost.provisional->unit;
  fallback.counts = cost.provisional->counts;
  fallback.dispatches = cost.dispatches;
  text += " fallback=" + calibration_row_digest(fallback);
  return digest(text);
}

TEST(FilterAdoption, RulingE4_2026_12_16WholePsReplay) {
  SCOPED_TRACE(row.name);
  Registry registry(*world());
  register_runs(registry);
  const auto* impl = registry.implementation(row.name, row.name);
  ASSERT_NE(impl, nullptr);
  NodeShape shape;
  shape.kind = row.name;
  shape.inputs = {{InputShape{}}};
  PlanContext context;
  context.device_class = row.device_class;
  const auto fragment = impl->exec.plan({&shape, 1}, context);
  ASSERT_EQ(fragment.passes.size(), 1u);
  ASSERT_TRUE(fragment.passes.front().cost);
  const Cost& installed = *fragment.passes.front().cost;
  ASSERT_EQ(installed.provenance, Cost::Provenance::Calibrated);
  ASSERT_EQ(calibration_row_digest(installed), row.row_digest);
  ASSERT_TRUE(installed.swept_run && installed.provisional);
  ASSERT_EQ(range_digest(installed), row.range_digest);

  const std::string path(row.artifact_path);
  ASSERT_EQ(path, "cpp/graph/check/calibration/g.run.filter." + std::string(row.run_id) + ".points.txt");
  std::ifstream file(path, std::ios::binary);
  ASSERT_TRUE(file) << path;
  const std::string bytes(std::istreambuf_iterator<char>{file}, {});
  ASSERT_EQ(digest(bytes), row.artifact_digest) << "artifact digest mismatch: " << path;
  std::string error;
  const auto artifact = parse_calibration_artifact(bytes, &error);
  ASSERT_TRUE(artifact) << error;
  ASSERT_EQ(artifact->run_id, row.run_id);
  ASSERT_EQ(artifact->device_class, row.device_class);
  ASSERT_EQ(artifact->version, 2);
  ASSERT_EQ(artifact->status.state, CalibrationState::Legacy);
  ASSERT_TRUE(!artifact->refused && artifact->status.allow_numerical_claim) << artifact->status.reason;

  const auto spec = calibrate_filter_specs(artifact->run_id, row.device_class).front();
  auto fit = refit_calibration(*artifact, spec.name, spec.spec);
  ASSERT_EQ(fit.provenance, Cost::Provenance::Calibrated) << fit.refusal;
  ASSERT_EQ(fit.bracket_ns, filter_bracket_ns(row.device_class));
  ASSERT_EQ(fit.swept.size(), installed.swept.size());
  for (const auto& r : fit.swept)
    ASSERT_NE(std::ranges::find(installed.swept, Cost::Range{r.name, r.min, r.max}), installed.swept.end()) << r.name;
  const auto fixed = std::ranges::find(fit.fit, "fixed", &TermFit::name);
  ASSERT_NE(fixed, fit.fit.end());
  ASSERT_EQ(installed.swept_run->min, fixed->run_min);
  ASSERT_EQ(installed.swept_run->max, fixed->run_max);

  // The original sitting rounded each term up to a whole picosecond, not the sum.
  const auto plain = calibration_row_digest(fit.envelope);
  const auto whole_ps = [](Cost::Fs& price) {
    if (price.value() > std::numeric_limits<std::uint64_t>::max() - 999) return false;
    price = Cost::Fs::fs((price.value() + 999) / 1000 * 1000);
    return true;
  };
  ASSERT_TRUE(whole_ps(fit.envelope.fixed) && whole_ps(fit.envelope.unit));
  for (auto& count : fit.envelope.counts) ASSERT_TRUE(whole_ps(count.price));
  const auto replayed = calibration_row_digest(fit.envelope);
  ASSERT_EQ(replayed, row.row_digest);
  std::printf("g.run.filter apple_tile: accepted by ruling, legacy v2 (%s) run=%s replayed=%s plain_fs=%s ranges=%s\n",
              row.ruling.data(), artifact->run_id.c_str(), replayed.c_str(), plain.c_str(), row.range_digest.data());
}

}  // namespace
}  // namespace palladion::graph::check
