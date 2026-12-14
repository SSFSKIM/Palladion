#include <cmath>
#include <numeric>

#include "palladion/graph/kind.h"
#include "palladion/graph/types.h"

namespace palladion::graph {

Grid Grid::frame(std::uint32_t num, std::uint32_t den) {
  Grid g;
  g.kind = Kind::Frame;
  const std::uint32_t d = std::gcd(num, den);
  g.num = d ? num / d : num;
  g.den = d ? den / d : den;
  return g;
}

Grid Grid::extent(std::uint32_t width, std::uint32_t height) {
  Grid g;
  g.kind = Kind::Extent;
  g.num = g.den = 0;
  g.width = width;
  g.height = height;
  return g;
}

const char* name(Domain d) {
  switch (d) {
    case Domain::Data: return "Data";
    case Domain::SceneLinear: return "SceneLinear";
    case Domain::DisplayLinear: return "DisplayLinear";
    case Domain::SrgbEncoded: return "SrgbEncoded";
    case Domain::BackdropTriple: return "BackdropTriple";
  }
  return "?";
}

const char* name(Structure s) {
  switch (s) {
    case Structure::PerSample: return "PerSample";
    case Structure::PerPixelPerStep: return "PerPixelPerStep";
    case Structure::PerPixel: return "PerPixel";
  }
  return "?";
}

const char* name(Coverage c) {
  switch (c) {
    case Coverage::None: return "None";
    case Coverage::SampleOA: return "SampleOA";
    case Coverage::TripleW: return "TripleW";
    case Coverage::Overlay: return "Overlay";
  }
  return "?";
}

const char* name(Stage s) {
  switch (s) {
    case Stage::Data: return "1 (data)";
    case Stage::Sample: return "2 (sample)";
    case Stage::Scene: return "3 (scene)";
    case Stage::Layer: return "5 (layer)";
    case Stage::Frame: return "6 (frame)";
    case Stage::Output: return "7 (output)";
  }
  return "?";
}

std::string to_string(const Grid& g) {
  if (g.kind == Grid::Kind::Extent) return std::to_string(g.width) + "x" + std::to_string(g.height);
  return "frame*" + std::to_string(g.num) + "/" + std::to_string(g.den);
}

std::string to_string(const Raster& r) {
  return "view " + std::to_string(r.view) + " " + to_string(r.grid) +
         (r.pattern ? " pattern " + std::to_string(*r.pattern) : std::string());
}

std::string to_string(const ProductType& t) {
  return std::string(name(t.domain)) + "/" + name(t.structure) + "/" + name(t.coverage) + " @ " + to_string(t.raster);
}

// ---- kind.h -------------------------------------------------------------------------------------------------------

Value Value::f32(float v) {
  Value x;
  x.type = ParamType::F32;
  x.f[0] = v;
  x.count = 1;
  return x;
}

Value Value::f32s(std::span<const float> v) {
  Value x;
  x.type = ParamType::F32;
  x.count = std::uint8_t(v.size() <= kMaxFloats ? v.size() : kMaxFloats);
  for (std::size_t k = 0; k < x.count; ++k) x.f[k] = v[k];
  return x;
}

Value Value::u32(std::uint32_t v) {
  Value x;
  x.type = ParamType::U32;
  x.u = v;
  return x;
}

Value Value::i32(std::int32_t v) {
  Value x;
  x.type = ParamType::I32;
  x.i = v;
  return x;
}

Value Value::boolean(bool v) {
  Value x;
  x.type = ParamType::Bool;
  x.u = v ? 1 : 0;
  return x;
}

Value Value::enumeration(std::uint32_t v) {
  Value x;
  x.type = ParamType::Enum;
  x.u = v;
  return x;
}

Value Value::of(const ir::Hash& h) {
  Value x;
  x.type = ParamType::Hash;
  x.hash = h;
  return x;
}

const ProductType* TypeArgs::first(std::size_t p) const {
  if (p >= inputs.size()) return nullptr;
  for (const auto& t : inputs[p])
    if (t) return &*t;
  return nullptr;
}

std::optional<std::size_t> NodeKind::port(std::string_view n) const {
  for (std::size_t k = 0; k < inputs.size(); ++k)
    if (inputs[k].name == n) return k;
  return std::nullopt;
}

std::optional<std::size_t> NodeKind::param(std::string_view n) const {
  for (std::size_t k = 0; k < params.size(); ++k)
    if (params[k].name == n) return k;
  return std::nullopt;
}

std::function<ProductType(const TypeArgs&)> as_port(std::size_t p) {
  return [p](const TypeArgs& a) {
    const PortDecl& port = a.kind->inputs.at(p);
    ProductType t;
    t.domain = port.domain;
    t.structure = port.structure;
    t.coverage = port.coverage;
    if (const ProductType* in = a.first(p))
      t.raster = in->raster;
    else if (port.raster)
      t.raster = *port.raster;
    return t;
  };
}

std::function<ProductType(const TypeArgs&)> fixed(ProductType t) {
  return [t](const TypeArgs&) { return t; };
}

IdsRead ids_of_first() {
  return [](std::span<const Value>, std::uint32_t size) {
    return size ? std::vector<std::uint32_t>{0} : std::vector<std::uint32_t>{};
  };
}

namespace {

/// A parameter's value as planning may see it: a shape parameter's own, a value parameter's type at zero.
std::vector<Value> shape_view(const NodeKind& k, std::span<const Value> params) {
  std::vector<Value> out(k.params.size());
  for (std::size_t p = 0; p < k.params.size(); ++p) {
    const ParamDecl& d = k.params[p];
    if (d.shape && p < params.size()) {
      out[p] = params[p];
      continue;
    }
    out[p].type = d.type;
    if (d.type == ParamType::F32) out[p].count = d.count;
  }
  return out;
}

}  // namespace

std::vector<std::uint32_t> ids_read(const NodeKind& k, std::size_t p, std::span<const Value> params, std::uint32_t size,
                                    std::string* error) {
  std::vector<std::uint32_t> out;
  const PortDecl& port = k.inputs.at(p);
  if (!port.ids_reads) {
    out.resize(size);
    for (std::uint32_t e = 0; e < size; ++e) out[e] = e;
    return out;
  }
  const std::vector<Value> view = shape_view(k, params);
  std::vector<std::uint8_t> named(size, 0);
  for (std::uint32_t e : port.ids_reads(view, size)) {
    if (e >= size) {
      if (error)
        *error = "port '" + port.name + "' declares the ids of element " + std::to_string(e) + " of " +
                 std::to_string(size);
      continue;
    }
    if (named[e]) {
      if (error) *error = "port '" + port.name + "' declares the ids of element " + std::to_string(e) + " twice";
      continue;
    }
    named[e] = 1;
  }
  for (std::uint32_t e = 0; e < size; ++e)
    if (named[e]) out.push_back(e);
  return out;
}

bool well_formed(const NodeKind& k, std::string* error) {
  const auto fail = [&](const std::string& m) {
    if (error) *error = "kind '" + k.id + "': " + m;
    return false;
  };
  if (k.id.empty()) return fail("an empty id");
  if (!k.output) return fail("no output type");
  if (k.scene_form != SceneForm::None && k.stage != Stage::Scene) return fail("a scene form outside stage 3");
  for (std::size_t a = 0; a < k.inputs.size(); ++a) {
    if (k.inputs[a].name.empty()) return fail("an unnamed port");
    if (k.inputs[a].resampled && k.inputs[a].domain != Domain::Data)
      return fail("port '" + k.inputs[a].name + "' is resampled and not Data (a rendered image reaches another raster "
                  "as render-to-texture's Data)");
    for (std::size_t b = 0; b < a; ++b)
      if (k.inputs[a].name == k.inputs[b].name) return fail("two ports named '" + k.inputs[a].name + "'");
  }
  for (std::size_t a = 0; a < k.params.size(); ++a) {
    const ParamDecl& p = k.params[a];
    if (p.name.empty()) return fail("an unnamed parameter");
    for (std::size_t b = 0; b < a; ++b)
      if (p.name == k.params[b].name) return fail("two parameters named '" + p.name + "'");
    if (p.type == ParamType::F32 && (p.count == 0 || p.count > kMaxFloats))
      return fail("parameter '" + p.name + "' has " + std::to_string(p.count) + " floats");
    if (p.type == ParamType::Enum && p.values.empty()) return fail("enum parameter '" + p.name + "' lists no value");
  }
  // Which elements' ids each port reads: probed at every size a single port has and at list sizes up to 16, with the
  // value of every parameter at its type's zero (the graph's build checks each node at its own).
  for (std::size_t p = 0; p < k.inputs.size(); ++p) {
    const PortDecl& port = k.inputs[p];
    if (!port.ids_reads) continue;
    if (port.other_frames)
      return fail("port '" + port.name +
                  "' reads other frames and declares which elements' ids it reads; ids are frame-local");
    for (std::uint32_t size = 0; size <= (port.list ? 16u : 1u); ++size) {
      std::string e;
      ids_read(k, p, {}, size, &e);
      if (!e.empty()) return fail(e + " (with every parameter at zero)");
    }
  }
  if (k.identity) {
    if (!k.identity->holds) return fail("an identity with no predicate");
    if (k.identity->input >= k.inputs.size()) return fail("an identity reading no port");
    const PortDecl& in = k.inputs[k.identity->input];
    if (in.list || in.other_frames) return fail("an identity reading a list or another frame ('" + in.name + "')");
  }
  return true;
}

}  // namespace palladion::graph
