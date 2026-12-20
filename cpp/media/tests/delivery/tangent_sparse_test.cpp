// A reused picture can become stale even when all *current* commands
// resolve exactly. Move to the opposite end of a different wide tile,
// lose coverage inside a still-supported column, then remove all ink.
#include "tangent_sparse.h"
#include <gtest/gtest.h>

namespace tangent_sparse {
TEST(TangentSparse, VacatedColumnsAndCanvasLoss) {
  namespace t = palladion::render::tier0;
  constexpr int pitch = 128 * 4 + 7;
  std::vector<uint8_t> buf(pitch * 4, 0xcd);
  t::StripBuffer b;
  b.width = 128;
  b.height = 4;
  b.tiles_x = 2;
  b.tiles_y = 1;
  b.paints.resize(1);
  auto& pen = b.paints[0];
  pen.color[0] = pen.color[3] = 1;
  pen.flags = t::kPaintOpaque;
  b.tiles = {0,1,0,0, 0,0,0,0};
  b.commands = {t::command_word(t::kOpFill, 0, 63, 0), 0};
  Painter painter;
  const no_view_fold::RGB blue{0,0,1};
  auto verify = [&](auto red, bool green = false) {
    for (int y = 0; y < 4; ++y) {
      for (int x = 0; x < 128; ++x) {
        auto p = &buf[y*pitch + 4*x];
        const bool ink = red(x,y);
        ASSERT_EQ(p[0], !green && !ink ? 255 : 0) << x << ',' << y;
        ASSERT_EQ(p[1], green && !ink ? 255 : 0);
        ASSERT_EQ(p[2], ink ? 255 : 0);
        ASSERT_EQ(p[3], 255);
      }
      for (int j = 512; j < pitch; ++j) ASSERT_EQ(buf[y*pitch+j], 0xcd);
    }
  };
  painter.paint(b, blue, buf.data(), pitch, true);
  verify([](int x,int) { return x<64; });
  b.tiles = {0,0,0,0, 0,1,0,0};
  b.commands = {t::command_word(t::kOpAlpha,63,63,0),0};
  b.data = {0xff00ff00u,0};
  painter.paint(b, blue, buf.data(), pitch, false);
  verify([](int x,int y) { return x==127 && (y&1); });
  b.data[0] = 0xffu;
  painter.paint(b, blue, buf.data(), pitch, false);
  verify([](int x,int y) { return x==127 && !y; });
  b.tiles[5] = 0;
  const auto none = [](int,int) { return false; };
  painter.paint(b, blue, buf.data(), pitch, false);
  verify(none);
  painter.paint(b, {0,1,0}, buf.data(), pitch, false);
  verify(none, true);
  std::fill(buf.begin(),buf.end(),0xcd);
  painter.paint(b, {0,1,0}, buf.data(), pitch, true);
  verify(none, true);
}
} // namespace tangent_sparse

namespace tangent_sparse {
TEST(TangentSparse, ReturnThroughEmptySupport) {
  namespace t = palladion::render::tier0;
  t::StripBuffer b;
  b.width=64; b.height=4; b.tiles_x=b.tiles_y=1;
  b.tiles={0,1,0,0};
  b.paints.resize(1);
  b.paints[0].color[0]=b.paints[0].color[3]=1;
  b.commands={t::command_word(t::kOpFill,40,41,0),0};
  std::vector<uint8_t> pixels(4*256);
  const no_view_fold::RGB blue{0,0,1};
  Painter painter(16);
  painter.paint(b,blue,pixels.data(),256,true,"A");
  const auto ink=pixels;
  b.tiles[1]=0;
  painter.paint(b,blue,pixels.data(),256,false,"B");
  const auto blank=pixels;
  ASSERT_NE(ink,blank);
  ASSERT_TRUE(painter.reusable("B",blue));
  EXPECT_FALSE(painter.reusable("A",{}));
  painter.revisit("B",blue,pixels.data(),256);
  EXPECT_EQ(pixels,blank);
  ASSERT_TRUE(painter.reusable("A",blue));
  // Change stride and backing: history must use logical pixel indices.
  std::vector<uint8_t> padded(4*267,42);
  for (int y=0;y<4;++y) std::memcpy(padded.data()+y*267,blank.data()+y*256,256);
  painter.revisit("A",blue,padded.data(),267);
  for (int y=0;y<4;++y) EXPECT_EQ(std::memcmp(padded.data()+y*267,ink.data()+y*256,256),0);
  // No current command covers restored pixels. Forward miss must erase them.
  painter.paint(b,blue,padded.data(),267,false,"C");
  for (int y=0;y<4;++y) EXPECT_EQ(std::memcmp(padded.data()+y*267,blank.data()+y*256,256),0);
  b.tiles[1]=1;
  b.commands[0]=t::command_word(t::kOpFill,0,63,0);
  painter.paint(b,blue,padded.data(),267,false,"D");
  EXPECT_FALSE(painter.reusable("C",blue))<<"partial undo after overflow";
  EXPECT_FALSE(painter.reusable("A",blue));
  painter.paint(b,blue,padded.data(),267,true,"E");
  EXPECT_FALSE(painter.reusable("D",blue));
}
} // namespace tangent_sparse
