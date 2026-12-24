#include "palladion/render/view3d/card_pictures.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <ranges>

#include "palladion/render/view3d/prepare.h"

namespace palladion::render::view3d {
namespace {
using U = std::uint32_t;
constexpr double kNearer = 0x1p-20;  // of a depth: more than the raster's rounding of one
constexpr double kPlane = 0x1p-17;   // of a depth: cards no further apart lie in one plane, of matrices in floats

// Whether the card lies parallel to the picture: a pixel's place on it is right to a few thousandths everywhere in the
// frame with one w, and its depth is one, which without perspective the w says nothing of.
bool parallel(const scene::FrameDescription& d, U card, const std::array<double, 16>& m) {
  const auto& view = d.view->steps.front().view_from_world;
  const auto& plane = d.scene3->cards[card].plane.front();
  for (const std::size_t a : {0u, 4u}) {
    const double away = double(view[2]) * plane[a] + double(view[6]) * plane[a + 1] + double(view[10]) * plane[a + 2];
    if (std::fabs(away) > 1e-5 * std::hypot(plane[a], plane[a + 1], plane[a + 2])) return false;
  }
  return std::max(std::fabs(m[3]), std::fabs(m[7])) <= 2e-6 * std::min(std::hypot(m[0], m[1]), std::hypot(m[4], m[5]));
}
}  // namespace

std::shared_ptr<const CardPictures> card_pictures(const scene::FrameDescription& d, std::uint32_t width, std::uint32_t height,
                                                  const coverage2d::CpuResources& resources, const std::shared_ptr<coverage2d::LayerCells>& cells,
                                                  std::shared_ptr<coverage2d::bin::PathStore> paths, std::shared_ptr<coverage2d::SoftStore> soft, bool ordered) {
  if (!d.scene3 || d.scene3->cards.empty() || scene::scene3_steps(d) != 1) return nullptr;
  auto out = std::make_shared<CardPictures>();
  out->pictured.resize(d.scene3->cards.size());
  out->nearer.assign(d.scene3->cards.size(), 1);
  std::vector<std::pair<double, std::uint32_t>> order;  // those parallel to the picture
  for (std::uint32_t c = 0; c < d.scene3->cards.size(); ++c) {
    const auto m = card_clip(d, c, width, height);
    if (parallel(d, c, m)) order.push_back({-m[14] / m[15], ~c});
  }
  std::ranges::sort(order);  // depth is greatest near by
  for (std::size_t i = 0, end; i < order.size(); i = end) {  // of one plane, the later before the earlier
    for (end = i + 1; end < order.size() && order[end].first - order[i].first <= kPlane * std::fabs(order[i].first);) ++end;
    std::ranges::sort(order.begin() + std::ptrdiff_t(i), order.begin() + std::ptrdiff_t(end), {}, &std::pair<double, std::uint32_t>::second);
  }
  double behind = 0;
  for (const auto& [depth, not_card] : order | std::views::reverse) {
    if (!(depth < 0 && depth >= -1)) continue;
    const double at = std::max(-depth, behind) * (1 + kNearer);
    out->nearer[~not_card] = at / -depth, behind = at;
  }
  out->ordered = ordered;
  if (!ordered) std::ranges::sort(order, {}, &std::pair<double, std::uint32_t>::second);
  std::vector<coverage2d::DrawnCard> drawn;
  std::vector<coverage2d::DrawnCards::Input> inputs;
  std::uint64_t room = 16 * std::uint64_t(width) * height;  // cells drawn for the frame; cards past it keep to their paths
  for (const auto& [depth, not_card] : order) {
    if (out->cards.size() == CardPictures::kMost) break;
    const std::uint32_t c = ~not_card;
    const auto& card = d.scene3->cards[c];
    if (card.domain != schema::RadiometricDomain::DisplayReferred || card.content->draws.empty()) continue;
    const auto m = card_clip(d, c, width, height);
    const double w = m[15];
    // Behind the camera, nearer or farther than it sees, or without a size.
    if (!(w > 0) || !(m[14] >= 0 && m[14] <= w) || m[0] * m[5] == m[1] * m[4]) {
      out->pictured[c] = true;
      continue;
    }
    const scene::Affine2d to{m[0] / w * .5 * width, m[1] / w * -.5 * height, m[4] / w * .5 * width, m[5] / w * -.5 * height,
                             (m[12] / w * .5 + .5) * width, (.5 - m[13] / w * .5) * height};
    auto content = std::make_shared<scene::PictureContent>();
    content->draws = card.content->draws, content->hash = card.content->hash;
    CardPictures::Card o;
    o.card = c;
    if (!card.still && std::fabs(to[1]) + std::fabs(to[2]) == 0) {
      const auto box = cells->box(*content, resources);
      const coverage2d::LayerPlace at = box ? coverage2d::drawn_place(*box, to, int(width), int(height)) : coverage2d::LayerPlace{};
      const U across = (at.across + LAYER_PART - 1) / LAYER_PART, down = (at.down + LAYER_PART - 1) / LAYER_PART;
      auto view = std::make_shared<coverage2d::LayerView>(across * down);
      if (at.across) {
        coverage2d::DrawnCard card{content, to, at};
        const std::uint64_t cells = std::uint64_t(at.drawn_across) * at.drawn_down * LAYER_TILE * LAYER_TILE;
        if (cells > room) continue;
        auto input = coverage2d::DrawnCards::lay(card, resources, paths.get(), soft.get());
        if (!input.upload || input.upload.folds) continue;  // the front passes don't take it
        room -= cells;
        const double x0 = double(at.x) * LAYER_TILE, y0 = double(at.y) * LAYER_TILE;
        const auto put = [&](std::size_t k, double v) { view->place[k] = std::bit_cast<std::uint32_t>(float(v)); };
        put(LAYER_TURN, 1), put(LAYER_TURN + 3, 1), put(LAYER_FROM, .5 - x0), put(LAYER_FROM + 1, .5 - y0);
        put(LAYER_WIDE, 1), put(LAYER_PER, 1), put(LAYER_REACH, 1), put(LAYER_REACH + 1, 1), put(LAYER_AXES, 1);
        view->place[LAYER_ACROSS] = across, view->place[LAYER_ACROSS + 1] = down;
        for (auto& part : view->parts) part.at = at, part.product = std::uint32_t(drawn.size());  // each names all of it; the kept ones' go before, below
        o.plane = {float(1 / to[0]), float(1 / to[3]), float((x0 - to[4]) / to[0]), float((y0 - to[5]) / to[3])};
        o.pixels = {1, 0, 0, 1, x0, y0};
        o.shown.push_back({std::uint32_t(drawn.size()), 0, 0, at.across, at.down, at.across, 0, 0});
        out->tiles += at.tiles();
        drawn.push_back(std::move(card)), inputs.push_back(std::move(input));
      }
      o.view = view, o.drawn = true;
      out->pictured[c] = true;
      out->cards.push_back(std::move(o));
      continue;
    }
    auto view = out->layers.lay(content, to, 1, int(width), int(height), resources, cells);
    if (!view) continue;
    if (!view->parts.empty()) out->contents.push_back(content);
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
      for (std::size_t k = 0; k < o.view->parts.size(); ++k) table[LAYER_PLACE_WORDS + k * LAYER_PART_WORDS + PART_PRODUCT] += kept;
      o.shown[0].product += kept;
    }
    out->words.insert(out->words.end(), table.begin(), table.end());
  }
  if (!drawn.empty()) out->drawn = std::make_shared<coverage2d::DrawnCards>(std::move(drawn), std::move(inputs));
  return out->cards.empty() ? nullptr : out;
}

}  // namespace palladion::render::view3d
