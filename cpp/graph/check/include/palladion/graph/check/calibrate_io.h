// A calibration sitting's artifact (test-support, beside calibrate.h): the specs it fits and every point it measured,
// written as the points are measured, so a fit refused or wrong at the sitting costs a CPU refit from the artifact,
// never a second sitting. Generic: any lane's CalibrationSpec and SweepPoints. Each lane builds its spec through one
// function of its own, at the sitting and at the refit (for the artifact's run id and class), and refit_calibration
// refuses by name where the rebuilt spec is not the recorded one. The artifact reads back to exactly the SweepPoints
// calibrate_cost received, so the refit of an unchanged solver is the sitting's fit.
//
// Format (version 3), one record a line, fields `key=value` between single spaces:
//   palladion-calibration-artifact 3             first (writers write 3; 1, 2 and 3 read)
//   # ...                                       comments (ignored)
//   run run_id=<s> device_class=<class|na> publish=<s>   v3 binds the publishable fit (the first named spec)
//   spec name=<s> hash=<16 hex> terms=<s,...> dispatches=<n> headroom=<%.17g> run_id=<s> device_class=<class|na>
//        min_passes=<n>                         one or more; hash is calibration_spec_hash of the spec
//   point index=<i> run_id=<s> <every SweepPoint field by its own name>   indices 0, 1, ... in calibrate_cost's order
//   pending run_id=<s>                          required in v3 just before end
//   end points=<n>                              the sweep is complete; its checks may still be pending
//   verdict run_id=<s> digest=<d> fit=<s> row=<d> covers=overcharge[,chain] status=passed|refused reason=<s>
//   chain-verdict run_id=<s> digest=<d> fit=<s> row=<d> attempt=<32 lowercase hex> status=passed|refused reason=<s>
//   guard-clear scope=sweep|chain [attempt=<32 lowercase hex>] digest=<d> verdict=<d>   attempt required for chain only
//   guard-refusal scope=sweep|chain [attempt=<32 lowercase hex>] digest=<d> verdict=<d>   failed verdict only
//   refused when=after rule=R1|R2|preflight found=<s>   v2+, at most once, last: guard/preflight voids the
//                                               measurement, overriding even two passing verdicts. No refit fits it.
// Only v3 has verdicts, each at most once, newline-terminated. The sweep verdict names the fitted spec, whether
// its job ran the chain too, and the outcome of the sweep checks. A pass without a matching chain verdict still
// owes that check. The chain verdict may arrive from another job. Both carry digest=blake3:<64 lowercase hex>
// over all original bytes through the end newline (including comments) and row=blake3:<64 lowercase hex> over
// the lowered prices and dispatch count (calibration_row_digest). Each guard receipt binds the same sealed
// digest and BLAKE3 of its verdict record through its newline. This detects accidental edits and mix-ups,
// not forgery. Only typed records count in v3. Post-seal notes are informational even if they say a check passed.
// A string is percent-escaped (%XX for a byte at or below a space, at or above 0x7f, or one of `%=,:;`); a list is
// comma-separated; `columns` is `name:value,...`; `chunk_columns` is a chunk's columns comma-separated, `;` between
// chunks; an absent optional is `na`; booleans 0 and 1; granularity `node` or `pass`; a class gpu::className's. Every
// field of the version is required and an unknown one is refused. A field added to SweepPoint or CalibrationSpec
// raises the version.
//
// Read, a point that says it is eligible must say it was measured on hardware, unvalidated, with timestamps, and every
// point must carry the run's id: an artifact that contradicts this is refused by name. So a refit never yields
// Calibrated from a validated, trace or translated run (calibrate_cost refuses its points as ineligible, by name), nor
// from a point of another class than its spec's (refused by calibrate_cost, by name).
#pragma once
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/graph/check/calibrate.h"

