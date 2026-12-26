// The first entries of the closed-form registry (C1 K4.b): S3's fixtures (spike/s3
// spikes/s3/renderer/fixtures.cpp), rebuilt as FrameSnapshots, with expectations computed from
// root I4's resolve as C1 FD10 states it (closedform::resolve), not taken from S3's table.
// 1920 x 1080, 4 samples, view transform test:reinhard-w4, radiance passing unscaled
// (closedform.h has the conventions).
//
//  f12            12 translucent quads, depth order scrambled against draw order, three coplanar
//                 from three draws of one mesh, nested rectangles (1 to 12 layers), the nearest
//                 layer DisplayReferred, an opaque backdrop and an opaque wall mid-stack; every
//                 edge on a pixel boundary, so all samples of a pixel agree. S3's backdrop
//                 covered part of the frame over a black scene; here it covers the frame, since
//                 translucent scene-referred layers directly over the display-referred
//                 background have no defined composite yet (K6's to define).
//  tm-mean        two shutter steps of radiance 0.2 and 3.8, one run: TM(2.0) = 0.75, code 225,
//                 where the mean of the tone-mapped steps would be 0.574.
//  swap-steps-a/b root I4's counterexample across two steps: a white backdrop (radiance 4,
//                 TM(4) = 1) under an opaque white overlay in one step and black uncovered in
//                 the other (a), or the overlay over the black step (b): two runs, 0.50 / 1.00.
//  swap-pixel-a/b the same inside pixel column 960: the backdrop covers its left half, an opaque
//                 white overlay the same half (a) or the other (b): dec(0.5 + 0.5 enc(B)) with
//                 B = 0 / 1, codes 128 / 255. Holds for any 3D sample pattern with samples on
//                 both sides of the pixel's vertical centre line; the entities (FD5, sample 0)
//                 assume the standard 4x pattern.
//  *-display      the swap fixtures with a DisplayReferred white quad for the backdrop: the
//                 O' term of the resolve instead of W' and S'.
#include <algorithm>
#include <cmath>

#include "palladion/reference/closedform_kit.h"

