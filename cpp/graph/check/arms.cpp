#include "arms.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>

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

const std::vector<std::uint8_t>& output(const Outcome& o) {
  static const std::vector<std::uint8_t> none;
  const std::vector<std::uint8_t>* b = o.find(RootKind::Output);
  return b ? *b : none;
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

/// A fusion chain over g.source; for the control, its last link's multiply operand moved one unit in the last place
/// (exact.h's ulp_moved), so the registered fused form runs on an input that differs by construction.
Builder chain_graph(const Chain& ch, std::uint32_t seed, bool control = false) {
  return [ch, seed, control](const RegistrySnapshot& r) {
    GraphBuilder b(r);
    NodeRef last = b.add("g.source", {Value::u32(seed)});
    for (std::size_t l = 0; l < ch.links.size(); ++l) {
      std::array<float, 8> p = link_params(ch.links[l], seed * 16 + std::uint32_t(l));
      if (control && l + 1 == ch.links.size()) p = ulp_moved(ch.links[l], p);
      last = b.add(ch.links[l], floats8(p), {{Input::of(last)}});
    }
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
    encode(b, over);
    if (ids_warp) b.root(RootKind::Ids, warp);
    if (cache) b.root(RootKind::CacheWrite, over);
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

}  // namespace

// ---- The arms ------------------------------------------------------------------------------------------------------

void fusion_arm(const Exec& ex) {
  // The source's integers against the CPU's.
  const Outcome src = go(ex, run("fusion.source", source_graph(1)));
  if (ex.kernels)
    EXPECT_EQ(picture_differs(output(src), [](std::uint32_t x, std::uint32_t y) { return source_texel(x, y, 1); }), 0u);
  // The control: the fused form on the chain whose last multiply operand is one unit in the last place off. It differs
  // from the unfused chain by construction, not by a driver's choice (exact.h; the CPU test shows it on every chain and
  // seed), so it is required to differ on every executor: the arm can see a one-unit difference in what it guards.
  for (const Chain& ch : chains()) {
    std::uint64_t control_chain = 0, predicted = 0, words = 0;
    for (std::uint32_t seed : {1u, 2u, 3u}) {
      const std::string n = "fusion." + ch.fused + ".seed" + std::to_string(seed);
      const Outcome u = go(ex, run(n + ".unfused", chain_graph(ch, seed), {{"unfused", 1}}));
      const Outcome f = go(ex, run(n + ".fused", chain_graph(ch, seed)));
      const Outcome c = go(ex, run(n + ".control", chain_graph(ch, seed, true)));
      EXPECT_TRUE(u.chains.empty()) << n;
      EXPECT_EQ(f.chains, std::vector<std::string>{ch.fused}) << n << ": the fused form was not taken";
      EXPECT_TRUE(f.uses(ch.fused)) << n;
      EXPECT_EQ(c.chains, std::vector<std::string>{ch.fused}) << n << ": the control did not take the fused form";
      EXPECT_EQ(u.count(".op"), ch.links.size()) << n << ": the unfused chain runs one pass per link";
      if (!ex.kernels) continue;
      const std::uint64_t d = differing(output(u), output(f));
      EXPECT_EQ(d, 0u) << n << ": fused differs from unfused in " << d << " words; first: "
                       << first_difference(
                              output(u), "unfused", output(f), "fused",
                              [&](std::uint32_t x, std::uint32_t y) { return source_texel(x, y, seed); },
                              [&](std::uint32_t x, std::uint32_t y) {
                                return chain_texel(ch, chain_params(ch, seed), x, y, seed);
                              });
      control_chain += differing(output(u), output(c));
      predicted += control_differs(ch, seed, kW, kH);
      words += output(u).size() / 4;
    }
    if (!ex.kernels) continue;
    std::printf("graph-check fusion %s: fused equals unfused on 3 seeds; the control (the last multiply operand one ulp "
                "off) differs in %llu of %llu words, the CPU's chain in %llu (required to differ)\n", ch.fused.c_str(),
                (unsigned long long)control_chain, (unsigned long long)words, (unsigned long long)predicted);
    EXPECT_GT(control_chain, 0u) << ch.fused << ": the fusion control did not differ from the unfused chain: the arm "
                                                "cannot see a one-unit difference on this executor";
  }
}

void insertion_arm(const Exec& ex) {
  // Stage 1: a data texel into a graph whose g.tag read no field.
  const Outcome t0 = go(ex, run("insertion.texel.without", tag_graph(false, false)));
  const Outcome t1 = go(ex, run("insertion.texel.with", tag_graph(false, true)));
  EXPECT_TRUE(t1.uses("g.pkg.texel"));
  EXPECT_EQ(t1.no_address, 1u) << "the data texel is one kPassNoAddress pass";
  if (ex.kernels) {
    EXPECT_EQ(picture_differs(output(t0), [](std::uint32_t x, std::uint32_t y) { return source_texel(x, y, 3); }), 0u);
    EXPECT_EQ(picture_differs(output(t1),
                              [](std::uint32_t x, std::uint32_t y) {
                                std::array<float, 4> s = source_texel(x, y, 3);
                                s[3] = float(hash_texel(x, y, kW, 77, 0xFFFFFF, 0));
                                return s;
                              }),
              0u);
  }
  // Stage 6, pointwise: the frame effect, separate (unfused) and specialised (the fused form over the encode).
  const Outcome e0 = go(ex, run("insertion.effect.without", source_graph(3)));
  const Outcome sep = go(ex, run("insertion.effect.separate", effect_graph(), {{"unfused", 1}}));
  const Outcome spec = go(ex, run("insertion.effect.specialised", effect_graph()));
  EXPECT_TRUE(sep.chains.empty());
  EXPECT_EQ(sep.no_address, 1u);
  EXPECT_EQ(spec.chains, std::vector<std::string>{"g.fuse.effect_encode"});
  EXPECT_EQ(spec.no_address, 0u) << "the specialised form is the engine's pass";
  if (ex.kernels) {
    EXPECT_EQ(differing(output(sep), output(spec)), 0u)
        << "separate and specialised differ; first: "
        << first_difference(
               output(sep), "separate", output(spec), "specialised",
               [](std::uint32_t x, std::uint32_t y) { return source_texel(x, y, 3); },
               [](std::uint32_t x, std::uint32_t y) { return effect_texel(x, y); });
    EXPECT_GT(differing(output(sep), output(e0)), 0u) << "the effect changed nothing";
  }
  // Stage 6, with reach: the frame filter, a max over its radius, against the CPU's over the graph without it.
  constexpr std::uint32_t radius = 2;
  const Outcome f1 = go(ex, run("insertion.filter.with", filter_graph(radius)));
  EXPECT_EQ(f1.no_address, 1u);
  if (ex.kernels) {
    const std::vector<std::uint8_t>& base = output(e0);
    EXPECT_EQ(picture_differs(output(f1),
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
  const Outcome gpu_pick = go(ex, run("identity.pick0", tag_graph(true, false), {}, 0));
  const Outcome cpu_pick = go(ex, run("identity.pick1", tag_graph(true, false), {}, 1));
  EXPECT_TRUE(gpu_pick.uses("g.field.gpu"));
  EXPECT_TRUE(cpu_pick.uses("g.field.cpu"));
  if (!ex.kernels) return;
  EXPECT_EQ(differing(output(gpu_pick), output(cpu_pick)), 0u) << "the identity group's members differ";
  EXPECT_EQ(picture_differs(output(gpu_pick),
                            [](std::uint32_t x, std::uint32_t y) {
                              std::array<float, 4> s = source_texel(x, y, 3);
                              s[3] = float(field_value(x, y, 9));
                              return s;
                            }),
            0u);
}

void roots_arm(const Exec& ex) {
  struct V {
    const char* name;
    bool ids_warp, cache, ids_shapes;
  };
  const V vs[] = {{"output", false, false, false}, {"ids", true, false, false}, {"cache", false, true, false},
                  {"ids+cache", true, true, false}, {"ids-at-source", false, false, true}};
  std::vector<std::uint8_t> first;
  for (const V& v : vs) {
    const Outcome o = go(ex, run(std::string("roots.") + v.name, roots_graph(v.ids_warp, v.cache, v.ids_shapes)));
    EXPECT_EQ(o.chains, std::vector<std::string>{"g.fuse.F1"}) << v.name;
    EXPECT_EQ(o.find(RootKind::Ids) != nullptr, v.ids_warp || v.ids_shapes) << v.name;
    if (!ex.kernels) continue;
    if (first.empty()) first = output(o);
    else EXPECT_EQ(differing(first, output(o)), 0u) << "the picture's bytes depend on the roots: " << v.name;
  }
}

void entity_arm(const Exec& ex) {
  const auto ids_ref = [](std::uint32_t x, std::uint32_t y) { return shapes_id(x, y, kShapesSeed, kCell); };
  const Outcome blur = go(ex, run("entity.keep", entity_graph("g.blur")));
  const Outcome warp = go(ex, run("entity.remap", entity_graph("g.warp")));
  const std::vector<std::uint8_t>* src = blur.find(RootKind::Ids, "g.shapes");
  const std::vector<std::uint8_t>* kept = blur.find(RootKind::Ids, "g.blur");
  const std::vector<std::uint8_t>* src2 = warp.find(RootKind::Ids, "g.shapes");
  const std::vector<std::uint8_t>* moved = warp.find(RootKind::Ids, "g.warp");
  ASSERT_TRUE(src && kept && src2 && moved) << "an ids root was not read back";
  ASSERT_EQ(kept->size(), std::size_t(kW) * kH * 4);
  if (!ex.kernels) return;
  std::uint64_t bad_src = 0, bad_remap = 0, bad_main = 0;
  const std::vector<std::uint8_t>& pic = output(warp);
  for (std::uint32_t y = 0; y < kH; ++y)
    for (std::uint32_t x = 0; x < kW; ++x) {
      const std::size_t i = std::size_t(y) * kW + x;
      bad_src += words(*src)[i] != ids_ref(x, y);
      std::uint32_t sx = 0, sy = 0;
      const bool inside = warp_source(x, y, kWarp, kW, kH, sx, sy);
      bad_remap += words(*moved)[i] != (inside ? ids_ref(sx, sy) : 0u);
      const std::array<float, 4> want = inside ? shapes_texel(sx, sy, kShapesSeed, kCell) : std::array<float, 4>{};
      const std::array<float, 4> got = texel(pic, x, y);
      for (int k = 0; k < 4; ++k) bad_main += !same_float(got[k], want[k]);
    }
  EXPECT_EQ(bad_src, 0u) << "g.shapes' ids against the CPU's";
  EXPECT_EQ(differing(*kept, *src), 0u) << "ids through the keep blur differ from its input's";
  EXPECT_EQ(differing(*src2, *src), 0u);
  EXPECT_EQ(bad_remap, 0u) << "ids through the remap warp differ from the CPU's nearest fetch through the inverse map";
  EXPECT_EQ(bad_main, 0u) << "the warp's picture differs from the CPU's nearest fetch";
}

void tuning_arm(const Exec& ex) {
  const Outcome base = go(ex, run("tuning.default", tuning_graph()));
  EXPECT_EQ(base.chains, std::vector<std::string>{"g.fuse.F1"});
  const std::shared_ptr<const RegistrySnapshot> r = world();
  for (const TuningField* field : r->tuning_fields()) {
    // The registered sweep, and for the splits explicit sizes that cut this graph whatever the device's default (the
    // default dispatch_limit is 0xFFFFFFFF on Metal, and the sweep's largest sizes cut nothing at 128x128).
    std::vector<std::uint64_t> values = field->sweep;
    if (field->name == "slot_bytes_limit") values.insert(values.end(), {16384, 131072});
    if (field->name == "dispatch_limit") values.insert(values.end(), {16, 32});
    for (std::uint64_t v : values) {
      const std::string n = "tuning." + field->name + "=" + std::to_string(v);
      const Outcome o = go(ex, run(n, tuning_graph(), {{field->name, v}}));
      if (field->name == "slot_bytes_limit") {
        const std::uint64_t total = std::uint64_t(kW) * kH * 16;
        const std::size_t parts = v >= total ? 1 : std::size_t((total + v - 1) / v);
        EXPECT_EQ(o.count("g.tobytes#"), parts) << n << ": the product split";
        EXPECT_EQ(o.count("g.frombytes#"), parts) << n;
        // The band split: the encode's bands, or with target_memory 0 (the default where memory is not unified) the
        // copies out of its target.
        const std::size_t copies = o.count(".copy_out");
        EXPECT_EQ(copies ? copies : o.count("g.encode#"), parts) << n << ": the band split";
      }
      if (field->name == "dispatch_limit") {
        // g.source's tiles are rows of its groups, at its entry's own threads per group (kinds.h's `threads`).
        const Threads t = threads(palladion::graph::shaders::kinds(), "csSource");
        const std::uint64_t gx = (kW + t[0] - 1) / t[0], gy = (kH + t[1] - 1) / t[1],
                            rows = std::max<std::uint64_t>(1, v / gx);
        EXPECT_EQ(o.count("g.source#"), std::size_t((gy + rows - 1) / rows)) << n << ": the dispatch split";
      }
      if (field->name == "lists_per_frame") EXPECT_EQ(o.lists, std::uint32_t(v)) << n << ": the cut into lists";
      if (field->name == "unfused") EXPECT_EQ(o.chains.empty(), v != 0) << n;
      if (ex.kernels)
        EXPECT_EQ(differing(output(base), output(o)), 0u)
            << n << ": bytes differ from the default's; first: "
            << first_difference(
                   output(base), "default", output(o), n.c_str(),
                   [](std::uint32_t x, std::uint32_t y) { return source_texel(x, y, 11); },
                   [](std::uint32_t x, std::uint32_t y) {
                     static const Chain tuned{"tuning", {"g.mad.h16", "g.over.f32"}, "", ""};
                     const std::array<std::array<float, 8>, 2> p{link_params("g.mad.h16", 51), link_params("g.over.f32", 52)};
                     return chain_texel(tuned, p, x, y, 11);
                   });
    }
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
        if (!ex.kernels) continue;
        const std::vector<std::uint8_t>&ub = output(u), &hb = output(h);
        if (ub.size() != hb.size() || ub.size() != std::size_t(kW) * kH * 16) {
          ADD_FAILURE() << n << ": captures of " << ub.size() << " and " << hb.size() << " bytes";
          continue;
        }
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

std::vector<Run> job_runs() {
  std::vector<Run> out;
  out.push_back(run("job.source", source_graph(1)));
  for (const Chain& ch : chains()) {
    out.push_back(run("job." + ch.fused + ".unfused", chain_graph(ch, 1), {{"unfused", 1}}));
    out.push_back(run("job." + ch.fused + ".fused", chain_graph(ch, 1)));
    out.push_back(run("job." + ch.fused + ".control", chain_graph(ch, 1, true)));
  }
  out.push_back(run("job.texel", tag_graph(false, true)));
  out.push_back(run("job.effect.separate", effect_graph(), {{"unfused", 1}}));
  out.push_back(run("job.effect.specialised", effect_graph()));
  out.push_back(run("job.filter", filter_graph(2)));
  out.push_back(run("job.identity.pick0", tag_graph(true, false), {}, 0));
  out.push_back(run("job.identity.pick1", tag_graph(true, false), {}, 1));
  out.push_back(run("job.roots", roots_graph(true, true, true)));
  out.push_back(run("job.entity.keep", entity_graph("g.blur")));
  out.push_back(run("job.entity.remap", entity_graph("g.warp")));
  for (const TuningField* field : world()->tuning_fields()) {
    out.push_back(run("job.tuning." + field->name + ".first", tuning_graph(), {{field->name, field->sweep.front()}}));
    out.push_back(run("job.tuning." + field->name + ".last", tuning_graph(), {{field->name, field->sweep.back()}}));
  }
  out.push_back(run("job.tuning.slot_bytes_limit.16384", tuning_graph(), {{"slot_bytes_limit", 16384}}));
  out.push_back(run("job.tuning.dispatch_limit.16", tuning_graph(), {{"dispatch_limit", 16}}));
  return out;
}

std::vector<std::vector<std::uint8_t>> job_captures(const Exec& ex) {
  std::vector<std::vector<std::uint8_t>> out;
  for (const Run& r : job_runs()) {
    const Outcome o = go(ex, r);
    for (const Capture& c : o.captures) out.push_back(c.bytes);
  }
  return out;
}

}  // namespace palladion::graph::check
