#include "palladion/render/view3d/card_pictures.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <optional>
#include <ranges>

#include "palladion/render/view3d/prepare.h"

namespace palladion::render::view3d {
namespace {
using U = std::uint32_t;
using Affine = scene::Affine2d;
constexpr double kNearer = 0x1p-20;  // of a depth: more than the raster's rounding of one
constexpr double kPlane = 0x1p-17;   // of a depth: cards no further apart lie in one plane, of matrices in floats
constexpr double kTile = LAYER_TILE;

// Where a card lies in a view.
struct Placed {
  Affine to{};       // its space, y up, to the view's pixels
  double depth = 0;  // everywhere on it
  bool parallel = false, seen = false;  // to the picture; between the near and the far plane
};
Placed placed(const scene::FrameDescription& d, U card, U step, U width, U height, U margin) {
  const auto m = card_clip(d, card, width, height, step);
  const double w = m[15];
  Placed p;
  // A pixel's place on it is right to a few thousandths everywhere in the frame with one w; and its depth is one, which
  // without perspective the w says nothing of.
  if (std::max(std::fabs(m[3]), std::fabs(m[7])) > 2e-6 * std::min(std::hypot(m[0], m[1]), std::hypot(m[4], m[5]))) return p;
  const auto at = [step](const auto& all) -> const auto& { return all[std::min<std::size_t>(step, all.size() - 1)]; };
  const auto& view = at(d.view->steps).view_from_world;
  const auto& plane = at(d.scene3->cards[card].plane);
  for (const std::size_t a : {0u, 4u}) {
    const double away = double(view[2]) * plane[a] + double(view[6]) * plane[a + 1] + double(view[10]) * plane[a + 2];
    if (std::fabs(away) > 1e-5 * std::hypot(plane[a], plane[a + 1], plane[a + 2])) return p;
  }
  p.parallel = true;
  p.depth = m[14] / w;
  p.seen = w > 0 && p.depth >= 0 && p.depth <= 1 && m[0] * m[5] != m[1] * m[4];
  p.to = {m[0] / w * .5 * width, m[1] / w * -.5 * height, m[4] / w * .5 * width, m[5] / w * -.5 * height,
          (m[12] / w * .5 + .5) * width + margin, (.5 - m[13] / w * .5) * height + margin};
  return p;
}
// Puts cards in the order of a view, the nearest first; of those in one plane, or about one, the later before the earlier.
void put_in_order(std::vector<U>& cards, std::span<const std::vector<Placed>> at, std::size_t view) {
  const auto depth = [&](U c) { return at[c][view].depth; };
  std::ranges::sort(cards, [&](U a, U b) { return depth(a) != depth(b) ? depth(a) > depth(b) : a > b; });
  for (std::size_t i = 0, end; i < cards.size(); i = end) {
    for (end = i + 1; end < cards.size() && depth(cards[i]) - depth(cards[end]) <= kPlane * std::fabs(depth(cards[i]));) ++end;
    std::ranges::sort(cards.begin() + std::ptrdiff_t(i), cards.begin() + std::ptrdiff_t(end), std::ranges::greater{});
  }
}

void put(coverage2d::LayerView& v, std::size_t at, double x) { v.place[at] = std::bit_cast<U>(float(x)); }

// A card drawn for the frame, with one cell a pixel of the first view.
struct Drawn {
  coverage2d::DrawnCard card;
  std::array<int, 2> before{};  // px of the grid that it is drawn in, before the first view's
};
std::optional<Drawn> draw_for(const std::shared_ptr<const scene::PictureContent>& content, const std::array<double, 4>& box, std::span<const Placed> views,
                              U width, U height) {
  const Affine& to = views[0].to;
  double lo[2] = {INFINITY, INFINITY}, hi[2] = {-INFINITY, -INFINITY};  // what the views show, in the first's pixels
  const double size[2] = {double(width), double(height)};
  for (const Placed& v : views) {
    if (!v.seen) continue;
    for (int a = 0; a < 2; ++a) {
      const double by = to[3 * a] / v.to[3 * a], first = to[4 + a] - v.to[4 + a] * by, last = first + size[a] * by;
      lo[a] = std::min({lo[a], first, last}), hi[a] = std::max({hi[a], first, last});
    }
  }
  if (!(lo[0] < hi[0] && lo[1] < hi[1]) || !(std::max({-lo[0], -lo[1], hi[0], hi[1]}) < 0x1p16)) return std::nullopt;
  Drawn out;
  // One pixel more than a view that isn't the first reads round its own.
  const double round = views.size() > 1 ? 2 : 0;
  for (int a = 0; a < 2; ++a) out.before[std::size_t(a)] = int(kTile * std::ceil(std::max(0., round - lo[a]) / kTile));
  Affine at = to;
  at[4] += out.before[0], at[5] += out.before[1];
  out.card = {content, at, coverage2d::drawn_place(box, at, int(std::ceil(hi[0] + round)) + out.before[0], int(std::ceil(hi[1] + round)) + out.before[1])};
  return out;
}

// How a view reads it; `product`: its number among those drawn.
CardPictures::Card read_drawn(const Drawn& d, const Placed& v, U product) {
  CardPictures::Card o;
  o.drawn = true;
  const coverage2d::LayerPlace& at = d.card.place;
  const U across = v.seen ? (at.across + LAYER_PART - 1) / LAYER_PART : 0, down = (at.down + LAYER_PART - 1) / LAYER_PART;
  auto view = std::make_shared<coverage2d::LayerView>(across * down);
  if (!view->parts.empty()) {
    const Affine& to = d.card.to;
    const double x0 = double(at.x) * kTile, y0 = double(at.y) * kTile;
    const double sx = to[0] / v.to[0], sy = to[3] / v.to[3];  // cells a pixel
    const double fx = to[4] - v.to[4] * sx - x0, fy = to[5] - v.to[5] * sy - y0;
    put(*view, LAYER_TURN, sx), put(*view, LAYER_TURN + 3, sy), put(*view, LAYER_FROM, .5 * sx + fx), put(*view, LAYER_FROM + 1, .5 * sy + fy);
    put(*view, LAYER_WIDE, sx), put(*view, LAYER_PER, 1 / sx), put(*view, LAYER_REACH, sy), put(*view, LAYER_REACH + 1, 1 / sy), put(*view, LAYER_AXES, 1);
    view->place[LAYER_ACROSS] = across, view->place[LAYER_ACROSS + 1] = down;
    for (auto& part : view->parts) part.at = at, part.product = product;  // each names all of it
    o.plane = {float(1 / to[0]), float(1 / to[3]), float((x0 - to[4]) / to[0]), float((y0 - to[5]) / to[3])};
    o.pixels = {1 / sx, 0, 0, 1 / sy, -fx / sx, -fy / sy};
    o.shown.push_back({product, 0, 0, at.across, at.down, at.across, 0, 0});
  }
  o.view = std::move(view);
  return o;
}

CardPictures::Card read_kept(std::shared_ptr<const coverage2d::LayerView> view, const Affine& to, U width, U height) {
  CardPictures::Card o;
  if (!view->parts.empty()) {
    const double kx = view->cells[0], ky = view->cells[1];
    constexpr double kPart = kTile * LAYER_PART;
    o.plane = {float(1 / kx), float(-1 / ky), float(view->first[0] * kPart / kx), float(-view->first[1] * kPart / ky)};
    const double x0 = view->first[0] * kPart / kx, y0 = -view->first[1] * kPart / ky;
    o.pixels = {to[0] / kx, to[1] / kx, -to[2] / ky, -to[3] / ky, to[0] * x0 + to[2] * y0 + to[4], to[1] * x0 + to[3] * y0 + to[5]};
    // The cells that the view shows, from the corners' pixels.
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
      s.product = p.product, s.across = p.at.across, s.x = U(p.x), s.y = U(p.y);
      const auto cut = [](double v, std::int32_t first, U n) { return U(std::clamp(v - first, 0., double(n))); };
      s.x0 = cut(std::floor(lo[0] / kTile), p.x, p.at.across), s.x1 = cut(std::ceil(hi[0] / kTile), p.x, p.at.across);
      s.y0 = cut(std::floor(lo[1] / kTile), p.y, p.at.down), s.y1 = cut(std::ceil(hi[1] / kTile), p.y, p.at.down);
      if (s.x0 < s.x1 && s.y0 < s.y1) o.shown.push_back(s);
    }
  }
  o.view = std::move(view);
  return o;
}
}  // namespace

