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
// The driver's data, or nothing: no file, or not one that writeCacheFile wrote whole. `damaged`: it was read to its end and isn't one,
// so nobody will ever have anything of it. False where it couldn't be opened or read, which may pass.
std::vector<char> readCacheFile(const std::string& path, bool* damaged = nullptr);
// Written beside and moved over the old one, so a reader, in this process or another, has either. False where it could
// not be: the old one stands. The directory must be there. `once`: only where there is none yet, whoever writes it.
bool writeCacheFile(const std::string& path, const std::vector<char>& data, bool once = false);

// Which dictionary NVIDIA's driver packed a pipeline cache's data with (palladion/gpu/kept_pipeline.h): the number that zstd has
// for it. 0: none, or another driver's data.
uint32_t dictionaryOf(std::span<const char> data);
// Data that was packed by dictionary `name`, less what it has in common with `shared`, another's of the same one: the dictionary, and so
// 2 MB of 2.3. Empty: it couldn't be done.
std::vector<char> lessShared(std::span<const char> data, std::span<const char> shared, uint32_t name);
// By which dictionary it is so, by its name. 0: it is not, and is the driver's data itself.
uint32_t sharedBy(std::span<const char> file);
// The data again. Empty: `shared` is not what it was made with, or it is not whole.
std::vector<char> withShared(std::span<const char> file, std::span<const char> shared);

}  // namespace palladion::gpu::detail
