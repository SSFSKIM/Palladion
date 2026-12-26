// The list of a picture's tiles by class, as shaders/common/palladion/tile_list.slang has it.
#pragma once
#include <cstdint>

namespace palladion::render::regions::tile_list {

/// Its bytes. Zero before the pass that files the first tile.
constexpr std::uint64_t bytes(std::uint32_t classes, std::uint32_t tiles) { return 4ull * classes * (4ull + tiles); }
/// Where a class's words for an indirect dispatch are.
constexpr std::uint64_t arguments(std::uint32_t c) { return 16ull * c; }

}  // namespace palladion::render::regions::tile_list
