// What the output kinds' GPU tests share: engine.out.surface's bytes read back. For the two planes, the production executable writes them
// into frame-local textures in place of a surface's (a two-plane surface on a real device is the hardware sinks'), and
// a pass after it copies them into Readback memory, one word a byte.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "output_reference.h"
#include "palladion/graph/registry.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/shaders/pld_loop_check_shaders.h"

namespace palladion::render::loop::test {

inline constexpr char kPlanesForm[] = "loop.check.planes";

struct CapturePush {
  std::uint64_t bytes;
  std::uint32_t width, height, most, pad1;
  std::uint64_t luma, chroma;
};
static_assert(sizeof(CapturePush) == check::push::check::gCapture::size);

// A fixture cost: its source is the composite test's fixture rate (twice the ~5 ps/B slope, 32 bytes a texel) and the
// L4's readback envelope; a test pass, never a node's estimate.
inline graph::Cost fixture_cost(const graph::PlanContext& pc) {
  const bool apple = pc.device_class == gpu::DeviceClass::AppleTile;
  graph::Cost c;
  c.fixed = graph::Cost::Fs::fs(apple ? 6'500'000'000ull : 8'000'000'000ull);
  c.counts = {{std::string(graph::kTexels), graph::Cost::Fs::fs(apple ? 320'000 : 19'000'000)}};
  return c;
}

inline constexpr char kLinearForm[] = "loop.check.linear";

inline void register_readback_forms(graph::Registry& r) {
  graph::Component c;
  c.name = "planes";
  c.kind = gpu::SlotKind::Bytes;
  c.record_bytes = 4;
  c.memory = gpu::Memory::Readback;
  std::string error;
  if (!r.add_form({kPlanesForm, {c}, "", false}, &error)) throw std::logic_error(error);
  c.name = "linear";
  if (!r.add_form({kLinearForm, {c}, "", false}, &error)) throw std::logic_error(error);
}

/// `x`, whose last pass writes the planes as link `link`'s main product, with that pass after it.
inline graph::Executable captured(graph::Executable x, const std::string& id, std::uint32_t bits, std::uint32_t link = 0) {
  using namespace graph;
  const auto m = check::check();
  x.modules.push_back(m);
  x.pipelines.push_back(gpu::ComputePipelineDesc{m, "csCapturePlanes", id + ".capture"});
  x.plan = [plan = x.plan, bits, link](std::span<const NodeShape> s, const PlanContext& pc) {
    Fragment f = plan(s, pc);
    const std::uint32_t luma = std::uint32_t(f.slots.size()), chroma = luma + 1;
    for (UseTemplate& u : f.passes.back().uses) {
      if (u.slot == SlotRef::output(Port::Main, 0, link)) u.slot = SlotRef::own(luma);
      else if (u.slot == SlotRef::output(Port::Main, 1, link)) u.slot = SlotRef::own(chroma);
    }
    constexpr auto usage = gpu::kTexStorage | gpu::kTexSampled;
    f.slots.push_back({"luma", gpu::SlotKind::Texture, gpu::Memory::Scratch, bits > 8 ? gpu::Format::R16Unorm : gpu::Format::R8Unorm, usage});
    f.slots.push_back({"chroma", gpu::SlotKind::Texture, gpu::Memory::Scratch, bits > 8 ? gpu::Format::RG16Unorm : gpu::Format::RG8Unorm, usage});
    PassTemplate capture;
    capture.name = "capture";
    capture.uses = {{SlotRef::own(luma), gpu::Access::Read, gpu::kStageCompute},
                    {SlotRef::own(chroma), gpu::Access::Read, gpu::kStageCompute},
                    {SlotRef::output(Port::Main, SlotRef::kAll, link), gpu::Access::Write, gpu::kStageCompute}};
    capture.cost = fixture_cost(pc);
    f.passes.push_back(std::move(capture));
    return f;
  };
  x.sizes = [sizes = x.sizes](const SizeContext& c) {
    Sizes s = sizes(c);
    const Extent e = even_extent(c.width, c.height);
    s.extents.resize(s.slots.size());
    s.extents.push_back({e.width, e.height});
    s.extents.push_back({e.width / 2, e.height / 2});
    s.slots.resize(s.extents.size());
    return s;
  };
  x.record = [record = x.record, bits](RecordContext& c) {
    if (c.tmpl.name != "capture") return record(c);
    auto* e = c.open();
    if (!e) return;
    const Extent x = even_extent(c.width, c.height);
    const CapturePush p{e->address(c.uses[2][0]), x.width, x.height, bits > 8 ? 65535u : 255u, 0, e->handle(c.uses[0][0]),
                        e->handle(c.uses[1][0])};
    e->dispatch(c.pipelines.back(), &p, sizeof p, (x.width + 7) / 8, (x.height + 7) / 8);
    e->end();
  };
  return x;
}

/// The production implementation of a surface kind's two planes, captured; `wide`: that of the outputs beside sRGB.
inline graph::Implementation planes_check(graph::OutputKind k = graph::OutputKind::Surface, bool wide = false) {
  const bool ten = k == graph::OutputKind::Surface10;
  graph::Implementation i = wide ? wide_surface_implementation(false) : output_implementation_of(k);
  i.id = wide ? "check.out.surface10.wide" : ten ? "check.out.surface10" : "check.out.surface";
  i.forms.main = kPlanesForm;
  i.exec = captured(std::move(i.exec), i.id, ten ? 10 : 8);
  i.exec.outputs = [](const graph::SizeContext& c) -> std::vector<std::vector<std::uint64_t>> {
    const Extent e = even_extent(c.width, c.height);
    return {{std::uint64_t(e.width) * e.height * 3 / 2 * 4}, {}};
  };
  return i;
}

/// A linear implementation of a surface kind (engine.out.surface's, or engine.out.surface10's) writing its padded buffer into Readback memory, on both classes: the
/// kernel and its record are the production ones, only where the bytes live differs (a sink's surface on a real device
/// is the encoder sink's test).
inline graph::Implementation linear_check(graph::OutputKind k = graph::OutputKind::Surface, bool wide = false) {
  const bool ten = k == graph::OutputKind::Surface10;
  graph::Implementation i = wide ? wide_surface_implementation(true) : linear_surface_implementation(ten ? 10 : 8);
  i.id = wide ? "check.out.surface10-linear.wide" : ten ? "check.out.surface10.linear" : "check.out.surface.linear";
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms.main = kLinearForm;
  return i;
}

/// The cells of a linear plane (outputs.h, RowCells) by the rule of shaders/loop/row_cells.slang, from its bytes.
inline std::vector<std::uint8_t> cells_of(const std::vector<std::uint8_t>& plane, std::uint32_t width, std::uint32_t height,
                                          std::uint32_t bits, const RowCells& of = kWideCells) {
  using U = std::uint32_t;
  const Extent e = even_extent(width, height);
  const U stride = surface_pitch(width, bits) / 4, across = (e.width + of.width - 1) / of.width, wide = bits > 8 ? 2 : 1;
  std::vector<U> words(plane.size() / 4), out(row_cells_bytes(of, width, height) / 4);
  std::memcpy(words.data(), plane.data(), plane.size());
  for (U pair = 0; pair < e.height / 2; ++pair)
    for (U block = 0; block < (e.width + 3) / 4; ++block) {
      U x = block, y = pair;
      const auto mix = [&](U a, U b) {
        x ^= a, y ^= b;
        x = x * 1664525u + 1013904223u, y = y * 1664525u + 1013904223u;
        x += y * 1664525u, y += x * 1664525u;
        x ^= x >> 16, y ^= y >> 16;
        x += y * 1664525u, y += x * 1664525u;
        x ^= x >> 16, y ^= y >> 16;
      };
      mix(0, 0);
      const U at = block * wide;
      const std::size_t top = 2 * pair * stride + at, bottom = top + stride, chroma = (e.height + pair) * stride + at;
      if (wide == 1) mix(words[top], words[bottom]), mix(words[chroma], 0);
      else for (const std::size_t w : {top, bottom, chroma}) mix(words[w], words[w + 1]);
      mix(0, 0);
      const std::size_t cell = 4 * (pair / of.pairs() * across + block / (of.width / 4));
      out[cell] += x, out[cell + 1] += y;
      const auto code = [&](std::size_t row, U i) {
        if (wide == 1) return ((words[row] >> (8 * i)) & 255u) * 4;
        return (words[row + i / 2] >> (6 + (i % 2) * 16)) & 1023u;
      };
      std::uint64_t sums = 0;
      for (U i = 0; i < 4 && block * 4 + i < e.width; ++i) {
        sums += code(top, i) + code(bottom, i);
        sums += std::uint64_t(code(chroma, i)) << (i % 2 ? 40 : 21);
      }
      const std::uint64_t total = (std::uint64_t(out[cell + 3]) << 32 | out[cell + 2]) + sums;
      out[cell + 2] = U(total), out[cell + 3] = U(total >> 32);
    }
  std::vector<std::uint8_t> bytes(out.size() * 4);
  std::memcpy(bytes.data(), out.data(), bytes.size());
  return bytes;
}

/// The mean of the samples the encoder sees, straight from a linear plane's bytes or a capture's words. Count the
/// even extent the encoder reads, never the rest of a block that ends in the pitch's padding.
inline SmallPicture small_of(const std::vector<std::uint8_t>& bytes, std::uint32_t width, std::uint32_t height,
                             std::uint32_t bits, bool captured = false) {
  using U = std::uint32_t;
  const Extent e = even_extent(width, height);
  const U size = captured ? 4 : bits == 8 ? 1 : 2, pitch = captured ? size * e.width : surface_pitch(width, bits);
  SmallPicture out;
  for (U channel : {0u, 1u, 2u})
    for (U top = 0; top < e.height; top += 16)
      for (U left = 0; left < e.width; left += 128) {
        double sum = 0;
        U count = 0;
        const U step = channel ? 2 : 1;
        for (U y = top; y < std::min(top + 16, e.height); y += step)
          for (U x = left; x < std::min(left + 128, e.width); x += step) {
            const std::size_t at = channel ? (e.height + y / 2) * pitch + (x + channel - 1) * size : y * pitch + x * size;
            sum += bits == 8 ? bytes.at(at) : ((bytes.at(at) | bytes.at(at + 1) << 8) >> 6) / 4.0;
            ++count;
          }
        out.push_back(std::uint8_t(std::min(255.0, std::round(sum / count))));
      }
  return out;
}

/// The capture's words of 16-bit planes: every luma sample, then every Cb and Cr.
inline std::vector<std::uint16_t> samples_of(const std::vector<std::uint8_t>& words) {
  std::vector<std::uint32_t> w(words.size() / 4);
  std::memcpy(w.data(), words.data(), w.size() * 4);
  return {w.begin(), w.end()};
}

/// The capture (one word a byte) as the planes' bytes.
inline reference::Planes planes_of(const std::vector<std::uint8_t>& words, std::uint32_t width, std::uint32_t height) {
  const Extent e = even_extent(width, height);
  reference::Planes p;
  p.width = e.width;
  p.height = e.height;
  const std::size_t luma = std::size_t(e.width) * e.height;
  std::vector<std::uint32_t> w(words.size() / 4);
  std::memcpy(w.data(), words.data(), w.size() * 4);
  for (std::size_t i = 0; i < luma && i < w.size(); ++i) p.luma.push_back(std::uint8_t(w[i]));
  for (std::size_t i = luma; i < luma * 3 / 2 && i < w.size(); ++i) p.chroma.push_back(std::uint8_t(w[i]));
  return p;
}

}  // namespace palladion::render::loop::test
