// C9's fixtures (M3): 2D edges against bright 3D edges (acceptance A3), and Tier 1's shading model
// against its own formula.
//
//  c9-edge-along-outline   opaque labels over emissive rectangles whose edges stand at every odd
//                          sixteenth of a pixel: the label exactly on the rectangle, an eighth of a pixel
//                          larger, an eighth smaller, and beside it along a shared edge
//  c9-overlay-over-90      opaque labels exactly over 3D shapes that fill 90% of one pixel: four
//                          whose missing strip holds no 3D sample, one whose missing corner holds
//                          sample 1; then the same shapes without the labels
//  c4-edge-over-90         C4's, for the frame loop: the same on shapes several pixels long, so that it is one edge that
//                          covers 90% of a pixel, four ways with every sample covered and once, by a slanted edge, with
//                          sample 1 exposed. A 2D function may count a shape smaller than a pixel by samples
//                          (coverage2d does), and the ones above are that small.
//  c9-label-on-emitter     a label riding a moving emissive rectangle through 4 shutter steps; the
//                          background outside the two is exact
//  c9-white-furnace        white dielectric and metal spheres in a constant environment before a
//                          background of the same colour: every pixel is that colour
//  c9-lit-sphere           a dielectric sphere under one directional light and an environment, its
//                          silhouette under a label, so every pixel of the frame has a closed form
//
// The first four share one expectation: at a pixel and step, each of the four samples shows the
// 3D shape that contains its position or the background, and the label has the area it covers and
// its value at each sample; FD10's resolve() does the rest. No sample lies on an edge.
#include <algorithm>
#include <cmath>

#include <palladion/ir/snapshot.h>
#include "palladion/ir/light_colour.h"
#include "palladion/reference/closedform_kit.h"

