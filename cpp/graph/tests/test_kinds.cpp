#include "test_kinds.h"

#include <cmath>

#include "palladion/graph/today.h"

namespace palladion::graph::test {

Raster frame_raster(bool samples, std::uint32_t den) {
  Raster r;
  r.grid = Grid::frame(1, den);
  if (samples) r.pattern = 0;
  return r;
}

ProductType display(std::uint32_t den) {
  return {Domain::DisplayLinear, Structure::PerPixel, Coverage::None, frame_raster(false, den)};
}

ProductType data() { return {Domain::Data, Structure::PerPixel, Coverage::None, frame_raster()}; }

PortDecl port(std::string name, const ProductType& t) {
  PortDecl p;
  p.name = std::move(name);
  p.domain = t.domain;
  p.structure = t.structure;
  p.coverage = t.coverage;
  return p;
}

ParamDecl f32(std::string name, std::uint8_t count) {
  ParamDecl d;
  d.name = std::move(name);
  d.type = ParamType::F32;
  d.count = count;
  return d;
}

ParamDecl u32(std::string name) {
  ParamDecl d;
  d.name = std::move(name);
  d.type = ParamType::U32;
  return d;
}

void register_test_kinds(Registry& r) {
  NodeKind field;
  field.id = "t.field";
  field.stage = Stage::Data;
  field.params = {u32("seed")};
  field.output = fixed(data());
  r.add_kind(std::move(field));

  NodeKind fill;
  fill.id = "t.fill";
  fill.stage = Stage::Frame;
  fill.params = {u32("den")};
  fill.output = [](const TypeArgs& a) { return display(a.params[0].u ? a.params[0].u : 1); };
  r.add_kind(std::move(fill));

  NodeKind blur;
  blur.id = "t.blur";
  blur.stage = Stage::Frame;
  blur.inputs = {port("in", display())};
  blur.params = {f32("radius")};
  blur.output = as_port(0);
  blur.identity = NodeKind::Identity{[](std::span<const Value> p) { return p[0].f[0] == 0.0f; }, 0};
  blur.reach = [](std::span<const Value> p) { return std::uint32_t(std::ceil(3.0f * std::fabs(p[0].f[0]))); };
  blur.entity = EntityRule::Keep;
  r.add_kind(std::move(blur));

  NodeKind grade;
  grade.id = "t.grade";
  grade.stage = Stage::Frame;
  grade.inputs = {port("in", display()), port("field", data())};
  grade.params = {f32("gain")};
  grade.output = as_port(0);
  r.add_kind(std::move(grade));

  NodeKind temporal;
  temporal.id = "t.temporal";
  temporal.stage = Stage::Frame;
  PortDecl prev = port("prev", display()), next = port("next", display());
  prev.other_frames = next.other_frames = true;
  prev.optional = next.optional = true;
  temporal.inputs = {port("in", display()), prev, next};
  temporal.params = {f32("strength")};
  temporal.output = as_port(0);
  r.add_kind(std::move(temporal));

  NodeKind encode;
  encode.id = "t.encode";
  encode.stage = Stage::Output;
  encode.conversion = Conversion::OutputEncode;
  encode.inputs = {port("picture", display())};
  encode.output = fixed({Domain::SrgbEncoded, Structure::PerPixel, Coverage::None, frame_raster()});
  encode.frame_cache = true;  // its form (t.readback8) is 4-byte records: the frame cache's layout, so a cache write roots it
  r.add_kind(std::move(encode));
}

}  // namespace palladion::graph::test
