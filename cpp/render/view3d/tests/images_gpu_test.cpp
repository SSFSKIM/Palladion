// What images on a surface make of it (images.slang), on a GPU: each against the picture that the same material or the same
// normals give without one, and a colour against the image itself; by every path that shades a triangle.
#include <bit>
#include <deque>
#include <functional>
#include <numbers>

#include "palladion/eval/scales.h"
#include "palladion/gpu/testkit.h"
#include "palladion/ir/light_colour.h"
#include "palladion/scene/stop_colours.h"
#include "raster_frames.h"

namespace palladion::render::view3d::raster_test {
namespace {
namespace tk = gpu::testkit;
using Kind = schema::SurfaceMapKind;
using Bytes = std::vector<std::uint8_t>;
constexpr U kWidth = 96, kHeight = 64;

struct Sheets : Meshes {
  /// A square from (-1, -1) to (1, 1) that faces the camera, u to the right and v upwards; `skin` with what images lie by.
  /// `normal`: of all its corners, else each has its own.
  ir::Hash square(std::array<double, 3> normal, bool skin, bool flat = false) {
    std::vector<double> p, n, uv, uv2, t;
    for (const auto& [x, y] : {std::pair{-1., -1.}, {1., -1.}, {1., 1.}, {-1., 1.}}) {
      p.insert(p.end(), {x, y, 0});
      n.insert(n.end(), normal.begin(), normal.end());
      uv.insert(uv.end(), {(x + 1) / 2, (y + 1) / 2});
      uv2.insert(uv2.end(), {x, -y});
      t.insert(t.end(), {1, 0, 0, 1});
    }
    const std::vector<U> at{0, 1, 2, 0, 2, 3};
    flatbuffers::FlatBufferBuilder fb;
    fb.Finish(schema::CreateMeshDataDirect(fb, &p, flat ? nullptr : &n, skin ? &uv : nullptr, &at, nullptr, nullptr, skin ? &uv2 : nullptr, skin ? &t : nullptr));
    return keep(fb);
  }
  ir::Hash image(U w, U h, const std::function<std::array<U, 4>(U, U)>& texel) {
    Bytes px;
    for (U y = 0; y < h; ++y)
      for (U x = 0; x < w; ++x)
        for (U c : texel(x, y)) px.push_back(std::uint8_t(c));
    flatbuffers::FlatBufferBuilder fb;
    fb.Finish(schema::CreateImageDataDirect(fb, w, h, &px));
    return keep(fb);
  }
  ir::Hash plain(U r, U g, U b, U a = 255) {
    return image(4, 4, [=](U, U) { return std::array<U, 4>{r, g, b, a}; });
  }
  ir::Hash keep(const flatbuffers::FlatBufferBuilder& fb) {
    const std::span<const std::uint8_t> b(fb.GetBufferPointer(), fb.GetSize());
    const auto h = ir::blake3(b);
    bytes[h].assign(b.begin(), b.end());
    return h;
  }
};

scene::SurfaceMap on(Kind kind, ir::Hash image) {
  scene::SurfaceMap m;
  m.kind = kind, m.image = image;
  m.to_image = {1, 0, 0, -1, 0, 1};  // upright over the unit square: its first row at v = 1
  return m;
}

scene::Draw3 sheet(ir::Hash mesh, bool lit = true) {
  scene::Draw3 d;
  d.mesh = mesh;
  d.model = {scene::Mat4{1.5f, 0, 0, 0, 0, 1.5f, 0, 0, 0, 0, 1.5f, 0, 0, 0, 0, 1}};
  d.domain = lit ? schema::RadiometricDomain::SceneReferred : schema::RadiometricDomain::DisplayReferred;
  d.material = {{1, 1, 1, 1}, lit ? 1.f : 0.f, lit ? 1.f : 0.f, {}};
  d.double_sided = true;
  d.entity = 5;
  return d;
}

std::shared_ptr<const scene::FrameDescription> show(std::vector<scene::Draw3> draws, U steps = 1, float sky = 1, float sun = 1) {
  scene::DescriptionBuilder b;
  scene::View v;
  v.background = {.13f, .27f, .41f};
  v.frame_size = {12, 8};
  // 4 units high at the squares' depth, so a pixel is 1 / 16.
  for (U k = 0; k < steps; ++k) v.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -1e-4f * float(k), 0, -4, 1}, schema::Projection::Orthographic, 1, 4, .1f, 100.f});
  b.view(v);
  b.light({{.3f, .5f, 1}, {1, .9f, .8f}, 3 * sun});  // from in front
  b.environment({.35f * sky, .3f * sky, .4f * sky});
  for (auto& d : draws) b.draw3(d);
  return b.finish();
}

