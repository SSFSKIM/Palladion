// The scene's nodes on a GPU that has rays: whatever way a frame builds them, rays meet what the CPU finds in the
// frame's description.
#include <atomic>
#include <mutex>
#include <random>
#include <set>

#include "block_build.h"
#include "oracle.h"
#include "palladion/render/loop/engine.h"
#include "palladion/render/patches/chooser.h"
#include "scenes.h"
#include "table_build.h"

namespace palladion::render::rays::test {
namespace {
namespace tk = gpu::testkit;

scene::Mat4 turned(float angle, float x, float y, float z, float size = 1, float mirror = 1) {
  const float c = std::cos(angle) * size, s = std::sin(angle) * size;
  return {mirror * c, mirror * s, 0, 0, -s * .8f, c * .8f, .6f * size, 0, s * .6f, -c * .6f, .8f * size, 0, x, y, z, 1};
}

/// Movers, stills, glass over glass, a mesh in both ways, a mirrored one, one that lies past another's edge, and surfaces
/// that stand still or bend.
std::shared_ptr<const scene::FrameDescription> crowd(U steps, U around = 33, U along = 17) {
  const auto moving = [&](float turn, float x, float y, float z, float size, float mirror = 1) {
    std::vector<scene::Mat4> out;
    for (U k = 0; k < steps; ++k) out.push_back(turned(turn + .07f * float(k), x + .11f * float(k), y, z - .05f * float(k), size, mirror));
    return out;
  };
  std::vector<scene::Draw3> draws{draw(meshes().cube, {turned(.4f, -1.8f, .4f, 0, 1.2f)}),
                                  draw(meshes().cube, moving(1.1f, 1.1f, -.6f, -.7f, 1.4f, -1)),
                                  draw(meshes().fan, moving(.2f, 0, 0, 1.2f, 3.1f)),
                                  draw(meshes().cube, moving(.3f, .1f, .2f, 2.6f, .8f), true),
                                  draw(meshes().cube, {turned(.9f, -.4f, -.3f, 3.4f, .7f)}, true),
                                  draw(meshes().hills, {turned(.15f, .2f, -.3f, -1, 4.4f)}),
                                  draw(meshes().hills, moving(.6f, -3, 1, 2, 1.1f), true), ring(steps, .1f, around, along), ring(1)};
  const auto turning = moving(.5f, 2.5f, 1.5f, 1, .9f);
  draws.back().model.assign(turning.begin(), turning.end());
  // The parts of one still thing and of one moving, among them one mesh twice and one that casts nothing.
  for (const auto& model : {std::vector{turned(.7f, 1.6f, 1.2f, .3f, 1.3f)}, moving(.4f, -1.2f, -1.4f, .6f, 1.1f)})
    for (const auto& mesh : {meshes().fan, meshes().cube, meshes().hills, meshes().cube}) draws.push_back(draw(mesh, model));
  draws[11].casts_shadows = false;
  draws[1].casts_shadows = false;
  return frame(std::move(draws));
}

/// Asks the scene as `w` builds it, and holds it to the CPU's answer.
void expect_the_scene(World& w, const std::shared_ptr<const scene::FrameDescription>& d, const std::string& how) {
  SCOPED_TRACE(how);
  Rays rays(7);
  const auto first = rays.from_camera(*d->view, 2000);
  w.ask->rays = first;
  ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d), 0, true));
  const Oracle oracle(d, resources(), w.ask->streams, w.steps);
  const auto met = oracle.ask(first);
  Compared c = compare(first, w.ask->hits, met, slack_of(w.d));
  EXPECT_EQ(c.wrong, 0u) << c.first;
  EXPECT_LT(c.at_edges, c.rays / 20);
  EXPECT_GT(c.met, c.rays / 8);
  EXPECT_GT(c.glass, c.rays / 100);
  w.ask->rays = rays.onward(first, met, {.3, .5, .8});
  ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d), 1, true));
  c = compare(w.ask->rays, w.ask->hits, oracle.ask(w.ask->rays), slack_of(w.d));
  EXPECT_EQ(c.wrong, 0u) << c.first;
  EXPECT_LT(c.at_edges, c.rays / 20);
  EXPECT_GT(c.met, c.rays / 20);
  std::printf("[rays] %s: %u rays onward, %u met, %u through glass, %u at edges\n", how.c_str(), c.rays, c.met, c.glass, c.at_edges);
}

#define PLD_RAYS_OPEN(dev)                                                          \
  gpu::DeviceOptions dev##Options = tk::options();                                  \
  dev##Options.rays = true;                                                         \
  PLD_GPU_OPEN(dev, dev##Options);                                                  \
  if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());

