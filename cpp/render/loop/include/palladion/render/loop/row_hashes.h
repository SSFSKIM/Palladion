// What a sink is told of a picture's rows (sink.h, Output::rows).
#pragma once
#include <array>
#include <cstdint>
#include <vector>

namespace palladion::render::loop {

// What a picture's rows show: one hash for each band of kRowBand rows, from the top, of everything its pixels depend on
// (the shutter's steps and the output's conversion included). Two pictures of one stream with the same hash in a band
// have the same pixels there; two hashes may differ over equal pixels.
constexpr std::uint32_t kRowBand = 16;
using RowHashes = std::vector<std::array<std::uint64_t, 2>>;

}  // namespace palladion::render::loop
