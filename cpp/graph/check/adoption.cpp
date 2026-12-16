// CPU-only evidence checks. Registration and lowering never decompress an artifact.
#include "palladion/graph/check/calibrate_io.h"

#include <algorithm>
#include <limits>
#include <map>

#include "calibrate_filter_fit.h"

#include "palladion/graph/plan.h"
#include "palladion/graph/registry.h"

namespace palladion::graph::check {
namespace {

namespace fs = std::filesystem;

// The only exception to typed adoption. Delete this replay with the ruling: the installed fit
// predates fs pricing and rounded each final term up to a whole ps, not the final sum.
std::string ruling_e4_2026_12_16_whole_ps_replay(const CalibrationRegistration& row, const CalibrationArtifact& a,
                                                const fs::path& path, std::string& line) {
  if (row.ruling != "e4, 2026-12-16" || a.version != 2 || a.status.state != CalibrationState::Legacy ||
      a.refused || !a.status.allow_numerical_claim || a.run_id != "20261216-124225-c12-n3-gate-cal-2b2cd1a-30891")
    return "the ruling requires the original eligible legacy v2 artifact";
  for (const auto& entry : fs::directory_iterator(path.parent_path())) {
    const auto name = entry.path().filename().string();
    if (!name.starts_with(row.name + ".") || !name.ends_with(".points.txt.gz")) continue;
    const auto other = read_calibration_artifact(entry.path().string());
    if (other && other->status.state == CalibrationState::Calibrated && other->device_class == a.device_class &&
        name == row.name + "." + other->run_id + ".points.txt.gz")
      return "ruling superseded by a checked v3 sweep: " + name;
  }
  const auto spec = calibrate_filter_specs(a.run_id, a.device_class).front();
  auto fit = refit_calibration(a, spec.name, spec.spec);
  if (fit.provenance != Cost::Provenance::Calibrated) return "legacy v2 refit refused: " + fit.refusal;
  const auto plain = calibration_row_digest(fit.envelope);
  const auto whole_ps = [](Cost::Fs& price) {
    if (price.value() > std::numeric_limits<std::uint64_t>::max() - 999) return false;
    price = Cost::Fs::fs((price.value() + 999) / 1000 * 1000);
    return true;
  };
  if (!whole_ps(fit.envelope.fixed) || !whole_ps(fit.envelope.unit)) return "legacy term overflow";
  for (auto& count : fit.envelope.counts)
    if (!whole_ps(count.price)) return "legacy term overflow";
  const auto replayed = calibration_row_digest(fit.envelope);
  line = std::string(kRuledCalibration) + " (" + row.ruling + ") replayed=" + replayed + " plain_fs=" + plain;
  return replayed == row.row_digest ? "" : "legacy replay digest differs from the registered row";
}

std::string check_row(const CalibrationRegistration& r, const fs::path& root, std::string& line) {
  const fs::path path(r.artifact_path);
  if (path.is_absolute() || path.lexically_normal() != path || path.parent_path().filename() != "calibration" ||
      path.filename() != r.name + "." + r.run_id + ".points.txt.gz")
    return "expected calibration/<row>.<run id>.points.txt.gz relative to the lane";
  if (calibration_row_digest(r.row) != r.row_digest) return "registered prices differ from the recorded row digest";
  const auto file = (root / path).string();
  const auto status = calibration_status(file);
  if (r.ruling.empty() && status.state != CalibrationState::Calibrated) return status.line();
  const auto a = read_calibration_artifact(file);
  if (!a) return "cannot read artifact: " + status.reason;
  if (a->run_id != r.run_id) return "run id does not match the registration";
  if (a->device_class != r.device_class) return "device class does not match the registration";
  if (const auto why = check_calibration_ranges(r, *a); !why.empty()) return why;
  if (!r.ruling.empty()) return ruling_e4_2026_12_16_whole_ps_replay(r, *a, file, line);
  if (r.row_digest != a->row_digest) return "registered and checked row digests differ";
  line = "Calibrated " + r.run_id + " " + r.row_digest;
  return {};
}

}  // namespace

std::string check_calibration_ranges(const CalibrationRegistration& declared, const CalibrationArtifact& a) {
  const Cost& row = declared.row;
  if (a.specs.empty() || a.points.empty() || !row.swept_run || !row.provisional)
    return "missing measured range or fallback";
  // Match what PassCut tests. Fixed counts the declared dispatches in a chunk, other terms use
  // the single-dispatch columns; swept_run counts actual dispatches in the complete run.
  const auto& spec = a.specs.front().spec;
  if (spec.dispatches != row.dispatches) return "declared dispatch count differs from the sweep";
  std::map<std::string, Cost::Range> ranges;
  for (const auto& term : spec.terms) ranges[term] = {term, UINT64_MAX, 0};
  ranges["fixed"] = {"fixed", row.dispatches, row.dispatches};
  Cost::RunRange runs{UINT64_MAX, 0};
  for (const auto& p : a.points) {
    if (!p.chunks || p.chunk_dispatches.size() != p.chunks || p.chunk_columns.size() != p.chunks ||
        p.declared_dispatches != row.dispatches) return "incomplete sweep range for " + p.shape;
    std::uint64_t count = 0;
    for (const auto n : p.chunk_dispatches) count += n;
    runs.min = std::min(runs.min, count);
    runs.max = std::max(runs.max, count);
    for (auto& [term, range] : ranges) {
      if (term == "fixed") continue;
      const auto col = std::ranges::find(p.columns, term, &decltype(p.columns)::value_type::first);
      if (col == p.columns.end()) return "no swept range for " + term;
      const auto index = std::size_t(col - p.columns.begin());
      for (const auto& chunk : p.chunk_columns) {
        if (index >= chunk.size()) return "no chunk column for " + term;
        range.min = std::min(range.min, chunk[index]);
        range.max = std::max(range.max, chunk[index]);
      }
    }
  }
  if (*row.swept_run != runs) return "registered run range differs from the sweep";
  if (row.swept.size() != ranges.size()) return "registered term ranges differ from the sweep";
  for (const auto& [term, expected] : ranges)
    if (std::ranges::find(row.swept, expected) == row.swept.end()) return "registered range differs for " + term;
  const auto digest = calibration_range_digest(row);
  if (digest != declared.range_digest) return "range/fallback digest mismatch: " + digest;
  return {};
}

CalibrationAudit check_calibration_adoptions(std::span<const CalibrationRegistration> rows, const fs::path& root) {
  CalibrationAudit result;
  bool ruled = false;
  for (const auto& row : rows) {
    if (row.row.provenance != Cost::Provenance::Calibrated) continue;
    if (!row.ruling.empty()) {
      if (ruled) result.errors.push_back(row.name + ": at most one ruling is allowed");
      ruled = true;
    }
    std::string line;
    const auto error = check_row(row, root, line);
    if (!error.empty()) result.errors.push_back(row.name + ": " + error);
    if (!line.empty()) result.lines.push_back(row.name + ": " + line);
  }
  return result;
}

CalibrationAudit check_calibration_adoptions(const RegistrySnapshot& registry, const fs::path& root) {
  std::vector<CalibrationRegistration> rows;
  const auto take = [&](const Executable& exec) {
    rows.insert(rows.end(), exec.calibrations.begin(), exec.calibrations.end());
  };
  for (const auto& impl : registry.implementations()) take(impl->exec);
  for (const auto* fusion : registry.fused_forms()) take(fusion->exec);
  auto result = check_calibration_adoptions(rows, root);
  for (const auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore})
    for (auto& error : check_declared_costs(registry, cls)) result.errors.push_back(std::move(error));
  return result;
}

}  // namespace palladion::graph::check
