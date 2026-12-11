// Calls into every pinned library once, so a broken install fails here rather
// than in the first child that needs the library.
#include <OpenColorIO/OpenColorIO.h>
#include <blake3.h>
#include <flatbuffers/flatbuffers.h>
#include <slang.h>
#include <spirv_cross/spirv_cross_c.h>
#include <vulkan/vulkan.h>
#include <zstd.h>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
}

#include <gtest/gtest.h>

#include <array>
#include <cstdio>
#include <string>

namespace OCIO = OCIO_NAMESPACE;

TEST(Deps, Blake3KnownAnswer) {
  blake3_hasher h;
  blake3_hasher_init(&h);
  blake3_hasher_update(&h, "abc", 3);
  std::array<uint8_t, 32> out{};
  blake3_hasher_finalize(&h, out.data(), out.size());
  std::string hex;
  for (auto b : out) {
    char buf[3];
    std::snprintf(buf, sizeof buf, "%02x", b);
    hex += buf;
  }
  EXPECT_EQ(hex, "6437b3ac38465133ffb63b75273a8db548c558465d79db03fd359c6cd5bd9d85");
}

TEST(Deps, FlatBuffersBuilds) {
  flatbuffers::FlatBufferBuilder fbb;
  auto s = fbb.CreateString("palladion");
  fbb.Finish(s);
  EXPECT_GT(fbb.GetSize(), 0u);
  EXPECT_EQ(FLATBUFFERS_VERSION_MAJOR, 25);
}

TEST(Deps, OpenColorIOBuiltinConfigs) {
  EXPECT_STREQ(OCIO::GetVersion(), "2.6.0");
  auto reg = &OCIO::BuiltinConfigRegistry::Get();
  bool aces = false;
  for (size_t i = 0; i < reg->getNumBuiltinConfigs(); ++i) {
    std::printf("ocio builtin: %s  (%s)\n", reg->getBuiltinConfigName(i), reg->getBuiltinConfigUIName(i));
    aces = aces || std::string(reg->getBuiltinConfigName(i)).find("aces-v2.1") != std::string::npos;
  }
  EXPECT_TRUE(aces);
  auto cfg = OCIO::Config::CreateFromFile("ocio://default");
  ASSERT_TRUE(cfg);
  EXPECT_GT(cfg->getNumColorSpaces(), 0);
}

TEST(Deps, VulkanLoader) {
  uint32_t v = 0;
  ASSERT_EQ(vkEnumerateInstanceVersion(&v), VK_SUCCESS);
  EXPECT_GE(VK_API_VERSION_MINOR(v), 3u);
  EXPECT_EQ(VK_HEADER_VERSION, 363);
}

TEST(Deps, SpirvCross) {
  spvc_context ctx = nullptr;
  ASSERT_EQ(spvc_context_create(&ctx), SPVC_SUCCESS);
  spvc_context_destroy(ctx);
}

TEST(Deps, SlangSession) {
  std::printf("slang: %s\n", spGetBuildTagString());
  EXPECT_NE(std::string(spGetBuildTagString()).find("2026.23.1"), std::string::npos);
}

TEST(Deps, FFmpegCodecs) {
  std::printf("libavcodec %u.%u\n", avcodec_version() >> 16, (avcodec_version() >> 8) & 0xff);
  EXPECT_NE(avcodec_find_decoder(AV_CODEC_ID_HEVC), nullptr);
  EXPECT_NE(avcodec_find_encoder(AV_CODEC_ID_FFV1), nullptr);
  EXPECT_NE(avcodec_find_decoder(AV_CODEC_ID_FFV1), nullptr);
  EXPECT_NE(avcodec_find_encoder_by_name(PLD_EXPECT_FFMPEG_HW_ENCODER), nullptr);
  EXPECT_NE(av_guess_format("mp4", nullptr, nullptr), nullptr);
  EXPECT_NE(av_find_input_format("mov,mp4,m4a,3gp,3g2,mj2"), nullptr);
  EXPECT_EQ(std::string(avcodec_license()).find("GPL version 2 or later"), std::string::npos)
      << avcodec_license();
}

// A header read from anywhere but the install (a machine's /usr/local/include, which
// Apple clang searched ahead of every -isystem directory) compiles against one version
// and links against the lock's: each library's header and library agree.
TEST(Deps, HeadersAreTheLinkedLibrarys) {
  EXPECT_EQ(ZSTD_versionNumber(), unsigned(ZSTD_VERSION_NUMBER)) << ZSTD_versionString();
  EXPECT_EQ(avcodec_version(), unsigned(LIBAVCODEC_VERSION_INT));
  EXPECT_EQ(avformat_version(), unsigned(LIBAVFORMAT_VERSION_INT));
  EXPECT_EQ(avutil_version(), unsigned(LIBAVUTIL_VERSION_INT));
}
