// A PNG writer with no dependency (stored deflate blocks): review artifacts only, whose pixels
// matter and whose size does not yet.
#pragma once
#include <cstdint>
#include <span>
#include <vector>

namespace palladion::daemon::jobs::stored {

/// An 8-bit RGB (channels 3) or RGBA (channels 4) PNG of `width` x `height`, rows from the top.
std::vector<std::uint8_t> encode_png(std::span<const std::uint8_t> pixels, std::uint32_t width, std::uint32_t height,
                                     std::uint32_t channels);

}  // namespace palladion::daemon::jobs
