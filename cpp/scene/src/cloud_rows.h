// A Cloud's rows, read from its table on the processor (package.fbs CloudOf).
#pragma once
#include <array>
#include <span>
#include <vector>

#include "palladion/scene/clouds.h"
#include "program.h"

namespace palladion::scene {

using CloudPrep = std::remove_cvref_t<decltype(*std::declval<eval::NodePrep>().density.cloud)>;

/// As they are at an instant. `from`: where each row was first (first_places); empty where nothing asks.
Puffs puffs_at(const eval::RowTables& tables, const CloudPrep& cloud, const eval::RowTables::Instant& at, std::span<const std::array<float, 3>> from);
/// Of a cloud whose place is sampled and which doesn't say how far its rows have come, where each was at the first sample that has it.
std::vector<std::array<float, 3>> first_places(const eval::RowTables& tables, const CloudPrep& cloud);

}  // namespace palladion::scene
