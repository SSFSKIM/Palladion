// engine.expr_surface's stamp-free calibration sweep (C12 N4 M3, D21; N3's calibrate.h): the points are runs of one pass
// template's consecutive chunks, bracketed once per template (InstanceContext::time_each_pass) beside the unit's empty
// bracket, with every record call's dispatches counted, each measured over kTimingWarmups + kTimingRepeats executions;
// the rows are N3's calibrate_cost per evaluator and pass. Shared by the GPU harness (check_gpu_test.cpp, Check.
// CalibrateStampFree under PLD_EXPRNODES_SWEEP=calibrate) and the trace-device design test (calibrate_test.cpp), which
// runs the same design through the same column path with synthetic times.
//
// The design. Every point is a run of K chunks of fixed content (K in kSweepK), the frame sized K chunks; the tiny
// ones (kTinyRunPs) are B's growing shapes, read at K -> 0, and the rest ordinary points. The chunks are set by a
// fixture row of one microsecond a unit on every pass and dispatch_ns at the chunk's units in microseconds, so each
// chunk holds exactly its units.
//  - rows (the evaluate pass): one step of a 64 x (K k) grid, chunks of k rows (k groups, one dispatch each), over the
//    surfaces of kRowsSurfaces (sqrt edge, S5 E09, S5 E15, epicycles 200: the corpus's range of operations) and
//    k in {2, 8, the largest power of two to 256 within the cap}, and Kernel's epicycles 200 also at production's own
//    chunks, k in kWideRowsK. Its columns K [1, k, 64 k ops, ops] vary the fixed,
//    unit, sample-operation and depth terms independently across surfaces and k. Its K = 1 runs record one dispatch:
//    the single check's points.
//  - steps (the fix-up and flags passes): K steps of one grid of the time-dependent sqrt edge, chunks of one step (its
//    main and seam groups: one fused dispatch each chunk), over grids 64 x 2, 64 x 8, 64 x 32, 128 x 128, 256 x 256,
//    512 x 512, 1,024 x 1,024 and 2 x 1,024 to 2 x 65,536 (seam words 2 to 1,025). Its columns vary the unit term
//    against the fixed term, and the seam scan against both. The seam-scan column, min(the node's total, 64 x seam words x the chunk's units),
//    grows faster than K across a growing shape (main units are charged the scan once the total stops binding) while
//    the work grows as K: without the large grids (many units, little scan) the envelope covers the long seams through
//    the unit term at many times its worth and prices the scan at 0 (calibrate_test.cpp shows both). Fused, every
//    chunk records one dispatch: their K = 1 runs are one-dispatch runs, which prove the row's single figure as N3's
//    single check's first form (a run of one chunk of one dispatch is its own single row). The small grids (64 x 2: 4
//    units a step) keep the fixed term priced.
// The cap: no chunk of any pass of a run is over its design's cap (kRowsCapPs, kStepsCapPs) by the design rows' single
// figure (single_ps), else the run is dropped by name in the manifest.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "calibrate_fit.h"
#include "palladion/graph/check/calibrate.h"
#include "palladion/graph/check/calibrate_io.h"
#include "palladion/graph/check/keep_awake.h"
#include "palladion/render/exprnodes/cost.h"
#include "world.h"

