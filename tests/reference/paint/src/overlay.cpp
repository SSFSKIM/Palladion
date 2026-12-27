#include "palladion/reference/overlay.h"

#include <algorithm>
#include <cmath>

#include "area.h"

namespace palladion::reference {

using area::Cut;

struct Overlay::Impl : area::Window {
  using Window::Window;
};

Overlay::Overlay(Picture picture, OverlayOptions options)
    : impl_(std::make_unique<Impl>(std::make_shared<const area::Ready>(std::move(picture), area::chord_tolerance(0)), options)) {}
Overlay::Overlay(Overlay&&) noexcept = default;
Overlay& Overlay::operator=(Overlay&&) noexcept = default;
Overlay::~Overlay() = default;
const Picture& Overlay::picture() const { return impl_->picture; }

namespace {
// The pixels that `only` names at each level until `fine` says of a pixel and of its last change that it is: `take` is given
// each value with its pixel and level. What `ask` puts into the work of a row holds for all of it. Tells which pixels are not sure.
template <class Ask, class Take, class Fine>
std::vector<std::uint8_t> by_levels(const area::Window& m, bool ground, const std::uint8_t* only, int cells, const double* loose, Ask&& ask, Take&& take, Fine&& fine) {
  const int width = m.picture.width, height = m.picture.height;
  const std::size_t pixels = std::size_t(width) * std::size_t(height), parts = cells > 1 ? std::size_t(cells) * std::size_t(cells) : 0;
  std::vector<std::uint8_t> wanted(pixels, 1), unsure(pixels, 0);
  if (only != nullptr) std::copy_n(only, pixels, wanted.begin());
  for (int k = 0; k <= std::max(1, m.options.max_level); ++k) {
    const bool all = k <= 1 && only == nullptr;
    m.level(k);
    area::parallel_for_rows(height, m.options.threads, [&](int j) {
      const std::size_t at = std::size_t(j) * std::size_t(width);
      const std::uint8_t* want = wanted.data() + at;
      if (!all && std::none_of(want, want + width, [](std::uint8_t v) { return v != 0; })) return;
      area::Window::Work w(m);
      ask(w);
      std::vector<Rgba> line(static_cast<std::size_t>(width)), in(static_cast<std::size_t>(width) * parts);
      m.row(w, k, j, ground, all ? nullptr : want, line.data(), [&](int i) { unsure[at + std::size_t(i)] = 1; }, parts > 0 ? in.data() : nullptr, loose != nullptr ? loose + at : nullptr);
      for (std::size_t i = 0; i < std::size_t(width); ++i)
        if (all || want[i] != 0) take(at + i, k, line[i], in.data() + i * parts);
    });
    if (k == 0) continue;
    bool more = false;
    for (std::size_t p = 0; p < pixels; ++p) {
      wanted[p] = (only == nullptr || only[p] != 0) && unsure[p] == 0 && !fine(p);
      more |= wanted[p] != 0;
    }
    if (!more) break;
    if (k > 1) {  // a level is large; the two that `at` and a next draw want first stay
      std::scoped_lock lock(m.mutex);
      m.levels.erase(k);
    }
  }
  return unsure;
}
}  // namespace

OverlayImage Overlay::draw(Ground on, const std::uint8_t* only) const {
  const Impl& m = *impl_;
  const std::size_t pixels = std::size_t(m.picture.width) * std::size_t(m.picture.height);
  OverlayImage out;
  out.width = m.picture.width;
  out.height = m.picture.height;
  out.rgba.resize(pixels * 4);
  out.error.assign(pixels * 4, 0);
  out.level.assign(pixels, 1);
  const auto unsure = by_levels(
      m, on == Ground::Background, only, 1, nullptr, [](area::Window::Work&) {},
      [&](std::size_t p, int k, const Rgba& v, const Rgba*) {
        const double now[4] = {v.r, v.g, v.b, v.a};
        for (std::size_t q = 0; q < 4; ++q) {
          if (k > 0) out.error[p * 4 + q] = float(255 * std::fabs(now[q] - out.rgba[p * 4 + q]));
          out.rgba[p * 4 + q] = now[q];
        }
        if (k > 0) out.level[p] = std::uint8_t(k);
      },
      [&](std::size_t p) {
        const float* e = &out.error[p * 4];
        return std::all_of(e, e + 4, [&](float v) { return double(v) <= m.options.tolerance_codes; });  // no NaN is
      });
  for (std::size_t p = 0; p < pixels; ++p) {
    if (unsure[p] != 0) std::fill_n(&out.error[p * 4], 4, 255.0F);
    for (std::size_t q = 0; q < 4; ++q)
      if (std::isnan(out.error[p * 4 + q])) out.error[p * 4 + q] = 255;
  }
  // What may be off in a view is off here by as much, or by as many times that as the blends with a slope above 1 make of it.
  double times = 1;
  const auto by = [&](Blend b) {
    if (b == Blend::Overlay || b == Blend::HardLight) times *= 2;
    if (b == Blend::SoftLight) times *= 4;
    if (b == Blend::ColorDodge || b == Blend::ColorBurn || b == Blend::Hue || b == Blend::Saturation || b == Blend::Color || b == Blend::Luminosity) times = INFINITY;
  };
  for (const Group& g : m.picture.groups) by(g.blend);
  for (const Draw& d : m.picture.draws)
    if (d.paint.seen) {
      out.of_views.resize(pixels, 0);
      for (std::size_t p = 0; p < pixels; ++p)
        if (const float e = d.paint.seen->error[p]; e > 0) out.of_views[p] = float(std::min(255.0, double(out.of_views[p]) + times * double(e)));
    }
  for (std::size_t p = 0; p < out.of_views.size(); ++p)
    for (std::size_t q = 0; q < 3; ++q) out.error[p * 4 + q] = std::min(255.0F, out.error[p * 4 + q] + out.of_views[p]);
  return out;
}

Given Overlay::give(const std::function<Rgba(const Rgba&)>& gives, int cells, const std::vector<double>& enough, const std::uint8_t* only) const {
  const Impl& m = *impl_;
  const std::size_t pixels = std::size_t(m.picture.width) * std::size_t(m.picture.height), parts = std::size_t(cells) * std::size_t(cells);
  Given out;
  out.mean.assign(pixels * 4, 0);
  out.change.assign(pixels * 4, 0);
  if (cells > 1) out.parts.assign(pixels * parts * 4, 0);
  // An integral may be off by the part of what is enough that it may of a picture's code.
  std::vector<double> loose(pixels);
  for (std::size_t p = 0; p < pixels; ++p) loose[p] = enough[p] * 255 / 0.25;
  const auto unsure = by_levels(
      m, true, only, cells, loose.data(), [&](area::Window::Work& w) { w.gives = &gives, w.cells = cells; },
      [&](std::size_t p, int k, const Rgba& v, const Rgba* in) {
        const double now[4] = {v.r, v.g, v.b, v.a};
        for (std::size_t q = 0; q < 4; ++q) {
          if (k > 0) out.change[p * 4 + q] = now[q] - out.mean[p * 4 + q];
          out.mean[p * 4 + q] = now[q];
        }
        for (std::size_t n = 0; cells > 1 && n < parts; ++n) {
          const float these[4] = {float(in[n].r), float(in[n].g), float(in[n].b), float(in[n].a)};
          std::copy_n(these, 4, &out.parts[(p * parts + n) * 4]);
        }
      },
      [&](std::size_t p) {
        const double* e = &out.change[p * 4];
        return std::all_of(e, e + 4, [&](double v) { return std::fabs(v) <= enough[p]; });
      });
  for (std::size_t p = 0; p < pixels; ++p)
    for (std::size_t q = 0; q < 4; ++q)
      if (unsure[p] != 0 || std::isnan(out.change[p * 4 + q])) out.change[p * 4 + q] = std::max(1.0, std::fabs(out.mean[p * 4 + q]));
  if (cells == 1) out.parts.assign(out.mean.begin(), out.mean.end());
  return out;
}

Rgba Overlay::at(double x, double y) const {
  const Impl& m = *impl_;
  const double i = std::floor(x), j = std::floor(y);
  if (!(i >= 0 && j >= 0 && i < m.picture.width && j < m.picture.height)) return {};
  const Impl::Run& run = *m.run(int(i), int(j));
  if (run.draws.empty()) return {};
  mix::Mixer mixer(m.picture, m.shaders, true);
  if (run.cell.empty()) return mixer(run.draws, x, y, false, 1);
  // How often each region winds about the point: what lies to its left.
  std::vector<std::pair<std::uint32_t, int>> wind;
  for (const Cut& c : run.cell) {
    if (!(c.y0 <= y && y < c.y1) || (c.x0 > x && c.x1 > x)) continue;
    if (c.x0 + (y - c.y0) * ((c.x1 - c.x0) / (c.y1 - c.y0)) > x) continue;
    const auto it = std::find_if(wind.begin(), wind.end(), [&](const auto& w) { return w.first == c.region; });
    if (it == wind.end())
      wind.emplace_back(c.region, c.dir);
    else
      it->second += c.dir;
  }
  const auto in = [&](std::uint32_t r) {
    return std::any_of(wind.begin(), wind.end(), [&](const auto& w) { return w.first == r && m.filled(r, w.second); });
  };
  std::vector<std::uint32_t> covering;
  for (std::uint32_t d : run.draws) {
    const Draw& draw = m.picture.draws[d];
    if (in(draw.region) && std::all_of(draw.clips.begin(), draw.clips.end(), in)) covering.push_back(d);
  }
  return covering.empty() ? Rgba{} : mixer(covering, x, y, false, 1);
}

bool Overlay::nothing(int x, int y) const {
  const Impl::Run* run = impl_->run(x, y);
  return run == nullptr || run->draws.empty();
}

}  // namespace palladion::reference
