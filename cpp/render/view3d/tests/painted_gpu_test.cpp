// Every paint, blend, clip, mask and group on a card (card_pictures.h): random drawings of all of them on one that stands in
// the picture's plane, against the same drawing flat, to the value; and on one that leans, against the light that the flat
// drawing, of many more pixels, has at the places that each of the picture's pixels sees.
#include <chrono>
#include <cmath>
#include <functional>
#include <numbers>

#include "../../coverage2d/tests/groups_fixture.h"
#include "../../coverage2d/tests/paint_scenes.h"
#include "palladion/gpu/testkit.h"
#include "palladion/render/coverage2d/layer_view.h"
#include "raster_frames.h"
#include "stepped_cards.h"

namespace palladion::render::view3d::raster_test {
namespace {
namespace tk = gpu::testkit;
namespace c2 = coverage2d;
constexpr U W = 160, H = 96;
constexpr float kFov = .9f;

struct Drawing {
  std::string name;
  std::shared_ptr<scene::PictureContent> content = std::make_shared<scene::PictureContent>();
};
// The first step of a flat frame of W x H units, over a ground that hides all behind it.
Drawing drawing_of(std::string name, const scene::FrameDescription& f) {
  Drawing out{std::move(name)};
  auto& c = *out.content;
  scene::Draw2 ground;
  constexpr float w = 1.5f * W, h = w;
  ground.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{-w, -h}, {w, -h}, {w, h}, {-w, h}}));
  ground.transform = {1, 0, 0, 1, 0, 0}, ground.color = {.4f, .3f, .6f, 1}, ground.opacity = 1;
  c.draws.push_back(ground);
  for (const scene::Draw2* d : f.overlay[0]->draws) c.draws.push_back(*d);
  for (scene::DrawGroup g : f.overlay[0]->groups) {
    ++g.first, ++g.last, g.mask_first += g.mask != scene::MaskKind::None;
    c.groups.push_back(g);
  }
  c.hash = scene::card_content_hash(c.draws, c.groups);
  return out;
}
c2::Cells flat(const Drawing& d, U wide, U high, U fine, const c2::CpuResources& images) {
  c2::SoftStore soft;
  return c2::drawn_cells({d.content, {double(fine), 0, 0, -double(fine), .5 * wide * fine, .5 * high * fine}, wide * fine, high * fine, {true, false, 0}, {}, {}}, images, soft);
}
std::vector<Drawing> drawings() {
  std::vector<Drawing> out;
  const auto add = [&](std::string name, const scene::FrameDescription& f) { out.push_back(drawing_of(std::move(name), f)); };
  for (U seed = 1; out.size() < 4; ++seed) {
    auto s = c2::testing::random_scene(300 + seed);
    auto f = c2::testing::frame_of(s);
    Drawing d = drawing_of("groups " + std::to_string(seed), *f);
    for (auto& x : std::span(d.content->draws).subspan(1)) {  // the small scene, as large as this frame
      for (float& v : x.transform) v *= 2.6f;
      if (x.stroke) x.stroke->width *= 2.6f;
    }
    d.content->hash = scene::card_content_hash(d.content->draws, d.content->groups);
    const c2::Cells all = flat(d, W, H, 1, {});
    U shows = 0;  // some have all of it clipped away
    for (U i = 0; i < W * H; ++i) shows += all.at(i % W, i / W, 0) != all.at(0, 0, 0);
    if (shows > W * H / 10) out.push_back(std::move(d));
  }
  for (U seed = 1; seed <= 3; ++seed) {
    c2::testing::PaintScenes make(700 + seed);
    const auto n = " " + std::to_string(seed);
    add("gradients" + n, *make.scene("", W, H, 9, true).frame);
    add("blurs" + n, *make.scene("", W, H, 6, true, false, true).frame);
    add("images" + n, *make.scene("", W, H, 6, true, false, false, true).frame);
    add("fields" + n, *make.scene("", W, H, 6, true, false, false, false, true).frame);
    add("forms" + n, *make.scene("", W, H, 6, true, false, false, false, false, false, true).frame);
    add("edges" + n, *make.scene("", W, H, 6, true, false, true, true, true, false, true, true).frame);
    add("bent" + n, *make.scene("", W, H, 6, true, false, false, true, true, true, true, false).frame);
  }
  return out;
}