namespace palladion::render::exprnodes::test {

inline constexpr std::uint32_t kSweepK[] = {1, 2, 4, 8};
/// The cap a chunk of each design's runs is held to, by the design rows' single figure: the rows design's 6 ms, the steps
/// design's 8 ms (the coordinator's ruling, 2026-12-16 14:23Z: every steps chunk under 8 ms at the design's price; the
/// rows design's cap unchanged, since raising it moves epicycles' k from 8 to 32, unruled).
inline constexpr std::uint64_t kRowsCapPs = 6'000'000'000ull;
/// The rows design's widening to production's own chunks (the coordinator's ruling, 2026-12-17: widen the sweep, never
/// narrow production). At apple_tile's 8 ms bound, production lowers Kernel's epicycles 200 frames of 64 x 512 and
/// 64 x 2,048 rows as one chunk each (form C's diagnostic on sitting 20261217-115602: kernel.evaluate 2 of 6 chunks
/// past the swept 256 units and 69,009,408 evaluations a chunk). So Kernel's rows design also sweeps that surface at
/// k = 512 and 2,048 (K = 1, 2, 4, 8, under kRowsCapPs like every k), which carries the unit range to 2,048 and the
/// evaluations range to 552,075,264 a chunk: the most any Kernel surface of the design reaches at those units.
inline constexpr std::uint32_t kWideRowsK[] = {512, 2048};
inline constexpr char kWideRowsSurface[] = "epicycles 200 (a loop)";
inline constexpr std::uint64_t kStepsCapPs = 8'000'000'000ull;
/// B is read only from tiny growing shapes (the coordinator's ruling): a shape's K = 8 run under about 200 us. Under
/// per-pass noise of 1 to 2% on the work, a large chunk's intercept at K -> 0 spreads by tens of microseconds against
/// a B of about 6 us. Estimated by the table's terms but the fixed one, which is a doubled upper bound (cost.cpp), in
/// whose place each dispatch is charged kNominalDispatchPs. A large-chunk shape (Tape S200, say) serves as ordinary
/// points; every evaluator and pass keeps at least one tiny shape (else the design fails by name).
inline constexpr std::uint64_t kTinyRunPs = 200'000'000;
inline constexpr std::uint64_t kNominalDispatchPs = 10'000'000;


const char* evaluator_name(Evaluator ev);
const char* pass_name(Pass p);

/// The commits of one measured submission behind the keep-awake filler (N3's keep_awake.h, the coordinator's queue
/// form): the hand-over pair, the empty pair and the three pass templates' brackets (ten stamps, each ending a commit
/// on Metal) and the commit after the last stamp, which holds the capture: 11, under kCalibrationMaxCommits (12). The
/// same in both forms (the separate form's added dispatches sit inside its brackets). Without the form: 9.
inline constexpr std::uint32_t kAwakeCommits = 11;

/// One execution of `f`'s frame with N3's per-pass brackets, the empty bracket and every record call's dispatches
/// counted: each unit's run_times at RunGranularity::Pass, bracketing engine.expr_surface's works alone. With `awake`,
/// N3's queue form: the hand-over pair before the empty pair (InstanceContext::handover_bracket), each unit's one
/// segment submitted behind the filler, and the execution refused by name unless each unit made kAwakeCommits commits
/// in its one measured submission (by the plan's sites, and on Metal also by the completed submission's own commits,
/// testkit commitTimes on the measured serial, the filler's apart) and, with `require_handover`, its hand-over pair
/// answered (RunTimes::handover_ns, reported and never fitted).
graph::check::RunExecution execute_runs(FrameSetup& f, const std::string& name,
                                        const graph::check::KeepAwake* awake = nullptr, bool require_handover = true);

/// One evaluator's package and registry (the fixture row of one microsecond a unit).
struct CalSet {
  Evaluator ev = Evaluator::Tape;
  std::shared_ptr<Resources> res;
  std::shared_ptr<const Package> pkg;
  std::shared_ptr<const graph::RegistrySnapshot> reg;
  std::shared_ptr<const graph::Pipelines> warmed;
  /// The separate form's registry and pipelines (Options::form = Separate, the same fixture row): set by
  /// add_separate_form for the occupancy pair alone.
  std::shared_ptr<const graph::RegistrySnapshot> reg_separate;
  std::shared_ptr<const graph::Pipelines> warmed_separate;
};

/// One run of the design: a frame, its chunking, and the templates it is a point of.
struct CalRun {
  std::string name;   // printed: evaluator, design, surface, grid, K
  std::size_t set = 0;
  bool rows = false;  // the rows design (evaluate); else steps (fix-up and flags)
  std::string surface;
  std::uint32_t u = 0, v = 0, steps = 1, k = 0, K = 1;
  std::uint64_t ops = 0;          // the evaluator's operations a sample
  std::uint64_t dispatch_ns = 0;  // the chunk's units, in microseconds
  std::uint64_t table_ps = 0;     // rows: its K evaluate chunks by the table's single figure (heaviest_run's weight)
  StreamsLayout l;
  std::shared_ptr<const scene::FrameDescription> frame;
  /// The templates it is a point of, each with its shape name (the same across K) and whether the shape is a growing
  /// one for B (tiny: see kTinyRunPs); a large-chunk shape's runs are ordinary points.
  struct Point {
    Pass pass = Pass::Evaluate;
    std::string shape;
    bool growing = false;
  };
  std::vector<Point> points;
};

struct CalDesign {
  std::vector<CalSet> sets;
  std::vector<CalRun> runs;
  std::vector<std::string> manifest;  // a line per shape: its K values, and what was dropped and why
  std::string error;
};

/// The rows a design reads its cap and its tiny shapes from.
using TableOf = Coefficients (*)(gpu::DeviceClass, Evaluator);
/// The provisional rows (provisional_coefficients()), but for the design's own admission price of apple_tile's seam scan
/// (kDesignAppleScanPs): the design every sitting makes. A calibrated row holds only inside the ranges its sitting
/// swept, and the design's candidates reach past them (flags on 2 x 8,192 at 4 and 8 steps: about 3.2 million
/// seam-scan words a chunk, 4 times the swept 802,880); a design read from the table would also move with every sitting
/// it calibrates. Production's coefficients() and provisional_coefficients() never read the design's figure.
Coefficients design_rows(gpu::DeviceClass cls, Evaluator ev);
/// The design's admission price of a seam word the flags pass scans on apple_tile (the coordinator's ruling,
/// 2026-12-16, option b): measured at 24 ps (Tape) and 19 ps (Kernel) over 256 to 802,880 words a chunk in sitting
/// 20261216-125436, on the separate kernels; about 4 times that; nothing was measured above 802,880 words. The
/// design's own, for admitting its widened grids: vulkan_core's design, and production on every class, stay at the
/// provisional 2 ns until the re-sit's rows carry a per-class provisional figure. A re-sit chunk running more than
/// twice its price here is a finding, reported to the coordinator before any fit.
inline constexpr std::uint64_t kDesignAppleScanPs = 100;
/// The rows the timed sweep (check_gpu_test.cpp, PLD_EXPRNODES_SWEEP) admits and preflights its points by: fit's are
/// design_rows (a plan never depends on its own outputs: fit forces the admitted chunk sizes with its fixture, so the
/// preflight is the only guard on them); judge's are the table, whose cuts it judges.
Coefficients sweep_admission_rows(bool fit, gpu::DeviceClass cls, Evaluator ev);
/// The design on `dev` for `evaluators`; the cap and the tiny shapes are read from `table_of`'s rows for the device's
/// class (design_rows: the provisional rows).
CalDesign calibration_design(gpu::Device& dev, const std::vector<Evaluator>& evaluators, TableOf table_of = design_rows);

/// One execution of a run (the caller's: the GPU's own, or the trace device's with synthetic times).
using ExecuteRun = std::function<graph::check::RunExecution(const CalRun&)>;
/// FrameSetup of a run and execute_runs over it.
graph::check::RunExecution execute_run(gpu::Device& dev, const CalDesign& d, const CalRun& r);

/// On Metal, the commit counts the completed measured submissions showed (testkit commitTimes on the serial
/// KeepAwake::execute returned), tallied over every keep-awake execution since the last reset: printed by the sitting
/// (metal_commit_line), so the count Metal reports is read, not only checked against kAwakeCommits.
void reset_metal_commit_tally();
std::string metal_commit_line();
/// The same tally, per form, of the plan's commits (every keep-awake execution, any executor) and Metal's (on Metal):
/// `off_plan` submissions whose commits are not kAwakeCommits (each such execution is also refused by name).
struct CommitTally {
  std::string line;  // "calibrate-expr commits planned.fused=11xN planned.separate=11xM [metal.<form>=...] ..."
  std::size_t submissions = 0, off_plan = 0;
  bool metal_read = false;
};
CommitTally commit_tally();
/// The same run recorded in `form` (Form::Separate needs add_separate_form first; refused by name otherwise).
graph::check::RunExecution execute_run(gpu::Device& dev, const CalDesign& d, const CalRun& r, Form form,
                                       const graph::check::KeepAwake* awake = nullptr, bool require_handover = true);
/// Adds the separate form's registry and warmed pipelines to every set of `d`. Returns "" or what refused.
std::string add_separate_form(gpu::Device& dev, CalDesign& d);

/// The occupancy pair (the coordinator's ruling, 2026-12-16): fix-up's and flags' separate kernels (today's main and
/// seam pipelines, one dispatch a rectangle) against the fused form (one dispatch a chunk), interleaved execution by
/// execution in the sitting, after the sweep, at the design's largest swept chunk and at a tight point. Each run and
/// form: kOccupancyWarmups executions discarded, then kOccupancyJudged judged, the median per pass template (the
/// evaluate pass is the same fused dispatch in both forms, reported alike). Read and reported, never fitted.
///  - tape.steps.sqrt edge.2x32768.K4: the flags pass's chunk of 50,462,784 scanned seam words, the design's largest
///    (5.07 ms by the design rows);
///  - tape.steps.sqrt edge.2x1024.K1: sitting 125436's accepting tight point of tape.fixup (fixed share 92.7%).
inline constexpr const char* kOccupancyRuns[] = {"tape.steps.sqrt edge.2x32768.K4", "tape.steps.sqrt edge.2x1024.K1"};
inline constexpr std::size_t kOccupancyWarmups = 1;
inline constexpr std::size_t kOccupancyJudged = 15;

struct OccupancyArm {
  std::string run;
  Form form = Form::Fused;
  Pass pass = Pass::Evaluate;
  std::vector<std::uint64_t> samples_ns;  // the judged executions' brackets of the template, in execution order
  std::optional<std::uint64_t> median_ps;
  std::string refusal;  // the run is not in the design, an execution failed, or a bracket was not answered
};

/// One execution of a run in a form (the caller's: execute_run on the GPU, or the trace device's).
using ExecuteForm = std::function<graph::check::RunExecution(const CalRun&, Form)>;
/// The pair over kOccupancyRuns: per run, executions alternate fused and separate (fused first), every execution of
/// both forms counted; one arm per run, form and pass template. Prints a line per arm and per run and pass the
/// separate median over the fused one.
std::vector<OccupancyArm> occupancy_pair(const CalDesign& d, const ExecuteForm& execute);

/// The preflight (the coordinator's keep-awake form): before the warm-up, kPreflightExecutions executions of this run
/// behind the filler, each giving its hand-over, empty and evaluate brackets; N3's judge_preflight passes it where at
/// least 95% of the evaluate brackets are within 20 us of their floor and the empty pairs' median is under 10 us.
/// Anything else refuses the sitting before its first point. sitting 125436's tight tape point of the evaluate pass.
inline constexpr const char* kPreflightRun = "tape.rows.sqrt edge.64x2-rows.K1";

struct AwakePreflight {
  graph::check::Preflight verdict;  // judge_preflight's; verdict "sample-count" where fewer answered
  std::vector<std::string> lines;   // a line per execution, then the verdict's: the sitting's notes
  std::string error;                // the run is not in the design, or an execution failed: no verdict
};
/// The preflight over `execute` (the GPU's executions behind the filler, or a test's).
AwakePreflight awake_preflight(const CalDesign& d, const ExecuteRun& execute);

/// The hand-over pairs of a sitting's executions, summarized: reported, never fitted.
std::string handover_line(std::vector<std::uint64_t> samples_ns);

struct CalPoint {
  Evaluator ev = Evaluator::Tape;
  Pass pass = Pass::Evaluate;
  Form form = Form::Fused;  // the separate form's points carry it in their shape too (separate_shape)
  std::string run;  // CalRun::name
  graph::check::SweepPoint point;
};

/// Every run's points over `passes` passes of the sweep (interleaved: each pass runs every run), each run's executions
/// shared by its templates' points. Prints a line per point.
/// `on_point`, where set, is told each point as it is measured (the sitting's artifact writer).
std::vector<CalPoint> measure_design(const gpu::Device& dev, const CalDesign& d, std::uint32_t passes,
                                     const ExecuteRun& execute, const std::function<void(const CalPoint&)>& on_point = {});
/// The same over both forms (the coordinator's both-forms sitting, 2026-12-16): in each pass, each run's executions
/// alternate fused and separate (fused first), every one counted, and each run gives each template a point per form.
/// A separate point's shape names its form (separate_shape) and its chunk_dispatches are the separate form's recorded
/// ones; fused points are exactly measure_design's. With `both` false, the fused form alone.
std::vector<CalPoint> measure_design_forms(const gpu::Device& dev, const CalDesign& d, std::uint32_t passes,
                                           const ExecuteForm& execute, bool both,
                                           const std::function<void(const CalPoint&)>& on_point = {});
/// A separate point's shape: the design token marked, "<ev>.<design>-separate.<surface>.<grid>.<pass>"; fused_shape
/// undoes it (and leaves a fused shape as it is).
std::string separate_shape(const std::string& shape);
std::string fused_shape(const std::string& shape);
/// Where the separate form's six artifacts go beside the fused six (which stay exactly as a fused-only sitting writes
/// them): a directory of its own, the same file names, so a reader given the sitting's directory reads the fused six
/// and one given this one reads the separate six as a sitting of its own.
inline constexpr char kSeparateArtifactDir[] = "separate";

/// The warm-up before the first judged point. The mini's sitting ran the first twelve points of pass 0 1.3 to 2.5x
/// slower than the same points of pass 1 (later points within about 1%): a cold device. So the sitting first repeats
/// its heaviest run (heaviest_run) until two successive rounds' medians agree within kWarmAgreement, at most
/// kWarmMaxRounds rounds, each round logged; reaching the bound without agreement is said by name and the sitting goes
/// on (a refit refuses a point whose two passes differ by more than 10%, N3's between-pass check).
inline constexpr double kWarmAgreement = 0.02;
inline constexpr std::uint32_t kWarmMaxRounds = 16;

struct WarmUp {
  std::vector<std::uint64_t> medians_ps;  // each round's
  bool steady = false;                    // two successive medians agreed within the tolerance
  std::string error;                      // a round that measured nothing, by name; the warm-up stops there
};

/// The stopping rule: calls `round` (1-based) until two successive medians agree within `agreement` of the smaller,
/// or `max_rounds` rounds were run, or a round reports no median (its error string set). Prints a line per round.
WarmUp warm_until_steady(const std::function<std::optional<std::uint64_t>(std::uint32_t round, std::string* error)>& round,
                         std::uint32_t max_rounds = kWarmMaxRounds, double agreement = kWarmAgreement);

/// The design's heaviest run: of Tape's rows runs (another evaluator's where the design holds no Tape set), the one the
/// table prices highest (CalRun::table_ps): Tape's epicycles 200 at its largest k, K = 8.
const CalRun* heaviest_run(const CalDesign& d);

/// warm_until_steady over the heaviest run's evaluate point: each round kTimingWarmups + kTimingRepeats executions
/// and their median (measure_point's).
WarmUp warm_device(const gpu::Device& dev, const CalDesign& d, const ExecuteRun& execute);

/// The sitting's six artifacts (calibrate_fit.h), in `dir`: each fit's spec at open, each point as it is measured, the
/// end at close. Every point is written, a refused or ineligible one included.
class CalArtifacts {
 public:
  /// `form`: the separate form's six declare kSeparateDispatches (D) and take only separate points.
  bool open(const std::string& dir, const std::string& run_id, std::optional<gpu::DeviceClass> cls, std::string* error,
            Form form = Form::Fused);
  bool add(const CalPoint& p, std::string* error);
  /// A `# note` line in every artifact (N3's writer: read back as notes, never fitted), such as the warm-up's rounds.
  bool note(const std::string& text, std::string* error);
  /// The end line, or with `refusal` the refused line after it (N3's version-2 record: no refit fits it).
  bool close(std::string* error, const std::optional<graph::check::ArtifactRefusal>& refusal = std::nullopt);
  /// After close: the fit's sweep verdict (version 3's typed record, N3's CalibrationArtifactWriter::verdict) in its
  /// artifact, covers=overcharge, the chain owed. An empty `failure` passes, and only a Calibrated row may pass.
  bool verdict(const std::string& fit_name, const graph::Cost& row, const std::string& failure, std::string* error);

