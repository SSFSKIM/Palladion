#include "world.h"

#include <atomic>
#include <map>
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

std::uint64_t& Stage::rays() {
  thread_local std::uint64_t n = 0;
  return n;
}

Stage::Stage(World world, int threads) : world_(std::move(world)) {
  std::vector<Triangle> all;
  std::map<double, std::shared_ptr<const Lobe>> by_roughness;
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
    by_roughness[body.roughness];
  }
  tree_ = Tree(std::move(all));
  std::vector<std::pair<double, std::shared_ptr<const Lobe>*>> todo;
  for (auto& [r, lobe] : by_roughness) todo.push_back({r, &lobe});
  std::atomic<std::size_t> next = 0;
  {
    std::vector<std::jthread> pool;
    for (int i = 0; i < std::max(1, threads); ++i)
      pool.emplace_back([&] {
        for (std::size_t k; (k = next++) < todo.size();) *todo[k].second = std::make_shared<const Lobe>(todo[k].first);
      });
  }
  for (const Body& body : world_.bodies) lobes_.push_back(by_roughness[body.roughness]);
  const Sky& s = world_.sky;
  skylit_ = largest(s.overhead) > 0 || largest(s.horizon) > 0 || largest(s.ground) > 0;
  filled_ = largest(world_.fill.radiance) > 0;
}

