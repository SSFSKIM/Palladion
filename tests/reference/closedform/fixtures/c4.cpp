// C4's fixtures: how 2D meets 3D on the frame loop (root I4), in K4.b's registry (closedform.h). The other one that C4's
// acceptance names, a stack of twelve translucent layers with coplanar ones from distinct draws, is S3's f12.
//
//  c4-planar-exact   DisplayReferred 2D in the world (PlanarInWorld): 512 opaque colours on two cards, one facing the
//                    camera and one turned by 60 degrees, before a bright surface, under the film look at another
//                    exposure. Every one shows its own 8-bit code exactly: neither the view transform nor the exposure
//                    touches it, and nothing behind it comes through. Below the cards the surface itself, tone-mapped.
//  c4-for-a-part     what is there in one step of five, or three (root I4, "The picture at a place of the pixel"): a lamp, a
//                    lamp behind a half-opaque shown card, one behind a half-opaque lit pane, and something dark, each
//                    before the bare background, shown surfaces of black, white and two colours, a black
//                    wall and a dim one.
//  c4-lamp-edge      a lamp's still edge at a quarter, a half and three quarters of a pixel before a dim wall and before the
//                    bare background, bare and under a half-opaque overlay: each of the four places through the look by
//                    itself, so the edge pixel is a mean of pictures.
#include <cmath>
#include <optional>

#include "palladion/reference/closedform_kit.h"

