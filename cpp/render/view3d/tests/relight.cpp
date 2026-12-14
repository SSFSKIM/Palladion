// One CPU raster model, two paths: reraster and shade each retained sample
// independently, or reuse its sorted references to pixel-rate fragment inputs.
// Compare both before packing and after Tier 1's sample composite. This is
// not an oracle for GPU coverage, interpolation, depth or floating point.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <vector>

#include "palladion/perf/w3d.h"
#include "palladion/render/view3d/prepare.h"
#include "palladion/scene/bridge.h"
#include "relight_cpu.h"

namespace palladion::render::view3d {
namespace {

using std::uint32_t;
using V = Vector<float, 3>;
using Colour = Vector<float, 4>;
using Sample = Vector<uint32_t, 4>;
using Hit = Hit_0;
static_assert(sizeof(Hit) == 28 && sizeof(Colour) == 16 && sizeof(Sample) == 16);

// Fixed frame 0, first shutter step and standard 4x pattern. The cache key
// is conservative: keep the entire view and every mesh leaf in draw order.
constexpr int width = 320, height = 180;
constexpr uint32_t tie = 1u << 31;
struct Frame {
  std::vector<ir::Hash> key;
  PreparedView p;
};

Frame prepare(scene::View view, const scene::Scene3& s) {
  scene::DescriptionBuilder b;
  b.view(view);
  for (const auto& l : s.lights) b.light(l);
  b.environment(s.environment);
  for (auto& draw : s.draws) b.draw3(draw);
  b.overlay_step({});
  const auto d = b.finish();  // mesh-only; no cards or overlay
  schema::PresetSettingsT settings;
  settings.output_width = width;
  settings.output_height = height;
  settings.shutter_steps = 8;
  settings.samples_3d = 4;
  const auto diag = scene::validate_description(*d, settings.shutter_steps);
  if (diag.has_errors()) throw std::logic_error(diag.items().front().message);
  Frame frame{{d->view->hash}, prepare_view(*d, settings, {})};
  for (auto& draw : d->scene3->draws) frame.key.push_back(draw.leaf);
  return frame;
}

struct Visibility {
  std::vector<Hit> hits;
  std::vector<uint32_t> offsets{0}, refs;
  size_t triangles = 0, sample_tests = 0, opaque = 0, translucent = 0, paired = 0;

