#include "palladion/render/view3d/prepare.h"

#include "palladion/render/view3d/mark_tree.h"

#include "palladion/eval/tables.h"
#include "palladion/ir/light_colour.h"
#include "palladion/render/view3d/abi.h"
#include "palladion/scene/cutting.h"
#include "palladion/scene/moments.h"
#include "palladion/scene/stop_colours.h"

#include <flatbuffers/flatbuffers.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>

#include "card.h"
#include "slug.h"

namespace palladion::render::view3d {
static uint32_t flags_of(const scene::Draw3&);
// Whether a surface's colour, or those that its values have, become light before they are written.
static bool colours_turn(const scene::Draw3& d) {
  const uint32_t flags = flags_of(d);
  return !(flags & kFlagDisplay) && !look_turns_at_pixel(flags);
}

// A film: a radiant surface of so little opacity that its order among others cannot be seen (shaders/view3d/see_through.slang).
// Two of them in the wrong order are wrong by the product of their opacities times the difference of their colours. It holds
// still while the shutter is open: engine.shutter blends it into what is behind it, with whose surface it then goes.
constexpr float kFilm = 1.f / 64;
namespace {

using std::size_t;
using std::uint8_t;
using std::uint16_t;
using std::uint32_t;
using tier1::detail::SlugCache;
using tier1::detail::SlugShape;

// ---- matrices (double, column-major: m[c * 4 + r]) ------------------------------------------

struct M4 {
  std::array<double, 16> m{};
  double& at(int r, int c) { return m[size_t(c * 4 + r)]; }
  double at(int r, int c) const { return m[size_t(c * 4 + r)]; }
};

M4 of(const scene::Mat4& f) {
  M4 a;
  for (int i = 0; i < 16; ++i) a.m[size_t(i)] = double(f[size_t(i)]);
  return a;
}

M4 mul(const M4& a, const M4& b) {
  M4 c;
  for (int r = 0; r < 4; ++r)
    for (int k = 0; k < 4; ++k) {
      double s = 0;
      for (int j = 0; j < 4; ++j) s += a.at(r, j) * b.at(j, k);
      c.at(r, k) = s;
    }
  return c;
}

// The inverse by cofactors; a singular matrix gives its adjugate (scale lost, direction kept).
M4 inverse(const M4& a) {
  const auto& m = a.m;
  M4 r;
  auto& inv = r.m;
  inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
  inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
  inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
  inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
  inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
  inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
  inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
  inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
  inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
  inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
  inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
  inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
  inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
  inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
  inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
  inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
  const double det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
  if (det != 0)
    for (double& v : inv) v /= det;
  return r;
}

double det3(const M4& a) {
  return a.at(0, 0) * (a.at(1, 1) * a.at(2, 2) - a.at(1, 2) * a.at(2, 1)) - a.at(0, 1) * (a.at(1, 0) * a.at(2, 2) - a.at(1, 2) * a.at(2, 0)) +
         a.at(0, 2) * (a.at(1, 0) * a.at(2, 1) - a.at(1, 1) * a.at(2, 0));
}

// Clip from camera with reversed Z (clip z in [0, 1]; here 1 at near, 0 at far).
M4 projection(const scene::CameraStep& c, double aspect) {
  M4 p;
  const double n = c.near, f = c.far;
  if (c.projection == schema::Projection::Perspective) {
    const double t = 1.0 / std::tan(double(c.vertical_fov) / 2.0);
    p.at(0, 0) = t / aspect;
    p.at(1, 1) = t;
    p.at(2, 2) = n / (f - n);
    p.at(2, 3) = n * f / (f - n);
    p.at(3, 2) = -1;
    p.at(0, 2) = -2 * c.shift[0] / aspect, p.at(1, 2) = -2. * c.shift[1];  // of w, the distance ahead
  } else {
    const double h = c.ortho_height;
    p.at(0, 0) = 2.0 / (h * aspect);
    p.at(1, 1) = 2.0 / h;
    p.at(2, 2) = 1.0 / (f - n);
    p.at(2, 3) = f / (f - n);
    p.at(3, 3) = 1;
    p.at(0, 3) = 2 * c.shift[0] / aspect, p.at(1, 3) = 2. * c.shift[1];
  }
  return p;
}

void put(float* dst, const M4& a) {
  for (int i = 0; i < 16; ++i) dst[i] = float(a.m[size_t(i)]);
}

// The background must match the untouched binary16 backdrop, including nearest-even ties.
uint16_t half_bits(float f) {
  const uint32_t x = std::bit_cast<uint32_t>(std::min(std::fabs(f), 65504.0f)) | (std::bit_cast<uint32_t>(f) & 0x80000000u);
  const uint32_t sign = (x >> 16) & 0x8000u;
  const int e = int((x >> 23) & 0xFFu) - 112;
  uint32_t m = x & 0x7FFFFFu, h;
  if (e <= 0) {
    if (e < -10) {
      h = sign;
    } else {
      m |= 0x800000u;
      const uint32_t shift = uint32_t(14 - e);
      h = m >> shift;
      const uint32_t rem = m & ((1u << shift) - 1u), halfway = 1u << (shift - 1u);
      if (rem > halfway || (rem == halfway && (h & 1u))) h++;
      h |= sign;
    }
  } else {
    h = (uint32_t(e) << 10) | (m >> 13);
    const uint32_t rem = m & 0x1FFFu;
    if (rem > 0x1000u || (rem == 0x1000u && (h & 1u))) h++;
    h |= sign;
  }
  return uint16_t(h);
}

float round_half(float f) {
  const uint32_t h = half_bits(f);
  const uint32_t s = uint32_t(h & 0x8000u) << 16, he = (h >> 10) & 0x1Fu, hm = h & 0x3FFu;
  if (he == 0) {
    const float v = float(hm) * 5.9604644775390625e-8f;
    return s ? -v : v;
  }
  return std::bit_cast<float>(s | ((he + 112u) << 23) | (hm << 13));
}

double srgb_decode(double e) {
  if (e < 0) return -srgb_decode(-e);
  return e <= 0.04045 ? e / 12.92 : std::pow((e + 0.055) / 1.055, 2.4);
}

template <typename Values>
const auto& at_step(const Values& values, uint32_t step) {
  return values[values.size() == 1 ? 0 : step];
}

// The model, its inverse transpose and its projection are shared by meshes and card planes.
// A reflection in either the model or the camera reverses front faces.
M4 transform(DrawRecord& r, const M4& view, const M4& pv, const scene::Mat4& matrix) {
  const M4 model = of(matrix);
  const M4 mvp = mul(pv, model);
  put(r.mvp, mvp);
  put(r.model, model);
  const M4 inv = inverse(model);
  for (int c = 0; c < 3; ++c)
    for (int j = 0; j < 3; ++j) r.normal[c * 4 + j] = float(inv.at(c, j));
  r.meta[1] = det3(mul(view, model)) < 0 ? 1u : 0u;
  return mvp;
}

void normalized(float* dst, double x, double y, double z) {
  const double len = std::sqrt(x * x + y * y + z * z);
  if (len > 0) {
    dst[0] = float(x / len);
    dst[1] = float(y / len);
    dst[2] = float(z / len);
  }
}

// ir::OpenLight's slopes: by axis, then colour.
float& slope_at(StepUniforms& u, size_t k) { return k < kMaxLights ? u.lightDir[k][3] : u.env[3]; }

StepUniforms lighting(const scene::Scene3& s, const scene::View& view, uint32_t step, double exposure, uint32_t width, uint32_t height) {
  StepUniforms u{};
  u.size[0] = width;
  u.size[1] = height;
  u.band[1] = uint32_t(s.lamps.size());
  const auto open = ir::OpenLight::of(s.sky.at(step), s.fill.at(step), s.sent.light.at(step), s.sent.places.size());  // lit.h has what differs by side and what arrives
  for (size_t c = 0; c < 3; ++c) {
    u.env[c] = float(open.level[c] * exposure);
    for (size_t axis = 0; axis < 3; ++axis) slope_at(u, 3 * axis + c) = float(open.slope[axis][c] * exposure);
    u.background[c] = round_half(float(srgb_decode(view.background[c])));
  }
  for (size_t l = 0; l < std::min<size_t>(s.lamps.size(), kMaxLights); ++l) {
    const auto& light = s.lamps[l].value.at(step);  // of a rectangle, which lit.h's node alone draws, the power and no direction
    normalized(u.lightDir[l], light.direction[0], light.direction[1], light.direction[2]);
    for (size_t c = 0; c < 3; ++c) u.lightE[l][c] = float(double(light.color[c]) * light.strength * exposure);
  }
  return u;
}

SlugShape outline(const scene::GeometryRef& ref, const ResourceFn& resources) {
  std::span<const uint8_t> verbs;
  std::span<const double> points;
  std::vector<double> generated;
  if (ref.kind == scene::GeometryRef::Kind::Generated) {
    verbs = ref.path->verbs;
    generated.reserve(2 * ref.path->points.size());
    for (const auto& xy : ref.path->points) {
      generated.push_back(xy[0]);
      generated.push_back(xy[1]);
    }
    points = generated;
  } else {
    const auto bytes = resources ? resources(ref.hash) : std::span<const uint8_t>{};
    if (bytes.empty()) throw std::invalid_argument("missing PathData " + ref.hash.hex());
    flatbuffers::Verifier verifier(bytes.data(), bytes.size());
    if (!verifier.VerifyBuffer<schema::PathData>(nullptr)) throw std::invalid_argument("invalid PathData " + ref.hash.hex());
    const auto* path = flatbuffers::GetRoot<schema::PathData>(bytes.data());
    if (path->verbs()) verbs = {path->verbs()->data(), path->verbs()->size()};
    if (path->points()) points = {path->points()->data(), path->points()->size()};
  }
  // Match the cubic-to-quadratic tolerance: less than 1/16 pixel at 512 pixels across.
  double lo[2] = {INFINITY, INFINITY}, hi[2] = {-INFINITY, -INFINITY};
  for (size_t i = 0; i + 1 < points.size(); i += 2)
    for (size_t a = 0; a < 2; ++a) {
      lo[a] = std::min(lo[a], points[i + a]);
      hi[a] = std::max(hi[a], points[i + a]);
    }
  const double extent = std::max(hi[0] - lo[0], hi[1] - lo[1]);
  return tier1::detail::build_slug(verbs, points, std::isfinite(extent) && extent > 0 ? extent / 8192 : 1.0);
}

// Append only nonempty quads but keep every entity and original ordinal: a fragment's key is
// (draw, sub-element), not a pair of indices into the compacted card and glyph vectors.
std::vector<uint32_t> pack_cards(PreparedView& p, const scene::Scene3& s, const ResourceFn& resources, SlugCache& shapes, const Pictured& pictured) {
  std::map<const SlugShape*, std::pair<uint32_t, uint32_t>> placed;
  std::vector<uint32_t> slots;
  for (uint32_t c = 0; c < s.cards.size(); ++c) {
    const auto& card = s.cards[c];
    const auto& draws = card.content->draws;
    if (draws.size() > 65535) throw std::invalid_argument("tier1.cards[" + std::to_string(c) + "]: more than 65535 draws");
    slots.push_back(s.draw_count + uint32_t(p.entities.size()));
    bool all = bool(pictured);
    for (uint32_t k = 0; all && k < p.steps3d; ++k) all = pictured(c, k).pictured;
    if (all) {
      p.entities.push_back(card.entity);
      continue;
    }
    PreparedView::Card pc{s.draw_count + c, uint32_t(p.glyphs.size()), 0};
    for (uint32_t j = 0; j < draws.size(); ++j) {
      const auto& d = draws[j];
      p.entities.push_back(d.entity ? d.entity : card.entity);
      std::shared_ptr<const SlugShape> shape;
      try {
        if (only_as_picture({&d, 1}, card.content->groups))
          throw std::invalid_argument("only a card's picture has a stroke, a gradient, an image or another paint, a soft edge, a blend mode or a group that shows as one, and here "
                                      "the card is drawn from its paths: on a scene-referred card of a frame with something in its air or drawn step by step, where entities are requested, "
                                      "or where the cards need more than 32 frames' worth of cells in one step");
        for (float v : {d.color[0], d.color[1], d.color[2], d.color[3], d.opacity})
          if (!(v >= 0 && v <= 1)) throw std::invalid_argument("colour or opacity outside [0, 1]");
        shape = shapes.get(d.geometry.hash, [&] { return outline(d.geometry, resources); });
      } catch (const std::invalid_argument& e) {
        throw std::invalid_argument("tier1.cards[" + std::to_string(c) + "].draws[" + std::to_string(j) + "]: " + e.what());
      }
      if (shape->empty()) continue;
      const auto [it, fresh] = placed.try_emplace(shape.get(), uint32_t(p.curves.size() / 8), uint32_t(p.words.size()));
      if (fresh) {
        p.curves.insert(p.curves.end(), shape->curves.begin(), shape->curves.end());
        p.words.insert(p.words.end(), shape->words.begin(), shape->words.end());
      }
      CardGlyph g{};
      std::copy_n(d.transform.data(), 4, g.xf);
      std::copy_n(d.transform.data() + 4, 2, g.xfe);
      std::copy_n(shape->box, 4, g.box);  // padded after seeing every step's projection
      std::copy_n(shape->band, 4, g.band);
      for (size_t a = 0; a < 3; ++a) g.color[a] = float(srgb_decode(d.color[a]));
      if (card.domain != schema::RadiometricDomain::DisplayReferred) ir::turn_to_light(g.color);
      g.color[3] = d.color[3] * d.opacity;
      g.loc[0] = it->second.first;
      g.loc[1] = it->second.second;
      g.loc[2] = shape->bands;
      g.loc[3] = p.planes() + uint32_t(s.cards.size() + p.glyphs.size());
      g.meta[0] = pc.draw;
      g.meta[1] = j;
      g.meta[2] = d.fill_rule == schema::FillRule::EvenOdd ? 1u : 0u;
      p.glyphs.push_back(g);
    }
    pc.glyphs = uint32_t(p.glyphs.size()) - pc.first_glyph;
    if (pc.glyphs) p.cards.push_back(pc);
  }
  return slots;
}

// The quad must cover the filter and sample offsets at every step. Measure 1.5 pixels
// in path units using the least pixels per unit along either side of the projected box.
double margin(const float b[4], const float m[6], const M4& t, uint32_t width, uint32_t height) {
  double px[4][2];
  for (int q = 0; q < 4; ++q) {
    const double lx = (q == 1 || q == 2) ? b[2] : b[0], ly = q >= 2 ? b[3] : b[1];
    const double x = m[0] * lx + m[2] * ly + m[4], y = m[1] * lx + m[3] * ly + m[5];
    const double cw = t.at(3, 0) * x + t.at(3, 1) * y + t.at(3, 3);
    if (!(cw > 0)) return 0;
    px[q][0] = (t.at(0, 0) * x + t.at(0, 1) * y + t.at(0, 3)) / cw * 0.5 * width;
    px[q][1] = (t.at(1, 0) * x + t.at(1, 1) * y + t.at(1, 3)) / cw * 0.5 * height;
  }
  double ppu = INFINITY;
  if (b[2] > b[0]) ppu = std::min(ppu, std::hypot(px[1][0] - px[0][0], px[1][1] - px[0][1]) / (double(b[2]) - b[0]));
  if (b[3] > b[1]) ppu = std::min(ppu, std::hypot(px[3][0] - px[0][0], px[3][1] - px[0][1]) / (double(b[3]) - b[1]));
  return ppu > 0 && std::isfinite(ppu) ? 1.5 / ppu : 0;
}

void pad_box(float b[4], double need) {
  const double limit = 0.5 * std::max(double(b[2]) - b[0], double(b[3]) - b[1]);
  const double pad = need > 0 ? std::min(need, limit) : limit;
  if (!std::isfinite(pad)) return;
  b[0] = float(b[0] - pad);
  b[1] = float(b[1] - pad);
  b[2] = float(b[2] + pad);
  b[3] = float(b[3] + pad);
}

// The translation of a place as a float and what it leaves out.
void split(const scene::Vec3d& at, float (&high)[3], float (&low)[3]) {
  for (size_t k = 0; k < 3; ++k) high[k] = float(at[k]), low[k] = float(at[k] - double(high[k]));
}

// The places and the looks of the surfaces, but for those of the runs that are kept.
void write_surfaces(PreparedView& p, const scene::Scene3& s, std::span<const uint8_t> kept) {
  if (!kept.empty() && kept.size() != s.runs.size()) throw std::invalid_argument("view3d: what is kept is of other runs");
  uint32_t steps = 1, looks = 0;
  p.runs.resize(s.runs.size());
  for (size_t r = 0; r < s.runs.size(); ++r) {
    const scene::Run3& run = *s.runs[r].run;
    const uint8_t have = kept.empty() ? 0 : kept[r];
    if (!(have & kKeptPlaces)) p.runs[r].places = p.step_places, p.step_places += uint32_t(run.draws.size()), steps = std::max(steps, run.places);
    if (!(have & kKeptLooks)) p.runs[r].looks = looks, looks += uint32_t(run.draws.size());
  }
  p.places.resize(size_t(steps) * p.step_places), p.looks.resize(looks);
  for (size_t r = 0; r < s.runs.size(); ++r) {
    const auto& draws = s.runs[r].run->draws;
    if (const uint32_t at = p.runs[r].places; at != PreparedView::Run::kKept)
      for (uint32_t k = 0; k < steps; ++k) {
        abi::Place* to = p.places.data() + size_t(k) * p.step_places + at;
        for (const scene::Draw3& d : draws) *to++ = place_of(at_step(d.model, k));
      }
    if (const uint32_t at = p.runs[r].looks; at != PreparedView::Run::kKept)
      for (size_t i = 0; i < draws.size(); ++i) p.looks[at + i] = look_of(draws[i]);
  }
}

// The look of a draw with colours by value or with images, which is never kept: what those are is in the step's records.
abi::Look& look_at(PreparedView& p, const scene::Scene3::Placed& run, size_t r, size_t i) {
  if (p.runs[r].looks == PreparedView::Run::kKept) throw std::invalid_argument("view3d: the looks of draw " + std::to_string(run.first + i) + " can't be kept");
  return p.looks[p.runs[r].looks + i];
}

/// Where a step's grid of what surfaces send on lies, and what it is over.
void put_sent(AroundLight& a, const SentPlaces& s, double exposure) {
  std::ranges::copy(s.middle, a.middle), std::ranges::copy(s.finer, a.finer), std::ranges::copy(s.first, a.first), std::ranges::copy(s.knots, a.knots);
  a.middle[3] = float(double(s.most) * exposure), a.overhead[3] = float(s.at.size());
}
double exposure_of(const scene::View& view) { return 1.0 / (1.2 * std::exp2(double(view.exposure_ev100))); }

}  // namespace
abi::CutterPlace mark_place(const scene::DrawMark& m, const scene::Vec3d& origin, size_t step) {
  const scene::CutterPlace& into = m.into.size() == 1 ? m.into[0] : m.into.at(step);
  abi::CutterPlace place{};
  for (size_t row = 0; row < 3; ++row) {
    double at = into[9 + row];
    for (size_t col = 0; col < 3; ++col) {
      place.rows[row][col] = float(into[3 * col + row]);
      if (m.from_scene) at += into[3 * col + row] * origin[col];
    }
    place.rows[row][3] = float(at);
  }
  return place;
}
abi::MarkShape mark_shape(const scene::Mark& m) {
  const auto held = [](float v) { return std::clamp(v, -1e30F, 1e30F); };
  return {{m.size[0] / 2, m.size[1] / 2}, held(m.near), held(m.far), m.soft, m.full, m.none, {}};
}
namespace {
std::vector<const scene::DrawMark*> all_marks(const scene::Draw3& d) {
  std::vector<const scene::DrawMark*> out;
  out.reserve(d.marks.size());
  for (const scene::DrawMark& m : d.marks) out.push_back(&m);
  return out;
}
// What is painted onto a draw, after `to`, and nothing comes after it: its images' handles come with the others' (FrameData::put_images).
std::byte* put_marks(const scene::Draw3& d, const scene::Vec3d& origin, size_t step, double exposure, std::byte* to) {
  const auto put = [&](const auto& v) {
    static_assert(sizeof v == sizeof(abi::SurfaceImage));
    std::memcpy(to += sizeof v, &v, sizeof v);
  };
  const auto all = all_marks(d);
  const size_t tree = mark_tree_bytes(all);
  put(abi::MarkList{uint32_t(d.marks.size()), d.sheet ? 1u : 0u, d.glass && d.shared_fade > 0 ? 1 / d.shared_fade : 0, tree ? 1 + 4 * uint32_t(d.marks.size()) : 0, {}});
  for (const scene::DrawMark& on : d.marks) {
    const scene::Mark& m = *on.mark;
    put(mark_place(on, origin, step));
    abi::MarkLook look{{m.color[0], m.color[1], m.color[2]}, m.opacity, {m.emission[0], m.emission[1], m.emission[2]}, std::clamp(m.metalness, 0.F, 1.F), std::clamp(m.roughness, 0.F, 1.F), m.coat, m.coat_roughness, 0};
    ir::turn_to_light(look.emission);
    for (float& e : look.emission) e = float(std::max(e, 0.F) * exposure);
    look.bits = (m.colors ? abi::kMarkColours : 0) | (m.metals ? abi::kMarkMetals : 0) | (m.roughens ? abi::kMarkRoughens : 0) | (m.glows ? abi::kMarkGlows : 0) | (m.coats ? abi::kMarkCoats : 0) | (m.coat_roughens ? abi::kMarkCoatRoughens : 0) |
                (m.sheer ? abi::kMarkSheer : 0) | (m.multiplies ? abi::kMarkMultiplies : 0) | (m.shades ? abi::kMarkShades : 0) | (m.image ? abi::kMarkPictured : 0) | (on.from_scene ? abi::kMarkFromScene : 0) |
                (m.sides != schema::MarkSides::Back ? abi::kMarkFront : 0) | (m.sides != schema::MarkSides::Front ? abi::kMarkBack : 0);
    put(look), put(mark_shape(m));
    abi::SurfaceImage image{};
    if (m.image) {
      const auto& t = m.image->to_image;
      image = {{t[0], t[2], t[4]}, 1, {t[1], t[3], t[5]}, m.image->alpha ? 2u : 0u, 0, 0};
    }
    put(image);
  }
  if (tree) put_mark_tree(all, d.marks_room ? d.marks_room->data() : nullptr, origin, step, to += sizeof(abi::SurfaceImage));
  return to;
}

void write_records(PreparedView& p, const scene::Scene3& s, const scene::View& view, std::span<const uint32_t> slots, const Pictured& pictured,
                   uint32_t width, uint32_t height, const scene::Around* darkened) {
  // By a sky that differs by side a surface is shaded as by one that is darkened, of which all arrives.
  const bool apart = lit_apart(s);
  // So is a card in the light that surfaces send on, where nothing is there to darken: the level that stands for all of that light tells
  // nothing of the ways it comes.
  const bool lit_cards = sends(s) && std::ranges::any_of(s.cards, [](const scene::Card& c) { return c.domain == schema::RadiometricDomain::SceneReferred; });
  const bool around = darkened || apart || lit_cards || has_layers(s) || sky_by_side(s);
  const double exposure = exposure_of(view);
  const double aspect = double(width) / height;
  p.steps.reserve(p.steps3d);
  for (uint32_t k = 0; k < p.steps3d; ++k) {
    p.steps.push_back(lighting(s, view, k, exposure, width, height));
    for (const scene::Lamp& l : s.lamps) {
      const auto& v = l.value.at(k);
      std::array<float, 3> much;
      for (size_t c = 0; c < 3; ++c) much[c] = float(double(v.color[c]) * v.strength * exposure);
      p.lamp_light.push_back(much);
    }
  }
  for (uint32_t k = 0; sends(s) && k < std::max<size_t>(s.sent.light.steps.size(), 1); ++k) p.sent.push_back(SentPlaces::of(s, k));
  for (uint32_t k = 0; around && k < p.steps3d; ++k) {
    const auto& sky = s.sky.at(k);
    const auto& fill = s.fill.at(k);
    AroundLight a{};
    for (size_t c = 0; c < 3; ++c) {
      a.overhead[c] = float(double(sky.overhead[c]) * exposure), a.horizon[c] = float(double(sky.horizon[c]) * exposure);
      a.ground[c] = float(double(sky.ground[c]) * exposure), a.fill[c] = float(double(fill.color[c]) * exposure);
    }
    if (sends(s)) put_sent(a, p.sent[p.sent.size() == 1 ? 0 : k], exposure);
    a.fill[3] = darkened ? darkened->reach : 0;
    p.around.push_back(a);
    if (!apart) continue;
    GlintLight g{};
    const ir::OpenLight sent = ir::OpenLight::of({}, {}, s.sent.light.at(k), s.sent.places.size());
    for (size_t c = 0; c < 3; ++c) {
      g.overhead[c] = a.overhead[c], g.horizon[c] = a.horizon[c], g.ground[c] = a.ground[c], g.fill[c] = a.fill[c];
      if (sky.apart != 0)
        for (auto [to, k] : {std::pair{g.overhead, 0}, {g.horizon, 1}, {g.ground, 2}}) to[c] = float(double(sky.mirrored[size_t(k)][c]) * exposure);
      if (fill.apart != 0) g.fill[c] = float(double(fill.mirrored[c]) * exposure);
      g.sent[c] = float(sent.level[c] * exposure);
      for (size_t x = 0; x < 3; ++x) g.along[x][c] = float(sent.slope[x][c] * exposure);
    }
    if (s.picture)
      if (const ir::PictureValue& v = s.picture->value.at(k); v.mirrored != std::array<float, 3>{} || v.matte != std::array<float, 3>{})
        for (size_t c = 0; c < 3; ++c) {
          g.picture.color[c] = float(double(v.mirrored[c]) * exposure), g.picture.color[3] = 1;
          for (size_t x = 0; x < 3; ++x) g.picture.turn[c][x] = v.turn[3 * c + x];
          g.picture.turn[c][3] = float(double(v.matte[c]) * exposure);
        }
    p.glints.push_back(g);
  }
  const uint32_t cards = uint32_t(s.cards.size());
  p.record_count = p.planes() + cards + uint32_t(p.glyphs.size());
  // Each distinct list of colours after them, once.
  constexpr uint32_t kColours = 256, kColourRecords = kColours / 4;  // tier1_geometry.slang
  std::vector<const scene::Draw3*> lists;
  const auto alike = [](const scene::Draw3& a, const scene::Draw3& b) {
    return colours_turn(a) == colours_turn(b) && a.color_by->stops->hash == b.color_by->stops->hash && a.color_by->share == b.color_by->share &&
           (a.color_by->share == 1 || a.material.base_color == b.material.base_color);
  };
  for (size_t r = 0; r < s.runs.size(); ++r) {
    const auto& placed = s.runs[r];
    if (!placed.run->coloured) continue;
    for (std::size_t i = 0; i < placed.run->draws.size(); ++i) {
      const scene::Draw3& draw = placed.run->draws[i];
      if (!draw.color_by || draw.color_by->scale) continue;
      auto at = std::ranges::find_if(lists, [&](const auto* d) { return alike(*d, draw); });
      if (at == lists.end()) at = lists.insert(at, &draw);
      look_at(p, placed, r, i).meta[3] = p.record_count + uint32_t(at - lists.begin()) * kColourRecords;
    }
  }
  const uint32_t first_colour = p.record_count;
  p.record_count += uint32_t(lists.size()) * kColourRecords;
  std::vector<std::vector<std::array<float, 4>>> scales;  // and each distinct scale
  std::vector<uint32_t> scale_at;
  const auto scale_of = [&](const scene::Draw3& d) -> uint32_t {
    if (!d.color_by || !d.color_by->scale) return 0;
    auto list = scene::scale_list(*d.color_by, d.material.base_color);
    const size_t at = size_t(std::ranges::find(scales, list) - scales.begin());
    if (at == scales.size()) scale_at.push_back(p.record_count), p.record_count += uint32_t(list.size() + 3) / 4, scales.push_back(std::move(list));
    return scale_at[at];
  };
  const uint32_t before_images = p.record_count;
  for (size_t r = 0; r < s.runs.size(); ++r)
    for (uint32_t i = 0; (s.runs[r].run->images || s.runs[r].run->cut) && i < s.runs[r].run->draws.size(); ++i)
      if (const auto& d = s.runs[r].run->draws[i]; !d.maps.empty() || says_more(d) || !d.cut_by.empty() || !d.marks.empty()) {
        const uint32_t scale = scale_of(d);  // before the draw's own
        p.images.push_back({s.runs[r].first + i, p.record_count * kImagesARecord, scale});
        look_at(p, s.runs[r], r, i).meta[0] |= p.record_count << kFirstImageFrom;
        const uint32_t entries = before_marks(d) + (d.marks.empty() ? 0 : 1 + 4 * uint32_t(d.marks.size()) + uint32_t(mark_tree_bytes(all_marks(d)) / sizeof(abi::SurfaceImage)));
        p.record_count += (entries + kImagesARecord - 1) / kImagesARecord;
      }
  if (p.record_count > before_images && p.record_count > 1u << (32 - kFirstImageFrom)) throw std::invalid_argument("view3d: too many images, lines and cutters on surfaces");
  p.records.resize(size_t(p.steps3d) * p.record_count);
  for (uint32_t k = 0; k < p.steps3d; ++k)
    for (const auto& on : p.images) {
      auto* to = reinterpret_cast<std::byte*>(p.records.data() + size_t(k) * p.record_count) + size_t(on.first) * sizeof(abi::SurfaceImage);
      for (const scene::SurfaceMap& m : s.draw(on.draw).maps) {
        const auto& t = m.to_image;
        const float strength = m.kind == schema::SurfaceMapKind::Cut ? (float(least_alpha(s.draw(on.draw).cut)) - .5f) / 255 : m.strength;
        const abi::SurfaceImage e{{t[0], t[2], t[4]}, strength, {t[1], t[3], t[5]}, (m.uv_set ? 1u : 0u) | (m.alpha ? 2u : 0u), 0, 0};
        std::memcpy(to += sizeof e, &e, sizeof e);
      }
      if (const auto& lines = s.draw(on.draw).lines) {
        abi::SurfaceLines l{};
        for (size_t c = 0; c < 3; ++c) l.color[c] = float(srgb_decode(lines->color[c]));
        l.opacity = lines->color[3];
        // From one end to the other, both with a line; one alone runs through the middle.
        const uint32_t count[2] = {lines->u, lines->v};
        for (size_t a = 0; a < 2; ++a) l.every[a] = float(count[a] == 1 ? 1 : count[a] ? count[a] - 1 : 0), l.from[a] = count[a] < 2 ? .5f : 0;
        l.from[0] += l.every[0] * lines->part[0], l.every[0] *= lines->part[1] - lines->part[0];
        l.width = float(double(lines->width) / view.frame_size[1] * height);
        std::memcpy(to += sizeof l, &l, sizeof l);
      }
      if (const auto& layers = s.draw(on.draw).layers) {
        const abi::SurfaceLayers l{layers->coat, layers->coat_roughness, layers->anisotropy, layers->turn, {layers->sheen[0], layers->sheen[1], layers->sheen[2]}, layers->sheen_roughness, {}};
        static_assert(sizeof l == sizeof(abi::SurfaceImage));
        std::memcpy(to += sizeof l, &l, sizeof l);
      }
      if (const scene::Draw3& draw = s.draw(on.draw); !draw.cut_by.empty()) {
        if (draw.cut_by.size() > 4) throw std::invalid_argument("view3d: more than four cutters on a surface");
        abi::CutterShapes shapes{};
        auto* const at = to += sizeof shapes;
        for (size_t c = 0; c < draw.cut_by.size(); ++c) {
          const scene::Cutter& cutter = s.cutters.at(draw.cut_by[c]);
          abi::CutterPlace place{{{}, {}, {0, 0, 0, -1}}};
          if (const auto into = scene::into_cutter(cutter, draw, k)) {
            shapes.shape[c] = uint32_t(cutter.shape);
            for (size_t col = 0; col < 4; ++col)
              for (size_t row = 0; row < 3; ++row) place.rows[row][col] = float((*into)[3 * col + row]);
          }
          std::memcpy(to += sizeof place, &place, sizeof place);
        }
        std::memcpy(at, &shapes, sizeof shapes);
      }
      if (const scene::Draw3& draw = s.draw(on.draw); !draw.marks.empty()) to = put_marks(draw, s.origin, k, exposure, to);
    }
  for (std::size_t l = 0; l < lists.size(); ++l) {
    auto table = scene::linear_table(*lists[l]->color_by->stops, lists[l]->color_by->share, lists[l]->material.base_color, kColours);
    if (colours_turn(*lists[l]))
      for (auto& c : table) ir::turn_to_light(c);
    for (uint32_t k = 0; k < p.steps3d; ++k)
      for (uint32_t e = 0; e < kColours; ++e)
        std::copy_n(table[e].data(), 4,
                    p.records[size_t(k) * p.record_count + first_colour + l * kColourRecords + e / 4].mvp + 4 * (e % 4));
  }
  for (size_t l = 0; l < scales.size(); ++l)
    for (uint32_t k = 0; k < p.steps3d; ++k)
      for (size_t e = 0; e < scales[l].size(); ++e)
        std::copy_n(scales[l][e].data(), 4, p.records[size_t(k) * p.record_count + scale_at[l] + e / 4].mvp + 4 * (e % 4));
  std::vector<double> margins(p.glyphs.size());
  for (uint32_t k = 0; k < p.steps3d; ++k) {
    const auto& cam = at_step(view.steps, k);
    const M4 v = of(cam.view_from_world);
    const M4 inv = inverse(v);
    auto& u = p.steps[k];
    for (int a = 0; a < 3; ++a) u.camPos[a] = float(inv.at(a, 3));
    u.camPos[3] = cam.projection == schema::Projection::Perspective ? 1.0f : 0.0f;
    normalized(u.camBack, inv.at(0, 2), inv.at(1, 2), inv.at(2, 2));
    split(s.origin, u.originHigh, u.originLow);
    u.exposure = float(exposure), u.surfaces = s.draw_count, u.records = p.record_count;
    if (!p.draw_count) continue;  // an empty scene's sentinel camera has no projection

    const M4 pv = mul(projection(cam, aspect), v);
    put(u.toClip, pv);
    u.mirrored = det3(v) < 0;
    auto* records = p.records.data() + size_t(k) * p.record_count;
    // A card that stands while the camera does has the records of the first step.
    const auto* first = k && view.steps.size() == 1 ? p.records.data() : nullptr;
    // All glyphs of a card share its depth at a sample, so its layers tie exactly. Compose
    // its double matrix once, also for the padding and all its glyphs' inverse maps.
    size_t next = 0;
    for (uint32_t c = 0; c < cards; ++c) {
      const auto& card = s.cards[c];
      const auto draw = s.draw_count + c;
      auto& r = records[1 + c];
      if (first && card.plane.size() == 1 && (!pictured || pictured(c, 0).nearer == pictured(c, k).nearer)) {
        r = first[1 + c], records[p.planes() + c] = first[p.planes() + c];
        for (; next < p.glyphs.size() && p.glyphs[next].meta[0] == draw; ++next) records[p.glyphs[next].loc[3]] = first[p.glyphs[next].loc[3]];
        continue;
      }
      const M4 clip = transform(r, v, pv, at_step(card.plane, k));
      if (pictured)
        for (size_t col = 0; col < 4; ++col) r.mvp[4 * col + 2] = float(r.mvp[4 * col + 2] * pictured(c, k).nearer);
      r.base[3] = 1;
      r.emission[3] = 1;  // lit paper: roughness 1, no metal or emission
      r.meta[0] = kFlagTranslucent | kFlagDoubleSided | (card.domain == schema::RadiometricDomain::DisplayReferred ? kFlagDisplay : 0u);
      r.meta[2] = slots[c];
      r.meta[3] = p.planes() + c;
      const auto depth = detail::card_depth_plane(r.mvp, width, height);
      std::memcpy(records[r.meta[3]].mvp, depth.data(), sizeof r.mvp);
      const auto anchor = detail::card_anchor(r.mvp, width, height);
      while (next < p.glyphs.size() && p.glyphs[next].meta[0] == draw) {
        const auto& g = p.glyphs[next];
        const auto& xf = card.content->draws[g.meta[1]].transform;
        margins[next] = std::max(margins[next], margin(g.box, xf.data(), clip, width, height));
        const auto rows = detail::card_glyph_map(clip.m.data(), xf.data(), width, height, anchor);
        auto& map = records[g.loc[3]];
        std::memcpy(map.mvp, rows[0].data(), sizeof map.mvp);
        std::memcpy(map.model, rows[1].data(), sizeof map.model);
        std::memcpy(map.normal, rows[2].data(), sizeof map.normal);
        ++next;
      }
    }
  }
  for (size_t i = 0; i < margins.size(); ++i) pad_box(p.glyphs[i].box, margins[i]);
  p.display = p.list->display;
  p.display.resize((p.draw_count + 31) / 32);
  for (uint32_t c = 0; c < cards; ++c)
    if (const uint32_t draw = s.draw_count + c; s.cards[c].domain == schema::RadiometricDomain::DisplayReferred) p.display[draw / 32] |= 1u << (draw % 32);
  if (!p.air_draw) return;
  p.display.resize(p.air_draw / 32 + 1);
  p.display[p.air_draw / 32] |= 1u << (p.air_draw % 32);
  for (uint32_t k = 0; k < p.steps3d; ++k) p.records[size_t(k) * p.record_count + 1 + cards].meta[2] = s.draw_count + uint32_t(p.entities.size()) - 1;  // nobody's
}

// The steps' mean light, for one picture of a scene in which nothing else changes.
void add_mean_light(PreparedView& p, const scene::Scene3& s, const scene::View& view) {
  StepUniforms mean = p.steps[0];
  double env[3]{}, slope[9]{};
  for (StepUniforms& u : p.steps)
    for (size_t k = 0; k < 9; ++k) slope[k] += slope_at(u, k);
  for (size_t k = 0; k < 9; ++k) slope_at(mean, k) = float(slope[k] / p.steps3d);
  for (const StepUniforms& u : p.steps)
    for (size_t c = 0; c < 3; ++c) {
      env[c] += u.env[c];
    }
  for (size_t c = 0; c < 3; ++c) {
    mean.env[c] = float(env[c] / p.steps3d);
  }
  for (size_t l = 0; l < p.lights; ++l) {
    std::array<float, 3> much;
    for (size_t c = 0; c < 3; ++c) {
      double sum = 0;
      for (size_t k = 0; k < p.steps3d; ++k) sum += p.lamp_light[k * p.lights + l][c];
      much[c] = float(sum / p.steps3d);
    }
    p.lamp_light.push_back(much);
    if (l < kMaxLights) std::copy_n(much.begin(), 3, mean.lightE[l]);
  }
  for (size_t l = 0; l < std::min<size_t>(p.lights, kMaxLights); ++l)
    for (const StepUniforms& u : p.steps)  // a step at which it is out has no direction
      if (u.lightDir[l][0] != 0 || u.lightDir[l][1] != 0 || u.lightDir[l][2] != 0) {
        std::copy_n(u.lightDir[l], 3, mean.lightDir[l]);
        break;
      }
  p.steps.push_back(mean);
  const auto add_mean = [&]<class T>(std::vector<T>& of) {
    if (of.empty()) return;
    using Words = std::array<float, sizeof(T) / 4>;
    std::array<double, sizeof(T) / 4> sum{};
    for (const T& a : of)
      for (size_t k = 0; k < sum.size(); ++k) sum[k] += std::bit_cast<Words>(a)[k];
    Words all;
    for (size_t k = 0; k < sum.size(); ++k) all[k] = float(sum[k] / p.steps3d);
    of.push_back(std::bit_cast<T>(all));
  };
  add_mean(p.around), add_mean(p.glints);
  if (p.sent.size() > 1) p.sent.push_back(SentPlaces::of(s, p.steps3d));
  if (!p.sent.empty() && !p.around.empty()) put_sent(p.around.back(), p.sent.back(), exposure_of(view));  // where a grid lies is no number to add
  p.records.resize(p.records.size() + p.record_count);
  std::copy_n(p.records.begin(), p.record_count, p.records.end() - p.record_count);
}

PreparedView prepare(const scene::FrameDescription& desc, const schema::PresetSettingsT& settings,
                     const ResourceFn& resources, SlugCache& shapes, std::shared_ptr<const DrawList> list, const Pictured& pictured,
                     std::span<const uint8_t> kept) {
  const auto& s = *desc.scene3;
  if (s.lamps.size() > ir::kMostLamps) throw std::invalid_argument("tier1.lamps: more than " + std::to_string(ir::kMostLamps) + " lamps");
  // The high 16 bits of a fragment key are the draw; 0xFFFFFFFF means no draw.
  if (s.draw_count + s.cards.size() + (asks_air(desc) ? 1 : 0) > 65535) throw std::invalid_argument("tier1: more than 65535 mesh and card draws");
  const auto width = settings.output_width, height = settings.output_height;
  if (!width || !height) throw std::invalid_argument("view3d: empty output extent");
  if (!s.cards.empty() && (width > 65536 || height > 65536)) throw std::invalid_argument("view3d: card anchor exceeds 16 bits");
  PreparedView p;
  p.steps3d = uint32_t(scene::scene3_steps(desc));
  p.maps = uint32_t(desc.maps.size());
  if (p.steps3d > 2 && !s.middle && p.steps3d != settings.shutter_steps) throw std::invalid_argument("view3d: shutter step count mismatch");
  p.lights = uint32_t(s.lamps.size());
  p.draw_count = s.draw_count + uint32_t(s.cards.size());
  if (asks_air(desc)) p.air_draw = p.draw_count, p.air_look = air_look(desc, settings);
  p.list = list ? std::move(list) : std::make_shared<const DrawList>(DrawList::of(s, p.steps3d));
  const auto slots = pack_cards(p, s, resources, shapes, pictured);
  if (p.air_draw) p.entities.push_back(0);
  write_surfaces(p, s, kept);
  write_records(p, s, *desc.view, slots, pictured, width, height, desc.around.get());
  if (p.steps3d > 1 && scene::moving_steps(desc) == 1 && scene::only_dims(s)) add_mean_light(p, s, *desc.view);
  return p;
}

}  // namespace

namespace {
M4 raster_of(uint32_t width, uint32_t height) {  // clip to pixels
  M4 m;
  m.at(0, 0) = .5 * width, m.at(0, 3) = .5 * width;
  m.at(1, 1) = -.5 * height, m.at(1, 3) = .5 * height;
  m.at(2, 2) = m.at(3, 3) = 1;
  return m;
}

M4 pixels_to_clip(uint32_t width, uint32_t height) {
  M4 m;
  m.at(0, 0) = 2. / width, m.at(0, 3) = -1;
  m.at(1, 1) = -2. / height, m.at(1, 3) = 1;
  m.at(2, 2) = m.at(3, 3) = 1;
  return m;
}

// The camera of a frame described at two instants, at every other (scene::EyeBetween), in pixels.
struct Eye {
  scene::EyeBetween between;
  double aspect;
  M4 raster, back;
  Eye(const scene::FrameDescription& d, uint32_t width, uint32_t height)
      : between(d.view->steps), aspect(double(width) / height), raster(raster_of(width, height)), back(pixels_to_clip(width, height)) {}
  M4 pixels(double at) const { return mul(mul(raster, projection(between.lens(at), aspect)), inverse(M4{between.world_from_view(at)})); }           // from the world
  M4 world(double at) const { return mul(M4{between.world_from_view(at)}, mul(inverse(projection(between.lens(at), aspect)), back)); }  // from pixels
};
// Whether a frame is described at two instants, with the middle between them or without (scene::with_middle).
bool at_two(const scene::FrameDescription& d) {
  const size_t steps = scene::moving_steps(d);
  return steps == 2 || (steps == 3 && d.scene3 && d.scene3->middle);
}

// Where something is at step `end` that a view sees at step `own`, by its matrices at `places` steps. One that shows nowhere at
// the end comes or goes in between, and its matrix there says nothing of its way: it is carried on, evenly, from the nearest
// two steps on the view's side that show it, and stands still where one alone does. What would have shrunk to nothing by then,
// going on so, does have its matrix there.
template <class Model>
M4 place_at(const Model& model, uint32_t places, uint32_t own, uint32_t end) {
  const M4 there = model(end);
  if (end == own) return there;
  const double least = scene::kNoSide * scene::largest_side(model(own).m);
  const auto shows = [&](const M4& m) { return scene::largest_side(m.m) > least; };
  if (shows(there)) return there;
  const int64_t back = end < own ? 1 : -1;
  int64_t near = int64_t(end) + back;
  while (near != own && !shows(model(uint32_t(near)))) near += back;
  M4 out = model(uint32_t(near));
  if (near + back < 0 || near + back >= places) return out;
  const M4 a = out, b = model(uint32_t(near + back));
  if (!shows(b)) return out;
  int gone = 0;  // of its three directions
  for (int c = 0; c < 4; ++c) {
    double along = 0, had = 0;
    for (int r = 0; r < 3; ++r) {
      out.at(r, c) += (a.at(r, c) - b.at(r, c)) * double((near - int64_t(end)) * back);
      along += out.at(r, c) * a.at(r, c), had += a.at(r, c) * a.at(r, c);
    }
    if (c == 3 || along > 0 || had == 0) continue;
    for (int r = 0; r < 3; ++r) out.at(r, c) = 0;
    ++gone;
  }
  return gone > 1 ? there : out;
}

// Where a view's instant and the ends of its part of the shutter have the world in pixels, and a draw in the world.
struct Way {
  struct Places {
    M4 at[2];
  };
  bool two;            // the frame is described at two instants, and has no step at the ends
  ViewPart part;
  double own = 0, end[2]{};  // then, in sixteenths of the shutter
  M4 there[2], unview;  // the world to pixels at the ends, and pixels to the world at the view's instant
  Way(const scene::FrameDescription& d, uint32_t width, uint32_t height, ViewPart part)
      : two(at_two(d)), part(part) {
    if (two) {
      const bool middle = scene::moving_steps(d) == 3;
      own = middle ? 8 : part.at ? 12 : 4;
      end[0] = own - (middle ? 8 : 4), end[1] = own + (middle ? 8 : 4);
      const Eye eye(d, width, height);
      for (int e = 0; e < 2; ++e) there[e] = eye.pixels(end[e]);
      unview = eye.world(own);
      return;
    }
    const auto& cameras = d.view->steps;
    const double aspect = double(width) / height;
    const M4 raster = raster_of(width, height);
    for (int e = 0; e < 2; ++e) {
      const auto& cam = at_step(cameras, e ? part.to : part.from);
      there[e] = mul(raster, mul(projection(cam, aspect), of(cam.view_from_world)));
    }
    const auto& cam = at_step(cameras, part.at);
    unview = mul(inverse(of(cam.view_from_world)), mul(inverse(projection(cam, aspect)), pixels_to_clip(width, height)));
  }
  Places of_draw(const scene::Scene3& s, const scene::Draw3& d) const {
    const auto model = [&](uint32_t step) { return of(seen_from(d.model[step], s.origin)); };
    if (d.model.size() < 2) return {{model(0), model(0)}};
    if (!two) return {{place_at(model, uint32_t(d.model.size()), part.at, part.from), place_at(model, uint32_t(d.model.size()), part.at, part.to)}};
    const scene::Between way(model(0).m, model(uint32_t(d.model.size()) - 1).m);
    return {{M4{way.at(end[0])}, M4{way.at(end[1])}}};
  }
};

// Rows of `there` after `goes` after `unview`, less the identity's: of x, y, w and, of four, the depth. `goes` is affine.
template <size_t kRows>
void put_rows(std::array<float*, kRows> to, const M4& there, const M4& goes, const M4& unview) {
  constexpr int kOf[4] = {0, 1, 3, 2};
  for (size_t k = 0; k < kRows; ++k) {
    const int row = kOf[k];
    double at[4];
    for (int c = 0; c < 4; ++c)
      at[c] = there.at(row, 0) * goes.at(0, c) + there.at(row, 1) * goes.at(1, c) + there.at(row, 2) * goes.at(2, c) + (c == 3 ? there.at(row, 3) : 0);
    for (int c = 0; c < 4; ++c)
      to[k][c] = float(at[0] * unview.at(0, c) + at[1] * unview.at(1, c) + at[2] * unview.at(2, c) + at[3] * unview.at(3, c) - (c == row));
  }
}
M4 identity() {
  M4 m;
  for (int k = 0; k < 4; ++k) m.at(k, k) = 1;
  return m;
}
// f(number, how many places it has, model(step)) of each draw, then of each card.
template <class F>
void each_placed(const scene::Scene3& s, F&& f) {
  s.each_draw([&](uint32_t i, const scene::Draw3& draw) {
    // A cap is a different section of the same cutter in each view. Its model is flattened when another mesh
    // stands for the section. The cutter's unflattened poses give the motion; its mesh-local offset cancels.
    const auto poses = draw.cap_on ? std::span(s.cutters[draw.cap_on->cutter].place) : std::span(draw.model);
    f(size_t(i), uint32_t(poses.size()), [&](uint32_t step) { return of(seen_from(poses[step], s.origin)); });
  });
  for (size_t c = 0; c < s.cards.size(); ++c)
    f(s.draw_count + c, uint32_t(s.cards[c].plane.size()), [&](uint32_t step) { return of(s.cards[c].plane[step]); });
}
}  // namespace

std::array<double, 16> card_clip(const scene::FrameDescription& d, size_t card, uint32_t width, uint32_t height, uint32_t step) {
  const auto& cam = at_step(d.view->steps, step);
  return mul(mul(projection(cam, double(width) / height), of(cam.view_from_world)), of(at_step(d.scene3->cards.at(card).plane, step))).m;
}

std::array<double, 16> card_clip_at(const scene::FrameDescription& d, size_t card, uint32_t width, uint32_t height, double sixteenths) {
  const scene::EyeBetween eye(d.view->steps);
  const auto& plane = d.scene3->cards.at(card).plane;
  const M4 there = plane.size() > 1 ? M4{scene::Between(of(plane.front()).m, of(plane.back()).m).at(sixteenths)} : of(plane.front());
  return mul(mul(projection(eye.lens(sixteenths), double(width) / height), inverse(M4{eye.world_from_view(sixteenths)})), there).m;
}

std::array<double, 16> draw_clip(const scene::FrameDescription& d, uint32_t draw, uint32_t width, uint32_t height, uint32_t step) {
  const auto& cam = at_step(d.view->steps, step);
  return mul(mul(projection(cam, double(width) / height), of(cam.view_from_world)), of(seen_from(at_step(d.scene3->draw(draw).model, step), d.scene3->origin))).m;
}

void widen(float (&clip)[16], uint32_t width, uint32_t height, const std::array<uint32_t, 2>& to, uint32_t margin) {
  const float across = float(double(width) / to[0]), down = float(double(height) / to[1]);
  const float right = float(double(width + 2 * margin) / to[0] - 1), up = float(1 - double(height + 2 * margin) / to[1]);
  for (int c = 0; c < 4; ++c) {
    clip[c * 4] = clip[c * 4] * across + clip[c * 4 + 3] * right;
    clip[c * 4 + 1] = clip[c * 4 + 1] * down + clip[c * 4 + 3] * up;
  }
}

bool has_layers(const scene::Scene3& s) {
  return std::ranges::any_of(s.runs, [](const auto& placed) { return placed.run->layers; });
}
bool drawn_out(const scene::Scene3& s) {
  return std::ranges::any_of(s.runs, [](const auto& placed) {
    return placed.run->layers && std::ranges::any_of(placed.run->draws, [](const scene::Draw3& d) { return d.layers && d.layers->anisotropy > 0; });
  });
}
bool sky_by_side(const scene::Scene3& s) {
  return std::ranges::any_of(s.sky.values, [](const ir::SkyValue& v) { return v.overhead != v.ground || v.horizon != v.ground; });
}
bool mirrors_picture(const scene::Scene3& s) {
  return s.picture && std::ranges::any_of(s.picture->value.values, [](const ir::PictureValue& v) { return v.mirrored != std::array<float, 3>{}; });
}
bool lit_apart(const scene::Scene3& s) {
  const auto apart = [](const auto& v) { return v.apart != 0; };
  return std::ranges::any_of(s.sky.values, apart) || std::ranges::any_of(s.fill.values, apart) || mirrors_picture(s);
}

abi::Place place_of(const scene::Pose& pose) {
  abi::Place p{};
  for (int c = 0; c < 3; ++c)
    for (int r = 0; r < 3; ++r) p.turn[3 * c + r] = pose.turn[size_t(4 * c + r)];
  split(pose.at, p.high, p.low);
  if (det3(of(pose.turn)) < 0) p.word |= abi::kMirrors;
  return p;
}
static uint32_t flags_of(const scene::Draw3& d) {
  uint32_t flags = (scene::bends(d) ? kFlagGlass : d.translucent ? kFlagTranslucent | (d.glass ? kFlagGlass : 0u) : 0u) |
                   (d.domain == schema::RadiometricDomain::DisplayReferred ? kFlagDisplay : 0u) | (d.double_sided ? kFlagDoubleSided : 0u);
  if (scene::shows_sky(d)) flags |= kFlagGlass;  // with kFlagDisplay: light of its own, tier1_scene.slang's kOwnLight
  for (const scene::SurfaceMap& m : d.maps)
    if (m.kind <= schema::SurfaceMapKind::Cut) flags |= 1u << kImageKindsFrom << uint32_t(m.kind);
  return flags | (says_more(d) ? kFlagMore : 0u) | (d.cut_by.empty() ? 0u : kFlagOpened);
}
// Beside a chunk's run.
// The look of a shader's surface doesn't say that it is painted, by which it is told to be one (images.slang, wearsShader): its chunks do.
static uint32_t chunk_flags(const scene::Draw3& d) { return flags_of(d) | (d.color_by && !d.color_by->scale ? kFlagColoured : 0u) | (d.marks.empty() ? 0u : kFlagMore); }
abi::Look look_of(const scene::Draw3& d) {
  abi::Look l{};
  const auto& mat = d.material;
  std::copy_n(mat.base_color.data(), 4, l.base);
  if (colours_turn(d)) ir::turn_to_light(l.base);
  if (d.color_by && !d.color_by->scale) {
    const auto place = scene::value_place(*d.color_by);
    std::copy_n(place.data(), 3, l.base);
    l.params[1] = place[3];
  }
  if (d.clear && d.clear->thin) l.params[1] = d.clear->ior;  // see_through.slang's `film`
  std::copy_n(mat.emission.data(), 3, l.emission);
  if (!emission_turns_at_pixel(flags_of(d))) ir::turn_to_light(l.emission);  // none of what is shown as it is
  l.emission[3] = mat.roughness;
  l.params[0] = mat.metalness, l.params[3] = mat.specular - 1;
  l.meta[0] = flags_of(d) | (d.shader ? kWearsShader : 0u);
  l.meta[1] = d.casts_shadows ? kCasts : 0;
  l.meta[2] = std::bit_cast<std::uint32_t>(mat.in_air);
  return l;
}

abi::Look PreparedView::look(const scene::Scene3& s, uint32_t draw) const {
  const size_t r = size_t(std::ranges::upper_bound(list->runs, draw) - list->runs.begin()) - 1;
  return runs[r].looks == Run::kKept ? look_of(s.draw(draw)) : looks[runs[r].looks + draw - list->runs[r]];
}

ClipOf::ClipOf(const scene::FrameDescription& d, uint32_t width, uint32_t height, uint32_t step) : origin_(d.scene3->origin) {
  const auto& cam = at_step(d.view->steps, step);
  const M4 view = of(cam.view_from_world);
  clip_ = mul(projection(cam, double(width) / height), view).m, mirrored_ = det3(view) < 0;
}
std::array<float, 16> ClipOf::operator()(const scene::Pose& pose) const {
  std::array<float, 16> out;
  put(out.data(), mul(M4{clip_}, of(seen_from(pose, origin_))));
  return out;
}
bool ClipOf::mirrors(const scene::Pose& pose) const { return (det3(of(pose.turn)) < 0) != mirrored_; }

std::vector<DrawEnds> prepare_ends(const scene::FrameDescription& d, uint32_t width, uint32_t height, std::span<const uint32_t> draws, ViewPart part) {
  std::vector<DrawEnds> out(draws.size());
  const Way way(d, width, height, part);
  const ClipOf clip(d, width, height, part.at);
  // Copies stand where their places say, from the scene's origin.
  scene::Pose world{scene::Mat4{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
  world.at = d.scene3->origin;
  const bool mirrored = clip.mirrors(world);
  for (size_t i = 0; i < draws.size(); ++i) {
    const scene::Draw3& draw = d.scene3->draw(draws[i]);
    std::ranges::copy(clip(draw.copied ? world : at_step(draw.model, part.at)), out[i].clip);
    split(d.scene3->origin, out[i].origin_high, out[i].origin_low);
    out[i].mirrored = mirrored;
    const Way::Places place = draw.copied ? Way::Places{{identity(), identity()}} : way.of_draw(*d.scene3, draw);
    for (int e = 0; e < 2; ++e) {
      const M4 m = mul(way.there[e], place.at[e]);
      for (int c = 0; c < 4; ++c)
        for (int row = 0; row < 4; ++row) out[i].end[e][row][c] = float(m.at(row < 2 ? row : 5 - row, c));
    }
  }
  return out;
}

std::vector<abi::CopyStep> prepare_copies(const scene::FrameDescription& d, uint32_t width, uint32_t height, uint32_t steps,
                                          std::span<const std::pair<uint32_t, regions::Box>> draws) {
  const scene::Scene3& s = *d.scene3;
  std::vector<abi::CopyStep> out(draws.size() * steps);
  for (uint32_t k = 0; k < steps; ++k) {
    const auto& cam = at_step(d.view->steps, k);
    const M4 lens = projection(cam, double(width) / height), pv = mul(lens, of(cam.view_from_world));
    std::map<std::pair<ir::Hash, uint32_t>, regions::Box> wholes;  // of what one row shows, in all its draws
    for (size_t i = 0; i < draws.size(); ++i) {
      const scene::Draw3& draw = s.draw(draws[i].first);
      const M4 model = of(seen_from(at_step(draw.model, k), s.origin)), clip = mul(pv, model), below = of(at_step(draw.copied->below, k));
      const regions::Box& box = draws[i].second;
      abi::CopyStep& to = out[i * steps + k];
      M4 half;  // the box's half axes and its middle
      for (int a = 0; a < 3; ++a) half.at(a, a) = (double(box.hi[a]) - box.lo[a]) / 2, half.at(a, 3) = (double(box.hi[a]) + box.lo[a]) / 2;
      half.at(3, 3) = 1;
      const M4 there = mul(below, half);
      const scene::Pose& own = at_step(draw.model, k);
      for (int a = 0; a < 3; ++a) to.place.high[a] = float(own.at[a]), to.place.low[a] = float(own.at[a] - to.place.high[a]);
      for (int a = 0; a < 9; ++a) to.place.turn[a] = own.turn[a / 3 * 4 + a % 3];
      for (int c = 0; c < 4; ++c)
        for (int row = 0; row < 4; ++row) to.clip[c][row] = float(clip.at(row, c));
      for (int row = 0; row < 3; ++row)
        for (int c = 0; c < 4; ++c)
          to.box[row][c] = float(there.at(row, c)), to.below[row][c] = float(below.at(row, c));
      to.focal = float(lens.at(1, 1) * height / 2);
      if (!draw.copied->thins) continue;
      regions::Box& whole = wholes.try_emplace({draw.copied->places->hash, draw.copied->child}, regions::Box{{HUGE_VALF, HUGE_VALF, HUGE_VALF}, {-HUGE_VALF, -HUGE_VALF, -HUGE_VALF}}).first->second;
      for (int row = 0; row < 3; ++row) {
        const double wide = std::abs(there.at(row, 0)) + std::abs(there.at(row, 1)) + std::abs(there.at(row, 2));
        whole.lo[row] = std::min(whole.lo[row], float(there.at(row, 3) - wide)), whole.hi[row] = std::max(whole.hi[row], float(there.at(row, 3) + wide));
      }
    }
    for (size_t i = 0; i < draws.size(); ++i) {
      const scene::Copied& c = *s.draw(draws[i].first).copied;
      if (!c.thins) continue;
      const regions::Box& whole = wholes.at({c.places->hash, c.child});
      for (int row = 0; row < 3; ++row) out[i * steps + k].whole[row] = (whole.lo[row] + whole.hi[row]) / 2, out[i * steps + k].half[row] = (whole.hi[row] - whole.lo[row]) / 2;
    }
  }
  return out;
}

std::vector<uint32_t> prepare_rims(const scene::FrameDescription& d, uint32_t width, uint32_t height, uint32_t margin, ViewPart part) {
  // moved.slang: the camera, then one word per draw pointing to the first of its cutting surfaces.
  const auto& scene = *d.scene3;
  std::vector<uint32_t> out;
  const auto along = [&](const auto& value) {
    const auto at = out.size();
    out.resize(at + sizeof value / sizeof(uint32_t));
    std::memcpy(out.data() + at, &value, sizeof value);
  };
  const size_t first = sizeof(SurfaceCamera) / sizeof(uint32_t);
  for (const auto& placed : scene.runs) {
    if (!placed.run->cut) continue;
    uint32_t draw = placed.first;
    for (const auto& w : placed.run->draws) {
      if (!w.cut_by.empty() && !w.translucent && !scene::shape_changes(w)) {
        const auto local = inverse(of(seen_from(scene::step_of(w.model, part.at), scene.origin)));
        size_t previous = 0;
        for (const uint32_t c : w.cut_by) {
          const auto& cutter = scene.cutters[c];
          if (!scene::slides(cutter, w, std::max(w.model.size(), cutter.place.size()))) continue;
          // Map a point on this view's surface into the cutter as the draw moves, without first rounding
          // the scene's (possibly very large) coordinates to floats.
          const auto at = [&](uint32_t step) {
            const auto into = scene::into_cutter(cutter, w, step);
            if (!into) return std::optional<abi::CutterPlace>{};
            M4 m = identity();
            for (size_t i = 0; i < 12; ++i) m.m[4 * (i / 3) + i % 3] = (*into)[i];
            const M4 combined = mul(m, local);
            abi::CutterPlace rows;
            for (int r = 0; r < 3; ++r)
              for (int k = 0; k < 4; ++k) rows.rows[r][k] = float(combined.at(r, k));
            return std::optional(rows);
          };
          const auto now = at(part.at), from = at(part.from), to = at(part.to);
          if (!now || !from || !to) continue;
          if (out.empty()) {
            along(surface_camera(scene::step_of(d.view->steps, part.at), width, height, margin));
            out.resize((out.size() + scene.draw_count + 3) & ~size_t(3));
          }
          out[previous ? previous : first + draw] = uint32_t(out.size());
          previous = out.size();
          along(std::array<uint32_t, 4>{0, uint32_t(cutter.shape), 0, 0});
          along(*now), along(*from), along(*to);
        }
      }
      ++draw;
    }
  }
  return out;
}

std::vector<std::vector<DrawMotion>> prepare_motions(const scene::FrameDescription& d, uint32_t width, uint32_t height,
                                                     std::span<const ViewPart> parts) {
  std::vector<std::vector<DrawMotion>> out(parts.size(), std::vector<DrawMotion>(d.scene3->draw_count + d.scene3->cards.size()));
  std::vector<Way> ways;
  for (const ViewPart& part : parts) ways.emplace_back(d, width, height, part);
  // Under a camera that moves, all that stands still has one motion.
  std::vector<DrawMotion> still;
  if (d.view->steps.size() > 1)
    for (const Way& way : ways)
      for (int e = 0; e < 2; ++e) {
        auto& rows = (e ? still.back() : still.emplace_back()).end[e];
        put_rows<3>({rows[0], rows[1], rows[2]}, way.there[e], identity(), way.unview);
      }
  each_placed(*d.scene3, [&](size_t i, uint32_t places, const auto& model) {
    // A plane has no distinguished tangent coordinates. Carry the point with the body, then project
    // it onto the plane at the end. Translation of the cutter within its own plane changes nothing.
    const auto& s = *d.scene3;
    const auto cap = !s.cutters.empty() && i < s.draw_count ? s.draw(uint32_t(i)).cap_on : std::nullopt;
    if (cap && s.cutters[cap->cutter].shape == schema::CutterShape::HalfSpace) {
      const auto& body = s.draw(cap->body);
      const auto at = [&](uint32_t k) { return of(seen_from(scene::step_of(body.model, k), s.origin)); };
      for (size_t k = 0; k < ways.size(); ++k) {
        const Way& way = ways[k];
        const M4 back = inverse(at(way.part.at));
        for (int e = 0; e < 2; ++e) {
          const uint32_t step = e ? way.part.to : way.part.from;
          const M4 plane = inverse(model(places == 1 ? 0 : step));
          double length2 = 0;
          for (int r = 0; r < 3; ++r) length2 += plane.at(2, r) * plane.at(2, r);
          M4 onto = identity();
          if (length2 > 0)
            for (int r = 0; r < 3; ++r)
              for (int c = 0; c < 4; ++c) onto.at(r, c) -= plane.at(2, r) * plane.at(2, c) / length2;
          auto& rows = out[k][i].end[e];
          put_rows<3>({rows[0], rows[1], rows[2]}, way.there[e], mul(onto, mul(at(step), back)), way.unview);
        }
      }
      return;
    }
    const bool moves = places > 1;
    if (!moves) {
      for (size_t k = 0; k < still.size(); ++k) out[k][i] = still[k];
      return;
    }
    std::optional<scene::Between> between;
    if (ways.front().two) between.emplace(model(0).m, model(places - 1).m);
    for (size_t k = 0; k < ways.size(); ++k) {
      const Way& way = ways[k];
      // One that has no size where the view sees it shows nowhere in it, and has no motion: its matrix has no inverse.
      const auto side = [&](uint32_t step) { return scene::largest_side(model(step).m); };
      if (moves && !between && side(way.part.at) <= scene::kNoSide * std::max(side(way.part.from), side(way.part.to))) continue;
      M4 now;  // the world to the draw's own
      if (!between) now = inverse(M4{scene::thickened(model(way.part.at).m)});
      for (int e = 0; e < 2; ++e) {
        auto& rows = out[k][i].end[e];
        put_rows<3>({rows[0], rows[1], rows[2]}, way.there[e],
                    between ? M4{between->way(way.own, way.end[e])} : mul(place_at(model, places, way.part.at, e ? way.part.to : way.part.from), now), way.unview);
      }
    }
  });
  return out;
}

Poses prepare_poses(const scene::FrameDescription& d, uint32_t width, uint32_t height) {
  if (scene::moving_steps(d) > 1 && !at_two(d)) throw std::invalid_argument("view3d: the poses are those of a frame described at two instants");
  Poses out;
  out.draws.resize(d.scene3->draw_count + d.scene3->cards.size());
  const Eye eye(d, width, height);
  const M4 unview = eye.world(8);
  std::map<uint32_t, std::vector<M4>> pixels;  // the world to pixels at so many instants
  const auto put = [&](double turn, bool bends, const auto& way) {  // way(at), from the middle to there
    const uint32_t steps = turn < 1e-4 ? 0 : 2 * uint32_t(std::ceil(turn / kPoseTurn / 2));  // of its turn
    const uint32_t count = steps || bends ? std::max(steps, 2u) + 1 : 2;
    const Poses::Draw at{uint32_t(out.rows.size()), count};
    auto& there = pixels[count];
    const auto time = [&](uint32_t k) { return 16. * k / (count - 1); };
    for (uint32_t k = uint32_t(there.size()); k < count; ++k) there.push_back(eye.pixels(time(k)));
    for (uint32_t k = 0; k < count; ++k) {
      PoseRows& to = out.rows.emplace_back();
      put_rows<4>({to.x, to.y, to.w, to.depth}, there[k], way(time(k)), unview);
    }
    return at;
  };
  Poses::Draw still;  // what every draw that holds still has
  if (eye.between.moves()) still = put(eye.between.turn(), eye.between.zooms(), [](double) { return identity(); });
  each_placed(*d.scene3, [&](size_t i, uint32_t places, const auto& model) {
    if (places < 2) {
      out.draws[i] = still;
      return;
    }
    const scene::Between between(model(0).m, model(places - 1).m);
    out.draws[i] = put(eye.between.turn() + between.turn(), eye.between.zooms(), [&](double at) { return M4{between.way(8, at)}; });
  });
  return out;
}

std::vector<DrawList::Surface> DrawList::surfaces_of(const scene::Scene3& s, uint32_t steps3d) {
  std::vector<Surface> out;
  if (std::ranges::none_of(s.runs, [](const scene::Scene3::Placed& p) { return p.run->formula || p.run->sampled; })) return out;
  uint32_t group = 0;
  for (const exprnodes::Group& g : exprnodes::groups_of(s)) {
    for (const exprnodes::Member& m : g.members) {
      if (m.of != exprnodes::Member::Of::Itself) continue;  // no surface, but what goes with one
      const scene::Kernel& k = s.draw(m.draw).kernel;
      const uint32_t steps = exprnodes::leaf_steps(k);
      if ((steps != 1 && steps != steps3d) || (k.leaf_count && k.params.size() != size_t(steps) * k.leaf_count))
        throw std::invalid_argument("tier1.draws[" + std::to_string(m.draw) + "]: the surface's leaves disagree with the shutter's steps");
      out.push_back({m.draw, m.layout, group, m.offset});
    }
    ++group;
  }
  for (const shapes::Group& g : shapes::groups_of(s)) {
    for (const shapes::Member& m : g.members) {
      const scene::Shape& of = *s.draw(m.draw).shape;
      if (m.layout.steps != 1 && m.layout.steps != steps3d) throw std::invalid_argument("tier1.draws[" + std::to_string(m.draw) + "]: the mesh's moments disagree with the shutter's steps");
      if (of.triangles > UINT32_MAX / 3) throw std::invalid_argument("tier1.draws[" + std::to_string(m.draw) + "]: more triangles than are numbered");
      out.push_back({m.draw, {}, group, m.offset, m.layout, of.mesh, 3 * of.triangles});
    }
    ++group;
  }
  std::ranges::sort(out, {}, &Surface::draw);
  return out;
}
// Light of the other kind in the air before a film would make it one of two fragments (see_through.slang); and a line may lie
// before it.
bool DrawList::takes_films(const scene::Scene3& s) {
  return s.lines.empty() && std::ranges::none_of(s.densities, [](const scene::Density& d) { return d.domain == schema::RadiometricDomain::DisplayReferred; });
}
DrawList::Part DrawList::part(const scene::Draw3& d) const {
  if (!d.translucent) return Part::Opaque;
  if (scene::bends(d)) return d.material.base_color[3] > 0 ? Part::Clear : Part::Others;
  const bool still = d.model.size() == 1 && (d.kind != scene::Draw3::Kind::Kernel || exprnodes::leaf_steps(d.kernel) == 1) &&
                     (d.kind != scene::Draw3::Kind::Shape || shapes::steps_of(*d.shape) == 1);
  const bool film = films_taken && still && d.marks.empty() && !d.shader && d.material.base_color[3] < kFilm && d.domain != schema::RadiometricDomain::DisplayReferred;
  if (d.domain != schema::RadiometricDomain::SceneReferred || !(d.material.base_color[3] > 0)) return film ? Part::OtherFilm : Part::Others;
  return d.glass ? film ? Part::GlassFilm : Part::Glass : film ? Part::FadingFilm : Part::Fading;
}

DrawList::Images DrawList::images(uint32_t draw) const {
  constexpr uint32_t kCut = 1u << kImageKindsFrom << uint32_t(schema::SurfaceMapKind::Cut), kAny = (1u << (kImageKindsFrom + 6)) - (1u << kImageKindsFrom) | kFlagMore;
  return flags[draw] & (kCut | kFlagOpened) ? Images::Holes : flags[draw] & kAny ? Images::Some : Images::None;
}

uint32_t DrawList::rows_of(const scene::Draw3& d) {
  if (!d.copied) return 0;
  const eval::RowWork& w = *d.copied->places;
  return w.tables->table(w.ask->table)->rows();
}

DrawList DrawList::of(const scene::Scene3& s, uint32_t steps3d) {
  DrawList l;
  l.films_taken = takes_films(s), l.lines = !s.lines.empty();
  l.meshes.reserve(s.draw_count), l.entities.reserve(s.draw_count), l.parts_.reserve(s.draw_count), l.flags.reserve(s.draw_count);
  l.display.resize((s.draw_count + 31) / 32), l.runs.reserve(s.runs.size());
  for (const auto& placed : s.runs) l.runs.push_back(placed.first);
  l.surfaces = surfaces_of(s, steps3d);
  for (const Surface& surface : l.surfaces) l.surface_groups = std::max(l.surface_groups, surface.group + 1);
  std::array<std::vector<uint32_t>, size_t(Part::OtherFilm) + 1> parts;
  s.each_draw([&](uint32_t i, const scene::Draw3& d) {
    const bool made = d.kind != scene::Draw3::Kind::Mesh;  // its vertices are, for this frame
    l.meshes.push_back(made ? ir::Hash{} : d.mesh);
    l.entities.push_back(d.entity);
    l.parts_.push_back(l.part(d)), l.flags.push_back(chunk_flags(d));
    if ((l.flags.back() & (kFlagDisplay | kFlagGlass)) == kFlagDisplay) l.display[i / 32] |= 1u << (i % 32);
    if (const uint32_t rows = rows_of(d)) {
      using Kind = Copied::Kind;
      l.rows_.resize(s.draw_count), l.rows_[i] = rows;
      l.copied.push_back({i, rows, d.translucent ? (d.glass ? Kind::Glass : Kind::Fading) : l.images(i) == Images::Holes ? Kind::Holes : Kind::Opaque});
    } else if (!d.copied && (!made || l.surface(i))) {
      parts[size_t(l.parts_.back())].push_back(i);
    }
  });
  std::ranges::stable_sort(l.copied, {}, &Copied::kind);
  std::array<uint32_t, size_t(Part::OtherFilm) + 1> first{};
  for (size_t k = 0; k < parts.size(); ++k) first[k] = uint32_t(l.order.size()), l.order.insert(l.order.end(), parts[k].begin(), parts[k].end());
  const auto at = [&](Part p) { return first[size_t(p)]; };
  l.fading = at(Part::Fading), l.films = at(Part::FadingFilm), l.glass = at(Part::GlassFilm), l.films_end = at(Part::Glass);
  l.clear = at(Part::Clear), l.others = at(Part::Others), l.other_films = at(Part::OtherFilm);
  return l;
}
bool DrawList::holds(uint32_t first, std::span<const scene::Draw3> draws) const {
  if (first + draws.size() > meshes.size()) return false;
  for (size_t i = 0; i < draws.size(); ++i) {
    const scene::Draw3& d = draws[i];
    const uint32_t draw = first + uint32_t(i);
    if (rows_of(d) != (rows_.empty() ? 0 : rows_[draw])) return false;
    if (part(d) != parts_[draw] || chunk_flags(d) != flags[draw] || d.entity != entities[draw]) return false;
    if (d.kind != scene::Draw3::Kind::Mesh ? meshes[draw] != ir::Hash{} : d.mesh != meshes[draw]) return false;
  }
  return true;
}
const DrawList::Surface* DrawList::surface(std::uint32_t draw) const {
  const auto it = std::ranges::lower_bound(surfaces, draw, {}, &Surface::draw);
  return it != surfaces.end() && it->draw == draw ? &*it : nullptr;
}

struct ShapeCache::Impl {
  SlugCache shapes;
  explicit Impl(std::uint64_t keep_frames) : shapes(keep_frames) {}
};

ShapeCache::ShapeCache(std::uint64_t keep_frames) : impl_(std::make_unique<Impl>(keep_frames)) {}
ShapeCache::~ShapeCache() = default;

PreparedView prepare_view(const scene::FrameDescription& desc, const schema::PresetSettingsT& settings, const ResourceFn& resources,
                          std::shared_ptr<const DrawList> list, const Pictured& pictured, std::span<const uint8_t> kept) {
  SlugCache shapes(0);
  return prepare(desc, settings, resources, shapes, std::move(list), pictured, kept);
}

PreparedView prepare_view(const scene::FrameDescription& desc, const schema::PresetSettingsT& settings,
                          const ResourceFn& resources, ShapeCache& cache, std::shared_ptr<const DrawList> list, const Pictured& pictured,
                          std::span<const uint8_t> kept) {
  auto& shapes = cache.impl_->shapes;
  // Retire the previous frame's cold entries here, even if that preparation threw.
  shapes.evict();
  shapes.next_frame();
  return prepare(desc, settings, resources, shapes, std::move(list), pictured, kept);
}

// Depth is the camera's own: along its axis, of its units where the view scales.
namespace {
// How long one of the camera's own units is along its axis, in the scene's.
double unit_ahead(const M4& world) { return std::hypot(world.at(0, 2), world.at(1, 2), world.at(2, 2)); }
}  // namespace

bool only_as_picture(std::span<const scene::Draw2> draws, std::span<const scene::DrawGroup> groups) {
  return !groups.empty() || std::ranges::any_of(draws, [](const scene::Draw2& d) { return d.paint != scene::PaintKind::Solid || d.stroke || d.edge || d.blend != schema::BlendMode::Normal; });
}
bool card_as_picture(const scene::Card& c) { return c.content && only_as_picture(c.content->draws, c.content->groups); }
double unit_ahead(const scene::CameraStep& c) { return unit_ahead(inverse(of(c.view_from_world))); }

SurfaceCamera surface_camera(const scene::CameraStep& c, uint32_t width, uint32_t height, uint32_t margin) {
  const M4 inv = inverse(of(c.view_from_world));
  const double aspect = double(width) / height, unit = unit_ahead(inv);
  const bool perspective = c.projection == schema::Projection::Perspective;
  const double half = perspective ? std::tan(double(c.vertical_fov) / 2.0) : double(c.ortho_height) / 2.0;  // of the picture's height
  const double aside = perspective ? half / unit : half;
  SurfaceCamera out{};
  out.perspective = perspective ? 1.f : 0.f;
  out.width = width + 2 * margin, out.height = height + 2 * margin;
  out.pixel = float(2 * aside / height * std::hypot(inv.at(0, 1), inv.at(1, 1), inv.at(2, 1)));
  for (int a = 0; a < 3; ++a) {
    const double corner = aside * ((1 + 2. * margin / height - 2. * c.shift[1]) * inv.at(a, 1) - (aspect * (1 + 2. * margin / width) + 2. * c.shift[0]) * inv.at(a, 0));
    out.origin[a] = float(inv.at(a, 3) + (perspective ? 0 : corner));
    out.ahead[a] = float((perspective ? corner : 0) - inv.at(a, 2) / unit);
    out.across[a] = float(2 * aside * aspect / width * inv.at(a, 0));
    out.down[a] = float(-2 * aside / height * inv.at(a, 1));
  }
  return out;
}

std::array<float, 2> raster_depth(const scene::CameraStep& c) {
  const double n = c.near, f = c.far, unit = unit_ahead(inverse(of(c.view_from_world)));
  if (c.projection == schema::Projection::Perspective) return {float(-n / (f - n)), float(n * f / (f - n) * unit)};
  return {float(f / (f - n)), float(-1 / (f - n) / unit)};
}

}  // namespace palladion::render::view3d