namespace palladion::graph::check {

inline constexpr int kCalibrationArtifactVersion = 3;

/// graph-calibrate-refit --status <artifact> prints one line: status=<lowercase-state> reason=<percent-escaped>.
/// Its exit code is the state: 0 calibrated, 2 unreadable, 3 refused, 4 pending, 5 legacy (v1/v2 carry no
/// verdict and never read as calibrated; the accepted v2 filter row was accepted by ruling), 6 chain-owed.
/// A valid v3 prefix is pending even before end; only sealed sweeps can refit. Legacy includes guard refusals
/// (with the reason); v1/v2 numerical refits retain the historical pending/failed note veto. Require 0 to
/// consume a checked row. In a normal refit 1 is spec mismatch and 3 is a guard or preflight refusal.
enum class CalibrationState { Calibrated = 0, Unreadable = 2, Refused = 3, Pending = 4, Legacy = 5, ChainOwed = 6 };
struct CalibrationStatus {
  CalibrationState state = CalibrationState::Pending;
  std::string reason = "sweep verdict pending";
  bool allow_numerical_claim = false;  // not a publication gate: historical refits can reproduce an old calibration
  std::string line() const;
};
CalibrationStatus calibration_status(const std::string& path);
/// BLAKE3 of the ASCII decimal dispatch count, fixed and unit fs, then each percent-escaped name and
/// price in fs in lowering order, separated by single spaces. The fit name is bound separately.
std::string calibration_row_digest(const Cost& row);
/// Evidence beside (not inside) the frozen row digest. Pin the effective bounds and fallback on
/// registration. Both adoption and the chain job independently rebuild the bounds from the sweep.
std::string calibration_range_digest(const Cost& row);

/// Why a run is void: when ("after"), the rule (R1, R2 or preflight), what it found.
struct ArtifactRefusal {
  std::string when;
  std::string rule;
  std::string found;
};

/// A spec as an artifact names it (a lane fitting several term sets over one sweep names each).
struct NamedSpec {
  std::string name;
  CalibrationSpec spec;
};

/// Fit one named row for a measured sweep verdict. Unlike the numerical calibrate_cost, this
/// binds the result to its name, recorded spec and ordered points before any lowering checks.
CostCalibration calibrate_named_cost(std::span<const SweepPoint> points, const NamedSpec& fit);

struct CalibrationArtifact {
  int version = kCalibrationArtifactVersion;     // as read
  std::string run_id;                            // every spec's and every point's
  std::optional<gpu::DeviceClass> device_class;  // every spec's
  std::vector<NamedSpec> specs;
  std::vector<SweepPoint> points;
  CalibrationStatus status;
  std::string sweep_digest, row_digest, row_name;
  std::string sweep_verdict_digest, chain_verdict_digest, chain_attempt;
  bool inline_chain = false, sweep_cleared = false, chain_cleared = false;
  std::optional<ArtifactRefusal> refused;  // version 2+'s `refused` line: no refit fits the artifact
  /// The sitting's notes (`# note <text>` comment lines: what it printed beside its points, such as the warm-up's
  /// rounds and the cold arm's figure), in order. Comments to every reader, so no version change; never fitted.
  std::vector<std::string> notes;
};

/// For a separate job. Open the wrapper's decompressed copy with the Cost this head actually
/// lowers. No measurement until open succeeds: the outstanding sweep, fit, class and exact prices
/// must all match. Empty failure means passed. The wrapper supplies the receipt after the job.
class CalibrationChainWriter {
 public:
  CalibrationChainWriter() = default;
  CalibrationChainWriter(const CalibrationChainWriter&) = delete;
  CalibrationChainWriter& operator=(const CalibrationChainWriter&) = delete;
  bool open(const std::string& path, std::string_view fit, const CalibrationRegistration& declared,
            std::string* error = nullptr);
  const CalibrationArtifact& sweep() const { return sweep_.value(); }
  bool verdict(std::string_view failure, std::string* error = nullptr);

