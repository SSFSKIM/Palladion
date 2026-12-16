// The overlay node's prepared state for one frame (C12 N4's 2D nodes, D3): the shared frame
// context's overlay producer slot (regions::Producers::overlay). The loop's factory makes it with
// the context (FrameData::make); the node fills it from its `sizes`, once per section per context,
// on the executing worker, and reads it in its CPU work and record.
//
// One entry per distinct overlay section of the description, keyed by the section's hash and built
// from the FIRST overlay step with that hash (entities enter no hash: the strips for hash H carry
// the entities of the first step with hash H, and the composite reads ids from element 0 only, so
// the opening ids are always the opening step's). An entry is built once: owned, immutable strips
// (never spans into a builder's reusable scratch), or a failure kept by name, never a partial
// result. The builder is the executing worker's (regions::WorkerLease); with no lease a builder made
// for that call builds it, which is correct, slower and counted (`fresh_builders`).
#pragma once
#include <atomic>
#include <functional>
#include <cstdint>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <vector>

#include "palladion/ir/hash.h"
#include "palladion/render/overlay2d/cost.h"
#include "palladion/render/tier0/strips.h"
#include "palladion/scene/description.h"

namespace palladion::render::regions {
class FrameContext;
}

namespace palladion::render::overlay2d {

class PathCache;

/// Tier 0's step uniforms (tier0_resolve_common.slang's Uniforms, gpu_resolve.cpp's StepUniforms): 64 bytes, inline in
/// the node's pushed block.
struct StepUniforms {
  std::uint32_t tiles_x = 0, wide_w = 0, width = 0, height = 0;
  std::uint32_t tile_base = 0, cmd_base = 0, data_base = 0, paint_base = 0;
  std::uint32_t simple_base = 0, simple_n = 0, complex_base = 0, complex_n = 0;
  std::uint32_t sample_bits = 0, out_base = 0, pad0 = 0, pad1 = 0;
  bool operator==(const StepUniforms&) const = default;
};
static_assert(sizeof(StepUniforms) == 64);

/// One section, built.
struct Section {
  std::uint32_t step = 0;  // the first described overlay step with this hash
  tier0::StripBuffer strips;
  StepUniforms uniforms;   // today's bases for one step: tiles, commands, data, simple, complex in the words
  std::uint64_t words = 0;   // the words stream's words (tiles + commands + data + simple + complex)
  std::uint64_t paints = 0;  // the paints stream's records
  Work work;                 // the cut's counts (D21)
  std::string error;         // non-empty: the build failed (today's message); nothing else is set
  bool fresh_builder = false;  // built with a builder made for the call (no lease; D3's count)
  std::uint64_t path_parses = 0;  // PathData resources parsed for it (D4's count)
};

/// The words and paints exactly as the CPU work writes them into the two stream regions, in today's
/// order (gpu_resolve.cpp's record for one step). `words` holds Section::words, `paints` Section::paints records.
void pack(const Section& s, std::span<std::uint32_t> words, std::span<tier0::Paint> paints);

/// Plain test-visible counts, named as regions::ProducerCounts names them, summed over the built sections when read (nothing is counted on the build's path beyond
/// the section's own two fields).
struct Counters {
  std::uint64_t strip_builds = 0;    // sections built (a failure included)
  std::uint64_t fresh_builders = 0;  // of them, built with a builder made for the call (no lease)
  std::uint64_t path_parses = 0;     // PathData resources parsed for them
};

struct FrameData {
  /// The loop's factory's call: one empty entry per distinct overlay section of `d`, built at wide-tile width
  /// `wide_w` (8, 16, 32 or 64; D11 chooses it per frame, and M1 runs at today's 64). The width changes the strips and
  /// never Y5.
  static std::shared_ptr<const FrameData> make(const scene::FrameDescription& d, int wide_w = 64);

  /// The section whose hash is `step` (the node's parameter), built on first call on this thread for `ctx` (its
  /// description, settings and resources) at `frame_size` (the node's parameter): every later call, on any thread,
  /// returns the same entry. Null when the frame has no such section.
  const Section* build(const ir::Hash& step, const scene::Vec2& frame_size, const regions::FrameContext& ctx) const;
  /// The section, if it is built; null otherwise. Never builds (a record or CPU work reads, and fills nothing).
  const Section* find(const ir::Hash& step) const;
  /// A test's seam: the section whose hash is `step` built from `strips` as given, in place of the builder's, through
  /// build()'s own checks and finishing (a malformed partition is the section's failure by name). False when the frame
  /// has no such section or it is already built; a later build() returns this entry.
  bool build_from(const ir::Hash& step, tier0::StripBuffer strips) const;

  std::size_t sections() const { return slots_.size(); }
  Counters counters() const;

  int wide_w() const { return wide_w_; }

 private:
  int wide_w_ = 64;
  struct Slot {
    ir::Hash hash;
    std::uint32_t step = 0;
    mutable std::once_flag once;
    mutable std::atomic<bool> ready{false};
    mutable std::uint64_t builds = 0;  // entries into the build body (strip_builds' count); written only inside it
    mutable Section section;
  };
  std::vector<std::unique_ptr<Slot>> slots_;
  Slot* slot(const ir::Hash& step) const;
  // The entry's one build: `strips` fills the section's strips, then the partition is checked and the rest derived.
  static void fill(Slot& slot, const std::function<void(Section&, PathCache&)>& strips);
};

}  // namespace palladion::render::overlay2d
