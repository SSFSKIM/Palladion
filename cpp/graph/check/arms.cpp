#include "arms.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <map>

#include "exact.h"
#include "palladion/shaders/pld_graph_shaders.h"
#include "palladion/graph/registry.h"

namespace palladion::graph::check {

namespace {

constexpr std::uint32_t kW = 128, kH = 128;
using Tuning = std::vector<std::pair<std::string, std::uint64_t>>;
using Builder = std::function<BuildResult(const RegistrySnapshot&)>;

Run run(std::string name, Builder b, Tuning t = {}, std::uint32_t pick = 0) {
  Run r;
  r.name = std::move(name);
  r.build = std::move(b);
  r.tuning = std::move(t);
  r.pick = pick;
  r.width = kW;
  r.height = kH;
  return r;
}

Outcome go(const Exec& ex, const Run& r) {
  Outcome o = execute(ex, r);
  EXPECT_EQ(o.error, "") << r.name;
  return o;
}

using Outcomes = std::map<std::string, Outcome>;

/// Every run of an arm's enumeration, by name (the same enumeration acceptance_runs gives the oracle and poison passes).
Outcomes go_all(const Exec& ex, const std::vector<Run>& runs) {
  Outcomes out;
  for (const Run& r : runs) out.emplace(r.name, go(ex, r));
  return out;
}

const Outcome& at(const Outcomes& o, const std::string& name) {
  static const Outcome none;
  const auto it = o.find(name);
  if (it != o.end()) return it->second;
  ADD_FAILURE() << "no run named " << name;
  return none;
}

constexpr std::size_t kPictureBytes = std::size_t(kW) * kH * 16, kIdsBytes = std::size_t(kW) * kH * 4;

/// The run's picture: exactly one Output capture, of the picture's size (kW x kH RGBA32F). Anything else is a test
/// failure naming the run, and null, so that no comparison reads a picture that was never captured.
const std::vector<std::uint8_t>* picture(const Outcome& o, const std::string& name) {
  const std::vector<std::uint8_t>* found = nullptr;
  std::size_t n = 0;
  for (const Capture& c : o.captures)
    if (c.kind == RootKind::Output) ++n, found = &c.bytes;
  if (n != 1) {
    ADD_FAILURE() << name << ": " << n << " pictures captured, not one";
    return nullptr;
  }
  if (found->size() != kPictureBytes) {
    ADD_FAILURE() << name << ": a picture of " << found->size() << " bytes, not " << kPictureBytes;
    return nullptr;
  }
  return found;
}
const std::vector<std::uint8_t>* picture(const Outcomes& o, const std::string& name) { return picture(at(o, name), name); }

/// An entity plane of `o`'s ids root on `node`, of the picture's size in 4-byte ids; else a failure and null.
const std::vector<std::uint8_t>* ids_plane(const Outcome& o, const std::string& run, const std::string& node) {
  const std::vector<std::uint8_t>* b = o.find(RootKind::Ids, node);
  if (!b) {
    ADD_FAILURE() << run << ": no ids root on " << node << " was read back";
    return nullptr;
  }
  if (b->size() != kIdsBytes) {
    ADD_FAILURE() << run << ": the ids plane of " << node << " is " << b->size() << " bytes, not " << kIdsBytes;
    return nullptr;
  }
  return b;
}

/// The seed the graph `b` gives its node of kind `kind` (node_seed of its hash), as the harness's run builds it.
std::uint32_t seed_of(const Builder& b, const std::string& kind) {
  const BuildResult r = b(*world());
  if (r.graph)
    for (const Node& n : r.graph->nodes())
      if (n.kind && n.kind->id == kind) return node_seed(n.hash);
  ADD_FAILURE() << "no node of kind " << kind << " in its graph";
  return 0;
}

bool same_float(float a, float b) { return std::memcmp(&a, &b, 4) == 0; }

// ---- Graphs --------------------------------------------------------------------------------------------------------

Params floats8(const std::array<float, 8>& v) { return {Value::f32s(v)}; }

NodeRef encode(GraphBuilder& b, NodeRef picture) {
  b.picture(picture);
  const NodeRef e = b.add("g.encode", {}, {{Input::of(picture)}});
  b.root(RootKind::Output, e);
  return e;
}

Builder source_graph(std::uint32_t seed) {
  return [seed](const RegistrySnapshot& r) {
    GraphBuilder b(r);
    encode(b, b.add("g.source", {Value::u32(seed)}));
    return b.build();
  };
}

std::uint32_t chain_index(const Chain& ch) {
  for (std::uint32_t i = 0; i < chains().size(); ++i)
    if (chains()[i].fused == ch.fused) return i;
  return 0;
}

/// A fusion chain over g.source, with the chain's parameters for `seed`.
Builder chain_graph(const Chain& ch, std::uint32_t seed) {
  return [ch, seed](const RegistrySnapshot& r) {
    GraphBuilder b(r);
    NodeRef last = b.add("g.source", {Value::u32(seed)});
    const std::vector<std::array<float, 8>> p = chain_params(ch, seed);
    for (std::size_t l = 0; l < ch.links.size(); ++l) last = b.add(ch.links[l], floats8(p[l]), {{Input::of(last)}});
    encode(b, last);
    return b.build();
  };
}

/// The fusion control's graph: the chain over g.points (its inputs chosen to straddle link 0's form's rounding
/// boundaries: exact.h's control_inputs); with `moved`, link 0's multiply operand one unit in the last place off
/// (control_params), so the chain's stored words differ by construction.
Builder control_graph(const Chain& ch, std::uint32_t seed, bool moved) {
  return [ch, seed, moved](const RegistrySnapshot& r) {
    GraphBuilder b(r);
    NodeRef last = b.add("g.points", {Value::u32(chain_index(ch)), Value::u32(seed)});
    const std::vector<std::array<float, 8>> p = moved ? control_params(ch, seed) : chain_params(ch, seed);
    for (std::size_t l = 0; l < ch.links.size(); ++l) last = b.add(ch.links[l], floats8(p[l]), {{Input::of(last)}});
    encode(b, last);
    return b.build();
  };
}

/// The chain computed by one node of kind `kind` (a recorded hardware-rounding kind).
Builder whole_chain_graph(const Chain& ch, const std::string& kind, std::uint32_t seed) {
  return [ch, kind, seed](const RegistrySnapshot& r) {
    GraphBuilder b(r);
    const NodeRef src = b.add("g.source", {Value::u32(seed)});
    Params p;
    for (std::size_t l = 0; l < 3; ++l)
      p.push_back(Value::f32s(l < ch.links.size() ? link_params(ch.links[l], seed * 16 + std::uint32_t(l)) : std::array<float, 8>{}));
    encode(b, b.add(kind, p, {{Input::of(src)}}));
    return b.build();
  };
}

Builder tag_graph(bool field_member, bool texel) {
  return [field_member, texel](const RegistrySnapshot& r) {
    GraphBuilder b(r);
    const NodeRef src = b.add("g.source", {Value::u32(3)});
    Input field = Input::absent();
    if (field_member) field = Input::of(b.add("g.field", {Value::u32(9)}));
    if (texel)
      field = Input::of(b.add("g.pkg.texel", {Value::of(ir::blake3({reinterpret_cast<const std::uint8_t*>("pkg_texel"), 9})),
                                              Value::u32(77), Value::u32(0xFFFFFF)}));
    encode(b, b.add("g.tag", {}, {{Input::of(src)}, {field}}));
    return b.build();
  };
}

const ir::Hash& effect_source() {
  static const ir::Hash h = ir::blake3({reinterpret_cast<const std::uint8_t*>("pkg_effect"), 10});
  return h;
}

/// A data texel into a binary16 product, read by g.tagf (whose picture is then the product's texels); without it,
/// g.tagf passes its input through.
Builder texel16_graph(bool texel) {
  return [texel](const RegistrySnapshot& r) {
    GraphBuilder b(r);
    const NodeRef src = b.add("g.source", {Value::u32(3)});
    Input field = Input::absent();
    if (texel)
      field = Input::of(b.add("g.pkg.texel.h16",
                              {Value::of(ir::blake3({reinterpret_cast<const std::uint8_t*>("pkg_texel_h16"), 13})),
                               Value::u32(91)}));
    encode(b, b.add("g.tagf", {}, {{Input::of(src)}, {field}}));
    return b.build();
  };
}

const std::array<float, 4> kGrain{0.25f, 0.125f, 0.5f, 0.0625f};

/// The stochastic frame effect over g.source: its node's seed is its only variation.
Builder grain_graph() {
  return [](const RegistrySnapshot& r) {
    GraphBuilder b(r);
    const NodeRef src = b.add("g.source", {Value::u32(3)});
    encode(b, b.add("g.pkg.grain",
                    {Value::of(ir::blake3({reinterpret_cast<const std::uint8_t*>("pkg_grain"), 9})), Value::f32s(kGrain)},
                    {{Input::of(src)}}));
    return b.build();
  };
}

Builder effect_graph() {
  return [](const RegistrySnapshot& r) {
    GraphBuilder b(r);
    const NodeRef src = b.add("g.source", {Value::u32(3)});
    const NodeRef fx = b.add("g.pkg.effect",
                             {Value::of(effect_source()), Value::f32s(std::array<float, 4>{0.75f, 0.5f, 0.9f, 1.1f}),
                              Value::f32s(std::array<float, 4>{0.125f, 0.03f, 0.2f, -0.05f})},
                             {{Input::of(src)}});
    encode(b, fx);
    return b.build();
  };
}

Builder filter_graph(std::uint32_t radius) {
  return [radius](const RegistrySnapshot& r) {
    GraphBuilder b(r);
    const NodeRef src = b.add("g.source", {Value::u32(3)});
    encode(b, b.add("g.pkg.filter", {Value::of(ir::blake3({reinterpret_cast<const std::uint8_t*>("pkg_filter"), 10})),
                                     Value::u32(radius)},
                    {{Input::of(src)}}));
    return b.build();
  };
}

constexpr std::uint32_t kShapesSeed = 5, kCell = 16;
const std::array<float, 4> kWarp{2.0f, -1.0f, 0.5f, -3.0f};

/// shapes -> blur -> warp -> g.mad.h16 -> g.over.f32 (F1) -> encode, with the roots asked: ids on warp, cache on the
/// picture, ids on shapes.
Builder roots_graph(bool ids_warp, bool cache, bool ids_shapes) {
  return [=](const RegistrySnapshot& r) {
    GraphBuilder b(r);
    const NodeRef shapes = b.add("g.shapes", {Value::u32(kShapesSeed), Value::u32(kCell)});
    const NodeRef blur = b.add("g.blur", {Value::f32(2.0f)}, {{Input::of(shapes)}});
    const NodeRef warp = b.add("g.warp", {Value::f32s(kWarp)}, {{Input::of(blur)}});
    const NodeRef mad = b.add("g.mad.h16", floats8(link_params("g.mad.h16", 41)), {{Input::of(warp)}});
    const NodeRef over = b.add("g.over.f32", floats8(link_params("g.over.f32", 42)), {{Input::of(mad)}});
    const NodeRef out = encode(b, over);
    if (ids_warp) b.root(RootKind::Ids, warp);
    if (cache) b.root(RootKind::CacheWrite, out);  // the cache stores the encoded output (`roots`)
    if (ids_shapes) b.root(RootKind::Ids, shapes);
    return b.build();
  };
}

/// shapes -> (blur | warp | nothing) -> encode, with ids roots on shapes and on the middle node.
Builder entity_graph(const std::string& middle) {
  return [middle](const RegistrySnapshot& r) {
    GraphBuilder b(r);
    const NodeRef shapes = b.add("g.shapes", {Value::u32(kShapesSeed), Value::u32(kCell)});
    NodeRef last = shapes;
    if (middle == "g.blur") last = b.add("g.blur", {Value::f32(3.0f)}, {{Input::of(shapes)}});
    if (middle == "g.warp") last = b.add("g.warp", {Value::f32s(kWarp)}, {{Input::of(shapes)}});
    encode(b, last);
    b.root(RootKind::Ids, shapes);
    if (last.index != shapes.index) b.root(RootKind::Ids, last);
    return b.build();
  };
}

/// source (tiles) -> tobytes -> frombytes (bands: the product split) -> F1's chain -> encode (bands).
Builder tuning_graph() {
  return [](const RegistrySnapshot& r) {
    GraphBuilder b(r);
    const NodeRef src = b.add("g.source", {Value::u32(11)});
    const NodeRef to = b.add("g.tobytes", {}, {{Input::of(src)}});
    const NodeRef from = b.add("g.frombytes", {}, {{Input::of(to)}});
    const NodeRef mad = b.add("g.mad.h16", floats8(link_params("g.mad.h16", 51)), {{Input::of(from)}});
    encode(b, b.add("g.over.f32", floats8(link_params("g.over.f32", 52)), {{Input::of(mad)}}));
    return b.build();
  };
}

// ---- CPU references ------------------------------------------------------------------------------------------------

/// Texels of a picture whose bits differ from `ref(x, y)`.
template <class F>
std::uint64_t picture_differs(const std::vector<std::uint8_t>& bytes, F ref) {
  if (bytes.size() != std::size_t(kW) * kH * 16) return std::uint64_t(kW) * kH;
  const float* p = floats(bytes);
  std::uint64_t n = 0;
  for (std::uint32_t y = 0; y < kH; ++y)
    for (std::uint32_t x = 0; x < kW; ++x) {
      const std::array<float, 4> want = ref(x, y);
      const float* got = p + (std::size_t(y) * kW + x) * 4;
      n += !(same_float(got[0], want[0]) && same_float(got[1], want[1]) && same_float(got[2], want[2]) &&
             same_float(got[3], want[3]));
    }
  return n;
}

std::array<float, 4> texel(const std::vector<std::uint8_t>& bytes, std::uint32_t x, std::uint32_t y) {
  const float* p = floats(bytes) + (std::size_t(y) * kW + x) * 4;
  return {p[0], p[1], p[2], p[3]};
}

std::string words4(const std::array<float, 4>& v) {
  char s[48];
  std::snprintf(s, sizeof s, "%08x %08x %08x %08x", std::bit_cast<std::uint32_t>(v[0]), std::bit_cast<std::uint32_t>(v[1]),
                std::bit_cast<std::uint32_t>(v[2]), std::bit_cast<std::uint32_t>(v[3]));
  return s;
}

/// The first texel at which two pictures differ, for a failure's message: its input, both sides' words, and the CPU's
/// words for it (exact.h, the forms' rounding as the kernels compute it).
template <class Input, class Cpu>
std::string first_difference(const std::vector<std::uint8_t>& a, const char* an, const std::vector<std::uint8_t>& b,
                             const char* bn, Input input, Cpu cpu) {
  if (a.size() != std::size_t(kW) * kH * 16 || b.size() != a.size()) return "sizes differ";
  for (std::uint32_t y = 0; y < kH; ++y)
    for (std::uint32_t x = 0; x < kW; ++x) {
      const std::array<float, 4> u = texel(a, x, y), v = texel(b, x, y);
      if (std::memcmp(u.data(), v.data(), 16) == 0) continue;
      const std::array<float, 4> in = input(x, y);
      char s[64];
      std::snprintf(s, sizeof s, "texel (%u, %u): input (%.9g, %.9g, %.9g, %.9g)", x, y, double(in[0]), double(in[1]),
                    double(in[2]), double(in[3]));
      return std::string(s) + "; " + an + " " + words4(u) + ", " + bn + " " + words4(v) + ", CPU " + words4(cpu(x, y));
    }
  return "none";
}

/// The first texel of a picture whose words differ from the CPU's, with both, for a failure's message.
template <class Cpu>
std::string first_against(const std::vector<std::uint8_t>& got, Cpu cpu) {
  for (std::uint32_t y = 0; y < kH; ++y)
    for (std::uint32_t x = 0; x < kW; ++x) {
      const std::array<float, 4> g = texel(got, x, y), w = cpu(x, y);
      if (std::memcmp(g.data(), w.data(), 16) != 0)
        return "texel (" + std::to_string(x) + ", " + std::to_string(y) + "): device " + words4(g) + ", CPU " + words4(w);
    }
  return "none";
}

// ---- The acceptance runs, per arm ------------------------------------------------------------------------------------
// Each arm checks the outcomes of its own enumeration, and acceptance_runs() is their concatenation: the oracle and
// poison passes run exactly the runs the arms judge.

std::vector<Run> fusion_runs() {
  std::vector<Run> out{run("fusion.source", source_graph(1))};
  for (const Chain& ch : chains())
    for (std::uint32_t seed : {1u, 2u, 3u}) {
      const std::string n = "fusion." + ch.fused + ".seed" + std::to_string(seed);
      out.push_back(run(n + ".unfused", chain_graph(ch, seed), {{"unfused", 1}}));
      out.push_back(run(n + ".fused", chain_graph(ch, seed)));
      out.push_back(run(n + ".control.unfused", control_graph(ch, seed, false), {{"unfused", 1}}));
      out.push_back(run(n + ".control", control_graph(ch, seed, true)));
    }
  return out;
}

std::vector<Run> insertion_runs() {
  return {run("insertion.texel.without", tag_graph(false, false)),
          run("insertion.texel.with", tag_graph(false, true)),
          run("insertion.texel16.without", texel16_graph(false)),
          run("insertion.texel16.with", texel16_graph(true)),
          run("insertion.effect.without", source_graph(3)),
          run("insertion.effect.separate", effect_graph(), {{"unfused", 1}}),
          run("insertion.effect.specialised", effect_graph()),
          run("insertion.grain.separate", grain_graph(), {{"unfused", 1}}),
          run("insertion.grain.specialised", grain_graph()),
          run("insertion.filter.with", filter_graph(2))};
}

std::vector<Run> identity_runs() {
  return {run("identity.pick0", tag_graph(true, false), {}, 0), run("identity.pick1", tag_graph(true, false), {}, 1)};
}

struct RootsVariant {
  const char* name;
  bool ids_warp, cache, ids_shapes;
};
constexpr RootsVariant kRootsVariants[] = {{"output", false, false, false},
                                           {"ids", true, false, false},
                                           {"cache", false, true, false},
                                           {"ids+cache", true, true, false},
                                           {"ids-at-source", false, false, true},
                                           {"ids+cache+ids-at-source", true, true, true}};

std::vector<Run> roots_runs() {
  std::vector<Run> out;
  for (const RootsVariant& v : kRootsVariants)
    out.push_back(run(std::string("roots.") + v.name, roots_graph(v.ids_warp, v.cache, v.ids_shapes)));
  return out;
}

std::vector<Run> entity_runs() {
  return {run("entity.keep", entity_graph("g.blur")), run("entity.remap", entity_graph("g.warp"))};
}

/// Every registered tuning field's sweep, and for the splits explicit sizes that cut this graph whatever the device's
/// default (the default dispatch_limit is 0xFFFFFFFF on Metal, and the sweep's largest sizes cut nothing at 128x128).
std::vector<std::pair<std::string, std::uint64_t>> tuning_values() {
  std::vector<std::pair<std::string, std::uint64_t>> out;
  for (const TuningField* field : world()->tuning_fields()) {
    std::vector<std::uint64_t> values = field->sweep;
    if (field->name == "slot_bytes_limit") values.insert(values.end(), {16384, 131072});
    if (field->name == "dispatch_limit") values.insert(values.end(), {16, 32});
    for (std::uint64_t v : values) out.emplace_back(field->name, v);
  }
  return out;
}
std::string tuning_name(const std::string& field, std::uint64_t v) { return "tuning." + field + "=" + std::to_string(v); }

std::vector<Run> tuning_runs() {
  std::vector<Run> out{run("tuning.default", tuning_graph())};
  for (const auto& [field, v] : tuning_values()) out.push_back(run(tuning_name(field, v), tuning_graph(), {{field, v}}));
  return out;
}

/// Every pointwise kind alone over g.source, seed 1: the nine `Chain`s of one link each, with the chain's parameters.
std::vector<Chain> pointwise_alone() {
  std::vector<Chain> out;
  for (const char* op : {"mad", "over", "lerp"})
    for (const char* form : {"h16", "u8", "f32"}) out.push_back({"", {std::string("g.") + op + "." + form}, "", ""});
  return out;
}
std::vector<Run> pointwise_runs() {
  std::vector<Run> out;
  for (const Chain& alone : pointwise_alone()) out.push_back(run("coverage." + alone.links[0], chain_graph(alone, 1)));
  return out;
}

}  // namespace

// ---- The arms ------------------------------------------------------------------------------------------------------

// Red behind blue on opaque green. Count area in quarters and opacity in sixteenths; the shutter's
// increasing weights (odd integers summing to steps squared) make the order of the list observable.
void shutter_arm(const Exec& base, std::vector<std::vector<std::uint8_t>>* captures) {
  Registry reg(*(base.registry ? base.registry : world()));
  register_shutter(reg);
  Exec ex = base;
  ex.registry = reg.freeze();
  std::string error;
  ex.pipelines = Pipelines::warm(*ex.registry, *base.device, base.pipelines.get(), &error);
  ASSERT_TRUE(ex.pipelines) << error;
  for (std::uint32_t steps : {1u, 8u}) {
    const auto graph = [steps](const RegistrySnapshot& r) {
      GraphBuilder b(r);
      std::vector<Input> layers;
      for (std::uint32_t i = 0; i < steps; ++i) layers.push_back(Input::of(b.add("g.layers", {Value::u32((i * 5) % steps)})));
      encode(b, b.add("g.shutter", {}, {layers}));
      return b.build();
    };
    const auto reference = [steps](int x, int y) {
      int red = 0, blue = 0;
      for (int i = 0; i < int(steps); ++i) {
        const int phase = (i * 5) % int(steps);  // deliberately not the sample's index
        const int r = 3 * std::clamp(97 + 36 * phase - 4 * x, 0, 4);
        const int b = 2 * std::clamp(387 - 28 * phase - 4 * y, 0, 4);
        red += (2 * i + 1) * r * (16 - b);
        blue += (2 * i + 1) * b * 16;
      }
      const float scale = 1.0f / float(256 * steps * steps);
      return std::array<float, 4>{red * scale, 1 - (red + blue) * scale, blue * scale, 1};
    };
    std::vector<std::uint8_t> control;
    for (const std::string mode : {"private", "reuse", "stream", "fused"}) {
      const bool fused = mode == "fused";
      Run r = run("shutter." + std::to_string(steps) + "." + mode, graph,
                  {{"unfused", !fused}, {"lists_per_frame", 4}, {"stream_steps", mode == "stream"}});
      r.shutter_steps = steps;
      r.reuse_scratch = mode != "private";
      SCOPED_TRACE(r.name);
      const Outcome o = go(ex, r);
      ASSERT_TRUE(o.error.empty());
      EXPECT_EQ(o.own_textures, fused ? 0u : (base.reuse_scratch && !base.placed_by_lifetime && mode != "private") ? 1u : steps);
      EXPECT_EQ(o.count(".resolve"), fused ? 0u : steps);
      if (fused) {
        EXPECT_EQ(o.chains, std::vector<std::string>{steps == 1 ? "g.fuse.shutter" : "g.fold.shutter"});
        EXPECT_EQ(o.count(steps == 1 ? ".singleton" : ".fold"), 1u);
      } else {
        EXPECT_TRUE(o.chains.empty());
      }
      const auto* bytes = picture(o, r.name);
      ASSERT_NE(bytes, nullptr);
      if (captures) captures->push_back(*bytes);
      if (!ex.kernels) continue;
      if (mode == "private") {
        control = *bytes;
        EXPECT_EQ(picture_differs(control, reference), 0u) << first_against(control, reference);
      } else {
        EXPECT_EQ(differing(control, *bytes), 0u) << "shutter bytes changed";
      }
    }
  }
}

void fusion_arm(const Exec& ex) {
  const Outcomes o = go_all(ex, fusion_runs());
  // The source's integers against the CPU's.
  if (const auto* src = picture(o, "fusion.source"); src && ex.kernels)
    EXPECT_EQ(picture_differs(*src, [](std::uint32_t x, std::uint32_t y) { return source_texel(x, y, 1); }), 0u);
  for (const Chain& ch : chains()) {
    std::uint64_t control_chain = 0, predicted = 0, words = 0;
    bool compared = true;
    for (std::uint32_t seed : {1u, 2u, 3u}) {
      const std::string n = "fusion." + ch.fused + ".seed" + std::to_string(seed);
      const Outcome &u = at(o, n + ".unfused"), &f = at(o, n + ".fused");
      const Outcome &cu = at(o, n + ".control.unfused"), &c = at(o, n + ".control");
      EXPECT_TRUE(u.chains.empty()) << n;
      EXPECT_EQ(f.chains, std::vector<std::string>{ch.fused}) << n << ": the fused form was not taken";
      EXPECT_TRUE(f.uses(ch.fused)) << n;
      EXPECT_TRUE(cu.chains.empty()) << n << ".control.unfused";
      EXPECT_EQ(c.chains, std::vector<std::string>{ch.fused}) << n << ": the control did not take the fused form";
      EXPECT_EQ(u.count(".op"), ch.links.size()) << n << ": the unfused chain runs one pass per link";
      const auto *ub = picture(u, n + ".unfused"), *fb = picture(f, n + ".fused");
      const auto *cub = picture(cu, n + ".control.unfused"), *cb = picture(c, n + ".control");
      if (!ub || !fb || !cub || !cb) {
        compared = false;
        continue;
      }
      if (!ex.kernels) continue;
      // (a) The acceptance property: fused equals unfused.
      const std::uint64_t d = differing(*ub, *fb);
      EXPECT_EQ(d, 0u) << n << ": fused differs from unfused in " << d << " words; first: "
                       << first_difference(
                              *ub, "unfused", *fb, "fused",
                              [&](std::uint32_t x, std::uint32_t y) { return source_texel(x, y, seed); },
                              [&](std::uint32_t x, std::uint32_t y) {
                                return chain_texel(ch, chain_params(ch, seed), x, y, seed);
                              });
      // (b) The control: the fused form with link 0's operand one ulp off, over inputs that straddle link 0's form's
      // rounding boundaries, against the unfused chain over the same inputs.
      control_chain += differing(*cub, *cb);
      predicted += control_proof(ch, seed, kW, kH).last;
      words += cub->size() / 4;
    }
    if (!ex.kernels || !compared) continue;
    std::printf("graph-check fusion %s: fused equals unfused on 3 seeds; the control (link 0's multiply operand one ulp "
                "off, over inputs straddling its %s rounding) differs in %llu of %llu words, the CPU's chain in %llu "
                "(required to differ)\n",
                ch.fused.c_str(), ch.links[kControlLink].ends_with(".h16") ? "binary16" : "8-bit",
                (unsigned long long)control_chain, (unsigned long long)words, (unsigned long long)predicted);
    EXPECT_GT(control_chain, 0u) << ch.fused << ": the fusion control did not differ from the unfused chain: the arm "
                                                "cannot see a one-unit difference through an elided rounding here";
  }
}

void insertion_arm(const Exec& ex) {
  const Outcomes o = go_all(ex, insertion_runs());
  // Stage 1: a data texel into a graph whose g.tag read no field.
  const Outcome& t1 = at(o, "insertion.texel.with");
  EXPECT_TRUE(t1.uses("g.pkg.texel"));
  EXPECT_EQ(t1.no_address, 1u) << "the data texel is one kPassNoAddress pass";
  const std::uint32_t texel_seed = seed_of(tag_graph(false, true), "g.pkg.texel");
  const auto *t0b = picture(o, "insertion.texel.without"), *t1b = picture(o, "insertion.texel.with");
  if (ex.kernels && t0b && t1b) {
    EXPECT_EQ(picture_differs(*t0b, [](std::uint32_t x, std::uint32_t y) { return source_texel(x, y, 3); }), 0u);
    EXPECT_EQ(picture_differs(*t1b,
                              [&](std::uint32_t x, std::uint32_t y) {
                                std::array<float, 4> s = source_texel(x, y, 3);
                                s[3] = float(hash_texel(x, y, kW, 77, 0xFFFFFF, texel_seed));
                                return s;
                              }),
              0u)
        << "the data texel against the CPU's, under its node's seed " << texel_seed;
  }
  // Stage 1 into a binary16 product: the wrapper rounds the author's float4 by roundHalf (the device's own store would
  // round toward zero), so the picture is the CPU's roundHalf of each fraction.
  const Outcome& h1 = at(o, "insertion.texel16.with");
  EXPECT_TRUE(h1.uses("g.pkg.texel.h16"));
  EXPECT_EQ(h1.no_address, 1u);
  const std::uint32_t texel16_seed = seed_of(texel16_graph(true), "g.pkg.texel.h16");
  const auto *h0b = picture(o, "insertion.texel16.without"), *h1b = picture(o, "insertion.texel16.with");
  if (ex.kernels && h0b && h1b) {
    EXPECT_EQ(picture_differs(*h0b, [](std::uint32_t x, std::uint32_t y) { return source_texel(x, y, 3); }), 0u);
    const std::uint64_t d =
        picture_differs(*h1b, [&](std::uint32_t x, std::uint32_t y) { return field_texel_h16(x, y, 91, texel16_seed); });
    EXPECT_EQ(d, 0u) << "the binary16 data texel differs from the CPU's roundHalf at " << d << " texels; first: "
                     << first_against(*h1b, [&](std::uint32_t x, std::uint32_t y) {
                          return field_texel_h16(x, y, 91, texel16_seed);
                        });
  }
  // Stage 6, pointwise: the frame effect, separate (unfused) and specialised (the fused form over the encode).
  const Outcome &sep = at(o, "insertion.effect.separate"), &spec = at(o, "insertion.effect.specialised");
  EXPECT_TRUE(sep.chains.empty());
  EXPECT_EQ(sep.no_address, 1u);
  EXPECT_EQ(spec.chains, std::vector<std::string>{"g.fuse.effect_encode"});
  EXPECT_EQ(spec.no_address, 0u) << "the specialised form is the engine's pass";
  const auto *e0b = picture(o, "insertion.effect.without"), *sepb = picture(sep, "insertion.effect.separate"),
             *specb = picture(spec, "insertion.effect.specialised");
  if (ex.kernels && e0b && sepb && specb) {
    EXPECT_EQ(differing(*sepb, *specb), 0u)
        << "separate and specialised differ; first: "
        << first_difference(
               *sepb, "separate", *specb, "specialised",
               [](std::uint32_t x, std::uint32_t y) { return source_texel(x, y, 3); },
               [](std::uint32_t x, std::uint32_t y) { return effect_texel(x, y); });
    EXPECT_GT(differing(*sepb, *e0b), 0u) << "the effect changed nothing";
  }
  // Stage 6, pointwise and stochastic: both forms are pushed the node's seed, so they draw the same numbers.
  const Outcome &gsep = at(o, "insertion.grain.separate"), &gspec = at(o, "insertion.grain.specialised");
  EXPECT_TRUE(gsep.chains.empty());
  EXPECT_EQ(gsep.no_address, 1u);
  EXPECT_EQ(gspec.chains, std::vector<std::string>{"g.fuse.grain_encode"});
  const std::uint32_t grain_seed = seed_of(grain_graph(), "g.pkg.grain");
  const auto grain_ref = [&](std::uint32_t x, std::uint32_t y) { return grain_texel(x, y, grain_seed, kGrain); };
  const auto *gsepb = picture(gsep, "insertion.grain.separate"), *gspecb = picture(gspec, "insertion.grain.specialised");
  if (ex.kernels && e0b && gsepb && gspecb) {
    EXPECT_EQ(differing(*gsepb, *gspecb), 0u)
        << "the stochastic effect's separate and specialised forms differ; first: "
        << first_difference(
               *gsepb, "separate", *gspecb, "specialised",
               [](std::uint32_t x, std::uint32_t y) { return source_texel(x, y, 3); }, grain_ref);
    EXPECT_EQ(picture_differs(*gsepb, grain_ref), 0u) << "the stochastic effect against the CPU's, under its node's seed "
                                                      << grain_seed;
    EXPECT_GT(differing(*gsepb, *e0b), 0u) << "the stochastic effect changed nothing";
  }
  // Stage 6, with reach: the frame filter, a max over its radius, against the CPU's over the graph without it.
  constexpr std::uint32_t radius = 2;
  const Outcome& f1 = at(o, "insertion.filter.with");
  EXPECT_EQ(f1.no_address, 1u);
  const auto* f1b = picture(f1, "insertion.filter.with");
  if (ex.kernels && e0b && f1b) {
    const std::vector<std::uint8_t>& base = *e0b;
    EXPECT_EQ(picture_differs(*f1b,
                              [&](std::uint32_t x, std::uint32_t y) {
                                std::array<float, 4> m = texel(base, x, y);
                                for (int dy = -int(radius); dy <= int(radius); ++dy)
                                  for (int dx = -int(radius); dx <= int(radius); ++dx) {
                                    const std::uint32_t sx = std::uint32_t(std::clamp(int(x) + dx, 0, int(kW) - 1));
                                    const std::uint32_t sy = std::uint32_t(std::clamp(int(y) + dy, 0, int(kH) - 1));
                                    const std::array<float, 4> v = texel(base, sx, sy);
                                    for (int k = 0; k < 4; ++k) m[k] = std::max(m[k], v[k]);
                                  }
                                return m;
                              }),
              0u);
  }
}

void identity_arm(const Exec& ex) {
  const Outcomes o = go_all(ex, identity_runs());
  const Outcome &gpu_pick = at(o, "identity.pick0"), &cpu_pick = at(o, "identity.pick1");
  EXPECT_TRUE(gpu_pick.uses("g.field.gpu"));
  EXPECT_TRUE(cpu_pick.uses("g.field.cpu"));
  const auto *gb = picture(gpu_pick, "identity.pick0"), *cb = picture(cpu_pick, "identity.pick1");
  if (!ex.kernels || !gb || !cb) return;
  EXPECT_EQ(differing(*gb, *cb), 0u) << "the identity group's members differ";
  EXPECT_EQ(picture_differs(*gb,
                            [](std::uint32_t x, std::uint32_t y) {
                              std::array<float, 4> s = source_texel(x, y, 3);
                              s[3] = float(field_value(x, y, 9));
                              return s;
                            }),
            0u);
}

void fit_arm(const Exec& base) {
  Registry reg(*(base.registry ? base.registry : world()));
  register_fit(reg);
  Exec ex = base;
  ex.registry = reg.freeze();
  std::string error;
  ex.pipelines = Pipelines::warm(*ex.registry, *base.device, base.pipelines.get(), &error);
  ASSERT_TRUE(ex.pipelines) << error;
  const auto graph = [](std::optional<std::uint32_t> load) {
    return [load](const RegistrySnapshot& r) {
      GraphBuilder b(r);
      const NodeRef src = b.add("g.source", {Value::u32(3)});
      const NodeRef field = load ? b.add("g.fit", {Value::u32(9), Value::u32(*load)}) : b.add("g.field", {Value::u32(9)});
      encode(b, b.add("g.tag", {}, {{Input::of(src)}, {Input::of(field)}}));
      return b.build();
    };
  };
  const Outcome plain = go(ex, run("fit.field", graph(std::nullopt)));
  const auto* want = picture(plain, "fit.field");
  const std::uint64_t ceiling_ns = hard_dispatch_ns(ex.device->deviceClass(), ex.device->facts());
  const std::uint64_t limit_ps = ceiling_ns ? ceiling_ns * 1000 : kFitOwnPs;
  const std::uint32_t most = std::uint32_t((limit_ps - placeholder_cost().fixed.value() / 1000) / kFitLoadPs);
  ASSERT_GT(most, 1u);
  for (const std::uint32_t load : {1u, most - 1, most, most + 1, ~0u})
    for (const std::uint32_t pick : {0u, 1u}) {
      const std::string name = "fit.load" + std::to_string(load) + ".pick" + std::to_string(pick);
      SCOPED_TRACE(name);
      const Outcome o = go(ex, run(name, graph(load), {}, pick));
      EXPECT_FALSE(o.refusal) << o.refused_kind;
      const bool on_gpu = load <= most && pick == 0;
      EXPECT_EQ(o.uses("g.fit.gpu"), on_gpu);
      EXPECT_EQ(o.uses("g.fit.cpu"), !on_gpu);
      const auto* got = picture(o, name);
      if (ex.kernels && want && got) EXPECT_EQ(differing(*want, *got), 0u) << "the members differ";
    }
}

void roots_arm(const Exec& ex) {
  const Outcomes o = go_all(ex, roots_runs());
  const std::vector<std::uint8_t>* first = nullptr;
  std::string first_name;
  for (const RootsVariant& v : kRootsVariants) {
    const std::string n = std::string("roots.") + v.name;
    const Outcome& r = at(o, n);
    EXPECT_EQ(r.chains, std::vector<std::string>{"g.fuse.F1"}) << v.name;
    EXPECT_EQ(r.find(RootKind::Ids) != nullptr, v.ids_warp || v.ids_shapes) << v.name;
    const std::vector<std::uint8_t>* b = picture(r, n);
    if (!b) continue;
    if (!first) {
      first = b;
      first_name = n;
    } else if (ex.kernels) {
      EXPECT_EQ(differing(*first, *b), 0u) << "the picture's bytes depend on the roots: " << n << " against " << first_name;
    }
  }
}

void entity_arm(const Exec& ex) {
  const Outcomes o = go_all(ex, entity_runs());
  const auto ids_ref = [](std::uint32_t x, std::uint32_t y) { return shapes_id(x, y, kShapesSeed, kCell); };
  const Outcome &blur = at(o, "entity.keep"), &warp = at(o, "entity.remap");
  const auto* src = ids_plane(blur, "entity.keep", "g.shapes");
  const auto* kept = ids_plane(blur, "entity.keep", "g.blur");
  const auto* src2 = ids_plane(warp, "entity.remap", "g.shapes");
  const auto* moved = ids_plane(warp, "entity.remap", "g.warp");
  const auto* pic = picture(warp, "entity.remap");
  (void)picture(blur, "entity.keep");
  if (!src || !kept || !src2 || !moved || !pic) return;
  if (!ex.kernels) return;
  std::uint64_t bad_src = 0, bad_remap = 0, bad_main = 0;
  for (std::uint32_t y = 0; y < kH; ++y)
    for (std::uint32_t x = 0; x < kW; ++x) {
      const std::size_t i = std::size_t(y) * kW + x;
      bad_src += words(*src)[i] != ids_ref(x, y);
      std::uint32_t sx = 0, sy = 0;
      const bool inside = warp_source(x, y, kWarp, kW, kH, sx, sy);
      bad_remap += words(*moved)[i] != (inside ? ids_ref(sx, sy) : 0u);
      const std::array<float, 4> want = inside ? shapes_texel(sx, sy, kShapesSeed, kCell) : std::array<float, 4>{};
      const std::array<float, 4> got = texel(*pic, x, y);
      for (int k = 0; k < 4; ++k) bad_main += !same_float(got[k], want[k]);
    }
  EXPECT_EQ(bad_src, 0u) << "g.shapes' ids against the CPU's";
  EXPECT_EQ(differing(*kept, *src), 0u) << "ids through the keep blur differ from its input's";
  EXPECT_EQ(differing(*src2, *src), 0u);
  EXPECT_EQ(bad_remap, 0u) << "ids through the remap warp differ from the CPU's nearest fetch through the inverse map";
  EXPECT_EQ(bad_main, 0u) << "the warp's picture differs from the CPU's nearest fetch";
}

void tuning_arm(const Exec& ex) {
  const Outcomes o = go_all(ex, tuning_runs());
  const Outcome& base = at(o, "tuning.default");
  EXPECT_EQ(base.chains, std::vector<std::string>{"g.fuse.F1"});
  const auto* bb = picture(base, "tuning.default");
  for (const auto& [field, v] : tuning_values()) {
    const std::string n = tuning_name(field, v);
    const Outcome& r = at(o, n);
    if (field == "slot_bytes_limit") {
      const std::uint64_t total = std::uint64_t(kW) * kH * 16;
      const std::size_t parts = v >= total ? 1 : std::size_t((total + v - 1) / v);
      EXPECT_EQ(r.count("g.tobytes#"), parts) << n << ": the product split";
      EXPECT_EQ(r.count("g.frombytes#"), parts) << n;
      // The band split: the encode's bands, or with target_memory 0 (the default where memory is not unified) the
      // copies out of its target.
      const std::size_t copies = r.count(".copy_out");
      EXPECT_EQ(copies ? copies : r.count("g.encode#"), parts) << n << ": the band split";
    }
    if (field == "dispatch_limit") {
      // g.source's tiles are rows of its groups, at its entry's own threads per group (kinds.h's `threads`).
      const Threads t = threads(palladion::graph::shaders::kinds(), "csSource");
      const std::uint64_t gx = (kW + t[0] - 1) / t[0], gy = (kH + t[1] - 1) / t[1],
                          rows = std::max<std::uint64_t>(1, v / gx);
      EXPECT_EQ(r.count("g.source#"), std::size_t((gy + rows - 1) / rows)) << n << ": the dispatch split";
    }
    if (field == "lists_per_frame") EXPECT_EQ(r.lists, std::uint32_t(v)) << n << ": the cut into lists";
    if (field == "unfused") EXPECT_EQ(r.chains.empty(), v != 0) << n;
    const auto* rb = picture(r, n);
    if (ex.kernels && bb && rb)
      EXPECT_EQ(differing(*bb, *rb), 0u)
          << n << ": bytes differ from the default's; first: "
          << first_difference(
                 *bb, "default", *rb, n.c_str(),
                 [](std::uint32_t x, std::uint32_t y) { return source_texel(x, y, 11); },
                 [](std::uint32_t x, std::uint32_t y) {
                   static const Chain tuned{"tuning", {"g.mad.h16", "g.over.f32"}, "", ""};
                   const std::array<std::array<float, 8>, 2> p{link_params("g.mad.h16", 51), link_params("g.over.f32", 52)};
                   return chain_texel(tuned, p, x, y, 11);
                 });
  }
}

std::string hardware_rounding_record(const Exec& ex) {
  std::string report;
  for (const char* form : {"8-bit", "binary16"}) {
    // binary16's hardware path is the device's own cast (hwround.slang), which roundHalf no longer is: recorded on every
    // class, the variant that rounding by the device would have given.
    std::uint64_t differ = 0, texels = 0, overflow = 0;
    std::string first;
    for (const Chain& ch : chains()) {
      const std::string& kind = std::string(form) == "8-bit" ? ch.hw8 : ch.hw16;
      if (kind.empty()) continue;
      for (std::uint32_t seed : {1u, 2u, 3u}) {
        const std::string n = "hardware." + kind + ".seed" + std::to_string(seed);
        const Outcome u = go(ex, run(n + ".unfused", chain_graph(ch, seed), {{"unfused", 1}}));
        const Outcome h = go(ex, run(n + ".hardware", whole_chain_graph(ch, kind, seed)));
        EXPECT_TRUE(h.uses(kind)) << n;
        const auto *ubp = picture(u, n + ".unfused"), *hbp = picture(h, n + ".hardware");
        if (!ex.kernels || !ubp || !hbp) continue;
        const std::vector<std::uint8_t>&ub = *ubp, &hb = *hbp;
        for (std::uint32_t i = 0; i < kW * kH; ++i) {
          ++texels;
          if (std::memcmp(ub.data() + i * 16, hb.data() + i * 16, 16) == 0) continue;
          // A texel at or over the clamp (65504) is an overflow, never read as a rounding disagreement: counted apart.
          bool over = false;
          for (int k = 0; k < 4; ++k)
            over |= !(std::fabs(floats(ub)[i * 4 + k]) < 65504.0f) || !(std::fabs(floats(hb)[i * 4 + k]) < 65504.0f);
          if (over) {
            ++overflow;
            continue;
          }
          ++differ;
          if (!first.empty()) continue;
          const std::uint32_t x = i % kW, y = i / kW;
          const std::array<float, 4> in = source_texel(x, y, seed);
          char line[512];
          const std::uint32_t* uw = words(ub) + i * 4;
          const std::uint32_t* hw = words(hb) + i * 4;
          std::snprintf(line, sizeof line,
                        "%s seed %u texel (%u, %u): input (%.9g, %.9g, %.9g, %.9g); unfused %08x %08x %08x %08x, "
                        "hardware %08x %08x %08x %08x",
                        kind.c_str(), seed, x, y, in[0], in[1], in[2], in[3], uw[0], uw[1], uw[2], uw[3], hw[0], hw[1],
                        hw[2], hw[3]);
          first = line;
        }
      }
    }
    if (!ex.kernels) continue;
    char line[768];
    if (!differ)
      std::snprintf(line, sizeof line,
                    "graph-check hardware rounding, %s: equal (%llu texels over its chains and 3 seeds; %llu at or over "
                    "65504, counted apart)",
                    form, (unsigned long long)texels, (unsigned long long)overflow);
    else
      std::snprintf(line, sizeof line,
                    "graph-check hardware rounding, %s: %llu of %llu texels differ from the unfused chain (%llu at or over "
                    "65504, counted apart); first: %s",
                    form, (unsigned long long)differ, (unsigned long long)texels, (unsigned long long)overflow,
                    first.c_str());
    std::printf("%s (recorded, failing nothing)\n", line);
    report += std::string(line) + "\n";
  }
  return report;
}

std::vector<Run> acceptance_runs() {
  std::vector<Run> out;
  for (std::vector<Run> (*arm)() :
       {fusion_runs, insertion_runs, identity_runs, roots_runs, entity_runs, tuning_runs, pointwise_runs}) {
    std::vector<Run> r = arm();
    out.insert(out.end(), std::make_move_iterator(r.begin()), std::make_move_iterator(r.end()));
  }
  return out;
}

std::vector<Run> coverage_runs() {
  std::vector<Run> out;
  for (const Chain& ch : chains())
    for (const std::string* kind : {&ch.hw8, &ch.hw16})
      if (!kind->empty()) out.push_back(run("coverage." + *kind, whole_chain_graph(ch, *kind, 1)));
  return out;
}

std::map<std::string, bool> pointwise_against_model(const Exec& ex, const std::string& executor, bool required) {
  std::map<std::string, bool> equal;
  const Outcomes o = go_all(ex, pointwise_runs());
  for (const Chain& alone : pointwise_alone()) {
    const std::string n = "coverage." + alone.links[0];
    equal[n] = false;
    const Outcome& r = at(o, n);
    if (!required) {
      const auto* b = r.error.empty() ? r.find(RootKind::Output) : nullptr;
      if (!b || !ex.kernels || b->size() != kPictureBytes) continue;
      const std::vector<std::array<float, 8>> p = chain_params(alone, 1);
      bool eq = true;
      for (std::uint32_t y = 0; eq && y < kH; ++y)
        for (std::uint32_t x = 0; eq && x < kW; ++x) {
          const std::array<float, 4> g = texel(*b, x, y), w = chain_texel(alone, p, x, y, 1);
          eq = std::memcmp(g.data(), w.data(), 16) == 0;
        }
      equal[n] = eq;
      continue;
    }
    EXPECT_EQ(r.error, "") << executor << ", " << n << ": the run did not complete";
    EXPECT_NE(std::find(r.kinds.begin(), r.kinds.end(), alone.links[0]), r.kinds.end())
        << executor << ", " << n << ": " << alone.links[0] << " was not dispatched";
    const auto* b = picture(r, n);
    EXPECT_TRUE(b) << executor << ", " << n << ": no picture captured";
    if (!b || !ex.kernels) continue;
    const std::vector<std::array<float, 8>> p = chain_params(alone, 1);
    std::uint64_t d = 0;
    std::string first;
    for (std::uint32_t y = 0; y < kH; ++y)
      for (std::uint32_t x = 0; x < kW; ++x) {
        const std::array<float, 4> g = texel(*b, x, y), w = chain_texel(alone, p, x, y, 1);
        for (int c = 0; c < 4; ++c) {
          if (std::bit_cast<std::uint32_t>(g[c]) == std::bit_cast<std::uint32_t>(w[c])) continue;
          if (!d++) {
            char m[160];
            std::snprintf(m, sizeof m, "texel (%u, %u) component %d: device %08x, model %08x", x, y, c,
                          std::bit_cast<std::uint32_t>(g[c]), std::bit_cast<std::uint32_t>(w[c]));
            first = m;
          }
        }
      }
    EXPECT_EQ(d, 0u) << executor << ", " << n << ": " << d << " words differ from the CPU model; first: " << first;
    equal[n] = d == 0;
    std::printf("graph-check pointwise %s alone on %s: %s (%llu of %u words differ)\n", alone.links[0].c_str(),
                executor.c_str(), d ? ("DIFFERS from the CPU model; first: " + first).c_str() : "equal to the CPU model",
                (unsigned long long)d, kW * kH * 4);
  }
  return equal;
}

Exec lifetime_exec(const Exec& base, std::string* error) {
  Registry reg(*(base.registry ? base.registry : world()));
  register_lifetime(reg);
  Exec ex = base;
  ex.registry = reg.freeze();
  ex.pipelines = Pipelines::warm(*ex.registry, *base.device, base.pipelines.get(), error);
  return ex;
}

Run lifetime_run(bool false_declaration) {
  const std::string kind = false_declaration ? "g.lifetime.false" : "g.lifetime";
  return run("lifetime." + kind, [kind](const RegistrySnapshot& r) {
    GraphBuilder b(r);
    const NodeRef src = b.add("g.source", {Value::u32(23)});
    const NodeRef a = b.add(kind, {}, {{Input::of(src)}});
    encode(b, b.add(kind, {}, {{Input::of(a)}}));
    return b.build();
  });
}

void lifetime_captures(const Exec& base, std::vector<std::vector<std::uint8_t>>* captures) {
  std::string error;
  const Exec ex = lifetime_exec(base, &error);
  ASSERT_TRUE(ex.pipelines) << error;
  const Run r = lifetime_run(false);
  const Outcome o = go(ex, r);
  if (!picture(o, r.name)) return;
  for (const Capture& c : o.captures) captures->push_back(c.bytes);
}

void cut_write_arm(const Exec& base) {
  std::string error;
  Exec ex = lifetime_exec(base, &error);
  ASSERT_TRUE(ex.pipelines) << error;
  const Run r = run("cutwrite.g.cutstage",
                    [](const RegistrySnapshot& reg) {
                      GraphBuilder b(reg);
                      const NodeRef src = b.add("g.source", {Value::u32(29)});
                      const NodeRef a = b.add("g.cutstage", {}, {{Input::of(src)}});
                      encode(b, b.add("g.cutstage", {}, {{Input::of(a)}}));
                      return b.build();
                    },
                    {{"dispatch_ns", 25'000}});
  std::vector<std::uint8_t> separate;
  std::uint32_t separate_slots = 0;
  for (const auto& [reuse, fill] : {std::pair{false, 0u}, std::pair{true, 1u}, std::pair{true, 2u}}) {
    const std::string where = r.name + (reuse ? ", reuse on, fill " + std::to_string(fill) : ", reuse off");
    ex.reuse_scratch = reuse;
    ex.lifetime_fill = fill;
    const Outcome o = go(ex, r);
    if (!o.error.empty()) return;
    EXPECT_GE(o.count(".stage<"), 8u) << where << ": each stage cut into chunks";
    if (!reuse) separate_slots = o.own_byte_slots;
    EXPECT_EQ(o.own_byte_slots + (reuse ? 1u : 0u), separate_slots) << where << ": the staging slots shared";
    EXPECT_EQ(o.fills(".staging"), fill ? 2u : 0u) << where;
    const std::vector<std::uint8_t>* got = picture(o, where);
    if (!got) return;
    if (!reuse) {
      separate = *got;
      continue;
    }
    ASSERT_EQ(got->size(), separate.size()) << where;
    const auto at = std::mismatch(got->begin(), got->end(), separate.begin()).first;
    EXPECT_TRUE(at == got->end()) << where << ": differs from reuse off's bytes at byte " << (at - got->begin());
  }
}

void uneven_arm(const Exec& base) {
  std::string error;
  Exec ex = lifetime_exec(base, &error);
  ASSERT_TRUE(ex.pipelines) << error;
  std::vector<std::uint8_t> whole;
  struct Case {
    std::uint64_t dispatch_ns;
    bool reuse;
    std::uint32_t fill;
  };
  for (const Case& c : {Case{25'000'000, false, 0}, {25'000, false, 0}, {25'000, true, 1}, {25'000, true, 2}}) {
    const bool cut = c.dispatch_ns == 25'000;
    Run r = run("uneven." + std::to_string(c.dispatch_ns) + (c.reuse ? ".reuse" + std::to_string(c.fill) : ""),
                [](const RegistrySnapshot& reg) {
                  GraphBuilder b(reg);
                  const NodeRef src = b.add("g.source", {Value::u32(37)});
                  const NodeRef a = b.add("g.cutstage.uneven", {}, {{Input::of(src)}});
                  encode(b, b.add("g.cutstage.uneven", {}, {{Input::of(a)}}));
                  return b.build();
                },
                {{"dispatch_ns", c.dispatch_ns}});
    std::map<std::uint32_t, std::vector<Chunk>> chunks;  // by work, in the order they ran
    r.waited = [&](const gpu::Device&, const Instance& in, std::uint32_t unit, const gpu::Recording&) {
      for (const PassSite& s : in.units[unit].passes)
        if (s.kind == PassSite::Kind::Work && in.works[s.work].implementation == "g.cutstage.uneven" && s.tmpl == 0)
          chunks[s.work].push_back(s.chunk);
    };
    ex.reuse_scratch = c.reuse, ex.lifetime_fill = c.fill;
    const Outcome o = go(ex, r);
    EXPECT_EQ(chunks.size(), 2u) << r.name;
    for (const auto& [work, of] : chunks) {
      std::uint64_t next = 0, shortest = UINT64_MAX, longest = 0;
      for (const Chunk& x : of) {
        EXPECT_EQ(x.begin, next) << r.name;
        next = x.end, shortest = std::min(shortest, x.end - x.begin), longest = std::max(longest, x.end - x.begin);
      }
      EXPECT_EQ(next, std::uint64_t(r.width) * r.height) << r.name;
      if (cut) EXPECT_GE(of.size(), 8u) << r.name;
      else EXPECT_EQ(of.size(), 1u) << r.name;
      if (cut) EXPECT_GT(longest, 8 * shortest) << r.name << ": chunks of one length";
    }
    EXPECT_EQ(o.fills(".staging"), c.fill ? 2u : 0u) << r.name;
    const std::vector<std::uint8_t>* got = picture(o, r.name);
    if (!got) return;
    if (!cut) whole = *got;
    EXPECT_TRUE(*got == whole) << r.name << ": other bytes than the uncut pass's";
    if (ex.kernels)
      EXPECT_EQ(picture_differs(*got, [](std::uint32_t x, std::uint32_t y) { return source_texel(x, y, 37); }), 0u) << r.name;
  }
}

void defined_arm(const Exec& base) {
  std::string error;
  Exec ex = lifetime_exec(base, &error);
  ASSERT_TRUE(ex.pipelines) << error;
  const auto bytes = [&](const std::string& reader, bool reuse, std::uint32_t fill) -> std::vector<std::uint8_t> {
    ex.reuse_scratch = reuse;
    ex.lifetime_fill = fill;
    const Run r = run("defined." + reader, [reader](const RegistrySnapshot& reg) {
      GraphBuilder b(reg);
      NodeRef at = b.add("g.source", {Value::u32(31)});
      for (const std::uint32_t seed : {1u, 2u}) {
        const NodeRef ink = b.add("g.ink", {Value::u32(seed)});
        at = b.add(reader, {}, {{Input::of(at)}, {Input::of(ink)}});
      }
      encode(b, at);
      return b.build();
    });
    const Outcome o = go(ex, r);
    EXPECT_EQ(o.fills(".g.tiles.pixels"), fill ? 2u : 0u) << r.name << ": the pixels of each ink";
    EXPECT_EQ(o.fills(".g.tiles.tiles"), 0u) << r.name << ": and not the tiles that define them";
    const std::vector<std::uint8_t>* p = picture(o, r.name);
    return p ? *p : std::vector<std::uint8_t>{};
  };
  for (const auto& [reuse, fill] :
       {std::pair{false, 0u}, std::pair{true, 0u}, std::pair{false, 1u}, std::pair{true, 1u}, std::pair{true, 2u}}) {
    const std::vector<std::uint8_t> got = bytes("g.inked", reuse, fill);
    if (got.empty() || !ex.kernels) continue;
    EXPECT_EQ(picture_differs(got,
                              [](std::uint32_t x, std::uint32_t y) {
                                std::array<float, 4> v = source_texel(x, y, 31);
                                for (const std::uint32_t seed : {1u, 2u}) {
                                  const std::array<float, 4> ink = ink_texel(x, y, kW, seed);
                                  for (int c = 0; c < 4; ++c) v[c] += ink[c];
                                }
                                return v;
                              }),
              0u)
        << "reuse " << reuse << ", fill " << fill;
  }
  const std::vector<std::uint8_t> one = bytes("g.inked.false", true, 1), two = bytes("g.inked.false", true, 2);
  if (ex.kernels)
    EXPECT_NE(one, two) << "a reader that uses the pixels of an empty tile gives the same bytes under two fills";
}

void table_arm(const Exec& base) {
  std::string error;
  Exec ex = lifetime_exec(base, &error);
  ASSERT_TRUE(ex.pipelines) << error;
  constexpr std::uint32_t kPictures = 14;
  const auto bytes = [&](const std::string& kind, std::uint32_t fill) -> std::vector<std::uint8_t> {
    ex.lifetime_fill = fill;
    const Run r = run("table." + kind,
                      [kind](const RegistrySnapshot& reg) {
                        GraphBuilder b(reg);
                        std::vector<Input> list;
                        for (std::uint32_t k = 0; k < kPictures; ++k)
                          list.push_back(Input::of(b.add("g.source", {Value::u32(41 + k)})));
                        encode(b, b.add(kind, {}, {list}));
                        return b.build();
                      },
                      {{"dispatch_ns", 25'000}, {"lists_per_frame", 3}});
    const Outcome o = go(ex, r);
    EXPECT_GE(o.count(".sum<"), 4u) << r.name << ": the sum cut into chunks";
    const std::vector<std::uint8_t>* p = picture(o, r.name);
    return p ? *p : std::vector<std::uint8_t>{};
  };
  for (const std::uint32_t fill : {0u, 1u, 2u}) {
    const std::vector<std::uint8_t> got = bytes("g.sum", fill);
    if (got.empty() || !ex.kernels) continue;
    EXPECT_EQ(picture_differs(got,
                              [](std::uint32_t x, std::uint32_t y) {
                                std::array<float, 4> v{};
                                for (std::uint32_t k = 0; k < kPictures; ++k) {
                                  const std::array<float, 4> s = source_texel(x, y, 41 + k);
                                  for (int c = 0; c < 4; ++c) v[c] += s[c];
                                }
                                return v;
                              }),
              0u)
        << "fill " << fill;
  }
  const std::vector<std::uint8_t> one = bytes("g.sum.false", 1), two = bytes("g.sum.false", 2);
  if (ex.kernels) EXPECT_NE(one, two) << "a callback that leaves part of its row unwritten gives the same bytes under two fills";
}

void only_arm(const Exec& base) {
  std::string error;
  Exec ex = runs_exec(base, &error);
  ASSERT_TRUE(ex.pipelines) << error;
  const auto frame = [](std::string name, std::vector<std::string> only) {
    Run r = run("only." + std::move(name), [](const RegistrySnapshot& reg) {
      GraphBuilder b(reg);
      NodeRef at = b.add("g.source", {Value::u32(71)});
      std::uint32_t seed = 72;
      for (const std::string op : {"mad", "over", "mad", "lerp"}) {
        const std::string kind = "g." + op + ".h16", shared = op == "mad" ? ".shared" : "";
        at = b.add("g.run." + op + ".h16" + shared, floats8(link_params(kind, seed++)), {{Input::of(at)}});
      }
      encode(b, at);
      return b.build();
    });
    r.only = std::move(only);
    return r;
  };
  for (const std::uint32_t fill : {0u, 1u}) {
    SCOPED_TRACE("fill " + std::to_string(fill));
    ex.lifetime_fill = fill;
    ex.store = nullptr;
    const Outcome own = go(ex, frame("the frame's own", {}));
    LocalResolver store(*ex.device, ex.device->derivedBudget());
    store.own_unit = [](const ProductRequest&) { return false; };
    ex.store = &store;
    const Outcome pack = go(ex, frame("the pack", {"g.run.mad.h16.shared"}));
    EXPECT_EQ(pack.units, 1u);
    EXPECT_TRUE(pack.captures.empty());
    EXPECT_EQ(pack.count("g.encode"), 0u);
    EXPECT_EQ(pack.count("g.run.mad.h16.shared"), 2u);
    const Outcome reads = go(ex, frame("the frame that reads it", {}));
    EXPECT_EQ(reads.count("g.run.") - reads.fills("g.run."), 1u) << "all but the last is in the store";
    const std::vector<std::uint8_t>*a = picture(own, "its own"), *b = picture(reads, "read");
    if (a && b && ex.kernels) EXPECT_TRUE(*a == *b) << "what the pack made differs from what the frame makes";
  }
}

void absent_arm(const Exec& base) {
  std::string error;
  Exec ex = lifetime_exec(base, &error);
  ASSERT_TRUE(ex.pipelines) << error;
  const auto outcome = [&](const std::string& between, bool reuse, std::uint32_t fill) {
    ex.reuse_scratch = reuse;
    ex.lifetime_fill = fill;
    return go(ex, run("absent." + between, [between](const RegistrySnapshot& reg) {
      GraphBuilder b(reg);
      NodeRef at = b.add("g.source", {Value::u32(61)});
      at = b.add("g.pane", {Value::u32(1), Value::u32(1)}, {{Input::of(at)}});
      at = b.add(between, {Value::u32(2), Value::u32(0)}, {{Input::of(at)}});
      at = b.add("g.pane", {Value::u32(3), Value::u32(1)}, {{Input::of(at)}});
      encode(b, at);
      return b.build();
    }));
  };
  for (const auto& [reuse, fill] :
       {std::pair{false, 0u}, std::pair{true, 0u}, std::pair{false, 1u}, std::pair{true, 1u}, std::pair{true, 2u}}) {
    const std::string where = std::string("absent, reuse ") + (reuse ? "on" : "off") + ", fill " + std::to_string(fill);
    const Outcome has = outcome("g.pane", reuse, fill), never = outcome("g.pane.never", reuse, fill);
    EXPECT_EQ(has.count(".make"), 2u) << where << ": a pass for each pane there is";
    EXPECT_EQ(has.passes.size(), never.passes.size()) << where;
    EXPECT_EQ(has.segments, never.segments) << where;
    EXPECT_EQ(has.own_byte_slots, never.own_byte_slots) << where;
    EXPECT_EQ(has.fills(".glass"), reuse && fill ? 2u : 0u) << where << ": the panes' slots are one";
    const std::vector<std::uint8_t>*a = picture(has, where), *b = picture(never, where);
    if (!a || !b || !ex.kernels) continue;
    EXPECT_TRUE(*a == *b) << where << ": the frame without the pane differs from the member that has none";
    EXPECT_EQ(picture_differs(*a,
                              [](std::uint32_t x, std::uint32_t y) {
                                std::array<float, 4> v = source_texel(x, y, 61);
                                for (const std::uint32_t seed : {1u, 3u}) {
                                  const std::array<float, 4> pane = pane_texel(x, y, kW, seed);
                                  for (int c = 0; c < 4; ++c) v[c] += pane[c];
                                }
                                return v;
                              }),
              0u)
        << where;
  }
}

void holds_arm(const Exec& base, bool fills) {
  std::string error;
  Exec ex = lifetime_exec(base, &error);
  ASSERT_TRUE(ex.pipelines) << error;
  const auto outcome = [&](const std::string& kind, bool reuse, std::uint32_t fill) {
    ex.reuse_scratch = reuse;
    ex.lifetime_fill = fill;
    return go(ex, run("holds." + kind, [kind](const RegistrySnapshot& reg) {
      GraphBuilder b(reg);
      std::vector<std::vector<Input>> in{{Input::of(b.add("g.source", {Value::u32(81)}))}};
      if (kind.starts_with("g.led.input")) in.push_back({Input::of(b.add("g.colours", {Value::u32(7)}))});
      encode(b, b.add(kind, {Value::u32(7)}, std::move(in)));
      return b.build();
    }));
  };
  const auto wrong = [&](const std::vector<std::uint8_t>& got) {
    return picture_differs(got, [](std::uint32_t x, std::uint32_t y) {
      std::array<float, 4> v = source_texel(x, y, 81);
      for (const std::uint32_t seed : {7u, 8u}) {
        const std::array<float, 4> colour = colour_texel(x, y, kW, seed);
        for (int c = 0; c < 4; ++c) v[c] += colour[c];
      }
      return v;
    });
  };
  for (const std::string kind : {"g.led", "g.led.input"}) {
    for (const auto& [reuse, fill] : {std::pair{false, 0u}, std::pair{true, 0u}, std::pair{false, 1u}, std::pair{true, 1u}, std::pair{true, 2u}}) {
      const std::string where = kind + ", reuse " + (reuse ? "on" : "off") + ", fill " + std::to_string(fill);
      const Outcome o = outcome(kind, reuse, fill);
      const std::vector<std::uint8_t>* p = picture(o, where);
      if (p && ex.kernels) EXPECT_EQ(wrong(*p), 0u) << where;
    }
    // Reuse gives the memory of own scratch to the second list, which "follow" then finds twice.
    const Outcome says = outcome(kind, true, 1), silent = outcome(kind + ".false", true, 1);
    if (kind == "g.led") EXPECT_EQ(says.own_byte_slots, silent.own_byte_slots + 1);
    const std::vector<std::uint8_t>* p = picture(silent, kind + ".false");
    if (p && ex.kernels && (fills || kind == "g.led")) EXPECT_NE(wrong(*p), 0u) << "a table that doesn't say what it holds gives the same picture";
  }
}

std::vector<std::vector<std::uint8_t>> job_captures(const Exec& ex) {
  std::vector<std::vector<std::uint8_t>> out;
  for (const Run& r : acceptance_runs()) {
    const Outcome o = go(ex, r);
    if (!picture(o, r.name)) continue;
    for (const Capture& c : o.captures) out.push_back(c.bytes);
  }
  shutter_arm(ex, &out);
  runs_captures(ex, &out);
  lifetime_captures(ex, &out);
  return out;
}

}  // namespace palladion::graph::check
