// How far a frame of layers in the world is from the CPU's reference, which shares no code with the passes but the 2D
// function: for the node's tests and the tool.
#pragma once
#include "../../coverage2d/testing/world_reference.h"
#include "world_scenes.h"

namespace palladion::render::world2d::test {

struct Off {
  double mean = 0, most = 0, high = 0, contrast = 1;  // codes of 255; the 99.9th percentile; of neighbours, over the other's
};
inline Off apart(const Picture& a, const Picture& b, int edge = 0) {
  std::vector<float> all;
  double ca = 0, cb = 0;
  Off o;
  const auto code = [](const Picture& p, int x, int y, int c) { return 255 * std::min(encoded(p(x, y)[c]), 1.f); };
  for (int y = edge; y < a.height - edge; ++y)
    for (int x = edge; x < a.width - edge; ++x)
      for (int c = 0; c < 3; ++c) {
        const float d = std::fabs(code(a, x, y, c) - code(b, x, y, c));
        all.push_back(d), o.mean += double(d);
        if (x + 1 < a.width - edge) ca += std::fabs(double(code(a, x, y, c) - code(a, x + 1, y, c))), cb += std::fabs(double(code(b, x, y, c) - code(b, x + 1, y, c)));
        if (y + 1 < a.height - edge) ca += std::fabs(double(code(a, x, y, c) - code(a, x, y + 1, c))), cb += std::fabs(double(code(b, x, y, c) - code(b, x, y + 1, c)));
      }
  o.mean /= double(all.size()), o.contrast = ca / std::max(cb, 1e-9);
  const auto at = all.begin() + std::ptrdiff_t(double(all.size()) * .999);
  std::nth_element(all.begin(), at, all.end());
  o.high = double(*at), o.most = double(*std::max_element(all.begin(), all.end()));
  return o;
}

inline Picture reference(Stage& s, const scene::FrameDescription& f, int W, int H, const coverage2d::WorldReference& how = {}) {
  const auto sum = coverage2d::draw_world(f, W, H, s.resources, how);
  Picture p{W, H, std::vector<float>(std::size_t(W) * std::size_t(H) * 4, 1.f), {}};
  for (std::size_t i = 0; i < sum.light.size(); ++i)
    for (std::size_t c = 0; c < 3; ++c) p.at[4 * i + c] = float(sum.light[i][c]);
  return p;
}

/// A hard dark edge, slightly tilted, on white, that pans by a tenth of a pixel a frame: how far its cover is from the
/// reference's in the pixels beside it at frame `f`, and how far the edge is from its place, px.
struct EdgeOff {
  double mean = 0, most = 0, place = 0;
};
inline EdgeOff edge_off(Stage& s, int W, int H, double tilt, int f, bool kept, Picture* shown = nullptr) {
  const double px = 8. / H;
  const Vec4 ink{.05f, .06f, .1f, 1};
  const auto piece = scene::make_picture_content({polygon({{-4, -3}, {4, -3}, {4, float(1 + 4 * tilt)}, {-4, float(1 - 4 * tilt)}}, ink)});
  const double dark = double(decoded(ink[1]));
  const Affine2d m{1, 0, 0, 1, 0, -.1 * f * px};
  const Frame d = world({kept ? standing(piece, {m}) : changing(piece, {m})}, {1, 1, 1});
  const Picture got = s.draw(d, W, H);
  const auto sum = coverage2d::draw_world(*d, W, H, s.resources);
  EdgeOff o;
  int n = 0, columns = 0;
  for (int x = W / 2 - W / 5; x < W / 2 + W / 5; ++x, ++columns)
    for (int y = 0; y < H * 2 / 3; ++y) {
      const double at = H / 2. - ((1 + tilt * (x + .5 - W / 2.) * px) / px - .1 * f) - (y + .5);
      if (std::fabs(at) > 3) continue;
      const double e = (sum.at(x, y)[1] - double(got(x, y)[1])) / (1 - dark);
      o.mean += std::fabs(e), o.place += e, o.most = std::max(o.most, std::fabs(e)), n += std::fabs(at) < 1;
    }
  o.mean /= n, o.place /= columns;
  if (shown) *shown = got;
  return o;
}

}  // namespace palladion::render::world2d::test
