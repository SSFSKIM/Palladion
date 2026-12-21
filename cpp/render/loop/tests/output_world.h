// What the output kinds' tests share (output_test.cpp on the trace device, output_gpu_test.cpp on a GPU): a registry of
// today's kinds with the output kinds and a picture fixture in the composite's place, and the graph of one picture under
// any set of output roots.
#pragma once
#include <array>
#include <functional>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/graph/forms.h"
#include "palladion/graph/graph.h"
#include "palladion/graph/registry.h"
#include "palladion/graph/today.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/regions/composite.h"

namespace palladion::render::loop::test {

/// The composite's picture form as regions::register_composite registers it (output_test.cpp holds the two equal), for
/// a registry that puts a fixture in the composite's place.
inline graph::Form picture_form() {
  graph::Component colour;
  colour.name = "picture";
  colour.format = gpu::Format::RGBA32Float;
  colour.usage = gpu::kTexStorage | gpu::kTexSampled | gpu::kTexCopySrc;
  return {regions::kPicture, {colour}, "exact"};
}

/// Today's kinds, the engine's forms, the tuning fields and the picture's form; then `composite`, which registers an
/// implementation of engine.composite writing the picture form with its line; then the output kinds, each preferred,
/// unless `outputs` registers them otherwise.
inline void world(graph::Registry& r, const std::function<void(graph::Registry&)>& composite,
                  const std::function<void(graph::Registry&)>& outputs = {}) {
  graph::register_today_kinds(r);
  graph::register_engine_forms(r);
  graph::register_graph_tuning(r);
  std::string error;
  if (!r.add_form(picture_form(), &error)) throw std::logic_error(error);
  composite(r);
  if (outputs) outputs(r);
  else register_output_kinds(r);
}

/// One picture (engine.composite with no inputs, the background and the frame size its parameters) under an output root
/// for each kind of `kinds`, and the cache write on the RGBA8 node when asked: today's roots (graph::build_today's).
inline graph::BuildResult picture_graph(const graph::RegistrySnapshot& s, const std::set<graph::OutputKind>& kinds,
                                        std::uint32_t width, std::uint32_t height, bool cache_write = false) {
  graph::GraphBuilder b(s);
  const std::array<float, 2> size{float(width), float(height)};
  const graph::NodeRef comp =
      b.add("engine.composite", {graph::Value::f32s(std::array<float, 3>{0.f, 0.f, 0.f}), graph::Value::f32s(size)},
            {{graph::Input::absent()}, {graph::Input::absent()}});
  b.picture(comp);
  for (graph::OutputKind k : kinds)
    b.root(graph::RootKind::Output, b.add(graph::output_kind_id(k), {}, {{graph::Input::of(comp)}}));
  if (cache_write)
    b.root(graph::RootKind::CacheWrite,
           b.add(graph::output_kind_id(graph::OutputKind::Rgba8), {}, {{graph::Input::of(comp)}}));
  return b.build();
}

}  // namespace palladion::render::loop::test
