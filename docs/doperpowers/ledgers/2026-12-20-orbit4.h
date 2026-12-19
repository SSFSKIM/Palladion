#pragma once
// Private test adapter for pld-view3d-pixels at 60a36a37b. Only the rectangle
// below is an image on a non-Full arm. Use a fresh registry and Keep only.
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

#include "palladion/graph/graph.h"
#include "palladion/graph/registry.h"
#include "palladion/perf/w3d.h"
#include "palladion/render/regions/counters.h"
#include "palladion/render/view3d/abi.h"
#include "palladion/render/view3d/view.h"
#include "palladion/scene/bridge.h"

namespace palladion::render::view3d::orbit {
using U = std::uint32_t;
using Description = std::shared_ptr<const scene::FrameDescription>;
enum class Arm { Full, Scissor, Rows, Strips };
inline constexpr gpu::RenderArea area{2592, 1408, 416, 448};
inline constexpr std::array<U, 13> triangles{
    2048, 12, 12, 12, 9024, 524288, 147456, 131072, 65024, 49152, 65280, 32, 32};

inline void require(bool ok) {
  if (!ok) throw std::logic_error("orbit f51: fixture, raster ABI or coverage guard mismatch");
}

// Strip cards and overlay on both sides, keeping the original camera, light,
// entities and shutter. Only the 8 sphere translations differ.
struct Fixture {
  perf::w3d::Workload workload;
  Description seed, edit;

