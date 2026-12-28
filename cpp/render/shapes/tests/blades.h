// Blades that are copied for the rows of a table, each bent by its own row (eval::RowForms), and the same as as many nodes, each bent by
// numbers of its own: over a floor, under a sun, a panel and a sky.
#pragma once
#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include "block_build.h"
#include "palladion/render/shapes/shapes.h"
#include "palladion/scene/frame_program.h"
#include "table_build.h"

namespace palladion::render::shapes::testing::blades {
namespace S = schema;
namespace st = shapes::testing;
using eval::E;
using eval::test::constant;
using eval::test::expr;
using eval::test::Kind;
using P = schema::PropertyId;

inline constexpr std::uint32_t kRows = 40;
inline constexpr std::int64_t kFrames = 4;
inline constexpr std::uint32_t kAcross = 4, kUp = 24;
#ifdef __APPLE__
inline constexpr bool kLit = false;  // panels, and a blurred frame from two views, are Vulkan's alone (source::Parts)
#else
inline constexpr bool kLit = true;
#endif

struct Row {
  float at[3], turn, size, lean, phase;
  std::uint32_t which;
};
// What the blades of a film are and how they bend.
struct Way {
  bool copies = true;   // or a node for each
  bool sways = true;    // each has a phase of its own, and goes with the time; else a few leans say all of it
  bool alike = false;   // all lean and sway as one, and the bend of what is copied reads no row
  bool mirror = false;  // the floor is a polished one
  bool fill = true;     // a light from everywhere, which paths that are followed to their end don't take
  bool travel = false;  // a place by a formula of time, which keeps its rows as instances even under a still shutter
  bool perforated = false;  // an image cuts holes in the blades
  bool changes = false;     // a row shows a different child, or neither
  bool tinted = false;      // each blade has a colour of its own
  double fast = 5;      // how fast they sway
};
struct Film : eval::test::Rows {
  std::shared_ptr<st::Blobs> blobs = std::make_shared<st::Blobs>();
  std::vector<Row> rows;
  Way way;
  std::uint32_t holes = 0, tint_table = 0;

