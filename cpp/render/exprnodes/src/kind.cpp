#include "palladion/render/exprnodes/kind.h"

#include <cstring>
#include <stdexcept>
#include <vector>

namespace palladion::render::exprnodes {

using namespace graph;

namespace {

ParamDecl param(const char* name, ParamType t, std::uint8_t count = 1) {
  ParamDecl p;
  p.name = name;
  p.type = t;
  p.count = count;
  p.shape = false;
  return p;
}

template <typename T>
ir::Hash hash_le(std::span<const T> v) {
  static_assert(sizeof(T) == 4);
  std::vector<std::uint8_t> bytes(v.size() * 4);
  for (std::size_t i = 0; i < v.size(); ++i) {
    std::uint32_t w;
    std::memcpy(&w, &v[i], 4);
    for (int b = 0; b < 4; ++b) bytes[4 * i + std::size_t(b)] = std::uint8_t(w >> (8 * b));
  }
  return ir::blake3(bytes);
}

}  // namespace

void register_kind(Registry& r) {
  NodeKind k;
  k.id = kKind;
  k.stage = Stage::Data;
  k.conversion = Conversion::None;
  k.scene_form = SceneForm::None;
  k.params = {param("kernel", ParamType::Hash),     param("outputs", ParamType::Hash),
              param("u_samples", ParamType::U32),   param("v_samples", ParamType::U32),
              param("domain", ParamType::F32, 4),   param("leaf_count", ParamType::U32),
              param("leaf_steps", ParamType::U32),  param("leaves", ParamType::Hash)};
  k.output = fixed(ProductType{Domain::Data, Structure::Records, Coverage::None, {}});
  k.ids = false;
  k.reuse = Reuse::Shared;
  k.stochastic = false;
  k.frame_cache = false;
  std::string error;
  if (!r.add_kind(std::move(k), &error)) throw std::logic_error("exprnodes: " + error);
}

void ensure_streams_form(Registry& r) {
  Component c;
  c.name = "streams";
  c.kind = gpu::SlotKind::Bytes;
  c.record_bytes = 4;
  const Form f{kForm, {c}, ""};
  if (const Form* have = r.form(kForm)) {
    if (!(*have == f)) throw std::logic_error("exprnodes: the registry's expr.streams.v1 is another form");
    return;
  }
  std::string error;
  if (!r.add_form(f, &error)) throw std::logic_error("exprnodes: " + error);
}

ir::Hash outputs_hash(std::span<const std::uint32_t> outputs) { return hash_le(outputs); }
ir::Hash leaves_hash(std::span<const float> leaves) { return hash_le(leaves); }

Values values_of(std::span<const Value> p) {
  if (p.size() != 8) throw std::invalid_argument("exprnodes: an engine.expr_surface node has eight parameters");
  Values v;
  v.kernel = p[kKernel].hash;
  v.outputs = p[kOutputs].hash;
  v.u = p[kUSamples].u;
  v.v = p[kVSamples].u;
  for (int i = 0; i < 4; ++i) v.domain[i] = p[kDomain].f[std::size_t(i)];
  v.leaf_count = p[kLeafCount].u;
  v.leaf_steps = p[kLeafSteps].u;
  v.leaves = p[kLeaves].hash;
  return v;
}

Described describe(const scene::Kernel& k) {
  Described d;
  const std::uint32_t steps = k.leaf_count ? std::uint32_t(k.params.size() / k.leaf_count) : 1;
  d.leaves = std::span<const float>(k.params);
  d.params = {Value::of(k.kernel),
              Value::of(outputs_hash(k.outputs)),
              Value::u32(k.u_samples),
              Value::u32(k.v_samples),
              Value::f32s(k.domain),
              Value::u32(k.leaf_count),
              Value::u32(steps),
              Value::of(leaves_hash(d.leaves))};
  return d;
}

}  // namespace palladion::render::exprnodes
