// What all the light can't follow yet is refused by name, and what isn't refused is met by its rays: no kind of thing and no word of a
// thing's look goes missing from a picture without a word. Every member of a frame's 3D is named here, and of what it holds, so one that is
// added doesn't compile before it has been said of too.
#include <gtest/gtest.h>

#include <functional>
#include <memory>
#include <string>

#include "palladion/eval/tables.h"
#include "palladion/render/traced/traced.h"

namespace palladion::render::traced {
namespace {

using U = std::uint32_t;
using scene::Draw3;
using scene::FrameDescription;
using scene::Scene3;

scene::Mat4 at(float x) { return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, 0, 0, 1}; }
ir::Hash named(std::uint8_t k) {
  ir::Hash h;
  h.bytes[0] = k;
  return h;
}
Draw3 thing() {
  Draw3 d;
  d.mesh = named(1), d.model = {at(0)};
  d.domain = schema::RadiometricDomain::SceneReferred, d.casts_shadows = true;
  d.material = {{.5f, .5f, .5f, 1}, 0, .4f, {}};
  return d;
}

struct Frame {
  std::shared_ptr<FrameDescription> d = std::make_shared<FrameDescription>();
  Scene3 scene;
  Draw3 draw = thing();
};
using Put = std::function<void(Frame&)>;
std::shared_ptr<const FrameDescription> made(const Put& put) {
  Frame f;
  auto view = std::make_shared<scene::View>();
  view->steps.resize(1);
  f.d->view = view, f.d->overlay.resize(1);
  f.scene.sky.values.resize(1), f.scene.fill.values.resize(1);
  put(f);
  if (!f.draw.model.empty()) f.scene.add(scene::make_run3({f.draw}));
  f.d->scene3 = std::make_shared<const Scene3>(std::move(f.scene));
  return f.d;
}

void with_lamps(Frame& f, std::size_t many) {
  f.scene.lamps.resize(many);
  for (scene::Lamp& l : f.scene.lamps) l.value.values.resize(1), l.value.values[0].direction = {0, 0, 1}, l.value.values[0].strength = 1;
}

/// What a frame with it is refused for.
void refused(const std::string& words, const Put& put) {
  const std::string said = refusal(*made(put));
  EXPECT_NE(said.find("ALL_LIGHT_UNSUPPORTED: "), std::string::npos) << words;
  EXPECT_NE(said.find(words), std::string::npos) << words << "\nis not in: " << said;
}
/// It isn't, and rays meet the thing that has it.
void drawn(const std::string& what, const Put& put) {
  const auto d = made(put);
  EXPECT_EQ(refusal(*d), "") << what;
  const Things of = Things::of(d, [](const ir::Hash&) { return std::size_t(1); });
  ASSERT_TRUE(of.seen) << what;
  EXPECT_FALSE(of.seen->placed.empty()) << what;
}

std::shared_ptr<scene::Copied> copied() {
  auto ask = std::make_shared<eval::RowAsk>();
  ask->placing.emplace();
  auto work = std::make_shared<eval::RowWork>();
  work->ask = ask;
  auto c = std::make_shared<scene::Copied>();
  c->places = work, c->below = {at(0)};
  return c;
}

TEST(AllLight, SaysOfEveryPartOfAFrame) {
  FrameDescription none;
  auto& [view, scene3, world, overlay, around, effects, finish, above_white, overlay_above, digest, keeps_none, pins, loose, maps, picture_height] = none;
  // The camera, whose lens solids don't have yet, and the picture after its 3D: whatever makes that.
  (void)view, (void)around, (void)effects, (void)finish, (void)above_white, (void)overlay_above, (void)digest, (void)keeps_none, (void)pins, (void)loose;
  (void)picture_height;  // 0 where all the light is followed: every copy is all of its triangles
  (void)scene3, (void)world, (void)overlay, (void)maps;
  refused("layers in the world", [](Frame& f) { f.d->world.emplace_back(); });
  drawn("drawings over it", [](Frame&) {});
  refused("a view that a surface shows", [](Frame& f) { f.draw.maps.emplace_back().view = std::make_shared<scene::ViewUse>(); });
  refused("a view that a surface shows", [](Frame& f) {  // read by what makes the numbers of its shape
    auto maker = std::make_shared<scene::ShaderCall>();
    maker->textures.emplace_back().view = std::make_shared<scene::ViewUse>();
    auto made = std::make_shared<scene::MadeField>();
    made->maker = maker;
    f.draw.kind = scene::Draw3::Kind::Kernel, f.draw.kernel.textures = {{.field = made}}, f.draw.kernel.texture_count = 1;
  });
  drawn("a view that a drawing over it shows", [](Frame& f) { f.d->maps.emplace_back(); });
  refused("drawings that move over 3D that moves", [](Frame& f) { f.d->overlay.resize(2), f.draw.model = {at(0), at(1)}; });
}

TEST(AllLight, SaysOfEveryPartOfTheScene) {
  Scene3 none;
  auto& [lamps, sky, fill, sent, picture, origin, runs, draw_count, cards, cutters, draw_lamps, lamps_of, densities, lines, air_look, air_exposure, middle, hash] = none;
  (void)lamps, (void)sky, (void)fill, (void)picture, (void)runs, (void)cards, (void)cutters, (void)densities, (void)lines;
  // Which lamps are whose goes to the shader; what surfaces send on it finds itself; the air's look and the middle are of what is refused.
  (void)sent, (void)origin, (void)draw_count, (void)draw_lamps, (void)lamps_of, (void)air_look, (void)air_exposure, (void)middle, (void)hash;
  drawn("a thing", [](Frame&) {});
  drawn("lamps", [](Frame& f) { with_lamps(f, 3); });
  refused("a lamp that stands in a thing beside more than 64 lamps", [](Frame& f) { with_lamps(f, 65), f.scene.lamps[0].stands_in = {0}; });
  drawn("a sky", [](Frame& f) { f.scene.sky.values[0].overhead = {1, 1, 1}; });
  refused("a fill light", [](Frame& f) { f.scene.fill.values[0].color = {1, 1, 1}; });
  refused("a sky that is a picture", [](Frame& f) { f.scene.picture.emplace(); });
  refused("cards in the world", [](Frame& f) { f.scene.cards.emplace_back(); });
  refused("cards in the world", [](Frame& f) { f.scene.cards.emplace_back().layer.emplace(); });
  refused("lines or points in space", [](Frame& f) { f.scene.lines.emplace_back(); });
  for (int kind = 0; kind <= int(scene::Density::Kind::Point); ++kind)
    refused("light or mist in the air", [&](Frame& f) { f.scene.densities.emplace_back().kind = scene::Density::Kind(kind); });
  const auto cut = [](Frame& f, std::vector<scene::Pose> place) { f.scene.cutters.push_back({schema::CutterShape::HalfSpace, std::move(place)}), f.draw.cut_by = {0}, f.draw.body = true; };
  drawn("a cut", [&](Frame& f) { cut(f, {at(0)}); });
  drawn("a cut that moves with its thing", [&](Frame& f) { cut(f, {at(0), at(1)}), f.draw.model = {at(0), at(1)}; });
  refused("a cut that moves through a thing", [&](Frame& f) { cut(f, {at(0), at(1)}); });
}

TEST(AllLight, SaysOfEveryPartOfAThing) {
  Draw3 none;
  auto& [kind, mesh, kernel, shape, model, material, color_by, maps, cut, shader, copied_, lines, layers, vertex_colors, translucent, domain, double_sided, casts_shadows, glass, cut_by, body, joint,
         cut_color, cut_shader, cut_light, in_body, exact, marks, marks_room, sheet, shared_fade, inside_of, skin, fleeting, clear, entity] = none;
  auto& [base_color, metalness, roughness, emission, specular, throws, through, through_color, through_own, in_air] = none.material;
  // The kinds, the places and the plain look: below, or as every thing has them. Of a cut thing's faces each is a thing by itself.
  (void)kind, (void)mesh, (void)kernel, (void)shape, (void)model, (void)material, (void)color_by, (void)maps, (void)cut, (void)shader, (void)copied_, (void)lines, (void)layers, (void)vertex_colors,
      (void)translucent, (void)domain, (void)double_sided, (void)casts_shadows, (void)glass, (void)cut_by, (void)body, (void)joint, (void)cut_color, (void)cut_shader, (void)cut_light, (void)in_body, (void)exact, (void)marks, (void)marks_room, (void)sheet, (void)shared_fade, (void)inside_of, (void)skin, (void)fleeting, (void)clear, (void)entity;
  (void)base_color, (void)metalness, (void)roughness, (void)emission, (void)specular, (void)throws, (void)through, (void)through_color, (void)through_own, (void)in_air;  // the last is 0 with all light

  EXPECT_EQ(refusal(*made([](Frame& f) { f.draw.model = {at(0), at(3)}; })), "") << "one that moves";
  drawn("one that is shown as it is", [](Frame& f) { f.draw.domain = schema::RadiometricDomain::DisplayReferred, f.draw.casts_shadows = false; });
  drawn("glass", [](Frame& f) { f.draw.translucent = f.draw.glass = true, f.draw.material.base_color[3] = .3f; });
  drawn("a colour at each corner", [](Frame& f) { f.draw.vertex_colors = true; });
  refused("a see-through surface with a colour at each corner", [](Frame& f) { f.draw.vertex_colors = f.draw.translucent = true; });
  drawn("a colour by its number", [](Frame& f) { f.draw.color_by.emplace().stops = scene::make_stop_list({{0, {0, 0, 0, 1}}, {1, {1, 1, 1, 1}}}, schema::Interpolation::Encoded, false); });
  drawn("a glow", [](Frame& f) { f.draw.material.emission = {1, 1, 1}; });
  refused("a glow that lights other things more or less than it shines", [](Frame& f) { f.draw.material.emission = {1, 1, 1}, f.draw.material.throws = 0; });
  for (int k = 0; k <= int(schema::SurfaceMapKind::Specular); ++k)
    drawn("an image", [&](Frame& f) { f.draw.maps.emplace_back().kind = schema::SurfaceMapKind(k); });
  for (const auto k : {schema::SurfaceMapKind::Translucency, schema::SurfaceMapKind::TranslucentColor})
    drawn("a thin sheet that light goes through", [&](Frame& f) { f.draw.material.through = .5f, f.draw.maps.emplace_back().kind = k; });
  refused("a coat, a sheen or a gloss", [](Frame& f) { f.draw.layers = std::make_shared<const scene::SurfaceLayers>(); });  // of which the later images are
  refused("a clear solid", [](Frame& f) { f.draw.clear.emplace(); });
  const auto wears = [](Frame& f, schema::ShaderPoint point) {
    auto call = std::make_shared<scene::ShaderCall>();
    call->point = point, f.draw.shader = std::move(call);
  };
  drawn("a surface with a shader of the package", [&](Frame& f) { wears(f, schema::ShaderPoint::SurfaceMaterial); });
  drawn("a cut face with a matter of the package", [&](Frame& f) { wears(f, schema::ShaderPoint::Matter); });
  refused("a surface that a shader paints", [&](Frame& f) { wears(f, schema::ShaderPoint::PaintedSurface); });

  const auto formula = [](Frame& f, std::vector<float> leaves) { f.draw.kind = Draw3::Kind::Kernel, f.draw.kernel = {named(9), {1, 2, 3}, 1, std::move(leaves), 5, 4, {0, 1, 0, 1}, 0, {}}; };
  drawn("a formula's surface", [&](Frame& f) { formula(f, {1}); });
  refused("a surface that changes its shape while the shutter is open", [&](Frame& f) { formula(f, {1, 2}); });
  refused("something painted onto a surface", [](Frame& f) { f.draw.marks.push_back({std::make_shared<const scene::Mark>(), {{}}, false}); });
  refused("lines on a surface", [&](Frame& f) { formula(f, {1}), f.draw.lines.emplace(); });
  const auto posed = [](Frame& f, std::size_t steps) {
    auto s = std::make_shared<scene::Shape>();
    s->mesh = named(3), s->samples = {named(4)}, s->rest = named(4), s->at.resize(steps), s->points = s->vertices = 3, s->triangles = 1;
    f.draw.kind = Draw3::Kind::Shape, f.draw.shape = s;
  };
  drawn("a mesh whose points are data over time", [&](Frame& f) { posed(f, 1); });
  refused("a surface that changes its shape while the shutter is open", [&](Frame& f) { posed(f, 2); });
}

TEST(AllLight, SaysOfEveryPartOfACopy) {
  scene::Copied none;
  auto& [places, child, below, looks, own, params, triangles, thins] = none;
  (void)places, (void)child, (void)below, (void)looks, (void)triangles, (void)params;  // the last with a shader alone
  (void)thins;  // all are drawn here: fewer and larger ones stand for them where a picture is made fast
  static_assert(std::tuple_size_v<std::remove_reference_t<decltype(own)>> == 5, "a copy has more of its own than its colour, metalness, roughness, glow and opacity: met.slang's OwnLook, or refusal()");
  for (U k = 0; k < 4; ++k) {
    const auto d = made([&](Frame& f) { const auto c = copied(); c->own[k] = 0, f.draw.copied = c; });
    EXPECT_EQ(refusal(*d), "") << k;
  }
  refused("copies that give their shader numbers of their own", [](Frame& f) {
    const auto c = copied();
    c->own[0] = 0, f.draw.copied = c, f.draw.shader = std::make_shared<const scene::ShaderCall>();
  });
  refused("copies that have an opacity of their own", [](Frame& f) { const auto c = copied(); c->own[4] = 0, f.draw.copied = c, f.draw.translucent = true; });
}

}  // namespace
}  // namespace palladion::render::traced
