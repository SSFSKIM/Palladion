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

OverlayImage Overlay::draw(Ground on, const std::uint8_t* only) const {
  const Impl& m = *impl_;
  const int width = m.picture.width, height = m.picture.height;
  const bool ground = on == Ground::Background;
  const std::size_t pixels = std::size_t(width) * std::size_t(height);
  OverlayImage out;
  out.width = width;
  out.height = height;
  out.rgba.resize(pixels * 4);
  out.error.assign(pixels * 4, 0);
  out.level.assign(pixels, 1);
  std::vector<Rgba> value(pixels);
  std::vector<std::uint8_t> wanted(pixels, 1), unsure(pixels, 0);
  if (only != nullptr) std::copy_n(only, pixels, wanted.begin());
  const auto pass = [&](int k, bool all, auto&& take) {
    m.level(k);
    area::parallel_for_rows(height, m.options.threads, [&](int j) {
      const std::size_t at = std::size_t(j) * std::size_t(width);
      const std::uint8_t* want = wanted.data() + at;
      if (!all && std::none_of(want, want + width, [](std::uint8_t v) { return v != 0; })) return;
      Impl::Work w(m);
      std::vector<Rgba> line(static_cast<std::size_t>(width));
      m.row(w, k, j, ground, all ? nullptr : want, line.data(), [&](int i) { unsure[at + std::size_t(i)] = 1; });
      for (int i = 0; i < width; ++i)
        if (all || want[i] != 0) take(at + std::size_t(i), line[std::size_t(i)]);
    });
  };
  pass(0, only == nullptr, [&](std::size_t p, const Rgba& v) { value[p] = v; });
  for (int k = 1; k <= std::max(1, m.options.max_level); ++k) {
    pass(k, k == 1 && only == nullptr, [&](std::size_t p, const Rgba& v) {
      const Rgba &a = v, &b = value[p];
      const double d[4] = {a.r - b.r, a.g - b.g, a.b - b.b, a.a - b.a};
      for (std::size_t q = 0; q < 4; ++q) out.error[p * 4 + q] = float(255 * std::fabs(d[q]));
      out.level[p] = std::uint8_t(k);
      value[p] = v;
    });
    bool more = false;
    for (std::size_t p = 0; p < pixels; ++p) {
      const float* e = &out.error[p * 4];
      const bool fine = std::all_of(e, e + 4, [&](float v) { return double(v) <= m.options.tolerance_codes; });  // no NaN is
      wanted[p] = !fine && unsure[p] == 0 && (only == nullptr || only[p] != 0);
      more |= wanted[p] != 0;
    }
    if (!more) break;
    if (k > 1) {  // a level is large; the two that `at` and a next draw want first stay
      std::scoped_lock lock(m.mutex);
      m.levels.erase(k);
    }
  }
  for (std::size_t p = 0; p < pixels; ++p) {
    if (unsure[p] != 0) std::fill_n(&out.error[p * 4], 4, 255.0F);
    for (std::size_t q = 0; q < 4; ++q)
      if (std::isnan(out.error[p * 4 + q])) out.error[p * 4 + q] = 255;
    const double v[4] = {value[p].r, value[p].g, value[p].b, value[p].a};
    std::copy_n(v, 4, &out.rgba[p * 4]);
  }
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