// Degrees away from the picture; and about its own middle before that.
struct Pose { double lean = 0, spin = 0; bool still = false; };
double away() { return .5 * H / std::tan(.5 * kFov); }
scene::Mat4 plane_of(const Pose& p) {
  const double a = p.lean * std::numbers::pi / 180, s = p.spin * std::numbers::pi / 180, ca = std::cos(a), sa = std::sin(a), cs = std::cos(s), ss = std::sin(s);
  scene::Mat4 m{};
  const auto put = [&](std::size_t c, double x, double y) { m[c] = float(x), m[c + 1] = float(y * ca), m[c + 2] = float(-y * sa); };
  put(0, cs, ss), put(4, -ss, cs), m[8] = 0, m[9] = float(sa), m[10] = float(ca), m[15] = 1;
  return m;
}
std::shared_ptr<const scene::FrameDescription> describe(const Drawing& d, const Pose& p) {
  scene::DescriptionBuilder b;
  scene::View v;
  v.background = {.13f, .27f, .41f}, v.frame_size = {float(W), float(H)};
  v.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, float(-away()), 1}, p.lean ? schema::Projection::Perspective : schema::Projection::Orthographic, kFov, float(H), 1.f, 100000.f});
  b.view(v);
  scene::Card c;
  c.plane = {plane_of(p)}, c.domain = schema::RadiometricDomain::DisplayReferred, c.still = p.still;
  b.card(std::move(c), d.content->draws, d.content->groups);
  return b.finish();
}

double light(double e) { return e <= .04045 ? e / 12.92 : std::pow((e + .055) / 1.055, 2.4); }
double shown(double l) { return l <= .0031308 ? 12.92 * l : 1.055 * std::pow(l, 1 / 2.4) - .055; }
constexpr U kEach = 12;  // so many places of a pixel, along each of its sides, are its light
// Where on the drawing a ray from (0, 0, away) through the place (x, y) of the picture, in pixels, meets it, if it does.
std::optional<std::array<double, 2>> met(const scene::Mat4& m, double x, double y) {
  const double dx = x - .5 * W, dy = .5 * H - y, dz = -away();
  const double n[3] = {double(m[1]) * m[6] - double(m[2]) * m[5], double(m[2]) * m[4] - double(m[0]) * m[6], double(m[0]) * m[5] - double(m[1]) * m[4]};
  const double t = -(n[2] * away()) / (n[0] * dx + n[1] * dy + n[2] * dz);
  const double q[3] = {t * dx, t * dy, away() + t * dz};
  if (!(t > 0)) return std::nullopt;
  return std::array{m[0] * q[0] + m[1] * q[1] + m[2] * q[2], m[4] * q[0] + m[5] * q[1] + m[6] * q[2]};
}
// The light of the flat drawing where the picture's pixels see it, over the background; `whole`: whether all of a pixel sees it.
std::vector<double> seen(const c2::Cells& all, U fine, const Pose& p, std::vector<bool>* whole = nullptr) {
  const scene::Mat4 m = plane_of(p);
  std::vector<double> out(3 * W * H);
  if (whole) whole->assign(W * H, true);
  std::vector<double> known(65536);
  for (U k = 0; k < 65536; ++k) known[k] = light(k / 65535.);
  for (U y = 0; y < H; ++y)
    for (U x = 0; x < W; ++x) {
      std::array<double, 3> sum{};
      for (U j = 0; j < kEach; ++j)
        for (U i = 0; i < kEach; ++i) {
          const auto at = met(m, x + (i + .5) / kEach, y + (j + .5) / kEach);
          const double u = at ? (*at)[0] : 0, v = at ? (*at)[1] : 0;
          const double cx = .5 * all.width + u * fine, cy = .5 * all.height - v * fine;
          const bool on = at && cx >= 0 && cy >= 0 && cx < all.width && cy < all.height;
          if (whole && !on) (*whole)[std::size_t(y) * W + x] = false;
          const double let = on ? 1 - all.at(U(cx), U(cy), 3) / 65535. : 1;
          for (U k = 0; k < 3; ++k) sum[k] += (on ? known[all.at(U(cx), U(cy), k)] : 0) + let * light(std::array{.13, .27, .41}[k]);
        }
      for (std::size_t k = 0; k < 3; ++k) out[3 * (std::size_t(y) * W + x) + k] = sum[k] / (kEach * kEach);
    }
  return out;
}

