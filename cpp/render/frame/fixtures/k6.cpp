// K6's closed-form fixtures (C1 FD15, gate K6.a), in K4.b's registry (closedform.h): hand-built
// snapshots whose expectations are computed in float64 from root I4's resolve as FD10 states it
// (closedform::resolve and the kit's per-sample composite), sharing nothing with the renderer. Under
// the view transform test:reinhard-w4 (TM(4) = 1, TM(2) = 0.75), 4 samples, 320 x 180.
//
//  k6-half-white-over-background  a white overlay at half opacity over a black background and an
//                                 empty Tier-1 section: dec(0.5), code 128 (FD15, FD9).
//  k6-half-white-over-surface     the same overlay over an unlit black SceneReferred surface on the
//                                 left half, the bare background on the right: code 128 on both
//                                 halves (FD9: no pixel changes code where 3D appears).
//  k6-partial-coverage            SceneReferred content of coverage 0.5 and radiance 4 over a grey
//                                 background (left) and over an opaque black wall (right), FD10's
//                                 reading: c TM(R / c) + (1 - c) dec(background) = 0.5 + 0.5 dec(0.5)
//                                 against TM(2) = 0.75; a half-opacity overlay over the top rows.
//  k6-grey-card                   an 18% grey card lit head-on by a directional light of 1000 lux at
//                                 EV100 6 over a black background: its radiance by the shading model of
//                                 palladion/render/tier1/tier1.h, written out here from the formula.
//  k6-half-white-over-*-agx,      both half-opacity fixtures under the production views (K6.b): code
//  k6-half-white-over-*-aces21    128 over the background and over the unlit surface, the surface
//                                 tone-mapped by OpenColorIO's CPU processor (tone_map()).
#include <cmath>

#include "palladion/reference/closedform_kit.h"

