// A module's code for one pipeline. A module holds the entries of many (the shutter's twenty, 8 MB in all), and a driver
// reads all of what it is handed, for each pipeline anew: it gets the pipeline's own entries here, the functions these call
// and the types, constants and variables that either reads.
#pragma once
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace palladion::gpu {

/// The module with these entry points alone, as good a module as it was. Nothing: it can't be cut (it isn't SPIR-V, it has no
/// such entry, it decorates by groups, or a constant states a kernel's size), and the whole is to be taken. What it keeps for a word that only looks like the
/// name of something does no harm.
std::vector<uint8_t> withEntries(std::span<const uint8_t> spirv, std::span<const std::string_view> entries);

}  // namespace palladion::gpu