struct Drawer {
  gpu::Device& d;
  Meshes meshes;
  TestStore store;
  std::shared_ptr<const RegistrySnapshot> reg = registry(false);
  std::shared_ptr<const Pipelines> pl;
  std::multiset<std::string> ran;
  explicit Drawer(gpu::Device& device) : d(device), store(device) {
    std::string why;
    pl = Pipelines::begin(*reg, d, nullptr, &why, 0);
    EXPECT_TRUE(pl) << why;
    for (U n = 0; n < 8; ++n)
      for (const auto& h : {c2::testing::scene_image(n), c2::testing::scene_numbers(n)})
        if (const auto b = c2::testing::scene_images(h); !b.empty()) meshes.bytes[h] = {b.begin(), b.end()};
  }
  void operator()(const std::shared_ptr<const scene::FrameDescription>& desc, std::vector<std::uint8_t>& out, U steps = 1, bool each = false, bool lit = false, U width = W, U height = H) {
    Frame known;
    for (U attempts = 1;; ++attempts) {
      ASSERT_LE(attempts, 4u) << "drawn again with what it asked for, and that was too small";
      Frame f;
      f.capacities = known.capacities, f.demands = known.demands;
      ASSERT_NO_FATAL_FAILURE(instantiate_frame(d, reg, pl, desc, meshes, store, {.width = width, .height = height, .steps = steps, .two_views = steps > 1 && !each, .lit = lit, .cards = Ask::Cards::Pictures}, f));
      std::vector<std::pair<std::string, A>> demands;
      out.clear();
      ASSERT_NO_FATAL_FAILURE(run(d, nullptr, f, out, nullptr, &demands));
      if (demands.empty()) return void(ran = f.ran());
      known.capacities = f.capacities, known.demands = f.demands;
    }
  }
};
void keep(const std::string& name, const char* what, const std::vector<std::uint8_t>& rgb) {
  const char* to = std::getenv("PLD_CARDS_OUT");
  if (!to) return;
  std::string file = std::string(to) + "/painted-" + name + "." + what + ".ppm";
  std::ranges::replace(file, ' ', '-');
  if (FILE* f = std::fopen(file.c_str(), "wb")) std::fprintf(f, "P6 %u %u 255\n", W, H), std::fwrite(rgb.data(), 1, rgb.size(), f), std::fclose(f);
}
struct Off { double rms = 0, most = 0; U x = 0, y = 0; };
// `counts`: the pixels that are compared, all without it.
Off off(const std::string& name, const std::vector<std::uint8_t>& got, const std::vector<double>& want, const std::vector<bool>* counts = nullptr) {
  Off o;
  std::size_t many = 0;
  std::vector<std::uint8_t> a, b;
  for (std::size_t i = 0; i < want.size(); ++i) {
    const std::uint8_t is = got[i / 3 * 4 + i % 3];
    a.push_back(is), b.push_back(std::uint8_t(std::lround(want[i])));
    if (counts && !(*counts)[i / 3]) continue;
    const double by = std::fabs(is - want[i]);
    o.rms += by * by, ++many;
    if (by > o.most) o.most = by, o.x = U(i / 3 % W), o.y = U(i / 3 / W);
  }
  keep(name, "got", a), keep(name, "want", b);
  o.rms = std::sqrt(o.rms / double(std::max<std::size_t>(many, 1)));
  return o;
}
bool only(const std::string& name) {
  const char* one = std::getenv("PLD_CARDS_ONLY");
  return !one || name.starts_with(one);
}

