// What layers in the world give a finish (world.h, give_layers): at each place and moment the lens's mean of light comes first, and
// what lies flat is laid on it there; the means of what comes of that are by exact area where nothing but edges is in a pixel.
//
// A pixel is cut by the edges of all that is sharp in it: what is flat, the sharp upright layers, and the drawings on planes where the
// lens makes nothing of them. Between the edges what is blurred changes smoothly, and the integral is by rule: an upright layer's light
// is asked for at each point, that of a drawing on a plane is the mean over a small square about it. Where the rays of one place meet the
// drawings in different orders, or one's cover goes with another's light, each small square asks rays.h for the mean of its own.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

#include "area.h"
#include "layers.h"
#include "order.h"
#include "palladion/reference/world.h"
#include "rays.h"
#include "slant.h"

namespace palladion::reference {
namespace {

using area::Ready;
using area::Stack;
using area::Window;
using area::operator+;
using area::operator*;
using layers::Affine;
using layers::Layer;

// Five things are halved, each on its own: the time between moments, chords, integrals and the cells of what is blurred, the small squares,
// the cells and chords of Rays, and what the places of the lens stand for that it looks through.
constexpr std::size_t kThings = 5;
using Halved = std::array<int, kThings>;
enum { Time, Cells, Squares, RayCells, Places };

constexpr Nine kSame{1, 0, 0, 0, 1, 0, 0, 0, 1};

// Light with what lies flat, premultiplied and encoded, laid on its encoded values.
std::array<double, 3> under(std::array<double, 3> light, const Rgba& flat) {
  if (flat == Rgba{}) return light;
  const double c[3] = {flat.r, flat.g, flat.b};
  for (std::size_t k = 0; k < 3; ++k) light[k] = area::decoded(c[k] + (1 - flat.a) * area::encoded(light[k]));
  return light;
}

// How a layer with opacity, brightness and blend turns what is behind it, from its own light and cover.
Shown shown(const WorldLayer& of, const Rgba& own) {
  const double a = of.opacity, b = a * of.brightness, color[3] = {b * own.r, b * own.g, b * own.b};
  Shown out;
  for (std::size_t q = 0; q < 3; ++q) {
    if (of.blend == Blend::Multiply) {
      out.through[q] = 1 - a * own.a + color[q];
    } else {
      out.light[q] = color[q];
      out.through[q] = of.blend == Blend::Plus ? 1 : 1 - a * own.a;
    }
  }
  return out;
}

class Spreading {
 public:
  Spreading(const World& world, const Picture& over, const std::vector<Gives>& gives, int cells, const std::vector<double>& enough, double steep, const OverlayOptions& options)
      : world_(world), gives_(gives), cells_(cells), enough_(enough), steep_(steep), options_(options), set_(world), width_(world.width), height_(world.height),
        values_(4 * gives.size()), behind_{area::decoded(world.background[0]), area::decoded(world.background[1]), area::decoded(world.background[2])} {
    if (!over.draws.empty()) over_ = std::make_shared<const Ready>(over, area::chord_tolerance(0));
    for (std::size_t k = 0; k < set_.layers.size(); ++k) (set_.layers[k].slant ? slanted_ : uprights_).push_back(k);
    for (std::size_t k = 0; k < world.layers.size(); ++k) lens_ = lens_ || (set_.each[k] && world.layers[k].plane && world.layers[k].plane->lens > 0);
    if (set_.planes) rays_.emplace(world, set_.by_plane, set_.each);
  }

  struct Drawn {
    std::vector<double> mean;    // `values()` a pixel
    std::vector<float> parts;    // the same of each part of a pixel, where there are several
    std::vector<double> places;  // how far the mean may be from that of all places of the lens; empty where it is asked for by none
    std::vector<double> small;   // and by discs so small that a drawing's own edges stood for them; empty where no lens is
  };
  Drawn render(const Halved& h, const std::vector<std::uint8_t>& wanted);

  std::size_t values() const { return values_; }
  bool lens() const { return lens_; }
  const layers::Set& set() const { return set_; }
  // Four of them at least lie along a pixel's side: fewer can miss an edge twice over.
  int squares(const Halved& h) const { return !lens_ ? cells_ : cells_ << (h[Squares] + (cells_ > 3 ? 0 : cells_ > 1 ? 1 : 2)); }
  int most_squares() const { return std::max(1, int(std::floor(std::log2(32.0 / squares({}))))); }
  std::vector<std::uint8_t> took, unsure;  // by pixel: whether any place of it took rays of its own; whether it holds what is too fine to be sure of

 private:
  // One of what is sharp on the frame, in the order of the window's pieces.
  struct Piece {
    std::size_t layer = 0;    // the world's
    std::size_t item = 0;     // in what Order takes: a layer, or a drawing after them
    bool plane = false, last = false;  // on a plane; what is flat, over all
    Row nearness{};           // of one on a plane
    std::array<double, 2> fades{};
  };
  // The world at one moment.
  struct Now {
    double s = 0;
    std::optional<Order> order;
    std::vector<std::optional<Stance>> stances;    // by layer of the world
    std::vector<std::optional<Slant::Now>> slants; // by layer of the set
    std::vector<Affine> backs;
    std::vector<std::size_t> piece_of;             // of an upright layer's sharp picture, by layer of the set; or kNone
    std::vector<std::optional<Row>> nearness;      // of each drawing
    std::vector<Piece> pieces;
    Stack stack;
    std::unique_ptr<Window> window;
  };
  static constexpr std::size_t kNone = ~std::size_t(0);
  // A row of pixels as it is drawn by one thread.
  struct Line {
    const Now* now;
    int j, squares;                       // along a pixel's side
    std::size_t capture = kNone;          // a piece whose own light and cover are asked for in place of all
    std::size_t gives = 0;
    std::vector<std::uint8_t> varies;     // by pixel
    std::vector<double> most;             // what no channel of its light is above, where nothing in it is sharp and nothing on a plane
    std::vector<std::uint8_t> sharp;      // by drawing on a plane (in slanted_) and pixel: it is taken from its edges
    std::vector<Rgba> square;             // and by square of the pixel, where it isn't
    std::vector<Slant::Even> even;
    std::unordered_map<std::size_t, std::array<double, 3>> ray;  // by square of the row, those that took rays
    std::vector<Shown> of;
    std::vector<double> near;
    std::vector<double> small;            // by pixel, the largest disc's radius that is taken for none
    std::vector<std::array<Rgba, 2>> ends;  // and the least and the most of each number that came of its places
  };
  static thread_local Line* line_;  // this thread's

