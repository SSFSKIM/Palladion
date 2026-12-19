#pragma once
// Second 4K experiment only. The 60a36a37b producer remains an independent control.
#include <variant>

#include "2026-12-20-orbit4.h"
#include "palladion/shaders/pld_orbit_instance_shaders.h"

namespace palladion::render::view3d::orbit::instanced {
enum class Mode { Single, Stack, FirstOnly };
struct Trial {
  Arm arm;
  Mode mode = Mode::Single;
};

// Same original index words as Strips. Only draw 5 can have multiple instances.
struct Batch {
  Mode mode;
  template<class Emit>
  constexpr void operator()(Arm arm, U draw, Emit emit) const {
    if (draw == 5 && arm == Arm::Strips && mode != Mode::Single)
      emit(256u * 3072, 768u, mode == Mode::Stack ? 256u : 1u);
    else
      Singles{}(arm, draw, emit);
  }
};

// Compare the ordered list of intervals, not just total counts. The width
// and stride in this check are word counts, never byte offsets.
consteval Bill check_stack() {
  Bill b;
  for (U draw = 0; draw < triangles.size(); ++draw) {
    std::array<std::pair<U, U>, 256> strip{};
    U n = 0, next = 0;
    ranges(Arm::Strips, draw, [&](U first, U count) { strip.at(n++) = {first, count}; });
    Batch{Mode::Stack}(Arm::Strips, draw, [&](U first, U count, U instances) {
      for (U row = 0; row < instances; ++row) {
        if (next >= n || strip[next++] != std::pair{first + 3072u * row, count})
          throw "wrong order, count or starting word";
      }
      ++b.draws;
      b.faces += count / 3 * instances;
    });
    if (next != n) throw "missing range";
  }
  return b;
}
static_assert(check_stack() == Bill{5, 206912});

constexpr Bill bill(Trial t) {
  Bill b;
  for (U draw = 0; draw < triangles.size(); ++draw)
    Batch{t.mode}(t.arm, draw, [&](U, U count, U instances) {
      ++b.draws;
      b.faces += count / 3 * instances;
    });
  return b;
}
static_assert(bill({Arm::Strips, Mode::Stack}) == check_stack());
static_assert(bill({Arm::Strips, Mode::FirstOnly}) == Bill{5, 141632});

inline std::string id(gpu::DeviceClass cls, CountLinks counts, Trial t) {
  require(t.arm == Arm::Strips || t.mode == Mode::Single);
  auto base = orbit::id(cls, counts, t.arm) + ".rowvs";
  switch (t.mode) {
    case Mode::Single: return base;
    case Mode::Stack: return base + ".stack";
    case Mode::FirstOnly: return base + ".wrong";
  }
  throw std::logic_error("orbit instance mode");
}

// Install the same row-aware transparent mesh module on every trial,
// including the single-instance Full and Strips controls. Other modules,
// the clip certificate, capacities' roles and pass ordering are unchanged.
inline void install(graph::Registry& r, ViewStorage storage, CountLinks counts,
                    Trial t, const Description& source) {
  graph::Registry original = r;
  orbit::install(original, storage, counts, t.arm, source);
  for (const auto& impl : original.implementations()) {
    if (impl->kind != "engine.view3d") continue;
    auto copy = *impl;
    require(copy.classes.size() == 1 && copy.group.empty());
    const auto cls = copy.classes.front();
    require(copy.id == orbit::id(cls, counts, t.arm));
    copy.id = id(cls, counts, t);
    const bool metal = cls == gpu::DeviceClass::AppleTile;
    auto& module = copy.exec.modules.at(1);
    auto& pipeline = std::get<gpu::RenderPipelineDesc>(copy.exec.pipelines.at(1));
    require(pipeline.module == module && pipeline.vertex == "vsMesh" &&
            pipeline.fragment == (metal ? "fsBuildGated" : "fsBuild"));
    if (counts == CountLinks::Requested)
      module = metal ? rowvs::view_requested_build_metal() : rowvs::view_requested_build();
    else
      module = metal ? rowvs::view_count_build_metal() : rowvs::view_count_build();
    pipeline.module = module;
    pipeline.label += ".rowvs";
    if (t.mode != Mode::Single) {
      copy.exec.record = [normal=impl->exec.record, source, t](graph::RecordContext& c) {
        if (c.tmpl.kind != gpu::PassKind::Render || c.tmpl.name != "build") return normal(c);
        const auto& frame = regions::FrameContext::from(c.frame);
        const auto& data = frame.producers.view;
        require(data && data->source == source && frame.description == source);
        raster(c, *data, t.arm, true, Batch{t.mode});
      };
    }
    std::string error;
    if (!r.add_implementation(copy, &error) || !r.prefer(copy.kind, cls, {copy.id}, &error))
      throw std::logic_error(error);
  }
}
}  // namespace palladion::render::view3d::orbit::instanced
