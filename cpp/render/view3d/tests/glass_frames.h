// What engine.shutter's two views keep of their transparent surfaces and cards (shaders/view3d/glass_pixel.slang), for its
// test: the node as it is registered, with one more pass a view that writes those textures down. Beside it, what they
// should hold, from the draws' matrices alone.
#pragma once
#include <functional>

#include "palladion/render/regions/context.h"
#include "palladion/shaders/pld_view3d_control_shaders.h"
#include "raster_frames.h"

namespace palladion::render::view3d::raster_test {

constexpr U kGlassViews = 2, kGlassSteps = 4, kGlassWords = 10;
constexpr const char* kGlassCheck = "shutter.lookup.check";
constexpr U glass_step_of(U view) { return 2 * view + 1; }  // the step that a view stands at

/// The frame, and the margin of its views, which the frame's motion decides.
struct Extent {
  U width = 256, height = 144, margin = 0;
  U across() const { return width + 2 * margin; }
  U down() const { return height + 2 * margin; }
  A bytes() const { return A(kGlassViews) * across() * down() * kGlassWords * 4; }
};
inline Extent extent_of(const void* frame, U width, U height) {
  return {width, height, regions::FrameContext::from(frame).producers.shutter->margin};
}

struct GlassWords {
  A words;
  U width, height;
  A light, display, near;
};
static_assert(sizeof(GlassWords) == check::push::control::gGlass::size);

/// `base` with the member of engine.shutter that draws transparent surfaces registered once more, as kGlassCheck, for a
/// preset to name: after the node's own passes a kernel writes each view's layer into `words`, as the node is judged.
inline std::shared_ptr<const RegistrySnapshot> glass_registry(const RegistrySnapshot& base, std::vector<std::uint8_t>& words) {
  Registry r(base);
  std::string why;
  Implementation i = *r.implementation(kShutter, "shutter.lookup");
  i.id = i.group = kGlassCheck;
  auto& x = i.exec;
  const U pipeline = U(x.pipelines.size());
  x.modules.push_back(check::control());
  x.pipelines.push_back(gpu::ComputePipelineDesc{check::control(), "csGlass", "check.glass"});
  // The passes and the slots that the node has by itself, which are the same for every frame.
  struct Own {
    U passes = 0, slots = 0;
  };
  const auto own = std::make_shared<Own>();
  x.plan = [=, plan = x.plan](std::span<const NodeShape> nodes, const PlanContext& pc) {
    Fragment f = plan(nodes, pc);
    own->passes = U(f.passes.size()), own->slots = U(f.slots.size());
    const auto named = [&](std::string_view role, U nth) {
      for (U s = 0; s < f.slots.size(); ++s)
        if (f.slots[s].role == role && !nth--) return s;
      throw std::logic_error("the shutter has no slot " + std::string(role));
    };
    const U first = U(f.slots.size());
    std::vector<PassTemplate> more;
    for (U v = 0; v < kGlassViews; ++v) {
      PassTemplate p;
      p.name = "check.glass" + std::to_string(v);
      p.kind = gpu::PassKind::Compute;
      p.cost = Cost{Cost::Fs::fs(8'000'000'000ull), {}, {{"pixels", Cost::Fs::fs(1'000'000)}}};
      for (const char* role : {"glass", "glass.display", "glass.near"})
        p.uses.push_back({SlotRef::own(named(role, v)), gpu::Access::Read, gpu::kStageCompute});
      p.uses.push_back({SlotRef::own(first), v ? gpu::Access::ReadWrite : gpu::Access::Write, gpu::kStageCompute});
      more.push_back(std::move(p));
    }
    more.push_back({"check.read", gpu::PassKind::Copy, 0, Axis::None,
                    {{SlotRef::own(first), gpu::Access::Read, gpu::kStageCopy}, {SlotRef::own(first + 1), gpu::Access::Write, gpu::kStageCopy}}, {}, {}});
    f.slots.push_back({"check.words"});
    f.slots.push_back({"check.read", gpu::SlotKind::Bytes, gpu::Memory::Readback});
    std::ranges::move(more, std::back_inserter(f.passes));
    f.judged.at(0).readbacks.push_back(first + 1);
    return f;
  };
  x.sizes = [sizes = x.sizes](const SizeContext& c) {
    Sizes s = sizes(c);
    if (!s.error.empty()) return s;
    for (int k = 0; k < 2; ++k) s.slots.push_back(extent_of(c.frame, c.width, c.height).bytes()), s.extents.push_back({0, 0});
    return s;
  };
  x.judge = [&words, judge = x.judge](U point, std::span<const std::span<const std::byte>> read) {
    const auto* from = reinterpret_cast<const std::uint8_t*>(read[1].data());
    words.assign(from, from + read[1].size());
    return judge(point, read.first(1));
  };
  x.record = [=, record = x.record](RecordContext& c) {
    if (c.template_index < own->passes) return record(c);
    const Extent at = extent_of(c.frame, c.width, c.height);
    const U view = c.template_index - own->passes;
    if (view == kGlassViews) return void(c.list.copy(c.pass, 0, 0, at.bytes()));
    auto* e = c.open();
    if (!e) return;
    const auto texture = [&](U n) { return e->handle(c.uses[n][0]); };
    const GlassWords p{e->address(c.uses[3][0]) + view * at.bytes() / kGlassViews, at.across(), at.down(), texture(0), texture(1), texture(2)};
    e->dispatch(c.pipelines[pipeline], &p, sizeof p, (at.across() + 7) / 8, (at.down() + 7) / 8);
    e->end();
  };
  EXPECT_TRUE(r.add_implementation(std::move(i), &why)) << why;
  auto snapshot = r.freeze(&why);
  EXPECT_TRUE(snapshot) << why;
  return snapshot;
}

/// A square of side 2 about its origin, facing along z, among the resources.
inline ir::Hash add_sheet(Meshes& meshes) {
  const std::vector<double> p{-1, -1, 0, 1, -1, 0, 1, 1, 0, -1, 1, 0};
  const std::vector<U> at{0, 1, 2, 0, 2, 3};
  flatbuffers::FlatBufferBuilder fb;
  fb.Finish(schema::CreateMeshDataDirect(fb, &p, nullptr, nullptr, &at));
  const std::span<const std::uint8_t> bytes(fb.GetBufferPointer(), fb.GetSize());
  const auto hash = ir::blake3(bytes);
  meshes.bytes[hash].assign(bytes.begin(), bytes.end());
  return hash;
}

/// What a view keeps at a pixel, and which draw its nearest surface is of, 0 for none.
struct GlassPixel {
  std::array<float, 4> light, display;
  float near, code;
  U draw() const {
    int exponent;
    const float fraction = std::frexp(std::abs(code), &exponent);  // draw_code.slang: 1 + fraction / 1024 times 2^-14 and up
    return code == 0 ? 0 : U(exponent + 13) * 1024 + U(std::lround(fraction * 2048)) - 1024 + 1;
  }
};
inline GlassPixel at(const Extent& x, const std::vector<std::uint8_t>& words, U view, U px, U py) {
  GlassPixel p;
  static_assert(sizeof p == kGlassWords * 4);
  std::memcpy(&p, words.data() + sizeof p * (A(view) * x.across() * x.down() + A(py) * x.across() + px), sizeof p);
  return p;
}

/// Draws the frame, again as long as a pool overflows, from `nodes` links, 0 for as many as the node opens with.
/// `attempts`: how often; `x`: the frame's extent, whose margin it sets; `data`: what the view was prepared as.
inline void draw_glass(gpu::Device& d, const std::shared_ptr<const RegistrySnapshot>& reg, const std::shared_ptr<const Pipelines>& pl,
                       const std::shared_ptr<const scene::FrameDescription>& desc, const Meshes& meshes, TestStore& store, A dispatch_ns, A nodes,
                       Extent& x, std::shared_ptr<const FrameData>& data, U& attempts) {
  Ask ask{.width = x.width, .height = x.height, .steps = kGlassSteps, .dispatch_ns = dispatch_ns, .two_views = true, .shutter = kGlassCheck};
  if (nodes) ask.pools = {{"nodes", nodes}};
  for (attempts = 1;; ++attempts) {
    ASSERT_LE(attempts, 8u);
    Frame f;
    ASSERT_NO_FATAL_FAILURE(instantiate_frame(d, reg, pl, desc, meshes, store, ask, f));
    ASSERT_TRUE(f.ran().contains(kGlassCheck));
    data = f.data->producers.view;
    x.margin = f.data->producers.shutter->margin;
    std::vector<std::uint8_t> picture;
    const std::size_t known = ask.pools.size();
    ASSERT_NO_FATAL_FAILURE(run(d, nullptr, f, picture, nullptr, &ask.pools));
    if (ask.pools.size() == known) return;
  }
}

/// A frame of sheets, and of cards that each hold one filled square of the same side, at two steps with a camera each.
struct Shot {
  struct Sheet {
    float x, y, z, wide, high, turn;  // turned about its own vertical
    scene::Vec4 colour;
    bool display = false, opaque = false;
  };
  std::vector<Sheet> sheets, cards;
};
constexpr float kNearPlane = 1, kFarPlane = 40;

inline scene::Mat4 model_of(const Shot::Sheet& s) {
  const float c = std::cos(s.turn), n = std::sin(s.turn);
  return {{s.wide * c, 0, -s.wide * n, 0, 0, s.high, 0, 0, n, 0, c, 0, s.x, s.y, s.z, 1}};
}

/// `way`: how far the camera goes from step to step.
inline std::shared_ptr<const scene::FrameDescription> describe(const ir::Hash& sheet, const Shot& shot, const Extent& x, float way = .115f) {
  scene::DescriptionBuilder b;
  scene::View v;
  v.background = {.2f, .3f, .4f};
  v.frame_size = {8.f * float(x.width) / float(x.height), 8.f};
  for (U k = 0; k < kGlassSteps; ++k)
    v.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -way * float(k), .055f / .115f * way * float(k), -12, 1}, schema::Projection::Perspective, .7f, 0, kNearPlane, kFarPlane});
  b.view(v);
  for (const auto& s : shot.sheets) {
    scene::Draw3 d;
    d.mesh = sheet;
    d.model = {model_of(s)};
    d.domain = s.display ? schema::RadiometricDomain::DisplayReferred : schema::RadiometricDomain::SceneReferred;
    d.material = {s.display ? s.colour : scene::Vec4{0, 0, 0, s.colour[3]}, 0, .5f, s.display ? scene::Vec3{} : scene::Vec3{s.colour[0], s.colour[1], s.colour[2]}};
    d.double_sided = true;
    d.translucent = !s.opaque;
    d.entity = 1;
    b.draw3(d);
  }
  for (const auto& s : shot.cards) {
    scene::Draw2 d;
    d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}}));
    d.transform = {1, 0, 0, 1, 0, 0};
    d.color = s.colour;
    d.opacity = 1;
    b.card({model_of(s)}, schema::RadiometricDomain::DisplayReferred, {d}, 7);
  }
  b.overlay_step({});
  return b.finish();
}