std::shared_ptr<const CardPictures> card_pictures(const scene::FrameDescription& d, U width, U height, const coverage2d::CpuResources& resources,
                                                  const std::shared_ptr<coverage2d::LayerCells>& cells, std::shared_ptr<coverage2d::bin::PathStore> paths,
                                                  std::shared_ptr<coverage2d::SoftStore> soft, bool ordered, std::span<const U> steps, U margin) {
  if (!d.scene3 || d.scene3->cards.empty()) return nullptr;
  const U first[] = {0};
  if (steps.empty()) steps = first;
  const std::size_t n = d.scene3->cards.size();
  auto out = std::make_shared<CardPictures>();
  out->margin = margin, out->ordered = ordered;
  out->views.resize(steps.size()), out->steps.assign(steps.begin(), steps.end());
  out->pictured.resize(n), out->boxes.resize(n), out->nearer.assign(steps.size(), std::vector<double>(n, 1));
  std::vector<std::vector<Placed>> at(n);  // by card, then by view
  for (U c = 0; c < n; ++c)
    for (const U step : steps) at[c].push_back(placed(d, c, step, width, height, margin));
  std::vector<U> parallel;
  for (U c = 0; c < n; ++c)
    if (std::ranges::all_of(at[c], &Placed::parallel)) parallel.push_back(c);
  std::vector<std::vector<U>> orders(steps.size(), parallel);  // by view
  for (std::size_t v = 0; v < steps.size(); ++v) {
    put_in_order(orders[v], at, v);
    double behind = 0;
    for (const U c : orders[v] | std::views::reverse) {
      const double depth = at[c][v].depth;
      if (!at[c][v].seen || !(depth > 0)) continue;
      behind = std::max(depth, behind) * (1 + kNearer);
      out->nearer[v][c] = behind / depth;
    }
  }
  width += 2 * margin, height += 2 * margin;
  std::vector<coverage2d::DrawnCard> drawn;
  std::vector<coverage2d::DrawnCards::Input> inputs;
  std::uint64_t room = 16 * std::uint64_t(width) * height;  // cells drawn for the frame; cards past it keep to their paths
  std::size_t taken = 0;
  for (const U c : orders[0]) {
    const auto& card = d.scene3->cards[c];
    if (taken == CardPictures::kMost) break;
    if (card.domain != schema::RadiometricDomain::DisplayReferred || card.content->draws.empty()) continue;
    if (std::ranges::none_of(at[c], &Placed::seen)) {  // behind the camera, or nearer or farther than it sees
      out->pictured[c] = true;
      continue;
    }
    auto content = std::make_shared<scene::PictureContent>();
    content->draws = card.content->draws, content->hash = card.content->hash;
    const auto box = cells->box(*content, resources);
    std::vector<CardPictures::Card> read;
    // One that shrinks to less than two thirds within the shutter would need more cells than are drawn for a pixel.
    const bool upright = std::ranges::all_of(at[c], [&](const Placed& p) {
      return std::fabs(p.to[1]) + std::fabs(p.to[2]) == 0 && std::max(at[c][0].to[0] / p.to[0], at[c][0].to[3] / p.to[3]) < 1.5;
    });
    if (!box) {
      for (std::size_t v = 0; v < steps.size(); ++v) read.push_back(read_drawn({}, {}, 0));
    } else if (!card.still && upright) {
      const auto one = draw_for(content, *box, at[c], width, height);
      if (!one) continue;
      const coverage2d::LayerPlace& place = one->card.place;
      if (place.across) {
        const std::uint64_t cells_drawn = std::uint64_t(place.drawn_across) * place.drawn_down * LAYER_TILE * LAYER_TILE;
        if (cells_drawn > room) continue;
        auto input = coverage2d::DrawnCards::lay(one->card, resources, paths.get(), soft.get());
        if (!input.upload || input.upload.folds) continue;  // the front passes don't take it
        room -= cells_drawn;
        for (const Placed& p : at[c]) read.push_back(read_drawn(*one, p, U(drawn.size())));
        drawn.push_back(one->card), inputs.push_back(std::move(input));
      } else {
        for (std::size_t v = 0; v < steps.size(); ++v) read.push_back(read_drawn({}, {}, 0));
      }
    } else {
      bool any = false;
      const std::size_t named = out->layers.names.size(), viewed = out->layers.views.size();
      for (const Placed& p : at[c]) {
        auto view = p.seen ? out->layers.lay(content, p.to, 1, int(width), int(height), resources, cells) : std::make_shared<const coverage2d::LayerView>(0);
        if (!view) break;
        any = any || !view->parts.empty();
        read.push_back(read_kept(std::move(view), p.to, width, height));
      }
      if (read.size() < steps.size()) {  // one of the views can't read it: its parts are no one's
        out->layers.names.resize(named), out->layers.views.resize(viewed);
        continue;
      }
      if (any) out->contents.push_back(content);
    }
    out->pictured[c] = true, ++taken;
    if (box) out->boxes[c] = {{float((*box)[0]), float((*box)[1]), 0}, {float((*box)[2]), float((*box)[3]), 0}};
    for (std::size_t v = 0; v < steps.size(); ++v) read[v].card = c, read[v].depth = float(at[c][v].depth * out->nearer[v][c]), out->views[v].cards.push_back(std::move(read[v]));
  }
  const auto kept = U(out->layers.names.size());
  for (std::size_t v = 0; v < steps.size(); ++v) {
    auto& view = out->views[v];
    std::vector<U> place(n);
    for (U i = 0; i < orders[v].size(); ++i) place[orders[v][i]] = i;
    std::ranges::sort(view.cards, {}, [&](const CardPictures::Card& o) { return ordered ? place[o.card] : ~o.card; });
    for (CardPictures::Card& o : view.cards) {
      while (view.words.size() % 4) view.words.push_back(0);  // the place is read by fours
      o.table = U(view.words.size());
      auto table = o.view->table();
      if (o.drawn) {  // the kept ones' products go before theirs
        for (std::size_t k = 0; k < o.view->parts.size(); ++k) table[LAYER_PLACE_WORDS + k * LAYER_PART_WORDS + PART_PRODUCT] += kept;
        for (auto& s : o.shown) s.product += kept;
      }
      view.words.insert(view.words.end(), table.begin(), table.end());
      for (const auto& s : o.shown) view.tiles += std::uint64_t(s.x1 - s.x0) * (s.y1 - s.y0);
    }
  }
  if (!drawn.empty()) out->drawn = std::make_shared<coverage2d::DrawnCards>(std::move(drawn), std::move(inputs));
  return out->views[0].cards.empty() ? nullptr : out;
}

}  // namespace palladion::render::view3d
