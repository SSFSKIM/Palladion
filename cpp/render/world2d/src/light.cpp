#include "palladion/render/world2d/light.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <optional>
#include <stdexcept>

#include "palladion/scene/encoder.h"

namespace palladion::render::world2d {
namespace {
using U = std::uint32_t;
U bits(double v) { return std::bit_cast<U>(float(v)); }
constexpr double kTile = 8;
std::optional<std::array<double, 16>> inverse4(const std::array<double, 16>& m) {
  std::array<std::array<double, 8>, 4> a{};
  for (std::size_t r = 0; r < 4; ++r) {
    for (std::size_t c = 0; c < 4; ++c) a[r][c] = m[4 * c + r];
    a[r][4 + r] = 1;
  }
  for (std::size_t c = 0; c < 4; ++c) {
    std::size_t p = c;
    for (std::size_t r = c + 1; r < 4; ++r)
      if (std::fabs(a[r][c]) > std::fabs(a[p][c])) p = r;
    if (!(std::fabs(a[p][c]) > 1e-12)) return std::nullopt;
    std::swap(a[p], a[c]);
    const double by = 1 / a[c][c];
    for (double& v : a[c]) v *= by;
    for (std::size_t r = 0; r < 4; ++r) {
      const double much = a[r][c];
      if (r != c)
        for (std::size_t k = 0; k < 8; ++k) a[r][k] -= much * a[c][k];
    }
  }
  std::array<double, 16> out;
  for (std::size_t r = 0; r < 4; ++r)
    for (std::size_t c = 0; c < 4; ++c) out[4 * c + r] = a[r][4 + c];
  return out;
}
}  // namespace

std::uint64_t Cover::words() const {
  std::uint64_t all = 0;
  for (U j = 0; j <= std::max(logs[0], logs[1]); ++j) {
    const std::uint64_t cells = std::uint64_t{1} << ((logs[0] > j ? logs[0] - j : 0) + (logs[1] > j ? logs[1] - j : 0));
    all += (cells + 1) / 2 + (j >= COVER_ENDS ? cells : 0);
  }
  return all;
}

LightMaker::LightMaker(const scene::FrameDescription& frame) : light_(frame.world_light.get()) {
  if (!light_) return;
  for (const scene::WorldLamp& l : light_->lamps)
    if (!l.far && !begun_) {
      for (std::size_t k = 0; k < 3; ++k) about_[k] = std::round(l.at[k]);
      begun_ = true;
    }
}

void LightMaker::cast(const scene::WorldCaster& caster, const std::array<double, 16>& place, double scale, const std::array<double, 2>& ends, double sinks, Cover cover) {
  std::array<double, 16> m = place;
  if (!begun_ && m[15] != 0)
    for (std::size_t k = 0; k < 3; ++k) about_[k] = std::round(m[12 + k] / m[15]);
  begun_ = true;
  for (std::size_t c = 0; c < 4; ++c)
    for (std::size_t k = 0; k < 3; ++k) m[4 * c + k] -= about_[k] * m[4 * c + 3];
  const auto back = inverse4(m);
  const double size = std::hypot(m[8], m[9], m[10]);
  if (!back || !(size > 0)) return;  // it has no area
  // The row of the inverse for each: across, up, and what both are over.
  const auto row = [&](std::size_t r, std::size_t k) { return (*back)[4 * k + r]; };
  const double tall = ends[1] - ends[0], by = tall > 0 ? tall / (tall + sinks) : 1, shift = ends[0] * (1 - by) + sinks * by;
  std::array<U, CASTER_WORDS> w{};
  // A place that is there, for how far off the plane is: any whose fourth number isn't nought.
  double off = 0, most = 0;
  for (const std::array<double, 2>& p : {std::array<double, 2>{0, 0}, {0, ends[0]}, {0, ends[1]}}) {
    const double over = m[7] * p[1] + m[15];
    if (std::fabs(over) <= most) continue;
    most = std::fabs(over), off = 0;
    for (std::size_t k = 0; k < 3; ++k) off -= m[8 + k] / size * (m[4 + k] * p[1] + m[12 + k]) / over;
  }
  for (std::size_t k = 0; k < 3; ++k) w[CASTER_PLANE + k] = bits(m[8 + k] / size);
  w[CASTER_PLANE + 3] = bits(off);
  for (std::size_t k = 0; k < 4; ++k) {
    w[CASTER_ACROSS + k] = bits(scale * row(0, k) - double(cover.corner[0]) * row(3, k));
    w[CASTER_DOWN + k] = bits(-scale * (by * row(1, k) + shift * row(3, k)) - double(cover.corner[1]) * row(3, k));
    w[CASTER_OVER + k] = bits(row(3, k));
  }
  w[CASTER_SIZE] = cover.logs[0] | cover.logs[1] << 16;
  w[CASTER_LAMPS] = caster.lamps, w[CASTER_ALPHA] = bits(double(caster.opacity)), w[CASTER_LAST] = (cover.cells[0] - 1) | (cover.cells[1] - 1) << 16;
  const auto have = std::ranges::find(covers, cover.name, &Cover::name);
  w[CASTER_PRODUCT] = U(have - covers.begin());
  if (have == covers.end()) covers.push_back(std::move(cover));
  casters_.insert(casters_.end(), w.begin(), w.end());
}

LightMaker::Record LightMaker::add(const scene::Lit& lit, const std::array<double, 12>& place, const std::array<double, 3>& normal, const std::array<double, 4>& box) {
  std::array<std::int64_t, 4> t;
  for (std::size_t i = 0; i < 4; ++i) {
    if (!(std::fabs(box[i]) < 1e6)) throw std::invalid_argument("world2d: a layer too large for its light");
    t[i] = std::int64_t(i < 2 ? std::floor(box[i] / kTile) : std::ceil(box[i] / kTile));
  }
  const U across = U(std::max<std::int64_t>(t[2] - t[0], 1)), down = U(std::max<std::int64_t>(t[3] - t[1], 1));
  if (!begun_ && place[11] != 0)
    for (std::size_t k = 0; k < 3; ++k) about_[k] = std::round(place[8 + k] / place[11]);
  begun_ = true;
  std::array<U, RUN_WORDS> w{};
  w[LIGHT_FIRST] = U(std::int32_t(t[0])), w[LIGHT_FIRST + 1] = U(std::int32_t(t[1])), w[LIGHT_ACROSS] = across, w[LIGHT_ACROSS + 1] = down;
  w[LIGHT_TILES] = words_, w[LIGHT_CORNERS] = words_ + ((across * down + 1) & ~U(1));
  w[RUN_TILE] = tiles_, w[RUN_CORNER] = corners_;
  for (std::size_t c = 0; c < 3; ++c) {
    for (std::size_t k = 0; k < 3; ++k) w[RUN_PLACE + 4 * c + k] = bits(place[4 * c + k] - about_[k] * place[4 * c + 3]);
    w[RUN_PLACE + 4 * c + 3] = bits(place[4 * c + 3]);
  }
  for (std::size_t k = 0; k < 3; ++k) w[RUN_NORMAL + k] = bits(normal[k]);
  w[RUN_BODY] = lit.body, w[RUN_LAMPS] = lit.lamps;
  runs_.insert(runs_.end(), w.begin(), w.end());
  const std::uint64_t corners = std::uint64_t(across + 1) * (down + 1);
  if (std::uint64_t(w[LIGHT_CORNERS]) + LIGHT_CELL_WORDS * corners > UINT32_MAX / 8) throw std::invalid_argument("world2d: the light on the layers takes more than two gigabytes");
  tiles_ += across * down, corners_ += U(corners), words_ = w[LIGHT_CORNERS] + LIGHT_CELL_WORDS * U(corners);
  Record out;
  std::copy_n(w.begin(), LIGHT_WORDS, out.begin());
  return out;
}

LightMaker::Record LightMaker::add(const scene::Lit& lit, const std::array<double, 6>& from, const std::array<double, 4>& box) {
  if (!lit.plane) throw std::invalid_argument("world2d: a layer that is lit and has no plane");
  const auto& p = lit.plane->place;
  std::array<double, 12> place{};
  // A pixel's middle, half a one past its edge.
  const std::array<double, 2> at{.5 * (from[0] + from[2]) + from[4], .5 * (from[1] + from[3]) + from[5]};
  for (std::size_t k = 0; k < 3; ++k) {
    place[k] = p[0][k] * from[0] + p[1][k] * from[1], place[4 + k] = p[0][k] * from[2] + p[1][k] * from[3];
    place[8 + k] = p[0][k] * at[0] + p[1][k] * at[1] + p[2][k];
  }
  place[11] = 1;
  return add(lit, place, lit.plane->toward, box);
}

ir::Hash LightMaker::name(const Record& run) const {
  scene::Encoder e("palladion.world2d.run-light.v1");
  const auto all = finish();
  e.raw(all->table.data(), 4 * (4 + LAMP_WORDS * light_->lamps.size())).raw(casters_.data(), 4 * casters_.size());
  for (const Cover& c : covers) e.hash(c.name);
  for (std::size_t k = 0; k < runs_.size(); k += RUN_WORDS)
    if (runs_[k + LIGHT_TILES] == run[LIGHT_TILES]) e.raw(&runs_[k], 4 * RUN_WORDS);
  return e.done();
}

std::shared_ptr<const FrameLight> LightMaker::finish() const {
  if (runs_.empty()) return nullptr;
  auto out = std::make_shared<FrameLight>();
  auto& t = out->table;
  for (const float v : light_->fill) t.push_back(bits(double(v)));
  t.push_back(U(light_->lamps.size()));
  for (const scene::WorldLamp& l : light_->lamps) {
    for (std::size_t k = 0; k < 3; ++k) t.push_back(bits(l.far ? l.at[k] : l.at[k] - about_[k]));
    t.push_back(l.far);
    for (const float v : l.colour) t.push_back(bits(double(v)));
    t.push_back(bits(l.reach > 0 ? 1 / (double(l.reach) * double(l.reach)) : 0));
    t.insert(t.end(), {bits(double(l.radius)), 0, 0, 0});
  }
  t.insert(t.end(), runs_.begin(), runs_.end());
  t.insert(t.end(), casters_.begin(), casters_.end());
  out->casters = U(casters_.size() / CASTER_WORDS), out->covers = covers;
  out->runs = U(runs_.size() / RUN_WORDS), out->tiles = tiles_, out->corners = corners_;
  out->first_cell = words_;
  // Room for the cells of a pixel of a quarter of the tiles, and of a few tiles at the least: where more ask, their cells are larger (LIGHT_FINE).
  out->cells = std::max<U>(16 * tiles_, 64 * std::min<U>(tiles_, 4096));
  scene::Encoder e("palladion.world2d.light.v1");
  e.raw(t.data(), 4 * t.size());
  for (const Cover& c : covers) e.hash(c.name);
  out->name = e.done();
  return out;
}

}  // namespace palladion::render::world2d
