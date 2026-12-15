// A calibration sitting's artifact (test-support, beside calibrate.h): the specs it fits and every point it measured,
// written as the points are measured, so a fit refused or wrong at the sitting costs a CPU refit from the artifact,
// never a second sitting. Generic: any lane's CalibrationSpec and SweepPoints. Each lane builds its spec through one
// function of its own, at the sitting and at the refit (for the artifact's run id and class), and refit_calibration
// refuses by name where the rebuilt spec is not the recorded one. The artifact reads back to exactly the SweepPoints
// calibrate_cost received, so the refit of an unchanged solver is the sitting's fit.
//
// Format (version 2), one record a line, fields `key=value` between single spaces:
//   palladion-calibration-artifact 2           the version line, first (writers write 2; 1 and 2 read)
//   # ...                                       comments (ignored)
//   run run_id=<s> device_class=<class|na>      once, before any spec or point: every spec's and every point's
//   spec name=<s> hash=<16 hex> terms=<s,...> dispatches=<n> headroom=<%.17g> run_id=<s> device_class=<class|na>
//        min_passes=<n>                         one or more; hash is calibration_spec_hash of the spec
//   point index=<i> run_id=<s> <every SweepPoint field by its own name>   indices 0, 1, ... in calibrate_cost's order
//   end points=<n>                              the artifact is complete (one without it is refused)
//   refused when=after rule=R<n> found=<s>     version 2 only, at most once, after the end line: the GPU-quiet guard
//                                               (cpp/graph/check/gpu_quiet.sh) found another program on the GPU after
//                                               the run measured, so its points are no measurement. It reads (the
//                                               refusal on CalibrationArtifact::refused) and no refit fits it; a
//                                               version-1 reader refuses version 2 at its first line, so no older binary
//                                               fits it either. Version 2 is version 1 plus this line.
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
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/graph/check/calibrate.h"

namespace palladion::graph::check {

inline constexpr int kCalibrationArtifactVersion = 2;

/// Why the GPU-quiet guard voided a run that measured: when ("after"), the rule (R1, R2), what it found.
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

struct CalibrationArtifact {
  int version = kCalibrationArtifactVersion;     // as read: 1 or 2
  std::string run_id;                            // every spec's and every point's
  std::optional<gpu::DeviceClass> device_class;  // every spec's
  std::vector<NamedSpec> specs;
  std::vector<SweepPoint> points;
  std::optional<ArtifactRefusal> refused;  // version 2's `refused` line: no refit fits the artifact
  /// The sitting's notes (`# note <text>` comment lines: what it printed beside its points, such as the warm-up's
  /// rounds and the cold arm's figure), in order. Comments to every reader, so no version change; never fitted.
  std::vector<std::string> notes;
};

/// The `refused` line a refused run appends after the end line (the guard writes the same text in shell).
std::string calibration_refused_line(const ArtifactRefusal& r);

/// The spec's canonical text (its fields as the spec line writes them, without name or hash) and its hash: FNV-1a 64
/// (offset 0xcbf29ce484222325, prime 0x100000001b3) over that text's bytes.
std::string calibration_spec_text(const CalibrationSpec& spec);
std::uint64_t calibration_spec_hash(const CalibrationSpec& spec);
/// "" where the two specs are the same; else every differing field, by name, with both values.
std::string calibration_spec_mismatch(const CalibrationSpec& recorded, const CalibrationSpec& rebuilt);

/// Writes an artifact as its points are measured: the head at open, each point at add (flushed), the end at close. The
/// specs must share one run id and class, which every point line carries. A failed write is sticky: no later point is
/// written and close leaves the artifact without its end line (incomplete, so it never reads).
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
  bool close(std::string* error = nullptr);
  /// Closes without the end line: the artifact is left incomplete (a sweep that missed a point).
  void abandon();
  bool is_open() const { return f_ != nullptr; }
  bool failed() const { return failed_; }

 private:
  std::FILE* f_ = nullptr;
  std::string run_id_;
  std::size_t points_ = 0;
  bool failed_ = false;
};

/// Appends a `# note <text>` line to a written artifact, after its end line (a comment: it neither completes nor
/// changes the artifact): what the sitting did after its sweep ended, such as the cold arm.
bool append_calibration_note(const std::string& path, const std::string& text, std::string* error = nullptr);

/// The whole artifact, written at once (CalibrationArtifactWriter); the single-spec form names its spec "fit".
bool write_calibration_artifact(const std::string& path, std::span<const NamedSpec> specs,
                                std::span<const SweepPoint> points, std::string* error = nullptr);
bool write_calibration_artifact(const std::string& path, const CalibrationSpec& spec, std::span<const SweepPoint> points,
                                std::string* error = nullptr);
/// Reads an artifact; none, with `error` naming the line and why, where it is not a complete, consistent version-1 or
/// version-2 one. A refused one reads, with its refusal.
std::optional<CalibrationArtifact> read_calibration_artifact(const std::string& path, std::string* error = nullptr);

/// The same, as text (no file).
std::string format_calibration_artifact(std::span<const NamedSpec> specs, std::span<const SweepPoint> points);
std::optional<CalibrationArtifact> parse_calibration_artifact(std::string_view text, std::string* error = nullptr);

/// The refit: calibrate_cost over the artifact's points with `rebuilt`, the spec the lane's own function builds for the
/// artifact's run id and class. Refused by name (CostCalibration::refused, Provisional, its refusal and lines saying
/// so) where the artifact is refused (its rule and what was found), where no spec is recorded under `name`, where it is recorded more than once, where the recorded one differs from
/// `rebuilt`, or where a point marked eligible contradicts its facts (as the reader refuses it: the artifact may have
/// been changed after it was read). The unnamed form takes the artifact's only spec.
CostCalibration refit_calibration(const CalibrationArtifact& a, const std::string& name, const CalibrationSpec& rebuilt);
CostCalibration refit_calibration(const CalibrationArtifact& a, const CalibrationSpec& rebuilt);

}  // namespace palladion::graph::check
