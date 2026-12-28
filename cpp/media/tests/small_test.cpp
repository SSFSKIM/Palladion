#include "palladion/media/small.h"

#include <gtest/gtest.h>
#include <stdlib.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>

using namespace palladion::media;
namespace fs = std::filesystem;

namespace {

struct Small : ::testing::Test {
    fs::path root;
    void SetUp() override {
        std::string name = ::testing::TempDir() + "pld_small_XXXXXX";
        ASSERT_NE(::mkdtemp(name.data()), nullptr);
        root = name;
    }
    void TearDown() override { fs::remove_all(root); }
    static std::vector<uint8_t> picture(uint8_t from) {
        std::vector<uint8_t> out(3 * 15 * 68);
        for (size_t i = 0; i < out.size(); ++i) out[i] = uint8_t(from + i * 7);
        return out;
    }
};

TEST_F(Small, FramesComeBackAsTheyWere) {
    SmallFrames a(15, 68);
    EXPECT_THROW(a.add({}, 1), std::invalid_argument);  // like the one before, and there is none
    a.add(picture(1), 3);
    a.add(picture(200), 1);
    a.add({}, 2);
    EXPECT_THROW(a.add(std::vector<uint8_t>(7), 1), std::invalid_argument);
    ASSERT_TRUE(a.write(root / "small"));
    const auto b = SmallFrames::read(root / "small");
    ASSERT_TRUE(b);
    ASSERT_EQ(b->frames(), 6);
    EXPECT_EQ(b->width(), 15u);
    EXPECT_EQ(b->height(), 68u);
    for (int f = 0; f < 6; ++f) EXPECT_TRUE(std::ranges::equal((*b)[f], picture(f < 3 ? 1 : 200))) << f;
}

TEST_F(Small, WhatIsNotOneOfThemWholeIsNone) {
    EXPECT_FALSE(SmallFrames::read(root / "none"));
    SmallFrames a(15, 68);
    a.add(picture(1), 2);
    ASSERT_TRUE(a.write(root / "small"));
    std::ifstream in(root / "small", std::ios::binary);
    const std::string all(std::istreambuf_iterator<char>(in), {});
    for (size_t n = 0; n < all.size(); n += 9) {
        std::ofstream(root / "cut", std::ios::binary) << all.substr(0, n);
        EXPECT_FALSE(SmallFrames::read(root / "cut")) << n;
    }
    for (size_t k = 0; k < 40; ++k) {  // the head: nothing it says is believed
        std::string wrong = all;
        wrong[k] = char(wrong[k] ^ 0x41);
        std::ofstream(root / "wrong", std::ios::binary) << wrong;
        SmallFrames::read(root / "wrong");
    }
}

}  // namespace
