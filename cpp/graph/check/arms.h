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
// Every arm requires one picture of the picture's size from each of its runs before it compares anything.
// Not here (they need N2's M3, part 2): reuse, the four-way comparison across a shared product, other frames.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "harness.h"

namespace palladion::graph::check {

/// The shutter arm extends the base registry and pipeline set, leaving the cold-cost snapshot unchanged.
/// Append its pictures after the base runs when the whole job runs under the oracle and poison.
void shutter_arm(const Exec& base, std::vector<std::vector<std::uint8_t>>* captures = nullptr);
void fusion_arm(const Exec& ex);
void insertion_arm(const Exec& ex);
void identity_arm(const Exec& ex);
void roots_arm(const Exec& ex);
void entity_arm(const Exec& ex);
void tuning_arm(const Exec& ex);
/// The recorded hardware-rounding comparison: per form, a line (also printed). Fails only on a run that does not run.
std::string hardware_rounding_record(const Exec& ex);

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
