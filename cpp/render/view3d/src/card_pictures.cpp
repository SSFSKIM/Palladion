#include "palladion/render/view3d/card_pictures.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <string>

#include "palladion/render/view3d/prepare.h"

namespace palladion::render::view3d {

std::shared_ptr<const CardPictures> card_pictures(const scene::FrameDescription& d, std::uint32_t width, std::uint32_t height,
                                                  const coverage2d::CpuResources& resources, const std::shared_ptr<coverage2d::LayerCells>& cells,
                                                  std::shared_ptr<coverage2d::bin::PathStore> paths, std::shared_ptr<coverage2d::SoftStore> soft) {
  if (!d.scene3 || d.scene3->cards.empty() || scene::scene3_steps(d) != 1) return nullptr;
  auto out = std::make_shared<CardPictures>();
  out->pictured.resize(d.scene3->cards.size());
  std::vector<std::pair<double, std::uint32_t>> order;
  for (std::uint32_t c = 0; c < d.scene3->cards.size(); ++c) {
    const auto m = card_clip(d, c, width, height);
    order.push_back({-m[14] / m[15], ~c});
  }
  // Trial: CARD_WALK=1 puts them in order at each pixel, 2 with more words of bits than it takes.
  static const int walk = std::getenv("CARD_WALK") ? std::atoi(std::getenv("CARD_WALK")) : 0;
  out->ordered = !(walk & 1), out->spare = walk & 2 ? 3 : 0;
  if (out->ordered) std::ranges::sort(order);  // depth is greatest near by
  else std::ranges::reverse(order);
  // Trial: which cards change, until the package says so.
  static const std::string list = std::getenv("CARD_DRAWN") ? "," + std::string(std::getenv("CARD_DRAWN")) + "," : "";
  const auto changes = [&](std::uint32_t c) { return list.find("," + std::to_string(c) + ",") != std::string::npos; };
  std::vector<coverage2d::DrawnCard> drawn;
  for (const auto& [depth, not_card] : order) {
    if (out->cards.size() == CardPictures::kMost) break;
    const std::uint32_t c = ~not_card;
    const auto& card = d.scene3->cards[c];
    if (card.domain != schema::RadiometricDomain::DisplayReferred || card.content->draws.empty()) continue;
    const auto m = card_clip(d, c, width, height);
    const double w = m[15];
    if (!(w > 0) || std::max(std::fabs(m[3]), std::fabs(m[7])) * 1e4 > 1e-3 * w) continue;  // a pixel's place, to a thousandth, over 1e4 of its units
    const scene::Affine2d to{m[0] / w * .5 * width, m[1] / w * -.5 * height, m[4] / w * .5 * width, m[5] / w * -.5 * height,
                             (m[12] / w * .5 + .5) * width, (.5 - m[13] / w * .5) * height};
    auto content = std::make_shared<scene::PictureContent>();
    content->draws = card.content->draws, content->hash = card.content->hash;
    CardPictures::Card o;
    o.card = c;
    if (changes(c) && std::fabs(to[1]) + std::fabs(to[2]) == 0) {
      const auto box = cells->box(*content, resources);
      const coverage2d::LayerPlace at = box ? coverage2d::drawn_place(*box, to, int(width), int(height)) : coverage2d::LayerPlace{};
      auto view = std::make_shared<coverage2d::LayerView>(at.across ? 1 : 0);
      if (at.across) {
        const double x0 = double(at.x) * LAYER_TILE, y0 = double(at.y) * LAYER_TILE;
        const auto put = [&](std::size_t k, double v) { view->place[k] = std::bit_cast<std::uint32_t>(float(v)); };
        put(LAYER_TURN, 1), put(LAYER_TURN + 3, 1), put(LAYER_FROM, .5 - x0), put(LAYER_FROM + 1, .5 - y0);
        put(LAYER_WIDE, 1), put(LAYER_PER, 1), put(LAYER_REACH, 1), put(LAYER_REACH + 1, 1), put(LAYER_AXES, 1);
        view->place[LAYER_ACROSS] = view->place[LAYER_ACROSS + 1] = 1;
        view->parts[0].at = at, view->parts[0].product = std::uint32_t(drawn.size());  // the kept ones' go before them, below
        o.plane = {float(1 / to[0]), float(1 / to[3]), float((x0 - to[4]) / to[0]), float((y0 - to[5]) / to[3])};
        o.pixels = {1, 0, 0, 1, x0, y0};
        o.shown.push_back({std::uint32_t(drawn.size()), 0, 0, at.across, at.down, at.across, 0, 0});
        out->tiles += at.tiles();
        drawn.push_back({content, to, at});
      }
      o.view = view, o.drawn = true;
      out->pictured[c] = true;
      out->cards.push_back(std::move(o));
      continue;
    }
    auto view = out->layers.lay(content, to, 1, int(width), int(height), resources, cells);
    if (!view) continue;
    o.view = view;
    if (!view->parts.empty()) {
      const double kx = view->cells[0], ky = view->cells[1];
      constexpr double kPart = LAYER_TILE * LAYER_PART;
      o.plane = {float(1 / kx), float(-1 / ky), float(view->first[0] * kPart / kx), float(-view->first[1] * kPart / ky)};
      const double x0 = view->first[0] * kPart / kx, y0 = -view->first[1] * kPart / ky;
      o.pixels = {to[0] / kx, to[1] / kx, -to[2] / ky, -to[3] / ky, to[0] * x0 + to[2] * y0 + to[4], to[1] * x0 + to[3] * y0 + to[5]};
      // The cells that the frame shows, from the corners' pixels.
      const auto real = [&](std::size_t k) { return double(std::bit_cast<float>(view->place[k])); };
      double lo[2] = {INFINITY, INFINITY}, hi[2] = {-INFINITY, -INFINITY};
      for (int corner = 0; corner < 4; ++corner)
        for (std::size_t a = 0; a < 2; ++a) {
          const double x = corner & 1 ? width : 0, y = corner & 2 ? height : 0;
          const double at = real(LAYER_TURN + a) * (x - .5) + real(LAYER_TURN + 2 + a) * (y - .5) + real(LAYER_FROM + a);
          lo[a] = std::min(lo[a], at), hi[a] = std::max(hi[a], at);
        }
      for (const auto& p : view->parts) {
        if (!p.at.across) continue;
        CardPictures::Shown s;
        s.product = p.product, s.across = p.at.across, s.x = std::uint32_t(p.x), s.y = std::uint32_t(p.y);
        const auto cut = [](double v, std::int32_t first, std::uint32_t n) { return std::uint32_t(std::clamp(v - first, 0., double(n))); };
        s.x0 = cut(std::floor(lo[0] / LAYER_TILE), p.x, p.at.across), s.x1 = cut(std::ceil(hi[0] / LAYER_TILE), p.x, p.at.across);
        s.y0 = cut(std::floor(lo[1] / LAYER_TILE), p.y, p.at.down), s.y1 = cut(std::ceil(hi[1] / LAYER_TILE), p.y, p.at.down);
        if (s.x0 >= s.x1 || s.y0 >= s.y1) continue;
        o.shown.push_back(s), out->tiles += std::uint64_t(s.x1 - s.x0) * (s.y1 - s.y0);
      }
    }
    out->pictured[c] = true;
    out->cards.push_back(std::move(o));
  }
  for (CardPictures::Card& o : out->cards) {
    while (out->words.size() % 4) out->words.push_back(0);  // the place is read by fours
    o.table = std::uint32_t(out->words.size());
    auto table = o.view->table();
    if (o.drawn && !o.shown.empty()) {
      const auto kept = std::uint32_t(out->layers.names.size());
      table[LAYER_PLACE_WORDS + PART_PRODUCT] += kept, o.shown[0].product += kept;
    }
    out->words.insert(out->words.end(), table.begin(), table.end());
  }
  if (!drawn.empty()) out->drawn = std::make_shared<coverage2d::DrawnCards>(std::move(drawn), resources, std::move(paths), std::move(soft));
  return out->cards.empty() ? nullptr : out;
}

}  // namespace palladion::render::view3d