// The frame's pixels of the CPU's drawing of its one card, laid from the tile that the card's kernels lay it from: beside a side of
// a net's steep triangle the last bits of a place choose what a pixel sees, and those are others from another origin.
std::vector<double> laid(const scene::FrameDescription& f, const c2::CpuResources& images) {
  const auto cards = card_pictures(f, W, H, images, std::make_shared<c2::LayerCells>());
  if (!cards || !cards->drawn || cards->drawn->cards().size() != 1) return {};
  const c2::DrawnCard& c = cards->drawn->cards()[0];
  const int x0 = LAYER_TILE * (c.place.x - int(c.place.skip_x)), y0 = LAYER_TILE * (c.place.y - int(c.place.skip_y));
  auto to = c.to;
  to[4] -= x0, to[5] -= y0;
  c2::SoftStore soft;
  const c2::Cells all = c2::drawn_cells({c.content, to, LAYER_TILE * c.place.drawn_across, LAYER_TILE * c.place.drawn_down, {true, false, 0}, {}, {}}, images, soft);
  std::vector<double> out(3 * W * H);
  for (std::size_t i = 0; i < out.size(); ++i) {
    const int x = int(i / 3 % W) - x0, y = int(i / 3 / W) - y0;
    if (x >= 0 && y >= 0 && x < int(all.width) && y < int(all.height)) out[i] = all.at(U(x), U(y), U(i % 3)) / 257.;
  }
  return out;
}
// `all`, `fine` by `fine` cells of it as one of their light.
c2::Cells coarser(const c2::Cells& all, U fine) {
  c2::Cells out;
  out.width = all.width / fine, out.height = all.height / fine, out.colour = true, out.words.assign(std::size_t(out.pitch()) * out.height, 0);
  for (U y = 0; y < out.height; ++y)
    for (U x = 0; x < out.width; ++x)
      for (U k = 0; k < 4; ++k) {
        double sum = 0;
        for (U i = 0; i < fine * fine; ++i) {
          const double v = all.at(fine * x + i % fine, fine * y + i / fine, k) / 65535.;
          sum += k < 3 ? light(v) : v;
        }
        sum /= fine * fine;
        const std::size_t at = std::size_t(y) * out.pitch() + 2 * x + k / 2;
        out.words[at] |= U(std::lround(65535 * std::clamp(k < 3 ? shown(sum) : sum, 0., 1.))) << (k % 2 * 16);
      }
  return out;
}
// How far flat drawings are from their light that show what the picture does, a tile each and by the map that the card has at the
// tile's middle, so that a pixel covers as much of the drawing: of the picture's pixels that `counts` has.
double flat_off(const Drawing& d, const c2::CpuResources& images, const Pose& p, const std::vector<bool>& counts) {
  constexpr U kFine = kEach, kTile = 8;
  const scene::Mat4 m = plane_of(p);
  const auto shown_at = [&](double u, double v) {
    const double per = away() / (away() - u * m[2] - v * m[6]);
    return std::array{.5 * W + (u * m[0] + v * m[4]) * per, .5 * H - (u * m[1] + v * m[5]) * per};
  };
  double square = 0;
  std::size_t many = 0;
  for (U y = 0; y < H; y += kTile)
    for (U x = 0; x < W; x += kTile) {
      const auto at = met(m, x + .5 * kTile, y + .5 * kTile);
      if (!at) continue;
      const auto [u, v] = *at;
      constexpr double kStep = 1e-3;
      const auto a = shown_at(u - kStep, v), b = shown_at(u + kStep, v), e = shown_at(u, v - kStep), f = shown_at(u, v + kStep);
      const std::array to{(b[0] - a[0]) / (2 * kStep), (b[1] - a[1]) / (2 * kStep), (f[0] - e[0]) / (2 * kStep), (f[1] - e[1]) / (2 * kStep)};
      const auto drawn = [&](double by) {
        c2::SoftStore soft;
        return c2::drawn_cells({d.content, {by * to[0], by * to[1], by * to[2], by * to[3], by * (.5 * kTile - to[0] * u - to[2] * v), by * (.5 * kTile - to[1] * u - to[3] * v)}, U(kTile * by), U(kTile * by), {true, false, 0}, {}, {}}, images, soft);
      };
      const c2::Cells one = drawn(1), mean = coarser(drawn(kFine), kFine);
      for (U j = 0; j < kTile; ++j)
        for (U i = 0; i < kTile; ++i)
          for (U k = 0; k < 3 && counts[(y + j) * W + x + i] && one.at(i, j, 3) == 65535 && mean.at(i, j, 3) == 65535; ++k) square += std::pow((double(one.at(i, j, k)) - double(mean.at(i, j, k))) / 257, 2), ++many;
    }
  return std::sqrt(square / double(std::max<std::size_t>(many, 1)));
}

