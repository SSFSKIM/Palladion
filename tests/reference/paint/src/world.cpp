#include "palladion/reference/world.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>
#include <optional>

#include "area.h"
#include "layers.h"
#include "order.h"
#include "rays.h"
#include "slant.h"

namespace palladion::reference {
namespace {

using area::Ready;
using area::Window;
using area::operator+;
using area::operator*;
using layers::Affine;
using layers::Layer;
using layers::inverse;
using layers::plane_of;

// ---- a sharp layer: the picture's pixels where a map lays it down ------------------------------------------------

class Laid {
 public:
  Laid(const std::shared_ptr<const Ready>& picture, const Affine& to, const Affine& back, int width, int height, int level) {
    OverlayOptions options;
    options.threads = 1;
    window_ = std::make_unique<Window>(std::make_shared<const Ready>(layers::laid(*picture, back, width, height)), options);
    const std::vector<Region>& regions = picture->picture.regions;
    auto made = std::make_unique<Window::Level>();
    made->outlines.resize(regions.size());
    for (std::size_t r = 0; r < regions.size(); ++r) {
      made->outlines[r].edges = layers::laid(regions[r], to, back, width, height, level);
      made->outlines[r].index(height);
    }
    window_->levels[level] = std::move(made);
  }
  const Window& window() const { return *window_; }