  std::uint32_t mesh(std::uint32_t parent, S::SurfaceSourceUnion source, S::ValueUnion color) {
    S::SurfaceT s;
    s.source = std::move(source), s.double_sided = true;
    S::NodeKindUnion k;
    k.Set(std::move(s));
    const auto n = add(std::move(k), parent, "Mesh", S::Embedding::Inherit, S::RadiometricDomain::SceneReferred);
    base(n, P::BaseColor, std::move(color));
    return n;
  }
  void floor() {
    S::MeshResourceT m;
    m.data = std::make_unique<S::ResourceRef>(ref(eval::test::mesh_data({-8, -6, 0, 8, -6, 0, 8, 6, 0, -8, 6, 0}, {0, 1, 2, 0, 2, 3})));
    S::SurfaceSourceUnion u;
    u.Set(std::move(m));
    const auto n = mesh(0, std::move(u), constant({.6, .6, .6}));
    if (way.mirror) base(n, P::Metalness, constant({1})), base(n, P::Roughness, constant({.02}));
  }
  /// What a row says stands where neither the numbers of one thing nor the time can be worked out with it ahead of the points, so that each
  /// point is the same to the bit whether a row or a constant says it. A blade a unit high, whose points are its own at rest, hollow across; its tip goes along x by what `lean` says, and it waves with `phase`.
  std::uint32_t blade(std::uint32_t parent, E lean, E phase, std::array<double, 3> color) {
    st::Mesh m = st::grid(kAcross, kUp);
    st::Sample flat;
    flat.place_form = ir::PlaceForm::Floats;
    for (std::uint32_t i = 0; i < m.points; ++i) {
      const double u = 2. * (i % (kAcross + 1)) / kAcross - 1, v = double(i / (kAcross + 1)) / kUp;
      if (holes) m.uvs.insert(m.uvs.end(), {float(.5 + .5 * u), float(v)});
      flat.places.push_back({.09 * u * (1 - .8 * v), .05 * u * u, v});
    }
    auto raw = st::block(flat);
    const std::uint64_t bytes = raw.size();
    std::string why;
    const auto head = *ir::shape_head(raw, bytes, why);
    const ir::Hash name = blobs->add(std::move(raw));
    if (pkg->blobs.empty()) {
      auto blob = std::make_unique<S::BlobT>();
      blob->digest = std::make_unique<S::BlobDigest>(S::BlobHashAlgorithm::Sha256, flatbuffers::make_span(name.bytes)), blob->size = bytes, blob->role = "shape";
      pkg->blobs.push_back(std::move(blob));
    }
    S::SampledMeshT s;
    auto of = std::make_unique<S::ShapeSampleT>();
    of->low = std::make_unique<S::Vec3>(head.low[0], head.low[1], head.low[2]), of->high = std::make_unique<S::Vec3>(head.high[0], head.high[1], head.high[2]);
    s.samples.push_back(std::move(of));
    if (holes) s.uv_area = 9;
    s.mesh = std::make_unique<S::ResourceRef>(ref(m.bytes())), s.sample_step = eval::kFlicksPerSecond;
    S::SurfaceSourceUnion u;
    u.Set(std::move(s));
    const auto n = mesh(parent, std::move(u), way.tinted ? expr({b.column(reads(tint_table, 6, 0)).id, b.column(reads(tint_table, 6, 1)).id, b.column(reads(tint_table, 6, 2)).id})
                                                        : constant({color[0], color[1], color[2]}));
    if (holes) {
      auto map = std::make_unique<S::SurfaceMapT>();
      map->kind = S::SurfaceMapKind::Cut, map->paint = std::make_unique<S::PaintUseT>(), map->paint->node = holes;
      auto& surface = *pkg->composition->nodes[n]->kind.AsSurface();
      surface.maps.push_back(std::move(map)), surface.cut = .5;
    }
    base(n, P::SampleTime, constant({0}));
    const E x = b.param(0), y = b.param(1), z = b.param(2);
    auto& bend = pkg->composition->nodes[n]->kind.AsSurface()->bend = std::make_unique<S::ExprRefT>();
    E along = x + z * z * lean;
    if (way.sways) along = along + .25 * z * sin(way.fast * b.time() + 2.0 * z + phase);
    bend->outputs = {along.id, (y + z * z * z * lean * .3).id, z.id};
    return n;
  }
  /// The two things that are copied: a blade, and a taller one that lets light by, off to the side.
  void thing(std::uint32_t parent, std::uint32_t which, E lean, E phase) {
    if (!which) return void(blade(parent, lean, phase, {.3, .6, .2}));
    const auto g = group(parent);
    base(g, P::Translation, constant({.1, 0, 0})), base(g, P::Scale, constant({1.5, 1, 1.25}));
    base(blade(g, lean, phase, {.8, .4, .2}), P::Opacity, constant({.5}));
  }

