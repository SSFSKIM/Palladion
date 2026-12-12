// graph-check's arms (C12 N3, M3 part 1, on N2's M2 alone; the plan's "M3 — Fusion, reuse and insertion on the GPUs").
// Each arm runs its graphs through the harness and checks them with gtest assertions: the structure on every device
// (the trace device included), the bytes where the device runs kernels (Exec::kernels). Every integer kernel's bytes are
// checked against the CPU's values.
//
//   fusion     fused equals unfused bit for bit, per chain and seed, with the elided products in binary16 and 8-bit;
//              the control (the fused form with the last multiply operand one ulp off: exact.h) differs from the
//              unfused chain on every executor, by construction
//   insertion  a package-style data texel (stage 1), frame effect and frame filter (stage 6), each a kPassNoAddress
//              pass inserted into a graph that rendered without it; the effect separate and specialised, equal bits
//   identity   g.field's GPU and CPU members: equal bytes under every pick of the chooser, and the CPU's values
//   roots      the picture's bytes with and without the ids root and the cache root
//   entity     ids through a keep blur equal the input's; through a remap warp, the CPU's nearest fetch
//   hardware   recorded, failing nothing: the fused chains with the target's own 8-bit or binary16 pack and unpack in
//              place of roundUnorm8 / roundHalf, against the unfused chain ("equal", or the count and the first input);
//              binary16's hardware path is the device's own cast, which roundHalf (integer-built) no longer is
//   tuning     every registered tuning field's sweep, with the splits (a product, a band, a dispatch) and the cuts (1 to
//              4 lists on as many threads): equal bytes
// Not here (they need N2's M3, part 2): reuse, the four-way comparison across a shared product, other frames.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "harness.h"

namespace palladion::graph::check {

void fusion_arm(const Exec& ex);
void insertion_arm(const Exec& ex);
void identity_arm(const Exec& ex);
void roots_arm(const Exec& ex);
void entity_arm(const Exec& ex);
void tuning_arm(const Exec& ex);
/// The recorded hardware-rounding comparison: per form, a line (also printed). Fails only on a run that does not run.
std::string hardware_rounding_record(const Exec& ex);

/// Every run of every arm (the tuning sweep at its extremes only), for the oracle and poison passes over the whole job.
std::vector<Run> job_runs();
/// The captures of every run of the job in order, each run's in its root order; a failed run adds a test failure.
std::vector<std::vector<std::uint8_t>> job_captures(const Exec& ex);

}  // namespace palladion::graph::check
