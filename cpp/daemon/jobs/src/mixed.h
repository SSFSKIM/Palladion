// Frames made of two pictures, a film's passage from one shot to the next (jobs.fbs's MixedFrame): what the chunk jobs and
// the picture jobs share of them.
#pragma once
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <utility>

#include "palladion/ir/hash.h"
#include "render_job.h"

namespace palladion::render::source {
struct Mix;
}
namespace palladion::daemon::jobs::detail {

// A request's list of them.
inline std::span<const W::MixedFrame> frames_in(const flatbuffers::Vector<const W::MixedFrame*>& v) {
  return {reinterpret_cast<const W::MixedFrame*>(v.Data()), v.size()};
}

// Each is a JobError where it is not one: a package that the request does not name, a frame past its package's
// `frames` (none given: not looked at), a weight that is not above 0 and at most 1. `what` opens the message.
void check_mixed(const std::string& what, std::span<const W::MixedFrame>, std::uint32_t packages, std::span<const std::int64_t> frames = {});

// From which of a package's frames to which `mixed` show it: a passage shows one run of a shot's. {0, 0} for none.
std::pair<std::int64_t, std::int64_t> frames_shown(std::uint32_t package, std::span<const W::MixedFrame> mixed);

// What such a frame shows, as Shown::key is what one picture shows: by the formula of the mix, both pictures' keys, or the
// one's and the colour, and the weight. `second` is not read for a colour.
ir::Hash mixed_key(const W::MixedFrame&, const ir::Hash& first, const ir::Hash& second);

// One as the loop's source has it (render/source/film.h): a position whose graph has the mix at its root and the pictures
// under it. `shot`: of its shots, whose pictures one of the packages' are; asked for a picture that shows.
render::source::Mix mix_of(const W::MixedFrame&, const std::function<std::uint32_t(std::uint32_t package)>& shot);

}  // namespace palladion::daemon::jobs::detail
