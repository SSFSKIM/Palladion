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