TEST(SceneRaysGpu, RaysMeetWhatTheDescriptionHasHoweverItIsBuilt) {
  PLD_RAYS_OPEN(dev);
  std::printf("[rays] device %s\n", tk::validationTag(*dev).c_str());
  for (const U steps : {1u, 4u, 8u, 16u}) {
    World w(*dev, nullptr, steps);
    ASSERT_NO_FATAL_FAILURE(w.open());
    const auto d = crowd(steps);
    const std::string s = std::to_string(steps) + " steps";
    ASSERT_NO_FATAL_FAILURE(expect_the_scene(w, d, s + ", published"));
    EXPECT_EQ(w.attempts.size(), 1u) << "the second frame has nothing to find out";
    w.resolver.forget();
    w.chooser.name = kRebuilt;
    ASSERT_NO_FATAL_FAILURE(expect_the_scene(w, d, s + ", published again, surfaces rebuilt"));
    w.resolver.forget();
    w.resolver.policy = [](const ProductRequest&) { return Answer::Keep; };
    ASSERT_NO_FATAL_FAILURE(expect_the_scene(w, d, s + ", kept, surfaces rebuilt"));
    w.chooser.name = kRefitted;
    ASSERT_NO_FATAL_FAILURE(expect_the_scene(w, d, s + ", kept, surfaces refitted"));
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A large surface's structures are refitted from a flat grid's, which no frame has a say in.
TEST(SceneRaysGpu, RaysMeetALargeSurfaceHoweverItIsBuilt) {
  PLD_RAYS_OPEN(dev);
  for (const U steps : {1u, 8u}) {
    World w(*dev, nullptr, steps);
    ASSERT_NO_FATAL_FAILURE(w.open());
    const auto d = crowd(steps, 97, 65);
    ASSERT_GE(96u * 64u, kSheetFrom);
    for (const char* way : {kRefitted, kRebuilt}) {
      w.chooser.name = way;
      ASSERT_NO_FATAL_FAILURE(expect_the_scene(w, d, std::to_string(steps) + " steps, " + way));
      w.resolver.forget();
    }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// One that is cut by the picture likewise, from a structure of patches in a plane that has room for more than it has.
TEST(SceneRaysGpu, RaysMeetASurfaceCutByThePicture) {
  PLD_RAYS_OPEN(dev);
  for (const U steps : {1u, 8u}) {
    World w(*dev, nullptr, steps);
    ASSERT_NO_FATAL_FAILURE(w.open());
    auto draws = std::vector<scene::Draw3>();
    const auto grids = crowd(steps);
    for (U i = 0; i < grids->scene3->draw_count; ++i) {
      draws.push_back(grids->scene3->draw(i));
      if (draws.back().kind == scene::Draw3::Kind::Kernel) draws.back().kernel.bases = {4, 1};
    }
    for (const std::uint32_t height : {40u, 2000u}) {
      const auto d = patches::by_the_picture(frame(draws), resources().bytes(), {height});
      std::vector<Sheet> sheets;
      for (const auto& p : Casters::of(d, steps)->parts) sheets.insert(sheets.end(), p.sheets.begin(), p.sheets.end());
      ASSERT_FALSE(sheets.empty());
      EXPECT_TRUE(std::ranges::all_of(sheets, [](const Sheet& s) { return s.patches && s.room() >= s.patches && 4 * s.room() <= 5 * std::max(s.patches, 13u); }));
      EXPECT_EQ(height == 2000, 256 * sheets[0].patches >= kSheetFrom);
      for (const char* way : {kRefitted, kRebuilt}) {
        w.chooser.name = way;
        ASSERT_NO_FATAL_FAILURE(expect_the_scene(w, d, std::to_string(steps) + " steps, " + std::to_string(sheets[0].patches) + " patches, " + way));
        w.resolver.forget();
      }
    }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A mesh whose points are data over time is met at each moment where the plain mesh is that has its points then: small ones of one
// node, one large enough to be refitted from its structure at rest, and one that holds still.
TEST(SceneRaysGpu, RaysMeetPosedMeshesWhereTheirPointsAre) {
  PLD_RAYS_OPEN(dev);
  namespace st = shapes::testing;
  auto blobs = std::make_shared<st::Blobs>();
  std::map<ir::Hash, std::vector<std::uint8_t>> own;
  const regions::ResourceFn both = [&](const ir::Hash& h) { return own.contains(h) ? std::span<const std::uint8_t>(own.at(h)) : meshes()(h); };
  const auto wave = [](const st::Mesh& m, U across, U down, double at) {
    st::Sample s;
    s.place_form = ir::PlaceForm::Floats, s.speed_form = ir::SpeedForm::Floats;
    for (U i = 0; i < m.points; ++i) {
      const double x = 2. * (i % (across + 1)) / across - 1, y = 2. * (i / (across + 1)) / down - 1, a = 4 * x + 6 * at;
      s.places.push_back({x + at, y, .4 * std::sin(a) * std::cos(3 * y)}), s.speeds.push_back({1, 0, 2.4 * std::cos(a) * std::cos(3 * y)});
    }
    return s;
  };
  const auto shape = [&](const st::Mesh& m, const std::vector<st::Sample>& samples, std::vector<scene::Shape::At> at) {
    scene::Shape s;
    const auto raw = m.bytes();
    s.mesh = ir::blake3(raw), own[s.mesh] = raw;
    for (const auto& k : samples) s.samples.push_back(blobs->add(st::block(k)));
    s.at = std::move(at), s.middle = s.at[0], s.step = .5f, s.carried = true;
    s.points = m.points, s.vertices = m.vertex_count(), s.triangles = U(m.indices.size() / 3);
    s.rest = blobs->add(st::block(samples[0]));
    return s;
  };
  const st::Mesh small = st::grid(24, 24), large = st::grid(90, 70);
  ASSERT_GE(large.indices.size() / 3, shapes::kRestFrom);
  for (const U steps : {1u, 4u}) {
    SCOPED_TRACE(std::to_string(steps) + " steps");
    World w(*dev, nullptr, steps);
    w.blobs = blobs;
    ASSERT_NO_FATAL_FAILURE(w.open());
    std::vector<scene::Shape::At> along;
    for (U k = 0; k < steps; ++k) along.push_back({0, 1, (float(k) + .5f) / float(steps)});
    const std::vector<std::pair<scene::Shape, const st::Mesh*>> of{
        {shape(small, {wave(small, 24, 24, 0), wave(small, 24, 24, .5)}, along), &small},
        {shape(large, {wave(large, 90, 70, 0), wave(large, 90, 70, .5)}, along), &large},
        {shape(small, {wave(small, 24, 24, 1)}, {{0, 0, 0}}), &small},
        {shape(small, {wave(small, 24, 24, .5), wave(small, 24, 24, 0)}, along), &small}};
    const std::vector<scene::Mat4> places{turned(.4f, -2.2f, .9f, 0, 1.2f), turned(.2f, .8f, -.4f, -1, 1.9f), turned(1.f, 1.9f, 1.3f, 1, .9f), turned(.7f, -1.5f, -1.3f, .5f, 1.1f, -1)};
    std::vector<scene::Draw3> posed;
    for (std::size_t i = 0; i < of.size(); ++i) {
      posed.push_back(draw(of[i].first.mesh, {places[i]}, i == 3));
      posed[i].kind = scene::Draw3::Kind::Shape, posed[i].shape = std::make_shared<const scene::Shape>(of[i].first);
    }
    posed.push_back(draw(meshes().cube, {turned(.3f, 0, 0, 2, .5f)}));
    const auto shown = frame(posed);
    for (const bool kept : {false, true}) {
      w.resolver.forget();
      w.resolver.policy = kept ? std::function<Answer(const ProductRequest&)>([](const ProductRequest&) { return Answer::Keep; }) : nullptr;
      for (U k = 0; k < steps; ++k) {
        SCOPED_TRACE((kept ? "kept, step " : "published, step ") + std::to_string(k));
        std::vector<scene::Draw3> plain = posed;
        for (std::size_t i = 0; i < of.size(); ++i) {
          const scene::Shape& s = of[i].first;
          std::vector<double> p;
          for (const st::Vertex& v : st::posed(*of[i].second, s, s.at[std::min<std::size_t>(k, s.at.size() - 1)], *blobs))
            for (const double x : v.place) p.push_back(float(x));
          flatbuffers::FlatBufferBuilder fb;
          fb.Finish(schema::CreateMeshDataDirect(fb, &p, nullptr, nullptr, &of[i].second->indices));
          const std::span<const std::uint8_t> raw(fb.GetBufferPointer(), fb.GetSize());
          const auto name = ir::blake3(raw);
          own[name].assign(raw.begin(), raw.end());
          plain[i].kind = scene::Draw3::Kind::Mesh, plain[i].mesh = name, plain[i].shape = nullptr;
        }
        auto rays = Rays(5).from_camera(*shown->view, 6000);
        U moment = 0;
        while (moment_step(moment, steps) != k) ++moment;
        for (Ray& r : rays) r.mask = 1u << moment;
        w.ask->rays = rays;
        ASSERT_NO_FATAL_FAILURE(w.frame(shown, both, formulas(shown)));
        const std::vector<Hit> got = w.ask->hits;
        const auto beside = frame(plain);
        ASSERT_NO_FATAL_FAILURE(w.frame(beside, both, formulas(beside)));
        std::array<U, 6> met{};
        U other = 0;
        for (std::size_t r = 0; r < got.size(); ++r) {
          const Hit &a = got[r], &b = w.ask->hits[r];
          ++met[a.draw];
          other += a.draw != b.draw || a.layers != b.layers || std::abs(a.at - b.at) > 1e-4f * std::max(1.f, b.at);
        }
        std::printf("[rays] posed, %u steps, step %u: of %zu rays %u, %u and %u met one, %u met otherwise than plain meshes\n", steps, k, got.size(), met[1], met[2], met[3], other);
        for (const U i : {1, 2, 3, 5}) EXPECT_GT(met[i], 50u) << i;
        EXPECT_LE(other, got.size() / 500);  // rays by an edge
      }
    }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Together under one matrix, meshes are met to the bit where each is met alone: so a thing that leaves such a group, or
// joins it, changes nothing that rays find of the others or of it.
TEST(SceneRaysGpu, AGroupIsMetWhereItsPartsAre) {
  PLD_RAYS_OPEN(dev);
  World w(*dev, nullptr, 8);
  ASSERT_NO_FATAL_FAILURE(w.open());
  std::vector<scene::Mat4> moving;
  for (U k = 0; k < 8; ++k) moving.push_back(turned(.3f + .02f * float(k), .13f, .07f * float(k), -.4f, 1.7f));
  const std::vector<ir::Hash> things{meshes().hills, meshes().cube, meshes().fan};
  std::vector<scene::Draw3> draws;
  for (const auto& m : things) draws.push_back(draw(m, moving));
  const auto all = frame(draws);
  ASSERT_EQ(Casters::of(all, 8)->parts.size(), 1u);
  w.ask->rays = Rays(5).from_camera(*all->view, 20000);
  ASSERT_NO_FATAL_FAILURE(w.frame(all, resources(), formulas(all)));
  const std::vector<Hit> together = w.ask->hits;
  std::vector<Hit> nearest(together.size());
  for (U k = 0; k < draws.size(); ++k) {
    const auto one = frame({draws[k]});
    ASSERT_NO_FATAL_FAILURE(w.frame(one, resources(), formulas(one)));
    for (std::size_t r = 0; r < nearest.size(); ++r)
      if (const Hit& h = w.ask->hits[r]; h.draw && (!nearest[r].draw || h.at < nearest[r].at)) nearest[r] = {k + 1, h.at};
  }
  U met = 0, other = 0, tied = 0;
  for (std::size_t r = 0; r < nearest.size(); ++r) {
    met += together[r].draw != 0;
    other += (together[r].draw != 0) != (nearest[r].draw != 0) || std::memcmp(&together[r].at, &nearest[r].at, 4) != 0;
    tied += together[r].draw != nearest[r].draw;
  }
  std::printf("[rays] of %zu rays %u meet a group of %zu, %u of them elsewhere than its parts alone, %u another part at the same place\n",
              nearest.size(), met, draws.size(), other, tied);
  EXPECT_GT(met, 2000u);
  EXPECT_EQ(other, 0u);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Copies for the rows of a table are met where the same things are, each drawn by itself: those that move, that show
// something else at some steps, that are mirrored, that have no thickness, and those that light goes through. And of a frame described
// at two moments, where those tell that they are at each of eight.
TEST(SceneRaysGpu, CopiesAreMetWhereSuchThingsAre) {
  PLD_RAYS_OPEN(dev);
  namespace table = eval::test;
  namespace S = schema;
  for (const char* how : {"standing", "moving", "between", "changing child"}) {
    SCOPED_TRACE(how);
    const bool two = how[0] == 'b', moving = two || how[0] == 'm', changing = how[0] != 's';
    const U steps = two ? 2 : 8, samples = two ? 4 : changing ? 2 : 1;
    const U kRows = moving ? 150 : 432;
    struct Field : table::Rows {
      U table, copies;
    } field;
    std::mt19937 rng(3);
    std::uniform_real_distribution<double> u(-1, 1);
    field.table = field.Rows::table(kRows);
    std::vector<float> size;
    std::vector<double> place(3 * kRows), turn, which(kRows);
    for (U r = 0; r < kRows; ++r) {
      double q[4], n = 0;
      for (double& x : q) x = u(rng), n += x * x;
      for (const double x : q) turn.push_back(x / std::sqrt(n));
      size.push_back(float((moving ? 1. : .6) * (.2 + .25 * std::abs(u(rng)))));
      for (U k = 0; k < 3; ++k) place[3 * r + k] = 1e4 + 3.2 * u(rng);
      which[r] = std::floor(1.5 + 1.5 * u(rng));
    }
    if (moving) {
      field.column(field.table, "place", table::Kind::Place, 3, S::ColumnSource::Sampled);
      field.column(field.table, "turn", table::Kind::Turn, 4, S::ColumnSource::Sampled);
    } else {
      field.constants(field.table, "place", table::Kind::Place, 3, std::vector<float>(place.begin(), place.end()));
      field.constants(field.table, "turn", table::Kind::Turn, 4, std::vector<float>(turn.begin(), turn.end()));
    }
    field.constants(field.table, "size", table::Kind::Number, 1, size);
    field.column(field.table, "which", table::Kind::Whole, 1, S::ColumnSource::Sampled);
    for (U k = 0; k < samples; ++k) {
      if (!moving) {
        field.samples(field.table, {which});
        for (U r = 0; r < kRows; r += 5) which[r] = std::floor(1.5 + 1.5 * u(rng));
        for (U r = 0; r < kRows; r += 7) which[r] = 3;  // no such child
        continue;
      }
      field.samples(field.table, {place, turn, which});
      for (double& x : place) x += .25 * u(rng);
      for (U r = 0; r < kRows; ++r) {
        double q[4], n = 0;
        for (U j = 0; j < 4; ++j) q[j] = turn[4 * r + j] + .3 * u(rng), n += q[j] * q[j];
        for (U j = 0; j < 4; ++j) turn[4 * r + j] = q[j] / std::sqrt(n);
        if (!two || r % 5 != 1) continue;  // from one of the two moments to the other nearly half round
        const double c = std::cos(1.), s = std::sin(1.);
        double* const t = &turn[4 * r];
        const double by[4] = {c * t[0] - s * t[1], c * t[1] + s * t[0], c * t[2] + s * t[3], c * t[3] - s * t[2]};
        std::ranges::copy(by, t);
      }
      for (U r = 0; r < kRows && !two; r += 5) which[r] = std::floor(1.5 + 1.5 * u(rng));  // which no plain thing does at two moments
    }
    {
      S::CopiesT c;
      c.table = field.table, c.place = 0, c.turn = 1, c.size = 2, c.which = 3;
      S::NodeKindUnion k;
      k.Set(std::move(c));
      field.copies = field.add(std::move(k), 0, "Copies");
      field.camera();
      for (int i = 0; i < 3; ++i) field.mesh(field.copies);
    }
    const auto built = table::build(field);
    ASSERT_TRUE(built);
    const ir::Container& container = *built->container;
    const eval::PackageResources from{[&](U i) { return container.resource(i); }, U(container.resources.size())};
    std::string why;
    auto opened = eval::RowTables::open(*container.package(), eval::package_graph(*container.package(), from), from, why);
    ASSERT_TRUE(opened) << why;
    const auto tables = std::make_shared<const eval::RowTables>(std::move(*opened));
    const auto ask = std::make_shared<const eval::RowAsk>(tables->placing(*container.package()->composition()->nodes()->Get(field.copies)->kind_as_Copies(), 3));
    std::vector<eval::RowTables::Instant> at;
    for (U k = 0; k < steps; ++k) {
      const double time = moving ? (samples - 1) * (k + .5) / steps : changing ? (k + .5) / steps + .5 : .5;
      at.push_back({std::int64_t(double(table::kStep) * time), {}});
    }
    const auto work = std::make_shared<const eval::RowWork>(eval::RowTables::work(tables, ask, at));
    EXPECT_EQ(work->steps, changing ? steps : 1u);
    const auto& origin = ask->placing->origin;

    std::vector<scene::Draw3> draws{draw(meshes().hills, {turned(.15f, .2f, -.3f, -4, 4.4f)})}, each = draws;
    std::vector<U> of{0};  // of each thing by itself, the draw
    const std::vector<ir::Hash> shapes{meshes().cube, meshes().fan, meshes().cube, meshes().hills};
    const std::vector<scene::Mat4> below{turned(.3f, .1f, 0, 0, 1), turned(.8f, 0, .2f, 0, 1.4f, -1), {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1}, turned(0, 0, 0, 0, 1)};
    for (U i = 0; i < shapes.size(); ++i) {
      scene::Draw3 d = draw(shapes[i], {}, i == 1);
      std::vector<scene::Pose> own;
      for (U k = 0; k < (i < 2 ? steps : 1); ++k) {
        scene::Pose p(turned(.2f + .01f * float(k), 0, 0, 0));
        for (int r = 0; r < 3; ++r) {
          p.at[r] = .02 * k;
          for (int c = 0; c < 3; ++c) p.at[r] += double(p.turn[c * 4 + r]) * (origin[c] - 1e4);
        }
        own.push_back(p);
      }
      d.model.assign(own.begin(), own.end());
      auto copied = std::make_shared<scene::Copied>();
      copied->places = work, copied->child = i % 3, copied->below = {below[i]};
      if (shapes[i] == meshes().cube) copied->vertices = 24, copied->triangles = 12;
      if (shapes[i] == meshes().fan) copied->vertices = 120, copied->triangles = 40;
      if (shapes[i] == meshes().hills) copied->vertices = 121 * 121, copied->triangles = 28800;
      for (U r = 0; r < kRows; ++r) {
        scene::Draw3 one = draw(shapes[i], {}, i == 1);
        std::vector<scene::Pose> poses;
        for (U k = 0; k < steps; ++k) {
          double p[3], q[4], s, w;
          tables->value(field.table, 0, r, at[k], p), tables->value(field.table, 1, r, at[k], q);
          tables->value(field.table, 2, r, at[k], {&s, 1}), tables->value(field.table, 3, r, at[k], {&w, 1});
          if (U(std::floor(w + .5)) != copied->child) {
            poses.push_back(scene::Pose(scene::Mat4{}));
            continue;
          }
          const double t[9] = {1 - 2 * (q[1] * q[1] + q[2] * q[2]), 2 * (q[0] * q[1] + q[2] * q[3]), 2 * (q[0] * q[2] - q[1] * q[3]),
                               2 * (q[0] * q[1] - q[2] * q[3]), 1 - 2 * (q[0] * q[0] + q[2] * q[2]), 2 * (q[1] * q[2] + q[0] * q[3]),
                               2 * (q[0] * q[2] + q[1] * q[3]), 2 * (q[1] * q[2] - q[0] * q[3]), 1 - 2 * (q[0] * q[0] + q[1] * q[1])};
          const scene::Pose& m = own[std::min<std::size_t>(k, own.size() - 1)];
          scene::Mat4 all{};
          all[15] = 1;
          for (int c = 0; c < 4; ++c) {  // the thing's own, the row's, the Copies'
            double x[3], y[3];
            for (int a = 0; a < 3; ++a) {
              x[a] = c == 3 ? p[a] - origin[a] : 0;
              for (int b = 0; b < 3; ++b) x[a] += s * t[3 * b + a] * below[i][4 * c + b];
            }
            for (int a = 0; a < 3; ++a) {
              y[a] = c == 3 ? m.at[a] : 0;
              for (int b = 0; b < 3; ++b) y[a] += double(m.turn[4 * b + a]) * x[b];
              all[4 * c + a] = float(y[a]);
            }
          }
          poses.push_back(scene::Pose(all));
        }
        one.model.assign(poses.begin(), poses.end());
        each.push_back(std::move(one)), of.push_back(U(draws.size()));
      }
      d.copied = std::move(copied);
      draws.push_back(std::move(d));
    }
    World w(*dev, nullptr, steps);
    w.between = two;
    w.tables = rows::Package::open({&ask, 1});
    w.also = [&](Registry& r) { rows::register_kind(r), rows::add_rows(r, w.tables); };
    ASSERT_NO_FATAL_FAILURE(w.open());
    const auto copied = frame(draws), alone = frame(each);
    Casters::Choice choice;
    choice.between = two;
    const auto casters = Casters::of(copied, steps, kMoments, choice);
    // A row shows one of three children, so theirs share its places; the first has a second mesh.
    if (moving) {
      ASSERT_EQ(casters->instances, 1 + kRows * 2 * kMoments);
    } else {
      // Both cubes join their rows. The fan and the hills still use instances.
      ASSERT_EQ(std::ranges::count_if(casters->parts, [](const auto& p) { return p.field && p.field->rigid; }), 2);
      ASSERT_EQ(casters->instances, 1 + steps + (changing ? steps : 1) + kRows * (changing ? steps : steps + 1));
      if (changing) {
        // Many different meshes of one table share one allowance, even when the choice changes.
        std::vector<scene::Draw3> many;
        for (int j = 0; j < 210; ++j) {
          auto& one = many.emplace_back(draws[1]);
          auto part = std::make_shared<scene::Copied>(*one.copied);
          part->below[0][12] += float(j);
          one.copied = std::move(part);
        }
        const auto crowded = Casters::of(frame(std::move(many)), steps);
        std::uint64_t bytes = 0, triangles = 0;
        for (const auto& p : crowded->parts)
          if (const auto& f = p.field) {
            triangles += f->count * f->triangles;
            bytes += f->indices() + 12ull * f->count * (f->triangles + (steps + 1) * f->vertices);
          }
        EXPECT_LE(triangles, 1u << 20);
        EXPECT_LE(bytes, 128u << 20);
      }
    }
    for (const auto answer : {Answer::Publish, Answer::Keep}) {
      w.resolver.forget();
      w.resolver.policy = [=](const ProductRequest&) { return answer; };
      w.ask->rays = Rays(5).from_camera(*copied->view, 20000);
      ASSERT_NO_FATAL_FAILURE(w.frame(alone, resources(), formulas(alone)));
      const std::vector<Hit> want = w.ask->hits;
      ASSERT_NO_FATAL_FAILURE(w.frame(copied, resources(), formulas(copied)));
      std::vector<U> met(draws.size());
      U wrong = 0, glass = 0;
      for (std::size_t r = 0; r < want.size(); ++r) {
        const Hit &a = want[r], &b = w.ask->hits[r];
        const bool same = (a.draw ? of[a.draw - 1] + 1 : 0) == b.draw && (!a.draw || std::abs(a.at - b.at) < 1e-3f * a.at) && a.layers == b.layers &&
                          std::abs(a.through - b.through) < 1e-3f;
        wrong += !same, glass += b.layers > 0;
        if (b.draw) ++met[b.draw - 1];
      }
      std::printf("[rays] copies: of %zu rays %u meet something else than each thing by itself; %u go through some, %u %u %u %u end at one\n", want.size(), wrong,
                  glass, met[1], met[2], met[3], met[4]);
      EXPECT_LT(wrong, want.size() / 500);  // at edges, by a float's last bits
      EXPECT_GT(glass, want.size() / 50);
      for (const U i : {1u, 3u, 4u}) EXPECT_GT(met[i], want.size() / 400) << i;
    }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// The first time a mesh is published it is stored as built: no frame is made twice, and the next one reads it as it is.
// Made again after it is gone, it is compacted, at once and to the same size every time. A ray meets the same in both.
TEST(SceneRaysGpu, AMeshIsStoredAsBuiltOnceAndCompactedEverAfter) {
  PLD_RAYS_OPEN(dev);
  World w(*dev, nullptr, 1);
  ASSERT_NO_FATAL_FAILURE(w.open());
  w.ask->rays = Rays(1).from_camera(*crowd(1)->view, 20'000);
  const auto stored = [&] {
    std::uint64_t bytes = 0;
    for (const ProductAnswer& a : w.attempts.back().answers)
      if (a.product && a.product->component(0).kind == gpu::SlotKind::Structure) bytes = std::max(bytes, a.product->component(0).bytes);
    return bytes;
  };
  const auto d = frame({draw(meshes().hills, {at(0)}), draw(meshes().cube, {at(1)})});
  const auto builds = [&] {
    U n = 0;
    for (const Unit& u : w.attempts.back().units)
      for (const auto k : u.works) n += w.attempts.back().works[k].implementation == "mesh_rays";
    return n;
  };
  std::uint64_t whole = 0, compact = 0;
  std::vector<Hit> met;
  for (U k = 0; k < 8; ++k) {
    SCOPED_TRACE(k);
    ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), formulas(d)));
    EXPECT_EQ(w.attempts.size(), 1u);
    EXPECT_EQ(builds(), k == 1 ? 0u : 2u) << "a frame that would make them smaller reads those there are";
    if (k == 0) whole = stored(), met = w.ask->hits;
    if (k == 2) compact = stored();
    EXPECT_EQ(stored(), k < 2 ? whole : compact);
    ASSERT_EQ(w.ask->hits.size(), met.size());
    EXPECT_EQ(std::memcmp(w.ask->hits.data(), met.data(), met.size() * sizeof(Hit)), 0);
    if (k) w.resolver.forget();
  }
  EXPECT_GT(std::size_t(std::ranges::count_if(met, [](const Hit& h) { return h.draw != 0; })), met.size() / 50);
  EXPECT_LE(compact, whole);
  if (dev->facts().executor == gpu::Executor::Hardware)  // lavapipe's leave no room
    EXPECT_LT(compact, whole * (dev->facts().backend == gpu::Backend::Metal ? 9 : 6) / 10);
  std::printf("[rays] 28,800 triangles: %.2f MiB as built, %.2f MiB kept\n", double(whole) / 1048576, double(compact) / 1048576);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// ---- Through the frame loop -----------------------------------------------------------------------------------------

using Frames = std::vector<std::shared_ptr<const scene::FrameDescription>>;

struct Source final : loop::JobSource {
  const World& w;
  std::shared_ptr<loop::ResidentStore> meshes;
  Frames frames;
  Source(const World& world, std::shared_ptr<loop::ResidentStore> m, Frames f) : w(world), meshes(std::move(m)), frames(std::move(f)) {}
  std::shared_ptr<const loop::Described> describe(std::uint32_t, std::uint32_t pos) override {
    World::Made m;
    w.make(m, *meshes, frames.at(pos), resources(), formulas(frames.at(pos)), pos, false, kMoments, true);
    auto d = std::make_shared<loop::Described>();
    d->contexts = {m.context}, d->graph = m.graph, d->canonical = m.canonical, d->plan = m.plan, d->residents = m.residents;
    d->frameKey = pos + 1;
    return d;
  }
};
struct Sink final : loop::Sink {
  std::vector<std::vector<Hit>> hits;
  std::uint32_t ring() const override { return 0; }
  bool readsBytes() const override { return true; }
  std::shared_ptr<gpu::Surface> surface(std::uint32_t) override { return nullptr; }
  void onRelease(std::function<void(std::uint32_t)>) override {}
  void commit(const loop::Output& o) override {
    const auto b = o.bytes->bytes();
    hits.emplace_back(b.size() / sizeof(Hit));
    std::memcpy(hits.back().data(), b.data(), b.size());
  }
  bool drain() override { return false; }
  std::uint32_t finish() override { return U(hits.size()); }
};

struct Loop {
  World& w;
  std::atomic<U> retries{0}, builds{0};  // frames made again; productions of a mesh's structure
  std::mutex m;
  std::set<std::uint64_t> sizes;  // of the meshes' structures in the store
  std::unique_ptr<loop::Engine> engine;
  loop::JobId jobs = 0;

  explicit Loop(World& world) : w(world) {
    loop::EngineOptions o;
    o.poolThreads = 6;
    o.outputSlots = [](loop::AttemptId, std::uint32_t, const Unit& u) {
      std::vector<std::uint32_t> out;
      for (std::uint32_t s = 0; s < u.slots.size(); ++s)
        if (u.slots[s].role == SlotSite::Role::Product && !u.slots[s].shadow && u.graph.slots[s].memory == gpu::Memory::Readback) out.push_back(s);
      return out;
    };
    o.onInstance = [this](loop::JobId, std::uint32_t, bool retry, const Instance& inst) {
      retries += retry;
      {
        std::lock_guard l(m);
        for (const ProductAnswer& a : inst.answers)
          if (a.product && a.product->label().starts_with(kPartForm)) sizes.insert(a.product->component(0).bytes);
      }
      for (const Unit& u : inst.units)
        for (const auto k : u.works) builds += inst.works[k].implementation == "mesh_rays";
    };
    engine = std::make_unique<loop::Engine>(w.d, o);
  }
  ~Loop() { EXPECT_TRUE(engine->settle(std::chrono::seconds(60))); }

  /// The hits of every frame, in order.
  std::vector<std::vector<Hit>> run(Frames frames, loop::Class cls) {
    const auto sink = std::make_shared<Sink>();
    loop::EngineJob job;
    job.spec.id = ++jobs, job.spec.cls = cls;
    job.spec.streams.resize(1);
    job.spec.streams[0].positions = U(frames.size());
    job.source = std::make_shared<Source>(w, engine->residents(), std::move(frames));
    job.registry = w.registry, job.preset = std::make_shared<const ResolvedPreset>(*w.preset), job.pipelines = w.pipelines;
    job.sinks = {sink};
    engine->add(std::move(job));
    EXPECT_TRUE(engine->wait(jobs, std::chrono::seconds(60)));
    EXPECT_EQ(engine->failure(jobs), loop::Failure::None) << engine->failureText(jobs);
    EXPECT_TRUE(engine->settle(jobs, std::chrono::seconds(60)));
    return sink->hits;
  }
};

std::vector<std::vector<Hit>> alone(World& w, const Frames& frames) {
  std::vector<std::vector<Hit>> out;
  for (const auto& d : frames) {
    w.frame(d, resources(), formulas(d));
    out.push_back(w.ask->hits);
  }
  w.attempts.clear(), w.resolver.forget();
  w.d.reclaim();
  return out;
}
void expect_same(const std::vector<std::vector<Hit>>& a, const std::vector<std::vector<Hit>>& b) {
  ASSERT_EQ(a.size(), b.size());
  for (std::size_t k = 0; k < a.size(); ++k) {
    ASSERT_EQ(a[k].size(), b[k].size());
    if (std::memcmp(a[k].data(), b[k].data(), a[k].size() * sizeof(Hit)) == 0) continue;
    std::string some;
    U other = 0;
    for (std::size_t i = 0; i < a[k].size(); ++i) {
      const Hit &x = a[k][i], &y = b[k][i];
      if (std::memcmp(&x, &y, sizeof x) == 0) continue;
      char line[200];
      std::snprintf(line, sizeof line, "\n  ray %zu: draw %u at %.9g, %u layers let %.9g by; alone: %u at %.9g, %u let %.9g by", i, x.draw, x.at, x.layers, x.through, y.draw, y.at, y.layers, y.through);
      if (++other <= 8) some += line;
    }
    ADD_FAILURE() << "frame " << k << ": " << other << " of " << a[k].size() << " rays met another thing" << some;
  }
}

// Frames of a job share what they read alike, whichever thread comes first, and each meets what it meets made alone.
TEST(SceneRaysGpu, TheLoopsFramesMeetWhatEachMeetsAlone) {
  PLD_RAYS_OPEN(dev);
  constexpr U steps = 8;
  World w(*dev, nullptr, steps);
  ASSERT_NO_FATAL_FAILURE(w.open());
  Frames frames;
  for (U k = 0; k < 24; ++k) {
    std::vector<scene::Mat4> moving;
    for (U s = 0; s < steps; ++s) moving.push_back(turned(.1f * float(k) + .01f * float(s), .4f, -.6f, .02f * float(k), 1.4f));
    frames.push_back(frame({draw(meshes().hills, {turned(.15f, .2f, -.3f, -1, 4.4f)}), draw(meshes().cube, {at(-1.8f)}), draw(meshes().cube, moving, true),
                            draw(meshes().fan, {turned(.2f, 0, 0, 1.2f, 3.1f)}), ring(steps, .01f * float(k / 6))}));
  }
  w.ask->rays = Rays(3).from_camera(*frames[0]->view, 2000);
  const auto want = alone(w, frames);
  for (const auto cls : {loop::Class::Master, loop::Class::Edit}) {
    Loop l(w);
    expect_same(l.run(frames, cls), want);
    std::printf("[rays] 24 frames: %u made again, %u productions of a mesh's structure\n", l.retries.load(), l.builds.load());
    EXPECT_EQ(l.retries, 0u);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A scene's structure stays in the store when a mesh's it names has made room for another's. Asked for again, it is not
// what the frame may read: its mesh is made anew, and so is it.
TEST(SceneRaysGpu, AKeptSceneWhoseMeshIsGoneIsMadeAgain) {
  PLD_RAYS_OPEN(dev);
  World w(*dev, nullptr, 1);
  ASSERT_NO_FATAL_FAILURE(w.open());
  const Frames first{frame({draw(meshes().hills, {turned(.15f, .2f, -.3f, -1, 4.4f)})})},
      second{frame({draw(meshes().hills, {turned(.3f, .2f, -.3f, -1, 4.4f)}, true)})};
  w.ask->rays = Rays(3).from_camera(*first[0]->view, 500);
  const auto one = alone(w, first), two = alone(w, second);
  gpu::Budget& budget = dev->derivedBudget();
  const std::uint64_t limit = budget.limit();
  {
    Loop l(w);
    expect_same(l.run(first, loop::Class::Edit), one);
    expect_same(l.run(second, loop::Class::Edit), two);
    EXPECT_EQ(l.engine->holding().products, 4u);  // of each the mesh's and its own
    EXPECT_EQ(l.builds, 2u);
    expect_same(l.run(first, loop::Class::Edit), one);
    EXPECT_EQ(l.builds, 2u) << "a frame that would make a mesh's smaller reads the one there is";
    const auto built = l.sizes;
    l.engine->letGoIdle();
    EXPECT_TRUE(l.engine->settle(std::chrono::seconds(60)));
    l.sizes.clear();
    expect_same(l.run(first, loop::Class::Edit), one);
    expect_same(l.run(second, loop::Class::Edit), two);
    EXPECT_EQ(l.retries, 0u);
    const std::uint64_t used = budget.used();
    const auto sizes = l.sizes;  // as compacted, at once
    if (dev->facts().executor == gpu::Executor::Hardware) EXPECT_LT(*sizes.rbegin(), *built.begin());
    l.engine->letGoIdle();
    EXPECT_TRUE(l.engine->settle(std::chrono::seconds(60)));
    budget.setLimit(budget.used() + (used - budget.used()) * 7 / 10);  // room for one mesh's, now that their sizes are known
    expect_same(l.run(first, loop::Class::Edit), one);
    EXPECT_EQ(l.engine->holding().products, 2u);
    expect_same(l.run(second, loop::Class::Edit), two);
    EXPECT_EQ(l.engine->holding().products, 3u) << "the first mesh's structure alone is gone";
    const U builds = l.builds;
    expect_same(l.run(first, loop::Class::Edit), one);
    EXPECT_EQ(l.builds, builds + 1);
    expect_same(l.run(first, loop::Class::Edit), one);
    EXPECT_EQ(l.builds, builds + 1) << "and is there for the next";
    EXPECT_EQ(l.sizes, sizes) << "a size once found is neither lost nor given room to spare";
  }
  budget.setLimit(limit);
  EXPECT_TRUE(tk::noErrors(*dev));
}

}  // namespace
}  // namespace palladion::render::rays::test