  // Payload only: neither allocator slack nor transient build/shading storage.
  size_t bytes() const { return hits.size() * sizeof(Hit) + (offsets.size() + refs.size()) * sizeof(uint32_t); }
};

struct Shading {
  std::vector<Colour> colours;
  std::vector<Sample> samples;
};

enum class Part { Full, Direction, Ambient };
Shading evaluate(Visibility& v, const PreparedView& p, std::vector<Colour> colours = {}, Part part = Part::Full) {
  auto step = std::bit_cast<StepUniforms_0>(p.steps.front());
  std::vector<DrawRec_0> records;
  for (uint32_t i = 0; i < p.draw_count; ++i) records.push_back(std::bit_cast<DrawRec_0>(p.records[i]));
  SceneParams_0 scene{&step, {records.data(), records.size()}};
  bool shade = colours.empty();
  if (shade) colours.resize(part == Part::Ambient ? p.draw_count : v.hits.size());
  std::vector<Sample> samples(part == Part::Full ? v.offsets.size() - 1 : 0);
  GlobalParams_0 params{&scene, {v.hits.data(), v.hits.size()}, {colours.data(), colours.size()},
                        {v.offsets.data(), v.offsets.size()}, {v.refs.data(), v.refs.size()}, {samples.data(), samples.size()}};
  ComputeVaryingInput grid{{0, 0, 0}, {uint32_t(colours.size()), 1, 1}};
  if (part == Part::Direction) {
    directional(&grid, nullptr, &params);
    return {std::move(colours), {}};
  }
  if (part == Part::Ambient) {
    grid.endGroupID.x = p.draw_count;
    ambientDraw(&grid, nullptr, &params);
    colours.resize(p.draw_count);
    return {std::move(colours), {}};
  }
  if (shade) relight(&grid, nullptr, &params);
  grid.endGroupID.x = uint32_t(samples.size());
  composite(&grid, nullptr, &params);
  return {std::move(colours), std::move(samples)};
}

template <class T>
size_t differences(const std::vector<T>& a, const std::vector<T>& b) {
  if (a.size() != b.size()) throw std::logic_error("unexpected size");
  size_t changed = 0;
  for (size_t i = 0; i < a.size(); ++i) changed += std::memcmp(&a[i], &b[i], sizeof(T)) != 0;
  return changed;
}

// W-3d supplies indexed meshes with normals. Transform their narrowed
// attributes using the prepared columns, as vsMesh does. Coverage and depth
// here use analytic screen barycentrics, not a hardware rasterizer's grid.
struct Vertex {
  double x, y, z, inv_w;
  V world, normal;
};

Vertex vertex(const DrawRecord& d, const schema::MeshData& mesh, uint32_t i) {
  auto row = [&](const float* m, int r, const auto& xyz, float t) {
    return m[r] * float(xyz[3 * i]) + m[4 + r] * float(xyz[3 * i + 1]) + m[8 + r] * float(xyz[3 * i + 2]) + t;
  };
  auto clip = [&](int r) { return row(d.mvp, r, *mesh.positions(), d.mvp[12 + r]); };
  auto world = [&](int r) { return row(d.model, r, *mesh.positions(), d.model[12 + r]); };
  auto normal = [&](int r) { return row(d.normal, r, *mesh.normals(), 0); };
  const double w = clip(3);
  // At this pin ground behind the camera is beyond the bottom edge.
  // The triangle loop requires any such triangle to be offscreen.
  if (clip(1) < -w && w <= 0.1) return {0, INFINITY, 0, 0, {}, {}};
  if (!(w > 0)) throw std::logic_error("needs clipping");
  return {(0.5 + 0.5 * clip(0) / w) * width, (0.5 - 0.5 * clip(1) / w) * height, clip(2) / w, 1 / w,
          {world(0), world(1), world(2)}, {normal(0), normal(1), normal(2)}};
}

struct Layer {
  float z;
  uint32_t draw, fragment;
};

Visibility raster(const perf::w3d::Workload& w, const PreparedView& p, bool share) {
  Visibility result;
  std::vector<std::vector<Layer>> stacks(width * height * 4);
  std::vector<Hit> fragments;
  for (uint32_t draw = 0; draw < p.meshes.size(); ++draw) {
    const auto& mesh = *flatbuffers::GetRoot<schema::MeshData>(w.resources().at(p.meshes[draw]).data());
    const auto& d = p.records[draw];
    std::vector<Vertex> v;
    for (uint32_t i = 0; i < mesh.positions()->size() / 3; ++i) v.push_back(vertex(d, mesh, i));
    auto& idx = *mesh.indices();
    for (uint32_t i = 0; i < idx.size(); i += 3) {
      ++result.triangles;
      auto& a = v[idx[i]];
      auto& b = v[idx[i + 1]];
      auto& c = v[idx[i + 2]];
      if (std::min({a.y, b.y, c.y}) >= height) continue;
      if (!a.inv_w || !b.inv_w || !c.inv_w) throw std::logic_error("needs clipping");
      auto edge = [](const Vertex& u, const Vertex& v, double x, double y) {
        return (v.x - u.x) * (y - u.y) - (v.y - u.y) * (x - u.x);
      };
      const double area = edge(a, b, c.x, c.y);
      const bool front = area < 0;  // framebuffer y down
      if (area == 0 || (!p.double_sided[draw] && front == p.mirrored(0, draw))) continue;
      const int left = std::max(0, int(std::floor(std::min({a.x, b.x, c.x}))));
      const int right = std::min(width, int(std::ceil(std::max({a.x, b.x, c.x}))));
      const int top = std::max(0, int(std::floor(std::min({a.y, b.y, c.y}))));
      const int bottom = std::min(height, int(std::ceil(std::max({a.y, b.y, c.y}))));
      for (int y = top; y < bottom; ++y) {
        for (int x = left; x < right; ++x) {
          const auto index = uint32_t(fragments.size());
          constexpr double sx[]{0.375, 0.875, 0.125, 0.625}, sy[]{0.125, 0.375, 0.625, 0.875};
          for (int k = 0; k < 4; ++k) {
            ++result.sample_tests;
            double px = x + sx[k], py = y + sy[k];
            double u = edge(b, c, px, py) / area, t = edge(c, a, px, py) / area, r = edge(a, b, px, py) / area;
            if (std::min({u, t, r}) < 0) continue;
            float z = float(u * a.z + t * b.z + r * c.z);
            if (z < 0 || z > 1) continue;
            if (index == fragments.size()) {
              // Perspective-correct pixel-centre varyings shared by the covered samples.
              double l = edge(b, c, x + 0.5, y + 0.5) * a.inv_w;
              double m = edge(c, a, x + 0.5, y + 0.5) * b.inv_w;
              double n = edge(a, b, x + 0.5, y + 0.5) * c.inv_w;
              auto interp = [&](V av, V bv, V cv) {
                return (av * V(float(l)) + bv * V(float(m)) + cv * V(float(n))) / V(float(l + m + n));
              };
              fragments.push_back({interp(a.world, b.world, c.world), interp(a.normal, b.normal, c.normal), draw * 2 + front});
            }
            stacks[(y * width + x) * 4 + k].push_back({z, draw, index});
          }
        }
      }
    }
  }

  std::vector<uint32_t> slot(fragments.size(), UINT32_MAX);
  for (auto& stack : stacks) {
    std::stable_sort(stack.begin(), stack.end(), [](Layer a, Layer b) {
      return a.z != b.z ? a.z > b.z : a.draw > b.draw;
    });
    Layer prev{};
    for (auto l : stack) {
      auto& id = slot[l.fragment];
      if (!share || id == UINT32_MAX) {
        id = uint32_t(result.hits.size());
        result.hits.push_back(fragments[l.fragment]);
      }
      bool tied = l.z == prev.z && l.draw == prev.draw && result.offsets.back() != result.refs.size();
      result.refs.push_back(id | (tied ? tie : 0u));
      if (!(p.records[l.draw].meta[0] & kFlagTranslucent)) {
        ++result.opaque;
        break;
      }
      ++result.translucent;
      result.paired += prev.draw == 12 && l.draw == 11 && prev.z == l.z;
      prev = l;
    }
    result.offsets.push_back(uint32_t(result.refs.size()));
  }
  return result;
}

TEST(View3dRelight, W3dLightOnlyEditsMustReshadeBeforeRounding) {
  const perf::w3d::Workload w;
  ir::Diagnostics diagnostics;
  auto d = scene::describe_snapshot(w.snapshot(0), diagnostics);
  ASSERT_TRUE(d);
  auto view = *d->view;
  auto s = *d->scene3;
  // The host shader calls shade for both passes and ends a stack with a
  // scene-referred opaque surface; W-3d opaque alpha is exactly one.
  ASSERT_EQ(s.draws.size(), 13u);
  for (const auto& draw : s.draws) {
    ASSERT_EQ(draw.domain, schema::RadiometricDomain::SceneReferred);
    if (!draw.translucent) { ASSERT_EQ(draw.material.base_color[3], 1.f); }
  }
  const auto base = prepare(view, s);
  auto cache = raster(w, base.p, true);
  ASSERT_GT(cache.opaque, 0u);
  ASSERT_GT(cache.translucent, 0u);
  ASSERT_GT(cache.paired, 0u);  // coplanar panes
  EXPECT_LT(cache.hits.size(), cache.refs.size());
  const auto old = evaluate(cache, base.p);
  std::cout << "triangles=" << cache.triangles << " sample_tests=" << cache.sample_tests
            << " opaque=" << cache.opaque << " translucent=" << cache.translucent << " paired=" << cache.paired
            << " hits=" << cache.hits.size() << " samples=" << old.samples.size() << " visibility_bytes=" << cache.bytes() << '\n';

  // A same-draw coincidence differs from the two real coplanar panes:
  // the tie breaker reads colour words. Give a real pane hit an opposing
  // face at the very same depth. The winner must flip with the light.
  auto pane = std::find_if(cache.hits.begin(), cache.hits.end(), [](const Hit& h) { return (h.face_0 >> 1) == 11; });
  ASSERT_NE(pane, cache.hits.end());
  Visibility overlap;
  overlap.hits = {*pane, *pane};
  overlap.hits[0].face_0 |= 1;
  overlap.hits[1].face_0 &= ~1u;
  // Three samples: face 0 alone, face 1 alone, then both contenders.
  overlap.offsets = {0, 1, 2, 4};
  overlap.refs = {0, 1, 0, tie | 1u};
  for (int i = 0; i < 2; ++i) {
    auto light = *d->scene3;
    light.lights[0].direction = {i ? -1.f : 1.f, 0, 0};
    auto samples = evaluate(overlap, prepare(view, light).p).samples;
    EXPECT_NE(std::memcmp(&samples[0], &samples[1], sizeof(Sample)), 0);
    EXPECT_EQ(std::memcmp(&samples[i], &samples[2], sizeof(Sample)), 0);
  }

  auto check = [&](const char* name) {
    SCOPED_TRACE(name);
    const auto edit = prepare(view, s);
    ASSERT_EQ(edit.key, base.key);
    auto fresh = raster(w, edit.p, false);
    auto expected = evaluate(fresh, edit.p);
    auto actual = evaluate(cache, edit.p);
    ASSERT_EQ(fresh.offsets, cache.offsets);
    ASSERT_EQ(fresh.hits.size(), cache.refs.size());
    size_t changed = 0;
    for (size_t i = 0; i < cache.refs.size(); ++i) {
      const auto colour = actual.colours[cache.refs[i] & ~tie];
      if (!std::isfinite(colour.x + colour.y + colour.z)) FAIL() << "nonfinite hit " << i;
      changed += std::memcmp(&colour, &expected.colours[i], sizeof(Colour)) != 0;
    }
    size_t stale = differences(old.samples, expected.samples);
    size_t mismatches = differences(actual.samples, expected.samples);
    std::cout << name << ": stale_samples=" << stale << " float_mismatches=" << changed
              << " sample_mismatches=" << mismatches << '\n';
    EXPECT_GT(stale, 0u);
    EXPECT_EQ(changed, 0u);
    EXPECT_EQ(mismatches, 0u);
  };
  s.lights[0].illuminance = 7.25f;
  check("intensity");

  // Tempting shortcut for intensity alone: cache a unit direct response,
  // then scale it. This moves nl across E in addLight; count the cost in
  // bits both before packing and at the final sample, not just in algebra.
  const auto brighter = prepare(view, s);
  const auto full = evaluate(cache, brighter.p);
  auto background = brighter.p;
  auto unit = brighter.p;
  background.steps[0].band[1] = 0;
  for (uint32_t i = 0; i < unit.draw_count; ++i) {
    unit.records[i].base[3] = background.records[i].base[3] = 1;
    std::fill_n(unit.records[i].emission, 3, 0.f);
  }
  std::fill_n(unit.steps[0].env, 3, 0.f);
  std::fill_n(unit.steps[0].lightE[0], 3, 1.f);
  auto terms = evaluate(cache, background).colours;
  const auto response = evaluate(cache, unit).colours;
  for (size_t i = 0; i < terms.size(); ++i) {
    float alpha = brighter.p.records[cache.hits[i].face_0 >> 1].base[3];
    for (int k = 0; k < 3; ++k)
      terms[i][k] = (terms[i][k] + response[i][k] * brighter.p.steps[0].lightE[0][k]) * alpha;
    terms[i].w = alpha;
  }
  const auto scaled = evaluate(cache, brighter.p, std::move(terms));
  const auto raw = differences(scaled.colours, full.colours);
  const auto packed = differences(scaled.samples, full.samples);
  std::cout << "unit-response shortcut: float_hits_changed=" << raw << " samples_changed=" << packed << '\n';
  EXPECT_GT(raw, 0u);
  EXPECT_GT(packed, 0u);
  // Cache the unscaled BRDF and cosine separately. Preserve the original
  // multiply/add order and recompute the per-draw ambient before packing.
  ASSERT_EQ(base.p.lights, 1u);
  const auto factors = evaluate(cache, base.p, {}, Part::Direction).colours;
  auto replay = [&](const PreparedView& edited) {
    const auto ambient = evaluate(cache, edited, {}, Part::Ambient).colours;
    std::vector<Colour> shade(factors.size());
    for (size_t i = 0; i < shade.size(); ++i) {
      Colour L = ambient.at(cache.hits[i].face_0 >> 1);
      for (int k = 0; k < 3; ++k) {
        if (factors[i].w > 0.f) L[k] += factors[i][k] * edited.steps[0].lightE[0][k] * factors[i].w;
        shade[i][k] = L[k] * L.w;
      }
      shade[i].w = L.w;
    }
    return evaluate(cache, edited, std::move(shade));
  };
  auto verify = [&](const char* name, const PreparedView& edited) {
    const auto fresh = evaluate(cache, edited);
    const auto split = replay(edited);
    const auto raw = differences(fresh.colours, split.colours);
    const auto packed = differences(fresh.samples, split.samples);
    std::cout << name << ": split_float=" << raw << " split_packed=" << packed << '\n';
    EXPECT_EQ(raw, 0u);
    EXPECT_EQ(packed, 0u);
  };
  verify("intensity", brighter.p);
  s.lights[0].color = {.15f, .5f, .82f};
  s.environment = {.08f,.6f,.25f};
  verify("colour+env", prepare(view,s).p);
  s.lights[0].direction = {0,1,0};
  const auto turn = prepare(view,s);
  auto wrong = differences(replay(turn.p).samples, evaluate(cache, turn.p).samples);
  std::cout << "wrong direction: split_stale=" << wrong << '\n';
  EXPECT_GT(wrong, 0u);
  s = *d->scene3;
  s.environment = {0.04f, 0.15f, 0.3f};
  check("environment");
  s = *d->scene3;
  s.lights = {{{-0.6f, 0, 0.8f}, {1, 0.64f, 0.35f}, 6}, {{0, 0.8f, -0.6f}, {0.3f, 0.55f, 1}, 2}};
  check("warm key + cool rim");

  s = *d->scene3;
  auto reject = [&](const char* name, const Frame& edit) {
    EXPECT_NE(edit.key, base.key);
    auto fresh = raster(w, edit.p, false);
    auto stale = differences(evaluate(cache, edit.p).samples, evaluate(fresh, edit.p).samples);
    std::cout << name << ": stale_visibility_samples=" << stale << '\n';
    EXPECT_GT(stale, 0u);
  };
  view.steps.front().vertical_fov *= 1.1f;
  reject("changed FOV", prepare(view, s));
  s.draws[4].model.front()[12] += 0.5f;
  reject("translated sphere", prepare(*d->view, s));
}

}  // namespace
}  // namespace palladion::render::view3d