 private:
  std::unique_ptr<Window> window_;
};

// Of one that stands still, at one level: its pixels, and which are there.
struct Still {
  std::vector<Rgba> kept;
  std::vector<std::uint8_t> there;
  std::vector<Slant::Even> even;  // and of one on a plane whether all of a pixel is the same
};

}  // namespace

std::array<double, 6> seen_at(const WorldLayer& layer, double s) {
  std::array<double, 6> m;
  for (std::size_t k = 0; k < 6; ++k)
    m[k] = layer.seen[0][k] * (1 - s) * (1 - 2 * s) + layer.seen[1][k] * 4 * s * (1 - s) + layer.seen[2][k] * s * (2 * s - 1);
  return m;
}

double blurred_part(double blur) { return std::clamp(blur / 0.7 - 1, 0.0, 1.0); }

bool adds_light(const Picture& p) {
  const auto masked = [&](std::uint32_t g) {
    for (; g != 0; g = p.groups[g].parent)
      if (p.groups[g].is_mask) return true;
    return p.groups[0].is_mask;
  };
  for (std::uint32_t g = 0; g < p.groups.size(); ++g)
    if (p.groups[g].blend == Blend::Plus && !masked(g)) return true;
  return std::any_of(p.draws.begin(), p.draws.end(), [&](const Draw& d) { return !masked(d.group) && d.paint.source && adds_light(*d.paint.source); });
}

WorldImage draw_layers(const World& world, OverlayOptions options, const std::uint8_t* only) {
  const int width = world.width, height = world.height;
  const std::size_t pixels = std::size_t(width) * std::size_t(height);
  layers::Set set(world);
  std::vector<Layer>& layers = set.layers;
  std::vector<Still> still(layers.size());
  const auto& by_plane = set.by_plane;
  const bool planes = set.planes;

  WorldImage out;
  out.width = width;
  out.height = height;
  out.light.assign(pixels * 3, 0);
  out.error.assign(pixels * 3, 0);
  out.level.assign(pixels, 0);
  std::vector<std::uint8_t> wanted(pixels, 1), unsure(pixels, 0);
  // With the pixels asked for, those beside them, whose changes count for them too.
  const auto beside = [&](std::size_t p, auto&& fn) {  // p itself and the eight about it
    const int x = int(p % std::size_t(width)), y = int(p / std::size_t(width));
    for (int j = std::max(0, y - 1); j <= std::min(height - 1, y + 1); ++j)
      for (int i = std::max(0, x - 1); i <= std::min(width - 1, x + 1); ++i) fn(std::size_t(j) * std::size_t(width) + std::size_t(i));
  };
  if (only != nullptr) {
    std::fill(wanted.begin(), wanted.end(), std::uint8_t(0));
    for (std::size_t p = 0; p < pixels; ++p)
      if (only[p] != 0) beside(p, [&](std::size_t q) { wanted[q] = 1; });
  }
  const std::array<double, 3> behind{area::decoded(world.background[0]), area::decoded(world.background[1]), area::decoded(world.background[2])};
  const int first = set.moments;
  const bool moves = set.moves;
  std::optional<Rays> by_ray;
  if (planes) by_ray.emplace(world, by_plane, std::move(set.each));
  // The pixels that took rays of their own, at any moment.
  std::vector<std::uint8_t> took(planes ? pixels : 0, 0);
  std::vector<double> off(planes ? pixels : 0, 0);  // of a pixel's order, what no halving takes away

  // Five things are halved, each on its own: the time between moments, the cells and chords, the distance of the points of a
  // pixel that a disc is taken about, the cells and chords of Rays, and what the places of the lens stand for that it looks
  // through. The light of the pixels in `wanted`, so many times halved:
  constexpr std::size_t kThings = 5;
  using Halved = std::array<int, kThings>;
  enum { Time, Cells, Points, RayCells, Places };
  Halved kept{-1, -1, -1, -1, -1};
  struct Drawn {
    std::vector<double> light;
    std::vector<double> places;  // in codes, how far the light may be from that of all places of the lens; empty without planes
    std::vector<double> first;   // the light by the first part of those places; empty where it is `light`
  };
  const auto render = [&](const Halved& h, bool one_part = false) -> Drawn {
    const int moments = moves ? first << h[Time] : 1;
    std::vector<double> light(pixels * 3, 0);
    const bool again = kept[Cells] != h[Cells] || kept[Points] != h[Points];
    kept = h;
    for (std::size_t k = 0; k < layers.size(); ++k) {
      if (layers[k].moves || !again) continue;
      still[k].kept.resize(pixels);
      if (layers[k].slant) still[k].even.resize(pixels);
      still[k].there.assign(pixels, 0);
    }
    std::vector<std::unique_ptr<Laid>> laid(layers.size());
    std::vector<Affine> backs(layers.size());
    std::vector<std::optional<Stance>> stances(world.layers.size());
    std::vector<std::optional<Slant::Now>> slants(layers.size());
    std::vector<double> rays(off.size(), 0);
    constexpr std::size_t parts = Rays::kParts;
    std::vector<double> by_part(planes ? pixels * 3 * parts : 0, 0);  // of the pixels with rays of their own, over all moments
    for (int moment = 0; moment < moments; ++moment) {
      const double s = moves ? (moment + 0.5) / moments : 0.5;
      std::optional<Order> order;
      if (planes) {
        for (std::size_t k = 0; k < world.layers.size(); ++k) {
          if (world.layers[k].leans()) stances[k] = Stance::at(plane_of(world, world.layers[k]), s);
        }
        order.emplace(world, by_plane, stances, s);
      }
      area::parallel_for(int(layers.size()), options.threads, [&](int k) {
        const Layer& l = layers[std::size_t(k)];
        if (moment > 0 && !l.moves) return;
        if (l.slant) {
          slants[std::size_t(k)] = l.slant->at(s);
          return;
        }
        const Affine to = l.moves ? seen_at(*l.of, s) : l.of->seen[1];
        const auto back = inverse(to);
        if (!back) throw Refused("node " + std::to_string(l.of->node) + ": a layer in the world that turns through its own edge");
        backs[std::size_t(k)] = *back;
        if (l.blurred < 1) laid[std::size_t(k)] = std::make_unique<Laid>(l.ready, to, *back, width, height, h[Cells]);
      });
      std::vector<std::vector<Rays::Pixel>> asked(planes ? std::size_t(height) : 0);  // by row
      area::parallel_for_rows(height, options.threads, [&](int j) {
        const std::size_t at = std::size_t(j) * std::size_t(width), w = std::size_t(width);
        std::vector<std::uint8_t> open(wanted.begin() + std::ptrdiff_t(at), wanted.begin() + std::ptrdiff_t(at + w));
        if (std::none_of(open.begin(), open.end(), [](std::uint8_t v) { return v != 0; })) return;
        std::vector<Rgba> line(w);
        std::vector<std::array<double, 3>> sum(w, {0, 0, 0}), left(w, {1, 1, 1});
        std::vector<std::uint8_t> need;
        std::vector<Rgba> all(planes ? layers.size() * w : 0);  // of the row, by layer
        std::vector<Slant::Even> even(all.size(), {true, true});
        for (std::size_t k = layers.size(); k-- > 0;) {
          const Layer& l = layers[k];
          Rgba* v = line.data();
          need = open;
          if (!l.moves) {
            v = &still[k].kept[at];
            for (std::size_t i = 0; i < w; ++i) {
              need[i] = open[i] != 0 && still[k].there[at + i] == 0;
              still[k].there[at + i] |= open[i];
            }
          }
          if (std::any_of(need.begin(), need.end(), [](std::uint8_t n) { return n != 0; })) {
            std::vector<Rgba> sharp;
            if (!l.slant && l.blurred < 1) {
              sharp.resize(w);
              const Window& window = laid[k]->window();
              Window::Work work(window);
              window.row(work, h[Cells], j, false, need.data(), sharp.data(), [&](int i) { unsure[at + std::size_t(i)] = 1; });
            }
            for (std::size_t i = 0; i < w; ++i) {
              if (need[i] == 0) continue;
              Rgba c;
              if (l.slant) {
                if (slants[k]) c = l.slant->mean(*slants[k], {double(i) + 0.5, j + 0.5}, 1, h[Cells], &even[k * w + i]);
                if (!l.moves) still[k].even[at + i] = even[k * w + i];
              } else if (l.blurred < 1) {
                c = (1 - l.blurred) * area::layer_light(sharp[i], l.plus);
              }
              if (l.blurred > 0) c = c + l.blurred * l.lit->mean(backs[k], 0.5 * l.of->blur, int(i), j, h[Cells], l.points << h[Points]);
              const double a = l.alone ? l.of->opacity : 1, b = l.alone ? a * l.of->brightness : 1;
              v[i] = {b * c.r, b * c.g, b * c.b, a * c.a};
            }
          }
          if (planes) {
            std::copy_n(v, w, &all[k * w]);
            if (l.slant && !l.moves) std::copy_n(&still[k].even[at], w, &even[k * w]);
            continue;
          }
          for (std::size_t i = 0; i < w; ++i) {
            if (open[i] == 0) continue;
            const double c[3] = {v[i].r, v[i].g, v[i].b};
            bool shut = true;
            for (std::size_t q = 0; q < 3; ++q) {
              if (l.of->blend != Blend::Multiply) sum[i][q] += left[i][q] * c[q];
              if (l.of->blend != Blend::Plus) left[i][q] *= 1 - v[i].a + (l.of->blend == Blend::Multiply ? c[q] : 0);
              shut = shut && left[i][q] == 0;
            }
            if (shut) open[i] = 0;
          }
        }
        if (planes) {
          std::vector<Shown> of(world.layers.size() + by_plane.size());
          std::vector<Slant::Even> alike(of.size());
          std::vector<std::size_t> passed;
          for (std::size_t i = 0; i < w; ++i) {
            if (open[i] == 0) continue;
            for (std::size_t k = 0; k < layers.size(); ++k) {
              const Layer& l = layers[k];
              const Rgba& c = all[k * w + i];
              Shown& is = of[l.index];
              const std::array<double, 3> color{c.r, c.g, c.b};
              const Blend blend = l.alone ? l.of->blend : Blend::Normal;
              const Slant::Even& same = even[k * w + i];
              if (!l.through) alike[l.index] = same;
              if (blend == Blend::Multiply) alike[l.index].cover = same.light && same.cover;
              if (l.through) {  // it comes after the light of the same; without an alpha there is nothing of it now
                if (c.a > 0) is.through = color, alike[l.index].cover = same.light;
              } else if (blend == Blend::Multiply) {
                for (std::size_t q = 0; q < 3; ++q) is.light[q] = 0, is.through[q] = 1 - c.a + color[q];
              } else {
                is.light = color, is.through.fill(blend == Blend::Plus ? 1 : 1 - c.a);
              }
            }
            left[i] = {0, 0, 0};
            if (order->by_rays({double(i), double(j)}, 1, of, alike, passed)) {
              asked[std::size_t(j)].push_back({at + i, of, passed});
              took[at + i] = 1;
            } else {
              sum[i] = order->light(int(i), j, of, behind, rays[at + i]);
            }
          }
        }
        for (std::size_t i = 0; i < w; ++i)
          for (std::size_t q = 0; q < 3; ++q) light[(at + i) * 3 + q] += (sum[i][q] + left[i][q] * behind[q]) / moments;
      });
      std::vector<Rays::Pixel> all;
      for (auto& row : asked) std::move(row.begin(), row.end(), std::back_inserter(all));
      if (all.empty()) continue;
      const std::vector<double> met = by_ray->light(*order, stances, s, moment, moments, all, behind, h[RayCells], h[Places], one_part, options.threads);
      for (std::size_t k = 0; k < all.size(); ++k)
        for (std::size_t v = 0; v < 3 * parts; ++v) by_part[all[k].at * 3 * parts + v] += met[k * 3 * parts + v] / moments;
    }
    for (std::size_t p = 0; p < off.size(); ++p) off[p] = std::max(off[p], rays[p] / moments);
    std::vector<double> places(off.size(), 0), first = light;
    for (std::size_t p = 0; p < places.size(); ++p)
      for (std::size_t q = 0; q < 3; ++q) {
        double mean = 0, squares = 0;
        first[p * 3 + q] += by_part[p * parts * 3 + q];
        for (std::size_t k = 0; k < parts; ++k) mean += by_part[(p * parts + k) * 3 + q] / double(parts);
        for (std::size_t k = 0; k < parts; ++k) squares += std::pow(by_part[(p * parts + k) * 3 + q] - mean, 2);
        double& v = light[p * 3 + q];
        // Twice what the mean of so many parts would be off by if each were off as it likes; evenly spread they are nearer.
        const double by = 2 * std::sqrt(squares / double(parts * (parts - 1)));
        if (by > 0) places[p] = std::max(places[p], 255 * (area::encoded(v + mean + by) - area::encoded(std::max(0.0, v + mean - by))) / 2);
        v += mean;
      }
    if (planes && one_part) return {std::move(first), {}, {}};
    if (!planes) first.clear();
    return {std::move(light), std::move(places), std::move(first)};
  };

  // A pixel's value is as if all of them were halved once more than at `at`, by what each of them alone changes; its error is
  // the sum of those changes, and of how far the places of the lens let it be, each the largest in it and the pixels beside it: a change goes from too light to too dark
  // somewhere, and is 0 there without being right. What still changes too much is halved for good, for the pixels where any does.
  const bool lens = std::any_of(layers.begin(), layers.end(), [](const Layer& l) { return l.blurred > 0; });
  const bool looks_through = std::any_of(world.layers.begin(), world.layers.end(), [](const WorldLayer& l) { return l.leans() && l.plane->lens > 0; });
  const std::array<bool, kThings> counts{moves, true, lens, planes, looks_through};
  Halved at{};
  Drawn base = render(at);
  std::array<Drawn, kThings> next;                     // with each halved once more, but for the places of the lens
  std::array<std::vector<double>, kThings> change;     // what that changes, of each pixel as it was last seen
  struct Codes {
    double most = 0;
    int halved = 0;  // so often when it was seen
  };
  std::array<std::vector<Codes>, kThings> codes;
  std::array<bool, kThings> stale = counts;
  std::vector<std::uint8_t> looked = took;
  std::fill(looked.begin(), looked.end(), std::uint8_t(0));
  while (true) {
    for (std::size_t n = 0; n < kThings; ++n) {
      if (n == RayCells && counts[n])  // those that have come to take rays since they were last looked at
        for (std::size_t p = 0; p < pixels; ++p) stale[n] = stale[n] || (wanted[p] != 0 && took[p] > looked[p]);
      if (!stale[n] || n == Places) continue;
      Halved h = at;
      ++h[n];
      // What smaller cells change is alike for all places of the lens: a part of them tells it.
      const bool one_part = (n == Cells || n == RayCells) && counts[Places];
      if (n == RayCells) {  // of those pixels alone; nothing else changes by them
        looked = took;
        std::vector<std::uint8_t> asked = wanted;
        for (std::size_t p = 0; p < pixels; ++p) asked[p] = asked[p] != 0 && took[p] != 0;
        std::swap(wanted, asked);
        if (std::any_of(wanted.begin(), wanted.end(), [](std::uint8_t v) { return v != 0; })) next[n] = render(h, one_part);
        std::swap(wanted, asked);
        next[n].light.resize(pixels * 3);
        for (std::size_t p = 0; p < pixels; ++p)
          if (took[p] == 0) std::copy_n(&(one_part ? base.first : base.light)[p * 3], 3, &next[n].light[p * 3]);
      } else {
        next[n] = render(h, one_part);
      }
      const std::vector<double>& before = one_part ? base.first : base.light;
      change[n].resize(pixels * 3);
      codes[n].resize(pixels);
      for (std::size_t p = 0; p < pixels; ++p) {
        if (wanted[p] == 0) continue;
        codes[n][p] = {0, at[n]};
        for (std::size_t v = p * 3; v < p * 3 + 3; ++v) {
          change[n][v] = next[n].light[v] - before[v];
          const double c = 255 * std::fabs(area::encoded(next[n].light[v]) - area::encoded(before[v]));
          codes[n][p].most = std::max(codes[n][p].most, c <= 255 ? c : 255);  // no NaN is
        }
      }
    }
    if (counts[Places]) {
      codes[Places].resize(pixels);
      for (std::size_t p = 0; p < pixels; ++p) {
        if (wanted[p] == 0) continue;
        codes[Places][p] = {std::min(base.places[p], 255.0), at[Places]};
        // The finer time has places of its own, and pixels in which it alone asks the rays.
        if (counts[Time]) codes[Places][p].most = std::max(codes[Places][p].most, std::min(next[Time].places[p], 255.0));
      }
    }
    if (only != nullptr)
      for (std::size_t p = 0; p < pixels; ++p) wanted[p] = wanted[p] != 0 && only[p] != 0;
    std::array<bool, kThings> halve{};
    bool more = false;
    for (std::size_t p = 0; p < pixels; ++p) {
      if (wanted[p] == 0) continue;
      std::array<double, kThings> most{};
      for (std::size_t n = 0; n < kThings; ++n)
        if (counts[n])  // one beside it that is no longer halved with it changes by half as much each time, or less
          beside(p, [&](std::size_t q) { most[n] = std::max(most[n], std::ldexp(codes[n][q].most, codes[n][q].halved - at[n])); });
      const double worst = std::min(std::accumulate(most.begin(), most.end(), 0.0), 255.0);
      for (std::size_t v = p * 3; v < p * 3 + 3; ++v) {
        double is = base.light[v];
        for (std::size_t n = 0; n < kThings; ++n)
          if (counts[n] && n != Places) is += change[n][v];
        out.light[v] = std::max(is, 0.0);
        out.error[v] = unsure[p] == 0 ? float(worst + (planes ? off[p] : 0)) : 255.0F;
      }
      out.level[p] = std::uint8_t(1 + *std::max_element(at.begin(), at.end()));
      if (worst <= options.tolerance_codes - (planes ? std::min(off[p], options.tolerance_codes / 2) : 0) || unsure[p] != 0) {
        wanted[p] = 0;
        continue;
      }
      more = true;
      for (std::size_t n = 0; n < kThings; ++n) halve[n] = halve[n] || most[n] > options.tolerance_codes / 4;
    }
    for (std::size_t n = 0; n < kThings; ++n) halve[n] = halve[n] && at[n] + 1 < std::max(1, options.max_level);
    const auto many = std::count(halve.begin(), halve.end(), true);
    if (!more || many == 0) break;
    for (std::size_t n = 0; n < kThings; ++n) at[n] += halve[n];
    if (many == 1 && !halve[Places] && !halve[RayCells] && !(halve[Cells] && counts[Places]))
      base = std::move(next[std::size_t(std::find(halve.begin(), halve.end(), true) - halve.begin())]);  // whose places are empty then
    else
      base = render(at);
    stale = halve;
    stale[Time] = counts[Time] && (halve[Time] || halve[Places]);
  }
  if (moves) out.moments = first << (at[Time] + 1);
  out.by_ray = std::move(took);
  return out;
}

}  // namespace palladion::reference
