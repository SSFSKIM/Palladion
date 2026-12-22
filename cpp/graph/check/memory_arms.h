// graph-cost's memory arms (C12 N3; the coordinator's experiment on what the kernel lines' re-read buffers hide): how
// a pass's bytes cost when nothing is re-read, when a chain cycles two or three scratch products, and when a frame is
// taken through a chain in strips. Measurement only: nothing of the plan's lowering or the instance's memory handling
// changes for it.
//
//   first touch  20 dispatches of g.mad.h16 (csMad_h16, RGBA32F read, RGBA16F written), each with its own input and
//                output, every input written before the first timestamp, beside today's same-buffer form
//   chain        20 passes, pass k reading pass k-1's product and writing into memory reused from pass k-2 (two
//                products cycled) or k-3 (three), against a new product per pass; products of binary16 or binary32 per
//                channel (g.mad.h16 or g.mad.f32); the last pass writes a product outside the cycle. One line puts the
//                package frame filter (a neighbourhood: the max over a radius) at pass 10
//   bands        the chain with the filter, cycled over two, at 1440p and 4K: the whole frame against strips, each strip
//                taken through every pass before the next starts. The passes before the filter cover the strip's rows
//                and the halo the filter reads (its radius, above and below, clipped to the frame), the filter and the
//                passes after it the strip's rows; the filter clamps at the frame's true edges (its pushed `size` is
//                the frame's extent), never at a strip's.
//
// Why the frame filter and not g.blur (csBlur): csBlur takes no region (it covers its whole extent and clamps at
// extent - 1), so a strip would need strip-sized textures, which the pointwise kernels cannot feed (they read and write
// the same coordinates). The frame filter takes a region (origin and extent) and clamps at the product's whole extent.
//
// Memory is apart by construction: every product is a slot of its own in one pass graph, none transient, and the layer
// never puts two slots of a graph in the same memory (gpu.h, "Budget, admission and growth"): each slot of a recording
// is bound to memory of its own when the recording is made and held until the recording is done
// (cpp/gpu/src/core.cpp). So a "new" or "distinct" product is physically distinct, and only a cycled one is reused.
//
// Every plan's steps are interpreted twice: as passes of a graph on a device (`run`), and on the CPU (`model`), whose
// schedule tests hold banded equal to whole and cycled equal to new before any GPU runs them.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "palladion/gpu/gpu.h"
#include "take.h"

