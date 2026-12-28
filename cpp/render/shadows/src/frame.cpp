#include "frame.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <numbers>
#include <stdexcept>
#include <string>

#include "palladion/render/light/lamps.h"
#include "palladion/render/rays/rays.h"
#include "palladion/render/view3d/view.h"
#include "palladion/scene/cutting.h"

namespace palladion::render::shadows {
namespace {

#include "points.inc"

using D3 = std::array<double, 3>;
D3 cross(const D3& a, const D3& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
double length(const D3& a) { return std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); }
D3 unit(const D3& a) {
  const double n = length(a);
  return n > 0 ? D3{a[0] / n, a[1] / n, a[2] / n} : D3{0, 0, 1};
}
void put(float (&to)[3], const D3& v) {
  for (int k = 0; k < 3; ++k) to[k] = float(v[k]);
}

// The unit square onto the disc of radius 1, area for area, neighbours staying so (Shirley and Chiu).
void onto_disc(float (&p)[2]) {
  const double x = p[0], y = p[1];
  if (x == 0 && y == 0) return;
  constexpr double kQuarter = std::numbers::pi / 4;
  const bool wide = std::abs(x) > std::abs(y);
  const double r = wide ? x : y, turn = wide ? kQuarter * (y / x) : 2 * kQuarter - kQuarter * (x / y);
  p[0] = float(r * std::cos(turn)), p[1] = float(r * std::sin(turn));
}

}  // namespace

bool shadowed(const scene::FrameDescription& d) {
  return d.scene3 && std::ranges::any_of(d.scene3->lamps, [](const scene::Lamp& l) { return l.casts_shadows; }) &&
         std::ranges::any_of(d.scene3->runs, [](const scene::Scene3::Placed& p) { return p.run->lit; });
}

bool casts(const scene::FrameDescription& d) {
  return d.scene3 && !casting_lamps(*d.scene3).empty() && std::ranges::any_of(d.scene3->runs, [](const scene::Scene3::Placed& p) {
    return p.run->casts && std::ranges::any_of(p.run->draws, [](const scene::Draw3& w) { return w.casts_shadows && w.domain == schema::RadiometricDomain::SceneReferred; });
  });
}

std::string group_of(const Rays& r) { return "shared_rays." + std::to_string(r.shared) + "." + std::to_string(r.own); }

CastLamp cast_lamp(const scene::Lamp& l, std::size_t step) {
  // One that is out at a step is nowhere then: where it is at the first that it shines at.
  const auto dark = [](const scene::LampValue& v) { return ir::same_light(v, scene::LampValue{}); };
  const auto lit = std::ranges::find_if_not(l.value.values, dark);
  const scene::LampValue& v = dark(l.value.at(step)) && lit != l.value.values.end() ? *lit : l.value.at(step);
  CastLamp out{};
  D3 x, y, away;
  if (l.window()) {
    const D3 to = unit({v.direction[0], v.direction[1], v.direction[2]});
    const light::Window w = light::window_of({float(to[0]), float(to[1]), float(to[2])}, l.width, l.height);
    out.kind = 1, x = w.x, y = w.y, out.half_u = float(w.half_x), out.half_v = float(w.half_y);
    for (int k = 0; k < 3; ++k) away[k] = -to[k], out.at[k] = float(light::kFarOff * to[k]);
  } else if (l.kind == schema::LightKind::Directional) {
    const D3 to = unit({v.direction[0], v.direction[1], v.direction[2]});
    away = {-to[0], -to[1], -to[2]};
    x = unit(cross(away, std::abs(to[2]) < .999 ? D3{0, 0, 1} : D3{1, 0, 0}));
    y = cross(x, away);
    // Not nothing: an edge without a width is one that nobody looks for.
    out.half_u = out.half_v = float(std::max(std::tan(double(l.angular_size) / 2), 1e-5));
  } else if (l.kind == schema::LightKind::Ball) {
    out.kind = 3;
    away = unit({-double(v.direction[0]), -double(v.direction[1]), -double(v.direction[2])});
    if (v.direction == scene::Vec3{}) away = {0, 0, -1};
    x = unit(cross(away, std::abs(away[2]) < .999 ? D3{0, 0, 1} : D3{1, 0, 0}));
    out.half_u = out.half_v = v.radius;
    y = {v.angle < float(2 * std::numbers::pi) ? 2 * std::sin(double(v.angle) / 4) : 2.01, 0, 0};
    for (int k = 0; k < 3; ++k) out.at[k] = v.at[k];
  } else {
    const auto column = [&](int k) { return D3{v.place[4 * k], v.place[4 * k + 1], v.place[4 * k + 2]}; };
    out.kind = l.two_sided ? 2 : 1;
    x = column(0), y = column(1), away = column(2);
    out.half_u = float(l.width / 2 * length(x)), out.half_v = float(l.height / 2 * length(y));
    x = unit(x), y = unit(y);
    D3 normal = unit(cross(x, y));  // the side of its local -Z, whatever its scale
    const double side = normal[0] * away[0] + normal[1] * away[1] + normal[2] * away[2];
    for (int k = 0; k < 3; ++k) away[k] = side < 0 ? normal[k] : -normal[k];
    for (int k = 0; k < 3; ++k) out.at[k] = v.place[12 + k];
  }
  put(out.u, x), put(out.v, y), put(out.away, away);
  return out;
}

void put_lamps(const scene::FrameDescription& d, const Asked& a, Frame& f) {
  const std::uint32_t steps = std::uint32_t(scene::scene3_steps(d));
  f.lamps = std::uint32_t(a.lamps.size());
  f.mask = 0;
  for (std::uint32_t m = 0; m < kMoments; ++m) {
    const std::uint32_t shown = rays::moment_step(m, steps);
    if (a.whole || shown == a.step) f.mask |= 1u << m;
    for (std::size_t j = 0; j < a.lamps.size(); ++j) {
      f.lamp[m][j] = cast_lamp(d.scene3->lamps[a.lamps[j]], a.whole ? shown : a.step);
      if (!d.scene3->lamps[a.lamps[j]].stands_in.empty()) f.lamp[m][j].inside = 1u << j;
    }
  }
  // Those of the view's own middle first: what a surface faces is asked of them.
  f.turning = 0;
  for (std::uint32_t m = 1; m < kMoments; ++m) f.turning |= std::memcmp(f.lamp[m], f.lamp[0], sizeof(CastLamp) * a.lamps.size()) != 0;
}

static_assert(std::size(kPoints4) == kPoints);
std::vector<std::array<std::uint32_t, 2>> insides(const scene::Scene3& s, const std::vector<std::uint32_t>& lamps) {
  std::vector<std::array<std::uint32_t, 2>> out;
  for (std::size_t j = 0; j < lamps.size(); ++j)
    for (const std::uint32_t draw : s.lamps[lamps[j]].stands_in) {
      const auto at = std::ranges::find(out, draw, [](const auto& e) { return e[0]; });
      if (at != out.end()) (*at)[1] |= 1u << j;
      else out.push_back({draw, 1u << j});
    }
  return out;
}
std::size_t insides_bytes(std::uint32_t draws) { return (std::size_t(draws) * 4 + 15) / 16 * 16; }
void put_insides(std::span<const std::array<std::uint32_t, 2>> of, std::byte* to) {
  for (const auto& [draw, bits] : of) std::memcpy(to + 4 * std::size_t(draw), &bits, 4);
}

void put_points(Frame& f) {
  for (std::uint32_t k = 0; k < kPoints; ++k) {
    const std::uint32_t(&p)[5] = kPoints4[k];
    const auto part = [&](int i) { return float(double(p[i]) / (1 << 24)); };
    CastPoint c{};
    c.lamp[0] = 2 * part(0) - 1, c.lamp[1] = 2 * part(1) - 1;
    c.pixel[0] = part(2) - .5f, c.pixel[1] = part(3) - .5f;
    c.moment = part(4);
    f.point[1][k] = c;
    onto_disc(c.lamp);
    f.point[0][k] = c;
  }
}

void put_glass(const rays::FrameData* data, Frame& f) {
  if (!data) throw std::invalid_argument("shadows: the frame context holds no casters");
  const regions::Box& box = data->translucent_box();
  std::ranges::copy(box.lo, f.glass_lo), std::ranges::copy(box.hi, f.glass_hi);
}

view3d::Takes taken_by(const scene::Scene3& s) {
  return view3d::takes_of(s, rays::Casters::blocks, true);
}

namespace {

// The inverse of the matrix whose columns these are, by rows; false where it has none.
bool inverted(const D3 (&c)[3], D3 (&rows)[3]) {
  const D3 n = cross(c[1], c[2]);
  const double volume = c[0][0] * n[0] + c[0][1] * n[1] + c[0][2] * n[2];
  if (!(std::abs(volume) > 0) || !std::isfinite(1 / volume)) return false;
  for (int k = 0; k < 3; ++k) {
    rows[k] = cross(c[(k + 1) % 3], c[(k + 2) % 3]);
    for (double& x : rows[k]) x /= volume;
  }
  return true;
}
const scene::Pose& at_step(const scene::Draw3& d, std::uint32_t step) { return d.model[std::min<std::size_t>(step, d.model.size() - 1)]; }
bool moves(const scene::Draw3& d, std::uint32_t step, std::uint32_t from) {
  return d.model.size() > 1 && !(at_step(d, step) == at_step(d, from));
}

// Three rows that take a point of a draw from where it is by `now` to where it is by `was`; that leave it, where there is no
// way back.
void carry(const scene::Mat4& now, const scene::Mat4& was, float (&rows)[3][4]) {
  const D3 of[3]{{now[0], now[1], now[2]}, {now[4], now[5], now[6]}, {now[8], now[9], now[10]}};
  D3 back[3];
  const bool has = inverted(of, back);
  for (int r = 0; r < 3; ++r) {
    double less = was[12 + r];
    for (int k = 0; k < 3; ++k) {
      const double x = double(was[r]) * back[0][k] + double(was[4 + r]) * back[1][k] + double(was[8 + r]) * back[2][k];
      rows[r][k] = has ? float(x) : r == k, less -= x * now[12 + k];
    }
    rows[r][3] = has ? float(less) : 0;
  }
}
constexpr std::size_t aligned(std::size_t bytes) { return (bytes + 15) / 16 * 16; }

}  // namespace

Movers movers(const scene::FrameDescription& d, std::uint32_t step) {
  Movers out;
  out.any = out.cuts = scene::cutters_slide(d);
  for (const auto& [run, first] : d.scene3->runs)
    for (std::uint32_t k = 0; run->steps > 1 && k < run->draws.size(); ++k) {
      const scene::Draw3& w = run->draws[k];
      if (w.domain != schema::RadiometricDomain::SceneReferred) continue;
      const bool by_place = std::ranges::any_of(w.model, [&](const scene::Pose& p) { return !(p == at_step(w, step)); });
      if (w.copied) {
        if (scene::rows_move(w) || scene::shape_changes(w) || by_place) out.any = out.copies = true;
        continue;
      }
      // A section has another mesh at another moment. Carrying its point by the visibility matrix would
      // trace from the cutter's origin for every moment in which this particular mesh is flattened.
      const bool by_shape = w.cap_on.has_value() || scene::shape_changes(w);
      if (by_shape) out.shapes.push_back(first + k);
      else if (by_place) out.draws.push_back(first + k);
      out.any |= by_place || by_shape;
    }
  return out;
}

void put_rows(const scene::FrameDescription& d, const Movers& m, std::uint32_t step, std::byte* to) {
  for (const std::uint32_t i : m.draws) {
    const scene::Draw3& w = d.scene3->draw(i);
    const rays::Places places(w, d.scene3->middle);
    for (std::uint32_t k = 0; k < kMoments; ++k) {
      float rows[3][4];
      carry(seen_from(at_step(w, step), d.scene3->origin), seen_from(places.at(k), d.scene3->origin), rows);
      std::memcpy(to, rows, sizeof rows), to += sizeof rows;
    }
  }
}

std::size_t after_bytes(const view3d::Takes& taken, const Movers& m, std::size_t chunks) {
  return taken.bytes(m.cuts ? kMoments : 1) + (m.any ? 16 + 48 * kMoments * m.draws.size() + aligned(4 * chunks) + (m.copies ? sizeof(view3d::abi::CopiedPlaces) : 0) : 0);
}

std::size_t put_after(const scene::FrameDescription& d, const view3d::FrameData* view, std::uint32_t step, const view3d::Takes& taken, const Movers& m,
                      std::span<const std::uint32_t> chunks, const view3d::Copies* copies, Frame& f, std::byte* base) {
  const std::uint32_t steps = std::uint32_t(scene::scene3_steps(d));
  std::uint32_t then[kMoments];
  if (m.cuts || m.copies)
    for (std::uint32_t k = 0; k < kMoments; ++k) then[k] = rays::moment_step(k, steps);
  if (m.cuts && !taken.cuts.empty()) f.sheer |= 6;  // moves; each ray reads its own cutter
  taken.put(view, step, base, sizeof(Frame), m.cuts ? std::span<const std::uint32_t>(then) : std::span<const std::uint32_t>{});
  f.moves = std::uint32_t(sizeof(Frame) + taken.bytes(m.cuts ? kMoments : 1));
  if (!m.any) return taken.bytes();
  std::byte* to = base + f.moves;
  // The moment that shows the view's step, or the one next to it of a shutter of more steps than moments.
  std::uint32_t shown = 0;
  for (std::uint32_t k = 1; k < kMoments; ++k)
    if (std::abs(double(rays::moment_step(k, steps)) - step) < std::abs(double(rays::moment_step(shown, steps)) - step)) shown = k;
  if (m.copies && !copies) throw std::invalid_argument("shadows: the frame context holds no copies");
  const std::uint32_t head[4]{std::uint32_t(m.draws.size()), shown, m.copies ? std::uint32_t(16 + 48 * kMoments * m.draws.size() + aligned(4 * chunks.size())) : 0};
  std::memcpy(to, head, sizeof head), to += sizeof head;
  std::vector<std::uint32_t> place(d.scene3->draw_count + 1);  // the last: every copy's
  if (m.copies) place.back() = 1u << 30;
  for (const std::uint32_t i : m.shapes) place[i] = 1u << 31;
  for (std::uint32_t mover = 0; mover < m.draws.size(); ++mover) place[m.draws[mover]] = mover + 1;
  put_rows(d, m, step, to), to += 48 * kMoments * m.draws.size();
  std::vector<std::uint32_t> of(chunks.begin(), chunks.end());  // the first is not a chunk's
  for (std::size_t k = 1; k < of.size(); ++k) of[k] = of[k] < place.size() ? place[of[k]] : 0;
  std::memcpy(to, of.data(), of.size() * 4), to += aligned(of.size() * 4);
  if (m.copies) {
    const auto places = copies->seen_at(step, then, steps == 2);
    std::memcpy(to, &places, sizeof places);
  }
  return after_bytes(taken, m, chunks.size());
}

bool lights_some(const scene::Scene3& s, std::span<const std::uint32_t> lamps) {
  std::uint64_t mine = 0;
  for (const std::uint32_t l : lamps) mine |= std::uint64_t(1) << l;
  return std::ranges::any_of(s.draw_lamps, [&](const ir::DrawLamps& r) { return (r.lights & mine) != mine; });
}
std::vector<std::uint32_t> lights_of(const scene::Scene3& s, std::span<const std::uint32_t> lamps, std::span<const std::uint32_t> chunks) {
  if (!lights_some(s, lamps)) return {};
  std::vector<std::uint32_t> out(chunks.begin(), chunks.end());
  for (std::size_t k = 1; k < out.size(); ++k) {  // the first is not a chunk's
    const std::uint32_t draw = out[k];
    out[k] = 7;
    if (draw >= s.draw_count) continue;
    const std::uint64_t lights = s.lamps_at(draw).lights;
    for (std::size_t j = 0; j < lamps.size(); ++j)
      if (!(lights >> lamps[j] & 1)) out[k] &= ~(1u << j);
  }
  return out;
}

bool lamps_move(const scene::FrameDescription& d) {
  return std::ranges::any_of(d.scene3->lamps, [&](const scene::Lamp& l) {
    if (!l.casts_shadows) return false;
    const CastLamp first = cast_lamp(l, 0);
    for (std::uint32_t k = 1; k < scene::scene3_steps(d); ++k)
      if (const CastLamp then = cast_lamp(l, k); std::memcmp(&then, &first, sizeof first) != 0) return true;
    return false;
  });
}
std::vector<std::uint32_t> answering(const scene::Scene3& s) {
  std::vector<std::uint32_t> out;
  bool copies = false;
  s.each_draw([&](std::uint32_t i, const scene::Draw3& d) {
    if (scene::answers_light(d)) out.push_back(i), copies |= bool(d.copied);
  });
  if (copies) out.push_back(s.draw_count);  // what view3d::chunk_draws says of every copy, whichever draw's it is
  return out;
}
std::size_t answers_bytes(std::size_t chunks) { return aligned(4 * chunks); }
std::size_t put_answers(std::span<const std::uint32_t> draws, std::span<const std::uint32_t> chunks, std::byte* to) {
  std::vector<std::uint32_t> of(chunks.begin(), chunks.end());  // the first is not a chunk's
  for (std::size_t k = 1; k < of.size(); ++k) of[k] = std::ranges::binary_search(draws, of[k]);
  std::memcpy(to, of.data(), of.size() * 4);
  return answers_bytes(of.size());
}

bool moved(const scene::Scene3& s, std::uint32_t step, std::uint32_t from) {
  return std::ranges::any_of(s.runs, [&](const scene::Scene3::Placed& p) {
    return p.run->steps > 1 && std::ranges::any_of(p.run->draws, [&](const scene::Draw3& d) { return moves(d, step, from) || scene::rows_move(d); });
  });
}

bool copies_moved(const scene::Scene3& s, std::uint32_t step, std::uint32_t from) {
  return std::ranges::any_of(s.runs, [&](const scene::Scene3::Placed& p) {
    return p.run->copied && std::ranges::any_of(p.run->draws, [&](const scene::Draw3& d) { return d.copied && (moves(d, step, from) || scene::rows_move(d)); });
  });
}

void put_carries(const scene::Scene3& s, std::uint32_t step, std::uint32_t from, std::byte* to) {
  s.each_draw([&](std::uint32_t, const scene::Draw3& d) {
    float rows[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};  // one that has no way back asks for itself
    // A cap need not have a corresponding triangle (or even a mesh) in the other view.
    // Compare at this point in space instead of collapsing the whole plane onto the cutter's origin.
    if (!d.copied && !d.cap_on && moves(d, step, from)) carry(seen_from(at_step(d, step), s.origin), seen_from(at_step(d, from), s.origin), rows);
    std::memcpy(to, rows, sizeof rows), to += sizeof rows;
  });
}

void put_was(const view3d::SurfaceCamera& first, const scene::Scene3& s, std::uint32_t step, std::uint32_t from,
             std::span<const std::uint32_t> chunks, const view3d::Copies* copies, std::byte* to) {
  Was w{};
  w.camera = first;
  const auto three = [](const float (&v)[3]) { return D3{v[0], v[1], v[2]}; };
  const D3 columns[3]{three(first.across), three(first.down), three(first.ahead)};
  D3 rows[3];
  if (!inverted(columns, rows)) throw std::invalid_argument("shadows: a view without a volume");
  for (int r = 0; r < 3; ++r) {
    double less = 0;
    for (int k = 0; k < 3; ++k) w.place[r][k] = float(rows[r][k]), less += rows[r][k] * first.origin[k];
    w.place[r][3] = float(-less);
  }
  w.moves = moved(s, step, from), w.draws = w.moves ? s.draw_count : 0;
  if (copies) w.copies = copies->seen_at(step, {&from, 1});
  std::memcpy(to, &w, sizeof w), to += sizeof w;
  if (!w.moves) return;
  put_carries(s, step, from, to), to += 48 * s.draw_count;
  std::memcpy(to, chunks.data(), chunks.size_bytes());
}

ir::Hash hash_of(const void* data, std::size_t bytes) { return ir::blake3({static_cast<const std::uint8_t*>(data), bytes}); }

ir::Hash lamps_hash(const scene::FrameDescription& d, const Asked& a) {
  Frame f{};
  put_lamps(d, a, f);
  std::vector<std::uint8_t> values(sizeof f.lamp + 8);
  std::memcpy(values.data(), f.lamp, sizeof f.lamp);
  std::memcpy(values.data() + sizeof f.lamp, &f.mask, 4);  // it says which step of how many
  std::memcpy(values.data() + sizeof f.lamp + 4, &f.lamps, 4);
  if (const auto in = insides(*d.scene3, a.lamps); !in.empty()) {
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(in.data());
    values.insert(values.end(), bytes, bytes + in.size() * sizeof in[0]);
  }
  if (lights_some(*d.scene3, a.lamps)) {  // by draw; the first word is no draw's
    std::vector<std::uint32_t> draws(1 + std::size_t(d.scene3->draw_count));
    for (std::uint32_t i = 0; i < d.scene3->draw_count; ++i) draws[1 + i] = i;
    const std::vector<std::uint32_t> lights = lights_of(*d.scene3, a.lamps, draws);
    for (const std::uint32_t bits : lights) values.push_back(std::uint8_t(bits));
  }
  return hash_of(values.data(), values.size());
}

Reads reads_of(const scene::FrameDescription& d, std::span<const CastScenes> scenes, std::uint32_t step, bool whole) {
  Reads out;
  // What takes light counts by what the scene holds, not by what the draws say: a sheet scaled to nothing is in none.
  if (std::ranges::any_of(scenes, [](const CastScenes& s) { return bool(s.translucent); })) out.through = taken_by(*d.scene3).hash;
  const Movers m = whole ? movers(d, step) : Movers{};
  if (!m.any) return out;
  std::vector<scene::Mat4> at;
  std::vector<std::uint32_t> which{std::uint32_t(m.draws.size())};
  which.insert(which.end(), m.draws.begin(), m.draws.end());
  which.insert(which.end(), m.shapes.begin(), m.shapes.end());
  std::vector<std::uint8_t> values(which.size() * 4);
  std::memcpy(values.data(), which.data(), values.size());
  for (const std::uint32_t i : m.draws)
    for (const scene::Pose& place : d.scene3->draw(i).model) at.push_back(seen_from(place, d.scene3->origin));
  const auto* bytes = reinterpret_cast<const std::uint8_t*>(at.data());
  values.insert(values.end(), bytes, bytes + at.size() * sizeof(scene::Mat4));
  out.moving = hash_of(values.data(), values.size());
  out.copies = m.copies;
  return out;
}

std::vector<graph::Input> inputs_of(const CastScenes& scenes) {
  std::vector<graph::Input> out;
  for (const auto& n : {scenes.opaque, scenes.translucent})
    if (n) out.push_back(graph::Input::of(*n));
  return out;
}
std::vector<graph::Input> copies_of(const Reads& reads, std::span<const CastScenes> scenes) {
  if (!reads.copies) return {};
  if (scenes.empty() || !scenes[0].copies) throw std::invalid_argument("shadows: copies that move, and no node that says where");
  return {graph::Input::of(*scenes[0].copies)};
}

}  // namespace palladion::render::shadows
