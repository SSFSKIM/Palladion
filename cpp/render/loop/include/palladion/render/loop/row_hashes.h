// What a sink is told of a picture's rows (sink.h, Output::rows).
#pragma once
#include <cstdint>
#include <vector>

namespace palladion::render::loop {

// What a picture's rows show: one hash for each band of kRowBand rows, from the top, of the samples it holds as its
// encoder reads them (outputs.h, fold_row_cells). Two pictures of one stream with the same hash in a band have the same
// samples there, however they were drawn.
constexpr std::uint32_t kRowBand = 16;
using RowHashes = std::vector<std::uint64_t>;

}  // namespace palladion::render::loop
