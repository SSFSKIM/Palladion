// A kept pipeline's file (src/cache_file.h): whole or nothing. What a device does with none of it is the battery's
// PipelineCache.KeptByAnOpenDeviceAndMadeAnewWhereAFileIsDamaged.
#include "../src/cache_file.h"

#include <gtest/gtest.h>
#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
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

    fs::remove_all(dir);
    EXPECT_FALSE(writeCacheFile(path, data)) << "the directory is gone";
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
