#include "world.h"

#include <atomic>
#include <map>
#include <mutex>
#include <set>
#include <stdexcept>
#include <thread>

namespace palladion::reference::scene {

Fill automatic_fill(const std::vector<Lamp>& lamps, const Vec& mean_color, double area, double illuminance, double lean) {
  Vec falls, way;
  double weights = 0;
  for (const Lamp& l : lamps) {
    const double falls_here = l.kind == Lamp::Kind::Sun ? l.lux / 4 : l.lumens / area;
    if (!(falls_here > 0)) continue;
    const double w = luminance(l.color) * falls_here;
    falls += l.color * falls_here;
    weights += w;
    if (l.kind == Lamp::Kind::Sun) way += -l.to * w;
    else if (!l.two_sided) way += l.way * w;
  }
  const double y = luminance(mean_color);
  const Vec grey{0.35, 0.35, 0.35}, mean = y <= 0 ? grey : y < 0.35 ? mean_color * (0.35 / y) : mean_color;
  const Vec sent = falls * mean;
  const double own = luminance(sent);
  const Vec kept = Vec{own, own, own} * 0.75 + sent * 0.25;
  return {.radiance = kept * (illuminance / kPi), .lean = weights > 0 ? way * (lean / weights) : Vec{}};
}

namespace {
// Björn Ottosson's OKLab, from linear light over sRGB's primaries.
Vec to_oklab(const Vec& c) {
  const double l = std::cbrt(0.4122214708 * c.x + 0.5363325363 * c.y + 0.0514459929 * c.z), m = std::cbrt(0.2119034982 * c.x + 0.6806995451 * c.y + 0.1073969566 * c.z),
               s = std::cbrt(0.0883024619 * c.x + 0.2817188376 * c.y + 0.6299787005 * c.z);
  return {0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s, 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s,
          0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s};
}
Vec from_oklab(const Vec& c) {
  const double l = std::pow(c.x + 0.3963377774 * c.y + 0.2158037573 * c.z, 3), m = std::pow(c.x - 0.1055613458 * c.y - 0.0638541728 * c.z, 3),
               s = std::pow(c.x - 0.0894841775 * c.y - 1.2914855480 * c.z, 3);
  return {4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s, -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s,
          -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s};
}
}  // namespace

Vec Palette::color(double value, const Vec& base) const {
  const double at = high > low ? std::clamp((value - low) / (high - low), 0.0, 1.0) : value > high ? 1 : 0;
  const auto in_space = [&](const Vec& c) { return space == Space::Encoded ? c : space == Space::Linear ? decode(c) : to_oklab(decode(c)); };
  std::size_t k = 0;
  while (k < stops.size() && stops[k].place <= at) ++k;  // the first past it
  Vec c;
  if (k == 0 || k == stops.size()) c = decode(stops[k ? k - 1 : 0].color);
  else {
    const double t = (at - stops[k - 1].place) / (stops[k].place - stops[k - 1].place);
    c = in_space(stops[k - 1].color) * (1 - t) + in_space(stops[k].color) * t;
    c = space == Space::Encoded ? decode(c) : space == Space::Linear ? c : from_oklab(c);
  }
  c = base * (1 - share) + c * share;
  return {std::clamp(c.x, 0.0, 1.0), std::clamp(c.y, 0.0, 1.0), std::clamp(c.z, 0.0, 1.0)};
}

std::uint64_t& Stage::rays() {
  thread_local std::uint64_t n = 0;
  return n;
}

Stage::Stage(World world, int threads) : world_(std::move(world)) {
  std::vector<Triangle> all;
  std::set<double> by_roughness;
  for (std::uint32_t b = 0; b < world_.bodies.size(); ++b) {
    const Body& body = world_.bodies[b];
    if ((!body.normals.empty() && body.normals.size() != body.points.size()) || (!body.colors.empty() && body.colors.size() != body.points.size()))
      throw std::runtime_error(body.name + ": normals or colours that are not one for each corner");
    for (std::uint32_t i = 0; i < body.triangles.size(); ++i) {
      const auto& t = body.triangles[i];
      for (const std::uint32_t k : t)
        if (k >= body.points.size() || !finite(body.points[k])) throw std::runtime_error(body.name + ": a corner that is no point");
      all.push_back({body.points[t[0]], body.points[t[1]], body.points[t[2]], b, i});
    }
    by_roughness.insert(body.roughness);
    double grain = 0;
    if (body.formula)
      for (const auto& t : body.triangles)
        for (int k = 0; k < 3; ++k) grain = std::max(grain, length(body.points[t[std::size_t(k)]] - body.points[t[std::size_t((k + 1) % 3)]]));
    grain_.push_back(4 * grain);
  }
  tree_ = Tree(std::move(all));
  // A lobe's table costs a second or two, and is the same for every scene.
  static std::mutex mutex;
  static std::map<double, std::shared_ptr<const Lobe>> made;
  const std::scoped_lock lock(mutex);
  std::vector<std::pair<double, std::shared_ptr<const Lobe>*>> todo;
  for (const double r : by_roughness)
    if (!made.contains(r)) todo.push_back({r, &made[r]});
  std::atomic<std::size_t> next = 0;
  {
    std::vector<std::jthread> pool;
    for (int i = 0; i < std::max(1, threads); ++i)
      pool.emplace_back([&] {
        for (std::size_t k; (k = next++) < todo.size();) *todo[k].second = std::make_shared<const Lobe>(todo[k].first);
      });
  }
  for (const Body& body : world_.bodies) lobes_.push_back(made[body.roughness]);
  const Sky& s = world_.sky;
  skylit_ = largest(s.overhead) > 0 || largest(s.horizon) > 0 || largest(s.ground) > 0;
  filled_ = largest(world_.fill.radiance) > 0;
}

/// A point of a surface as its light needs it.
struct Stage::Spot {
  Vec at;       // where rays start: on the viewer's side, off the surface by rounding's reach
  Vec g;        // the true surface's normal
  Frame frame{{0, 0, 1}};  // of the shading normal
  Vec v;        // towards the viewer, in `frame`
  double nv = 0;  // n·v, at least kLeastFacing
  Vec from;     // `v` where the mirrored lobe is sampled from: above the surface
  Vec f0, matte;
  Vec bounce;      // B(v)
  const Lobe* lobe = nullptr;
  std::uint32_t body = 0;
  std::array<double, 2> place{};  // a formula's parameters
  Vec color, emission;

