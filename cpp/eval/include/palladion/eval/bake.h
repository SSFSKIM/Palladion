// Stateful bakes (root I3; C1 FD3 step 7, FD6): every stateful domain is baked at
// build into a BakedTrackData resource sampled by domain-local time, so any frame
// stays a pure function of the package and its time. The first domain is the Spring
// clip.
//
// A Spring starts at rest from the current value (its resolved predecessor's end
// value, or the property's base value at the spring's start) and follows its target,
// componentwise: m x'' = k (target(t) - x) - c x'. The target is a constant or an
// expression of absolute time, read through its Time leaf. The bake integrates with
// classic RK4 over the clip's solved span, sampled every 1/240 s of domain-local time
// from 0 to the first sample at or after the span's end, values and derivatives per
// second for cubic Hermite interpolation. Each sample step is split into the fewest
// power-of-two substeps n <= 256 with (h / n) * max(sqrt(k/m), c/m) <= 1, h = 1/240 s;
// a spring that needs more is refused (PACKAGE_INVALID), and so is a bake with a
// value or a derivative that is not finite.
//
// A clip's end value, which the next clip's from_current() reads, is the value at its
// end: a Tween's from + (to - from) * rate(1), with `to` and `from` at the end's
// absolute time; an ExprClip's value at its clip-local length; a ProgressClip's value
// at progress 1 from its current value (C3 AD7); a Spring's sample at its length. Springs
// on different tracks are independent and bake in parallel; the bytes do not depend on
// the thread count. A StepClip's samples (C3 AD13) are another stage's; sample_step reads
// them for playback.
#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "palladion/eval/expr_graph.h"
#include "palladion/eval/tracks.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

struct Bake {
  std::uint32_t track = 0, clip = 0;
  std::vector<std::uint8_t> data;  // a BakedTrackData FlatBuffer
};

/// Sorted by (track, clip). `threads` 0 uses the hardware's concurrency.
std::optional<std::vector<Bake>> bake_stateful(const schema::ScenePackage& package, const PackageResources& resources,
                                               std::span<const schema::SolvedInterval> solved,
                                               std::span<const Predecessor> predecessors, unsigned threads,
                                               ir::Diagnostics& diagnostics);

/// A baked domain's value at domain-local time `local` (Flicks), by cubic Hermite
/// interpolation between the samples around it; clamped to the samples' span. For a bake
/// with derivatives (a Spring's).
void sample_baked(const schema::BakedTrackData& data, std::int64_t local, std::span<double> out);

/// A StepClip's value (C3 AD13) from its samples, one per frame `data.step()` Flicks apart
/// and no derivatives, at clip-local `local` (Flicks), by integers first: local clamped to
/// the samples' span, i = local / step and r = local - i * step. Sample i, copied, when r
/// is 0 (so sample N, copied, at the clip's length and after), when `property` is
/// discrete (PropertyInfo::discrete: held for the whole frame), or when `hold` is set (the
/// clip's sample_mode is Hold: every property it writes read as a discrete one; step_copies).
/// Otherwise samples i and i + 1 mixed as a tween mixes them (tween_value) at u = r / step:
/// componentwise linear, a Rotation by the shorter arc.
void sample_step(const schema::BakedTrackData& data, schema::PropertyId property, std::int64_t local,
                 std::span<double> out, bool hold = false);
/// The same over samples held anywhere (`values`, `dims` per sample, `step` Flicks apart): the
/// one rule playback and the step stage's reads of the samples it has written share
/// (step_bake.h).
void sample_step(std::span<const double> values, std::uint32_t dims, std::int64_t step, schema::PropertyId property,
                 std::int64_t local, std::span<double> out, bool hold = false);
/// Whether a StepClip of `property` copies sample i over all of frame i, never mixing it with
/// sample i + 1 (the redraw floor's item 11): its sample_mode is Hold, or the property is discrete.
bool step_copies(const schema::StepClip& clip, schema::PropertyId property);

}  // namespace palladion::eval
