#pragma once
#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <variant>

#include "palladion/graph/graph.h"
#include "palladion/render/view3d/view.h"
#include "palladion/shaders/pld_view3d_control_exact_shaders.h"
#include "palladion/shaders/pld_view3d_control_shaders.h"

namespace palladion::render::view3d::testing {

// The caller registers the clone under a private identity. Both resolve entries
// share a module; leave the tail kernels and the other producers alone.
inline void poison_exterior(graph::Implementation& copy, bool shrink) {
  auto& exec = copy.exec;
  auto shallow = std::ranges::find_if(exec.modules, [](const auto& m) { return m->id.ends_with("::view_shallow") || m->id.ends_with("::view_shade"); });
  if (shallow == exec.modules.end()) throw std::logic_error("missing view3d shallow module");
  const auto poison = (*shallow)->id.ends_with("::view_shade") ? check::view_poison_shade() : check::view_poison();
  for (auto& pipeline : exec.pipelines) {
    auto* p = std::get_if<gpu::ComputePipelineDesc>(&pipeline);
    if (p && p->module == *shallow) p->module = poison;
  }
  *shallow = poison;

  exec.cpu = [prepare = exec.cpu, shrink](const graph::CpuContext& c) {
    prepare(c);
    const auto& frame = regions::FrameContext::from(c.frame);
    const auto k = c.nodes.front()->params[2].u;
    regions::Rect keep{0, 0, frame.width(), frame.height()};
    if (k && k + 1 < frame.steps()) {
      keep = frame.middle_bounds();
      if (shrink) ++keep.x0;
    }

    // Slot zero is Step. Keep the real light count (band.y) and dispatch stride
    // (size.z); only the test resolve reads these four otherwise unused words.
    if (c.stream.empty() || c.stream[0].size() != sizeof(StepUniforms))
      throw std::logic_error("unexpected view3d step stream");
    StepUniforms step;
    std::memcpy(&step, c.stream[0].data(), sizeof step);
    step.band[0] = keep.x0;
    step.band[2] = keep.y0;
    step.band[3] = keep.x1;
    step.size[3] = keep.y1;
    std::memcpy(c.stream[0].data(), &step, sizeof step);
  };
}

}  // namespace palladion::render::view3d::testing