namespace palladion::reference::closedform {
namespace {

using kit::Layer;
using kit::PixelRect;
using kit::Scene;
using palladion::schema::RadiometricDomain;

constexpr std::uint32_t W = 320, H = 180, kSamples = 4;
constexpr const char* kView = "test:reinhard-w4";
const Rgb kBlack{0, 0, 0}, kWhite{1, 1, 1};

Expectation blank() {
  Expectation e;
  e.width = W;
  e.height = H;
  e.linear.assign(size_t(W) * H, Rgb{});
  e.entity.assign(size_t(W) * H, 0);
  return e;
}

ToneMap tm_of(const Scene& s, const char* view = kView) { return tone_map(view, s.snapshot().view->exposure_ev100); }

// One pixel whose four samples share `sample`, under `overlay`.
Rgb pixel(const Sample& sample, const Overlay& overlay, const ToneMap& tm) {
  return resolve({Step{std::vector<Sample>(kSamples, sample), overlay}}, tm);
}

const Overlay kHalfWhite = kit::solid_overlay(kWhite, 0.5, 1.0, std::vector<bool>(kSamples, true));
constexpr std::uint32_t kOverlayEntity = 50;

Built half_white(bool surface, const char* view = kView) {
  Scene s(W, H, 1);
  const PixelRect left{0, 0, W / 2.0, double(H)}, full{0, 0, double(W), double(H)};
  if (surface) s.draw(s.quad_mesh(left, 5.0), 1, RadiometricDomain::SceneReferred, false, kBlack, 1, kBlack);
  s.overlay_rect(0, full, kWhite, 0.5, kOverlayEntity);
  Built b;
  s.finish(b, view, kSamples);
  const ToneMap tm = tm_of(s, view);
  const Rgb over_surface = pixel(kit::composite({{false, kBlack, 1}}, kBlack), kHalfWhite, tm);
  const Rgb over_background = pixel(kit::composite({}, kBlack), kHalfWhite, tm);
  b.expect = blank();
  for (std::uint32_t y = 0; y < H; ++y)
    for (std::uint32_t x = 0; x < W; ++x) {
      const size_t i = size_t(y) * W + x;
      b.expect.linear[i] = surface && x < W / 2 ? over_surface : over_background;
      b.expect.entity[i] = kOverlayEntity;
    }
  return b;
}

Built partial_coverage() {
  Scene s(W, H, 1);
  const Rgb grey{0.5, 0.5, 0.5};
  s.snapshot().view->background = std::make_unique<palladion::schema::Vec3f>(0.5f, 0.5f, 0.5f);
  const PixelRect full{0, 0, double(W), double(H)}, right{W / 2.0, 0, double(W), double(H)}, top{0, 0, double(W), H / 4.0};
  const std::uint32_t wall = 1, glow = 2;
  s.draw(s.quad_mesh(right, 8.0), wall, RadiometricDomain::SceneReferred, false, kBlack, 1, kBlack);
  s.draw(s.quad_mesh(full, 4.0), glow, RadiometricDomain::SceneReferred, true, kBlack, 0.5, {4, 4, 4});
  s.overlay_rect(0, top, kWhite, 0.5, kOverlayEntity);
  Built b;
  s.finish(b, kView, kSamples);
  const ToneMap tm = tm_of(s);
  const Layer glow_layer{false, {4, 4, 4}, 0.5}, wall_layer{false, kBlack, 1};
  const Sample over_bg = kit::composite({glow_layer}, grey), over_wall = kit::composite({glow_layer, wall_layer}, grey);
  b.expect = blank();
  for (std::uint32_t y = 0; y < H; ++y)
    for (std::uint32_t x = 0; x < W; ++x) {
      const size_t i = size_t(y) * W + x;
      const bool covered = y < H / 4;
      b.expect.linear[i] = pixel(x < W / 2 ? over_bg : over_wall, covered ? kHalfWhite : Overlay{}, tm);
      b.expect.entity[i] = covered ? kOverlayEntity : glow;
    }
  return b;
}

// The shading model of tier1.h for a dielectric lit head-on (n = l = v): F = f0 = 0.04, D = 1 / (pi a^2),
// V = 0.5 / (nl sqrt(nv^2 (1 - a^2) + a^2) + nv sqrt(nl^2 (1 - a^2) + a^2)) with nl = nv = 1.
double head_on_radiance(double albedo, double roughness, double illuminance) {
  const double pi = 3.14159265358979323846;
  const double a = std::max(roughness * roughness, 0.002), f0 = 0.04;
  const double d = 1.0 / (pi * a * a);
  const double v = 0.5 / (std::sqrt(1.0 - a * a + a * a) + std::sqrt(1.0 - a * a + a * a));
  return ((1.0 - f0) * albedo / pi + f0 * d * v) * illuminance;
}

Built grey_card() {
  Scene s(W, H, 1);
  const PixelRect card{80, 45, 240, 135};
  const double albedo = 0.18, lux = 1000.0;
  const std::uint32_t entity = 9;
  s.draw(s.quad_mesh(card, 5.0), entity, RadiometricDomain::SceneReferred, false, {albedo, albedo, albedo}, 1, kBlack);
  auto light = std::make_unique<palladion::schema::DirectionalLightT>();
  light->direction = std::make_unique<palladion::schema::Vec3f>(0.0f, 0.0f, 1.0f);
  light->color = std::make_unique<palladion::schema::Vec3f>(1.0f, 1.0f, 1.0f);
  light->illuminance = float(lux);
  s.snapshot().tier1->lights.push_back(std::move(light));
  s.snapshot().view->exposure_ev100 = 6.0f;
  Built b;
  s.finish(b, kView, kSamples);
  const ToneMap tm = tm_of(s);
  const double L = head_on_radiance(albedo, 1.0, lux);  // the kit's draws have roughness 1, metalness 0
  const Rgb lit = pixel(kit::composite({{false, {L, L, L}, 1}}, kBlack), Overlay{}, tm);
  const Rgb bare = pixel(kit::composite({}, kBlack), Overlay{}, tm);
  b.expect = blank();
  for (std::uint32_t y = 0; y < H; ++y)
    for (std::uint32_t x = 0; x < W; ++x) {
      const size_t i = size_t(y) * W + x;
      const bool in = card.contains(x + 0.5, y + 0.5);
      b.expect.linear[i] = in ? lit : bare;
      b.expect.entity[i] = in ? entity : 0;
    }
  return b;
}

const Registrar kHalfBg{{"k6-half-white-over-background", "a white overlay at half opacity over a black background: code 128",
                         [] { return half_white(false); }}};
const Registrar kHalfSurface{{"k6-half-white-over-surface", "the same over an unlit black surface and the bare background: 128 on both",
                              [] { return half_white(true); }}};
const Registrar kPartial{{"k6-partial-coverage", "radiance 4 at coverage 0.5 over the grey background and over a black wall",
                          partial_coverage}};
const Registrar kGreyCard{{"k6-grey-card", "an 18% grey card at 1000 lux, EV100 6", grey_card}};
const Registrar kHalfBgAgx{{"k6-half-white-over-background-agx", "k6-half-white-over-background under AgX",
                            [] { return half_white(false, "AgX"); }}};
const Registrar kHalfSurfaceAgx{{"k6-half-white-over-surface-agx", "k6-half-white-over-surface under AgX",
                                 [] { return half_white(true, "AgX"); }}};
const Registrar kHalfBgAces{{"k6-half-white-over-background-aces21", "k6-half-white-over-background under ACES 2.1",
                             [] { return half_white(false, "ACES 2.1"); }}};
const Registrar kHalfSurfaceAces{{"k6-half-white-over-surface-aces21", "k6-half-white-over-surface under ACES 2.1",
                                  [] { return half_white(true, "ACES 2.1"); }}};

}  // namespace
}  // namespace palladion::reference::closedform
