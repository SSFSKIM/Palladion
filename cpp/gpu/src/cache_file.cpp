#include "cache_file.h"

#include <blake3.h>
#include <unistd.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace palladion::gpu::detail {
namespace {

using Digest = std::array<uint8_t, BLAKE3_OUT_LEN>;

Digest digestOf(const char* data, size_t bytes) {
    blake3_hasher h;
    blake3_hasher_init(&h);
    blake3_hasher_update(&h, data, bytes);
    Digest d;
    blake3_hasher_finalize(&h, d.data(), d.size());
    return d;
}

}  // namespace

Digest digestOf(std::span<const char> data) { return digestOf(data.data(), data.size()); }

std::string cacheNameOf(std::span<const uint8_t> code, const std::string& what) {
    blake3_hasher h;
    blake3_hasher_init(&h);
    const uint64_t bytes = code.size();  // so that no code runs on into `what`
    blake3_hasher_update(&h, &bytes, sizeof bytes);
    blake3_hasher_update(&h, code.data(), code.size());
    blake3_hasher_update(&h, what.data(), what.size());
    std::array<uint8_t, 16> d;
    blake3_hasher_finalize(&h, d.data(), d.size());
    std::string out;
    for (const uint8_t x : d) out += "0123456789abcdef"[x >> 4], out += "0123456789abcdef"[x & 15];
    return out;
}

std::vector<char> readCacheFile(const std::string& path) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return {};
    std::vector<char> data;
    if (std::fseek(f, 0, SEEK_END) == 0)
        if (const long bytes = std::ftell(f); bytes > long(sizeof(Digest))) {
            data.resize(size_t(bytes));
            std::rewind(f);
            if (std::fread(data.data(), 1, data.size(), f) != data.size()) data.clear();
        }
    std::fclose(f);
    if (data.empty()) return {};
    const size_t bytes = data.size() - sizeof(Digest);
    if (const Digest d = digestOf(data.data(), bytes); std::memcmp(d.data(), data.data() + bytes, d.size()) != 0) return {};
    data.resize(bytes);
    return data;
}

bool writeCacheFile(const std::string& path, const std::vector<char>& data) {
    static std::atomic<uint32_t> count{0};
    const std::string beside = path + ".tmp" + std::to_string(::getpid()) + "-" + std::to_string(++count);
    std::FILE* f = std::fopen(beside.c_str(), "wb");
    if (!f) return false;
    const Digest d = digestOf(data.data(), data.size());
    const bool whole = std::fwrite(data.data(), 1, data.size(), f) == data.size() && std::fwrite(d.data(), 1, d.size(), f) == d.size();
    if (std::fclose(f) == 0 && whole && std::rename(beside.c_str(), path.c_str()) == 0) return true;
    std::remove(beside.c_str());
    return false;
}

}  // namespace palladion::gpu::detail
