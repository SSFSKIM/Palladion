#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>

#include "palladion/render/rows/rows.h"
#include "palladion/render/traced/traced.h"
#include "palladion/scene/moments.h"

namespace palladion::render::traced {
namespace {

using U = std::uint32_t;
using Vec = std::array<double, 3>;
using Place = scene::Between::Place;  // columns of four

Vec operator-(const Vec& a, const Vec& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
double dot(const Vec& a, const Vec& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
double length(const Vec& a) { return std::sqrt(dot(a, a)); }
Vec times(const Vec& a, double by) { return {a[0] * by, a[1] * by, a[2] * by}; }
Vec at(const Place& m, const Vec& p) {
  Vec out;
  for (std::size_t r = 0; r < 3; ++r) out[r] = m[r] * p[0] + m[4 + r] * p[1] + m[8 + r] * p[2] + m[12 + r];
  return out;
}
Place wide(const scene::Mat4& m) {
  Place out;
  std::ranges::copy(m, out.begin());
  return out;
}
Place operator*(const Place& a, const Place& b) {
  Place out{};
  for (std::size_t c = 0; c < 4; ++c)
    for (std::size_t r = 0; r < 4; ++r)
      for (std::size_t k = 0; k < 4; ++k) out[4 * c + r] += a[4 * k + r] * b[4 * c + k];
  return out;
}
// Of rows of four.
Place of_rows(const std::array<double, rows::kMatrixWords>& m) {
  Place out{};
  for (std::size_t r = 0; r < 3; ++r)
    for (std::size_t c = 0; c < 4; ++c) out[4 * c + r] = m[4 * r + c];
  out[15] = 1;
  return out;
}

// The camera at a step, in pixels.
struct Eye {
  Place view, world;  // from the world and back
  Vec from;
  bool perspective = true;
  double focal = 1;           // so many pixels to a unit, at a distance of one where that counts
  std::array<double, 2> aside{};  // the lens's shift

  Eye(const scene::CameraStep& c, double height) : view(wide(c.view_from_world)), world(scene::EyeBetween({c}).world_from_view(8)), from{world[12], world[13], world[14]} {
    perspective = c.projection == schema::Projection::Perspective;
    focal = height / (perspective ? 2 * std::tan(double(c.vertical_fov) / 2) : double(c.ortho_height));
    aside = {c.shift[0] * height, c.shift[1] * height};
  }
  std::array<double, 2> on_picture(const Vec& p) const {  // of a place in the camera's own space, before it
    const double by = perspective ? focal / -p[2] : focal;
    return {p[0] * by - aside[0], p[1] * by - aside[1]};
  }
};
// How far a thing's place goes in the picture from one step to the next, `a` and `b` in the two cameras' own spaces. Past the picture's edges and
// behind the camera, from where shadows and mirrors bring it in, by the angle that it goes.
double goes(const Eye& one, const Eye& other, const Vec& a, const Vec& b) {
  const bool ahead = !one.perspective || (a[2] < 0 && b[2] < 0 && std::hypot(a[0], a[1]) < -2 * a[2] && std::hypot(b[0], b[1]) < -2 * b[2]);
  if (ahead) {
    const auto p = one.on_picture(a), q = other.on_picture(b);
    return std::hypot(p[0] - q[0], p[1] - q[1]);
  }
  const double la = length(a), lb = length(b);
  if (!(la > 0) || !(lb > 0)) return 0;
  return length(times(a, 1 / la) - times(b, 1 / lb)) * one.focal;
}

struct Box {
  Vec lo, hi;
};
Box box_of(const std::optional<std::array<float, 6>>& of) {
  if (!of) return {{-1, -1, -1}, {1, 1, 1}};
  const auto& b = *of;
  return {{b[0], b[1], b[2]}, {b[3], b[4], b[5]}};
}

// So many rows of a table are looked at, spread over all of them: of one with formulas fewer. One that isn't may go up to twice as far.
constexpr U kRows = 2048, kWorkedOut = 256;
constexpr std::array<U, 3> kLookedAt{0, 4, 7};  // the steps at which

}  // namespace

Fineness fineness(const scene::FrameDescription& d, std::array<U, 2> size, const AboutDraw& about) {
  Fineness out;
  if (scene::scene3_steps(d) != rays::kMoments) return out;
  const scene::Scene3& s = *d.scene3;
  std::vector<Eye> eyes;
  for (const scene::CameraStep& c : d.view->steps) eyes.emplace_back(c, double(size[1]));
  const bool camera = eyes.size() > 1;
  const auto eye = [&](std::size_t k) -> const Eye& { return eyes[camera ? k : 0]; };
  double most = 0;
  const auto take = [&](double pixels, double steps = 1) {
    if (std::isfinite(pixels)) most = std::max(most, pixels / steps);
  };
  // And a draw by itself, before a camera that stands where it is at the first of the two.
  std::vector<float> each(s.draw_count);
  const auto by_itself = [&](U i, double pixels, double steps = 1) {
    if (std::isfinite(pixels)) each[i] = std::max(each[i], float(pixels / steps));
  };

  // How near what stands still is to the camera, where that moves: by the boxes of what it sees.
  double nearest = INFINITY;
  const double half = .5 * std::hypot(double(size[0]), double(size[1]));
  const auto stands = [&](const Place& to, const Box& own) {
    Vec lo{to[12], to[13], to[14]}, hi = lo;
    for (std::size_t k = 0; k < 3; ++k)
      for (std::size_t c = 0; c < 3; ++c) {
        const double a = to[4 * c + k] * own.lo[c], b = to[4 * c + k] * own.hi[c];
        lo[k] += std::min(a, b), hi[k] += std::max(a, b);
      }
    const Eye& middle = eyes[eyes.size() / 2];
    const Vec c = times({lo[0] + hi[0], lo[1] + hi[1], lo[2] + hi[2]}, .5), seen = at(middle.view, c);
    const double radius = .5 * length(hi - lo), off = length(seen);
    if (middle.perspective && off > radius && std::atan2(std::hypot(seen[0], seen[1]), -seen[2]) - std::asin(radius / off) > std::atan(half / middle.focal)) return;  // beside the picture
    Vec beyond{};  // from the camera to the box
    double inside = INFINITY;
    for (std::size_t k = 0; k < 3; ++k) {
      beyond[k] = std::max({lo[k] - middle.from[k], 0., middle.from[k] - hi[k]});
      inside = std::min(inside, std::max(hi[k] - middle.from[k], middle.from[k] - lo[k]));
    }
    const double far = length(beyond);
    nearest = std::min(nearest, far > 0 ? far : inside);  // of a room about it the walls: what is nearer in there its box can't tell
  };

  std::map<const eval::RowWork*, rows::Stands> tables;
  s.each_draw([&](U i, const scene::Draw3& w) {
    if (w.model.empty()) return;
    const auto place = [&](const scene::Pose& p) { return wide(scene::seen_from(p, s.origin)); };
    if (w.copied) {
      const scene::Copied& c = *w.copied;
      const rows::Layout l = rows::layout_of(*c.places);
      const bool moves = l.steps > 1 || w.model.size() > 1 || c.below.size() > 1;
      if (!l.rows || (!moves && !camera)) return;
      const rows::Stands& table = tables.try_emplace(c.places.get(), c.places).first->second;
      const Box own = box_of(about(i));
      const Vec middle = times({own.lo[0] + own.hi[0], own.lo[1] + own.hi[1], own.lo[2] + own.hi[2]}, .5);
      const std::array<Vec, 4> points{middle, Vec{own.hi[0], middle[1], middle[2]}, Vec{middle[0], own.hi[1], middle[2]}, Vec{middle[0], middle[1], own.hi[2]}};
      const U looked = std::min(l.rows, table.formulas() ? kWorkedOut : kRows);
      for (U k = 0; k < looked; ++k) {
        const U row = U(std::uint64_t(k) * l.rows / looked);
        std::optional<std::array<Vec, points.size()>> before;
        U step = 0;
        for (const U m : kLookedAt) {
          const auto copy = table.at(l.steps > 1 ? m : 0, row);
          if (!copy || copy->child != c.child) {
            before.reset();
            continue;
          }
          const Place to = place(w.model[w.model.size() > 1 ? m : 0]) * of_rows(copy->matrix) * wide(c.below[c.below.size() > 1 ? m : 0]);
          if (!moves) {
            stands(to, own);
            break;
          }
          std::array<Vec, points.size()> now;  // in the world
          for (std::size_t p = 0; p < points.size(); ++p) now[p] = at(to, points[p]);
          if (before)
            for (std::size_t p = 0; p < points.size(); ++p) {
              const Vec from = at(eye(step).view, (*before)[p]);
              take(goes(eye(step), eye(m), from, at(eye(m).view, now[p])), m - step);
              by_itself(i, (looked < l.rows ? 2 : 1) * goes(eye(step), eye(step), from, at(eye(step).view, now[p])), m - step);
            }
          before = now, step = m;
        }
      }
      return;
    }
    if (w.model.size() == 1) {
      if (camera) stands(place(w.model.front()), box_of(about(i)));
      return;
    }
    const Box own = box_of(about(i));
    const scene::Along way(std::span<const scene::Pose>(w.model));
    std::array<Vec, 9> before, now;
    for (std::size_t k = 0; k < w.model.size(); ++k, before = now) {
      const Place to = place(w.model[k]);
      for (std::size_t p = 0; p < 8; ++p) now[p] = at(to, {(p & 1 ? own.hi : own.lo)[0], (p & 2 ? own.hi : own.lo)[1], (p & 4 ? own.hi : own.lo)[2]});
      now[8] = at(to, times({own.lo[0] + own.hi[0], own.lo[1] + own.hi[1], own.lo[2] + own.hi[2]}, .5));
      if (k > 0 && way.goes(k - 1))
        for (std::size_t p = 0; p < now.size(); ++p) {
          const Vec from = at(eye(k - 1).view, before[p]);
          take(goes(eye(k - 1), eye(k), from, at(eye(k).view, now[p])));
          by_itself(i, goes(eye(k - 1), eye(k - 1), from, at(eye(k - 1).view, now[p])));
        }
    }
  });

  // Of one table's children a row shows one, and they are written together where they are told apart alike.
  std::map<const eval::RowWork*, float> together;
  s.each_draw([&](U i, const scene::Draw3& w) {
    if (w.copied) together[w.copied->places.get()] = std::max(together[w.copied->places.get()], each[i]);
  });
  s.each_draw([&](U i, const scene::Draw3& w) {
    if (w.copied) each[i] = together[w.copied->places.get()];
  });

  // What stands still, as the camera's own way moves it: over the picture, as near as something is and as far as may be.
  if (camera) {
    std::vector<Place> places;
    for (const Eye& e : eyes) places.push_back(e.world);
    const scene::Along way(places);
    for (std::size_t k = 0; k + 1 < eyes.size(); ++k) {
      if (!way.goes(k)) continue;
      const Eye &one = eyes[k], &other = eyes[k + 1];
      for (const double far : {std::max(std::isfinite(nearest) ? nearest : 1e6, 1e-3), 1e6})
        for (const double x : {-.5, 0., .5})
          for (const double y : {-.5, 0., .5}) {
            const double by = one.perspective ? far / one.focal : 1 / one.focal;
            const Vec seen{(x * size[0] + one.aside[0]) * by, (y * size[1] + one.aside[1]) * by, -far};
            take(goes(one, other, seen, at(other.view, at(one.world, seen))));
          }
    }
  }

  // A lamp's shadows go about as far as it does.
  for (const scene::Lamp& l : s.lamps) {
    if (l.value.values.size() < 2) continue;
    for (U k = 0; k + 1 < rays::kMoments; ++k) {
      const scene::LampValue &a = l.value.at(k), &b = l.value.at(k + 1);
      if (a.strength == 0 && b.strength == 0) continue;
      const auto vec = [](const scene::Vec3& v) { return Vec{v[0], v[1], v[2]}; };
      const auto turns = [&](Vec from, Vec to) {
        const double x = length(from), y = length(to);
        if (x > 0 && y > 0) take(length(times(from, 1 / x) - times(to, 1 / y)) * (eye(k).perspective ? eye(k).focal : double(size[1])));
      };
      if (l.kind == schema::LightKind::Rectangle) {
        const Place from = wide(a.place), to = wide(b.place);
        take(goes(eye(k), eye(k), at(eye(k).view, {from[12], from[13], from[14]}), at(eye(k).view, {to[12], to[13], to[14]})));
        turns({from[8], from[9], from[10]}, {to[8], to[9], to[10]});
      } else {
        if (l.kind == schema::LightKind::Ball) take(goes(eye(k), eye(k), at(eye(k).view, vec(a.at)), at(eye(k).view, vec(b.at))));
        turns(vec(a.direction), vec(b.direction));
      }
    }
  }

  out.pixels = most;
  out.sets = most > 1 ? std::min<U>(std::bit_ceil(U(std::ceil(std::min(most, double(kMostSets))))), kMostSets) : 1;
  if (out.sets > 1) out.each = std::move(each);
  return out;
}

}  // namespace palladion::render::traced
