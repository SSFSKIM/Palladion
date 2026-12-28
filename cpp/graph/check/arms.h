// graph-check's arms (C12 N3, M3 part 1, on N2's M2 alone; the plan's "M3 — Fusion, reuse and insertion on the GPUs").
// Each arm runs its graphs through the harness and checks them with gtest assertions: the structure on every device
// (the trace device included), the bytes where the device runs kernels (Exec::kernels). Every integer kernel's bytes are
// checked against the CPU's values.
//
//   fusion     fused equals unfused bit for bit, per chain and seed, with the elided products in binary16 and 8-bit;
//              the control (the fused form with link 0's multiply operand one ulp off, over inputs chosen to straddle
//              link 0's binary16 or 8-bit rounding: exact.h) differs from the unfused chain on every executor, by
//              construction
//   insertion  package-style data texels (stage 1: R32Uint, and binary16 through the wrapper's roundHalf), frame
//              effects and a frame filter (stage 6), each a kPassNoAddress pass inserted into a graph that rendered
//              without it, each pushed its node's seed; the effects (one stochastic) separate and specialised, equal bits
//   identity   g.field's GPU and CPU members: equal bytes under every pick of the chooser, and the CPU's values
//   roots      the picture's bytes with and without the ids root and the cache root
//   entity     ids through a keep blur equal the input's; through a remap warp, the CPU's nearest fetch
//   hardware   recorded, failing nothing: the fused chains with the target's own 8-bit or binary16 pack and unpack in
//              place of roundUnorm8 / roundHalf, against the unfused chain ("equal", or the count and the first input);
//              binary16's hardware path is the device's own cast, which roundHalf (integer-built) no longer is
//   tuning     every registered tuning field's sweep, with the splits (a product, a band, a dispatch) and the cuts (1 to
//              4 lists on as many threads): equal bytes
//   runs       L8: chains of 2 to 4 regional stages (one or two filters, binary16 and binary32 products, a product
//              published in mid-run, a stage with CPU work) lowered by bands, against band_bytes 0 byte for byte: the
//              registered default, band heights giving at most 1, 2, 7 and 64 bands, one-row bands, bands shorter than
//              the chain's summed reach; on every device, each stage's passes on exactly the rows L8 gives each band
//              (the last band to the frame's end). Over register_runs' extension (runs_exec), like the shutter's
//   fit        g.fit's declared work swept across the device's limit to the picosecond (its hard ceiling, or the
//              member's own where it has none): the GPU member runs up to it where it is chosen, the CPU member past it
//              whichever is, no frame is refused at the dispatch limits after a check said it fits, and the bytes are
//              g.field's
// Every arm requires one picture of the picture's size from each of its runs before it compares anything.
// Part 2's arms, reuse and other frames, are in reuse_arms.h.
#pragma once
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "harness.h"
#include "recycle_cells.h"
#include "kinds.h"
#include "palladion/graph/check/dispatch_timing.h"