class Films {
 public:
  explicit Films(gpu::Device& d) : dev_(d), store_(d), reg_(registry(false)) {
    std::string why;
    pl_ = Pipelines::warm(*reg_, d, nullptr, &why);
    EXPECT_TRUE(pl_) << why;
  }
  struct How {
    bool fused = false, two_views = false;
    U steps = 1;
    float sky = 1, sun = 1;
  };
  Bytes picture(const Meshes& meshes, const std::vector<scene::Draw3>& draws, How how) {
    return picture(meshes, show(draws, how.steps, how.sky, how.sun), how);
  }
  Bytes picture(const Meshes& meshes, std::shared_ptr<const scene::FrameDescription> shown, How how) {
    Bytes out;
    Ask ask;
    ask.width = kWidth, ask.height = kHeight, ask.steps = how.steps, ask.fused = how.fused, ask.two_views = how.two_views;
    ask.transform = "Khronos PBR Neutral";
    // More than a first view of so few pixels is given, so that a surface in the lists is whole at once.
    ask.pools = {{"nodes", A(kWidth) * kHeight * 16}, {"tail32", 60'000}, {"lists", A(kWidth) * kHeight}};
    // Surfaces one behind another may ask for more, once.
    std::size_t known = 0;
    for (int asked = 0; known != ask.pools.size() && !::testing::Test::HasFatalFailure(); ++asked) {
      if (asked == 4) {
        ADD_FAILURE() << "it asks for more every time: " << ask.pools.back().first << " " << ask.pools.back().second;
        break;
      }
      known = ask.pools.size();
      Frame f;
      [&] {
        ASSERT_NO_FATAL_FAILURE(instantiate_frame(dev_, reg_, pl_, shown, meshes, store_, ask, f));
        ASSERT_NO_FATAL_FAILURE(run(dev_, nullptr, f, out, nullptr, &ask.pools));
      }();
    }
    EXPECT_EQ(out.size(), kWidth * kHeight * 4u);
    return out;
  }

 private:
  gpu::Device& dev_;
  TestStore store_;
  std::shared_ptr<const RegistrySnapshot> reg_;
  std::shared_ptr<const Pipelines> pl_;
};

/// The paths that shade: a view's own resolve, the form that shades where it writes, the lists of what is transparent, and
/// a moving shutter's two views.
struct Path {
  const char* name;
  Films::How how;
  bool lists = false;
};
constexpr Path kEveryPath[] = {{"resolve", {}}, {"fused", {.fused = true}}, {"lists", {}, true}, {"shutter", {.two_views = true, .steps = 4}}};
/// Two views are registered for VulkanCore alone.
std::span<const Path> paths(const gpu::Device& d) { return std::span(kEveryPath).first(d.deviceClass() == gpu::DeviceClass::VulkanCore ? 4 : 3); }

int most(const Bytes& a, const Bytes& b) {
  if (a.size() != b.size() || a.empty()) return 999;
  int m = 0;
  for (std::size_t i = 0; i < a.size(); ++i) m = std::max(m, std::abs(int(a[i]) - int(b[i])));
  return m;
}

double linear_of(double c) { return c <= .04045 ? c / 12.92 : std::pow((c + .055) / 1.055, 2.4); }
double encoded(double v) { return v <= .0031308 ? v * 12.92 : 1.055 * std::pow(v, 1 / 2.4) - .055; }

TEST(ImagesGpu, AColourIsTheImageAtEachPlace) {
  PLD_GPU_OPEN(dev, tk::options());
  Films films(*dev);
  Sheets s;
  const auto texel = [](int x, int y, int c) { return c == 3 ? 255u : U((x * 53 + y * 97 + c * 71) % 256); };
  const auto image = s.image(8, 8, [&](U x, U y) { return std::array<U, 4>{texel(int(x), int(y), 0), texel(int(x), int(y), 1), texel(int(x), int(y), 2), 255}; });
  const auto mesh = s.square({0, 0, 1}, true);
  const auto wrapped = [](schema::Spread w, int i) {
    const int m = ((i % 8) + 8) % 8, r = ((i % 16) + 16) % 16;
    return w == schema::Spread::Repeat ? m : w == schema::Spread::Reflect ? (r < 8 ? r : 15 - r) : std::clamp(i, 0, 7);
  };
  for (const Path& path : paths(*dev))
    for (const auto wrap : {schema::Spread::Pad, schema::Spread::Repeat, schema::Spread::Reflect})
      for (const bool squares : {false, true}) {
        SCOPED_TRACE(std::string(path.name) + (squares ? " squares " : " ") + schema::EnumNameSpread(wrap));
        scene::Draw3 d = sheet(mesh, false);
        auto m = on(Kind::Color, image);
        // Turned a quarter, half the size and moved, so that past its edges shows.
        m.to_image = {0, -.75f, .75f, 0, -.2f, 1.1f};
        m.wrap_u = m.wrap_v = wrap, m.pixelated = squares;
        d.maps.push_back(m);
        d.translucent = path.lists;
        const Bytes got = films.picture(s, {d}, path.how);
        ASSERT_FALSE(got.empty());
        // The square is 48 px a side round the middle of the frame.
        int worst = 0;  // how many are off
        for (int y = 9; y < 55; ++y)
          for (int x = 25; x < 71; ++x) {
            const double u = (x + .5 - 24) / 48, v = 1 - (y + .5 - 8) / 48;
            const double at[2] = {(.75 * v - .2) * 8 - .5, (-.75 * u + 1.1) * 8 - .5};
            for (int c = 0; c < 3; ++c) {
              double want = 0;
              const int i = int(std::floor(at[0])), j = int(std::floor(at[1]));
              const double fx = at[0] - i, fy = at[1] - j;
              if (squares) {
                if (std::abs(fx - .5) < .02 || std::abs(fy - .5) < .02) continue;
                want = texel(wrapped(wrap, i + (fx > .5)), wrapped(wrap, j + (fy > .5)), c) / 255.;
              } else {
                for (int k = 0; k < 4; ++k)
                  want += (k & 1 ? fx : 1 - fx) * (k & 2 ? fy : 1 - fy) * linear_of(texel(wrapped(wrap, i + (k & 1)), wrapped(wrap, j + (k >> 1)), c) / 255.);
                want = encoded(want);
              }
              const double have = got[(std::size_t(y) * kWidth + std::size_t(x)) * 4 + std::size_t(c)] / 255.;
              // Half a code, and in linear light the filter's weights, of 8 bits each way. What is see-through keeps its colour's
              // root in nine bits: up to a quarter more, which with a driver's own rounding can show the next code.
              const double code = (path.lists ? 1.25 : .75) / 255;
              const double room = squares ? 0 : 1 / 256.;
              worst += have > encoded(linear_of(want) + room) + code || have < encoded(std::max(linear_of(want) - room, 0.)) - code;
            }
          }
        EXPECT_EQ(worst, 0);
      }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A round thing has slender triangles, several to a pixel, and the middle of a pixel lies beside most of those that it sees. What
// they wear lies there as on the same sheet of two triangles: a border across them is not frayed along them.
TEST(ImagesGpu, ASlenderTriangleWearsWhatLiesBesideIt) {
  PLD_GPU_OPEN(dev, tk::options());
  Films films(*dev);
  Sheets s;
  const auto image = s.image(16, 16, [](U, U y) { return y / 4 % 2 ? std::array<U, 4>{200, 30, 40, 255} : std::array<U, 4>{230, 225, 210, 255}; });
  const auto stops = scene::make_stop_list({{0, {.9f, .1f, .1f, 1}}, {.4f, {.1f, .8f, .2f, 1}}, {1, {.2f, .3f, 1, 1}}}, schema::Interpolation::OkLab, false);
  constexpr U kStrips = 113;  // over 48 pixels
  std::vector<double> p, n, uv;
  std::vector<U> at;
  for (U i = 0; i <= kStrips; ++i)
    for (const double y : {-1., 1.}) {
      const double x = 2. * i / kStrips - 1;
      p.insert(p.end(), {x, y, 0}), n.insert(n.end(), {0, 0, 1}), uv.insert(uv.end(), {(x + 1) / 2, (y + 1) / 2});
      if (y > 0 && i > 0) at.insert(at.end(), {2 * i - 2, 2 * i, 2 * i + 1, 2 * i - 2, 2 * i + 1, 2 * i - 1});
    }
  flatbuffers::FlatBufferBuilder fb;
  fb.Finish(schema::CreateMeshDataDirect(fb, &p, &n, &uv, &at));
  const auto strips = s.keep(fb), square = s.square({0, 0, 1}, true);
  for (const Path& path : paths(*dev))
    for (const bool wears : {true, false}) {
      SCOPED_TRACE(std::string(path.name) + (wears ? ", an image" : ", a colour by its height"));
      const auto draw = [&](ir::Hash mesh) {
        scene::Draw3 d = sheet(mesh, !wears);
        d.translucent = path.lists;
        if (wears) {
          d.maps.push_back(on(Kind::Color, image));
        } else {
          d.color_by = scene::ValueColor{schema::SurfaceValue::Y, -.8f, .9f, stops};
          d.material.base_color = {0, 0, 0, 1};
        }
        return d;
      };
      const Bytes got = films.picture(s, {draw(strips)}, path.how), want = films.picture(s, {draw(square)}, path.how);
      ASSERT_EQ(got.size(), want.size());
      int worst = 0;
      for (U y = 9; y < 55; ++y)  // the square is 48 px a side round the middle
        for (U x = 25; x < 71; ++x)
          for (U c = 0; c < 3; ++c) {
            const std::size_t k = (std::size_t(y) * kWidth + x) * 4 + c;
            worst = std::max(worst, std::abs(int(got[k]) - int(want[k])));
          }
      EXPECT_LE(worst, 2);
    }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A sky's picture behind everything: each pixel has what lies its way, wherever the camera looks and however the sky is turned.
TEST(ImagesGpu, ASkysPictureLiesAllRound) {
  PLD_GPU_OPEN(dev, tk::options());
  Films films(*dev);
  Sheets s;
  constexpr int kWide = 64, kHigh = 32;
  // Below where the look bends it, and one channel dark, so that the look leaves the others alone.
  const auto value = [](int x, int y, int c) { return c == 1 ? 0 : .05 + .6 * double((x * 37 + y * 59 + c * 23) % 64) / 63; };
  std::vector<std::uint16_t> halves;
  for (int y = 0; y < kHigh; ++y)
    for (int x = 0; x < kWide; ++x)
      for (int c = 0; c < 3; ++c) halves.push_back(std::bit_cast<std::uint16_t>(_Float16(value(x, y, c))));
  flatbuffers::FlatBufferBuilder fb;
  fb.Finish(schema::CreateImageDataDirect(fb, kWide, kHigh, nullptr, nullptr, 3, &halves));
  using V = std::array<double, 3>;
  const auto cross = [](const V& a, const V& b) { return V{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; };
  // The sky's three axes in the world: as it is, and turned about two others than the vertical.
  const double r = std::sqrt(.5), q = std::sqrt(3) / 2;
  const std::array<V, 3> upright{V{1, 0, 0}, V{0, 1, 0}, V{0, 0, 1}}, turned{V{r, r * .5, r * q}, V{-r, r * .5, r * q}, V{0, -q, .5}};
  const std::pair<V, V> looks[] = {{{0, 1, 0}, {0, 0, 1}}, {{1, 0, 0}, {0, 0, 1}}, {{0, -1, 0}, {0, 0, 1}}, {{-1, 0, 0}, {0, 0, 1}},
                                   {{0, 0, 1}, {0, 1, 0}}, {{0, 0, -1}, {r, r, 0}}};
  const auto image = s.keep(fb);
  const auto drawn = [&](const V& ahead, const V& up, const std::array<V, 3>& axes, U steps, bool pane) {
    const V right = cross(ahead, up);
    scene::DescriptionBuilder b;
    scene::View v;
    v.background = {.13f, .27f, .41f};
    v.frame_size = {12, 8};
    scene::CameraStep c;
    c.projection = schema::Projection::Perspective, c.vertical_fov = float(std::numbers::pi / 2), c.near = .1f, c.far = 1000;
    for (std::size_t k = 0; k < 3; ++k)
      c.view_from_world[4 * k] = float(right[k]), c.view_from_world[4 * k + 1] = float(up[k]), c.view_from_world[4 * k + 2] = float(-ahead[k]);
    c.view_from_world[15] = 1;
    v.steps.push_back(c);
    if (steps > 1) c.view_from_world[12] = 1e-6f, v.steps.resize(steps, c);
    b.view(v);
    scene::Draw3 sky;
    sky.mesh = scene::sky_box();
    scene::Mat4 m{};
    for (std::size_t a = 0; a < 3; ++a)
      for (std::size_t k = 0; k < 3; ++k) m[4 * a + k] = float(axes[a][k] * 400);
    m[15] = 1;
    sky.model = {m};
    sky.material = {{0, 0, 0, 1}, 0, 0, {1.2f, 1.2f, 1.2f}};  // the exposure takes 1.2 off
    sky.maps.push_back({Kind::Emission, image, {1, 0, 0, 1, 0, 0}, schema::Spread::Repeat, schema::Spread::Pad});
    b.draw3(sky);
    if (pane) {  // half of it is taken by black glass
      scene::Draw3 d = sheet(s.square({0, 0, 1}, false), false);
      scene::Mat4 at{};
      for (std::size_t k = 0; k < 3; ++k)
        at[k] = float(right[k] * 20), at[4 + k] = float(up[k] * 20), at[8 + k] = float(-ahead[k]), at[12 + k] = float(ahead[k] * 5);
      at[15] = 1;
      d.model = {at};
      d.material.base_color = {0, 0, 0, .5f}, d.translucent = true;
      b.draw3(d);
    }
    return b.finish();
  };
  for (const Path& path : paths(*dev))
    for (const auto& axes : {upright, turned})
      for (const auto& [ahead, up] : looks) {
        SCOPED_TRACE(std::string(path.name) + (axes == turned ? ", turned" : "") + ", towards " + std::to_string(ahead[0]) + " " + std::to_string(ahead[1]) + " " + std::to_string(ahead[2]));
        const Bytes got = films.picture(s, drawn(ahead, up, axes, path.how.steps, path.lists), path.how);
        ASSERT_FALSE(got.empty());
        const V right = cross(ahead, up);
        int worst = 0;
        for (int y = 0; y < int(kHeight); ++y)
          for (int x = 0; x < int(kWidth); ++x) {
            const double a = (x + .5 - kWidth / 2.) / (kHeight / 2.), e = (kHeight / 2. - y - .5) / (kHeight / 2.);
            V way{}, own{};
            for (std::size_t k = 0; k < 3; ++k) way[k] = ahead[k] + right[k] * a + up[k] * e;
            for (std::size_t k = 0; k < 3; ++k) own[k] = axes[k][0] * way[0] + axes[k][1] * way[1] + axes[k][2] * way[2];
            const double length = std::hypot(own[0], own[1], own[2]), high = std::acos(own[2] / length);
            if (std::min(high, std::numbers::pi - high) < .5) continue;  // where the columns meet a pixel covers more than one
            const double u = (.5 + std::atan2(own[0], own[1]) / (2 * std::numbers::pi)) * kWide - .5, w = high / std::numbers::pi * kHigh - .5;
            const int i = int(std::floor(u)), j = int(std::floor(w));
            for (int c = 0; c < 3; ++c) {
              double want = 0;
              for (int k = 0; k < 4; ++k)
                want += (k & 1 ? u - i : 1 - u + i) * (k & 2 ? w - j : 1 - w + j) *
                        value((i + (k & 1) + kWide) % kWide, std::clamp(j + (k >> 1), 0, kHigh - 1), c);
              want *= path.lists ? .5 : 1;
              const double have = got[(std::size_t(y) * kWidth + std::size_t(x)) * 4 + std::size_t(c)] / 255.;
              // The filter's weights have 8 bits each way.
              const double room = 1 / 128.;
              worst += have > encoded(want + room) + 1.25 / 255 || have < encoded(std::max(want - room, 0.)) - 1.25 / 255;
            }
          }
        EXPECT_LE(worst, 20);
      }
  EXPECT_TRUE(tk::noErrors(*dev));
}

TEST(ImagesGpu, EachKindIsAsTheMaterialWithItsNumbers) {
  PLD_GPU_OPEN(dev, tk::options());
  Films films(*dev);
  Sheets s;
  const auto bare = s.square({0, 0, 1}, false), mesh = s.square({0, 0, 1}, true), flat = s.square({0, 0, 1}, true, true);
  const auto code = [](double c) { return linear_of(c / 255); };
  scene::Draw3 base = sheet(bare);
  base.material = {{.45f, .35f, .25f, 1}, .8f, .9f, {.1f, .08f, .04f}, 4};
  struct Look {
    const char* name;
    std::vector<scene::SurfaceMap> maps;
    std::function<void(scene::Draw3&)> plain;
  };
  auto weak = on(Kind::Occlusion, s.plain(102, 0, 0));
  weak.strength = .5f;
  auto second = on(Kind::Color, s.plain(188, 100, 220));
  second.uv_set = 1;
  auto alpha = on(Kind::Color, s.plain(255, 255, 255, 102));
  alpha.alpha = true;
  const std::vector<Look> looks = {
      {"colour", {second}, [&](auto& d) { d.material.base_color = {float(.45 * code(188)), float(.35 * code(100)), float(.25 * code(220)), 1}; }},
      {"metal and roughness", {on(Kind::MetalRoughness, s.plain(9, 128, 64))}, [](auto& d) { d.material.roughness *= 128 / 255.f, d.material.metalness *= 64 / 255.f; }},
      {"emission", {on(Kind::Emission, s.plain(50, 200, 255))}, [&](auto& d) { d.material.emission = {float(.1 * code(50)), float(.08 * code(200)), .04f}; }},
      {"specular", {on(Kind::Specular, s.plain(9, 9, 9, 51))}, [](auto& d) { d.material.specular *= .2f; }},
      {"metal and roughness, specular", {on(Kind::MetalRoughness, s.plain(9, 128, 64)), on(Kind::Specular, s.plain(9, 9, 9, 51))}, [](auto& d) { d.material.roughness *= 128 / 255.f, d.material.metalness *= 64 / 255.f, d.material.specular *= .2f; }},
      {"a level normal", {on(Kind::Normal, s.plain(128, 128, 255))}, [](auto&) {}},
      {"no alpha", {[&] { auto m = alpha; m.alpha = false; return m; }()}, [](auto&) {}},
      {"alpha", {alpha}, [](auto& d) { d.material.base_color[3] = .4f, d.translucent = true; }},
  };
  for (const Path& path : paths(*dev))
    for (const Look& look : looks)
      for (const auto on_mesh : {mesh, flat}) {
        SCOPED_TRACE(std::string(path.name) + " " + look.name + (on_mesh == flat ? ", flat" : ""));
        scene::Draw3 a = base, b = base;
        a.mesh = on_mesh, a.maps = look.maps;
        look.plain(b);
        a.translucent = b.translucent = b.translucent || path.lists;
        const Bytes with = films.picture(s, {a}, path.how), without = films.picture(s, {b}, path.how);
        EXPECT_LE(most(with, without), 1);
        if (std::string(look.name) != "a level normal" && std::string(look.name) != "no alpha") {
          scene::Draw3 c = base;
          c.translucent = a.translucent;
          EXPECT_GT(most(with, films.picture(s, {c}, path.how)), std::string(look.name) == "specular" ? 3 : 8) << "the image does not show";  // of a metal it takes little
        }
      }
  // Occlusion takes from the light of all sides and leaves the lamp's: as a sky so much darker.
  for (const Path& path : paths(*dev)) {
    SCOPED_TRACE(path.name);
    scene::Draw3 a = base, b = base;
    a.mesh = mesh, a.maps = {weak};
    a.translucent = b.translucent = path.lists;
    Films::How dim = path.how;
    dim.sky = .7f;  // 1 + strength * (102 / 255 - 1)
    const Bytes with = films.picture(s, {a}, path.how);
    EXPECT_LE(most(with, films.picture(s, {b}, dim)), 1);
    EXPECT_GT(most(with, films.picture(s, {b}, path.how)), 4) << "the image does not show";
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Numbers past their range, as a tween that overshoots makes them, are held to it: after an image's are multiplied in, and
// a lit surface's colours as light, for which one may have to be past the range of sRGB. But not the colour of a lit
// surface that is no metal, which may be stated so.
TEST(ImagesGpu, WhatPassesItsRangeIsHeld) {
  PLD_GPU_OPEN(dev, tk::options());
  Films films(*dev);
  Sheets s;
  const auto bare = s.square({0, 0, 1}, false), mesh = s.square({0, 0, 1}, true);
  auto alpha = on(Kind::Color, s.plain(188, 188, 188, 102));
  alpha.alpha = true;
  const float grey = float(linear_of(188 / 255.));  // a half, near enough
  struct Row {
    const char* name;
    std::vector<scene::SurfaceMap> maps;
    scene::Material past, held;
    bool lit = true, clear = false;
  };
  const auto held = [](std::array<float, 3> c, float most) {
    auto light = ir::to_light(c);
    for (float& v : light) v = std::clamp(v, 0.f, most);
    return ir::from_light(light);
  };
  const auto lit = [&](std::array<float, 3> base, float most, float metal, float rough, std::array<float, 3> emission) {
    const auto b = held(base, most), e = held(emission, 1e9f);
    return scene::Material{{b[0], b[1], b[2], 1}, metal, rough, {e[0], e[1], e[2]}};
  };
  const std::vector<Row> rows = {
      {"over", {}, {{1, .5f, .9f, 1}, .4f, 1.7f, {.1f, 0, .2f}}, lit({1, .5f, .9f}, 1e9f, .4f, 1, {.1f, 0, .2f})},
      {"a metal over", {}, {{1.4f, .5f, 1.1f, 1}, 1, .4f, {}}, lit({1.4f, .5f, 1.1f}, 1, 1, .4f, {})},
      {"metal over, the rest under", {}, {{.6f, -.3f, .5f, 1}, 1.6f, .5f, {-.3f, .1f, 0}}, lit({.6f, -.3f, .5f}, 1, 1, .5f, {-.3f, .1f, 0})},
      {"metal and roughness under", {}, {{.6f, .3f, .5f, 1}, -.8f, -.6f, {}}, {{.6f, .3f, .5f, 1}, 0, 0, {}}},
      {"unlit", {}, {{1.4f, -.3f, .5f, 1}, 0, 0, {}}, {{1, 0, .5f, 1}, 0, 0, {}}, false},
      {"times an image",
       {alpha, on(Kind::MetalRoughness, s.plain(0, 128, 51))},
       {{1.5f, 1.9f, .5f, 1.75f}, 2, 1.5f, {}},
       {{1.5f * grey, 1.9f * grey, .5f * grey, .7f}, .4f, 1.5f * 128 / 255, {}},
       true,
       true}};
  for (const Path& path : paths(*dev))
    for (const Row& row : rows) {
      SCOPED_TRACE(std::string(path.name) + " " + row.name);
      scene::Draw3 a = sheet(row.maps.empty() ? bare : mesh, row.lit), b = sheet(bare, row.lit);
      a.material = row.past, a.maps = row.maps, b.material = row.held;
      a.translucent = b.translucent = row.clear || path.lists;
      EXPECT_LE(most(films.picture(s, {a}, path.how), films.picture(s, {b}, path.how)), 1);
    }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// An author may state colours brighter than one under light that is as much fainter, so that nothing of it is mirrored: what
// they send on is what was meant.
TEST(ImagesGpu, AColourAboveOneIsLitAsItIsStated) {
  PLD_GPU_OPEN(dev, tk::options());
  Films films(*dev);
  Sheets s;
  const auto bare = s.square({0, 0, 1}, false), mesh = s.square({0, 0, 1}, true);
  const auto half = on(Kind::Color, s.plain(188, 188, 188, 255));
  const float grey = float(linear_of(188 / 255.));
  for (const Path& path : paths(*dev))
    for (const bool image : {false, true}) {
      SCOPED_TRACE(std::string(path.name) + (image ? " with an image" : ""));
      scene::Draw3 a = sheet(image ? mesh : bare), b = sheet(bare);
      const float by = 60 / (image ? grey : 1);
      a.material = {{.6f * by, .3f * by, .2f * by, 1}, 0, 1, {}}, b.material = {{.6f, .3f, .2f, 1}, 0, 1, {}};
      if (image) a.maps.push_back(half);
      a.translucent = b.translucent = path.lists;
      Films::How faint = path.how;
      faint.sky = faint.sun = 1 / 60.f;
      const Bytes stated = films.picture(s, {a}, faint), meant = films.picture(s, {b}, path.how);
      EXPECT_LE(most(stated, meant), 12);  // what the bright light mirrors, 4% of it, the faint one has not
      EXPECT_GT(most(stated, films.picture(s, {b}, faint)), 60);
    }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// And one with less of a colour than none, richer than the screen's own: the two halves of a colour's light add to it.
TEST(ImagesGpu, AColourBelowNoneTakesFromWhatIsMirrored) {
  PLD_GPU_OPEN(dev, tk::options());
  Films films(*dev);
  Sheets s;
  const auto bare = s.square({0, 0, 1}, false);
  for (const Path& path : paths(*dev)) {
    if (path.lists) continue;  // what is seen through keeps no light below none
    SCOPED_TRACE(path.name);
    const auto red = [&](float base) {
      scene::Draw3 d = sheet(bare);
      d.material = {{base, .3f, .3f, 1}, 0, 1, {}};
      const Bytes p = films.picture(s, {d}, path.how);
      return linear_of(p[(kHeight / 2 * kWidth + kWidth / 2) * 4] / 255.);
    };
    const double none = red(0), less = red(-.01f), more = red(.01f);
    EXPECT_GT(none - less, .4 * (more - none)) << less << " " << none << " " << more;
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// An image that leans the normal, against corners that lean as much: seen from the front and from behind, mirrored, and at
// half its strength.
TEST(ImagesGpu, ANormalLeansTheSurface) {
  PLD_GPU_OPEN(dev, tk::options());
  Films films(*dev);
  Sheets s;
  const double x = 191 / 127.5 - 1, y = 77 / 127.5 - 1, z = std::sqrt(1 - x * x - y * y);
  const auto image = s.plain(191, 77, U(std::lround((z + 1) * 127.5)));
  const auto mesh = s.square({0, 0, 1}, true);
  for (const Path& path : paths(*dev))
    for (const float strength : {1.f, .5f})
      for (const int turned : {0, 1, 2}) {
        SCOPED_TRACE(std::string(path.name) + " " + std::to_string(strength) + " turned " + std::to_string(turned));
        scene::Draw3 a = sheet(mesh);
        a.material = {{.9f, .5f, .3f, 1}, .3f, .4f, {}};
        if (turned == 1) a.model[0].turn[0] = -1.5f, a.model[0].turn[10] = -1.5f;  // about y: seen from behind
        if (turned == 2) a.model[0].turn[0] = -1.5f;                          // mirrored
        a.translucent = path.lists;
        scene::Draw3 b = a;
        b.mesh = s.square({x * strength, y * strength, z}, false);
        auto m = on(Kind::Normal, image);
        m.strength = strength;
        a.maps.push_back(m);
        EXPECT_LE(most(films.picture(s, {a}, path.how), films.picture(s, {b}, path.how)), 2);
      }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// An image's slopes are those of the surface in the scene: on one that is stretched unevenly it leans as far, and one that is
// turned or mirrored on the surface leans it the way it then lies.
TEST(ImagesGpu, ANormalLeansAStretchedSurfaceAsFarAndTurnsWithItsImage) {
  PLD_GPU_OPEN(dev, tk::options());
  Films films(*dev);
  Sheets s;
  const double x = 191 / 127.5 - 1, y = 77 / 127.5 - 1, z = std::sqrt(1 - x * x - y * y);
  const auto image = s.plain(191, 77, U(std::lround((z + 1) * 127.5)));
  const auto mesh = s.square({0, 0, 1}, true);
  struct Lie {
    const char* name;
    scene::Affine2 to_image;
    double x, y;  // where the image's lean then points
  };
  // The image's place from u and v: its own right and its rows downwards.
  const Lie lies[] = {{"as it is", {1, 0, 0, -1, 0, 1}, x, y},
                      {"a quarter turn", {0, 1, 1, 0, 0, 0}, -y, x},
                      {"half a turn, three times", {-3, 0, 0, 3, 0, 0}, -x, -y},
                      {"mirrored", {-1, 0, 0, -1, 1, 1}, -x, y}};
  for (const Path& path : paths(*dev))
    for (const Lie& lie : lies) {
      SCOPED_TRACE(std::string(path.name) + " " + lie.name);
      scene::Draw3 a = sheet(mesh);
      a.material = {{.9f, .5f, .3f, 1}, .3f, .4f, {}};
      a.translucent = path.lists;
      scene::Draw3 b = a;
      a.model[0].turn[0] = 2, a.model[0].turn[5] = 1.1f, a.model[0].turn[10] = .1f;
      b.model[0].turn[0] = 2, b.model[0].turn[5] = 1.1f, b.model[0].turn[10] = 1;
      // The corners' normals are taken through the inverse of the stretch.
      b.mesh = s.square({lie.x * 2, lie.y * 1.1, z}, false);
      auto m = on(Kind::Normal, image);
      m.to_image = lie.to_image, m.wrap_u = m.wrap_v = schema::Spread::Repeat;
      a.maps.push_back(m);
      EXPECT_LE(most(films.picture(s, {a}, path.how), films.picture(s, {b}, path.how)), 2);
    }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Holes: from near, what is left is what a mesh of that shape shows, and from far as many samples see it as its share.
TEST(ImagesGpu, AnImageCutsHoles) {
  PLD_GPU_OPEN(dev, tk::options());
  Films films(*dev);
  Sheets s;
  const auto image = s.image(8, 4, [](U x, U) { return std::array<U, 4>{255, 255, 255, x < 4 ? 0u : 255u}; });
  // One texel of four, and the sheet has eight texels a pixel.
  const auto fine = s.image(64, 64, [](U x, U y) { return std::array<U, 4>{255, 255, 255, x % 2 == 0 && y % 2 == 0 ? 255u : 0u}; });
  const auto mesh = s.square({0, 0, 1}, true);
  for (const Path& path : paths(*dev)) {
    SCOPED_TRACE(path.name);
    scene::Draw3 a = sheet(mesh);
    a.material = {{.9f, .5f, .3f, 1}, .3f, .4f, {}};
    a.translucent = path.lists;
    scene::Draw3 behind = sheet(mesh);
    behind.model[0].at[2] = -1, behind.material.base_color = {.1f, .6f, .2f, 1};
    scene::Draw3 half = a;
    half.model[0].turn[0] = .75f, half.model[0].at[0] = .75f;
    a.cut = .5f;
    a.maps.push_back(on(Kind::Cut, image));
    EXPECT_LE(most(films.picture(s, {a, behind}, path.how), films.picture(s, {half, behind}, path.how)), 1);

    scene::Draw3 far = sheet(mesh, false);
    far.translucent = path.lists;
    far.cut = .5f;
    auto m = on(Kind::Cut, fine);
    m.to_image = {6, 0, 0, -6, 0, 0}, m.wrap_u = m.wrap_v = schema::Spread::Repeat;
    far.maps.push_back(m);
    scene::Draw3 black = sheet(mesh, false);
    black.model[0].at[2] = -1, black.material.base_color = {0, 0, 0, 1};
    const auto light = [&](std::vector<scene::Draw3> draws) {
      const Bytes got = films.picture(s, std::move(draws), path.how);
      double sum = 0;
      for (std::size_t y = 12; y < 52 && !got.empty(); ++y)
        for (std::size_t x = 28; x < 68; ++x) sum += linear_of(got[(y * kWidth + x) * 4] / 255.) / (40 * 40);
      return sum;
    };
    EXPECT_NEAR(light({far, black}), .25, .02);
    scene::Draw3 farther = far, third = far;  // each layer lets as much through of what is behind it
    farther.model[0].at[2] = -.3f, third.model[0].at[2] = -.6f;
    EXPECT_NEAR(light({far, farther, black}), 1 - .75 * .75, .03);
    EXPECT_NEAR(light({far, farther, third, black}), 1 - .75 * .75 * .75, .03);
    // Of two surfaces at one depth the later one is in front, whichever has holes.
    scene::Draw3 over = behind;
    over.model = a.model;
    EXPECT_LE(most(films.picture(s, {a, over}, path.how), films.picture(s, {over}, path.how)), 1);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A surface given as a formula has u and v from 0 to 1 over its domain: the ring's image has the colour of its place.
TEST(ImagesGpu, AFormulasSurfaceHasItsOwnPlaces) {
  PLD_GPU_OPEN(dev, tk::options());
  Films films(*dev);
  Sheets s;
  // Left half of one colour, right half of another, so the ring's half with sin(2 pi u) > 0 is the first.
  const auto image = s.image(64, 4, [](U x, U) { return x < 32 ? std::array<U, 4>{230, 30, 40, 255} : std::array<U, 4>{20, 60, 220, 255}; });
  scene::Draw3 d;
  d.kind = scene::Draw3::Kind::Kernel;
  d.kernel = {s.ring, s.ring_outputs, 1, {.4f}, 65, 17, {0, 1, 0, 1}};
  d.model = {scene::Mat4{1.2f, 0, 0, 0, 0, 1.2f, 0, 0, 0, 0, 1.2f, 0, 0, 0, 0, 1}};
  d.domain = schema::RadiometricDomain::DisplayReferred;
  d.material = {{1, 1, 1, 1}, 0, 0, {}};
  d.double_sided = true;
  auto m = on(Kind::Color, image);
  m.pixelated = true;
  d.maps.push_back(m);
  for (const Path& path : paths(*dev)) {
    SCOPED_TRACE(path.name);
    d.translucent = path.lists;
    const Bytes got = films.picture(s, {d}, path.how);
    ASSERT_FALSE(got.empty());
    U upper = 0, lower = 0;
    for (U y = 0; y < kHeight; ++y)
      for (U px = 0; px < kWidth; ++px) {
        const auto* p = got.data() + (std::size_t(y) * kWidth + px) * 4;
        const bool first = std::abs(p[0] - 230) < 3 && std::abs(p[2] - 40) < 3, last = std::abs(p[0] - 20) < 3 && std::abs(p[2] - 220) < 3;
        upper += first, lower += last;
        EXPECT_FALSE(first && y > kHeight / 2);
        EXPECT_FALSE(last && y + 1 < kHeight / 2);
      }
    EXPECT_GT(upper, 300u);
    EXPECT_GT(lower, 300u);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Colours at a mesh's vertices are mixed between them in linear light, and multiply what else colours it; an opacity there
// counts where the surface is not wholly opaque. Smooth and flat meshes hold them alike.
TEST(ImagesGpu, VerticesHaveColoursOfTheirOwn) {
  PLD_GPU_OPEN(dev, tk::options());
  Films films(*dev);
  Sheets s;
  const std::vector<double> p{-1, -1, 0, 1, -1, 0, 1, 1, 0, -1, 1, 0}, n{0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1};
  const std::vector<U> at{0, 1, 2, 0, 2, 3};
  const std::vector<float> three{1, 0, .2f, 0, .8f, .2f, 0, .8f, .2f, 1, 0, .2f}, four{1, 0, .2f, .25f, 0, .8f, .2f, .75f, 0, .8f, .2f, .75f, 1, 0, .2f, .25f};
  for (const Path& path : paths(*dev))
    for (const bool flat : {false, true})
      for (const bool faint : {false, true}) {
        if (faint && !path.lists) continue;
        SCOPED_TRACE(std::string(path.name) + (flat ? ", flat" : "") + (faint ? ", faint" : ""));
        flatbuffers::FlatBufferBuilder fb;
        fb.Finish(schema::CreateMeshDataDirect(fb, &p, flat ? nullptr : &n, nullptr, &at, nullptr, faint ? &four : &three));
        scene::Draw3 d = sheet(s.keep(fb), false);
        d.vertex_colors = true, d.translucent = path.lists;
        d.material.base_color = {1, .5f, 1, 1};
        const Bytes got = films.picture(s, {d}, path.how);
        ASSERT_FALSE(got.empty());
        int worst = 0;
        for (int y = 9; y < 55; ++y)
          for (int x = 25; x < 71; ++x) {
            const double u = (x + .5 - 24) / 48, colour[3] = {1 - u, .5 * .8 * u, .2}, behind[3] = {.13, .27, .41}, a = faint ? .25 + .5 * u : 1;
            for (int c = 0; c < 3; ++c) {
              // What is transparent lies over the background in linear light here.
              const double want = encoded(colour[c] * a + linear_of(behind[c]) * (1 - a)) * 255;
              worst = std::max(worst, int(std::abs(want - got[(std::size_t(y) * kWidth + std::size_t(x)) * 4 + std::size_t(c)])));
            }
          }
        EXPECT_LE(worst, 1);
      }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A number at each vertex, and one that a formula gives at each place, colour a surface as its x does where they are its x:
// under lines, moving or not.
TEST(ImagesGpu, ANumberOfItsOwnColoursASurface) {
  PLD_GPU_OPEN(dev, tk::options());
  Films films(*dev);
  Sheets s;
  const auto stops = scene::make_stop_list({{0, {.9f, .1f, .1f, 1}}, {.4f, {.1f, .8f, .2f, 1}}, {1, {.2f, .3f, 1, 1}}}, schema::Interpolation::OkLab, false);
  const std::vector<double> p{-1, -1, 0, 1, -1, 0, 1, 1, 0, -1, 1, 0}, n{0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1}, x{-1, 1, 1, -1};
  const std::vector<U> at{0, 1, 2, 0, 2, 3};
  flatbuffers::FlatBufferBuilder fb;
  fb.Finish(schema::CreateMeshDataDirect(fb, &p, &n, nullptr, &at, &x));
  scene::Draw3 mesh = sheet(s.keep(fb)), ring;
  ring.kind = scene::Draw3::Kind::Kernel;
  ring.kernel = {s.ring, s.ring_outputs, 1, {.4f}, 65, 17, {0, 1, 0, 1}};
  ring.model = {scene::Mat4{1.2f, 0, 0, 0, 0, 1.2f, 0, 0, 0, 0, 1.2f, 0, 0, 0, 0, 1}};
  ring.domain = schema::RadiometricDomain::SceneReferred;
  ring.material = {{1, 1, 1, 1}, 0, .5f, {}};
  ring.double_sided = true;
  for (const Path& path : paths(*dev))
    for (const bool formula : {false, true})
      for (const bool lined : {false, true}) {
        SCOPED_TRACE(std::string(path.name) + (formula ? ", formula" : ", mesh") + (lined ? ", lines" : ""));
        scene::Draw3 a = formula ? ring : mesh, b;
        a.translucent = path.lists;
        a.color_by = scene::ValueColor{schema::SurfaceValue::X, -.8f, .9f, stops};
        a.material.base_color = {0, 0, 0, 1};
        if (lined && formula) a.lines = scene::SurfaceLines{12, 6, {1, 1, 1, .6f}, .1f};
        if (formula && path.how.steps > 1) {
          a.kernel.params.clear();
          for (U k = 0; k < path.how.steps; ++k) a.kernel.params.push_back(.4f + .1f * float(k));
        }
        b = a;
        b.color_by->value = formula ? schema::SurfaceValue::Formula : schema::SurfaceValue::Vertex;
        if (formula) b.color_by->output = s.ring_outputs[0];
        const Bytes want = films.picture(s, {a}, path.how), got = films.picture(s, {b}, path.how);
        // But where a pixel's centre lies past the edge of the triangle it sees: a number is taken at the edge there.
        EXPECT_LE(most(got, want), formula ? 10 : 1);  // 8, and 9 in a shutter under lines
        std::size_t off = 0;
        for (std::size_t i = 0; i < want.size() && i < got.size(); ++i) off += std::abs(int(got[i]) - int(want[i])) > 1;
        EXPECT_LT(off, want.size() / 200);
        b.color_by->low = 0;
        EXPECT_GT(most(films.picture(s, {b}, path.how), want), 8) << "the number does not show";
      }
  EXPECT_TRUE(tk::noErrors(*dev));
}

/// The colours of `scale`, whose stops are `stops`, as a surface wears them.
scene::ValueColor worn(const eval::ColourScale& scale, std::vector<scene::GradientStop> stops, schema::SurfaceValue by, double low, double high,
                       const double (&none)[3], float share = 1) {
  scene::ValueColor c{by, float(low), float(high), nullptr, share};
  c.scale = scene::scale_of(scale, low, high, stops);
  for (std::size_t k = 0; k < 3; ++k) c.scale->none[k] = float(none[k]);
  c.stops = scene::make_stop_list(std::move(stops), scale.interpolation(), false);
  return c;
}

// A surface all of one number has that number's colour at each of its pixels, whichever side of an edge it is on: the numbers
// that the colours are put at, those next to them in 32 bits, and others far away.
TEST(ImagesGpu, WhatHasTheNumberOfAnEdgeHasOneColourAndTheScalesOwn) {
  PLD_GPU_OPEN(dev, tk::options());
  Films films(*dev);
  Sheets s;
  struct Case {
    std::vector<double> at;  // the numbers that the colours are put at, each held up to the next
    double low, high;
    bool ratio = false;
  };
  const Case cases[] = {{{0, 5}, 0, 25}, {{0, 3, 7}, 0, 11}, {{0, .1, .3, .7}, 0, 1}, {{-20, -3, .7, 13}, -20, 37}, {{1, 10, 100}, 1, 1000, true},
                        {{1, 3, 30, 70}, 1, 700, true}, {{25, 12, 5}, 25, 0}, {{1950, 1973, 1999.5}, 1950, 2020}, {{-1, -10, -30}, -1, -100, true}};
  constexpr double kNone[3] = {.5, .05, .5};
  const float inks[4][3] = {{.9f, .1f, .1f}, {.1f, .8f, .2f}, {.2f, .3f, 1}, {1, .9f, .3f}};
  constexpr int kAcross = 12, kDown = 6;  // patches, 4 by 8 pixels each
  for (const Case& c : cases) {
    std::vector<scene::GradientStop> stops;
    std::vector<eval::ColourScale::Stop> of;
    const auto place = [&](double v) { return c.ratio ? std::log(v / c.low) / std::log(c.high / c.low) : (v - c.low) / (c.high - c.low); };
    for (std::size_t i = 0; i < c.at.size(); ++i)
      for (const double p : {place(c.at[i]), i + 1 < c.at.size() ? place(c.at[i + 1]) : 1.})
        stops.push_back({float(p), {inks[i][0], inks[i][1], inks[i][2], 1}}), of.push_back({p, {inks[i][0], inks[i][1], inks[i][2]}});
    const eval::ColourScale scale(of, schema::Interpolation::OkLab, c.ratio ? schema::ScaleSpacing::Ratio : schema::ScaleSpacing::Even, std::nullopt);
    std::vector<double> numbers;
    for (const double v : c.at)
      for (const float x : {float(v), std::nextafter(float(v), 1e30f), std::nextafter(float(v), -1e30f), float(v) * 1000 + 7}) numbers.push_back(x);
    for (double& x : numbers)  // next to 0 lie numbers that a card takes for it
      if (x != 0 && std::abs(x) < 1e-30) x = std::copysign(1e-30, x);
    std::vector<double> p, n, value;
    std::vector<U> at;
    const auto number = [&](int i) { return numbers[std::size_t(i) % numbers.size()]; };
    for (int i = 0; i < kAcross * kDown; ++i) {
      const double w = 2. / kAcross, h = 2. / kDown, x0 = -1 + w * (i % kAcross), y0 = -1 + h * (i / kAcross);
      const U first = U(p.size() / 3);
      for (const auto& [x, y] : {std::pair{x0, y0}, {x0 + w, y0}, {x0 + w, y0 + h}, {x0, y0 + h}})
        p.insert(p.end(), {x, y, .05 * x}), n.insert(n.end(), {0, 0, 1}), value.push_back(number(i));
      for (const U k : {0u, 1u, 2u, 0u, 2u, 3u}) at.push_back(first + k);
    }
    flatbuffers::FlatBufferBuilder fb;
    fb.Finish(schema::CreateMeshDataDirect(fb, &p, &n, nullptr, &at, &value));
    scene::Draw3 d = sheet(s.keep(fb), false);
    d.color_by = worn(scale, stops, schema::SurfaceValue::Vertex, c.low, c.high, kNone);
    for (const Path& path : paths(*dev)) {
      SCOPED_TRACE(std::string(path.name) + ", from " + std::to_string(c.low) + " to " + std::to_string(c.high));
      d.translucent = path.lists;
      const Bytes got = films.picture(s, {d}, path.how);
      ASSERT_FALSE(got.empty());
      int off = 0;
      for (int i = 0; i < kAcross * kDown; ++i) {
        const auto colour = scale.colour(number(i), c.low, c.high);
        for (int y = 56 - 8 * (i / kAcross) - 7; y < 56 - 8 * (i / kAcross) - 1; ++y)
          for (int x = 24 + 4 * (i % kAcross) + 1; x < 24 + 4 * (i % kAcross) + 3; ++x)
            for (std::size_t k = 0; k < 3; ++k) {
              const double want = colour[3] > 0 ? colour[k] : encoded(kNone[k]), have = got[(std::size_t(y) * kWidth + std::size_t(x)) * 4 + k] / 255.;
              if (std::abs(want - have) * 255 > (path.lists ? 1.5 : 1) && !off++) ADD_FAILURE() << "the patch of " << number(i) << " at " << x << " " << y;
            }
      }
      EXPECT_EQ(off, 0);
    }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// The colours of a scale on a surface are those that a formula reads from it (eval/scales.h), at every number: by the point's
// own place and by a number at its corners, evenly and by ratio, with ways between colours and with edges, backwards, with
// a share, and where there is no number to show.
TEST(ImagesGpu, AScalesColoursAreThoseAFormulaReads) {
  PLD_GPU_OPEN(dev, tk::options());
  Films films(*dev);
  Sheets s;
  using Mix = schema::Interpolation;
  using Stops = std::vector<scene::GradientStop>;
  const Stops ways{{0, {0, 0, .3f, 1}}, {.3f, {.1f, .6f, .8f, 1}}, {.55f, {.95f, .9f, .2f, 1}}, {1, {.8f, 0, 0, 1}}};
  const Stops bands{{0, {.8f, .1f, .1f, 1}}, {.25f, {.8f, .1f, .1f, 1}}, {.25f, {.1f, .7f, .3f, 1}}, {.7f, {.1f, .7f, .3f, 1}}, {.7f, {.2f, .3f, .9f, 1}}, {1, {1, 1, .8f, 1}}};
  struct Case {
    const char* name;
    Stops stops;
    float left, right, low, high;  // the numbers at the sheet's sides, and the range
    bool ratio = false;
    Mix mix = Mix::OkLab;
    float share = 1;
  };
  const Case cases[] = {{"even", ways, -1.2f, 1.1f, -1, 1},
                        {"encoded", ways, -1.2f, 1.1f, -1, 1, false, Mix::Encoded},
                        {"linear", ways, -1.2f, 1.1f, -1, 1, false, Mix::Linear},
                        {"backwards", ways, -1.2f, 1.1f, 1, -1},
                        {"no width", ways, -1, 1, .5f, .5f},
                        {"one colour", {{0, {.3f, .6f, .1f, 1}}}, -1, 1, 0, 1},
                        {"half", ways, -1.2f, 1.1f, -1, 1, false, Mix::OkLab, .5f},
                        {"bands", bands, -1.2f, 1.1f, -1, 1},
                        {"bands backwards", bands, -1.2f, 1.1f, 1, -1},
                        {"by ratio", ways, -20, 1100, 1, 1000, true},
                        {"by ratio, backwards", ways, 3, 1100, 1000, 1, true},
                        {"by ratio, below nothing", ways, -1000, 20, -1, -1000, true},
                        {"bands by ratio", bands, 3, 1100, 1, 1000, true},
                        {"no range by ratio", ways, 1, 2, 0, 10, true},
                        {"bands by ratio about 0", bands, -400, 1100, 1, 1000, true},
                        {"bands far above", bands, 1000, 1000.01f, 0, 1},
                        {"bands below", bands, -1000.01f, -1000, 1, 0}};
  const std::vector<double> p{-1, -1, 0, 1, -1, 0, 1, 1, 0, -1, 1, 0}, n{0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1};
  const std::vector<U> at{0, 1, 2, 0, 2, 3};
  constexpr double kNone[3] = {.5, .05, .5}, kBase[3] = {.1, .2, .3};
  bool first = true;  // the first path has them all, the others one of each kind
  for (const Path& path : paths(*dev)) {
    for (const Case& c : cases)
      for (const bool corners : {false, true}) {
        const std::string_view named = c.name;
        const bool kind = named == "even" || named == "bands" || named == "by ratio" || named == "bands far above";
        if (corners ? !kind : !(first || kind || named == "half")) continue;
        SCOPED_TRACE(std::string(path.name) + ", " + c.name + (corners ? ", a number at each corner" : ", its place"));
        // By its place the sheet is as wide as its numbers, and the camera sees it as wide as ever.
        std::vector<double> q = p, value;
        for (std::size_t i = 0; i < 4; ++i) {
          value.push_back(p[3 * i] < 0 ? c.left : c.right);
          if (!corners) q[3 * i] = value.back();
        }
        flatbuffers::FlatBufferBuilder fb;
        fb.Finish(schema::CreateMeshDataDirect(fb, &q, &n, nullptr, &at, corners ? &value : nullptr));
        scene::Draw3 d = sheet(s.keep(fb), false);
        if (!corners) {
          d.model[0].turn[0] = 3 / (c.right - c.left);
          d.model[0].at[0] = -1.5 * (c.right + c.left) / (c.right - c.left);
        }
        d.translucent = path.lists;
        for (std::size_t k = 0; k < 3; ++k) d.material.base_color[k] = float(kBase[k]);
        std::vector<eval::ColourScale::Stop> of;
        for (const auto& x : c.stops) of.push_back({x.place, {x.color[0], x.color[1], x.color[2]}});
        const eval::ColourScale scale(of, c.mix, c.ratio ? schema::ScaleSpacing::Ratio : schema::ScaleSpacing::Even, std::nullopt);
        d.color_by = worn(scale, c.stops, corners ? schema::SurfaceValue::Vertex : schema::SurfaceValue::X, c.low, c.high, kNone, c.share);
        const Bytes got = films.picture(s, {d}, path.how);
        ASSERT_FALSE(got.empty());
        const bool edges = std::string_view(c.name).starts_with("bands");
        double worst = 0;
        for (int x = 25; x < 71; ++x) {
          double want[3]{};
          const double from = c.left + (c.right - c.left) * (x - 24) / 48., to = c.left + (c.right - c.left) * (x - 23) / 48.;
          if (c.ratio && !edges && std::min(from, to) < 0 && std::max(from, to) > 0) continue;  // a part of it, and a colour that runs
          const int parts = edges ? 256 : 1;
          for (int i = 0; i < parts; ++i) {
            const double number = c.left + (c.right - c.left) * (x + (i + .5) / parts - 24) / 48;
            const auto colour = scale.colour(number, c.low, c.high);
            for (std::size_t k = 0; k < 3; ++k) want[k] += (kBase[k] + ((colour[3] > 0 ? linear_of(colour[k]) : kNone[k]) - kBase[k]) * c.share) / parts;
          }
          for (const int y : {9, 31, 32, 54})
            for (std::size_t k = 0; k < 3; ++k) worst = std::max(worst, std::abs(encoded(want[k]) * 255 - got[(std::size_t(y) * kWidth + std::size_t(x)) * 4 + k]));
        }
        std::printf("[images] %-8s %-24s %s: %.3f codes\n", path.name, c.name, corners ? "corners" : "place  ", worst);
        // A code is rounded to the nearest; what is see-through keeps its colour's root in nine bits.
        EXPECT_LE(worst, .5 + (path.lists ? .4 : .08) + (edges ? .5 : 0));
      }
    first = false;
  }
  // By the number a formula gives at each place, and where that has none.
  scene::Draw3 ring;
  ring.kind = scene::Draw3::Kind::Kernel;
  ring.kernel = {s.ring, s.ring_outputs, 1, {.4f}, 65, 17, {0, 1, 0, 1}};
  ring.model = {scene::Mat4{1.2f, 0, 0, 0, 0, 1.2f, 0, 0, 0, 0, 1.2f, 0, 0, 0, 0, 1}};
  ring.domain = schema::RadiometricDomain::DisplayReferred;
  ring.material = {{1, 1, 1, 1}, 0, 0, {}};
  ring.double_sided = true;
  for (const Path& path : paths(*dev)) {
    SCOPED_TRACE(path.name);
    ring.translucent = path.lists;
    scene::Draw3 a = ring;
    a.color_by = scene::ValueColor{schema::SurfaceValue::X, -.8f, .9f, scene::make_stop_list(ways, Mix::OkLab, false)};
    a.color_by->scale = scene::ValueColor::Scale{false, false, {}, {-.8f, -.29f, .135f, .9f}};
    scene::Draw3 b = a;
    b.color_by->value = schema::SurfaceValue::Formula, b.color_by->output = s.ring_outputs[0];
    const Bytes want = films.picture(s, {a}, path.how), have = films.picture(s, {b}, path.how);
    std::size_t off = 0;
    for (std::size_t i = 0; i < want.size() && i < have.size(); ++i) off += std::abs(int(have[i]) - int(want[i])) > 1;
    EXPECT_LT(off, want.size() / 200);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A surface seen through wears what an opaque one does, by whichever way it is drawn: one that is all but closed is as the
// closed one, and films, one over the other, are as the one surface that lets as much through.
TEST(ImagesGpu, WhatIsSeenThroughWearsWhatAnOpaqueSurfaceDoes) {
  PLD_GPU_OPEN(dev, tk::options());
  Films films(*dev);
  Sheets s;
  const std::vector<double> p{-1, -1, 0, 1, -1, 0, 1, 1, 0, -1, 1, 0}, n{0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1}, x{-1, 1, 1, -1};
  const std::vector<U> at{0, 1, 2, 0, 2, 3};
  const std::vector<float> corners{1, 0, .2f, 0, .8f, .2f, 0, .8f, .2f, 1, 0, .2f};
  flatbuffers::FlatBufferBuilder fb;
  fb.Finish(schema::CreateMeshDataDirect(fb, &p, &n, nullptr, &at, &x, &corners));
  const scene::Draw3 bare = sheet(s.keep(fb));
  const auto worn = [&](const char* what) {
    scene::Draw3 d = bare;
    d.material = {{.2f, .5f, .7f, 1}, 0, .5f, {}};
    const std::string_view w = what;
    if (w == "lines") d.lines = scene::SurfaceLines{12, 6, {1, .2f, .1f, .8f}, .12f};
    if (w == "corners") d.vertex_colors = true, d.material.base_color = {1, .5f, 1, 1};
    if (w == "a number") d.color_by = scene::ValueColor{schema::SurfaceValue::Vertex, -.8f, .9f, scene::make_stop_list({{0, {.9f, .1f, .1f, 1}}, {1, {.2f, .3f, 1, 1}}}, schema::Interpolation::OkLab, false)};
    if (w == "a paint below none") d.material.base_color = {-.017f, .21f, .21f, 1};
    return d;
  };
  constexpr int kFilms = 24;
  constexpr float kThin = .015f;
  for (const Path& path : paths(*dev)) {
    if (path.lists) continue;  // they are, here
    for (const char* what : {"nothing", "lines", "corners", "a number", "a paint below none"}) {
      SCOPED_TRACE(std::string(path.name) + ", " + what);
      const scene::Draw3 closed = worn(what);
      scene::Draw3 nearly = closed, one = closed;
      nearly.translucent = one.translucent = true;
      nearly.material.base_color[3] = .999f, one.material.base_color[3] = 1 - std::pow(1 - kThin, float(kFilms));
      const Bytes shut = films.picture(s, {closed}, path.how);
      const int step = most(films.picture(s, {nearly}, path.how), shut);
      std::vector<scene::Draw3> many(kFilms, one);
      for (auto& d : many) d.material.base_color[3] = kThin;
      const int apart = most(films.picture(s, many, path.how), films.picture(s, {one}, path.how));
      std::printf("[images] %-8s %-20s closing %d codes, films %d\n", path.name, what, step, apart);
      EXPECT_LE(step, 2);
      EXPECT_LE(apart, 2);
      if (std::string_view(what) != "nothing") EXPECT_GT(most(shut, films.picture(s, {worn("nothing")}, path.how)), 8) << "it does not show";
    }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

/// How much of the pixel from `x` to x + 1 the lines have that lie `apart` from each other from `first` on, `width` wide.
double lines_over(double x, double first, double apart, int count, double width) {
  double covered = 0;
  for (int k = 0; k < count; ++k) {
    const double at = first + k * apart;
    covered += std::max(0., std::min(x + 1, at + width / 2) - std::max(x, at - width / 2));
  }
  return covered;
}

// Lines on a surface: as wide in the picture as stated whatever the surface's scale, each pixel having what of it lies on
// them; over an image and beside its holes; and gone where they come closer than they could be told apart.
TEST(ImagesGpu, LinesAreAsWideAsStatedAndFadeWhereTheyCrowd) {
  PLD_GPU_OPEN(dev, tk::options());
  Films films(*dev);
  Sheets s;
  const auto mesh = s.square({0, 0, 1}, true);
  const auto holes = s.image(8, 4, [](U x, U) { return std::array<U, 4>{255, 255, 255, x < 4 ? 0u : 255u}; });
  for (const Path& path : paths(*dev))
    for (const double width : {.6, 1.2, 2.6})
      for (const double narrow : {1., .5})
        for (const bool cut : {false, true}) {
          if (16 * narrow < 6 * width) continue;  // they fade there
          SCOPED_TRACE(std::string(path.name) + " " + std::to_string(width) + " px, " + std::to_string(narrow) + (cut ? ", cut" : ""));
          scene::Draw3 d = sheet(mesh, false);
          d.material.base_color = {.8f, .5f, .2f, 1};
          d.model[0].turn[0] *= float(narrow);
          d.translucent = path.lists;
          d.lines = scene::SurfaceLines{4, 3, {0, 0, 1, .75f}, float(width / 8)};  // 8 px a frame unit
          if (cut) d.cut = .5f, d.maps.push_back(on(Kind::Cut, holes));
          const Bytes got = films.picture(s, {d}, path.how);
          ASSERT_FALSE(got.empty());
          const double wide = 48 * narrow, left = 48 - wide / 2;
          int worst = 0;
          for (int y = 9; y < 55; ++y)
            for (int x = int(cut ? 49 : left + 1); x < int(left + wide - 1); ++x) {
              const double u = lines_over(x, left, wide / 3, 4, width), v = lines_over(y, 8, 24, 3, width), on_lines = (u + v - u * v) * .75;
              const double base[3] = {.8, .5, .2}, line[3] = {0, 0, 1};
              for (int c = 0; c < 3; ++c) {
                const double want = encoded(base[c] * (1 - on_lines) + line[c] * on_lines) * 255;
                worst = std::max(worst, int(std::abs(want - got[(std::size_t(y) * kWidth + std::size_t(x)) * 4 + std::size_t(c)])));
              }
            }
          EXPECT_LE(worst, 1);
        }
  for (const Path& path : paths(*dev)) {
    SCOPED_TRACE(path.name);
    scene::Draw3 d = sheet(mesh, false), bare = d;
    d.translucent = bare.translucent = path.lists;
    d.lines = scene::SurfaceLines{40, 31, {0, 0, 0, 1}, .125f};  // under 2 px apart
    EXPECT_EQ(most(films.picture(s, {d}, path.how), films.picture(s, {bare}, path.how)), 0);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// On a surface that moves within the shutter a line is spread over its way, as a long exposure has it, and not seen twice.
TEST(ImagesGpu, LinesOnAMovingSurfaceAreSpreadOverTheirWay) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "two views are registered for VulkanCore alone";
  Films films(*dev);
  Sheets s;
  const auto mesh = s.square({0, 0, 1}, true);
  for (const double way : {1., 6.}) {
    SCOPED_TRACE(way);
    scene::Draw3 d = sheet(mesh, false);
    d.lines = scene::SurfaceLines{4, 0, {0, 0, 0, 1}, .25f};
    const auto from = d.model[0];
    const U steps = 8;
    d.model.clear();
    std::vector<double> light(std::size_t(kWidth) * kHeight);
    for (U k = 0; k < steps; ++k) {
      auto m = from;
      m.at[0] = way / 16 * k / steps;
      d.model.push_back(m);
      scene::Draw3 one = d;
      one.model = {m};
      const Bytes still = films.picture(s, {one}, {});
      ASSERT_FALSE(still.empty());
      for (std::size_t i = 0; i < light.size(); ++i) light[i] += linear_of(still[i * 4] / 255.) / steps;
    }
    const Bytes got = films.picture(s, {d}, {.two_views = true, .steps = steps});
    ASSERT_FALSE(got.empty());
    double worst = 0;
    for (std::size_t y = 12; y < 52; ++y)
      for (std::size_t x = 32; x < 64; ++x) worst = std::max(worst, std::abs(linear_of(got[(y * kWidth + x) * 4] / 255.) - light[y * kWidth + x]));
    std::printf("[images] lines on a surface that moves %.0f px: at most %.3f from the exposure\n", way, worst);
    EXPECT_LE(worst, .1);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A range given backwards turns the ways that a normal's image leans along, and not the normal: with the opposite lean the
// surface is as it was.
TEST(ImagesGpu, AFormulasRangeGivenBackwardsTurnsItsImage) {
  PLD_GPU_OPEN(dev, tk::options());
  Films films(*dev);
  Sheets s;
  const auto ring = [&](std::array<float, 4> domain, U x, U y) {
    scene::Draw3 d;
    d.kind = scene::Draw3::Kind::Kernel;
    d.kernel = {s.ring, s.ring_outputs, 1, {.4f}, 65, 17, {domain[0], domain[1], domain[2], domain[3]}};
    d.model = {scene::Mat4{1.2f, 0, 0, 0, 0, 1.2f, 0, 0, 0, 0, 1.2f, 0, 0, 0, 0, 1}};
    d.domain = schema::RadiometricDomain::SceneReferred;
    d.material = {{1, 1, 1, 1}, 0, 1, {}};
    d.double_sided = true;
    d.maps.push_back(on(Kind::Normal, s.plain(x, y, 218)));
    return d;
  };
  for (const Path& path : paths(*dev)) {
    SCOPED_TRACE(path.name);
    const auto picture = [&](scene::Draw3 d) {
      d.translucent = path.lists;
      return films.picture(s, {d}, path.how);
    };
    const Bytes as = picture(ring({0, 1, 0, 1}, 128, 218)), back = picture(ring({0, 1, 1, 0}, 128, 37)), wrong = picture(ring({0, 1, 1, 0}, 128, 218));
    ASSERT_EQ(as.size(), back.size());
    U apart = 0, far = 0;
    for (std::size_t k = 0; k < as.size(); ++k) apart += std::abs(int(as[k]) - int(back[k])) > 4, far += std::abs(int(as[k]) - int(wrong[k])) > 4;
    EXPECT_LT(apart, as.size() / 100);
    EXPECT_GT(far, as.size() / 20);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

}  // namespace
}  // namespace palladion::render::view3d::raster_test