 private:
  std::string path_;
  std::optional<CalibrationArtifact> sweep_;
};

/// Returns the first discrepancy, or empty on a matching sweep and pinned fallback.
std::string check_calibration_ranges(const CalibrationRegistration& declared, const CalibrationArtifact& artifact);

/// Audit committed evidence once in a CPU ctest at the repository root. The registry overload
/// also checks the lowered declarations on each class and visits implementation and fusion rows.
struct CalibrationAudit {
  std::vector<std::string> lines, errors;
};
CalibrationAudit check_calibration_adoptions(std::span<const CalibrationRegistration> rows,
                                              const std::filesystem::path& root);
CalibrationAudit check_calibration_adoptions(const RegistrySnapshot& registry, const std::filesystem::path& root);

/// A fresh 128-bit attempt id for each chain execution, even for retries on the same sweep and row.
/// The inline writer generates it; a separate chain writer calls this once per verdict, never per clearance.
std::string calibration_chain_attempt();

/// Only after the wrapper's after-run GPU-quiet read succeeds, still inside the measurement lock:
/// graph-calibrate-refit --guard-clear <artifact>         sweep, including its inline chain if run
/// graph-calibrate-refit --guard-clear-chain <artifact>   separate chain job, after appending its own verdict
/// If the binary failed but the after-read was quiet, insert --refusal-only before <artifact> and keep
/// the job failure. A negative receipt names only the failed verdict; it never clears the other half of a
/// mixed pair. Unlike a guard veto, a negative verdict preserves the numerical refit and refusal reason.
/// A failed after-read appends refused instead. A direct or interrupted v3 sitting without a matching
/// clearance remains pending, even if the verdicts pass. A separate chain needs both jobs' clearances.
bool clear_calibration_guard(const std::string& path, bool chain_only = false, std::string* error = nullptr,
                             bool refusal_only = false);

/// The `refused` line a refused run appends after the end line (the guard writes the same text in shell).
std::string calibration_refused_line(const ArtifactRefusal& r);

/// The spec's canonical text (its fields as the spec line writes them, without name or hash) and its hash: FNV-1a 64
/// (offset 0xcbf29ce484222325, prime 0x100000001b3) over that text's bytes.
std::string calibration_spec_text(const CalibrationSpec& spec);
std::uint64_t calibration_spec_hash(const CalibrationSpec& spec);
/// "" where the two specs are the same; else every differing field, by name, with both values.
std::string calibration_spec_mismatch(const CalibrationSpec& recorded, const CalibrationSpec& rebuilt);

/// Writes an artifact as its points are measured: the head at open, each point at add (flushed), the end at close. The
/// first spec names the publishable fit. All specs must share one run id and class, which every point line carries. A failed write is sticky: no later point is
/// written and close leaves the artifact without its end line (incomplete, so it never reads).
class MeasuredRowCheck;
class CalibrationArtifactWriter {
 public:
  CalibrationArtifactWriter() = default;
  CalibrationArtifactWriter(const CalibrationArtifactWriter&) = delete;
  CalibrationArtifactWriter& operator=(const CalibrationArtifactWriter&) = delete;
  ~CalibrationArtifactWriter();  // closes without the end line (an incomplete artifact) where close was not called
  bool open(const std::string& path, std::span<const NamedSpec> specs, std::string* error = nullptr);
  bool add(const SweepPoint& p, std::string* error = nullptr);
  /// A `# note <text>` line (one line of text): read back as CalibrationArtifact::notes, never fitted. A failed write
  /// is sticky as a point's is.
  bool note(const std::string& text, std::string* error = nullptr);
  bool close(std::string* error = nullptr, const std::optional<ArtifactRefusal>& refusal = std::nullopt);
  /// After a successful close, append the sweep verdict and, if checked in this job, the chain verdict
  /// in one write. Nullopt means the chain check is owed. Only a measured row check can pass;
  /// the overload accepting a plain Cost is for a named refusal (including an ineligible fit).
  bool verdict(std::string_view fit, const MeasuredRowCheck& check, std::optional<std::string_view> chain_failure,
               std::string* error = nullptr);
  bool verdict(std::string_view fit, const Cost& row, std::string_view sweep_failure,
               std::optional<std::string_view> chain_failure, std::string* error = nullptr);
  /// Closes without the end line: the artifact is left incomplete (a sweep that missed a point).
  void abandon();
  bool is_open() const { return f_ != nullptr; }
  bool failed() const { return failed_; }

 private:
  std::FILE* f_ = nullptr;
  bool write(std::string_view line);
  bool finish(std::string_view fit, const Cost& row, std::string_view sweep_failure,
              std::optional<std::string_view> chain_failure, std::string* error);
  std::string run_id_, publish_, path_, sealed_bytes_, digest_, measurement_digest_;
  std::size_t points_ = 0;
  bool failed_ = false;
};

/// Appends a `# note <text>` line to a written artifact, after its end line (a comment: it neither completes nor
/// changes the artifact): what the sitting did after its sweep ended, such as the cold arm.
bool append_calibration_note(const std::string& path, const std::string& text, std::string* error = nullptr);

/// A sealed sweep (pending until checked), written at once; the single-spec form names its spec "fit".
bool write_calibration_artifact(const std::string& path, std::span<const NamedSpec> specs,
                                std::span<const SweepPoint> points, std::string* error = nullptr);
bool write_calibration_artifact(const std::string& path, const CalibrationSpec& spec, std::span<const SweepPoint> points,
                                std::string* error = nullptr);
/// Reads an artifact; none, with `error` naming the line and why, where it is not a complete, consistent sweep. A refused one reads, with its refusal.
std::optional<CalibrationArtifact> read_calibration_artifact(const std::string& path, std::string* error = nullptr);

/// The same, as text (no file).
std::string format_calibration_artifact(std::span<const NamedSpec> specs, std::span<const SweepPoint> points);
std::optional<CalibrationArtifact> parse_calibration_artifact(std::string_view text, std::string* error = nullptr);

/// Preserve a numerical fit while withdrawing its calibration claim, or strip its Cost for a comparison.
void withhold_calibration(CostCalibration& fit, const std::string& why);
CostCalibration as_comparison(CostCalibration c);

/// The refit: calibrate_cost over the artifact's points with `rebuilt`, the spec the lane's own function builds for the
/// artifact's run id and class. Refused by name (CostCalibration::refused, Provisional, its refusal and lines saying
/// so) where the artifact is refused (its rule and what was found), where no spec is recorded under `name`, where it is recorded more than once, where the recorded one differs from
/// `rebuilt`, or where a point marked eligible contradicts its facts (as the reader refuses it: the artifact may have
/// been changed after it was read). The unnamed form takes the artifact's only spec.
CostCalibration refit_calibration(const CalibrationArtifact& a, const std::string& name, const CalibrationSpec& rebuilt);
CostCalibration refit_calibration(const CalibrationArtifact& a, const CalibrationSpec& rebuilt);

}  // namespace palladion::graph::check
