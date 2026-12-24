// The conversion's identity case (the frame loop plan's "Beside, not on top": one of the two kinds of test that may link
// the present path, as a baseline only; S16).
//  1. Gated: the output kinds' matrix rows (video_rows) are the present Converter's rows of videoTags, bit for bit. The
//     loop cannot include media's header until R7's split lands, so this is the guard against the two drifting.
//  2. Reported, not gated (the coordinator's ruling, 2026-12-22): the present Converter (cpp/media/src/convert.h, its
//     module built without contraction pinned off) run on the RGBA8 codes of closed-form pictures, both destinations,
//     against engine.out.nv12's and engine.out.surface's bytes as the CPU reference gives them (each kind equals the
//     reference on every device: output_gpu_test.cpp). It prints the count of differing bytes; a difference can only be
//     a rounding tie the Converter's arithmetic (dot, a division by 255 in its stores, a driver free to contract) breaks
//     the other way, so one of more than one code fails.
#include <gtest/gtest.h>

#include <bit>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>

#include "convert.h"
#include "output_reference.h"
#include "palladion/media/video.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/rhi/rhi.h"

namespace palladion::render::loop {
namespace {

using U = std::uint32_t;

// The rows as cpp/media/src/convert.cpp's rows() makes them from videoTags (that function is internal to the media
// library; this is its arithmetic, read from the tags).
VideoRows converter_rows(ir::OutputTransform output, U bits) {
  const auto& t = media::videoTags(output);
  const float unit = float(1u << (bits - 8));
  const double kr = t.kr, kb = t.kb, kg = 1.0 - kr - kb;
  const double ys = t.fullRange ? 255.0 : 219.0, yo = t.fullRange ? 0.0 : 16.0;
  const double cs = t.fullRange ? 255.0 : 224.0;
  const double cb[3] = {-kr / (2 * (1 - kb)), -kg / (2 * (1 - kb)), 0.5};
  const double cr[3] = {0.5, -kg / (2 * (1 - kr)), -kb / (2 * (1 - kr))};
  const double y[3] = {kr, kg, kb};
  VideoRows r{};
  for (int i = 0; i < 3; ++i) {
    r.y[i] = float(y[i] * ys) * unit;
    r.cb[i] = float(cb[i] * cs) * unit;
    r.cr[i] = float(cr[i] * cs) * unit;
  }
  r.y[3] = float(yo) * unit;
  r.cb[3] = r.cr[3] = 128.0f * unit;
  return r;
}

TEST(OutputBaseline, VideoRowsAreTheConvertersOfTheTags) {
  for (const auto& [output, bits] : {std::pair{ir::OutputTransform::Srgb, 8u}, {ir::OutputTransform::Srgb, 10u}, {ir::OutputTransform::Rec709, 10u},
                                     {ir::OutputTransform::DisplayP3, 10u}, {ir::OutputTransform::Pq, 10u}})
  for (int i = 0; i < 4; ++i) {
    const VideoRows a = video_rows(bits, output), b = converter_rows(output, bits);
    EXPECT_EQ(std::bit_cast<U>(a.y[i]), std::bit_cast<U>(b.y[i])) << "y " << i;
    EXPECT_EQ(std::bit_cast<U>(a.cb[i]), std::bit_cast<U>(b.cb[i])) << "cb " << i;
    EXPECT_EQ(std::bit_cast<U>(a.cr[i]), std::bit_cast<U>(b.cr[i])) << "cr " << i;
  }
  // The tags the kinds' rows assume: BT.709 limited range.
  EXPECT_EQ(media::videoTags(ir::OutputTransform::Srgb).matrix, 1);
  EXPECT_FALSE(media::videoTags(ir::OutputTransform::Srgb).fullRange);
  EXPECT_EQ(media::videoTags(ir::OutputTransform::Srgb).chromaLocation, 1);
  for (const auto t : {ir::OutputTransform::Rec709, ir::OutputTransform::DisplayP3, ir::OutputTransform::Pq})
    EXPECT_EQ(media::videoTags(t).chromaLocation, chroma_top_left(t) ? 2 : 1) << ir::name(t);
}

// A picture whose RGBA8 codes cover the 256 values of each channel in shifted patterns, with ties made likely: every
// 2x2 block mixes codes whose sum is odd and even.
reference::Picture picture(U width, U height) {
  reference::Picture p;
  p.width = width;
  p.height = height;
  p.rgba.resize(std::size_t(width) * height * 4);
  // Linear values whose code is k exactly: the reference's own decision, so the RGBA8 the Converter reads is the kinds'.
  std::vector<float> of(256);
  for (U k = 0; k < 256; ++k) {
    U lo = 0, hi = 0x3F800000u;
    while (lo < hi) {
      const U mid = lo + (hi - lo) / 2;
      if (reference::srgb_code(std::bit_cast<float>(mid)) >= k) hi = mid;
      else lo = mid + 1;
    }
    of[k] = std::bit_cast<float>(lo);
  }
  std::uint64_t s = 0x243F6A8885A308D3ull;
  for (std::size_t i = 0; i < p.rgba.size(); ++i) {
    s = s * 6364136223846793005ull + 1442695040888963407ull;
    p.rgba[i] = i % 4 == 3 ? 1.0f : of[(s >> 33) & 255];
  }
  return p;
}

struct Compared {
  std::size_t bytes = 0, differ = 0;
  U most = 0;
};
Compared compare(const std::uint8_t* got, const std::uint8_t* want, std::size_t n) {
  Compared c;
  c.bytes = n;
  for (std::size_t i = 0; i < n; ++i)
    if (got[i] != want[i]) {
      ++c.differ;
      c.most = std::max<U>(c.most, got[i] > want[i] ? got[i] - want[i] : want[i] - got[i]);
    }
  return c;
}

TEST(OutputBaseline, ReportedDifferencesFromThePresentConverter) {
#ifdef __APPLE__
  const rhi::Backend backend = rhi::Backend::Metal;
#else
  const rhi::Backend backend = rhi::Backend::Vulkan;
#endif
  rhi::DeviceOptions o;
  o.validation = true;
  std::uint32_t errors = 0;
  o.onError = [&](const char* m) {
    if (errors++ < 20) std::fprintf(stderr, "[backend error] %s\n", m);
  };
  std::unique_ptr<rhi::Device> dev = rhi::createDevice(backend, o);
  if (!dev) GTEST_SKIP() << "no present-path device";
  // The Converter's limits: a width that is a multiple of 4 and an even height (media's validate).
  for (const auto [width, height] : std::vector<std::pair<U, U>>{{64, 48}, {1368, 10}, {640, 360}}) {
    const reference::Picture pic = picture(width, height);
    const std::vector<std::uint8_t> rgba8 = reference::rgba8(pic), nv12 = reference::nv12(pic);
    const reference::Planes planes = reference::planes(pic);
    media::Converter conv(*dev, media::VideoFormat{width, height, {60, 1}}, width);
    ASSERT_TRUE(conv.ok()) << conv.error;
    rhi::Texture* src = dev->createTexture(
        {rhi::Format::RGBA8Unorm, width, height, 1, rhi::kTexSampled | rhi::kTexCopyDst, "baseline rgba8"});
    rhi::Buffer* buf = dev->createBuffer({nv12.size(), rhi::kBufStorage | rhi::kBufReadback, "baseline nv12"});
    rhi::Texture* luma = dev->createTexture(
        {rhi::Format::R8Unorm, width, height, 1, rhi::kTexStorage | rhi::kTexCopySrc, "baseline luma"});
    rhi::Texture* chroma = dev->createTexture(
        {rhi::Format::RG8Unorm, width / 2, height / 2, 1, rhi::kTexStorage | rhi::kTexCopySrc, "baseline chroma"});
    const U lumaRow = (width + 255) / 256 * 256, chromaRow = (width + 255) / 256 * 256;
    rhi::Buffer* lumaOut = dev->createBuffer({std::uint64_t(lumaRow) * height, rhi::kBufCopyDst | rhi::kBufReadback, "luma out"});
    rhi::Buffer* chromaOut =
        dev->createBuffer({std::uint64_t(chromaRow) * (height / 2), rhi::kBufCopyDst | rhi::kBufReadback, "chroma out"});
    ASSERT_TRUE(src && buf && luma && chroma && lumaOut && chromaOut);
    dev->writeTexture(src, rgba8.data(), width * 4);
    rhi::BindGroup* toBuffer = conv.buffer(buf);
    rhi::BindGroup* toPlanes = conv.planes(luma, chroma);
    rhi::CommandEncoder* enc = dev->beginCommands();
    ASSERT_TRUE(conv.recordBuffer(*enc, *src, toBuffer));
    ASSERT_TRUE(conv.recordPlanes(*enc, *src, toPlanes));
    enc->copyTextureToBuffer(luma, lumaOut, 0, lumaRow);
    enc->copyTextureToBuffer(chroma, chromaOut, 0, chromaRow);
    const auto serial = dev->submit(enc);
    conv.submitted();
    dev->wait(serial);

    const Compared b = compare(static_cast<const std::uint8_t*>(dev->mapRead(buf)), nv12.data(), std::size_t(width) * height * 3 / 2);
    std::vector<std::uint8_t> l, c;
    const auto* lp = static_cast<const std::uint8_t*>(dev->mapRead(lumaOut));
    const auto* cp = static_cast<const std::uint8_t*>(dev->mapRead(chromaOut));
    for (U y = 0; y < height; ++y) l.insert(l.end(), lp + std::size_t(y) * lumaRow, lp + std::size_t(y) * lumaRow + width);
    for (U y = 0; y < height / 2; ++y) c.insert(c.end(), cp + std::size_t(y) * chromaRow, cp + std::size_t(y) * chromaRow + width);
    const Compared pl = compare(l.data(), planes.luma.data(), l.size()), pc = compare(c.data(), planes.chroma.data(), c.size());
    std::printf("[outputs] present Converter against the kinds on %s (validation %s), %ux%u: "
                "NV12 bytes %zu of %zu differ (at most %u); "
                "planes: luma %zu of %zu (at most %u), CbCr %zu of %zu (at most %u)\n",
                backend == rhi::Backend::Metal ? "metal" : "vulkan", dev->caps().validation ? "on" : "off", width,
                height, b.differ, b.bytes, b.most, pl.differ, pl.bytes, pl.most, pc.differ, pc.bytes, pc.most);
    EXPECT_LE(std::max({b.most, pl.most, pc.most}), 1u) << "more than a tie";
    for (rhi::BindGroup* g : {toBuffer, toPlanes}) dev->destroy(g);
    for (rhi::Texture* t : {src, luma, chroma}) dev->destroy(t);
    for (rhi::Buffer* x : {buf, lumaOut, chromaOut}) dev->destroy(x);
  }
  EXPECT_EQ(errors, 0u);
}

}  // namespace
}  // namespace palladion::render::loop
