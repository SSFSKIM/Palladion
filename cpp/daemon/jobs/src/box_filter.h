#pragma once
// One cell of a contact sheet: a frame box-filtered to the cell's size.

#include <cstddef>
#include <cstdint>
#include <span>

namespace palladion::daemon::jobs {

/// Writes the width x height RGBA picture, box-filtered to cw x ch, as RGB at pixel (x0, y0) of a sheet sheet_w pixels
/// wide. A cell pixel is the rounded mean of the stored (sRGB-encoded) values of the source pixels
/// [x * width / cw, (x + 1) * width / cw) by the same in y, at least one each way, so a larger cell repeats pixels.
/// Alpha is not read. All four sizes are at least 1. Of its rows only those from `from` to before `to`, for several threads.
void box_filter(std::span<const std::uint8_t> rgba, std::uint32_t width, std::uint32_t height, std::uint32_t cw,
                std::uint32_t ch, std::span<std::uint8_t> sheet, std::uint32_t sheet_w, std::uint32_t x0,
                std::uint32_t y0, std::uint32_t from = 0, std::uint32_t to = ~0u);

}  // namespace palladion::daemon::jobs