/// A point of a surface as its light needs it.
struct Stage::Spot {
  Vec at;       // where rays start: on the viewer's side, off the surface by rounding's reach
  Vec g;        // the true surface's normal
  Frame frame;  // of the shading normal
  Vec v;        // towards the viewer, in `frame`
  double nv;    // n·v, at least kLeastFacing
  Vec from;     // `v` where the mirrored lobe is sampled from: above the surface
  Vec f0, matte;
  Vec bounce;      // B(v)
  const Lobe* lobe;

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

double Stage::open(const Vec& from, const Vec& way, double reach) const {
  ++rays();
  double left = 1;
  tree_.walk({from, way}, reach, [&](const Meeting& m, double& r) {
    if (world_.bodies[m.triangle->body].casts_shadows) left = 0, r = 0;
  });
  return left;
}

/// How far off the nearest opaque thing stands: what bars the sky and darkens the fill.
double Stage::nearest(const Vec& from, const Vec& way) const {
  ++rays();
  double at = std::numeric_limits<double>::infinity();
  tree_.walk({from, way}, at, [&](const Meeting& m, double& r) { at = r = m.at; });
  return at;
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
    return lamp.casts_shadows ? open(s.at, s.way(l), distance) : 1.0;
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

Vec Stage::shade(const Spot& s, const Point& point) const {
  const Vec mirrored_way = s.lobe->direction(s.from, point.pair(3));
  const double mirrored_density = s.lobe->density(s.from, mirrored_way);
  Vec out;
  std::uint32_t k = 4;
  for (const Lamp& lamp : world_.lamps) out += lamp_light(s, lamp, point.pair(k++), mirrored_way, mirrored_density);
  if (!skylit_ && !filled_) return out;

  // The sky and the fill come from every side: one direction for the matte part and one for the mirrored part.
  const Vec fill = world_.fill.radiance * std::max(0.0, 1 + dot(s.frame.z, world_.fill.lean));
  const auto arrives = [&](const Vec& l) {
    const Vec way = s.way(l);
    const double at = nearest(s.at, way), reach = world_.fill.reach;
    return (at < 1e299 ? Vec{} : world_.sky.from(s.frame.out(l))) + fill * (at < reach ? at / (2 * reach) : 1);
  };
  const Pair p = point.pair(2);
  const double r = std::sqrt(p.a), turn = 2 * kPi * p.b;
  const Vec even{r * std::cos(turn), r * std::sin(turn), std::sqrt(1 - p.a)};
  // Seen from under its shading normal the lobe's own directions miss most of the light, and the even ones share it.
  const bool odd = s.v.z < kLeastFacing;
  if (largest(s.matte) > 0 || odd) {
    const Vec sent = s.matte + (odd ? s.mirrored(even) * (kPi / even.z * share(even.z / kPi, s.lobe->density(s.from, even))) : Vec{});
    out += sent * arrives(even);
  }
  if (mirrored_way.z > 0) {
    const Vec sent = s.mirrored(mirrored_way) * ((odd ? share(mirrored_density, mirrored_way.z / kPi) : 1) / mirrored_density);
    if (largest(sent) > 0) out += sent * arrives(mirrored_way);
  }
  return out;
}

Stage::Seen Stage::see(double x, double y, double aspect, const Point& point) const {
  const Camera& cam = world_.camera;
  const double across = (2 * x - 1) * cam.height * aspect / 2, up = (1 - 2 * y) * cam.height / 2;
  // `along` advances by 1 in depth, so that distances on the ray are depths.
  const Ray ray = cam.perspective ? Ray{cam.place.at, cam.place.direction({across, up, -1})}
                                  : Ray{cam.place.point({across, up, 0}), cam.place.direction({0, 0, -1})};
  ++rays();
  Meeting hit;
  tree_.walk({ray.from + ray.along * cam.near, ray.along}, cam.far - cam.near, [&](const Meeting& m, double& reach) {
    const Triangle& t = *m.triangle;
    if (!world_.bodies[t.body].double_sided && !(dot(cross(t.b - t.a, t.c - t.a), ray.along) < 0)) return;
    // Two at one depth, as far as rounding tells: the later body is on top.
    const bool nearer = !hit.triangle || m.at < hit.at * (1 - 1e-12);
    if (!nearer && !(m.at <= hit.at * (1 + 1e-12) && t.body > hit.triangle->body)) return;
    hit = m, reach = m.at * (1 + 1e-12);
  });
  if (!hit.triangle) return {.display = world_.background};

  const Triangle& t = *hit.triangle;
  const Body& body = world_.bodies[t.body];
  const auto& corner = body.triangles[t.index];
  const double a = 1 - hit.b - hit.c;
  const Vec v = -unit(ray.along);
  Vec g = unit(cross(t.b - t.a, t.c - t.a));
  const double side = dot(g, v) < 0 ? -1 : 1;
  g = g * side;
  Vec n = g;
  if (!body.normals.empty()) {
    const Vec mixed = body.normals[corner[0]] * a + body.normals[corner[1]] * hit.b + body.normals[corner[2]] * hit.c;
    if (dot(mixed, mixed) > 0) n = unit(mixed) * side;
  }
  Vec c = body.color;
  if (!body.colors.empty()) c = body.colors[corner[0]] * a + body.colors[corner[1]] * hit.b + body.colors[corner[2]] * hit.c;

  const Vec p = t.a * a + t.b * hit.b + t.c * hit.c;
  Spot s{.at = p + g * (1e-9 * (1 + largest(p))), .g = g, .frame = Frame(n), .v = {}, .nv = 0, .from = {}, .f0 = {}, .matte = {}, .bounce = {}, .lobe = lobes_[t.body].get()};
  s.v = s.frame.in(v);
  s.nv = std::max(s.v.z, kLeastFacing);
  const double flat = std::sqrt(s.v.x * s.v.x + s.v.y * s.v.y);
  s.from = s.v.z >= kLeastFacing ? s.v : unit(Vec{s.v.x / flat, s.v.y / flat, kLeastFacing});
  const Vec one{1, 1, 1};
  s.f0 = one * (0.04 * (1 - body.metalness)) + c * body.metalness;
  const Lobe::Sent sent = s.lobe->sent(s.nv);
  s.matte = c * (1 - body.metalness) * (one - (s.f0 * (sent.all - sent.edge) + one * sent.edge));
  const double root = std::sqrt(sent.all);
  const auto bounce = [&](double f0) { return 1 + f0 * (1 / sent.all - 1) * root / (1 - f0 * (1 - root)); };
  s.bounce = {bounce(s.f0.x), bounce(s.f0.y), bounce(s.f0.z)};
  return {.scene = 1, .light = (body.emission + shade(s, point)) * cam.exposure()};
}

}  // namespace palladion::reference::scene
