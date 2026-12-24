#include "world_reference.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <numbers>
#include <span>
#include <stdexcept>
#include <thread>

#include "palladion/render/coverage2d/transfer.h"
#include "palladion/scene/compose.h"

namespace palladion::render::coverage2d {
namespace {

using Light = std::array<double, 4>;  // premultiplied, and the alpha

/// The map at `u` of the shutter, 0 as it opens and 1 as it closes.
scene::OverlayHeader map_at(const std::vector<scene::OverlayHeader>& seen, double u) {
  if (seen.size() == 1) return seen[0];
  if (seen.size() != 3) throw std::invalid_argument("world reference: a layer with neither one map nor three");
  const double a = 2 * (u - 0.5) * (u - 1), b = 4 * u * (1 - u), c = 2 * u * (u - 0.5);
  scene::OverlayHeader out;
  for (std::size_t k = 0; k < 6; ++k) out.transform[k] = a * seen[0].transform[k] + b * seen[1].transform[k] + c * seen[2].transform[k];
  out.stroke_scale = a * seen[0].stroke_scale + b * seen[1].stroke_scale + c * seen[2].stroke_scale;
  return out;
}

/// A layer at one instant, a value a cell: `cells` to a pixel each way, `margin` pixels past the frame on every side.
struct Cells {
  int width = 0, height = 0;
  std::vector<Light> at;
};
/// Whether something of these blends by Plus, at any depth but in a mask.
bool adding(std::span<const scene::Draw2* const> draws, const std::vector<scene::DrawGroup>& groups) {
  std::vector<bool> masks(draws.size());
  for (const scene::DrawGroup& g : groups)
    if (g.mask != schema::MaskKind::None) std::fill(masks.begin() + g.mask_first, masks.begin() + g.last, true);
  for (const scene::DrawGroup& g : groups)
    if (g.blend == schema::BlendMode::Plus && !masks[g.first]) return true;
  for (std::size_t i = 0; i < draws.size(); ++i) {
    if (masks[i]) continue;
    if (draws[i]->blend == schema::BlendMode::Plus) return true;
    if (!draws[i]->picture || !draws[i]->picture->soft) continue;
    const scene::PictureContent& in = *draws[i]->picture->soft->content;
    std::vector<const scene::Draw2*> own;
    for (const scene::Draw2& d : in.draws) own.push_back(&d);
    if (adding(own, in.groups)) return true;
  }
  return false;
}
/// Whether a draw in the picture that paints `d`, or in one of its own, has a brightness; a tinted picture shows none.
bool lit_within(const scene::Draw2& d) {
  if (!d.picture || !d.picture->soft || d.picture->tinted || !d.picture->soft->content) return false;
  return std::ranges::any_of(d.picture->soft->content->draws, [](const scene::Draw2& in) { return in.brightness != 1 || lit_within(in); });
}
Cells drawn(const scene::SeenLayer& l, const scene::OverlayHeader& map, const scene::View& view, int width, int height, int margin,
            int cells, const CpuResources& resources) {
  // The 2D function takes no colour above white, so all are drawn darker by the brightest one's factor, and the picture is
  // made as much brighter: what Normal does to encoded colours it does to any multiple of them.
  float most = 1;
  for (const scene::Draw2* d : l.content->draws) most = std::max(most, encode(d->brightness));
  if (most > 1 && (std::ranges::any_of(l.content->draws, [](const scene::Draw2* d) { return d->blend != schema::BlendMode::Normal; }) ||
                   std::ranges::any_of(l.content->groups, [](const scene::DrawGroup& g) { return g.blend != schema::BlendMode::Normal || g.mask == schema::MaskKind::Luminance; })))
    throw std::invalid_argument("world reference: a brightness above 1 beside another blend than Normal");
  auto draws = std::make_shared<std::vector<scene::Draw2>>();
  for (const scene::Draw2* from : l.content->draws) {
    scene::Draw2 d = *from;
    if (lit_within(d)) throw std::invalid_argument("world reference: a brightness inside a picture");
    if (d.place != scene::Place::Direct) throw std::invalid_argument("world reference: a content that is not in its own space");
    scene::Affine2d own;
    std::copy(d.transform.begin(), d.transform.end(), own.begin());
    const scene::Affine2d to = scene::composed_affine(map.transform, own);
    std::transform(to.begin(), to.end(), d.transform.begin(), [](double v) { return float(v); });
    if (d.stroke) d.stroke->width = float(d.stroke->width * map.stroke_scale);
    if (const float factor = encode(d.brightness) / most; factor != 1) {
      if (d.gradient || (d.picture && !d.picture->tinted)) throw std::invalid_argument("world reference: a gradient or a picture with a brightness");
      for (std::size_t k = 0; k < 3; ++k) d.color[k] *= factor;
      d.brightness = 1;
    }
    draws->push_back(std::move(d));
  }
  std::vector<const scene::Draw2*> order;
  for (const scene::Draw2& d : *draws) order.push_back(&d);
  auto step = scene::make_overlay_step(std::move(order), {draws, l.content}, std::nullopt);
  if (!l.content->groups.empty()) step = scene::with_groups(std::move(step), l.content->groups);
  auto wide = std::make_shared<scene::View>(view);
  wide->frame_size[0] *= float(width + 2 * margin) / float(width);
  wide->frame_size[1] *= float(height + 2 * margin) / float(height);
  auto frame = std::make_shared<scene::FrameDescription>();
  frame->view = std::move(wide);
  frame->overlay = {std::move(step)};

  Cells out{(width + 2 * margin) * cells, (height + 2 * margin) * cells, {}};
  CpuExecutor one(1);
  const CpuFrame picture(std::move(frame), out.width, out.height, resources, 0.05f / float(cells), Keys::Skip);
  const Overlay shown = picture.sizes(0, one).finish();
  out.at.reserve(shown.pixels.size());
  // Where a draw adds, what a colour has beyond its alpha is light that was added, and no colour above white.
  const bool adds = adding(l.content->draws, l.content->groups);
  const auto half = [](std::uint32_t word, int which) { return from_half(std::uint16_t(word >> (16 * which))); };
  for (const Y5& p : shown.pixels) {
    const float alpha = half(p[1], 1);
    Light v{};
    const std::array<float, 3> colour{half(p[0], 0), half(p[0], 1), half(p[1], 0)};
    for (std::size_t k = 0; k < 3; ++k) {
      const float c = colour[k] * most, in = adds ? std::min(c, alpha) : c;
      double light = alpha > 0 ? double(decode(in / alpha)) * alpha : 0;
      if (adds) light += double(decode(c)) - double(decode(in));
      v[k] = light * l.brightness * l.opacity;
    }
    v[3] = double(alpha) * l.opacity;
    out.at.push_back(v);
  }
  return out;
}

/// `in` with each cell the mean over a disc `across` cells wide around its middle.
Cells spread(const Cells& in, double across) {
  const int reach = int(std::ceil(across / 2 + 0.5));
  const double area = std::numbers::pi * across * across / 4;
  // By row of the disc: the cells that lie whole in it, [-whole, whole], and what those beyond have of it.
  struct Row {
    int whole = -1;
    std::vector<std::pair<int, double>> part;  // how far to either side
  };
  std::vector<Row> rows;
  const double cell = 1;
  for (int j = -reach; j <= reach; ++j) {
    Row& r = rows.emplace_back();
    for (int i = 0; i <= reach; ++i) {
      const double a = disc_area(across, i - 0.5, i + 0.5, j - 0.5, j + 0.5);
      if (a >= cell * (1 - 1e-12) && r.whole == i - 1)
        r.whole = i;
      else if (a > 0)
        r.part.emplace_back(i, a);
    }
  }
  Cells out{in.width, in.height, std::vector<Light>(in.at.size())};
  std::vector<Light> sums(std::size_t(in.width) + 1);
  for (int y = 0; y < in.height; ++y) {  // a row of the picture, and what each row of the disc takes of it
    const Light* row = in.at.data() + std::size_t(y) * std::size_t(in.width);
    for (int x = 0; x < in.width; ++x)
      for (std::size_t k = 0; k < 4; ++k) sums[std::size_t(x) + 1][k] = sums[std::size_t(x)][k] + row[x][k];
    for (int j = -reach; j <= reach; ++j) {
      const int to = y + j;
      if (to < 0 || to >= in.height) continue;
      const Row& r = rows[std::size_t(j + reach)];
      Light* into = out.at.data() + std::size_t(to) * std::size_t(in.width);
      for (int x = 0; x < in.width; ++x) {
        if (r.whole >= 0) {
          const auto &a = sums[std::size_t(std::max(0, x - r.whole))], &b = sums[std::size_t(std::min(in.width, x + r.whole + 1))];
          for (std::size_t k = 0; k < 4; ++k) into[x][k] += (b[k] - a[k]) / area;
        }
        for (const auto& [i, share] : r.part)
          for (const int from : {x - i, x + i}) {
            if (from >= 0 && from < in.width)
              for (std::size_t k = 0; k < 4; ++k) into[x][k] += row[from][k] * share / area;
            if (i == 0) break;
          }
      }
    }
  }
  return out;
}

/// The frame's pixels of `in`, each the mean of its cells.
std::vector<Light> pixels(const Cells& in, int width, int height, int margin, int cells) {
  std::vector<Light> out(std::size_t(width) * std::size_t(height));
  for (int y = 0; y < height; ++y)
    for (int x = 0; x < width; ++x) {
      Light& v = out[std::size_t(y) * std::size_t(width) + std::size_t(x)];
      for (int j = 0; j < cells; ++j)
        for (int i = 0; i < cells; ++i) {
          const Light& c = in.at[std::size_t((y + margin) * cells + j) * std::size_t(in.width) + std::size_t((x + margin) * cells + i)];
          for (std::size_t k = 0; k < 4; ++k) v[k] += c[k] / (cells * cells);
        }
    }
  return out;
}

std::vector<Light> shown(const scene::SeenLayer& l, double u, const scene::View& view, int width, int height, const CpuResources& resources, int cells) {
  const double across = double(l.blur) * width / view.frame_size[0], blurred = std::clamp(across / 0.7 - 1, 0.0, 1.0);  // in pixels; its share
  std::vector<Light> out;
  if (blurred < 1) out = pixels(drawn(l, map_at(l.seen, u), view, width, height, 0, 1, resources), width, height, 0, 1);
  if (!(blurred > 0)) return out;
  const int margin = int(std::ceil(across / 2)) + 1;
  const std::vector<Light> lens = pixels(spread(drawn(l, map_at(l.seen, u), view, width, height, margin, cells, resources), across * cells), width, height, margin, cells);
  if (blurred == 1) return lens;
  for (std::size_t p = 0; p < out.size(); ++p)
    for (std::size_t k = 0; k < 4; ++k) out[p][k] += blurred * (lens[p][k] - out[p][k]);
  return out;
}

}  // namespace

double disc_area(double across, double x0, double x1, double y0, double y1) {
  const double r = across / 2;
  const auto half = [&](double x) { return std::sqrt(std::max(0.0, r * r - x * x)); };                // of the chord at x
  const auto under = [&](double x) { return (x * half(x) + r * r * std::asin(std::clamp(x / r, -1.0, 1.0))) / 2; };  // the integral of half()
  x0 = std::clamp(x0, -r, r), x1 = std::clamp(x1, -r, r);
  std::vector<double> cuts{x0, x1};  // between two of them the chord ends in the same way at the top, and at the bottom
  for (const double y : {y0, y1})
    if (std::fabs(y) < r)
      for (const double x : {-half(y), half(y)})
        if (x > x0 && x < x1) cuts.push_back(x);
  std::sort(cuts.begin(), cuts.end());
  double out = 0;
  for (std::size_t k = 1; k < cuts.size(); ++k) {
    const double a = cuts[k - 1], b = cuts[k], h = half((a + b) / 2);
    const double arc = under(b) - under(a);
    const double top = h < y1 ? (h > y0 ? arc : y0 * (b - a)) : y1 * (b - a), bottom = -h > y0 ? (-h < y1 ? -arc : y1 * (b - a)) : y0 * (b - a);
    out += std::max(0.0, top - bottom);
  }
  return out;
}

WorldPicture draw_world(const scene::FrameDescription& frame, int width, int height, const CpuResources& resources, const WorldReference& how) {
  const scene::View& view = *frame.view;
  const bool moves = std::ranges::any_of(frame.world, [](const scene::SeenLayer& l) { return l.seen.size() > 1; });
  const int instants = moves ? how.instants : 1;
  const std::size_t count = std::size_t(width) * std::size_t(height), layers = frame.world.size();
  // Those that hold still are drawn once.
  std::vector<std::vector<Light>> still(layers);
  std::vector<std::vector<std::array<double, 3>>> sums(static_cast<std::size_t>(instants));
  std::array<double, 3> behind{};
  for (std::size_t k = 0; k < 3; ++k) behind[k] = decode(view.background[k]);

  const auto across = [&](std::size_t jobs, auto&& job) {
    std::atomic<std::size_t> next{0};
    std::vector<std::exception_ptr> thrown(how.threads > 0 ? std::size_t(how.threads) : std::max(1u, std::thread::hardware_concurrency()));
    std::vector<std::thread> threads;
    for (std::exception_ptr& e : thrown)
      threads.emplace_back([&] {
        try {
          for (std::size_t j; (j = next.fetch_add(1)) < jobs;) job(j);
        } catch (...) {
          e = std::current_exception();
        }
      });
    for (std::thread& t : threads) t.join();
    for (const std::exception_ptr& e : thrown)
      if (e) std::rethrow_exception(e);
  };
  across(layers, [&](std::size_t l) {
    if (frame.world[l].seen.size() == 1) still[l] = shown(frame.world[l], 0.5, view, width, height, resources, how.cells);
  });
  across(std::size_t(instants), [&](std::size_t n) {
    std::vector<std::array<double, 3>> out(count), through(count, {1, 1, 1});
    for (std::size_t l = layers; l-- > 0;) {  // from the front
      const scene::SeenLayer& layer = frame.world[l];
      const std::vector<Light> now = layer.seen.size() == 1 ? std::vector<Light>{} : shown(layer, (double(n) + 0.5) / instants, view, width, height, resources, how.cells);
      const std::vector<Light>& v = layer.seen.size() == 1 ? still[l] : now;
      for (std::size_t p = 0; p < count; ++p)
        for (std::size_t k = 0; k < 3; ++k) switch (layer.blend) {
            case schema::BlendMode::Normal: out[p][k] += through[p][k] * v[p][k], through[p][k] *= 1 - v[p][3]; break;
            case schema::BlendMode::Plus: out[p][k] += through[p][k] * v[p][k]; break;
            case schema::BlendMode::Multiply: through[p][k] *= 1 - v[p][3] + v[p][k]; break;
            default: throw std::invalid_argument("world reference: a layer in the world that blends otherwise than by Normal, Plus and Multiply");
          }
    }
    for (std::size_t p = 0; p < count; ++p)
      for (std::size_t k = 0; k < 3; ++k) out[p][k] += through[p][k] * behind[k];
    sums[n] = std::move(out);
  });
  WorldPicture out{width, height, std::vector<std::array<double, 3>>(count)};
  for (const auto& one : sums)
    for (std::size_t p = 0; p < count; ++p)
      for (std::size_t k = 0; k < 3; ++k) out.light[p][k] += one[p][k] / instants;
  return out;
}

}  // namespace palladion::render::coverage2d
