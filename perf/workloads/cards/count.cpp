// pld-cards-count: what the drawings on cards in a 3D scene are made of, and what one picture a card would leave of them.
//
//   pld-cards-count PACKAGE FIRST COUNT STRIDE WIDTH HEIGHT
//
// COUNT frames from FIRST on, STRIDE apart. A line of JSON for each card (by its place in the scene) and one for all. No
// GPU. A card's drawing is made with the 2D function's CPU executor on the frame's own pixels, which needs the card to lie
// along the picture (a map that slides and scales); one that doesn't is counted as `askew` and left out of the pixels.
// `entries` is what the 3D view lists for a pixel today, a path that covers some of it at a time; `one` is one a card;
// `left` is that too, but only where no opaque tile (16 x 16 px) of a nearer card hides it, and none for the opaque ones.
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "palladion/render/coverage2d/layer_view.h"
#include "palladion/render/coverage2d/soft.h"
#include "palladion/render/view3d/prepare.h"
#include "palladion/scene/compose.h"
#include "palladion/scene/frame_program.h"

namespace {
using namespace palladion;
using namespace palladion::render;
using U = std::uint32_t;

struct Seen {
  double frames = 0, changed = 0, moved = 0, askew = 0, paths = 0, covered = 0, opaque = 0, scale = 0, least = 1e30, most = 0, tiles = 0, entries = 0;
  std::set<ir::Hash> contents;
  ir::Hash last;
  std::vector<scene::Mat4> place;
};
struct Shown {
  double z = 0;
  coverage2d::Cells cells;
  std::vector<std::uint8_t> kinds;  // a tile: 0 empty, 1 some, 2 opaque
};

int run(int argc, char** argv) {
  if (argc != 7) throw std::runtime_error("usage: pld-cards-count PACKAGE FIRST COUNT STRIDE WIDTH HEIGHT");
  const auto number = [&](int i) { return U(std::stoul(argv[i])); };
  const U first = number(2), count = number(3), stride = number(4), W = number(5), H = number(6);
  ir::Diagnostics diagnostics;
  const auto opened = scene::OpenedScene::open_file(argv[1], diagnostics);
  if (!opened || diagnostics.has_errors()) throw std::runtime_error("no such package");
  schema::PresetSettingsT settings;
  settings.output_width = W, settings.output_height = H, settings.shutter_steps = 1, settings.shutter_angle = 360;
  const view3d::ResourceFn resources = [&](const ir::Hash& id) { return opened->evaluator().resource(id).value_or(std::span<const std::uint8_t>{}); };
  view3d::ShapeCache shapes;
  coverage2d::SoftStore soft;
  scene::Worker worker(opened);
  std::map<std::size_t, Seen> cards;
  double all_entries = 0, all_one = 0, all_left = 0, deepest = 0, over8 = 0;
  std::map<int, double> depth;  // pixels by how many cards show there
  const double pixels = double(W) * H;
  for (U n = 0; n < count; ++n) {
    ir::Diagnostics said;
    const auto d = worker.describe(first + n * stride, eval::Shutter::of(settings), said);
    if (!d || !d->scene3) throw std::runtime_error("a frame is not described");
    const auto p = view3d::prepare_view(*d, settings, resources, shapes);
    std::vector<U> entries(std::size_t(W) * H);
    std::vector<Shown> shown;
    for (std::size_t c = 0; c < d->scene3->cards.size(); ++c) {
      const auto& card = d->scene3->cards[c];
      Seen& s = cards[c];
      ++s.frames, s.paths += double(card.content->draws.size());
      if (s.frames > 1) s.changed += card.content->hash != s.last, s.moved += card.plane != s.place;
      s.last = card.content->hash, s.place = card.plane, s.contents.insert(s.last);
      const float* m = p.records[d->scene3->draws.size() + c].mvp;  // columns
      const double w0 = m[15];
      if (std::fabs(m[3]) + std::fabs(m[7]) > 1e-6 * std::fabs(w0) || !(w0 > 0) || std::fabs(m[1]) + std::fabs(m[4]) > 1e-6) {
        ++s.askew;
        continue;
      }
      const double sx = .5 * W * m[0] / w0, sy = .5 * H * m[5] / w0;
      const scene::Affine2d to{sx, 0, 0, -sy, .5 * W * (m[12] / w0 + 1), .5 * H * (1 - m[13] / w0)};
      s.scale = sx, s.least = std::min(s.least, sx), s.most = std::max(s.most, sx);
      const auto cells_of = [&](std::vector<scene::Draw2> draws) {
        auto content = std::make_shared<scene::PictureContent>();
        content->draws = std::move(draws), content->hash = scene::card_content_hash(content->draws);
        coverage2d::CellsJob job{std::move(content), to, W, H, {true, false, 0}, {}, {}};
        return coverage2d::draw_cells(job, resources, soft);
      };
      double box[4] = {1e30, 1e30, -1e30, -1e30};
      for (const auto& pc : p.cards)
        if (pc.draw == d->scene3->draws.size() + c)
          for (U g = pc.first_glyph; g < pc.first_glyph + pc.glyphs; ++g) {
            const auto& q = p.glyphs[g];
            double own[4] = {1e30, 1e30, -1e30, -1e30};
            for (int k = 0; k < 4; ++k) {
              const double x = q.box[k & 1 ? 2 : 0], y = q.box[k & 2 ? 3 : 1];
              const double u = q.xf[0] * x + q.xf[2] * y + q.xfe[0], v = q.xf[1] * x + q.xf[3] * y + q.xfe[1];
              const double px = to[0] * u + to[4], py = to[3] * v + to[5];
              own[0] = std::min(own[0], px), own[1] = std::min(own[1], py), own[2] = std::max(own[2], px), own[3] = std::max(own[3], py);
            }
            s.entries += std::max(0., std::min(own[2], double(W)) - std::max(own[0], 0.)) * std::max(0., std::min(own[3], double(H)) - std::max(own[1], 0.));
            box[0] = std::min(box[0], own[0]), box[1] = std::min(box[1], own[1]), box[2] = std::max(box[2], own[2]), box[3] = std::max(box[3], own[3]);
          }
      if (box[0] >= W || box[1] >= H || box[2] <= 0 || box[3] <= 0) continue;
      s.tiles += (box[2] - box[0]) * (box[3] - box[1]) / 64;  // at two cells a pixel, all of it, empty ones too
      if (n < 3)  // the lists themselves, path by path
        for (const auto& draw : card.content->draws) {
          const auto one = cells_of({draw});
          for (U y = 0; y < H; ++y)
            for (U x = 0; x < W; ++x) entries[std::size_t(y) * W + x] += one.at(x, y, 3) > 0;
        }
      Shown layer;
      layer.z = m[14] / w0, layer.cells = cells_of(card.content->draws);
      layer.kinds.assign(std::size_t((W + 15) / 16) * ((H + 15) / 16), 0);
      for (U ty = 0; ty < H; ty += 16)
        for (U tx = 0; tx < W; tx += 16) {
          bool any = false, full = true;
          for (U y = ty; y < std::min(ty + 16, H); ++y)
            for (U x = tx; x < std::min(tx + 16, W); ++x) {
              const auto a = layer.cells.at(x, y, 3);
              any |= a > 0, full &= a == 0xffff;
              s.covered += a > 0, s.opaque += a == 0xffff;
            }
          layer.kinds[std::size_t(ty / 16) * ((W + 15) / 16) + tx / 16] = full ? 2 : any;
        }
      shown.push_back(std::move(layer));
    }
    std::ranges::stable_sort(shown, [](const auto& a, const auto& b) { return a.z > b.z; });  // the nearest first
    if (n < 3)
      for (const U e : entries) all_entries += e, deepest = std::max(deepest, double(e)), over8 += e > 8;
    for (U y = 0; y < H; ++y)
      for (U x = 0; x < W; ++x) {
        const std::size_t t = std::size_t(y / 16) * ((W + 15) / 16) + x / 16;
        int one = 0, left = 0;
        bool open = true;
        for (const auto& l : shown) {
          const bool here = l.cells.at(x, y, 3) > 0;
          one += here;
          if (open && l.kinds[t] == 2) open = false;
          left += open && here;
        }
        all_one += one, all_left += left, ++depth[left];
      }
  }
  for (const auto& [c, s] : cards) {
    std::printf("{\"card\":%zu,\"frames\":%g,\"contents\":%zu,\"changed\":%g,\"moved\":%g,\"askew\":%g,\"paths\":%.3g,\"px_a_unit\":[%.4g,%.4g],"
                "\"covered\":%.4f,\"opaque\":%.4f,\"quads\":%.4f,\"tiles_2x\":%.0f}\n",
                c, s.frames, s.contents.size(), s.changed, s.moved, s.askew, s.paths / s.frames, s.least, s.most, s.covered / s.frames / pixels,
                s.opaque / s.frames / pixels, s.entries / s.frames / pixels, s.tiles / s.frames);
  }
  std::printf("{\"all\":true,\"entries\":%.4g,\"deepest\":%g,\"over8\":%.3f,\"one\":%.4g,\"left\":%.4g,\"left_by_pixels\":{", all_entries / pixels / std::min(count, 3u),
              deepest, over8 / pixels / std::min(count, 3u), all_one / pixels / count, all_left / pixels / count);
  const char* comma = "";
  for (const auto& [k, v] : depth) std::printf("%s\"%d\":%.4f", comma, k, v / pixels / count), comma = ",";
  std::printf("}}\n");
  return 0;
}
}  // namespace

int main(int argc, char** argv) try {
  return run(argc, argv);
} catch (const std::exception& e) {
  std::cerr << "pld-cards-count: " << e.what() << '\n';
  return 1;
}