  Vec mirrored(const Vec& l) const {  // F D V n·l times B
    const double shape = lobe->shape(v, nv, l);
    if (!(shape > 0)) return {};
    const Vec h = unit(v + l);
    const double e = 1 - std::clamp(dot(v, h), 0.0, 1.0), e2 = e * e;
    return (f0 + (Vec{1, 1, 1} - f0) * (e2 * e2 * e)) * bounce * shape;
  }
  /// The way in which what bars the light from `l` is looked for: along the triangle where `l` runs under it.
  Vec way(const Vec& l) const {
    const Vec w = frame.out(l);
    const double under = dot(g, w);
    return under < 0 ? unit(w - g * under) : w;
  }
};

/// Whether a ray from a formula's own point meets one of its triangles only because they lie a little beside the formula.
bool Stage::own_grain(const Spot& s, const Vec& way, const Meeting& m) const {
  if (m.triangle->body != s.body || !(m.at < grain_[s.body])) return false;
  // The formula met from there (Newton): another place on it, ahead, or the ray's own start. Where it is the start, the
  // other place may still be a little farther on, so the search begins there too.
  const Body& body = world_.bodies[s.body];
  const auto& corner = body.triangles[m.triangle->index];
  const auto &a = body.places[corner[0]], &b = body.places[corner[1]], &c = body.places[corner[2]];
  const auto place = [&](std::size_t k) { return a[k] * (1 - m.b - m.c) + b[k] * m.b + c[k] * m.c; };
  const double u0 = place(0), v0 = place(1);
  for (const double far : {1.0, 2.0, 4.0, 8.0}) {
    double u = s.place[0] + (u0 - s.place[0]) * far, v = s.place[1] + (v0 - s.place[1]) * far, t = m.at * far;
    for (int i = 0; i < 12; ++i) {
      const auto [p, du, dv] = body.formula->moves(u, v);
      const Vec off = s.at + way * t - p, side = cross(du, dv);  // du δu + dv δv − way δt = off
      const double det = -dot(side, way);
      if (!(std::fabs(det) > 0) || !finite(off)) break;
      const double dt = dot(side, off) / det;
      u -= dot(cross(off, dv), way) / det, v -= dot(cross(du, off), way) / det, t += dt;
      if (!(std::fabs(dt) < 1e-12 * (1 + largest(p)))) continue;
      if (t > 1e-6 * grain_[s.body] && body.formula->has(u, v)) return false;
      break;
    }
  }
  return true;
}

double Stage::open(const Spot& s, const Vec& way, double reach) const {
  ++rays();
  double left = 1;
  tree_.walk({s.at, way}, reach, [&](const Meeting& m, double& r) {
    const Body& b = world_.bodies[m.triangle->body];
    if (!b.casts_shadows || b.display_referred || own_grain(s, way, m)) return;
    left *= 1 - b.opacity;
    if (left <= 0) r = 0;
  });
  return left;
}

Stage::Around Stage::around(const Spot& s, const Vec& way) const {
  ++rays();
  const double reach = world_.fill.reach;
  double nearest = std::numeric_limits<double>::infinity();
  thread_local std::vector<std::pair<double, double>> thin;  // see-through ones: how far off, what they let by
  thin.clear();
  tree_.walk({s.at, way}, nearest, [&](const Meeting& m, double& r) {
    const Body& b = world_.bodies[m.triangle->body];
    if (b.display_referred || own_grain(s, way, m)) return;
    if (b.opacity >= 1) nearest = r = m.at;
    else if (b.casts_shadows) thin.push_back({m.at, 1 - b.opacity});
  });
  Around out;
  out.sky = nearest < 1e299 ? 0 : 1, out.fill = nearest < reach ? nearest / (2 * reach) : 1;
  for (const auto& [at, left] : thin) {
    out.sky *= left;
    if (at < std::min(nearest, reach)) out.fill *= left;
  }
  return out;
}

namespace {

/// A panel's directions from a point, even over the solid angle it fills (Ureña, Fajardo and King 2013).
struct Window {
  Vec x, y, z;
  double x0, y0, x1, y1, z0, b0, b1, k, solid;
  Window(const Vec& from, const Lamp& l) {
    const double w = length(l.right), h = length(l.up);
    x = l.right / w, y = l.up / h, z = cross(x, y);
    const Vec d = l.middle - l.right * 0.5 - l.up * 0.5 - from;
    z0 = dot(d, z);
    if (z0 > 0) z = -z, z0 = -z0;
    x0 = dot(d, x), y0 = dot(d, y), x1 = x0 + w, y1 = y0 + h;
    const Vec a{x0, y0, z0}, b{x1, y0, z0}, c{x1, y1, z0}, e{x0, y1, z0};
    const Vec n0 = unit(cross(a, b)), n1 = unit(cross(b, c)), n2 = unit(cross(c, e)), n3 = unit(cross(e, a));
    const auto corner = [](const Vec& p, const Vec& q) { return std::acos(std::clamp(-dot(p, q), -1.0, 1.0)); };
    b0 = n0.z, b1 = n2.z;
    k = 2 * kPi - corner(n2, n3) - corner(n3, n0);
    solid = corner(n0, n1) + corner(n1, n2) - k;
  }
  /// Seen this small, its angle is what rounding leaves of a difference; points even over its area serve.
  bool small() const { return !(solid > 1e-4); }
  Vec point(Pair p) const {  // in its own axes, from the point it is seen from
    if (small()) return {x0 + p.a * (x1 - x0), y0 + p.b * (y1 - y0), z0};
    const double au = p.a * solid + k, fu = (std::cos(au) * b0 - b1) / std::sin(au);
    const double cu = std::clamp(std::copysign(1 / std::sqrt(fu * fu + b0 * b0), fu), -1.0, 1.0);
    const double xu = std::clamp(-(cu * z0) / std::sqrt(std::max(1e-300, 1 - cu * cu)), x0, x1), d = std::sqrt(xu * xu + z0 * z0);
    const double h0 = y0 / std::sqrt(d * d + y0 * y0), h1 = y1 / std::sqrt(d * d + y1 * y1), hv = h0 + p.b * (h1 - h0);
    return {xu, hv * hv < 1 - 1e-14 ? std::clamp(hv * d / std::sqrt(1 - hv * hv), y0, y1) : y1, z0};
  }
  double density(const Vec& q) const {  // over solid angle, of a point `q` in its own axes
    const double r2 = dot(q, q);
    return small() ? r2 * std::sqrt(r2) / ((x1 - x0) * (y1 - y0) * -z0) : 1 / solid;
  }
  Vec out(const Vec& q) const { return x * q.x + y * q.y + z * q.z; }
};

double share(double mine, double other) { return mine * mine / (mine * mine + other * other); }

}  // namespace

/// One lamp's light sent to the viewer: by one direction chosen from the lamp and one from the lobe, which share the
/// mirrored part between them by how likely each was to find it (Veach's power heuristic).
Vec Stage::lamp_light(const Spot& s, const Lamp& lamp, Pair pair, const Vec& mirrored_way, double mirrored_density) const {
  Vec out;
  const auto arrive = [&](const Vec& l, double distance) {
    return lamp.casts_shadows ? open(s, s.way(l), distance) : 1.0;
  };
  const auto lobe_density = [&](const Vec& l) { return s.lobe->density(s.from, l); };
  if (lamp.kind == Lamp::Kind::Sun) {
    const Frame disc(lamp.to);
    const double half = lamp.across / 2, whole = 2 * std::pow(std::sin(half / 2), 2);  // 1 - cos(half)
    const bool point = !(half > 1e-7);
    // Even over the disc, and `lux` on what faces it.
    const double radiance_solid = point ? lamp.lux : lamp.lux * 2 * whole / (whole * (2 - whole));
    const double density = point ? 0 : 1 / (2 * kPi * whole);
    {
      const double c = pair.a * whole, side = point ? 0 : std::sqrt(c * (2 - c)), turn = 2 * kPi * pair.b;
      const Vec l = s.frame.in(disc.out({side * std::cos(turn), side * std::sin(turn), 1 - (point ? 0 : c)}));
      if (l.z > 0) {
        const Vec sent = s.matte * (l.z / kPi) + s.mirrored(l) * (point ? 1 : share(density, lobe_density(l)));
        if (largest(sent) > 0) out += sent * (radiance_solid * arrive(l, 1e300));
      }
    }
    if (!point && mirrored_way.z > 0) {
      const Vec w = disc.in(s.frame.out(mirrored_way));
      const double edge = std::sin(half);
      if (w.z > 0 ? half >= kPi / 2 || w.x * w.x + w.y * w.y <= edge * edge : false)
        out += s.mirrored(mirrored_way) * (radiance_solid * density / mirrored_density * share(mirrored_density, density) * arrive(mirrored_way, 1e300));
    }
  } else {
    const double w = length(lamp.right), h = length(lamp.up), sides = lamp.two_sided ? 2 : 1;
    const double radiance = lamp.lumens / (kPi * w * h * sides), before = dot(s.at - lamp.middle, lamp.way);
    if (!(lamp.two_sided ? before != 0 : before > 0) || !(w * h > 0)) return out;
    const Window window(s.at, lamp);
    {
      const Vec q = window.point(pair);
      const double distance = length(q), density = window.density(q);
      const Vec l = s.frame.in(window.out(q) / distance);
      if (l.z > 0) {
        const Vec sent = s.matte * (l.z / kPi) + s.mirrored(l) * share(density, lobe_density(l));
        if (largest(sent) > 0) out += sent * (radiance / density * arrive(l, distance));
      }
    }
    if (mirrored_way.z > 0) {
      const Vec d = s.frame.out(mirrored_way);
      const double down = dot(d, window.z);
      if (down < 0) {
        const double t = window.z0 / down;
        const Vec q{t * dot(d, window.x), t * dot(d, window.y), window.z0};
        if (q.x >= window.x0 && q.x <= window.x1 && q.y >= window.y0 && q.y <= window.y1)
          out += s.mirrored(mirrored_way) * (radiance / mirrored_density * share(mirrored_density, window.density(q)) * arrive(mirrored_way, t));
      }
    }
  }
  return out * lamp.color;
}

Vec Stage::shade(const Spot& s, const Point& point, std::uint32_t k, const Search& search) const {
  Vec out;
  const std::uint32_t even_pair = k++, mirrored_pair = k++;
  if (!world_.lamps.empty()) {
    const Vec way = s.lobe->direction(s.from, point.pair(mirrored_pair, 0, search.ways));
    const double density = s.lobe->density(s.from, way);
    for (const Lamp& lamp : world_.lamps) out += lamp_light(s, lamp, point.pair(k++), way, density);
  }
  if (!skylit_ && !filled_) return out;

  // The sky and the fill come from every side: one direction for the matte part and one for the mirrored part.
  const Vec fill = world_.fill.radiance * std::max(0.0, 1 + dot(s.frame.z, world_.fill.lean));
  const auto arrives = [&](const Vec& l) {
    const Around a = around(s, s.way(l));
    return world_.sky.from(s.frame.out(l)) * a.sky + fill * a.fill;
  };
  // Seen from under its shading normal the lobe's own directions miss most of the light, and the even ones share it.
  const bool odd = s.v.z < kLeastFacing;
  Vec before;
  for (std::uint32_t j = 0; j < search.ways; ++j) {
    Vec found;
    if (largest(s.matte) > 0 || odd) {
      double density = 1;
      Pair p = point.pair(even_pair, j, search.ways);
      if (search.bend) p = (*search.bend)(p, density);
      const double r = std::sqrt(p.a), turn = 2 * kPi * p.b;
      const Vec even{r * std::cos(turn), r * std::sin(turn), std::sqrt(1 - p.a)};
      const Vec sent = s.matte + (odd ? s.mirrored(even) * (kPi / even.z * share(even.z / kPi, s.lobe->density(s.from, even))) : Vec{});
      const Vec light = sent * arrives(even);
      found += light / density;
      if (search.learnt) search.learnt->take(p, luminance(light));
    }
    const Vec way = s.lobe->direction(s.from, point.pair(mirrored_pair, j, search.ways));
    if (way.z > 0) {
      const double density = s.lobe->density(s.from, way);
      const Vec sent = s.mirrored(way) * ((odd ? share(density, way.z / kPi) : 1) / density);
      if (largest(sent) > 0) found += sent * arrives(way);
    }
    out += found / search.ways;
    if (search.parted && j == 1) *search.parted += std::pow(luminance(found - before) / 2 * world_.camera.exposure(), 2);
    before = found;
  }
  return out;
}

/// The point of a surface that `v` looks at.
Stage::Spot Stage::spot(const Meeting& hit, const Vec& v) const {
  const Triangle& t = *hit.triangle;
  const Body& body = world_.bodies[t.body];
  Spot s;
  const auto& corner = body.triangles[t.index];
  const auto mixed = [&](const auto& of) { return of[corner[0]] * (1 - hit.b - hit.c) + of[corner[1]] * hit.b + of[corner[2]] * hit.c; };
  Vec p = t.a * (1 - hit.b - hit.c) + t.b * hit.b + t.c * hit.c, g = unit(cross(t.b - t.a, t.c - t.a)), n = g;
  double side = dot(g, v) < 0 ? -1 : 1, value = 0;
  if (body.formula) {
    const auto &a = body.places[corner[0]], &b = body.places[corner[1]], &c = body.places[corner[2]];
    const auto along = [&](std::size_t k) { return a[k] * (1 - hit.b - hit.c) + b[k] * hit.b + c[k] * hit.c; };
    s.place = {along(0), along(1)};
    const Formula::At at = body.formula->at(s.place[0], s.place[1]);
    if (finite(at.point) && finite(at.normal)) p = at.point, n = g = at.normal, value = at.value, side = dot(g, v) < 0 ? -1 : 1;
  } else {
    if (!body.normals.empty())
      if (const Vec m = mixed(body.normals); dot(m, m) > 0) n = unit(m);
    if (!body.values.empty()) value = mixed(body.values);
  }
  g = g * side, n = n * side;

  s.body = t.body, s.at = p + g * (1e-9 * (1 + largest(p))), s.g = g, s.frame = Frame(n), s.lobe = lobes_[t.body].get();
  s.color = body.palette ? body.palette->color(value, body.color) : body.colors.empty() ? body.color : mixed(body.colors);
  s.emission = body.emission;
  s.v = s.frame.in(v);
  s.nv = std::max(s.v.z, kLeastFacing);
  const double flat = std::sqrt(s.v.x * s.v.x + s.v.y * s.v.y);
  s.from = s.v.z >= kLeastFacing ? s.v : unit(Vec{s.v.x / flat, s.v.y / flat, kLeastFacing});
  if (body.display_referred) return s;
  const Vec one{1, 1, 1};
  s.f0 = one * (0.04 * (1 - body.metalness)) + s.color * body.metalness;
  const Lobe::Sent sent = s.lobe->sent(s.nv);
  s.matte = s.color * (1 - body.metalness) * (one - (s.f0 * (sent.all - sent.edge) + one * sent.edge));
  const double root = std::sqrt(sent.all);
  const auto bounce = [&](double f0) { return 1 + f0 * (1 / sent.all - 1) * root / (1 - f0 * (1 - root)); };
  s.bounce = {bounce(s.f0.x), bounce(s.f0.y), bounce(s.f0.z)};
  if (world_.surfaces == Surfaces::Matte) s.matte = s.color, s.bounce = {};
  if (world_.surfaces == Surfaces::Mirror) s.matte = {}, s.f0 = s.bounce = one;
  return s;
}

Stage::Seen Stage::see(double x, double y, double aspect, const Point& point, const Search& search) const {
  const Camera& cam = world_.camera;
  const double across = (2 * x - 1) * cam.height * aspect / 2, up = (1 - 2 * y) * cam.height / 2;
  // `along` advances by 1 in depth, so that distances on the ray are depths.
  const Ray ray = cam.perspective ? Ray{cam.place.at, cam.place.direction({across, up, -1})}
                                  : Ray{cam.place.point({across, up, 0}), cam.place.direction({0, 0, -1})};
  ++rays();
  // All that the ray meets as far as the nearest opaque thing, and then in order of depth. At one depth, as far as
  // rounding tells, the later body is on top.
  thread_local std::vector<Meeting> met;
  met.clear();
  constexpr double kSame = 1e-12;
  tree_.walk({ray.from + ray.along * cam.near, ray.along}, cam.far - cam.near, [&](const Meeting& m, double& reach) {
    const Triangle& t = *m.triangle;
    const Body& body = world_.bodies[t.body];
    if (!body.double_sided && !(dot(cross(t.b - t.a, t.c - t.a), ray.along) < 0)) return;
    met.push_back(m);
    if (body.opacity >= 1) reach = m.at * (1 + kSame);
  });
  std::sort(met.begin(), met.end(), [](const Meeting& a, const Meeting& b) { return a.at < b.at; });
  for (std::size_t i = 1; i < met.size(); ++i)
    for (std::size_t j = i; j && met[j].at <= met[j - 1].at * (1 + kSame) && met[j].triangle->body > met[j - 1].triangle->body; --j)
      std::swap(met[j], met[j - 1]);

  Seen out;
  double left = 1;
  const Vec v = -unit(ray.along);
  std::uint32_t pair = 2;
  for (const Meeting& m : met) {
    const Body& body = world_.bodies[m.triangle->body];
    const Spot s = spot(m, v);
    const double share = left * body.opacity;
    if (body.display_referred) out.display += s.color * share;
    else {
      out.scene += share;
      out.light += (s.emission + shade(s, point, pair, search)) * (share * cam.exposure());
      pair += 2 + std::uint32_t(world_.lamps.size());
    }
    left *= 1 - body.opacity;
    if (left <= 0) return out;
  }
  out.display += world_.background * left;
  return out;
}

}  // namespace palladion::reference::scene
