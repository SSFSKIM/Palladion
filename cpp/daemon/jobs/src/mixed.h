// Frames made of two pictures, a film's passage from one shot to the next (jobs.fbs's MixedFrame): what the chunk jobs and
// the picture jobs share of them.
#pragma once
#include <cstdint>
#include <span>
#include <string>

#include "palladion/ir/hash.h"
#include "render_job.h"

namespace palladion::daemon::jobs::detail {

// A request's list of them.
inline std::span<const W::MixedFrame> frames_in(const flatbuffers::Vector<const W::MixedFrame*>& v) {
  return {reinterpret_cast<const W::MixedFrame*>(v.Data()), v.size()};
}

// Each is a JobError where it is not one: a package that the request does not name, a frame past its package's
// `frames` (none given: not looked at), a weight that is not above 0 and at most 1. `what` opens the message.
void check_mixed(const std::string& what, std::span<const W::MixedFrame>, std::uint32_t packages, std::span<const std::int64_t> frames = {});

// What such a frame shows, as Shown::key is what one picture shows: by the formula of the mix, both pictures' keys, or the
// one's and the colour, and the weight. `second` is not read for a colour.
ir::Hash mixed_key(const W::MixedFrame&, const ir::Hash& first, const ir::Hash& second);

// Whether the frame loop draws them: LoopRefusal, opening with `job`, where it does not. Every job asks here before it
// draws anything. This is where their drawing goes: one MixedFrame is one position of the loop, whose graph has the mix
// at its root and the two pictures under it (chunks_loop.cpp's film_of has ChunkFile::mixed; jobs.cpp's frame and sheet
// have the request's own).
void require_mixing(const std::string& job);

}  // namespace palladion::daemon::jobs::detail
