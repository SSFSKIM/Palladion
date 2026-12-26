#include "palladion/render/light/lamps.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace palladion::render::light {
namespace {

using D3 = std::array<double, 3>;

Vec3 scaled(Vec3 colour, double by) {
  return {float(colour[0] * by), float(colour[1] * by), float(colour[2] * by)};
}
D3 column(const Matrix& m, int c, double by) { return {m[4 * c] * by, m[4 * c + 1] * by, m[4 * c + 2] * by}; }
D3 cross(const D3& a, const D3& b) {
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
double dot(const D3& a, const D3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

constexpr std::uint16_t table[] = {
#include "lobe_table.inc"
};
static_assert(sizeof table == 16 * kLobeCells * kLobeCells);
constexpr std::uint16_t drawn[] = {
#include "drawn_lobes.inc"
};
static_assert(sizeof drawn == 20 * 12 * 7 * 9 * 7);  // layers.slang's kDrawnTableBytes

}  // namespace

double exposure(double ev100) { return 1 / (1.2 * std::exp2(ev100)); }

LampRecord directional(Vec3 toward, Vec3 colour, double lux, double angle, double exposure) {
  LampRecord r;
  r.kind = angle > 0 ? kSun : kDirectional;
  r.at = toward;
  r.size = float(2 * std::sin(angle / 4));
  // colour x lux x exposure in this order: view3d/src/prepare.cpp's bits.
  for (int c = 0; c < 3; ++c) r.light[c] = float(colour[c] * lux * exposure);
  return r;
}

LampRecord rectangle(const Matrix& place, double width, double height, bool two_sided, Vec3 colour, double lumens,
                     double exposure) {
  LampRecord r;
  r.kind = kRectangle;
  r.flags = two_sided ? kTwoSided : 0;
  r.at = {place[12], place[13], place[14]};
  D3 x = column(place, 0, width / 2), y = column(place, 1, height / 2);
  const D3 normal = cross(x, y);
  // The shader takes the light to leave against cross(x, y); a mirroring placement turns that about.
  if (dot(normal, column(place, 2, 1)) < 0)
    for (double& v : x) v = -v;
  for (int c = 0; c < 3; ++c) r.x[c] = float(x[c]), r.y[c] = float(y[c]);
  const double area = 4 * std::sqrt(dot(normal, normal));
  if (area > 0) r.light = scaled(colour, lumens / (std::numbers::pi * area * (two_sided ? 2 : 1)) * exposure);
  return r;
}

LampRecord with_parts(LampRecord r, float matte, float mirrored) {
  if (matte == 1 && mirrored == 1) return r;
  // The larger goes into the light, and the other part gets less of it.
  const float most = std::max(matte, mirrored);
  for (float& c : r.light) c *= most;
  if (matte == mirrored) return r;
  r.flags |= matte < mirrored ? kLessMatte : kLessMirrored;
  r.less = std::min(matte, mirrored) / most;
  return r;
}

LampRecord sphere(Vec3 middle, double radius, Vec3 colour, double lumens, double exposure) {
  LampRecord r;
  r.kind = kSphere;
  r.at = middle;
  r.size = float(radius);
  r.light = scaled(colour, lumens / (4 * std::numbers::pi) * exposure);
  return r;
}

LampRecord ball(Vec3 middle, double radius, Vec3 way, double angle, double softness, Vec3 colour, double lumens, double exposure) {
  LampRecord r = sphere(middle, radius, colour, lumens, exposure);
  if (float(angle) >= float(2 * std::numbers::pi) && !(softness > 0)) return r;
  r.flags = kCone, r.x = way;
  const double outer = std::sin(angle / 4), inner = std::sin((1 - softness) * angle / 4);
  r.y = {float(4 * outer * outer), float(4 * (outer * outer - inner * inner)), 0};
  return r;
}

LampRecord sky(Vec3 overhead, Vec3 horizon, Vec3 below, double exposure) {
  LampRecord r;
  r.kind = kSky;
  r.light = scaled(overhead, exposure);
  r.x = scaled(horizon, exposure);
  r.y = scaled(below, exposure);
  return r;
}

LampRecord even(Vec3 luminance, double exposure) {
  LampRecord r;
  r.kind = kEven;
  r.light = scaled(luminance, exposure);
  return r;
}

std::span<const std::uint16_t> lobe_table() { return table; }
std::span<const std::uint16_t> drawn_table() { return drawn; }

}  // namespace palladion::render::light
