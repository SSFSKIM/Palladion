// C4's fixtures: how 2D meets 3D on the frame loop (root I4), in K4.b's registry (closedform.h). The other one that C4's
// acceptance names, a stack of twelve translucent layers with coplanar ones from distinct draws, is S3's f12.
//
//  c4-planar-exact   DisplayReferred 2D in the world (PlanarInWorld): 512 opaque colours on two cards, one facing the
//                    camera and one turned by 60 degrees, before a bright surface, under the film look at another
//                    exposure. Every one shows its own 8-bit code exactly: neither the view transform nor the exposure
//                    touches it, and nothing behind it comes through. Below the cards the surface itself, tone-mapped.
#include <cmath>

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

const Registrar kPlanar{{"c4-planar-exact", "512 opaque display-referred colours on cards in the world, each its own 8-bit code", planar_exact}};

}  // namespace
}  // namespace palladion::reference::closedform