TEST(PaintedGpu, EachStepIsItsOwnSharpFrame) {
  PLD_GPU_OPEN(dev, tk::options());
  Drawer draw(*dev);
  std::vector<std::uint8_t> got;
  for (bool lit : {false, true}) {
    std::vector<double> want(3 * W * H);
    for (int k = 0; k < 8; ++k) {
      ASSERT_NO_FATAL_FAILURE(draw(stepped_card(draw.meshes, k), got, 1, true, lit));
      for (std::size_t i = 0; i < want.size(); ++i) want[i] += light(got[i / 3 * 4 + i % 3] / 255.) / 8;
    }
    for (double& v : want) v = 255 * shown(v);
    ASSERT_NO_FATAL_FAILURE(draw(stepped_card(draw.meshes), got, 8, true, lit));
    const auto by = off(lit ? "each lit" : "each", got, want);
    std::printf("[painted] each%s: %.3f of 255 rms, %.1f at %u,%u\n", lit ? " lit" : "", by.rms, by.most, by.x, by.y);
    EXPECT_LE(by.most, 1.5);
  }
  if (std::getenv("PLD_TIME_CARDS")) {
    for (bool painted : {false, true}) {
      const auto frame = stepped_card(draw.meshes, -1, true, painted);
      ASSERT_NO_FATAL_FAILURE(draw(frame, got, 8, true, false, 1920, 1080));
      const auto start = std::chrono::steady_clock::now();
      for (int i = 0; i < 3; ++i) ASSERT_NO_FATAL_FAILURE(draw(frame, got, 8, true, false, 1920, 1080));
      std::printf("[painted] eight steps at 1080p, %s: %.3f ms with setup and readback\n", painted ? "gradient" : "solid",
                  std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 3);
    }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

TEST(PaintedGpu, OnACardInThePicturesPlaneAsFlat) {
  PLD_GPU_OPEN(dev, tk::options());
  Drawer draw(*dev);
  const c2::CpuResources images = [&](const ir::Hash& h) { return draw.meshes(h); };
  for (const Drawing& d : drawings()) {
    if (!only(d.name)) continue;
    SCOPED_TRACE(d.name);
    const c2::Cells all = flat(d, W, H, 1, images);
    std::vector<double> want(3 * W * H);
    for (std::size_t i = 0; i < want.size(); ++i) want[i] = all.at(U(i / 3 % W), U(i / 3 / W), U(i % 3)) / 257.;
    std::vector<std::uint8_t> got;
    for (const bool still : {false, true}) {
      const auto frame = describe(d, {.still = still});
      ASSERT_NO_FATAL_FAILURE(draw(frame, got));
      EXPECT_TRUE(draw.ran.contains(still ? "coverage2d.layer.groups" : "coverage2d.cards.groups")) << still;
      const std::vector<double> own = still ? want : laid(*frame, images);
      ASSERT_EQ(own.size(), want.size());
      const Off o = off(d.name + (still ? " kept" : " drawn"), got, own);
      std::printf("[painted] %-14s %s: %.3f of 255 rms, %.1f at %u,%u\n", d.name.c_str(), still ? "kept " : "drawn", o.rms, o.most, o.x, o.y);
      // A kept picture averages smaller cells. Two borders in one pixel can differ by 88 codes there.
      if (still) EXPECT_LT(o.rms, 8);
      else EXPECT_LE(o.most, 1.1);
    }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// One channel is a fine hatch, another a coarser one, the last a dark wash.
TEST(PaintedGpu, APlanesImageIsFilteredInLight) {
  PLD_GPU_OPEN(dev, tk::options());
  Drawer draw(*dev);
  const c2::CpuResources images = [&](const ir::Hash& h) { return draw.meshes(h); };
  std::vector<uint8_t> pixels;
  for (U y = 0; y < 64; ++y)
    for (U x = 0; x < 64; ++x)
      pixels.insert(pixels.end(), {uint8_t((x & 1) * 255), uint8_t((y / 4 & 1) * 255), 13, 255});
  flatbuffers::FlatBufferBuilder b;
  b.Finish(schema::CreateImageData(b, 64, 64, b.CreateVector(pixels)));
  scene::PictureUse use;
  use.image = c2::testing::scene_image(8), use.wrap_u = use.wrap_v = schema::Spread::Repeat;
  draw.meshes.bytes[use.image] = {b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize()};
  for (bool square : {false, true}) {
    Drawing d{square ? "square" : "smooth"};
    auto& fill = d.content->draws.emplace_back();
    fill.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{-160, -160}, {160, -160}, {160, 160}, {-160, 160}}));
    fill.transform = {1, 0, 0, 1, 0, 0}, fill.color = {1, 1, 1, 1}, fill.opacity = 1;
    use.place = {.25, 0, 0, -.25, 0, 0}, use.pixelated = square;
    fill.paint = scene::PaintKind::Picture, fill.picture = std::make_shared<scene::PictureUse>(use);
    d.content->hash = scene::card_content_hash(d.content->draws, {});
    const auto frame = describe(d, {52, 7});
    std::vector<uint8_t> got;
    ASSERT_NO_FATAL_FAILURE(draw(frame, got));
    const auto want = laid(*frame, images);
    ASSERT_EQ(want.size(), 3 * W * H);
    double most = 0;
    for (U y = H / 3; y < 2 * H / 3; ++y)
      for (U x = W / 3; x < 2 * W / 3; ++x) {
        const U i = y * W + x;
        ASSERT_NEAR(got[4 * i], 187.52, 1.1);
        ASSERT_NEAR(got[4 * i + 2], 13, 1);
        most = std::max(most, std::fabs(got[4 * i + 1] - want[3 * i + 1]));
      }
    EXPECT_LE(most, 1.1);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

TEST(PaintedGpu, OnALeaningCardTheLightOfWhatIsSeen) {
  PLD_GPU_OPEN(dev, tk::options());
  Drawer draw(*dev);
  const c2::CpuResources images = [&](const ir::Hash& h) { return draw.meshes(h); };
  constexpr U kFine = 4, kWide = 3 * W + 32;
  for (Drawing d : drawings()) {
    if (!only(d.name)) continue;
    SCOPED_TRACE(d.name);
    const c2::Cells all = flat(d, kWide, kWide, kFine, images);
    for (const Pose& p : {Pose{40, 12}, Pose{66, -20}}) {
      std::vector<bool> whole;
      std::vector<double> want = seen(all, kFine, p, &whole);
      for (double& v : want) v = 255 * shown(v);
      const double level = flat_off(d, images, p, whole);
      std::vector<std::uint8_t> got;
      ASSERT_NO_FATAL_FAILURE(draw(describe(d, p), got));
      EXPECT_TRUE(draw.ran.contains("coverage2d.cards.groups"));
      const std::string name = d.name + " " + std::to_string(int(p.lean));
      const Off o = off(name, got, want, &whole);
      std::printf("[painted] %-18s: %.3f of 255 rms, %.1f at %u,%u; flat and as narrow there it is off by %.3f\n", name.c_str(), o.rms, o.most, o.x, o.y, level);
      // What a paint is off by here is how a pixel of it differs from sixteen of a quarter's size: that of the flat drawing, too,
      // which plane_draw_test.cpp holds the two to, and which some blends make more of, for a paint is averaged before it is blended:
      // `level`, in the same places and as narrow. An image that is seen small has its edge from its coarser copies, and a form's lines
      // thinner than a pixel are there or not. The bent ones have both. A fifth more than `level`, as strokes on a leaning card have.
      static const std::map<std::string, double> kMost{{"groups", .8}, {"gradients", 2}, {"blurs", 2.5}, {"images", 30}, {"fields", 5.5}, {"forms", 4}, {"edges", 1.2}, {"bent", 10}};
      EXPECT_LT(o.rms, std::max(kMost.at(d.name.substr(0, d.name.find(' '))), 1.2 * level));
    }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A form's light on strokes and the shadows of others on it, where the card leans: what the card's kernels draw is what the 2D
// function's own reader has for the same drawing laid on the frame's pixels, and is the light that the flat drawing has there.
TEST(PaintedGpu, LitStrokesOnALeaningCardAreTheCpus) {
  PLD_GPU_OPEN(dev, tk::options());
  Drawer draw(*dev);
  const c2::CpuResources images = [&](const ir::Hash& h) { return draw.meshes(h); };
  constexpr U kFine = 4, kWide = 3 * W + 32;
  for (U variant = 0; variant < 18; ++variant) {
    Drawing d{"strokes " + std::to_string(variant)};
    if (!only(d.name)) continue;
    SCOPED_TRACE(d.name);
    d.content->draws = {c2::testing::lit_strokes(variant, 40)}, d.content->hash = scene::card_content_hash(d.content->draws, {});
    const c2::Cells all = flat(d, kWide, kWide, kFine, images);
    for (const Pose& p : {Pose{40, 12}, Pose{62, -20}}) {
      const auto frame = describe(d, p);
      const auto cards = card_pictures(*frame, W, H, images, std::make_shared<c2::LayerCells>());
      ASSERT_TRUE(cards && cards->drawn && cards->drawn->cards().size() == 1);
      const c2::DrawnCard& card = cards->drawn->cards()[0];
      ASSERT_TRUE(card.light && card.rows.empty());
      c2::SoftStore soft;
      const c2::Cells cells = c2::drawn_cells({card.content, card.to, W, H, {true, false, 0}, {}, {}}, images, soft);
      std::vector<bool> whole;
      std::vector<double> same(3 * W * H), want = seen(all, kFine, p, &whole);
      std::vector<std::uint8_t> got;
      ASSERT_NO_FATAL_FAILURE(draw(frame, got));
      // A pixel that the drawing's far edge parts, or that sees more than was drawn flat, isn't compared.
      std::vector<bool> covered(W * H);
      for (std::size_t i = 0; i < same.size(); ++i) {
        const U x = U(i / 3 % W), y = U(i / 3 / W);
        same[i] = cells.at(x, y, U(i % 3)) / 257., want[i] = 255 * shown(want[i]), covered[i / 3] = cells.at(x, y, 3) == 65535;
      }
      for (const auto* some : {&whole, &covered}) EXPECT_GT(std::ranges::count(*some, true), W * H * 3 / 4);
      const double level = flat_off(d, images, p, whole);
      const std::string name = d.name + " " + std::to_string(int(p.lean));
      const Off cpu = off(name + " cpu", got, same, &covered), light = off(name, got, want, &whole);
      std::printf("[painted] %-14s: %.3f of 255 rms, %.1f at %u,%u to the CPU; %.3f rms to the flat drawing, which as narrow is off by %.3f itself\n", name.c_str(), cpu.rms, cpu.most, cpu.x, cpu.y, light.rms, level);
      EXPECT_LE(cpu.most, 1.1);
      EXPECT_LT(light.rms, 1.2 * level);  // strokes finer than a pixel are read as one, flat ones too
    }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// What has no other form than a picture is one wherever it is: standing on a floor, through another, beside the camera, edge
// on, or out of sight; and with a shutter it is the mean of its moments.
TEST(PaintedGpu, WhereverACardIsAndWithAShutterTheMeanOfItsMoments) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  Drawer draw(*dev);
  Drawing d;
  for (Drawing& one : drawings())
    if (one.name == "gradients 1") d = std::move(one);
  ASSERT_FALSE(d.content->draws.empty());
  using Way = std::function<scene::Mat4(double)>;  // of the shutter, 0 to 1
  const auto at = [](std::array<double, 3> x, std::array<double, 3> y, std::array<double, 3> o, double size) {
    scene::Mat4 m{};
    for (std::size_t k = 0; k < 3; ++k) m[k] = float(size * x[k]), m[4 + k] = float(size * y[k]), m[12 + k] = float(o[k]);
    m[8] = float(x[1] * y[2] - x[2] * y[1]), m[9] = float(x[2] * y[0] - x[0] * y[2]), m[10] = float(x[0] * y[1] - x[1] * y[0]), m[15] = 1;
    return m;
  };
  const double e = away();
  const auto turned = [&](double a, std::array<double, 3> o, double size) { return at({std::cos(a), 0, std::sin(a)}, {0, 1, 0}, o, size); };
  const Way floor = [&](double) { return at({1, 0, 0}, {0, 0, -1}, {0, -30, -40}, 1); };
  struct Case {
    std::string name;
    std::vector<Way> cards;
    double rms;
    bool ortho = false;
  };
  const std::vector<Case> cases{
      {"upright exchange", {[&](double) { return turned(0, {-20, 0, 0}, .6); }, [&](double t) { return turned(0, {20, 0, 40 * t - 20}, .6); }}, 1.3, true},
      {"upright exchange twice", {[&](double) { return turned(0, {-20, 0, 0}, .6); }, [&](double t) { return turned(0, {20, 0, std::abs(t - .5) < .125 ? 20. : -20.}, .6); }}, 1, true},
      {"only in the middle", {[&](double t) { return turned(0, {0, 0, e - (std::abs(t - .5) < .125 ? 2. : .5)}, .5); }}, 1, true},
      {"through near", {[&](double t) { return turned(0, {0, 0, e - 2 + 2 * t}, .5); }}, 3.5, true},  // half the shutter, of which the sharp frames miss the last three before the plane
      {"through far", {[&](double t) { return turned(0, {0, 0, e - 100010 + 20 * t}, .5); }}, 1, true},
      {"sloping through near", {[&](double t) { return turned(.1, {0, 0, e - 5 + 8 * t}, .5); }}, 6, true},
      {"standing", {floor, [&](double t) { return turned(.5, {-30 + 6 * t, 0, -20}, .25); }, [&](double t) { return turned(0, {30, 0 + 4 * t, -30}, .25); }}, 2},
      {"through", {[&](double) { return turned(.6, {0, 0, 0}, .3); }, [&](double t) { return turned(-.6, {4 * t, 0, 0}, .3); }}, 2},
      {"through in time", {[&](double) { return turned(0, {0, 0, 0}, .3); }, [&](double t) { return turned(.01, {0, 0, -20 + 40 * t}, .3); }}, 2.5},
      {"turning past its edge", {[&](double t) { return turned(1.4 + .5 * t, {0, 0, 0}, .4); }}, 6},
      {"by the camera", {[&](double t) { return turned(0, {20, 10, e - 12 + 20 * t}, .1); }, [&](double) { return turned(.3, {0, 0, 0}, .3); }}, 12},
      {"out of sight", {[&](double t) { return turned(.3, {4000 + t, 0, 0}, .3); }}, .6},
      {"behind", {[&](double t) { return turned(.3, {0, 0, e + 500 + t}, .3); }}, .6},
      {"of no size", {[&](double) { return turned(.3, {0, 0, 0}, 0); }, [&](double) { return turned(0, {0, 0, 0}, 0); }}, .6},
      {"edge on", {[&](double) { return at({0, 0, -1}, {0, 1, 0}, {0, 0, 0}, .3); }}, .6},
  };
  constexpr U kInstants = 64;
  for (const Case& c : cases) {
    if (!only(c.name)) continue;
    SCOPED_TRACE(c.name);
    const auto frame = [&](std::span<const double> moments) {
      scene::DescriptionBuilder b;
      scene::View v;
      v.background = {.13f, .27f, .41f}, v.frame_size = {float(W), float(H)};
      v.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, float(-e), 1}, c.ortho ? schema::Projection::Orthographic : schema::Projection::Perspective, kFov, float(H), 1.f, 100000.f});
      b.view(v);
      for (const Way& way : c.cards) {
        scene::Card card;
        for (const double t : moments) card.plane.push_back(way(t));
        card.domain = schema::RadiometricDomain::DisplayReferred;
        b.card(std::move(card), d.content->draws, d.content->groups);
      }
      return b.finish();
    };
    std::vector<double> want(3 * W * H);
    std::vector<std::uint8_t> got;
    for (U k = 0; k < kInstants; ++k) {
      const double t = (k + .5) / kInstants;
      ASSERT_NO_FATAL_FAILURE(draw(frame({&t, 1}), got));
      for (std::size_t i = 0; i < want.size(); ++i) want[i] += light(got[i / 3 * 4 + i % 3] / 255.) / kInstants;
    }
    for (double& v : want) v = 255 * shown(v);
    std::vector<double> moments;
    for (U k = 0; k < 16; ++k) moments.push_back((k + .5) / 16);
    ASSERT_NO_FATAL_FAILURE(draw(frame(moments), got, 16));
    const Off o = off("blur " + c.name, got, want);
    std::printf("[painted] %-22s: %.3f of 255 rms, %.1f at %u,%u\n", c.name.c_str(), o.rms, o.most, o.x, o.y);
    EXPECT_LT(o.rms, c.rms);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}
}  // namespace
}  // namespace palladion::render::view3d::raster_test
