// A PNG writer with no dependency, made to be quick: the pictures an author waits for after an edit.
#pragma once
#include <cstdint>
#include <span>
#include <vector>

#include "palladion/render/tier0/thread_pool.h"

namespace palladion::daemon::jobs {

/// An 8-bit PNG of `width` x `height` RGB (channels 3) or RGBA (channels 4) pixels, rows from the top. Lossless; RGBA
/// pixels that are all opaque, as a rendered frame's are, are stored as RGB, a quarter less to code and to write.
/// Compressed by what costs almost nothing (rows and pixels that repeat), so a noisy picture is not made small.
/// A picture of 512 KiB or more is coded in bands of rows, by `pool`'s threads when it is given (it must be free: a pool
/// takes one call at a time). The bytes depend on the picture alone, never on the pool.
/// Throws std::length_error for a picture whose compressed rows pass 2 GiB, the limit of a PNG chunk.
std::vector<std::uint8_t> encode_png(std::span<const std::uint8_t> pixels, std::uint32_t width, std::uint32_t height,
                                     std::uint32_t channels, render::tier0::ThreadPool* pool = nullptr);

}  // namespace palladion::daemon::jobs
