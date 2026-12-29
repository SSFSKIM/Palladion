#include "cache_file.h"

#include <blake3.h>
#include <unistd.h>
#include <zstd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string_view>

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

// A file that lessShared made begins so. The driver's data begins with its header's size, a small number.
struct SharedHead {
    std::array<char, 4> magic{'P', 'L', 'D', 's'};
    uint32_t dictionary = 0;
    uint64_t bytes = 0;
};
constexpr uint64_t kMostBytes = uint64_t(1) << 30;  // of one pipeline's data: a hundred times what the largest has
constexpr int kMostWindow = 27;  // log2 of the bytes back to which a copy may reach: a decoder takes no more unasked

// The driver's data is a run of entries, each under a key: the pipeline's shaders and, before or behind them, the dictionary, whose key ends
// so. Its content, a zstd dictionary, begins within the entry's few words, no farther on than this.
constexpr std::string_view kDictionaryKey = "_NVDICT_";
constexpr std::string_view kZstdDictionary{"\x37\xa4\x30\xec", 4};
constexpr size_t kEntryBytes = 64;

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

std::vector<char> readCacheFile(const std::string& path, bool* damaged) {
    if (damaged) *damaged = false;
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return {};
    std::vector<char> data;
    bool whole = false;
    if (std::fseek(f, 0, SEEK_END) == 0)
        if (const long bytes = std::ftell(f); bytes >= 0) {
            data.resize(size_t(bytes));
            std::rewind(f);
            whole = std::fread(data.data(), 1, data.size(), f) == data.size();
        }
    std::fclose(f);
    if (!whole) return {};
    if (data.size() > sizeof(Digest)) {
        const size_t bytes = data.size() - sizeof(Digest);
        if (const Digest d = digestOf(data.data(), bytes); std::memcmp(d.data(), data.data() + bytes, d.size()) == 0) {
            data.resize(bytes);
            return data;
        }
    }
    if (damaged) *damaged = true;
    return {};
}

bool writeCacheFile(const std::string& path, const std::vector<char>& data, bool once) {
    static std::atomic<uint32_t> count{0};
    const std::string beside = path + ".tmp" + std::to_string(::getpid()) + "-" + std::to_string(++count);
    std::FILE* f = std::fopen(beside.c_str(), "wb");
    if (!f) return false;
    const Digest d = digestOf(data.data(), data.size());
    const bool whole = std::fwrite(data.data(), 1, data.size(), f) == data.size() && std::fwrite(d.data(), 1, d.size(), f) == d.size();
    bool done = std::fclose(f) == 0 && whole;
    done = done && (once ? ::link(beside.c_str(), path.c_str()) : std::rename(beside.c_str(), path.c_str())) == 0;
    if (once || !done) std::remove(beside.c_str());
    return done;
}

uint32_t dictionaryOf(std::span<const char> data) {
    const std::string_view all(data.data(), data.size());
    for (size_t at = all.find(kDictionaryKey); at != all.npos; at = all.find(kDictionaryKey, at + 1))
        if (const size_t in = all.substr(at, kEntryBytes).find(kZstdDictionary); in != all.npos)
            return ZSTD_getDictID_fromDict(data.data() + at + in, data.size() - at - in);
    return 0;
}

std::vector<char> lessShared(std::span<const char> data, std::span<const char> shared, uint32_t name) {
    const std::unique_ptr<ZSTD_CCtx, size_t (*)(ZSTD_CCtx*)> c(ZSTD_createCCtx(), ZSTD_freeCCtx);
    const SharedHead head{.dictionary = name, .bytes = data.size()};
    std::vector<char> out(sizeof head + ZSTD_compressBound(data.size()));
    std::memcpy(out.data(), &head, sizeof head);
    ZSTD_CCtx_setParameter(c.get(), ZSTD_c_compressionLevel, 1);
    ZSTD_CCtx_setParameter(c.get(), ZSTD_c_checksumFlag, 1);  // says whether `shared` was the same when it is taken apart
    ZSTD_CCtx_setParameter(c.get(), ZSTD_c_enableLongDistanceMatching, 1);
    ZSTD_CCtx_setParameter(c.get(), ZSTD_c_windowLog, std::clamp<int>(std::bit_width(data.size() + shared.size()), 20, kMostWindow));
    ZSTD_CCtx_refPrefix(c.get(), shared.data(), shared.size());
    const size_t n = ZSTD_compress2(c.get(), out.data() + sizeof head, out.size() - sizeof head, data.data(), data.size());
    if (ZSTD_isError(n)) return {};
    out.resize(sizeof head + n);
    return out;
}

uint32_t sharedBy(std::span<const char> file) {
    SharedHead head;
    if (file.size() < sizeof head || std::memcmp(file.data(), head.magic.data(), head.magic.size()) != 0) return 0;
    std::memcpy(&head, file.data(), sizeof head);
    return head.dictionary;
}

std::vector<char> withShared(std::span<const char> file, std::span<const char> shared) {
    SharedHead head;
    if (!sharedBy(file)) return {};
    std::memcpy(&head, file.data(), sizeof head);
    if (head.bytes > kMostBytes || ZSTD_getFrameContentSize(file.data() + sizeof head, file.size() - sizeof head) != head.bytes) return {};
    const std::unique_ptr<ZSTD_DCtx, size_t (*)(ZSTD_DCtx*)> d(ZSTD_createDCtx(), ZSTD_freeDCtx);
    std::vector<char> out(head.bytes);
    ZSTD_DCtx_refPrefix(d.get(), shared.data(), shared.size());
    const size_t n = ZSTD_decompressDCtx(d.get(), out.data(), out.size(), file.data() + sizeof head, file.size() - sizeof head);
    if (ZSTD_isError(n) || n != out.size()) return {};
    return out;
}

}  // namespace palladion::gpu::detail
