// A PNG writer with no dependency, made to be quick: the pictures an author waits for after an edit.
#pragma once
#include <cstdint>
#include <span>
#include <vector>

namespace palladion::daemon::jobs {

/// An 8-bit RGB (channels 3) or RGBA (channels 4) PNG of `width` x `height`, rows from the top. Lossless; compressed by
/// what costs almost nothing (rows and pixels that repeat), so a noisy picture is not made small.
/// Throws std::length_error for a picture whose compressed rows pass 2 GiB, the limit of a PNG chunk.
std::vector<std::uint8_t> encode_png(std::span<const std::uint8_t> pixels, std::uint32_t width, std::uint32_t height,
                                     std::uint32_t channels);

}  // namespace palladion::daemon::jobs
