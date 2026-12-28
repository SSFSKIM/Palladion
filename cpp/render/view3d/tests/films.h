// Small pictures of surfaces that face the camera, by every path that shades a triangle: for the tests of what lies on them.
#pragma once
#include <functional>

#include "raster_frames.h"

namespace palladion::render::view3d::raster_test {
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

inline scene::SurfaceMap on(Kind kind, ir::Hash image) {
  scene::SurfaceMap m;
  m.kind = kind, m.image = image;
  m.to_image = {1, 0, 0, -1, 0, 1};  // upright over the unit square: its first row at v = 1
  return m;
}

inline scene::Draw3 sheet(ir::Hash mesh, bool lit = true) {
  scene::Draw3 d;
  d.mesh = mesh;
  d.model = {scene::Mat4{1.5f, 0, 0, 0, 0, 1.5f, 0, 0, 0, 0, 1.5f, 0, 0, 0, 0, 1}};
  d.domain = lit ? schema::RadiometricDomain::SceneReferred : schema::RadiometricDomain::DisplayReferred;
  d.material = {{1, 1, 1, 1}, lit ? 1.f : 0.f, lit ? 1.f : 0.f, {}};
  d.double_sided = true;
  d.entity = 5;
  return d;
}

inline std::shared_ptr<const scene::FrameDescription> show(std::vector<scene::Draw3> draws, U steps = 1, float sky = 1, float sun = 1) {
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
  /// `last`: registry's; light_layers for the kernels that draw coats.
  explicit Films(gpu::Device& d, void (*last)(graph::Registry&) = nullptr) : dev_(d), store_(d), reg_(registry(false, true, false, {}, false, {}, false, false, last)) {
    std::string why;
    pl_ = Pipelines::begin(*reg_, d, nullptr, &why, 0);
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
inline std::span<const Path> paths(const gpu::Device& d) { return std::span(kEveryPath).first(d.deviceClass() == gpu::DeviceClass::VulkanCore ? 4 : 3); }

inline int most(const Bytes& a, const Bytes& b) {
  if (a.size() != b.size() || a.empty()) return 999;
  int m = 0;
  for (std::size_t i = 0; i < a.size(); ++i) m = std::max(m, std::abs(int(a[i]) - int(b[i])));
  return m;
}

}  // namespace palladion::render::view3d::raster_test
