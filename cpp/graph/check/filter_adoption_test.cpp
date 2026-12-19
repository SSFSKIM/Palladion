// Verify the filter's installed prices and bounds against the guarded v3 sweep. No numerical refit.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <string_view>

#include "palladion/graph/check/calibrate_io.h"
#include "harness.h"
#include "palladion/ir/hash.h"

namespace palladion::graph::check {
namespace {

struct Registration {
  std::string_view name;
  gpu::DeviceClass device_class;
  std::string_view run_id, artifact_path, artifact_digest, row_digest, range_digest;
};

constexpr Registration row{
    "g.run.filter", gpu::DeviceClass::AppleTile, "20261217-115209-c12-n3-gate-resit-90088820c-748e5de-18245",
    "cpp/graph/check/calibration/g.run.filter.20261217-115209-c12-n3-gate-resit-90088820c-748e5de-18245.points.txt",
    "blake3:1f8bd174831971c3abb1367b567bd51527bc26f0809d82790df0ebf2a519a572",
    "blake3:8ec90ed5af08fd72df1d8f29ccf69b88de2f1a4d148a7ec16e0eb7d0b2183aca",
    "blake3:682f45d40a357ee5e6c3cce45a84c7b3c2f17661e2211076940d824a289928c8"};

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

TEST(FilterAdoption, GuardedSweepMatchesInstalledAppleRow) {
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

  const std::string path(row.artifact_path);
  ASSERT_EQ(path, "cpp/graph/check/calibration/g.run.filter." + std::string(row.run_id) + ".points.txt");
  const auto status = calibration_status(path);
  ASSERT_EQ(status.state, CalibrationState::Calibrated) << status.reason;
  std::ifstream file(path, std::ios::binary);
  ASSERT_TRUE(file) << path;
  const std::string bytes(std::istreambuf_iterator<char>{file}, {});
  ASSERT_EQ(digest(bytes), row.artifact_digest) << "artifact digest mismatch: " << path;
  std::string error;
  const auto artifact = parse_calibration_artifact(bytes, &error);
  ASSERT_TRUE(artifact) << error;
  ASSERT_EQ(artifact->run_id, row.run_id);
  ASSERT_EQ(artifact->device_class, row.device_class);
  ASSERT_EQ(artifact->version, 3);
  ASSERT_EQ(artifact->status.state, CalibrationState::Calibrated);
  ASSERT_EQ(artifact->row_digest, row.row_digest);
  ASSERT_FALSE(artifact->specs.empty());
  ASSERT_EQ(artifact->row_name, artifact->specs.front().name);
  const auto& spec = artifact->specs.front().spec;
  ASSERT_EQ(spec.dispatches, installed.dispatches);

  // Each filter chunk records one dispatch. Read the limits from the sealed work, not the
  // coefficients: fixed is the declaration, each other column is per chunk, K is per run.
  ASSERT_EQ(spec.dispatches, 1u);
  std::map<std::string, Cost::Range> bounds;
  for (const auto& term : spec.terms) bounds[term] = {term, UINT64_MAX, 0};
  ASSERT_TRUE(bounds.contains("fixed"));
  bounds.at("fixed") = {"fixed", spec.dispatches, spec.dispatches};
  Cost::RunRange runs{UINT64_MAX, 0};
  ASSERT_FALSE(artifact->points.empty());
  for (const auto& point : artifact->points) {
    SCOPED_TRACE(point.shape);
    ASSERT_EQ(point.declared_dispatches, spec.dispatches);
    ASSERT_GT(point.chunks, 0u);
    ASSERT_EQ(point.chunk_dispatches.size(), point.chunks);
    ASSERT_EQ(point.chunk_columns.size(), point.chunks);
    for (const auto count : point.chunk_dispatches) ASSERT_EQ(count, 1u);
    runs.min = std::min<std::uint64_t>(runs.min, point.chunks);
    runs.max = std::max<std::uint64_t>(runs.max, point.chunks);
    for (auto& [term, range] : bounds) {
      if (term == "fixed") continue;
      const auto col = std::ranges::find(point.columns, term, &decltype(point.columns)::value_type::first);
      ASSERT_NE(col, point.columns.end()) << term;
      const auto index = std::size_t(col - point.columns.begin());
      for (const auto& chunk : point.chunk_columns) {
        ASSERT_LT(index, chunk.size()) << term;
        range.min = std::min(range.min, chunk[index]);
        range.max = std::max(range.max, chunk[index]);
      }
    }
  }
  Cost measured = installed;  // the fallback is pinned, not measured
  measured.swept.clear();
  for (const auto& [term, range] : bounds) {
    ASSERT_LE(range.min, range.max) << term;
    measured.swept.push_back(range);
  }
  measured.swept_run = runs;
  ASSERT_EQ(range_digest(measured), row.range_digest);
  ASSERT_EQ(range_digest(installed), row.range_digest);
  std::printf("g.run.filter apple_tile: Calibrated v3 run=%s row=%s ranges=%s artifact=%s\n",
              artifact->run_id.c_str(), artifact->row_digest.c_str(), row.range_digest.data(), row.artifact_digest.data());
}

}  // namespace
}  // namespace palladion::graph::check
