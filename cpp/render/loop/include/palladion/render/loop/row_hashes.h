// What a sink is told of a picture's rows (sink.h, Output::rows).
#pragma once
#include <cstdint>
#include <vector>

namespace palladion::render::loop {

// What a picture shows, place by place: one hash for each place of kPlaceWidth x kRowBand px, row after row from the top
// left, of the samples it holds as its encoder reads them (outputs.h, fold_row_cells). The places at the right and at the
// bottom end with the picture. Two pictures of one stream with the same hash in a place have the same samples there,
// however they were drawn.
constexpr std::uint32_t kPlaceWidth = 128, kRowBand = 16;
constexpr std::uint32_t places_across(std::uint32_t width) { return (width + kPlaceWidth - 1) / kPlaceWidth; }
constexpr std::uint32_t row_bands(std::uint32_t height) { return (height + kRowBand - 1) / kRowBand; }
using RowHashes = std::vector<std::uint64_t>;

// The picture made small: the mean of each of those places, in codes of 8 bits whatever its samples have. Three planes, Y,
// Cb and Cr, one after another, each row after row from the top left.
using SmallPicture = std::vector<std::uint8_t>;

}  // namespace palladion::render::loop