/// What a pixel of a view shows of the shot's glass, from the matrices of the frame as it is prepared; none where rounding
/// could decide a sample: at a sheet's edge, or where two surfaces are as near as each other.
inline double half_step(double z) { return std::exp2(std::floor(std::log2(std::max(z, 1. / 16384))) - 10); }  // between two halves
struct Expected {
  std::array<double, 4> light{}, display{};
  U draw = 0;
  double near = 0;
  bool close = false;  // two samples' nearest surfaces are other draws as near as a half can tell
  U layers = 0;
};
class Oracle {
  struct Plane {
    double inverse[3][3];  // from (x, y, 1) of the view's clip space to the sheet's own homogeneous place
    double z[3];           // clip z over the sheet's place
    double colour[4];
    bool display, opaque, card, film;
    U draw;
    double lo[2], hi[2];  // px, with three more on each side
  };
  const Extent& x_;
  std::vector<Plane> planes_;
  bool blends_;  // films into what is opaque (see_through.slang)

 public:
  Oracle(const Extent& x, const Shot& shot, const PreparedView& v, U step) : x_(x) {
    const auto add = [&](U draw, const Shot::Sheet& s, bool card) {
      const DrawRecord& r = v.records[std::size_t(step) * v.record_count + draw];
      Plane p{};
      double m[3][3];
      const int rows[] = {0, 1, 3}, columns[] = {0, 1, 3};
      for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) m[i][j] = r.mvp[columns[j] * 4 + rows[i]];
      for (int j = 0; j < 3; ++j) p.z[j] = r.mvp[columns[j] * 4 + 2];
      const double det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
                         m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
      for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) {
          const int a = (j + 1) % 3, b = (j + 2) % 3, c = (i + 1) % 3, d = (i + 2) % 3;
          p.inverse[i][j] = (m[a][c] * m[b][d] - m[a][d] * m[b][c]) / det;
        }
      p.lo[0] = p.lo[1] = 1e9, p.hi[0] = p.hi[1] = -1e9;
      for (int corner = 0; corner < 4; ++corner) {
        const double u = corner & 1 ? 1 : -1, w = corner & 2 ? 1 : -1;
        double c[3];
        for (int i = 0; i < 3; ++i) c[i] = m[i][0] * u + m[i][1] * w + m[i][2];
        const double at[] = {(c[0] / c[2] * .5 + .5) * x.width + x.margin, (.5 - c[1] / c[2] * .5) * x.height + x.margin};
        for (int a = 0; a < 2; ++a) p.lo[a] = std::min(p.lo[a], at[a] - 3), p.hi[a] = std::max(p.hi[a], at[a] + 3);
      }
      p.colour[3] = s.colour[3];
      for (int k = 0; k < 3; ++k) p.colour[k] = s.colour[3] * (card ? (s.colour[k] <= .04045 ? s.colour[k] / 12.92 : std::pow((s.colour[k] + .055) / 1.055, 2.4)) : s.display ? r.base[k] : r.emission[k]);
      p.display = card || s.display, p.opaque = s.opaque, p.card = card, p.draw = draw;
      p.film = !p.display && !p.opaque && s.colour[3] < 1.f / 64;
      planes_.push_back(p);
    };
    blends_ = std::ranges::none_of(shot.sheets, [](const Shot::Sheet& s) { return s.opaque && s.display; });
    for (U i = 0; i < shot.sheets.size(); ++i) add(i, shot.sheets[i], false);
    for (U i = 0; i < shot.cards.size(); ++i) add(U(shot.sheets.size()) + i, shot.cards[i], true);
  }

  std::optional<Expected> operator()(U px, U py) const {
    constexpr double places[4][2] = {{.375, .125}, {.875, .375}, {.125, .625}, {.625, .875}};
    Expected out;
    struct Hit {
      double z;
      const Plane* plane;
    };
    std::vector<const Plane*> near;
    double solid[2] = {2, -2};  // the samples' opaque surfaces, the farthest and the nearest
    for (const Plane& p : planes_)
      if (px + 1 > p.lo[0] && px < p.hi[0] && py + 1 > p.lo[1] && py < p.hi[1]) near.push_back(&p);
    std::array<std::vector<Hit>, 4> seen;
    bool listed = !blends_;  // the pixel has a list, or shows the background: its films are in the list
    for (U s = 0; s < 4; ++s) {
      const auto& place = places[s];
      const double sx = ((px + place[0] - x_.margin) / x_.width) * 2 - 1, sy = 1 - ((py + place[1] - x_.margin) / x_.height) * 2;
      std::vector<Hit>& hits = seen[s];
      for (const Plane* p : near) {
        double q[3];
        for (int i = 0; i < 3; ++i) q[i] = p->inverse[i][0] * sx + p->inverse[i][1] * sy + p->inverse[i][2];
        const double u = q[0] / q[2], w = q[1] / q[2], edge = std::max(std::abs(u), std::abs(w)) - 1;
        // A card's edge is antialiased over a pixel's footprint; a sheet's is where the rasterizer puts it, whose places
        // are 256ths of a px.
        const double unit = (p->card ? 6 : .03) / std::max(1., std::min(p->hi[0] - p->lo[0], p->hi[1] - p->lo[1]) - 6);
        if (std::abs(edge) < unit) return std::nullopt;
        if (edge < 0) hits.push_back({p->z[0] * q[0] + p->z[1] * q[1] + p->z[2] * q[2], p});
      }
      std::ranges::sort(hits, [](const Hit& a, const Hit& b) { return a.z != b.z ? a.z > b.z : a.plane->draw > b.plane->draw; });
      const auto solid_at = std::ranges::find_if(hits, [](const Hit& h) { return h.plane->opaque; });
      listed |= solid_at == hits.end() || std::any_of(hits.begin(), solid_at, [](const Hit& h) { return !h.plane->film; });
    }
    for (auto& hits : seen) {
      if (!listed) std::erase_if(hits, [](const Hit& h) { return h.plane->film; });
      double through = 1;
      bool first = true;
      if (const auto it = std::ranges::find_if(hits, [](const Hit& h) { return h.plane->opaque; }); it != hits.end())
        solid[0] = std::min(solid[0], it->z), solid[1] = std::max(solid[1], it->z);
      for (std::size_t i = 0; i < hits.size(); ++i) {
        if (i + 1 < hits.size() && hits[i].z != hits[i + 1].z && hits[i].z - hits[i + 1].z < 2e-6) return std::nullopt;
        const Plane& p = *hits[i].plane;
        if (p.opaque) break;
        auto& to = p.display ? out.display : out.light;
        for (int k = 0; k < 3; ++k) to[k] += through * p.colour[k] / 4;
        if (!p.display) out.light[3] += through * p.colour[3] / 4;
        through *= 1 - p.colour[3];
        if (first && out.draw && out.draw != p.draw + 1 && std::abs(hits[i].z - out.near) < 2 * half_step(out.near)) out.close = true;
        if (first && (!out.draw || hits[i].z > out.near || (hits[i].z == out.near && p.draw + 1 > out.draw))) out.draw = p.draw + 1, out.near = hits[i].z;
        first = false;
        ++out.layers;
      }
      out.display[3] += (1 - through) / 4;
    }
    // The edge of something solid in front of the glass: the pixel is the solid thing's (glass_pixel.slang).
    if (out.draw && solid[1] > out.near) {
      if (solid[0] < out.near + half_step(out.near)) return std::nullopt;  // whose depth the pixel keeps is not known here
      out.light = out.display = {};
      out.near = -2;
    }
    return out;
  }
};

}  // namespace palladion::render::view3d::glass_test
