#pragma once
#include "plan.h"
#include "palladion/render/overlay2d/node.h"
#include "palladion/scene/encoder.h"

namespace palladion::pq {
namespace ov = render::overlay2d;
struct Source {
  ov::Section section;
  ir::Hash key;
  explicit Source(const StripBuffer& b) {
    // Mirrors private frame_data.cpp:finish. Hash only scene-independent
    // content; no address, ordinal of execution, or relation to history.
    section.strips = b;
    auto& u = section.uniforms;
    u.tiles_x = b.tiles_x;
    u.wide_w = b.wide_w;
    u.width = b.width;
    u.height = b.height;
    scene::Encoder h("pq.y5.source.v1");
    h.u32(u.tiles_x).u32(u.wide_w).u32(u.width).u32(u.height).u32(b.sample_bits);
    auto append = [&](const std::vector<unsigned>& v) {
      h.count(v).raw(v.data(), v.size()*4);
      auto off = section.words;
      section.words += v.size();
      require(section.words <= UINT32_MAX, "section exceeds 32-bit addressing");
      return uint32_t(off);
    };
    u.tile_base = append(b.tiles);
    u.cmd_base = append(b.commands);
    u.data_base = append(b.data);
    u.simple_base = append(b.simple);
    u.simple_n = b.simple.size();
    u.complex_base = append(b.complex);
    u.complex_n = b.complex.size();
    u.sample_bits = b.sample_bits;
    section.paints = b.paints.size();
    section.work = ov::work_of(b);
    key = h.count(b.paints).raw(b.paints.data(), b.paints.size()*sizeof(Paint)).done();
  }
};

} // namespace palladion::pq