  std::shared_ptr<const scene::OpenedScene> open(Way w) {
    way = w;
    const float leans[] = {-.375f, 0, .25f, .5f};
    for (std::uint32_t i = 0; i < kRows; ++i)
      rows.push_back({{-2.75f + .75f * float(i % 8), -1.5f + .75f * float(i / 8) + .125f * float(i % 3), 0}, .375f * float(i), 1 + .0625f * float(i % 5), w.alike ? .25f : leans[i * 7 % 4], w.alike ? 0 : .4375f * float(i), i % 3 == 2});
    if (way.perforated) {
      std::vector<std::uint8_t> texels;
      for (int i = 0; i < 48; ++i) texels.insert(texels.end(), {255, 255, 255, std::uint8_t((i % 4 + i / 4) % 3 ? 255 : 0)});
      S::ImagePaintT image;
      image.data = std::make_unique<S::ResourceRef>(ref(eval::test::image_data(4, 12, texels)));
      S::NodeKindUnion k;
      k.Set(std::move(image));
      holes = add(std::move(k), 0, "ImagePaint");
    }
    const auto eye = camera();
    // From above and before them, so that they stand before the floor and their shadows lie on it.
    base(eye, P::Translation, constant({0, -6.5, 5})), base(eye, P::Rotation, constant({std::sin(.46), 0, 0, std::cos(.46)}));
    base(eye, P::ExposureEv100, constant({0}));
    const auto sun = light();
    base(sun, P::Illuminance, constant({2})), base(sun, P::Rotation, constant({std::sin(.3), 0, 0, std::cos(.3)}));
    if (kLit) {
      const auto lamp = light(0, S::LightKind::Rectangle);
      auto& l = *pkg->composition->nodes[lamp]->kind.AsLight();
      l.width = 1, l.height = 1;
      base(lamp, P::Translation, constant({1, 1, 6})), base(lamp, P::Power, constant({150}));
    }
    const auto sky = light(0, S::LightKind::Sky);
    base(sky, P::LightColor, constant({.4, .6, 1})), base(sky, P::HorizonColor, constant({.7, .8, 1})), base(sky, P::GroundColor, constant({.3, .3, .3}));
    base(sky, P::Illuminance, constant({1}));
    if (way.fill) base(light(0, S::LightKind::Fill), P::Illuminance, constant({.3}));
    floor();
    t().root = frames(kFrames);
    if (way.copies) {
      const auto of = table(kRows);
      std::vector<float> at, turn, size, lean, phase, which;
      for (const Row& r : rows)
        at.insert(at.end(), r.at, r.at + 3), turn.insert(turn.end(), {0, 0, std::sin(r.turn), std::cos(r.turn)}), size.push_back(r.size), lean.push_back(r.lean), phase.push_back(r.phase), which.push_back(float(r.which));
      constants(of, "at", Kind::Place, 3, at), constants(of, "turn", Kind::Turn, 4, turn), constants(of, "size", Kind::Number, 1, size);
      constants(of, "lean", Kind::Number, 1, lean), constants(of, "phase", Kind::Number, 1, phase);
      if (way.changes) {
        column(of, "which", Kind::Whole, 1, S::ColumnSource::Sampled);
        for (std::uint32_t frame = 0; frame < kFrames; ++frame) {
          std::vector<double> child;
          for (std::uint32_t r = 0; r < kRows; ++r) child.push_back((r + frame) % 4 == 0 ? 2 : (r + frame) % 2);
          samples(of, {child});
        }
        // One change within the shutter of the second frame, as well as between frames.
        along(of, min(1.5 * b.time(), b.constant(3. / 24)));
      } else constants(of, "which", Kind::Whole, 1, which);
      S::CopiesT c;
      c.table = of, c.place = 0, c.turn = 1, c.size = 2, c.which = 5;
      if (way.tinted) {
        tint_table = of;
        std::vector<float> tint;
        for (std::uint32_t r = 0; r < kRows; ++r) tint.insert(tint.end(), {.02f + .3f * float(r % 4), .9f - .4f * float(r % 3), .04f * float(r % 13)});
        constants(of, "tint", Kind::Color, 3, tint);
      }
      if (way.travel) {
        // Just like the planted ones for the first second, and after that they fly apart.
        formula(of, "flight", {b.column(reads(of, 0, 0)) + b.param(0) * max(b.time() - 1., b.constant(0)),
                               b.column(reads(of, 0, 1)), b.column(reads(of, 0, 2))}, Kind::Place);
        c.place = way.tinted ? 7 : 6;
      }
      S::NodeKindUnion u;
      u.Set(std::move(c));
      const auto n = add(std::move(u), 0, "Copies");
      for (const std::uint32_t k : {0u, 1u}) {
        const auto says = [&](std::uint32_t column, float all) { return way.alike ? b.constant(all) : b.column(reads(of, column)); };
        thing(n, k, says(3, rows[0].lean), way.sways ? says(4, rows[0].phase) : b.constant(0));
      }
    } else {
      for (const Row& r : rows) {
        const auto n = group();
        base(n, P::Translation, constant({r.at[0], r.at[1], r.at[2]})), base(n, P::Rotation, constant({0, 0, std::sin(r.turn), std::cos(r.turn)})), base(n, P::Scale, constant({r.size, r.size, r.size}));
        thing(n, r.which, b.constant(r.lean), b.constant(way.sways ? r.phase : 0));
      }
    }
    const auto built = eval::test::build(*this, {}, blobs.get());
    EXPECT_TRUE(built);
    ir::Diagnostics d;
    auto o = built ? scene::OpenedScene::open(built->file, d) : nullptr;
    EXPECT_TRUE(o) << eval::test::messages(d);
    return o;
  }
};

}  // namespace palladion::render::shapes::testing::blades
