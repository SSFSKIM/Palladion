// A kept pipeline's file: the driver's data and a digest of it. A driver checks that data is its own, not that it is
// whole, and what it does with data that is not is its own affair; so a file cut short or changed is no file.
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace palladion::gpu::detail {

std::array<uint8_t, 32> digestOf(std::span<const char> data);
// The name of a pipeline's file: by its module's code and `what` else it is made from.
std::string cacheNameOf(std::span<const uint8_t> code, const std::string& what);
// The driver's data, or nothing: no file, or not one that writeCacheFile wrote whole.
std::vector<char> readCacheFile(const std::string& path);
// Written beside and moved over the old one, so a reader, in this process or another, has either. False where it could
// not be: the old one stands. The directory must be there.
bool writeCacheFile(const std::string& path, const std::vector<char>& data);

}  // namespace palladion::gpu::detail
