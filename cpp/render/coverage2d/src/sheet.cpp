// A sharp picture as paint on a net. Each triangle asks for the part of the drawing that it sees, at one or
// two powers of two. The union at each density is a single kept picture; its key contains no trace of the net.
#include "sheet.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <map>

namespace palladion::render::coverage2d {
namespace {
using namespace maps;
using Window = std::optional<Box>;

void include(std::map<int, Window>& wanted, const Affine2d& back, std::span<const uint32_t> triangle, const Box& pixels) {
  // The exact triangles that the frame's tiles can read, after folds, degenerate triangles and culling (rest.cpp).
  const auto r = [&](size_t k) { return double(std::bit_cast<float>(triangle[k])); };
  const Affine2d corner{r(8), r(9), r(10), r(11), r(6) + .5, r(7) + .5};
  const Affine2d own = after(back, corner);
  const Affine2d pixel = after(own, {r(0), r(3), r(1), r(4), r(2), r(5)});
  const double long_side = std::max(std::hypot(pixel[0], pixel[2]), std::hypot(pixel[1], pixel[3]));
  const double area = std::abs(pixel[0] * pixel[3] - pixel[1] * pixel[2]);
  const double short_side = long_side > 0 ? std::max(area / long_side, long_side / SHEET_RATIO) : 0;
  if (!std::isfinite(short_side)) return;
  const int coarse = std::clamp(-std::ilogb(std::max(short_side, 0x1p-30)), -30, 30);
  const double size = std::ldexp(short_side, coarse);
  const Box box = mapped(pixel, pixels);
  if (size > 1.00001) join(wanted[coarse], box);
  if (size < 1.5) join(wanted[coarse + 1], box);
}
}  // namespace

bool sheet(const scene::SoftPicture& soft, const PlacedNet& net, const maps::Affine2d& back, const maps::Box& box,
           int width, int height, SoftStore& store, const CpuResources& resources, std::vector<PlacedPicture>& pictures) {
  using namespace maps;
  const size_t first = pictures.size();
  const std::span<const uint32_t> w = net.words;
  std::map<int, Window> wanted;
  // RestPlaces can extend a triangle's map arbitrarily far. Use the actual lookup lists, including the nearest
  // nonempty list inherited by empty cells and the clamping to the outer rows and columns beyond the net.
  const size_t start = w[NET_TRIANGLES];
  std::vector<Window> seen(((net.creases ? net.creases : w.size()) - start) / TRIANGLE_WORDS);
  const uint32_t nx = w[NET_COLUMNS], ny = w[NET_ROWS], step = 1u << w[NET_SHIFT];
  for (uint32_t y = 0; y < ny; ++y) {
    const double top = w[NET_CORNER + 1] + y * step;
    for (uint32_t x = 0; x < nx; ++x) {
      const double left = w[NET_CORNER] + x * step;
      const Box pixels{x ? left : 0., y ? top : 0., x + 1 < nx ? left + step : width, y + 1 < ny ? top + step : height};
      const size_t cell = NET_HEADER + 2 * (y * nx + x);
      for (uint32_t i : w.subspan(w[NET_LIST] + w[cell], w[cell + 1] & NET_COUNT)) join(seen[i], pixels);
    }
  }
  for (size_t i = 0; i < seen.size(); ++i)
    if (seen[i]) include(wanted, back, w.subspan(start + i * TRIANGLE_WORDS, TRIANGLE_WORDS), *seen[i]);
  // Bound the sum, not each scale separately. If a window won't fit, give it and all finer ones to the next coarser
  // scale, recomputing that union. A scale folded into another is no longer a separate job.
  const double budget = std::clamp(8. * width * height, 0x1p18, 0x1p25);
  while (!wanted.empty()) {
    double left = budget;
    pictures.resize(first);
    auto it = wanted.begin();
    for (; it != wanted.end(); ++it) {
      const double density = std::ldexp(1., it->first);
      const Affine2d scale{density, 0, 0, -density, 0, 0};
      const auto extent = mapped(scale, box), seen = mapped(scale, *it->second);
      if (std::max(soft.sigma[0], soft.sigma[1]) * density > 1365) break;
      Box cells;
      for (size_t k = 0; k < 2; ++k) {
        // Stable edges for a moving net. Windows that already contain the entire drawing cost no extra blocks.
        const double taps = std::ceil(3 * soft.sigma[k] * density);
        cells[k] = std::max(std::floor(extent[k]) - taps - 2, 256 * std::floor((seen[k] - taps - 32) / 256));
        cells[k + 2] = std::min(std::ceil(extent[k + 2]) + taps + 2, 256 * std::ceil((seen[k + 2] + taps + 32) / 256));
      }
      const double W = cells[2] - cells[0], H = cells[3] - cells[1];
      if (!(W > 0 && H > 0)) continue;
      if (W * H > left || W > 16384 || H > 16384) break;
      left -= W * H;
      const Affine2d grid{density, 0, 0, -density, -cells[0], -cells[1]};
      const bool linear = !soft.alpha && soft.light == schema::Interpolation::Linear;
      CellsJob job{soft.content, grid, uint32_t(W), uint32_t(H), {!soft.alpha, linear, 0}, {}, {}, !linear, {}};
      for (size_t i = 0; i < 2; ++i) {
        const double s = soft.sigma[i] * density;
        if (s > 0) (i ? job.across : job.along) = bell_pass(s * s, i != 0);
      }
      PlacedPicture& p = pictures.emplace_back();
      p.kept = store.later(std::move(job), resources);
      p.reach = {0, 0, width, height};
      const Affine2d to = after(grid, back);
      for (size_t i = 0; i < 4; ++i) p.place[PICTURE_TURN + i] = std::bit_cast<uint32_t>(float(to[i]));
      for (size_t i = 0; i < 2; ++i) p.place[PICTURE_FROM + i] = std::bit_cast<uint32_t>(float(.5 * (to[i] + to[2 + i]) + to[4 + i]));
      p.place[PICTURE_SIZE] = uint32_t(W) | uint32_t(H) << 16;
    }
    if (it == wanted.end()) break;
    const int below = it->first - 1;
    for (auto j = it; j != wanted.end(); ++j) join(wanted[below], *j->second);
    wanted.erase(it, wanted.end());
  }
  if (pictures.size() == first) return false;
  pictures[first].place[SHEET_LEVELS] = uint32_t(pictures.size() - first);
  return true;
}
}  // namespace palladion::render::coverage2d