namespace palladion::reference::closedform {
namespace {

using kit::Scene;
using palladion::schema::RadiometricDomain;

constexpr const char* kView = "AgX film";
constexpr std::uint32_t kCell = 10, kCells = 16;  // a card's cells are 10 x 10 pixels, 16 a side
constexpr std::uint32_t W = 2 * kCells * kCell, H = 180;

// The colour of a cell of the left card (every grey) or the right one (hues), as 8-bit sRGB.
std::array<std::uint32_t, 3> code_of_cell(bool turned, std::uint32_t cell) {
  if (!turned) return {cell, cell, cell};
  return {cell, 255 - cell, cell * 73 % 256};
}

// `x_scale`: how wide a cell is on the card's plane for each pixel it takes on the screen.
std::unique_ptr<kit::S::InWorldCardT> card(bool turned, const float (&plane)[16], double x_scale) {
  auto c = std::make_unique<kit::S::InWorldCardT>();
  c->entity = turned ? 2000 : 1000;
  c->plane.push_back(kit::S::Mat4f(flatbuffers::span<const float, 16>(plane)));
  c->domain = RadiometricDomain::DisplayReferred;
  for (std::uint32_t cell = 0; cell < kCells * kCells; ++cell) {
    const double x = cell % kCells * kCell, y = cell / kCells * kCell;  // from the card's upper left corner, y down
    auto d = std::make_unique<kit::S::Draw2DT>();
    d->entity = c->entity + cell;
    kit::S::InlinePathT path;
    for (const auto& [dx, dy] : {std::pair{0u, kCell}, {kCell, kCell}, {kCell, 0u}, {0u, 0u}}) {
      path.verbs.push_back(std::uint8_t(path.points.empty() ? kit::S::PathVerb::MoveTo : kit::S::PathVerb::LineTo));
      path.points.push_back(kit::S::Vec2f(float((x + dx) * x_scale), float(-(y + dy))));
    }
    path.verbs.push_back(std::uint8_t(kit::S::PathVerb::Close));
    d->geometry.Set(std::move(path));
    const float identity[6] = {1, 0, 0, 1, 0, 0};
    d->transform = std::make_unique<kit::S::Affine2f>(flatbuffers::span<const float, 6>(identity));
    const auto code = code_of_cell(turned, cell);
    kit::S::SolidPaintT paint;
    paint.color = std::make_unique<kit::S::Vec4f>(float(code[0]) / 255, float(code[1]) / 255, float(code[2]) / 255, 1.0f);
    d->paint.Set(std::move(paint));
    d->opacity = 1.0f;
    c->draws.push_back(std::move(d));
  }
  return c;
}

Built planar_exact() {
  Scene s(W, H, 1);
  const Rgb light{9, 4, 1.5};
  s.snapshot().view->exposure_ev100 = 1.0f;
  s.draw(s.quad_mesh({0, 0, double(W), double(H)}, 500), 1, RadiometricDomain::SceneReferred, false, {0, 0, 0}, 1, light);
  // Column-major, a card's upper left corner at its origin: the left one at the frame's, the right one at its middle.
  const float facing[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -float(W) / 2, float(H) / 2, -5, 1};
  const float sine = float(std::sqrt(0.75));
  const float turned[16] = {0.5f, 0, -sine, 0, 0, 1, 0, 0, sine, 0, 0.5f, 0, 0, float(H) / 2, -5, 1};
  s.snapshot().tier1->cards.push_back(card(false, facing, 1));
  s.snapshot().tier1->cards.push_back(card(true, turned, 2));
  Built b;
  s.finish(b, kView, 4);

  const Rgb surface = tone_map(kView, s.snapshot().view->exposure_ev100)(light);
  b.expect.width = W;
  b.expect.height = H;
  for (std::uint32_t y = 0; y < H; ++y)
    for (std::uint32_t x = 0; x < W; ++x) {
      const bool on_card = y < kCells * kCell, right = x >= W / 2;
      const std::uint32_t cell = y / kCell * kCells + x % (W / 2) / kCell;
      const auto code = code_of_cell(right, on_card ? cell : 0);
      b.expect.linear.push_back(on_card ? Rgb{srgb_decode(code[0] / 255.0), srgb_decode(code[1] / 255.0), srgb_decode(code[2] / 255.0)}
                                        : surface);
      b.expect.exact.push_back(on_card);
      b.expect.entity.push_back(on_card ? (right ? 2000 : 1000) + cell : 1);
    }
  return b;
}

// ---- the picture at a place of the pixel

struct Thing {
  bool display;
  Rgb colour;  // display-linear, or radiance
  double alpha;
};
// A sample's stack from the front, a shown layer behind a lit one included, over the background.
Sample seen(const std::vector<Thing>& stack, const Rgb& background) {
  Rgb O{}, S{};
  double W = 0, T = 1;
  const auto lay = [&](const Thing& t) {
    for (int c = 0; c < 3; ++c) (t.display ? O : S)[c] += T * t.alpha * t.colour[c];
    if (!t.display) W += T * t.alpha;
    T *= 1 - t.alpha;
  };
  for (const Thing& t : stack) lay(t);
  lay({true, background, 1});
  Sample s{O, 1 - W, {}};
  for (int c = 0; c < 3 && W > 0; ++c) s.L[c] = S[c] / W;
  return s;
}
constexpr RadiometricDomain domain_of(bool display) { return display ? RadiometricDomain::DisplayReferred : RadiometricDomain::SceneReferred; }
const Rgb kDark{0, 0, 0}, kLamp{24, 18, 11};

Built for_a_part() {
  constexpr std::uint32_t kSteps = 5, kColumn = W / 8, kRow = H / 4;
  Scene s(W, H, kSteps);
  s.snapshot().view->background = std::make_unique<palladion::schema::Vec3f>(0.5f, 0.5f, 0.5f);
  const Rgb behind{srgb_decode(0.5), srgb_decode(0.5), srgb_decode(0.5)};
  std::uint32_t entity = 0;
  const auto put = [&](const kit::PixelRect& r, double z, const Thing& t, std::vector<bool> visible = {}) {
    s.draw(s.quad_mesh(r, z), ++entity, domain_of(t.display), t.alpha < 1, t.display ? t.colour : kDark, t.alpha, t.display ? kDark : t.colour, std::move(visible));
  };
  const std::vector<std::optional<Thing>> grounds = {std::nullopt, Thing{true, {0, 0, 0}, 1}, Thing{true, {1, 1, 1}, 1}, Thing{true, {0.9, 0.3, 0.05}, 1},
                                                     Thing{true, {0.1, 0.9, 1}, 1}, Thing{false, {0, 0, 0}, 1}, Thing{false, {0.05, 0.045, 0.04}, 1}, std::nullopt};
  struct Row {
    std::optional<Thing> before;  // there throughout
    Thing thing;
    std::vector<bool> visible;
  };
  const std::vector<bool> once = {false, true, false, false, false}, thrice = {true, true, false, true, false};
  const std::vector<Row> rows = {{std::nullopt, {false, kLamp, 1}, once},
                                 {Thing{true, {0.2, 0.4, 0.8}, 0.5}, {false, kLamp, 1}, once},
                                 {Thing{false, {0.6, 0.3, 0.2}, 0.5}, {false, kLamp, 1}, once},
                                 {std::nullopt, {false, {0.02, 0.02, 0.02}, 1}, thrice}};
  for (std::uint32_t c = 0; c < grounds.size(); ++c)
    if (grounds[c]) put({double(c * kColumn), 0, double((c + 1) * kColumn), double(H)}, 40, *grounds[c]);
  for (std::uint32_t r = 0; r < rows.size(); ++r) {
    const kit::PixelRect band{0, double(r * kRow), double(W), double((r + 1) * kRow)};
    put(band, 30, rows[r].thing, rows[r].visible);
    if (rows[r].before) put(band, 20, *rows[r].before);
  }
  Built b;
  s.finish(b, kView, 4);
  const ToneMap tm = tone_map(kView, s.snapshot().view->exposure_ev100);
  std::vector<Rgb> picture;
  for (const Row& row : rows)
    for (const auto& ground : grounds) {
      std::vector<Step> steps;
      for (const bool there : row.visible) {
        std::vector<Thing> stack;
        if (row.before) stack.push_back(*row.before);
        if (there) stack.push_back(row.thing);
        if (ground) stack.push_back(*ground);
        steps.push_back({std::vector<Sample>(4, seen(stack, behind)), {}});
      }
      picture.push_back(resolve(steps, tm));
    }
  b.expect.width = W;
  b.expect.height = H;
  for (std::uint32_t y = 0; y < H; ++y)
    for (std::uint32_t x = 0; x < W; ++x) b.expect.linear.push_back(picture[y / kRow * grounds.size() + x / kColumn]);
  return b;
}

Built lamp_edge() {
  Scene s(W, H, 1);
  const Rgb wall{0.05, 0.045, 0.04};
  // Bands of 20 rows: the lamp from x = 40 to an edge inside pixel 100 before the bare background, and the same 160 further
  // before a wall. The lower half lies under a half-opaque white.
  constexpr double kWide = 160;
  s.draw(s.quad_mesh({kWide, 0, double(W), double(H)}, 40), 1, RadiometricDomain::SceneReferred, false, kDark, 1, wall);
  const auto edge_of = [](std::uint32_t y) { return 100 + 0.25 * (1 + y / 20 % 3); };
  for (std::uint32_t y = 0; y < H; y += 20)
    for (const double x : {0., kWide}) s.draw(s.quad_mesh({x + 40, double(y), x + edge_of(y), y + 20.}, 30), 2, RadiometricDomain::SceneReferred, false, kDark, 1, kLamp);
  s.overlay_rect(0, {0, 100, double(W), double(H)}, {1, 1, 1}, 0.5, 100);
  Built b;
  s.finish(b, kView, 4);
  const ToneMap tm = tone_map(kView, s.snapshot().view->exposure_ev100);
  const Overlay half = kit::solid_overlay({1, 1, 1}, 0.5, 1, std::vector<bool>(4, true));
  const double across[4] = {0.375, 0.875, 0.125, 0.625};  // of the standard pattern's places
  b.expect.width = W;
  b.expect.height = H;
  for (std::uint32_t y = 0; y < H; ++y)
    for (std::uint32_t x = 0; x < W; ++x) {
      const bool before = x >= kWide;
      std::vector<Sample> samples;
      for (const double at : across) {
        const double place = (before ? x - kWide : x) + at;
        if (place > 40 && place < edge_of(y)) samples.push_back(seen({{false, kLamp, 1}}, kDark));
        else samples.push_back(before ? seen({{false, wall, 1}}, kDark) : seen({}, kDark));
      }
      b.expect.linear.push_back(resolve({Step{samples, y < 100 ? Overlay{} : half}}, tm));
    }
  return b;
}

const Registrar kPart{{"c4-for-a-part", "a lamp or something dark for a part of the shutter, before every kind of ground", for_a_part}};
const Registrar kLampEdge{{"c4-lamp-edge", "a lamp's still edge inside a pixel, before a wall and before the bare background", lamp_edge}};
const Registrar kPlanar{{"c4-planar-exact", "512 opaque display-referred colours on cards in the world, each its own 8-bit code", planar_exact}};

}  // namespace
}  // namespace palladion::reference::closedform