namespace palladion::reference::closedform {
namespace {

using kit::Layer;
using kit::PixelRect;
using kit::Scene;
using palladion::schema::RadiometricDomain;

constexpr std::uint32_t W = 1920, H = 1080, kSamples = 4;
constexpr const char* kView = "test:reinhard-w4";
const Rgb kBlack{0, 0, 0}, kWhite{1, 1, 1};

Expectation blank() {
  Expectation e;
  e.width = W;
  e.height = H;
  e.linear.assign(size_t(W) * H, Rgb{});
  return e;
}

ToneMap tm_of(const Scene& s) { return tone_map(kView, s.snapshot().view->exposure_ev100); }

// ---- f12 --------------------------------------------------------------------------------

struct F12Layer {
  PixelRect r;
  double z;  // S3's depth: greater is nearer
  double rgba[4];
  bool display;
};

Built f12() {
  Scene s(W, H, 1);
  auto depth = [](double z) { return 11.0 - 10.0 * z; };  // metres in front of the camera
  const PixelRect backdrop{0, 0, double(W), double(H)}, wall{960, 0, 1920, 1080};
  const double z_backdrop = 0.05, z_wall = 0.5;
  const Rgb back_rgb{0.30, 0.25, 0.20}, wall_rgb{0.05, 0.60, 0.90};
  const F12Layer layers[12] = {
      {{120, 80, 1800, 1000}, 0.30, {0.90, 0.20, 0.10, 0.40}, false},
      {{240, 160, 1680, 920}, 0.80, {0.10, 0.80, 0.20, 0.35}, false},
      {{360, 40, 1560, 1040}, 0.55, {0.20, 0.30, 0.95, 0.50}, false},
      {{40, 240, 1880, 840}, 0.20, {0.95, 0.85, 0.10, 0.45}, false},
      {{480, 200, 1440, 880}, 0.70, {1.00, 0.05, 0.05, 0.50}, false},  // 4, 5, 6: one mesh, coplanar
      {{480, 200, 1440, 880}, 0.70, {0.05, 1.00, 0.05, 0.50}, false},
      {{480, 200, 1440, 880}, 0.70, {0.05, 0.05, 1.00, 0.50}, false},
      {{600, 120, 1320, 960}, 0.40, {0.80, 0.10, 0.80, 0.30}, false},
      {{720, 320, 1200, 760}, 0.90, {0.90, 0.90, 0.90, 0.40}, true},  // nearest, DisplayReferred
      {{160, 360, 1760, 720}, 0.10, {0.10, 0.70, 0.70, 0.60}, false},
      {{680, 280, 1240, 800}, 0.60, {2.50, 1.20, 0.30, 0.25}, false},  // radiance above 1
      {{760, 400, 1160, 680}, 0.45, {0.40, 0.40, 0.40, 0.70}, false},
  };
  // Draw 0 the backdrop, draw 1 the wall, draws 2..13 the layers; entity = draw index + 1.
  s.draw(s.quad_mesh(backdrop, depth(z_backdrop)), 1, RadiometricDomain::SceneReferred, false, kBlack, 1, back_rgb);
  s.draw(s.quad_mesh(wall, depth(z_wall)), 2, RadiometricDomain::SceneReferred, false, kBlack, 1, wall_rgb);
  for (int i = 0; i < 12; ++i) {
    const F12Layer& l = layers[i];
    const Rgb c{l.rgba[0], l.rgba[1], l.rgba[2]};
    const ir::Hash mesh = s.quad_mesh(l.r, depth(l.z));  // equal rect and depth: the same mesh
    if (l.display)
      s.draw(mesh, std::uint32_t(i) + 3, RadiometricDomain::DisplayReferred, true, c, l.rgba[3], kBlack);
    else
      s.draw(mesh, std::uint32_t(i) + 3, RadiometricDomain::SceneReferred, true, kBlack, l.rgba[3], c);
  }
  Built b;
  s.finish(b, kView, kSamples);

  // Expectation: per pixel the stack of everything covering its centre (every sample agrees),
  // sorted by depth with the later draw in front at equal depth, composited and resolved.
  struct Item {
    PixelRect r;
    double z;
    int draw;
    Layer layer;
  };
  std::vector<Item> items = {{backdrop, z_backdrop, 0, {false, back_rgb, 1.0}}, {wall, z_wall, 1, {false, wall_rgb, 1.0}}};
  for (int i = 0; i < 12; ++i)
    items.push_back({layers[i].r, layers[i].z, i + 2, {layers[i].display, {layers[i].rgba[0], layers[i].rgba[1], layers[i].rgba[2]}, layers[i].rgba[3]}});
  std::sort(items.begin(), items.end(), [](const Item& a, const Item& c) { return a.z != c.z ? a.z > c.z : a.draw > c.draw; });
  const ToneMap tm = tm_of(s);
  b.expect = blank();
  b.expect.entity.assign(size_t(W) * H, kAnyEntity);
  for (std::uint32_t y = 0; y < H; ++y)
    for (std::uint32_t x = 0; x < W; ++x) {
      std::vector<Layer> stack;
      int front = -1;
      for (const Item& it : items)
        if (it.r.contains(x + 0.5, y + 0.5)) {
          if (front < 0) front = it.draw;
          stack.push_back(it.layer);
        }
      const size_t i = size_t(y) * W + x;
      b.expect.linear[i] = resolve({Step{{kit::composite(stack, kBlack)}, {}}}, tm);
      b.expect.entity[i] = std::uint32_t(front) + 1;
    }
  return b;
}

// ---- tm-mean ----------------------------------------------------------------------------

Built tm_mean() {
  Scene s(W, H, 2);
  const ir::Hash full = s.quad_mesh({0, 0, double(W), double(H)}, 5.0);
  s.draw(full, 1, RadiometricDomain::SceneReferred, false, kBlack, 1, {0.2, 0.2, 0.2}, {true, false});
  s.draw(full, 2, RadiometricDomain::SceneReferred, false, kBlack, 1, {3.8, 3.8, 3.8}, {false, true});
  Built b;
  s.finish(b, kView, kSamples);
  const Rgb v = resolve({Step{{kit::composite({{false, {0.2, 0.2, 0.2}, 1}}, kBlack)}, {}},
                         Step{{kit::composite({{false, {3.8, 3.8, 3.8}, 1}}, kBlack)}, {}}},
                        tm_of(s));
  b.expect = blank();
  for (Rgb& p : b.expect.linear) p = v;
  b.expect.entity.assign(size_t(W) * H, 1);  // step 0 shows the 0.2 quad (FD5 at the frame's time)
  return b;
}

// ---- the swap pairs ---------------------------------------------------------------------

// The white backdrop's layer: radiance 4 (TM(4) = 1) or a DisplayReferred white.
Layer white(bool display) { return display ? Layer{true, kWhite, 1} : Layer{false, {4, 4, 4}, 1}; }

void draw_white(Scene& s, const PixelRect& r, bool display, std::vector<bool> visible = {}) {
  const ir::Hash m = s.quad_mesh(r, 5.0);
  if (display)
    s.draw(m, 1, RadiometricDomain::DisplayReferred, false, kWhite, 1, kBlack, std::move(visible));
  else
    s.draw(m, 1, RadiometricDomain::SceneReferred, false, kBlack, 1, {4, 4, 4}, std::move(visible));
}

Built swap_steps(bool a, bool display) {
  Scene s(W, H, 2);
  const PixelRect full{0, 0, double(W), double(H)};
  draw_white(s, full, display, {true, false});  // step 0 white, step 1 the black background
  s.overlay_rect(a ? 0 : 1, full, kWhite, 1, 100);
  Built b;
  s.finish(b, kView, kSamples);
  const Overlay opaque = kit::solid_overlay(kWhite, 1, 1, std::vector<bool>(kSamples, true));
  const std::vector<Sample> lit(kSamples, kit::composite({white(display)}, kBlack));
  const std::vector<Sample> dark(kSamples, kit::composite({}, kBlack));
  const Rgb v = resolve({Step{lit, a ? opaque : Overlay{}}, Step{dark, a ? Overlay{} : opaque}}, tm_of(s));
  b.expect = blank();
  for (Rgb& p : b.expect.linear) p = v;
  // Step 0, sample 0 (FD5): the overlay over the quad (a), the quad alone (b).
  b.expect.entity.assign(size_t(W) * H, a ? 100u : 1u);
  return b;
}

Built swap_pixel(bool a, bool display) {
  Scene s(W, H, 1);
  const double edge = 960.5;
  const PixelRect left{0, 0, edge, double(H)}, right{edge, 0, double(W), double(H)};
  draw_white(s, left, display);
  s.overlay_rect(0, a ? left : right, kWhite, 1, 100);
  Built b;
  s.finish(b, kView, kSamples);
  const ToneMap tm = tm_of(s);
  // 3D samples left of column 960's centre line: 0 and 2 of the standard 4x pattern; the
  // expectation is the same for any split with samples on both sides.
  const std::vector<bool> is_left = {true, false, true, false};
  const Sample lit = kit::composite({white(display)}, kBlack), dark = kit::composite({}, kBlack);
  // The pixel spanning [x0, x0 + 1): each sample stands at x0 + 0.25 or x0 + 0.75 by its side.
  auto column = [&](double x0) {
    std::vector<Sample> samples;
    std::vector<bool> under;
    for (bool l : is_left) {
      const double sx = x0 + (l ? 0.25 : 0.75);
      samples.push_back(sx < edge ? lit : dark);   // the backdrop covers [0, edge)
      under.push_back(a ? sx < edge : sx > edge);  // the overlay covers [0, edge) or [edge, W)
    }
    const double lo = a ? 0.0 : edge, hi = a ? edge : double(W);
    const double fraction = std::max(0.0, std::min(x0 + 1, hi) - std::max(x0, lo));
    return resolve({Step{samples, kit::solid_overlay(kWhite, 1, fraction, under)}}, tm);
  };
  const Rgb at_left = column(959), at_edge = column(960), at_right = column(961);
  b.expect = blank();
  // Entities (FD5): the overlay where it is over any of the four samples, and where it isn't, the 3D at sample 0. Column 960 has
  // samples on both sides, so the overlay is over it either way: (a) the overlay up to it, the background (0) after; (b) the
  // quad before it, the overlay from it on.
  const std::uint32_t quad = 1, overlay = 100;
  const std::uint32_t id_left = a ? overlay : quad, id_right = a ? 0 : overlay;
  b.expect.entity.assign(size_t(W) * H, 0);
  for (std::uint32_t y = 0; y < H; ++y)
    for (std::uint32_t x = 0; x < W; ++x) {
      const size_t i = size_t(y) * W + x;
      b.expect.linear[i] = x < 960 ? at_left : x == 960 ? at_edge : at_right;
      b.expect.entity[i] = x < 960 ? id_left : x == 960 ? overlay : id_right;
    }
  return b;
}

const Registrar kF12{{"f12", "12 translucent layers, scrambled depth, coplanar draws, a DisplayReferred nearest layer", f12}};
const Registrar kTmMean{{"tm-mean", "two steps of radiance 0.2 and 3.8 tone-mapped once: TM(2) = 0.75", tm_mean}};
const Registrar kSwapStepsA{{"swap-steps-a", "overlay over the white step: 0.50", [] { return swap_steps(true, false); }}};
const Registrar kSwapStepsB{{"swap-steps-b", "overlay over the black step: 1.00", [] { return swap_steps(false, false); }}};
const Registrar kSwapPixelA{{"swap-pixel-a", "overlay over the white half of column 960: code 128", [] { return swap_pixel(true, false); }}};
const Registrar kSwapPixelB{{"swap-pixel-b", "overlay over the black half of column 960: code 255", [] { return swap_pixel(false, false); }}};
const Registrar kSwapStepsAD{{"swap-steps-a-display", "swap-steps-a with a DisplayReferred white", [] { return swap_steps(true, true); }}};
const Registrar kSwapStepsBD{{"swap-steps-b-display", "swap-steps-b with a DisplayReferred white", [] { return swap_steps(false, true); }}};
const Registrar kSwapPixelAD{{"swap-pixel-a-display", "swap-pixel-a with a DisplayReferred white", [] { return swap_pixel(true, true); }}};
const Registrar kSwapPixelBD{{"swap-pixel-b-display", "swap-pixel-b with a DisplayReferred white", [] { return swap_pixel(false, true); }}};

}  // namespace
}  // namespace palladion::reference::closedform
