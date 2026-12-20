// Independent, one-exposure broad motion control. Row-local headers,
// global y coordinates. No pose retained across calls to roll().
#pragma once
#include "motion.h"
#include <functional>

namespace palladion::pq::motion {
using Roles=std::array<uint8_t,steps>;
enum class BandProof { Exact, Terminal, Adjacent, ExactWords, Wide };
struct Band {
  uint32_t y; // FIRST pixel row is 4*y
  std::array<Stream,steps> streams;
  std::span<const Roles> first; // [4x4 column][step] -> earliest proved representative
  // Wide replaces first: [step][64-pixel column], one bit per cell.
  // Set means replay, clear means carry the immediate predecessor.
  std::array<std::span<const uint16_t>,steps> needed;
};

struct BandCost {
  bool accepted=false, common_paints=false;
  size_t representatives=0, segments=0, command_words=0, coverage_words=0;
  size_t active=0, culled=0, points=0, event_words=0, bitmap_words=0;
  size_t sweeps=0, pieces=0, entries=0;
  size_t probes=0, classes=0, empty=0, solid=0, equal=0, suffix=0;
  size_t command_reads=0, head_writes=0, paint_bytes=0, coverage_bytes=0;
  size_t head_reads=0, data_offsets=0, class_reads=0, rejected=0, repeats=0;
  size_t token_reads=0, token_writes=0;
  size_t requested_coverage=0, previous_headers=0, role_reads=0;
  size_t head_clears=0, role_bytes=0, mask_bytes=0;
  size_t peak_bytes=0, geometry_peak=0, geometry_total=0, row_peak=0;
  // Discovery inputs + named array traffic. Excludes the common row
  // producer, caller's own map read and register temporaries.
  size_t proof_bytes() const {
    if (!accepted) return 0;
    return 4*(head_clears+head_reads+head_writes+command_reads+class_reads+data_offsets+
              previous_headers+token_reads+token_writes)+paint_bytes+coverage_bytes+
              role_bytes+role_reads+mask_bytes;
  }
};
std::ostream& operator<<(std::ostream&,const BandCost&);

// Consume in ascending y, immediately. Stream words (including all 30
// headers) and the map expire at callback return. The frame must own
// valid immutable path data throughout. Unsupported layouts decline
// before the first callback. On exception, discard the submission.
BandCost roll(const Frame&,render::tier0::ThreadPool&,
              const std::function<void(const Band&)>&,BandProof=BandProof::Exact);
} // namespace palladion::pq::motion