 private:
  std::vector<std::pair<std::string, std::unique_ptr<graph::check::CalibrationArtifactWriter>>> writers_;
  Form form_ = Form::Fused;
};

/// The sitting's over-charge at a fit's tight points (the coordinator's covers=overcharge verdict, 2026-12-16; the CPU
/// plan-charge, consumer_test.cpp, on the fit's own row), on a trace device of the class, in `form`. Two halves:
///  - Form C (judged; the coordinator's ruling for the overlay, applied here 2026-12-17): it checks the production
///    lowering under the sweep's forcing. Each tight point (CostCalibration::charges, against `points`, the fit's points
///    in its order) has its run's frame lowered through the production lowering with its chunks forced as the sweep
///    forced them (the fixture row of one microsecond a unit, calibration_options, and the preset tuning dispatch_ns at
///    CalRun::dispatch_ns: the chunk's units in microseconds). The emitted chunks' count and extents are read from the
///    instance's pass sites; a partition other than the measured one (the point's chunk_columns' units) is printed as a
///    mismatch and fails the point, whatever its price. The emitted chunks are priced with the candidate row's PassCut
///    (the fit's terms as the pass's Coefficients, priced as the row: no swept ranges), at_fs summed exactly. A point
///    also fails where that charge is not the fit's own charge of it (TightCharge::envelope_fs) or exceeds its target
///    times the headroom, the rounding and 1 + kTightWithin (N3's bound, its band edge inclusive).
///  - The swept-range diagnostic (never judged): it checks the candidate's own cut decisions. Beside each tight point,
///    the partition production itself emits for that frame under the candidate row at the class's own bound (no
///    dispatch_ns tuning), each chunk's one-dispatch columns (PassCut::charged at 1, as the sweep's chunk_columns) per
///    term against the fit's swept ranges (CostCalibration::swept); per fit, `production_outside_swept` with each term's
///    largest excess over its maximum.
/// `failure` names the first failing point; "" where every tight point holds.
struct Overcharge {
  std::vector<std::string> lines;  // "calibrate-expr overcharge <fit> ..." and "calibrate-expr production <fit> ..."
  std::size_t judged = 0;
  std::string failure;
};
/// Test-only: the dispatch_ns the forced lowering takes for a run (none: CalRun::dispatch_ns, the sweep's own).
struct OverchargeForcing {
  std::function<std::uint64_t(const CalRun&)> dispatch_ns;
};
Overcharge overcharge_at_tight_points(gpu::DeviceClass cls, Evaluator ev, Pass p, const graph::check::CostCalibration& c,
                                      std::span<const graph::check::SweepPoint> points, Form form = Form::Fused,
                                      const OverchargeForcing& forcing = {});

/// The coordinator's evaluate condition (2026-12-16, with the evaluate fits judged on their merits): an evaluate fit's
/// fitted fixed term (before the headroom) within this of the sitting's hand-over median is a finding for the
/// coordinator, printed beside the two figures and never a refusal: a fixed term that close to the hand-over may be the
/// wake the filler exists to remove. 5 us: about the empty bracket B (4.4 to 4.5 us in sitting 125436), the bracket's
/// own floor.
inline constexpr std::uint64_t kHandoverFindingNs = 5'000;

/// The sitting's verdicts, once its six artifacts are closed (sealed, pending): the fits as the refit makes them
/// (refit_sitting before its verdict: the pooled between-pass verdict in each), and per fit (all six, each judged on its
/// merits) a sweep verdict of covers=overcharge, the chain owed: refused with its reason where the sitting is not a
/// measurement (`measured` false: "not measured", as N3's filter writes it), the fit is refused or not Calibrated, its
/// fixed term is accepted by no determining point, or the over-charge fails (a tight point not rebuilt, not charged,
/// or charged otherwise than the fit charges it included); passed otherwise, so the artifact reads ChainOwed. Each
/// evaluate fit's fixed term is printed beside `handover_median_ns` (kHandoverFindingNs). Then each artifact's state
/// (calibration_status). Returns the lines; `error` where an artifact does not refit or a verdict does not append.
/// `before_check`, a test's, changes a fit before it is judged (a charge made to differ from the lowered plan's).
struct SittingVerdicts {
  std::vector<std::string> lines;
  std::size_t passed = 0, refused = 0;
  std::string error;
};
SittingVerdicts record_verdicts(CalArtifacts& artifacts, const std::string& dir, gpu::DeviceClass cls, bool measured,
                                std::optional<double> handover_median_ns = std::nullopt,
                                const std::function<void(const std::string& fit, graph::check::CostCalibration&)>&
                                    before_check = {},
                                Form form = Form::Fused);

struct CalFit {
  Evaluator ev = Evaluator::Tape;
  Pass pass = Pass::Evaluate;
  std::vector<std::string> terms;
  graph::check::CostCalibration c;
  FixedDetermination fixed;  // what fixes its `fixed` term, and whether flags' is accepted (fixed_determination)
};

/// N3's calibrate_cost per evaluator and pass over `points`; prints each fit's lines, its row and its provenance, and
/// beside the fix-up and flags rows kNoOneDispatch (print_calibration_fit). Each fit's spec is calibration_spec's.
std::vector<CalFit> fit_design(const std::vector<CalPoint>& points, gpu::DeviceClass cls, const std::string& run_id);

}  // namespace palladion::render::exprnodes::test
