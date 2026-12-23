// A long list port, for measuring only: `pld-graph list` (tools/pld_graph.cpp) and the frame loop's row of the same
// (cpp/render/loop/tests/product_test.cpp).
#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "exec_kinds.h"
#include "test_kinds.h"

namespace palladion::graph::test {

inline volatile std::uint64_t address_sink;  // so that the addresses a callback asks for are asked
inline constexpr std::uint64_t kLayerBytes = 64 << 10;

/// The kinds of `pld-graph list`: t.layer (shared; `content`, `scale`, `part`; one byte component, a table of records) and
/// t.layers, which reads a list of them in one compute pass and asks for each one's address as it records. Its shape
/// parameter `variant` changes which reads name the indirect stage as well, so one N has many shapes of one size.
/// t.sheet and t.sheets are the same two typed as overlays, for the builder's rules on coverage.
inline void register_list_kinds(Registry& r) {
  const ProductType table{Domain::Data, Structure::Records, Coverage::None, frame_raster()};
  const ProductType overlay{Domain::SrgbEncoded, Structure::PerPixel, Coverage::Overlay, frame_raster()};
  Component c;
  c.name = "bytes";
  c.kind = gpu::SlotKind::Bytes;
  c.record_bytes = 4;
  c.memory = gpu::Memory::Scratch;
  r.add_form({"t.layer.v1", {c}, "exact", false});
  for (const bool cover : {false, true}) {
    const ProductType& t = cover ? overlay : table;
    NodeKind maker;
    maker.id = cover ? "t.sheet" : "t.layer";
    maker.stage = cover ? Stage::Layer : Stage::Data;
    ParamDecl content;
    content.name = "content";
    content.type = ParamType::Hash;
    maker.params = {content, f32("scale"), u32("part")};
    maker.output = fixed(t);
    maker.reuse = Reuse::Shared;
    r.add_kind(maker);
    Implementation m = impl(maker.id, maker.id, "", {"t.layer.v1", "", {}}, generic);
    m.exec.outputs = [](const SizeContext&) { return std::vector<std::vector<std::uint64_t>>{{kLayerBytes}}; };
    add(r, std::move(m));
    line(r, maker.id, {maker.id});

    NodeKind reader;
    reader.id = cover ? "t.sheets" : "t.layers";
    reader.stage = Stage::Frame;
    if (cover) reader.conversion = Conversion::Composite;
    PortDecl layers = port("layers", t);
    layers.list = true;
    reader.inputs = {layers};
    ParamDecl variant = u32("variant");
    variant.shape = true;
    reader.params = {variant};
    reader.output = fixed(display());
    r.add_kind(reader);
    Implementation x = impl(reader.id, reader.id, "", {"t.rgba16", "", {}},
                                  [](std::span<const NodeShape> s, const PlanContext&) {
                                    std::vector<UseTemplate> uses;
                                    const std::uint32_t bits = s[0].param("variant")->u;
                                    for (std::uint32_t e = 0; e < s[0].inputs[0].size(); ++e)
                                      uses.push_back(use(SlotRef::input(0, std::int32_t(e)), gpu::Access::Read,
                                                               gpu::kStageCompute | (e < 32 && (bits >> e & 1) ? gpu::kStageIndirect : 0u)));
                                    uses.push_back(use(SlotRef::output(), gpu::Access::Write, gpu::kStageCompute));
                                    Fragment f;
                                    f.passes.push_back(pass("read", gpu::PassKind::Compute, std::move(uses)));
                                    return f;
                                  });
    x.exec.record = [](RecordContext& rc) {
      gpu::PassEncoder* e = rc.open();
      if (!e) return;
      std::uint64_t sum = 0;
      for (const std::vector<std::uint32_t>& u : rc.uses)
        for (const std::uint32_t i : u) sum += e->address(i);
      address_sink = address_sink + sum;
      e->dispatch(rc.pipelines[0], nullptr, 0, 1);
      e->end();
    };
    add(r, std::move(x));
    line(r, reader.id, {reader.id});
  }
}

/// `n` makers, the reader of them all (the picture) and an encode; `cover`: the two kinds typed as overlays.
inline BuildResult list_graph(const RegistrySnapshot& r, std::uint32_t n, std::uint32_t variant, bool cover = false) {
  GraphBuilder b(r);
  std::vector<Input> layers;
  layers.reserve(n);
  for (std::uint32_t i = 0; i < n; ++i) {
    ir::Hash content;
    content.bytes[0] = std::uint8_t(i), content.bytes[1] = std::uint8_t(i >> 8), content.bytes[31] = 7;
    layers.push_back(Input::of(b.add(cover ? "t.sheet" : "t.layer", {Value::of(content), Value::f32(1.5f), Value::u32(i % 4)})));
  }
  const NodeRef p = b.add(cover ? "t.sheets" : "t.layers", {Value::u32(variant)}, {std::move(layers)});
  b.picture(p);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(p)}}));
  return b.build();
}

}  // namespace palladion::graph::test