  Fixture() {
    ir::Diagnostics diag;
    const auto bytes = workload.snapshot(51);
    const auto base = scene::describe_snapshot(bytes, diag);
    require(base && base->view && base->scene3 && base->view->steps.size() == 8 &&
            base->scene3->draws.size() == triangles.size());
    auto make = [&](bool lower) {
      scene::DescriptionBuilder b;
      b.view(*base->view);
      b.environment(base->scene3->environment);
      for (const auto& light : base->scene3->lights) b.light(light);
      for (U i = 0; i < triangles.size(); ++i) {
        auto d = base->scene3->draws[i];
        require(d.kind == scene::Draw3::Kind::Mesh && d.translucent == (i >= 5));
        if (i == 4 && lower) {
          require(d.model.size() == 8);
          for (auto& m : d.model) m[14] -= .125f;
        }
        b.draw3(std::move(d));
      }
      b.overlay_step({});
      auto result = b.finish();
      require(!scene::validate_description(*result, 8).has_errors());
      return result;
    };
    seed = make(false);
    edit = make(true);
    require(seed->view->hash == edit->view->hash && seed->scene3->hash != edit->scene3->hash);
  }
};

// Zero-based draw. Offsets and lengths in original index words, NOT bytes.
template<class Emit>
constexpr void ranges(Arm arm, U draw, Emit emit) {
  if (arm == Arm::Full || arm == Arm::Scissor || draw == 0 || draw == 4 || draw == 8 || draw == 10) {
    emit(0u, triangles[draw] * 3);
  } else if (draw == 5) {
    constexpr U row = 512 * 6;
    if (arm == Arm::Rows) emit(256 * row, 256 * row);
    else for (U y = 256; y < 512; ++y) emit(y * row, 128 * 6);
  }
}
struct Bill {
  U draws = 0, faces = 0;
  constexpr bool operator==(const Bill&) const = default;
};
constexpr Bill bill(Arm arm) {
  Bill b;
  for (U i = 0; i < triangles.size(); ++i) {
    U end = 0;
    ranges(arm, i, [&](U first, U count) {
      if (first < end || first % 3 || !count || count % 3 || first + count > 3 * triangles[i])
        throw "bad original triangle range";
      end = first + count;
      ++b.draws;
      b.faces += count / 3;
    });
  }
  return b;
}
static_assert(bill(Arm::Full) == Bill{13, 993444} && bill(Arm::Scissor) == bill(Arm::Full));
static_assert(bill(Arm::Rows) == Bill{5, 403520} && bill(Arm::Strips) == Bill{260, 206912});

// A half-space ax*clip.x + ay*clip.y + aw*clip.w >= 0 pulled back to
// local mesh space by the actual column-major float MVP. Pixel*w units.
struct Plane {
  double x, y, w;
  Plane operator+(Plane b) const { return {x+b.x, y+b.y, w+b.w}; }
  Plane operator*(double k) const { return {x*k, y*k, w*k}; }
  std::array<double, 4> local(const DrawRecord& d) const {
    std::array<double, 4> out{};
    for (U i = 0; i < 4; ++i) {
      const float* c = d.mvp + 4*i;
      out[i] = x*c[0] + y*c[1] + w*c[3];
    }
    return out;
  }
  void excludes_ball(const DrawRecord& d, double radius) const {
    const auto p = local(d);
    require(p[3] + radius*std::hypot(p[0], p[1], p[2]) < -1);
  }
  void excludes_box(const DrawRecord& d, const regions::Box& box) const {
    const auto p = local(d);
    double high = p[3];
    for (U i = 0; i < 3; ++i) high += p[i]*(p[i] < 0 ? box.lo[i] : box.hi[i]);
    require(high < -1);
  }
};

// Fixture-specific supports, not a classifier for arbitrary scenes.
// One pose per sized view; calling with no pose checks the whole shutter.
inline void certify(const FrameData& f, Arm arm, U pose = 8) {
  const auto& v = f.view3d;
  require(f.width == 3840 && f.height == 2160 && f.steps == 8 && v.steps3d == 8 &&
          v.record_count == 13 && v.records.size() == 104 && v.meshes.size() == 13 &&
          v.glyphs.empty() && v.opaque.size() == 5 && v.translucent.size() == 8);
  for (U i = 0; i < triangles.size(); ++i)
    require(f.mesh(i).index_count == 3 * triangles[i] &&
            (i < 5 ? v.opaque[i] : v.translucent[i-5]) == i);
  require(pose <= 8);
  // Shrink by six pixels for the changed sphere; expand by eight to
  // reject other draws. x right, y down. See orbit4.md for the margins.
  const Plane left{1920, 0, -664}, right{-1920, 0, 1096}, top{0, -1080, -320};
  for (U k = 0; k < 8; ++k) {
    if (pose != 8 && pose != k) continue;
    const auto* d = v.records.data() + k * v.record_count;
    for (U i = 0; i < triangles.size(); ++i)
      for (float m : d[i].mvp) require(std::isfinite(m) && std::abs(m) < 64);
    for (Plane outside : {Plane{-1920,0,678}, Plane{1920,0,-1082},
                          Plane{0,1080,334}, Plane{0,-1080,-770}})
      outside.excludes_ball(d[4], .301);
    if (arm == Arm::Scissor || arm == Arm::Full) continue;
    for (U i : {1u, 2u, 3u, 11u, 12u}) left.excludes_box(d[i], f.mesh(i).bounds);
    left.excludes_ball(d[9], 1.351);
    (left + top*.53).excludes_ball(d[6], 1.851);
    (left*.059 + top).excludes_box(d[7], f.mesh(7).bounds);
    auto grid = f.mesh(5).bounds;
    grid.hi[1] = 0;
    (right*.127 + top).excludes_box(d[5], grid);
    if (arm == Arm::Strips) {
      grid = f.mesh(5).bounds;
      grid.lo[0] = -1.5f;
      (left + top*.51).excludes_box(d[5], grid);
    }
  }
}

inline std::string id(gpu::DeviceClass cls, CountLinks counts, Arm arm) {
  std::string base = view_implementation(cls, counts);
  switch (arm) {
    case Arm::Full: return base;
    case Arm::Scissor: return base + ".orbit.scissor";
    case Arm::Rows: return base + ".orbit.rows";
    case Arm::Strips: return base + ".orbit.strips";
  }
  throw std::logic_error("orbit arm");
}

struct Singles {
  template<class Emit>
  constexpr void operator()(Arm arm, U draw, Emit emit) const {
    ranges(arm, draw, [&](U first, U count) { emit(first, count, 1u); });
  }
};

// The ordinary arms always use Singles. A separate fixture can supply
// a multi-instance batch only together with its own vertex entry.
template<class Batch = Singles>
inline void raster(graph::RecordContext& c, const FrameData& f, Arm arm, bool build, Batch batch = {}) {
  require(c.width == 3840 && c.height == 2160 && c.pipelines.size() >= 2 &&
          c.uses.size() == (build ? 11u : 5u));
  for (U i = 0; i < c.uses.size(); ++i) {
    if (build && i >= 2 && i <= 4) continue; // no glyph inputs on this fixture
    require(c.uses[i].size() == 1);
  }
  if (build) require(c.tmpl.uses.at(9).slot.index == 14 && c.sizes.slots.size() > 14);
  std::array<gpu::Attachment, 3> targets{};
  if (build) targets[0] = {.use=c.uses[10][0], .discard=true, .store=false};
  else for (U i = 0; i < 3; ++i) targets[i].use = c.uses[2+i][0];
  auto* e = c.list.render(c.pass, {targets.data(), build ? 1u : 3u}, area);
  if (!e) return;
  auto addr = [&](U i) { return e->address(c.uses[i][0]); };
  abi::Raster p{};
  p.step = addr(0);
  p.draws = addr(1);
  if (build) {
    p.opaque_depth = e->handle(c.uses[5][0]);
    p.opaque_draw = e->handle(c.uses[6][0]);
    p.heads = addr(7);
    p.counter = addr(8);
    p.nodes = addr(9);
    e->bump({c.uses[8][0], 0, U(c.sizes.slots.at(14) / 4), 8, 0, gpu::BumpForm::Guarded});
  }
  const auto& v = f.view3d;
  auto* counters = regions::CounterScope::current();
  for (U draw : build ? v.translucent : v.opaque) {
    const auto& mesh = f.mesh(draw);
    // Pin on first emitted range only. Never persist addresses across recordings.
    bool pinned = false, failed = false;
    std::uint64_t index_base = 0;
    batch(arm, draw, [&](U first, U count, U instances) {
      if (failed) return;
      if (!pinned) {
        const auto pin = mesh.entry->pin(c);
        if (!pin.ok()) { failed = true; return; }
        p.vertices = pin.address;
        index_base = pin.address + mesh.index_offset;
        p.draw = draw;
        p.double_sided = v.double_sided[draw];
        pinned = true;
      }
      p.indices = index_base + std::uint64_t(first) * 4;
      e->draw(c.pipelines[build ? 1 : 0], &p, sizeof p, count, instances);
      if (counters) {
        ++counters->view_draws;
        counters->view_triangles += (count / 3) * instances;
      }
    });
    if (failed) return;
  }
  e->end();
}

// Test-only counterpart of pixels.cpp register_projection. Pass exactly
// f.seed or f.edit, not a shape-compatible arbitrary description.
inline void install(graph::Registry& r, ViewStorage storage, CountLinks counts,
                    Arm arm, const Description& source) {
  if (arm == Arm::Full) return register_view3d(r, storage, counts);
  graph::Registry original = r;
  register_view3d(original, storage, counts);
  for (const auto& impl : original.implementations()) {
    if (impl->kind != "engine.view3d") continue;
    auto copy = *impl;
    require(copy.classes.size() == 1 && copy.group.empty());
    const auto cls = copy.classes.front();
    copy.id = id(cls, counts, arm);
    copy.exec.sizes = [normal=impl->exec.sizes, source, arm](const graph::SizeContext& c) {
      auto sizes = normal(c);
      if (!sizes.error.empty()) return sizes;
      const auto& data = regions::FrameContext::from(c.frame).producers.view;
      require(data && data->source == source && c.nodes.front()->params[2].u < 8);
      certify(*data, arm, U(c.nodes.front()->params[2].u));
      return sizes;
    };
    copy.exec.record = [normal=impl->exec.record, source, arm](graph::RecordContext& c) {
      if (c.tmpl.kind != gpu::PassKind::Render) return normal(c);
      const auto& frame = regions::FrameContext::from(c.frame);
      const auto& data = frame.producers.view;
      require(data && data->source == source && frame.description == source &&
              (c.tmpl.name == "opaque" || c.tmpl.name == "build"));
      raster(c, *data, arm, c.tmpl.name == "build");
    };
    std::string error;
    if (!r.add_implementation(copy, &error) || !r.prefer(copy.kind, cls, {copy.id}, &error))
      throw std::logic_error(error);
  }
}
} // namespace palladion::render::view3d::orbit