namespace palladion::graph::check {

/// The shutter arm extends the base registry and pipeline set, leaving the cold-cost snapshot unchanged.
/// Append its pictures after the base runs when the whole job runs under the oracle and poison.
void shutter_arm(const Exec& base, std::vector<std::vector<std::uint8_t>>* captures = nullptr);
void fusion_arm(const Exec& ex);
void insertion_arm(const Exec& ex);
void identity_arm(const Exec& ex);
/// Over register_fit's extension, warmed on `base`'s device.
void fit_arm(const Exec& base);
void roots_arm(const Exec& ex);
void entity_arm(const Exec& ex);
void tuning_arm(const Exec& ex);
/// The recorded hardware-rounding comparison: per form, a line (also printed). Fails only on a run that does not run.
std::string hardware_rounding_record(const Exec& ex);

/// L8's runs (run_arms.cpp): a chain of regional g.run.* stages over g.source, encoded.
struct RunStage {
  std::string kind;
  std::uint32_t radius = 0;  // g.run.filter's
};
struct RunChain {
  std::string name;
  std::vector<RunStage> stages;
  bool published = false;  // a stage's product is published (its unit runs the run's head)
};
const std::vector<RunChain>& run_chains();
/// The bytes one row of every stage's product takes (what instance.h's band height divides band_bytes by).
std::uint64_t run_row_bytes(const RunChain& ch, std::uint32_t width);
/// The summed vertical reach of every stage after the first.
std::uint32_t run_reach(const RunChain& ch);
Run run_of(const RunChain& ch, std::string name, std::uint32_t width, std::uint32_t height,
           std::vector<std::pair<std::string, std::uint64_t>> tuning);
/// The world extended by register_runs, its pipelines warmed over `base`'s (null pipelines, with `error`, when they
/// cannot be made): the runs stay out of the warmed class graph-cost salts and times, like the shutter's extension.
/// `texel_ps` as register_runs takes it: none for the declared table (g.run.filter's Calibrated row on apple_tile), an
/// explicit figure for the placeholder form on every class. `costs` Reference is the whole-extent oracle's fixture
/// (kinds.h, RunCosts), for reference_run alone.
Exec runs_exec(const Exec& base, std::string* error, std::optional<std::uint64_t> texel_ps = std::nullopt,
               RunCosts costs = RunCosts::Taps, std::optional<Cost> candidate = std::nullopt);
/// The whole-extent oracle, graph-check's standing oracle: `ch` at `width` x `height` with band_bytes 0 over
/// `reference` (runs_exec(..., RunCosts::Reference)), each dispatch bracketed on its own. On every class it fails unless
/// the instance lowered no run and no time cut (no cut arm is compared with a baseline itself cut), and it prints its
/// longest dispatch; unvalidated, it fails any dispatch above dispatch_ns's ceiling (kDispatchNsCeiling, 25 ms), and
/// validated it records the figure only. Its picture is the oracle the banded and cut lowerings are compared with.
Outcome reference_run(const Exec& reference, const RunChain& ch, std::uint32_t width, std::uint32_t height,
                      const std::string& name);
/// A banding of a chain: its tuning, the band height it forces and the bands that gives (0: the default's).
struct RunConfig {
  std::string name;
  std::vector<std::pair<std::string, std::uint64_t>> tuning;
  std::uint32_t rows = 0, bands = 0;
};
/// The registered default; the band heights giving at most 1, 2, 7 and 64 bands, each named by the count it gives;
/// one-row bands (with `one_row`); bands one row shorter than the chain's summed reach (where it is 2 or more).
std::vector<RunConfig> run_configs(const RunChain& ch, std::uint32_t width, std::uint32_t height, bool one_row);
/// The lagged schedule's structure in `o` (empty when it holds): the runs' stages are the chain's, in order (the
/// published chain's first two in its Producer unit's run, the rest in the frame's); each run's band height is
/// band_bytes over its own stages' row bytes; each stage has one full-width pass per band whose rows are not empty, on
/// exactly the rows L8 gives it (the last band to the frame's end), and none on an empty one; the forced band count;
/// the reaches past a band.
std::string run_structure(const Outcome& o, const RunChain& ch, const RunConfig& cfg, std::uint32_t width,
                          std::uint32_t height);
/// The oracle arm at each size, over runs_exec(base): every chain whole (reference_run), then under each of run_configs (one-row bands
/// at the first size, and for the first chain at every size), the structure on every device and the bytes where it
/// runs kernels; at a size some band height cuts into exactly 64 bands, a run of 64 bands. run_structure's band height is
/// the bytes rule clamped by the time rule (each stage's RunFigure::cut_rows), as the instance makes it.
/// Within it, per chain and size, the bound on one dispatch (runs_cut_arm): over a registry whose regional stages
/// declare a raised placeholder (20 ns a tap), at a dispatch_ns derived from the estimates (two rows of the chain's
/// costliest stage, and at least two whole non-regional passes, so g.source and g.encode stay whole; failing by name
/// above apple_tile's ceiling), the chain with band_bytes 0 (each regional stage a run of one node, cut by rows) and at
/// the default band_bytes (runs whose bands follow the time rule), each against the same oracle byte for byte, and every
/// stage's rectangles within its time rule and covering the raster. On apple_tile, at one nanosecond below one row of the
/// costliest stage (where that row is above a whole non-regional pass), the instance is refused as DispatchBound naming
/// a g.run.filter node, pass 0, its one-row estimate and the bound.
void runs_arm(const Exec& base, const std::vector<std::pair<std::uint32_t, std::uint32_t>>& sizes);
void runs_cut_arm(const Exec& ex, const Exec& heavy, const RunChain& ch, std::uint32_t w, std::uint32_t h,
                  const std::vector<std::uint8_t>* oracle, const std::string& oracle_name);
class KeepAwake;
/// The calibration job alone brackets just the filter and reports the submission controls separately.
struct ChainMeasurement {
  const KeepAwake* awake = nullptr;
  std::vector<std::uint64_t> handovers_ns;
  std::uint32_t max_commits = 0;
};
std::string chain_handover_line(const std::string& name, const ChainMeasurement& timing);

/// The envelope arm alone: production cuts, each stage bracketed once beside the empty pair. The
/// calibration job and the ordinary timestamps arm use the same execution and judgement.
RunJudgement judge_chain(const Exec& ex, const RunChain& ch, std::string name, std::uint32_t width,
                         std::uint32_t height, const RunJudgeOptions& options, ChainMeasurement* calibration = nullptr);
/// The timestamps against the estimates (case f, dispatch_timing.h): every run chain whole (band_bytes 0) at each size,
/// in two sets of executions, each executed kTimingWarmups + kTimingRepeats times and judged on medians. (b) the bound:
/// each dispatch bracketed on its own (Run::time_each_dispatch, its recorded dispatches counted), judged by
/// judge_dispatches against the bound in force, whatever its provenance. (a) the envelope: each stage's chunks as
/// production records them, bracketed once (`timed`, the stages alone through Run::bracket_only) beside the empty pair,
/// judged by judge_runs against their summed estimates less the bracket constant (the class's filter_bracket_ns where
/// calibrated), a provisional run above it printed. On a device that validates it records and judges nothing
/// (graph-check's cases all validate); unvalidated (graph-cost's timed row) it fails on either rule. It fails on any
/// bracket the device left unanswered, which would leave later dispatches uncompared. On a device that reports no
/// timestamps it reports a vacuous compare.
/// Where the timestamps arm runs: graph-check's cases (and the trace tests), where (a) gives a verdict; or graph-cost's
/// TimestampsAgainstEstimates, an unguarded job, where (a) is print-only by name (RunJudgeOptions::print_only) and (b)
/// keeps its verdict.
enum class TimingPlacement : std::uint8_t { GraphCheck, GraphCost };
void timestamps_arm(const Exec& base, const std::vector<std::pair<std::uint32_t, std::uint32_t>>& sizes,
                    TimingPlacement placement = TimingPlacement::GraphCheck);
/// The four-stage chains at the picture's size, whole and in 7 bands, over runs_exec(base): their pictures appended
/// to `captures` (job_captures, so the oracle and poison passes cover banding too).
void runs_captures(const Exec& base, std::vector<std::vector<std::uint8_t>>* captures);

/// The per-lifetime fill's extension (register_lifetime) over `base`'s world, warmed on its device.
Exec lifetime_exec(const Exec& base, std::string* error);
/// g.source -> g.lifetime -> g.lifetime -> g.encode (g.lifetime.false for both with `false_declaration`): two
/// declared staging slots of one descriptor in one unit, which reuse shares.
Run lifetime_run(bool false_declaration);
/// lifetime_run(false)'s picture appended to `captures` (job_captures: the poison pass compares it across two
/// per-lifetime fills, and against reuse off).
void lifetime_captures(const Exec& base, std::vector<std::vector<std::uint8_t>>* captures);
/// The cut-Write rule on real kernels (GraphCheck.Runs): g.source -> g.cutstage -> g.cutstage -> g.encode at the
/// picture's size, dispatch_ns 25 us cutting each stage into chunks. Under reuse its two staging slots are one, each
/// lifetime begins with a fill, and its bytes equal reuse off's under two per-lifetime fills.
void cut_write_arm(const Exec& base);
/// Chunks of different lengths (Count::prefix), on real kernels: g.source -> g.cutstage.uneven, twice, -> g.encode. Their
/// staging slot, which every chunk writes a part of, is the source's words whole: the picture's bytes are the uncut pass's
/// with reuse off, and with reuse on under two per-lifetime fills.
void uneven_arm(const Exec& base);
/// A component defined only where another says so, on real kernels: g.source, then two inks added to it, each leaving
/// the pixels of its empty tiles unwritten. The reader that tests the tile gives the CPU's words with reuse off and on,
/// with no per-lifetime fill and with each of two; the one that skips the test gives other bytes under one fill than
/// under the other.
void defined_arm(const Exec& base);
/// A table a pass writes as it is recorded (PassTemplate::table), on real kernels: 14 pictures summed by a pass cut into
/// chunks, each reading its range and the pictures from its own row. The sum is the CPU's with no per-lifetime fill and
/// with each of two; where the callback leaves a word of its row out, one fill gives other bytes than the other.
void table_arm(const Exec& base);
/// An instance of chosen products alone (InstanceContext::only), on real kernels: two stored products of a frame, one
/// made from the other, are made before the frame in one unit. The frame then reads them and has the bytes it has where
/// it makes everything itself.
void only_arm(const Exec& base);
/// An own slot a frame has none of (Sizes::absent), on real kernels: a node between two others of its kind that lacks
/// what they have gives the passes, slots and bytes of a member that never declared it, and the CPU's words, with reuse
/// off and on, with no per-lifetime fill and with each of two.
void absent_arm(const Exec& base);
/// A slot in which another's address lies (Fragment::holds), on real kernels: a list of colours, own scratch or an input,
/// that the last pass finds only through a table, after a slot of the same size began. The picture is the CPU's with reuse
/// off and on, with no per-lifetime fill and with each of two. Without the declaration it isn't, where the memory is taken: that
/// of own scratch, and, on a device that `fills` the lives (gpu::DeviceOptions::fillLives), that of an input too.
void holds_arm(const Exec& base, bool fills = false);

/// The recycle arm (recycle_arm.cpp): the world extended by register_recycle, its views' main products declared
/// recyclable with `declare`, its folds reading and stating `reads`, warmed on `base`'s device.
/// With `shared`, the views' products are of a shared kind, which the resolver answers for.
Exec recycle_exec(const Exec& base, bool declare, std::string* error, RecycleReads reads = RecycleReads::Whole,
                  bool shared = false);
/// Called in each judged segment's onSegment hook before the judge, with the attempt (0 the first instance, each retry
/// the next): where the trace device's test writes the report a view's kernel writes on a GPU (the trace device runs no
/// kernel). Unset on a GPU.
using RecycleHook = std::function<void(const Instance&, std::uint32_t unit, std::uint32_t segment, gpu::Recording&,
                                       std::uint32_t attempt)>;
/// One cell's frame at 64x64 run to completion through every retry its overflows ask for (at most four attempts): each
/// unit's segments submitted one at a time, each judged in its hook, an overflow rejecting it and ending the unit's
/// submissions; then retry, on the frames the cut units continue.
struct Recycled {
  std::string error;
  std::vector<std::uint8_t> picture;                  // the output root's bytes, from the last attempt
  std::vector<Recycling> recycling;                   // per attempt: the frame unit's
  std::vector<std::optional<std::uint32_t>> cutoffs;  // per attempt: the frame unit's cutoff
  std::vector<std::uint32_t> joined;                  // per attempt: the frame unit's runs of two or more stages
  std::vector<std::vector<NeededInput>> needed;       // per attempt: the frame unit's
  std::vector<std::uint32_t> units, segments;         // per attempt: the instance's units, the frame unit's segments
  std::vector<std::uint32_t> hosted;                  // per attempt: the products the frame unit hosts
  std::vector<std::uint32_t> fills;                   // per attempt: the frame unit's per-lifetime fills
  std::vector<std::uint32_t> view_fills;              // per attempt: of those, the ones of a view's product
};
/// `before_retry`, when given, may change an attempt's outcomes before retry() reads them: a test's seam (one that drops
/// the verdicts' demands retries on a store that did not grow).
Recycled recycle_run(const Exec& ex, const recycle::Cell& cell, int overflow, const RecycleHook& hook = {},
                     const std::function<void(std::vector<UnitOutcome>&)>& before_retry = {});
/// Every gpu_subset() and batch_cells() cell of the device's class (recycle_cells.h), its overflow at the view of its step, run recycled (declared) and staged (not): each attempt of the recycled
/// run recycles every view in one group that holds the cell's batch at a time, declining nothing (but a cell whose fold
/// reads every view in one pass, which is recycled for a grant alone, and nothing is stated here);
/// a banded cell joins the two regional posts into a run and a whole one joins no stages;
/// the staged run recycles none; an overflow cell is retried once; and, where the device runs kernels (Exec::kernels),
/// the two pictures are equal, byte for byte, and a batch cell's equals the same cell's folded a view a pass. With
/// `force_off` the recycled run's world declares nothing: the arm's negative control, which must fail.
void recycle_arm(const Exec& base, const RecycleHook& hook = {}, bool force_off = false);
/// The same cells with every view a shared product the frame's unit hosts (Resolution::own_unit), against the views kept
/// and staged: one unit of one segment in each attempt, an overflow at either end rejecting every view and retried once,
/// and, where the device runs kernels, equal pictures.
void hosted_arm(const Exec& base, const RecycleHook& hook = {});
/// What is needed of a view (Executable::input_region, RecordContext::needed), over every gpu_subset() and
/// batch_cells() cell of the class:
/// views that write nothing outside what they are granted, under a fold that reads a rectangle of each. Its honest
/// form, which states what it reads, gives the bytes of the same fold stating nothing (every view whole), with the
/// per-lifetime fill off and under two fills, and those of a batch cell are the same cell's folded a view a pass. Its lying form states less than it reads: under each fill the picture is
/// wrong at every pixel it read and did not state, and at no other. Nothing is asked of the lying form with no fill,
/// whose unwritten texels are undefined. Where the device runs no kernel, the grants and the fills alone are checked.
void needed_arm(const Exec& base, const RecycleHook& hook = {});

/// Every run over the base snapshot, in arm order. The shutter runs use a separate extension (shutter_arm).
/// The hardware-rounding record's runs are not among them (recorded, failing nothing).
std::vector<Run> acceptance_runs();
/// What the acceptance runs leave undispatched of the warmed class, each once (seed 1): each hardware-rounding kind
/// (its chain as one node of the kind; the pointwise kinds alone are acceptance runs now). graph-cost runs them beside
/// the acceptance runs so every pipeline of the class is dispatched.
std::vector<Run> coverage_runs();
/// Each of the nine pointwise kinds alone over g.source (seed 1; runs "coverage.<kind>", among the acceptance runs)
/// against the CPU's model (exact.h's chain_texel, the forms' integer rounding step for step), word for word, each a
/// required assertion on `executor`: a run that fails, captures no picture or does not dispatch its kind fails by
/// name, never skips; a difference names the executor, the run and the first differing word. Before it no run
/// compared a chain's or a pointwise kind's words with the model (the fusion arm holds fused equal to unfused), and
/// none dispatched g.lerp.u8 or g.over.h16. Per run, by name: whether its words equal the model's (with ex.kernels;
/// without, every run is false and nothing is compared). With `required` false nothing is asserted or printed: a
/// read of the same comparison for another case's lines (graph-cost's validated salted case).
std::map<std::string, bool> pointwise_against_model(const Exec& ex, const std::string& executor,
                                                    bool required = true);
/// The captures of every acceptance run in order, each run's in its root order; a run that failed or captured anything
/// but one picture of the picture's size adds a test failure.
std::vector<std::vector<std::uint8_t>> job_captures(const Exec& ex);

}  // namespace palladion::graph::check