  std::unique_ptr<Now> at(double s, const Halved& h);
  double near_enough(const Halved& h) const { return 0.05 / (1 << h[Squares]); }  // so small a disc's radius makes nothing
  void squares_of(Line& l, std::size_t n, int i, const Halved& h) const;
  void prepare(Line& l, const std::uint8_t* wanted, const Halved& h) const;
  void ask(Line& l, const std::uint8_t* wanted, const Halved& h, Window::Work& work, std::vector<std::uint8_t>& put_off, std::vector<Rays::Pixel>& asked, std::vector<Rgba>& over);
  Rgba point(P2 middle, P2 q, const std::vector<Stack::Turn>& of) const;
  std::array<double, 3> light(int i, std::size_t square, P2 q, const std::vector<Stack::Turn>& of) const;

  const World& world_;
  const std::vector<Gives>& gives_;
  const int cells_;
  const std::vector<double>& enough_;
  const double steep_;
  const OverlayOptions options_;
  const layers::Set set_;
  const int width_, height_;
  const std::size_t values_;
  const std::array<double, 3> behind_;
  std::shared_ptr<const Ready> over_;
  std::vector<std::vector<area::Outline>> over_lines_;  // by level
  std::vector<std::size_t> slanted_, uprights_;         // of set_.layers
  bool lens_ = false;                                   // before any plane that shows something
  std::optional<Rays> rays_;
  int level_ = 0;                                       // of the one that is drawn now
};
thread_local Spreading::Line* Spreading::line_ = nullptr;

std::unique_ptr<Spreading::Now> Spreading::at(double s, const Halved& h) {
  auto out = std::make_unique<Now>();
  Now& now = *out;
  now.s = s;
  const std::size_t layers = world_.layers.size();
  now.stances.resize(layers), now.slants.resize(set_.layers.size()), now.backs.resize(set_.layers.size()), now.piece_of.assign(set_.layers.size(), kNone);
  now.nearness.resize(set_.by_plane.size());
  if (set_.planes) {
    for (std::size_t k = 0; k < layers; ++k)
      if (world_.layers[k].leans()) now.stances[k] = Stance::at(layers::plane_of(world_, world_.layers[k]), s);
    now.order.emplace(world_, set_.by_plane, now.stances, s);
  }
  std::vector<std::shared_ptr<const Ready>> pictures;
  std::vector<std::function<std::vector<area::Edge>(std::size_t)>> edges;  // by piece, of its regions
  const auto add = [&](const Piece& piece, Stack::Sheet sheet, std::shared_ptr<const Ready> picture, std::function<std::vector<area::Edge>(std::size_t)> lay) {
    now.pieces.push_back(piece), now.stack.sheets.push_back(std::move(sheet)), pictures.push_back(std::move(picture)), edges.push_back(std::move(lay));
  };
  const auto on_frame = [](area::Means means) {
    Stack::Sheet sheet;
    sheet.back = sheet.forth = kSame, sheet.pixels = true, sheet.means = means;
    return sheet;
  };
  for (std::size_t k = 0; k < set_.layers.size(); ++k) {
    const Layer& l = set_.layers[k];
    if (l.slant) {
      now.slants[k] = l.slant->at(s);
      continue;
    }
    const Affine to = l.moves ? seen_at(*l.of, s) : l.of->seen[1];
    const auto back = layers::inverse(to);
    if (!back) throw Refused("node " + std::to_string(l.of->node) + ": a layer in the world that turns through its own edge");
    now.backs[k] = *back;
    if (l.blurred >= 1) continue;
    now.piece_of[k] = now.pieces.size();
    const auto picture = std::make_shared<const Ready>(layers::laid(*l.ready, *back, width_, height_));
    add({.layer = l.index, .item = l.index}, on_frame(l.plus ? area::Means::LayerWithPlus : area::Means::Layer), picture,
        [this, &l, to, back = *back, level = h[Cells]](std::size_t r) { return layers::laid(l.ready->picture.regions[r], to, back, width_, height_, level); });
  }
  // The drawings on planes, for where the lens makes nothing of them, if that is anywhere in the frame.
  std::vector<std::pair<std::size_t, Row>> near;
  const auto lay = [&](std::size_t k, const Stance& first, std::size_t item) {
    const Slant::Sheet& sheet = *set_.each[k];
    const auto own = Stance::at(sheet.plane, s);
    if (!own || !own->from) return;
    double low = INFINITY, high = -INFINITY;
    for (int c = 0; c < 4; ++c) {
      const double r = reference::at(first.radius, {c & 1 ? double(width_) : 0.0, c >> 1 ? double(height_) : 0.0});
      low = std::min(low, r), high = std::max(high, r);
    }
    if (low > near_enough(h) || high < -near_enough(h)) return;
    Stack::Sheet to = Slant::on_frame(sheet, *own, first, Slant::largest(sheet.plane, *own, width_, height_), {0, 0}, Slant::Disc::Sloped);
    Piece piece{.layer = k, .item = item, .plane = true, .nearness = *to.nearness, .fades = to.fades};
    if (item >= layers) near.push_back({item - layers, *to.nearness});
    to.nearness = std::nullopt;  // that is asked for at each point
    const double large = to.large;
    const auto lays = to.lay;
    add(piece, std::move(to), sheet.picture, [&sheet, large, lays, level = h[Cells]](std::size_t r) {
      return outline::edges(sheet.picture->picture.regions[r], area::chord_tolerance(level) / large, std::nullopt, lays);
    });
  };
  for (std::size_t d = 0; d < set_.by_plane.size(); ++d) {
    const auto& first = now.stances[set_.by_plane[d].front()];
    if (!first) continue;
    now.nearness[d] = first->nearness;
    for (const std::size_t k : set_.by_plane[d])
      if (set_.each[k]) lay(k, *first, layers + d);
  }
  for (std::size_t k = 0; k < layers; ++k)
    if (world_.layers[k].plane && !world_.layers[k].leans() && set_.each[k])
      if (const auto own = Stance::at(set_.each[k]->plane, s); own) lay(k, *own, k);
  if (over_) add({.last = true}, on_frame(area::Means::Encoded), over_, {});

  if (now.order) now.stack.divides = now.order->divides(near);
  now.stack.by_ray = [this](P2 middle, P2 q, const std::vector<Stack::Turn>& of) { return point(middle, q, of); };
  if (!now.order)
    now.stack.nothing = [this](P2 middle) { return line_->capture == kNone && line_->most[std::size_t(middle.x)] <= gives_[line_->gives].from; };
  now.stack.varies = [](P2 middle) { return line_->capture == kNone && line_->varies[std::size_t(middle.x)] != 0; };
  OverlayOptions options;
  options.threads = 1;
  const auto all = std::make_shared<const Ready>(pictures);
  now.window = std::make_unique<Window>(all, options);
  Window& window = *now.window;
  window.width = width_, window.height = height_, window.stack = &now.stack;
  auto made = std::make_unique<Window::Level>();
  made->outlines.resize(all->picture.regions.size());
  const std::size_t level = std::size_t(h[Cells]);
  if (over_ && (over_lines_.size() <= level || over_lines_[level].empty())) {
    over_lines_.resize(std::max(over_lines_.size(), level + 1));
    std::vector<area::Outline>& lines = over_lines_[level];
    lines.resize(over_->picture.regions.size());
    const std::size_t first = made->outlines.size() - lines.size();
    area::parallel_for(int(lines.size()), options_.threads, [&](int r) {
      lines[std::size_t(r)].edges = window.own_edges(first + std::size_t(r), h[Cells]);
      lines[std::size_t(r)].index(height_);
    });
  }
  std::vector<std::size_t> firsts;
  for (std::size_t r = 0; r < made->outlines.size(); ++r)
    if (r == 0 || all->of_region[r] != all->of_region[r - 1]) firsts.resize(std::size_t(all->of_region[r]) + 1, r);
  area::parallel_for(int(made->outlines.size()), options_.threads, [&](int r) {
    const std::size_t n = all->of_region[std::size_t(r)], own = std::size_t(r) - firsts[n];
    area::Outline& o = made->outlines[std::size_t(r)];
    if (now.pieces[n].last) {
      o = over_lines_[level][own];
      return;
    }
    o.edges = edges[n](own);
    o.index(height_);
  });
  window.levels[h[Cells]] = std::move(made);
  return out;
}

// Of the `n`th drawing on a plane, what each square of pixel i has.
void Spreading::squares_of(Line& l, std::size_t n, int i, const Halved& h) const {
  const Layer& of = set_.layers[slanted_[n]];
  const std::size_t each = std::size_t(l.squares) * std::size_t(l.squares), first = (n * std::size_t(width_) + std::size_t(i)) * each;
  const auto& now = l.now->slants[slanted_[n]];
  const auto own = [&](Rgba c) {
    const double a = of.alone ? of.of->opacity : 1, b = of.alone ? a * of.of->brightness : 1;
    return Rgba{b * c.r, b * c.g, b * c.b, a * c.a};
  };
  Slant::Even even{true, true};
  const Rgba whole = now ? own(of.slant->mean(*now, {i + 0.5, l.j + 0.5}, 1, h[Cells], &even)) : Rgba{};
  std::fill_n(l.square.begin() + std::ptrdiff_t(first), each, whole);
  std::fill_n(l.even.begin() + std::ptrdiff_t(first), each, even);
  if (each == 1 || (even.light && even.cover)) return;
  // Under a disc as wide as the pixel nothing is small: where its quarters are nearly alike they do for all of their squares. A finer look
  // takes sixteen, so that what the quarters don't tell is a change.
  const std::size_t across = std::size_t(l.squares), some = std::min(across, std::size_t(h[Squares] > 0 ? 4 : 2));
  if (std::min(std::fabs(reference::at(now->stance.radius, {i + 0.5, l.j + 0.5})), now->stance.most) >= 1) {
    std::array<Rgba, 16> parts;
    double apart = 0;
    for (std::size_t m = 0; m < some * some; ++m) {
      parts[m] = own(of.slant->mean(*now, {i + (double(m % some) + 0.5) / double(some), l.j + (double(m / some) + 0.5) / double(some)}, 1.0 / double(some), h[Cells]));
      apart = std::max(apart, area::apart(parts[m], parts[0]));
    }
    if (apart <= 2 * enough_[std::size_t(l.j) * std::size_t(width_) + std::size_t(i)] / (steep_ * (1 << h[Squares]))) {
      const auto in = [&](std::size_t k) { return (2 * k + 1) * some / (2 * across); };
      for (std::size_t m = 0; m < each; ++m) l.square[first + m] = parts[in(m / across) * some + in(m % across)];
      return;
    }
  }
  const double side = 1.0 / l.squares;
  const int cells = std::min(h[Cells], std::max(0, area::Cells::kLevels - 6 - int(std::ceil(std::log2(l.squares)))));  // there are no smaller ones than a square's this many times halved
  for (std::size_t m = 0; m < each; ++m) {
    const P2 middle{i + (double(m % std::size_t(l.squares)) + 0.5) * side, l.j + (double(m / std::size_t(l.squares)) + 0.5) * side};
    l.square[first + m] = own(of.slant->mean(*now, middle, side, cells, &l.even[first + m]));
  }
}

void Spreading::prepare(Line& l, const std::uint8_t* wanted, const Halved& h) const {
  const std::size_t w = std::size_t(width_), each = std::size_t(l.squares) * std::size_t(l.squares);
  l.varies.assign(w, 0);
  l.most.assign(w, std::max({behind_[0], behind_[1], behind_[2]}));
  l.sharp.assign(slanted_.size() * w, 0);
  l.small.assign(w, 0);
  l.square.resize(slanted_.size() * w * each), l.even.resize(l.square.size());
  for (const std::size_t k : uprights_) {
    const Layer& of = set_.layers[k];
    if (!(of.blurred > 0)) continue;
    const double some = of.of->opacity * of.of->brightness;
    for (std::size_t i = 0; i < w; ++i) {
      if (wanted[i] == 0) continue;
      if (l.varies[i] == 0) l.varies[i] = !of.lit->even(l.now->backs[k], 0.5 * of.of->blur, int(i), l.j, h[Cells]);
      // From the back: a colour over what is behind it is between the two.
      const auto [most, over] = of.lit->most(l.now->backs[k], 0.5 * of.of->blur, int(i), l.j, h[Cells]);
      double& v = l.most[i];
      v = of.of->blend == Blend::Plus ? v + some * most : of.of->blend == Blend::Multiply ? v * std::max(1.0, 1 + some * most) : std::max(v, of.of->brightness * over);
    }
  }
  for (std::size_t n = 0; n < slanted_.size(); ++n) {
    const auto& now = l.now->slants[slanted_[n]];
    for (std::size_t i = 0; i < w; ++i) {
      if (wanted[i] == 0) continue;
      const P2 middle{double(i) + 0.5, l.j + 0.5};
      const double disc = now ? std::min(std::fabs(reference::at(now->stance.radius, middle)) + 0.71 * now->stance.steep(), now->stance.most) : 0;
      if (now && disc <= near_enough(h)) {
        l.sharp[n * w + i] = 1;
        l.small[i] = std::max(l.small[i], disc);
        const Row& near = now->stance.nearness;
        for (const Piece& p : l.now->pieces)  // where any fades, it changes from point to point
          if (p.plane && (reference::at(near, middle) + 0.5 * (std::fabs(near[0]) + std::fabs(near[1]))) * p.fades[1] > 1) l.varies[i] = 1;
      } else {
        squares_of(l, n, int(i), h);
      }
    }
  }
}

// Which squares take rays of their own, for the pixels in which the drawings' order may change, or one's cover may go with another's light.
void Spreading::ask(Line& l, const std::uint8_t* wanted, const Halved& h, Window::Work& work, std::vector<std::uint8_t>& put_off, std::vector<Rays::Pixel>& asked, std::vector<Rgba>& over) {
  const std::size_t w = std::size_t(width_), side = std::size_t(l.squares), each = side * side, items = world_.layers.size() + set_.by_plane.size();
  const Order& order = *l.now->order;
  std::vector<std::uint8_t> may(w, 0);
  std::vector<std::size_t> passed;
  std::vector<Shown> of(items);
  std::vector<Slant::Even> alike(items);
  bool any = false;
  for (std::size_t i = 0; i < w; ++i) {
    if (wanted[i] == 0) continue;
    bool wide = false;
    std::fill(of.begin(), of.end(), Shown{{0.5, 0.5, 0.5}, {0.5, 0.5, 0.5}});
    std::fill(alike.begin(), alike.end(), Slant::Even{false, false});
    for (std::size_t n = 0; n < slanted_.size(); ++n)
      if (l.sharp[n * w + i] != 0)
        alike[set_.layers[slanted_[n]].index] = {true, true};
      else
        wide = true;
    may[i] = wide && order.by_rays({double(i), double(l.j)}, 1, of, alike, passed, true);
    any = any || may[i] != 0;
  }
  if (!any) return;
  // What the upright layers have in each square.
  std::vector<std::vector<Rgba>> own(uprights_.size());
  std::vector<Rgba> means(w);
  const auto capture = [&](std::size_t piece, std::vector<Rgba>& to) {
    to.resize(w * each);
    l.capture = piece;
    work.cells = l.squares;
    l.now->window->row(work, h[Cells], l.j, false, may.data(), means.data(), {}, each > 1 ? to.data() : nullptr);
    if (each == 1) to = means;
    l.capture = kNone;
  };
  for (std::size_t n = 0; n < uprights_.size(); ++n)
    if (const std::size_t piece = l.now->piece_of[uprights_[n]]; piece != kNone) capture(piece, own[n]);
  std::vector<Rgba> flat;  // and what lies flat, encoded
  if (over_) capture(l.now->pieces.size() - 1, flat);
  const double part = 1.0 / l.squares;
  for (std::size_t i = 0; i < w; ++i) {
    if (may[i] == 0) continue;
    for (std::size_t n = 0; n < slanted_.size(); ++n)
      if (l.sharp[n * w + i] != 0) squares_of(l, n, int(i), h);
    for (std::size_t m = 0; m < each; ++m) {
      const P2 corner{double(i) + double(m % side) * part, l.j + double(m / side) * part};
      std::fill(of.begin(), of.end(), Shown{});
      std::fill(alike.begin(), alike.end(), Slant::Even{true, true});
      for (std::size_t n = 0; n < uprights_.size(); ++n) {
        const Layer& u = set_.layers[uprights_[n]];
        Rgba c;
        if (!own[n].empty()) c = ((1 - u.blurred) * double(each)) * own[n][i * each + m];
        if (u.blurred > 0) c = c + u.blurred * u.lit->mean(l.now->backs[uprights_[n]], 0.5 * u.of->blur, int(i), l.j, h[Cells], 2, corner, part);
        of[u.index] = shown(*u.of, c);
      }
      for (std::size_t n = 0; n < slanted_.size(); ++n) {
        const Layer& d = set_.layers[slanted_[n]];
        const std::size_t where = (n * w + i) * each + m;
        const Rgba& c = l.square[where];
        const Slant::Even same = l.sharp[n * w + i] != 0 ? Slant::Even{true, true} : l.even[where];
        const Blend blend = d.alone ? d.of->blend : Blend::Normal;
        if (d.through) {  // after the light of the same; without an alpha there is nothing of it now
          if (c.a > 0) of[d.index].through = {c.r, c.g, c.b}, alike[d.index].cover = same.light;
          continue;
        }
        alike[d.index] = same;
        for (std::size_t q = 0; q < 3; ++q) {
          const double color = q == 0 ? c.r : q == 1 ? c.g : c.b;
          of[d.index].light[q] = blend == Blend::Multiply ? 0 : color;
          of[d.index].through[q] = blend == Blend::Plus ? 1 : 1 - c.a + (blend == Blend::Multiply ? color : 0);
        }
        if (blend == Blend::Multiply) alike[d.index].cover = same.light && same.cover;
      }
      if (!order.by_rays(corner, part, of, alike, passed, true)) continue;
      asked.push_back({(std::size_t(l.j) * side + m / side) * (w * side) + i * side + m % side, of, passed});
      over.push_back(flat.empty() ? Rgba{} : double(each) * flat[i * each + m]);
      put_off[i] = 1;
    }
  }
}

// The light at point `q` of pixel i, before what is flat.
std::array<double, 3> Spreading::light(int i, std::size_t square, P2 q, const std::vector<Stack::Turn>& turns) const {
  Line& l = *line_;
  const Now& now = *l.now;
  if (!l.ray.empty())
    if (const auto it = l.ray.find(std::size_t(i) * std::size_t(l.squares) * std::size_t(l.squares) + square); it != l.ray.end()) return it->second;
  const std::size_t layers = world_.layers.size(), w = std::size_t(width_);
  l.of.assign(layers + set_.by_plane.size(), Shown{});
  for (const std::size_t k : uprights_) {
    const Layer& u = set_.layers[k];
    Rgba c;
    if (const std::size_t n = now.piece_of[k]; n != kNone) c = (1 - u.blurred) * Rgba{turns[n].c[0], turns[n].c[1], turns[n].c[2], 1 - turns[n].t[0]};
    if (u.blurred > 0) c = c + u.blurred * u.lit->mean(now.backs[k], 0.5 * u.of->blur, i, l.j, level_, 1, q, 0);
    l.of[u.index] = shown(*u.of, c);
  }
  if (!now.order) {
    std::array<double, 3> v = behind_;
    for (const Shown& s : l.of)
      for (std::size_t c = 0; c < 3; ++c) v[c] = s.light[c] + s.through[c] * v[c];
    return v;
  }
  for (std::size_t n = 0; n < slanted_.size(); ++n) {
    const Layer& d = set_.layers[slanted_[n]];
    if (l.sharp[n * w + std::size_t(i)] != 0) continue;
    const Rgba& c = l.square[(n * w + std::size_t(i)) * std::size_t(l.squares) * std::size_t(l.squares) + square];
    const Blend blend = d.alone ? d.of->blend : Blend::Normal;
    Shown& to = l.of[d.index];
    if (d.through) {
      if (c.a > 0) to.through = {c.r, c.g, c.b};
      continue;
    }
    for (std::size_t p = 0; p < 3; ++p) {
      const double color = p == 0 ? c.r : p == 1 ? c.g : c.b;
      to.light[p] = blend == Blend::Multiply ? 0 : color;
      to.through[p] = blend == Blend::Plus ? 1 : 1 - c.a + (blend == Blend::Multiply ? color : 0);
    }
  }
  const auto is_sharp = [&](std::size_t item) {
    for (std::size_t n = 0; n < slanted_.size(); ++n)
      if (set_.layers[slanted_[n]].index == item && !set_.layers[slanted_[n]].through) return l.sharp[n * w + std::size_t(i)] != 0;
    return false;
  };
  for (std::size_t n = 0; n < now.pieces.size(); ++n) {
    const Piece& p = now.pieces[n];
    if (!p.plane) continue;
    const auto& [c, t] = turns[n];
    if ((c == std::array<double, 3>{0, 0, 0} && t == std::array<double, 3>{1, 1, 1}) || !is_sharp(p.item)) continue;
    double left = 1;
    if (const double near = reference::at(p.nearness, q); near > 0) left = 1 / near <= p.fades[0] ? 0 : 1 / near >= p.fades[1] ? 1 : (1 / near - p.fades[0]) / (p.fades[1] - p.fades[0]);
    Shown& to = l.of[p.item];
    for (std::size_t k = 0; k < 3; ++k) {
      const double by = 1 - left * (1 - t[k]);
      to.light[k] = left * c[k] + by * to.light[k], to.through[k] *= by;
    }
  }
  l.near.assign(set_.by_plane.size(), 0);
  for (std::size_t d = 0; d < l.near.size(); ++d)
    if (now.nearness[d]) l.near[d] = reference::at(*now.nearness[d], q);
  return now.order->by_ray(l.of, l.near, behind_);
}

Rgba Spreading::point(P2 middle, P2 q, const std::vector<Stack::Turn>& of) const {
  const Line& l = *line_;
  if (l.capture != kNone) return {of[l.capture].c[0], of[l.capture].c[1], of[l.capture].c[2], 1 - of[l.capture].t[0]};
  const int i = int(middle.x);
  const auto square = [&](double v) { return std::size_t(std::clamp(int(v * l.squares), 0, l.squares - 1)); };
  std::array<double, 3> v = light(i, square(q.y - l.j) * std::size_t(l.squares) + square(q.x - i), q, of);
  if (over_) v = under(v, {of.back().c[0], of.back().c[1], of.back().c[2], 1 - of.back().t[0]});
  const Rgba out = gives_[l.gives].of(v);
  if (std::size_t(i) < l.ends.size()) {
    auto& [least, most] = line_->ends[std::size_t(i)];
    least = {std::min(least.r, out.r), std::min(least.g, out.g), std::min(least.b, out.b), std::min(least.a, out.a)};
    most = {std::max(most.r, out.r), std::max(most.g, out.g), std::max(most.b, out.b), std::max(most.a, out.a)};
  }
  return out;
}

Spreading::Drawn Spreading::render(const Halved& h, const std::vector<std::uint8_t>& wanted) {
  const std::size_t w = std::size_t(width_), pixels = w * std::size_t(height_), parts = std::size_t(cells_) * std::size_t(cells_);
  const int moments = set_.moves ? set_.moments << h[Time] : 1, squares = this->squares(h);
  const std::size_t each = std::size_t(squares) * std::size_t(squares);
  took.resize(pixels), unsure.resize(pixels);
  level_ = h[Cells];
  Drawn out;
  out.mean.assign(pixels * values_, 0);
  if (parts > 1) out.parts.assign(pixels * parts * values_, 0);
  if (lens_) out.small.assign(pixels * values_, 0);
  // Of the pixels with rays: what each part of the places of the lens gives by itself, and all of them together.
  constexpr std::size_t kParts = Rays::kParts;
  std::unordered_map<std::size_t, std::vector<double>> by_part;
  const auto draw = [&](Line& l, Window::Work& work, const std::uint8_t* open) {
    std::vector<double> loose(w);
    std::vector<Rgba> means(w), in(squares > 1 ? w * each : 0);
    const std::size_t at = std::size_t(l.j) * w;
    for (std::size_t i = 0; i < w; ++i) loose[i] = enough_[at + i] * 255 / 0.25;  // the part of what is enough that it may be of a picture's code
    work.cells = squares;
    for (std::size_t g = 0; g < gives_.size(); ++g) {
      l.gives = g;
      if (std::any_of(l.small.begin(), l.small.end(), [](double v) { return v > 0; }))
        l.ends.assign(w, {Rgba{INFINITY, INFINITY, INFINITY, INFINITY}, Rgba{-INFINITY, -INFINITY, -INFINITY, -INFINITY}});
      l.now->window->row(work, h[Cells], l.j, false, open, means.data(), [&](int i) { unsure[at + std::size_t(i)] = 1; }, in.empty() ? nullptr : in.data(), loose.data());
      for (std::size_t i = 0; i < w; ++i) {
        if (open[i] == 0) continue;
        const double v[4] = {means[i].r, means[i].g, means[i].b, means[i].a};
        for (std::size_t q = 0; q < 4; ++q) out.mean[(at + i) * values_ + g * 4 + q] += v[q] / moments;
        if (l.small[i] > 0) {  // on either side of an edge as far as the disc reaches, and an edge or two through the pixel
          const Rgba &a = l.ends[i][0], &b = l.ends[i][1];
          const double by[4] = {b.r - a.r, b.g - a.g, b.b - a.b, b.a - a.a};
          for (std::size_t q = 0; q < 4; ++q)
            if (by[q] > 0) out.small[(at + i) * values_ + g * 4 + q] += 2 * l.small[i] * by[q] / moments;
        }
        for (std::size_t m = 0; parts > 1 && m < each; ++m) {
          const std::size_t x = m % std::size_t(squares) * std::size_t(cells_) / std::size_t(squares), y = m / std::size_t(squares) * std::size_t(cells_) / std::size_t(squares);
          const Rgba& c = in[i * each + m];
          const double u[4] = {c.r, c.g, c.b, c.a};
          for (std::size_t q = 0; q < 4; ++q) out.parts[((at + i) * parts + y * std::size_t(cells_) + x) * values_ + g * 4 + q] += float(u[q] / moments);
        }
      }
    }
  };
  for (int moment = 0; moment < moments; ++moment) {
    const std::unique_ptr<Now> now = at(set_.moves ? (moment + 0.5) / moments : 0.5, h);
    // Some rows at a time: as many as may ask for so many squares, each of which is held until the rays are cast.
    for (int from = 0, upto = 0; from < height_; from = upto) {
      constexpr std::size_t kMost = 4000000;
      for (std::size_t many = 0; upto < height_; ++upto) {
        const auto row = wanted.begin() + std::ptrdiff_t(std::size_t(upto) * w);
        many += lens_ ? std::size_t(std::count_if(row, row + std::ptrdiff_t(w), [](std::uint8_t v) { return v != 0; })) * each : 0;
        if (upto > from && many > kMost) break;
      }
      std::vector<std::vector<Rays::Pixel>> asked(static_cast<std::size_t>(upto - from));
      std::vector<std::vector<Rgba>> over(asked.size());
      std::vector<std::vector<std::uint8_t>> put_off(asked.size());
      const auto first = [&](int row) {
        const int j = from + row;
        std::vector<std::uint8_t> open(wanted.begin() + std::ptrdiff_t(std::size_t(j) * w), wanted.begin() + std::ptrdiff_t((std::size_t(j) + 1) * w));
        if (std::none_of(open.begin(), open.end(), [](std::uint8_t v) { return v != 0; })) return;
        Line l;
        l.now = now.get(), l.j = j, l.squares = squares;
        line_ = &l;
        Window::Work work(*now->window);
        prepare(l, open.data(), h);
        if (lens_) {
          auto& later = put_off[std::size_t(row)];
          later.assign(w, 0);
          ask(l, open.data(), h, work, later, asked[std::size_t(row)], over[std::size_t(row)]);
          bool any = false;
          for (std::size_t i = 0; i < w; ++i)
            if (later[i] != 0) open[i] = 0, took[std::size_t(j) * w + i] = 1, any = true;
          if (!any) later.clear();
        }
        draw(l, work, open.data());
      };
      if (upto - from == height_)
        area::parallel_for_rows(height_, options_.threads, first);
      else
        area::parallel_for(upto - from, options_.threads, first);
      std::vector<Rays::Pixel> all;
      std::vector<Rgba> flat;
      for (std::size_t row = 0; row < asked.size(); ++row) {
        std::move(asked[row].begin(), asked[row].end(), std::back_inserter(all)), asked[row] = {};
        flat.insert(flat.end(), over[row].begin(), over[row].end()), over[row] = {};
      }
      if (all.empty()) continue;
      const std::vector<double> met = rays_->light(*now->order, now->stances, now->s, moment, moments, all, behind_, h[RayCells], h[Places], false, options_.threads, squares);
      std::vector<std::unordered_map<std::size_t, std::array<double, 3>>> ray(static_cast<std::size_t>(upto - from));  // by row
      for (std::size_t k = 0; k < all.size(); ++k) {
        const std::size_t across = w * std::size_t(squares), x = all[k].at % across, y = all[k].at / across, i = x / std::size_t(squares), j = y / std::size_t(squares);
        std::array<double, 3> mean{0, 0, 0};
        std::vector<double>& to = by_part[j * w + i];
        to.resize((kParts + 1) * values_);
        const auto give = [&](std::size_t n, const std::array<double, 3>& v) {
          for (std::size_t g = 0; g < gives_.size(); ++g) {
            const Rgba c = gives_[g].of(under(v, flat[k]));
            const double u[4] = {c.r, c.g, c.b, c.a};
            for (std::size_t q = 0; q < 4; ++q) to[n * values_ + g * 4 + q] += u[q] / (double(each) * moments);
          }
        };
        for (std::size_t n = 0; n < kParts; ++n) {
          const double* v = &met[(k * kParts + n) * 3];
          for (std::size_t q = 0; q < 3; ++q) mean[q] += v[q] / double(kParts);
          give(n, {v[0], v[1], v[2]});
        }
        give(kParts, mean);
        ray[j - std::size_t(from)][i * each + y % std::size_t(squares) * std::size_t(squares) + x % std::size_t(squares)] = mean;
      }
      area::parallel_for(upto - from, options_.threads, [&](int row) {
        const int j = from + row;
        if (put_off[std::size_t(row)].empty()) return;
        Line l;
        l.now = now.get(), l.j = j, l.squares = squares, l.ray = std::move(ray[std::size_t(row)]);
        line_ = &l;
        Window::Work work(*now->window);
        prepare(l, put_off[std::size_t(row)].data(), h);
        draw(l, work, put_off[std::size_t(row)].data());
      });
    }
  }
  if (!by_part.empty()) out.places.assign(pixels * values_, 0);
  for (const auto& [p, of] : by_part)
    for (std::size_t v = 0; v < values_; ++v) {
      double mean = 0, squared = 0;
      for (std::size_t n = 0; n < kParts; ++n) mean += of[n * values_ + v] / double(kParts);
      for (std::size_t n = 0; n < kParts; ++n) squared += std::pow(of[n * values_ + v] - mean, 2);
      // As far as chance leaves the mean of so many, twice; and what is not linear is off for few places by what falls with their number: by
      // three times as much more for a part of them.
      out.places[p * values_ + v] = 2 * std::sqrt(squared / double(kParts * (kParts - 1))) + std::fabs(mean - of[kParts * values_ + v]) / double(kParts - 1);
    }
  return out;
}

}  // namespace

LayersGiven give_layers(const World& world, const Picture& over, const std::vector<Gives>& gives, int cells, const std::vector<double>& enough,
                        double steep, OverlayOptions options, const std::uint8_t* only) {
  Spreading s(world, over, gives, cells, enough, steep, options);
  const int width = world.width, height = world.height;
  const std::size_t pixels = std::size_t(width) * std::size_t(height), values = s.values(), parts = std::size_t(cells) * std::size_t(cells);
  std::vector<std::uint8_t> wanted(pixels, 1);
  if (only != nullptr) std::copy_n(only, pixels, wanted.begin());

  // As draw_layers does it: a value is as if all were halved once more than at `at`, by what each alone changes; its error is the sum of those
  // changes, each the largest in it and the pixels beside it.
  const std::array<bool, kThings> counts{s.set().moves, true, s.lens(), s.lens(), s.lens()};
  Halved at{};
  Spreading::Drawn base = s.render(at, wanted);
  std::array<Spreading::Drawn, kThings> next;
  std::array<std::vector<float>, kThings> change, size;  // of each number, with its sign; and how much of it that leaves open
  std::array<std::vector<std::uint8_t>, kThings> halved;  // so often when it was seen
  for (std::size_t n = 0; n < kThings; ++n)
    if (counts[n]) change[n].assign(pixels * values, 0), size[n].assign(pixels * values, 0), halved[n].assign(pixels, 0);
  // Light that goes from one part of a pixel to another changes what comes of it elsewhere by its way against the narrowest width, which is as wide
  // as five parts (UnderFinish::cells): so much of it at most.
  const double matters = std::min(1.0, 0.12 * cells);
  std::vector<double> is(pixels * values, 0), sum(is), off(is);
  std::vector<float> in(parts > 1 ? pixels * parts * values : 0, 0);
  while (true) {
    for (std::size_t n = 0; n < kThings; ++n) {
      if (!counts[n]) continue;
      if (n != Places) {
        Halved h = at;
        ++h[n];
        std::vector<std::uint8_t> asked = wanted;
        if (n == RayCells)  // nothing else changes by them
          for (std::size_t p = 0; p < pixels; ++p) asked[p] = asked[p] != 0 && s.took[p] != 0;
        if (std::none_of(asked.begin(), asked.end(), [](std::uint8_t v) { return v != 0; })) {
          next[n] = base;
        } else {
          next[n] = s.render(h, asked);
          if (n == RayCells)
            for (std::size_t p = 0; p < pixels; ++p)
              if (asked[p] == 0) {
                std::copy_n(&base.mean[p * values], values, &next[n].mean[p * values]);
                if (parts > 1) std::copy_n(&base.parts[p * parts * values], parts * values, &next[n].parts[p * parts * values]);
              }
        }
      }
      for (std::size_t p = 0; p < pixels; ++p) {
        if (wanted[p] == 0) continue;
        halved[n][p] = std::uint8_t(at[n]);
        for (std::size_t v = 0; v < values; ++v) {
          const std::size_t to = p * values + v;
          if (n == Places) {
            size[n][to] = base.places.empty() ? 0.0F : float(base.places[to]);
            continue;
          }
          const double by = next[n].mean[to] - base.mean[to];
          double all = 0;
          for (std::size_t m = 0; parts > 1 && m < parts; ++m) all += std::fabs(double(next[n].parts[(p * parts + m) * values + v]) - double(base.parts[(p * parts + m) * values + v]));
          change[n][to] = float(by);
          size[n][to] = float(std::max(std::fabs(by), matters * all) + (n == Squares ? next[n].small[to] : 0));
        }
      }
    }
    std::array<bool, kThings> halve{};
    bool more = false;
    for (std::size_t p = 0; p < pixels; ++p) {
      if (wanted[p] == 0) continue;
      const int x = int(p % std::size_t(width)), y = int(p / std::size_t(width));
      std::array<double, kThings> most{};  // of what is enough
      double worst = 0;
      for (std::size_t v = 0; v < values; ++v) {
        double all = 0, signs = 0;
        for (std::size_t n = 0; n < kThings; ++n) {
          if (!counts[n]) continue;
          double large = 0;
          for (int j = std::max(0, y - 1); j <= std::min(height - 1, y + 1); ++j)
            for (int i = std::max(0, x - 1); i <= std::min(width - 1, x + 1); ++i) {
              const std::size_t q = std::size_t(j) * std::size_t(width) + std::size_t(i);
              if (only == nullptr || only[q] != 0) large = std::max(large, std::ldexp(double(size[n][q * values + v]), int(halved[n][q]) - at[n]));
            }
          if (n != Places) signs += double(change[n][p * values + v]);
          if (!std::isfinite(large)) large = 1;
          all += large;
          most[n] = std::max(most[n], large / enough[p]);
        }
        const std::size_t to = p * values + v;
        is[to] = base.mean[to] + signs, sum[to] = signs;
        off[to] = s.unsure[p] != 0 ? std::max(1.0, std::fabs(is[to])) : all;
        worst = std::max(worst, all / enough[p]);
        for (std::size_t m = (p * parts) * values + v; parts > 1 && m < (p + 1) * parts * values; m += values) {
          double part = double(base.parts[m]);
          for (std::size_t n = 0; n < kThings; ++n)
            if (counts[n] && n != Places) part += double(next[n].parts[m]) - double(base.parts[m]);
          in[m] = float(part);
        }
      }
      if (worst <= 1 || s.unsure[p] != 0) {
        wanted[p] = 0;
        continue;
      }
      more = true;
      for (std::size_t n = 0; n < kThings; ++n) halve[n] = halve[n] || most[n] > 0.25;
    }
    for (std::size_t n = 0; n < kThings; ++n) halve[n] = halve[n] && at[n] + 1 < (n == Squares ? std::min(s.most_squares(), options.max_level) : std::max(1, options.max_level));
    const auto many = std::count(halve.begin(), halve.end(), true);
    if (!more || many == 0) break;
    for (std::size_t n = 0; n < kThings; ++n) at[n] += halve[n];
    if (many == 1 && !halve[Places])
      base = std::move(next[std::size_t(std::find(halve.begin(), halve.end(), true) - halve.begin())]);
    else
      base = s.render(at, wanted);
  }

  LayersGiven out;
  out.moments = s.set().moves ? s.set().moments << (at[Time] + 1) : 1;
  out.by_ray = std::move(s.took);
  for (std::size_t g = 0; g < gives.size(); ++g) {
    LayersGiven::Means& to = out.of.emplace_back();
    const auto take = [&](const auto& from, auto& to_, std::size_t many) {
      to_.resize(many * 4);
      for (std::size_t p = 0; p < many; ++p)
        for (std::size_t q = 0; q < 4; ++q) to_[p * 4 + q] = std::remove_reference_t<decltype(to_[0])>(from[p * values + g * 4 + q]);
    };
    take(is, to.mean, pixels), take(sum, to.change, pixels), take(off, to.off, pixels);
    if (parts > 1) take(in, to.parts, pixels * parts); else take(is, to.parts, pixels);
  }
  return out;
}

}  // namespace palladion::reference
