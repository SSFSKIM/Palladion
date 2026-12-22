// The output tests and Classroom's legacy arithmetic control need the same single-pipeline dispatch.
#pragma once

#include "palladion/render/loop/outputs.h"
#include "palladion/shaders/pld_loop_present_shaders.h"

namespace palladion::render::loop::test {

// The present writeFinal (present.slang), as an implementation of engine.out.rgba8 with the production one's cut.
inline graph::Implementation present_rgba8(const char* id) {
  using U = std::uint32_t;
  graph::Implementation i = output_implementation_of(graph::OutputKind::Rgba8);
  i.id = id;
  auto m = present::present();
  i.exec.modules = {m};
  i.exec.pipelines = {gpu::ComputePipelineDesc{m, "csWriteFinal", i.id}};
  // present.slang has only the 8x8 kernel, including on Vulkan.
  i.exec.record = [](graph::RecordContext& c) {
    auto* e = c.open();
    if (!e) return;
    const abi::Rgba8 p{e->address(c.uses[1][0]), c.width, c.height, U(c.chunk.begin), U(c.chunk.end - c.chunk.begin),
                       e->handle(c.uses[0][0])};
    e->dispatch(c.pipelines[0], &p, sizeof p, (c.width + 7) / 8, (p.rows + 7) / 8);
    e->end();
  };
  return i;
}

}  // namespace palladion::render::loop::test