namespace palladion::reference::closedform {
namespace {

namespace S = palladion::schema;
using kit::PixelRect;
using kit::Scene;
using Point = std::array<double, 2>;
using Polygon = std::vector<Point>;  // convex, output pixels, y down

constexpr std::uint32_t W = 320, H = 180;
constexpr const char* kView = "test:reinhard-w4";
constexpr Point kSample[4] = {{0.375, 0.125}, {0.875, 0.375}, {0.125, 0.625}, {0.625, 0.875}};
const Rgb kBlack{0, 0, 0};

struct Shape {
  Polygon at;
  Rgb color;  // emitted radiance, or a label's sRGB-encoded colour
  std::uint32_t entity;
};
struct Step2D3D {
  std::vector<Shape> lit, labels;  // no two of one list overlap
};

double cross(const Point& a, const Point& b, const Point& c) {
  return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
}

// Twice the signed area.
double area2(const Polygon& p) {
  double s = 0;
  for (size_t i = 1; i + 1 < p.size(); ++i) s += cross(p[0], p[i], p[i + 1]);
  return s;
}

bool contains(const Polygon& p, const Point& q) {
  const double turn = area2(p);
  for (size_t i = 0; i < p.size(); ++i)
    if (cross(p[i], p[(i + 1) % p.size()], q) * turn <= 0) return false;
  return true;
}

// What of it lies inside each of these sides, a x + b y + c >= 0.
Polygon clipped(Polygon p, const std::vector<std::array<double, 3>>& sides) {
  for (const auto& s : sides) {
    Polygon out;
    for (size_t i = 0; i < p.size(); ++i) {
      const Point &a = p[i], &b = p[(i + 1) % p.size()];
      const double da = s[0] * a[0] + s[1] * a[1] + s[2], db = s[0] * b[0] + s[1] * b[1] + s[2];
      if (da >= 0) out.push_back(a);
      if ((da < 0) != (db < 0)) out.push_back({a[0] + (b[0] - a[0]) * da / (da - db), a[1] + (b[1] - a[1]) * da / (da - db)});
    }
    p = out;
  }
  return p;
}

// The area of the polygon inside the pixel whose corner is (x, y).
double fraction(const Polygon& p, double x, double y) {
  const Polygon in = clipped(p, {{1, 0, -x}, {-1, 0, x + 1}, {0, 1, -y}, {0, -1, y + 1}});
  return in.size() < 3 ? 0 : std::abs(area2(in)) / 2;
}

// What two have in common.
Polygon common(const Polygon& p, const Polygon& of) {
  std::vector<std::array<double, 3>> sides;
  const double turn = area2(of) < 0 ? -1 : 1;
  for (size_t i = 0; i < of.size(); ++i) {
    const Point &a = of[i], &b = of[(i + 1) % of.size()];
    const double nx = -turn * (b[1] - a[1]), ny = turn * (b[0] - a[0]);
    sides.push_back({nx, ny, -(nx * a[0] + ny * a[1])});
  }
  return clipped(p, sides);
}

Polygon rect(double x0, double y0, double x1, double y1) { return {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}; }

const Shape* at(const std::vector<Shape>& shapes, const Point& q) {
  for (const Shape& s : shapes)
    if (contains(s.at, q)) return &s;
  return nullptr;
}

ToneMap tm_of(const Scene& s) { return tone_map(kView, s.snapshot().view->exposure_ev100); }

Built edges(const std::vector<Step2D3D>& steps, const Rgb& background) {
  Scene s(W, H, std::uint32_t(steps.size()));
  s.snapshot().view->background = std::make_unique<S::Vec3f>(float(background[0]), float(background[1]), float(background[2]));
  for (size_t i = 0; i < steps[0].lit.size(); ++i) {
    const Shape& shape = steps[0].lit[i];
    S::MeshDataT m;  // a fan, counter-clockwise seen by the camera (+Y up)
    for (const Point& p : shape.at) {
      for (double v : {p[0] - W / 2.0, H / 2.0 - p[1], -5.0}) m.positions.push_back(v);
      for (double v : {0.0, 0.0, 1.0}) m.normals.push_back(v);
    }
    for (std::uint32_t k = 1; k + 1 < shape.at.size(); ++k)
      for (std::uint32_t v : {0u, k + 1, k}) m.indices.push_back(v);  // y down is clockwise with y up
    const std::uint32_t d = s.draw(s.mesh(m), shape.entity, S::RadiometricDomain::SceneReferred, false, kBlack, 1, shape.color);
    if (steps.size() > 1) {
      auto& model = s.snapshot().tier1->draws[d]->model;
      model.clear();
      for (const Step2D3D& st : steps) {
        const Point& a = shape.at[0];
        const Point& b = st.lit[i].at[0];
        const float t[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, float(b[0] - a[0]), float(a[1] - b[1]), 0, 1};
        model.push_back(S::Mat4f(flatbuffers::span<const float, 16>(t)));
      }
    }
  }
  for (size_t k = 0; k < steps.size(); ++k)
    for (const Shape& l : steps[k].labels) s.overlay_polygon(std::uint32_t(k), l.at, l.color, 1, l.entity);
  Built b;
  s.finish(b, kView, 4);

  const ToneMap tm = tm_of(s);
  b.expect.width = W;
  b.expect.height = H;
  for (std::uint32_t y = 0; y < H; ++y)
    for (std::uint32_t x = 0; x < W; ++x) {
      std::vector<Step> pixel;
      std::vector<kit::Over> over;  // the first step's, by which a pixel has its id
      for (const Step2D3D& st : steps) {
        Step r;
        for (const Point& p : kSample) {
          const Shape* lit = at(st.lit, {x + p[0], y + p[1]});
          r.samples.push_back(kit::composite(lit ? std::vector<kit::Layer>{{false, lit->color, 1}} : std::vector<kit::Layer>{}, background));
        }
        for (const Shape& l : st.labels)
          if (const double f = fraction(l.at, x, y); f > 0) {
            std::vector<bool> inside;
            for (const Point& p : kSample) inside.push_back(contains(l.at, {x + p[0], y + p[1]}));
            r.overlay = kit::solid_overlay(l.color, 1, f, inside);
            if (&st == &steps[0]) over.push_back({l.entity, inside});
          }
        pixel.push_back(std::move(r));
      }
      b.expect.linear.push_back(resolve(pixel, tm));
      if (steps.size() == 1) {
        const Rgb behind{srgb_decode(background[0]), srgb_decode(background[1]), srgb_decode(background[2])};
        // The picture of what the labels leave to be seen of the pixel, and the labels over it.
        Rgb shown{}, over_it{};
        double open = 1;
        for (const Shape& l : steps[0].labels)
          if (const double f = fraction(l.at, x, y); f > 0) {
            open -= f;
            for (int c = 0; c < 3; ++c) over_it[c] += f * l.color[c];
          }
        double rest = open;
        for (const Shape& l : steps[0].lit) {
          double f = fraction(l.at, x, y);
          for (const Shape& label : steps[0].labels)
            if (f > 0) f -= fraction(common(l.at, label.at), x, y);
          if (!(f > 1e-9)) continue;
          rest -= f;
          for (int c = 0; c < 3; ++c) shown[c] += f * tm(l.color)[c];
        }
        for (int c = 0; c < 3; ++c) {
          shown[c] += std::max(rest, 0.) * behind[c];
          if (open < 1) shown[c] = srgb_decode(over_it[c] + (open > 1e-9 ? open * srgb_encode(shown[c] / open) : 0));
        }
        b.expect.by_area.push_back(shown);
      }
      const Shape* lit = at(steps[0].lit, {x + kSample[0][0], y + kSample[0][1]});
      b.expect.entity.push_back(kit::pixel_entity(over, lit ? lit->entity : 0));
    }
  return b;
}

// ---- the edges ---------------------------------------------------------------------------

Built edge_along_outline() {
  Step2D3D st;
  const Rgb bright{4, 4, 4}, label{0.1, 0.1, 0.3};
  for (int column = 0; column < 8; ++column)
    for (int row = 0; row < 4; ++row) {
      const double o = (2 * column + 1) / 16.0, x = 12 + 38 * column + o, y = 12 + 40 * row + o, size = row == 3 ? 12 : 24;
      const std::uint32_t entity = std::uint32_t(1 + column + 8 * row);
      const double grow[] = {0, 1 / 8.0, -1 / 8.0};
      st.lit.push_back({rect(x, y, x + size, y + 24), bright, entity});
      const double g = row < 3 ? grow[row] : 0;
      st.labels.push_back({row < 3 ? rect(x - g, y - g, x + size + g, y + 24 + g) : rect(x + size, y, x + 2 * size, y + 24), label, 100 + entity});
    }
  return edges({st}, kBlack);
}

Built overlay_over_90() {
  Step2D3D st;
  // On the 1/256-pixel grid rasterisers place vertices on. The strips are 26/256 wide and lie beyond
  // the outermost samples (at 1/8 and 7/8). The corner is the triangle (1 - 66/256, 0), (1, 0),
  // (1, 198/256), 9.97% of the pixel: sample 1 is inside it, (0.125 / 66 + 0.375 / 198) * 256 = 0.97 < 1.
  const double n = 26 / 256.0;
  const std::vector<Polygon> shapes = {rect(0, 0, 1 - n, 1), rect(n, 0, 1, 1), rect(0, 0, 1, 1 - n), rect(0, n, 1, 1),
                                       {{0, 0}, {1 - 66 / 256.0, 0}, {1, 198 / 256.0}, {1, 1}, {0, 1}}};
  std::uint32_t entity = 0;
  for (int row = 0; row < 2; ++row)
    for (size_t k = 0; k < shapes.size(); ++k) {
      Polygon p = shapes[k];
      for (Point& q : p) q = {q[0] + 40 + 48 * double(k), q[1] + 50 + 60 * row};
      st.lit.push_back({p, {4, 4, 4}, ++entity});
      if (row == 0) st.labels.push_back({p, {0.1, 0.1, 0.3}, 100 + entity});
    }
  return edges({st}, {0.25, 0.25, 0.25});
}

Built edge_over_90() {
  Step2D3D st;
  // Every other side lies between pixels. The slanted edge moves a third of a pixel to the right each row, so in rows 0
  // and 3 it cuts the triangle above off its last pixel, and in the others it takes other shares of one.
  const double n = 26 / 256.0, cut = 66 / 256.0;
  const std::vector<Polygon> shapes = {rect(0, 0, 8 - n, 6), rect(n, 0, 8, 6), rect(0, 0, 8, 6 - n), rect(0, n, 8, 6),
                                       {{0, 0}, {8 - cut, 0}, {10 - cut, 6}, {0, 6}}};
  std::uint32_t entity = 0;
  for (int row = 0; row < 2; ++row)
    for (size_t k = 0; k < shapes.size(); ++k) {
      Polygon p = shapes[k];
      for (Point& q : p) q = {q[0] + 40 + 48 * double(k), q[1] + 50 + 60 * row};
      st.lit.push_back({p, {4, 4, 4}, ++entity});
      if (row == 0) st.labels.push_back({p, {0.1, 0.1, 0.3}, 100 + entity});
    }
  return edges({st}, {0.25, 0.25, 0.25});
}

Built label_on_emitter() {
  std::vector<Step2D3D> steps;
  for (int k = 0; k < 4; ++k) {
    const double x = 60 + 10.25 * k + 1 / 16.0, y = 50 + 6.5 * k + 1 / 16.0;
    steps.push_back({{{rect(x, y, x + 96, y + 48), {3, 1.5, 0.5}, 1}}, {{rect(x + 20.5, y + 14.25, x + 70.5, y + 32.25), {0.9, 0.95, 1}, 100}}});
  }
  Built b = edges(steps, kBlack);
  // Outside the label and the emitter's trail nothing may show, not even a code.
  for (std::uint32_t y = 0; y < H; ++y)
    for (std::uint32_t x = 0; x < W; ++x)
      b.expect.exact.push_back(std::none_of(steps.begin(), steps.end(), [&](const Step2D3D& st) {
        return fraction(st.lit[0].at, x, y) > 0 || fraction(st.labels[0].at, x, y) > 0;
      }));
  return b;
}

// ---- the shading model -------------------------------------------------------------------

// A sphere of radius `radius` pixels (metres) about a pixel position, its normals the true ones: a
// cube of 6 x n x n quads pushed out to the sphere. Its chords lie within 1.4e-4 of the radius of the
// sphere at n = 48, and its silhouette 0.02 pixels inside the sphere's.
ir::Hash sphere_mesh(Scene& s, double cx, double cy, double radius) {
  constexpr int n = 48;
  S::MeshDataT m;
  auto w = [](int k) { return k == 0 ? -1.0 : k == n ? 1.0 : std::tan(3.14159265358979323846 / 4 * (2.0 * k / n - 1)); };
  for (int face = 0; face < 6; ++face)
    for (int j = 0; j <= n; ++j)
      for (int i = 0; i <= n; ++i) {
        const int axis = face / 2;
        double p[3];  // the axis, then the two after it in cyclic order: counter-clockwise from outside on the + face
        p[axis] = face % 2 ? -1.0 : 1.0;
        p[(axis + 1) % 3] = w(face % 2 ? n - i : i);
        p[(axis + 2) % 3] = w(j);
        const double len = std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
        const double centre[3] = {cx - W / 2.0, H / 2.0 - cy, -300.0};
        for (int c = 0; c < 3; ++c) {
          m.normals.push_back(p[c] / len);
          m.positions.push_back(centre[c] + radius * p[c] / len);
        }
        if (i < n && j < n) {
          const std::uint32_t a = std::uint32_t(m.positions.size() / 3 - 1), b = a + 1, d = a + n + 1, e = d + 1;
          for (std::uint32_t v : {a, b, e, a, e, d}) m.indices.push_back(v);
        }
      }
  return s.mesh(m);
}

// How a pixel lies to a disc: 1 wholly inside by a tenth of a pixel, 0 wholly outside, -1 between.
int side_of_disc(std::uint32_t x, std::uint32_t y, double cx, double cy, double radius) {
  const double fx = std::max(std::abs(x - cx), std::abs(x + 1 - cx)), fy = std::max(std::abs(y - cy), std::abs(y + 1 - cy));
  if (std::hypot(fx, fy) < radius - 0.1) return 1;
  const double nx = std::max({x - cx, cx - (x + 1), 0.0}), ny = std::max({y - cy, cy - (y + 1), 0.0});
  return std::hypot(nx, ny) > radius ? 0 : -1;
}

Built white_furnace() {
  const Rgb environment{1.3, 0.6, 0.25};
  const double radius = 36;
  struct Ball {
    double cx, cy;
    float roughness, metalness;
  };
  const Ball balls[] = {{80, 45, 1, 0}, {240, 45, 0.3f, 0}, {80, 135, 0.6f, 1}, {240, 135, 0.05f, 1}};
  Scene s(W, H, 1);
  const Rgb shown = tm_of(s)(environment);
  const Rgb light = palladion::ir::to_light(environment);  // a snapshot's lamps and skies are light, its materials colours
  s.snapshot().tier1->sky = palladion::ir::even_sky({float(light[0]), float(light[1]), float(light[2])});
  s.snapshot().view->background =
      std::make_unique<S::Vec3f>(float(srgb_encode(shown[0])), float(srgb_encode(shown[1])), float(srgb_encode(shown[2])));
  std::uint32_t entity = 0;
  for (const Ball& b : balls) {
    const std::uint32_t d = s.draw(sphere_mesh(s, b.cx, b.cy, radius), ++entity, S::RadiometricDomain::SceneReferred, false, {1, 1, 1}, 1, kBlack);
    S::MaterialT& m = *s.snapshot().tier1->draws[d]->material;
    m.roughness = b.roughness;
    m.metalness = b.metalness;
  }
  Built b;
  s.finish(b, kView, 4);
  b.expect.width = W;
  b.expect.height = H;
  b.expect.linear.assign(size_t(W) * H, shown);
  for (std::uint32_t y = 0; y < H; ++y)  // the colour alone would not show a sphere that is missing
    for (std::uint32_t x = 0; x < W; ++x) {
      std::uint32_t id = 0;
      for (std::uint32_t k = 0; k < 4; ++k) {
        const int side = side_of_disc(x, y, balls[k].cx, balls[k].cy, radius);
        if (side) id = side > 0 ? k + 1 : kAnyEntity;
      }
      b.expect.entity.push_back(id);
    }
  return b;
}

// What one bounce off GGX slopes sends back of an even light of 1, seen at n.v = `nv`: with the Fresnel term of `f0`, and with
// F = 1. By Heitz's sampling of the slopes that are seen, whose weight is F G2 / G1, on a grid of 48 by 48.
std::array<double, 2> one_bounce(double f0, double a, double nv) {
  constexpr int n = 48;
  const double pi = 3.14159265358979323846, sv = std::sqrt(1 - nv * nv);
  const auto lambda = [&](double c) { return (std::sqrt(1 + a * a * (1 - c * c) / (c * c)) - 1) / 2; };
  const double len = std::sqrt(a * a * sv * sv + nv * nv), vx = a * sv / len, vz = nv / len;  // the view, stretched
  std::array<double, 2> out{};
  for (int i = 0; i < n; ++i)
    for (int j = 0; j < n; ++j) {
      const double rim = pi / 2 * (i + 0.5) / n, r = std::sin(rim), share = pi * r * std::cos(rim) / (n * n);  // even over the disc, close at its rim
      const double phi = 2 * pi * (j + 0.5) / n, y = r * std::sin(phi), x = r * std::cos(phi), s = (1 + vz) / 2;
      const double up = (1 - s) * std::sqrt(1 - y * y) + s * x, along = std::sqrt(std::max(0.0, 1 - y * y - up * up));
      // The slope's normal on the axes: across, (0, 1, 0); up, the view turned by a right angle away from the pole; along, the view.
      const double hx = a * (up * -vz + along * vx), hy = a * y, hz = std::max(0.0, up * vx + along * vz);
      const double h = std::sqrt(hx * hx + hy * hy + hz * hz), vh = (sv * hx + nv * hz) / h, lz = 2 * vh * hz / h - nv;
      if (lz <= 0) continue;
      const double g = (1 + lambda(nv)) / (1 + lambda(nv) + lambda(lz)) * share;
      out[0] += (f0 + (1 - f0) * std::pow(1 - vh, 5)) * g;
      out[1] += g;
    }
  return out;
}

// A dielectric under one light and an even sky, seen along +Z, by "The surface" of the light's definition
// (docs/doperpowers/specs/2026-12-24-3d-light-definition.md): the mirrored part is lifted by the light that bounces more than
// once between the slopes, and the matte part gets what the first bounce leaves.
Rgb dielectric(const Rgb& base, double roughness, const std::array<double, 3>& n, const std::array<double, 3>& l, double illuminance,
               double environment) {
  const double pi = 3.14159265358979323846, f0 = 0.04, a = std::max(roughness * roughness, 0.002), a2 = a * a;
  const double nl = n[0] * l[0] + n[1] * l[1] + n[2] * l[2], nv = n[2];
  const auto [first, whole] = one_bounce(f0, a, nv);
  const double more = 1 + f0 * (1 / whole - 1) * std::sqrt(whole) / (1 - f0 * (1 - std::sqrt(whole)));
  double specular = 0;
  if (nl > 0) {
    const double len = std::sqrt(l[0] * l[0] + l[1] * l[1] + (l[2] + 1) * (l[2] + 1));  // the half vector (l + v) / len
    const double nh = (n[0] * l[0] + n[1] * l[1] + n[2] * (l[2] + 1)) / len, vh = (l[2] + 1) / len;
    const double q = nh * nh * (a2 - 1) + 1, distribution = a2 / (pi * q * q);
    const double visibility = 0.5 / (nl * std::sqrt(nv * nv * (1 - a2) + a2) + nv * std::sqrt(nl * nl * (1 - a2) + a2));
    specular = (f0 + (1 - f0) * std::pow(1 - vh, 5)) * distribution * visibility;
  }
  Rgb out;
  for (int c = 0; c < 3; ++c) {
    const double matte = base[c] * (1 - first);
    out[c] = environment * (matte + first * more) + (matte / pi + specular * more) * illuminance * std::max(nl, 0.0);
  }
  return out;
}

Built lit_sphere() {
  const double cx = 160, cy = 90, radius = 84, illuminance = 6, environment = 0.1;
  const Rgb base{0.8, 0.3, 0.1}, label{0.25, 0.25, 0.25};
  const float roughness = 0.4f;
  const double len = std::sqrt(0.5 * 0.5 + 0.6 * 0.6 + 0.7 * 0.7);
  const std::array<double, 3> l{0.5 / len, 0.6 / len, 0.7 / len};  // towards the light: right, up, towards the camera
  Scene s(W, H, 1);
  s.snapshot().tier1->sky = palladion::ir::even_sky({float(environment), float(environment), float(environment)});
  const std::uint32_t d = s.draw(sphere_mesh(s, cx, cy, radius), 1, S::RadiometricDomain::SceneReferred, false, base, 1, kBlack);
  s.snapshot().tier1->draws[d]->material->roughness = roughness;
  s.snapshot().tier1->lamps.push_back(palladion::ir::still_sun({float(l[0]), float(l[1]), float(l[2])}, {1.0f, 1.0f, 1.0f}, float(illuminance)));

  const ToneMap tm = tm_of(s);
  Built b;
  b.expect.width = W;
  b.expect.height = H;
  for (std::uint32_t y = 0; y < H; ++y) {
    std::uint32_t first = W, last = W;  // the row's pixels wholly inside the silhouette
    for (std::uint32_t x = 0; x < W; ++x)
      if (side_of_disc(x, y, cx, cy, radius) > 0) {
        if (first == W) first = x;
        last = x + 1;
      }
    for (const PixelRect& r : {PixelRect{0, double(y), double(first), y + 1.0}, PixelRect{double(last), double(y), double(W), y + 1.0}})
      if (r.x0 < r.x1) s.overlay_rect(0, r, label, 1, 100);
    for (std::uint32_t x = 0; x < W; ++x) {
      const bool in = x >= first && x < last;
      const double nx = (x + 0.5 - cx) / radius, ny = (cy - y - 0.5) / radius;
      const Rgb L = in ? dielectric(base, roughness, {nx, ny, std::sqrt(1 - nx * nx - ny * ny)}, l, illuminance, environment) : kBlack;
      b.expect.linear.push_back(in ? tm(L) : Rgb{srgb_decode(label[0]), srgb_decode(label[1]), srgb_decode(label[2])});
      b.expect.entity.push_back(in ? 1 : 100);
    }
  }
  s.finish(b, kView, 4);
  return b;
}

const Registrar kEdge{{"c9-edge-along-outline", "opaque labels on, around, inside and beside bright rectangles at every sixteenth of a pixel",
                       edge_along_outline}};
const Registrar kNinety{{"c9-overlay-over-90", "opaque labels exactly over bright shapes that fill 90% of a pixel", overlay_over_90}};
const Registrar kEdgeNinety{{"c4-edge-over-90", "opaque labels exactly over bright shapes one of whose edges covers 90% of its pixels", edge_over_90}};
const Registrar kLabel{{"c9-label-on-emitter", "a label riding a moving emissive rectangle over 4 shutter steps", label_on_emitter}};
const Registrar kFurnace{{"c9-white-furnace", "white spheres in a constant environment before the same colour", white_furnace}};
const Registrar kSphere{{"c9-lit-sphere", "a dielectric sphere under one light, by the light's definition", lit_sphere}};

}  // namespace
}  // namespace palladion::reference::closedform
