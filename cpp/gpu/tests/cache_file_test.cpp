// A kept pipeline's file (src/cache_file.h): whole or nothing. What a device does with none of it is the battery's
// PipelineCache.KeptByAnOpenDeviceAndMadeAnewWhereAFileIsDamaged.
#include "../src/cache_file.h"

#include <gtest/gtest.h>
#include <unistd.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace palladion::gpu::detail {
namespace {

namespace fs = std::filesystem;

TEST(CacheFile, ReadsWhatWasWrittenWholeAndNothingElse) {
    const fs::path dir = fs::path(::testing::TempDir()) / ("cache-file-" + std::to_string(::getpid()));
    fs::create_directories(dir);
    const std::string path = (dir / "cache.bin").string();
    EXPECT_TRUE(readCacheFile(path).empty()) << "no file";
    std::vector<char> data(100'000);
    for (size_t i = 0; i < data.size(); ++i) data[i] = char(i * 31 >> 3);
    ASSERT_TRUE(writeCacheFile(path, data));
    EXPECT_EQ(readCacheFile(path), data);
    EXPECT_EQ(std::distance(fs::directory_iterator(dir), fs::directory_iterator()), 1) << "something was left beside it";

    std::ifstream in(path, std::ios::binary);
    const std::string whole{std::istreambuf_iterator<char>(in), {}};
    const auto holding = [&](const std::string& bytes) {
        std::ofstream(path, std::ios::binary | std::ios::trunc) << bytes;
        return readCacheFile(path);
    };
    ASSERT_EQ(holding(whole), data);
    for (const size_t n : {size_t(0), size_t(1), size_t(32), size_t(33), whole.size() / 2, whole.size() - 1})
        EXPECT_TRUE(holding(whole.substr(0, n)).empty()) << "cut to " << n << " bytes";
    for (const size_t at : {size_t(0), data.size() / 2, whole.size() - 1}) {
        std::string changed = whole;
        changed[at] ^= 1;
        EXPECT_TRUE(holding(changed).empty()) << "a bit changed at " << at;
    }
    EXPECT_TRUE(holding(whole + "x").empty()) << "a byte too many";
    EXPECT_TRUE(holding(std::string(data.begin(), data.end())).empty()) << "the data without its digest";

    // Damaged is what was read whole and is none; what can't be read just now may be whole.
    bool damaged = false;
    holding(whole.substr(0, 5)), readCacheFile(path, &damaged);
    EXPECT_TRUE(damaged);
    holding(""), readCacheFile(path, &damaged);
    EXPECT_TRUE(damaged);
    holding(whole), readCacheFile(path, &damaged);
    EXPECT_FALSE(damaged);
    if (::geteuid() != 0) {  // whom no mode stops
        damaged = true, fs::permissions(path, fs::perms::none);
        EXPECT_TRUE(readCacheFile(path, &damaged).empty());
        EXPECT_FALSE(damaged);
    }

    fs::remove_all(dir);
    damaged = true;
    EXPECT_TRUE(readCacheFile(path, &damaged).empty());
    EXPECT_FALSE(damaged);
    EXPECT_FALSE(writeCacheFile(path, data)) << "the directory is gone";
}

TEST(CacheFile, OnceIsWrittenByTheFirstAlone) {
    const fs::path dir = fs::path(::testing::TempDir()) / ("cache-file-once-" + std::to_string(::getpid()));
    fs::create_directories(dir);
    const std::string path = (dir / "seed").string();
    const std::vector<char> first(100, 'a'), second(100, 'b');
    EXPECT_TRUE(writeCacheFile(path, first, true));
    EXPECT_FALSE(writeCacheFile(path, second, true));
    EXPECT_EQ(readCacheFile(path), first);
    EXPECT_EQ(std::distance(fs::directory_iterator(dir), fs::directory_iterator()), 1) << "something was left beside it";
    fs::remove_all(dir);
}

// Data as NVIDIA's driver gives it: the cache's header, and an entry of a pipeline before or behind the dictionary's.
std::vector<char> packed(uint32_t dictionary, const std::vector<char>& words, unsigned seed, bool behind) {
    std::vector<char> out(36), shaders;
    std::mt19937 any(seed);
    for (int i = 0; i < 20'000; ++i) shaders.push_back(char(any()));
    const auto put = [&](const void* from, size_t bytes) { out.insert(out.end(), static_cast<const char*>(from), static_cast<const char*>(from) + bytes); };
    if (behind) put(shaders.data(), shaders.size());
    for (int i = 0; i < 2; ++i) put("driver's_NVDICT_", 16), put("CPKV\0\0\0", 8);
    const uint32_t magic = 0xEC30A437;
    put(&magic, sizeof magic), put(&dictionary, sizeof dictionary), put(words.data(), words.size());
    if (!behind) put(shaders.data(), shaders.size());
    return out;
}

TEST(CacheFile, ADictionaryIsKeptOnce) {
    std::mt19937 any(1);
    std::vector<char> words(2'000'000), others(2'000'000);
    for (char& c : words) c = char(any());
    for (char& c : others) c = char(any());
    const auto seed = packed(0x06561ab2, words, 2, false), data = packed(0x06561ab2, words, 3, true);
    EXPECT_EQ(dictionaryOf(seed), 0x06561ab2u);
    EXPECT_EQ(dictionaryOf(data), 0x06561ab2u);
    EXPECT_EQ(dictionaryOf(words), 0u);
    EXPECT_EQ(dictionaryOf(std::vector<char>(3)), 0u);
    const std::string_view cut = "a header, driver's_NVDICT_";
    EXPECT_EQ(dictionaryOf(std::span(cut.data(), cut.size())), 0u);
    const std::vector<char> less = lessShared(data, seed, dictionaryOf(data));
    EXPECT_LT(less.size(), 25'000u);
    EXPECT_EQ(sharedBy(less), 0x06561ab2u);
    EXPECT_EQ(sharedBy(data), 0u);
    EXPECT_EQ(withShared(less, seed), data);
    EXPECT_TRUE(withShared(less, packed(0x06561ab2, others, 2, false)).empty()) << "beside other data than it was made with";
    EXPECT_TRUE(withShared(less, {}).empty());
    EXPECT_TRUE(withShared(std::span(less).first(less.size() - 1), seed).empty());
    EXPECT_TRUE(withShared(data, seed).empty()) << "data that never was";
}

TEST(CacheFile, IsNamedByAllItsPipelineIsMadeFrom) {
    const std::vector<uint8_t> code{1, 2, 3}, other{1, 2, 4};
    const std::string name = cacheNameOf(code, "compute csMain");
    EXPECT_EQ(cacheNameOf(std::vector<uint8_t>{1, 2, 3}, "compute csMain"), name);
    EXPECT_NE(cacheNameOf(other, "compute csMain"), name);
    EXPECT_NE(cacheNameOf(code, "compute csOther"), name);
    EXPECT_EQ(name.find_first_not_of("0123456789abcdef"), std::string::npos) << name;
}

}  // namespace
}  // namespace palladion::gpu::detail