namespace palladion::graph::check::memory {

enum class Op : std::uint8_t { Source, Mad, Filter };
enum class Width : std::uint8_t { H16, F32 };

constexpr std::uint32_t kPasses = 20;   // a chain's passes, and the first-touch arm's dispatches (cost.cpp's kReps)
constexpr std::uint32_t kFilterAt = 10;  // the pass of the chain the frame filter takes, where a chain has it
constexpr std::uint32_t kRadius = 2;     // the frame filter's radius: the halo, in texels (rows)
constexpr std::uint32_t kRounds = 7;     // rounds per form; each figure is the median

/// One pass: its kernel, the products it reads (none for Source) and writes, and the rows it writes, the whole width.
struct Step {
  Op op = Op::Mad;
  std::uint32_t in = 0, out = 0;
  std::uint32_t y0 = 0, rows = 0;
  friend bool operator==(const Step&, const Step&) = default;
};

struct Plan {
  std::string arm, form;
  std::uint32_t w = 0, h = 0;
  Width width = Width::H16;
  std::array<float, 8> mad{};          // g.mad's gain and bias (p0, p1), the same for every Mad step
  std::vector<gpu::Format> products;   // each a whole-frame texture slot of its own
  std::vector<Step> before;            // recorded before the first timestamp
  std::vector<Step> timed;             // between the two timestamps
  std::vector<std::uint32_t> outputs;  // products read back after the second timestamp, in order
  std::uint32_t passes = kPasses;      // what the time between the timestamps is divided by
  std::uint32_t strips = 1, strip_rows = 0, halo = 0;
  std::uint64_t strip_set = 0;         // bands: the most bytes one strip touches (each product's rows, its halo in)
  std::uint64_t budget = 0;            // bands: what that working set was sized within
  double bytes = 0;                    // the timed steps' bytes read plus written, each texel a step touches once
};

std::uint32_t texel_bytes(gpu::Format);

/// The bytes a step reads plus writes: each texel of its rows once, and for the filter the rows its radius reaches
/// above and below, clipped to the frame.
double step_bytes(const Plan&, const Step&);

Plan first_touch(std::uint32_t w, std::uint32_t h, bool distinct);
/// `cycled` 2 or 3: the products cycled; 0: a new product per pass.
Plan chain(std::uint32_t w, std::uint32_t h, Width, std::uint32_t cycled, bool filter);
/// The chain with the filter, cycled over two, in strips of a working set of at most `strip_bytes` (the strip's rows
/// and its halo, across the products a strip touches); 0: the whole frame (the chain itself, named "whole frame").
Plan bands(std::uint32_t w, std::uint32_t h, Width, std::uint64_t strip_bytes);
/// A strip's working set: a quarter of the bytes one 1920x1080 g.mad.h16 dispatch reads and writes (the 1080p size
/// the kernels' lines show), divided by `scale` (the CPU's runs take sizes divided by it: about as many strips).
std::uint64_t strip_budget(std::uint32_t scale = 1);

/// One line of the job: the forms it compares, each a plan over the same work.
struct Line {
  std::string arm;
  std::vector<Plan> forms;
};
/// The arms' lines in their order: first touch at 720p and 1080p; the chain at 720p, 1080p and 1440p, binary16 and
/// binary32, then once with the filter (1080p, binary16); the bands at 1440p and 4K, binary16 and binary32. Every size
/// divided by `scale` (1 on a GPU; the CPU's runs take smaller sizes).
std::vector<Line> lines(std::uint32_t scale = 1);
std::vector<Line> lines_of(const std::string& arm, std::uint32_t scale = 1);

/// The plan as a pass graph: a slot per product, the readback slots last (their indices in `readbacks`, one per output).
gpu::PassGraph graph_of(const Plan&, std::vector<std::uint32_t>* readbacks);

/// The kernels the plans run, from the shipped modules (never graph-cost's salted copy).
struct Kernels {
  std::vector<std::shared_ptr<gpu::Pipeline>> made;
  gpu::Pipeline *source = nullptr, *mad_h16 = nullptr, *mad_f32 = nullptr, *filter = nullptr;
  std::array<std::uint32_t, 2> source_t{}, mad_h16_t{}, mad_f32_t{}, filter_t{};
  std::string error;  // empty when every pipeline was made
};
Kernels kernels(gpu::Device&);

struct Ran {
  double ns = -1;  // between the timestamps, per pass (plan.passes); -1 without timestamps
  std::vector<std::vector<std::uint8_t>> outputs;
  std::uint64_t digest = 0;  // the form's: FNV-1a over its first output's bytes (form_digest)
  std::string error;
  /// Its bracket refused by the shared validator (take.h, readBracket: a stamp missing or pending, the pair reversed or
  /// zero-length), by name; `ns` is then left at -1.
  std::string interval_error;
  std::uint64_t waits = 0;  // the rounds its admission and record waited for room: a timed sample that waited fails (take.h)
};
/// A timed take of a form's run (take.h, memory_cost): the run, or why it is no sample: its own error, its bracket
/// refused (by the validator's name), no timestamps (no positive interval), or, given the first round's `digest`, other
/// bytes than that round wrote. `what` names it.
inline Measured<Ran> judged(Ran r, const std::string& what, std::optional<std::uint64_t> digest) {
  if (!r.error.empty()) return Measured<Ran>::failed(what + ": " + r.error);
  if (!r.interval_error.empty()) return Measured<Ran>::failed(what + ": " + r.interval_error);
  if (!(r.ns > 0)) return Measured<Ran>::failed(what + ": no timestamps (no positive interval between them)");
  if (digest && r.digest != *digest) return Measured<Ran>::failed(what + ": a round wrote other bytes than the first");
  return Measured<Ran>::ok(std::move(r));
}
std::uint64_t digest_of(const std::vector<std::uint8_t>&);
/// A form's digest: its first output's. `why` names the first later output that differs from the first (the
/// first-touch arm's distinct form writes one output per dispatch, each the same-buffer form's one), empty when all
/// agree or there is none.
std::uint64_t form_digest(const std::vector<std::vector<std::uint8_t>>& outputs, std::string* why);
/// Records the plan once on `d`, submits it, waits (calling `complete` after the submission, for the trace device),
/// and reads the outputs back.
Ran run(gpu::Device& d, const Kernels&, const Plan&, const std::function<void()>& complete = {});

/// The plan on the CPU: the outputs' texels, from the same steps (the source a hash of the coordinates, binary16
/// products rounded to binary16), every product's texels poisoned until a step writes them.
std::vector<std::vector<std::array<float, 4>>> model(const Plan&);

/// A line's text after "graph-cost <executor> memory, ": the forms with their figures (`ns` one per form, or empty for
/// none: the CPU's run prints the lines with no time), the bytes, the strips and halo, and how memory was kept apart.
std::string line_text(const Line&, const std::vector<double>& ns, const std::vector<std::uint64_t>& digests);

}  // namespace palladion::graph::check::memory
