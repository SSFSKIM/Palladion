// A component of a form that is defined only where another says so (C12 N3, Component::defined_by): what the registry
// and the lowering refuse by name; and, on a CPU model of the passes, that a reader which tests the defining component
// gives the same bytes whatever the undefined part holds, and one which does not shows under
// InstanceContext::lifetime_fill.
#include <gtest/gtest.h>

#include <algorithm>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "support.h"

namespace palladion::graph {
namespace {

using namespace test;
using gpu::DeviceClass;
constexpr gpu::Access R = gpu::Access::Read, W = gpu::Access::Write, RW = gpu::Access::ReadWrite;
constexpr std::uint32_t kC = gpu::kStageCompute;

// ---- The world ------------------------------------------------------------------------------------------------------
//
//   d.ink   {seed}: a picture, in a form of tiles of 16 by 16 pixels. "d.tiled" holds bytes: `pixels`, of 4 bytes, and
//           `tiles`, a record of 16 bytes a tile: {mark, first, 0, 0} where the tile's pixels are stored, from pixel
//           `first` of `pixels`, and {value, first, 0, 0} where the whole tile has one value and nothing is written at
//           `first`. A tile's place is any of `pixels`, which holds 20 tiles for the picture's 16. "d.masked" and
//           "d.masked.target" are its shape in textures, whose bytes the model does not read.
//   d.sum   {layers: a list; under, optional}: its elements folded in order, some a pass (World's `batch`) or one a step.
//           `under` is read only where a test says so.
//   d.over  {a, b}: the tiled picture `a` over `b`.
enum class Names : std::uint8_t {
  Both,      // each component of an input by its index
  All,       // every component at once (SlotRef::kAll)
  AllAndBy,  // every component, and the defining one by its index
};
struct Options {
  std::string form = "d.tiled";
  Reuse reuse = Reuse::Frame;  // d.ink's
  bool recyclable = false;     // d.ink's product is declared so (Fragment::recyclable)
  std::uint32_t batch = 1;     // d.sum's elements a pass; 0: one pass on the Step axis
  Names names = Names::Both;
  /// Where set: the uses of its inputs d.sum's one pass has, in place of the above, on `axis`.
  std::vector<SlotRef> reads;
  Axis axis = Axis::None;
  std::function<Fragment()> plan;  // where set: d.sum's fragment, in place of any of the above
  std::function<Fragment()> ink;   // where set: d.ink's
  bool ids = false;                // d.ink has ids, and d.sum reads its layers'
};
constexpr std::uint32_t kMark = 0xffffffffu, kTile = 16, kTilePixels = kTile * kTile, kPlaces = 20;

Component bytes_of(std::string name, std::uint32_t record, std::string by = {}) {
  Component c;
  c.name = std::move(name);
  c.kind = gpu::SlotKind::Bytes;
  c.record_bytes = record;
  c.defined_by = std::move(by);
  return c;
}
Component texture_of(std::string name, gpu::Format f, std::uint32_t more = 0, std::string by = {}) {
  Component c;
  c.name = std::move(name);
  c.format = f;
  c.usage = gpu::kTexSampled | gpu::kTexStorage | gpu::kTexCopySrc | more;
  c.defined_by = std::move(by);
  return c;
}
Form tiled() { return {"d.tiled", {bytes_of("pixels", 4, "tiles"), bytes_of("tiles", 16)}, "exact", false}; }

/// The uses of element `e` of port `port`, a d.ink's product, of link `link`.
std::vector<UseTemplate> ink_uses(Names names, std::uint32_t port, std::int32_t e, std::uint32_t link = 0) {
  std::vector<UseTemplate> out;
  const auto add = [&](std::uint32_t c) { out.push_back(use(SlotRef::input(port, e, c, Port::Main, link), R, kC)); };
  if (names == Names::Both) add(0);
  else add(SlotRef::kAll);
  if (names != Names::All) add(1);
  return out;
}

void register_ink(Registry& r, const Options& o) {
  std::string e;
  for (Form f : {tiled(), Form{"d.masked", {texture_of("colour", gpu::Format::RGBA16Float, 0, "mask"),
                                            texture_of("mask", gpu::Format::R32Uint), texture_of("depth", gpu::Format::R32Float)},
                      "roundHalf", false},
                 Form{"d.masked.target", {texture_of("colour", gpu::Format::RGBA16Float, gpu::kTexColorTarget, "mask"),
                                          texture_of("mask", gpu::Format::R32Uint, gpu::kTexColorTarget)}, "roundHalf", false}})
    ASSERT_TRUE(r.add_form(std::move(f), &e)) << e;
  NodeKind ink;
  ink.id = "d.ink";
  ink.stage = Stage::Frame;
  ink.params = {u32("seed")};
  ink.output = [](const TypeArgs&) { return display(); };
  ink.reuse = o.reuse;
  ink.ids = o.ids;
  ASSERT_TRUE(r.add_kind(std::move(ink), &e)) << e;
  Implementation i = impl("d.ink", "d.ink", "", {o.form, o.ids ? "t.ids" : "", {}}, [o](std::span<const NodeShape> s, const PlanContext&) {
    if (o.ink) return o.ink();
    Fragment f;
    f.passes = {pass("ink", gpu::PassKind::Compute, {use(SlotRef::output(), W, kC)})};
    if (s[0].ids) f.passes[0].uses.push_back(use(SlotRef::output(Port::Ids), W, kC));
    f.recyclable = o.recyclable;
    return f;
  });
  if (o.form == "d.tiled")
    i.exec.outputs = [](const SizeContext& c) {
      const std::uint64_t tiles = std::uint64_t(c.width / kTile) * (c.height / kTile);
      return std::vector<std::vector<std::uint64_t>>{{kPlaces * kTilePixels * 4, tiles * 16}};
    };
  add(r, std::move(i));
  line(r, "d.ink", {"d.ink"});

  NodeKind sum;
  sum.id = "d.sum";
  sum.stage = Stage::Frame;
  sum.inputs = {port("layers", display()), port("under", display())};
  sum.inputs[0].list = true;
  sum.inputs[1].optional = true;
  sum.ids = o.ids;
  sum.output = [](const TypeArgs&) { return display(); };
  ASSERT_TRUE(r.add_kind(std::move(sum), &e)) << e;
  i = impl("d.sum", "d.sum", "", {"t.rgba16", o.ids ? "t.ids" : "", {}}, [o](std::span<const NodeShape> s, const PlanContext&) {
    if (o.plan) return o.plan();
    Fragment f;
    const std::uint32_t n = std::uint32_t(s[0].inputs[0].size());
    if (!o.reads.empty() || !o.batch) {
      const Axis axis = o.reads.empty() ? Axis::Step : o.axis;
      std::vector<UseTemplate> u;
      for (const SlotRef& x : o.reads) u.push_back(use(x, R, kC));
      if (o.reads.empty()) u = ink_uses(o.names, 0, SlotRef::kStep);
      u.push_back(use(SlotRef::output(), W, kC, 0, axis != Axis::None));
      if (s[0].ids) u.push_back(use(SlotRef::output(Port::Ids), W, kC));
      f.passes = {pass("sum", gpu::PassKind::Compute, std::move(u), axis)};
      return f;
    }
    f.slots = {bytes("acc")};
    for (std::uint32_t k = 0; k < n; k += o.batch) {
      std::vector<UseTemplate> u;
      for (std::uint32_t x = k; x < std::min(k + o.batch, n); ++x)
        for (UseTemplate& t : ink_uses(o.names, 0, std::int32_t(x))) u.push_back(std::move(t));
      u.push_back(use(SlotRef::own(0), k ? RW : W, kC));
      if (k + o.batch >= n) u.push_back(use(SlotRef::output(), W, kC));
      f.passes.push_back(pass("sum." + std::to_string(k), gpu::PassKind::Compute, std::move(u)));
    }
    return f;
  });
  i.exec.sizes = [](const SizeContext& c) {
    Sizes s;
    s.slots.assign(c.fragment.slots.size(), std::uint64_t(c.width) * c.height * 4);
    return s;
  };
  add(r, std::move(i));
  line(r, "d.sum", {"d.sum"});

  NodeKind over;
  over.id = "d.over";
  over.stage = Stage::Frame;
  over.inputs = {port("a", display()), port("b", display())};
  over.output = [](const TypeArgs&) { return display(); };
  ASSERT_TRUE(r.add_kind(std::move(over), &e)) << e;
  add(r, impl("d.over", "d.over", "", {"t.rgba16", "", {}}, [o](std::span<const NodeShape>, const PlanContext&) {
        std::vector<UseTemplate> u = ink_uses(o.names, 0, 0);
        u.push_back(use(SlotRef::input(1), R, kC));
        u.push_back(use(SlotRef::output(), W, kC));
        Fragment f;
        f.passes = {pass("over", gpu::PassKind::Compute, std::move(u))};
        return f;
      }));
  line(r, "d.over", {"d.over"});
}

/// d.ink of each seed (equal seeds are one node), folded, over d.ink of seed `under` where that is given, encoded: the
/// frame's one output (and its ids another with `ids`).
Graph sum_of(const RegistrySnapshot& r, const std::vector<std::uint32_t>& seeds, std::optional<std::uint32_t> under = {},
             bool ids = false) {
  GraphBuilder b(r);
  std::map<std::uint32_t, NodeRef> inks;
  std::vector<Input> layers;
  for (std::uint32_t s : seeds) {
    if (!inks.contains(s)) inks.emplace(s, b.add("d.ink", seed(s)));
    layers.push_back(Input::of(inks.at(s)));
  }
  const Input low = under ? Input::of(b.add("d.ink", seed(*under))) : Input::absent();
  const NodeRef sum = b.add("d.sum", {}, {std::move(layers), {low}});
  b.picture(sum);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(sum)}}));
  if (ids) b.root(RootKind::Ids, sum);
  return built(b.build());
}
std::vector<std::uint32_t> seeds_from(std::uint32_t first, std::uint32_t n) {
  std::vector<std::uint32_t> out(n);
  for (std::uint32_t k = 0; k < n; ++k) out[k] = first + k;
  return out;
}

/// A frame planned and instantiated, with everything its instance points at.
struct Made {
  Graph graph;
  ResolvedPreset preset;
  Planned planned;
  InstanceContext ctx;
  Instantiated in;
};
std::unique_ptr<Made> make(const World& w, Graph g, Resolver& res, const std::function<void(InstanceContext&)>& adjust = {}) {
  auto m = std::make_unique<Made>();
  m->graph = std::move(g);
  m->preset = w.preset({{"lists_per_frame", 2}});
  m->planned = plan_of(m->graph, m->preset, w.r);
  if (!m->planned.plan) {
    ADD_FAILURE() << m->planned.error;
    return m;
  }
  m->ctx = w.context(m->graph, m->planned.canonical, *m->planned.plan, m->preset, res);
  if (adjust) adjust(m->ctx);
  m->in = instantiate(m->ctx);
  EXPECT_TRUE(m->in.instance) << m->in.error;
  return m;
}
/// The instance recorded, submitted and completed on the trace device.
void runs_on_trace(const World& w, const Made& m) {
  Runner run(*w.td);
  std::string e;
  const std::vector<UnitOutcome> out = run.run(*m.in.instance, m.ctx, &e);
  EXPECT_FALSE(out.empty()) << e;
  for (const UnitOutcome& o : out)
    for (const SegmentOutcome& so : o) EXPECT_TRUE(so.submitted && so.outcome == gpu::Outcome::Completed);
  run.release();
  EXPECT_EQ(w.td->device().errorCount(), 0u);
}

// ---- The CPU model --------------------------------------------------------------------------------------------------
//
// The trace device runs no kernel, so the bytes are computed here, pass by pass in a unit's order over its physical
// slots: d.ink, d.sum and d.over as declared above, every other pass a hash of the words it reads at each pixel. A
// slot starts with words of this run's own, a carried one with what the frame held, a shared one with its product's.
using Words = std::vector<std::uint32_t>;
std::uint32_t mixw(std::uint32_t h, std::uint32_t v) {
  h ^= v + 0x9E3779B9u + (h << 6) + (h >> 2);
  h *= 0x85EBCA6Bu;
  return h ^ (h >> 13);
}
/// Tile `t` of a d.ink of `seed`: whether its pixels are stored, where, and the one value of one that is not.
bool stored(std::uint32_t seed, std::uint32_t t) { return mixw(seed, t) % 4 == 0; }
std::uint32_t place(std::uint32_t seed, std::uint32_t t) { return (t * 7 + seed) % kPlaces * kTilePixels; }
std::uint32_t flat(std::uint32_t seed, std::uint32_t t) { return mixw(seed, 1000 + t) & 0x7fffffffu; }

struct Model {
  bool whole = false;     // d.ink writes the pixels of every tile, a flat one's too
  bool careless = false;  // the readers of a d.ink take a tile's pixels without testing its record
  bool haunted = false;   // a slot of `pixels` starts with what a whole d.ink of its node writes: memory that hides a careless reader
  std::map<std::uint32_t, Words> frame;  // by slot key: what the frame keeps after a run
  std::map<const gpu::Product*, std::map<std::uint32_t, Words>> store;  // shared products, by component
  std::uint32_t runs = 0;
  Words result;  // the output root's words

  static void ink_pixels(std::uint32_t seed, bool every, Words& pixels) {
    for (std::uint32_t t = 0; t < 16; ++t)
      if (every || stored(seed, t))
        for (std::uint32_t k = 0; k < kTilePixels; ++k)
          pixels[place(seed, t) + k] = stored(seed, t) ? mixw(mixw(seed, t), 77 + k) : flat(seed, t);
  }
  std::uint32_t texel(const Words& pixels, const Words& tiles, std::uint32_t x, std::uint32_t y) const {
    const std::uint32_t t = y / kTile * 4 + x / kTile, k = y % kTile * kTile + x % kTile;
    return tiles[t * 4] == kMark || careless ? pixels[tiles[t * 4 + 1] + k] : tiles[t * 4];
  }

  /// Runs every unit of `in`; of its last, the segments before `upto`.
  void execute(const Instance& in, std::uint32_t upto = ~0u) {
    ++runs;
    for (std::uint32_t ui = 0; ui < in.units.size(); ++ui) unit(in, in.units[ui], ui + 1 == in.units.size() ? upto : ~0u);
  }
  void unit(const Instance& in, const Unit& u, std::uint32_t upto) {
    const gpu::PassGraph& g = u.graph;
    const auto seed_of = [&](std::uint32_t node) -> std::optional<std::uint32_t> {
      for (const Work& w : in.works)
        if (w.node == node && w.implementation == "d.ink") return w.nodes.front()->params[0].u;
      return std::nullopt;
    };
    std::vector<Words> own(g.slots.size());
    std::vector<Words*> mem(g.slots.size());
    for (std::uint32_t s = 0; s < g.slots.size(); ++s) {
      const gpu::SlotDecl& d = g.slots[s];
      const std::uint64_t n = d.kind == gpu::SlotKind::Texture ? gpu::textureBytes(d.texture) / 4 : (d.bytes + 3) / 4;
      const bool shared = d.own == gpu::Ownership::SharedDerived;
      mem[s] = shared ? &store[u.bindings.slots[s].product.get()][u.slots[s].component] : &own[s];
      if (d.carried) {
        ASSERT_TRUE(frame.contains(d.key)) << u.labels.slots[s];
        own[s] = frame[d.key];
      }
      if (d.carried || (shared && !d.produced)) {
        ASSERT_EQ(mem[s]->size(), n) << u.labels.slots[s];
        continue;
      }
      mem[s]->resize(n);
      for (std::uint64_t i = 0; i < n; ++i) (*mem[s])[i] = mixw(mixw(0xBAD0u + runs, s), std::uint32_t(i)) & 0x7fffffffu;
      if (const auto seed = seed_of(u.slots[s].node); haunted && seed && u.slots[s].role == SlotSite::Role::Product && !u.slots[s].component)
        ink_pixels(*seed, true, *mem[s]);
    }
    const std::uint32_t end = upto < g.segments.size() ? g.lists[g.segments[upto].firstList].firstPass : std::uint32_t(g.passes.size());
    for (std::uint32_t p = 0; p < end; ++p) pass_of(in, u, p, mem);
    frame.clear();
    for (std::uint32_t s = 0; s < g.slots.size(); ++s)
      if (g.slots[s].kept && (upto >= g.segments.size() || u.slots[s].last_segment < std::int32_t(upto) - 1))
        frame[g.slots[s].key] = *mem[s];
    for (std::uint32_t s = 0; s < g.slots.size(); ++s)
      if (g.slots[s].memory == gpu::Memory::Readback && u.slots[s].role == SlotSite::Role::Product) result = *mem[s];
  }
  void pass_of(const Instance& in, const Unit& u, std::uint32_t p, std::vector<Words*>& mem) {
    const gpu::PassGraph& g = u.graph;
    const PassSite& site = u.passes[p];
    const std::uint32_t first = g.passes[p].firstUse;
    if (site.kind == PassSite::Kind::LifetimeFill) {
      std::ranges::fill(*mem[g.uses[first].slot], site.pattern);
      return;
    }
    if (site.kind != PassSite::Kind::Work) return;
    const Work& work = in.works[site.work];
    const PassTemplate& t = work.fragment->passes[site.tmpl];
    const std::uint32_t px = work.width * work.height;
    ASSERT_EQ(work.width, 64u);
    ASSERT_EQ(px, 4096u);
    /// The slot of component `c` of what template use `k` names.
    const auto slot = [&](std::size_t k, std::uint32_t c) -> Words* {
      for (std::uint32_t i : site.uses[k])
        if (u.slots[g.uses[first + i].slot].component == c) return mem[g.uses[first + i].slot];
      return nullptr;
    };
    if (work.implementation == "d.ink") {
      const std::uint32_t seed = work.nodes.front()->params[0].u;
      ink_pixels(seed, whole, *slot(0, 0));
      Words& tiles = *slot(0, 1);
      for (std::uint32_t k = 0; k < 16; ++k) {
        const std::uint32_t rec[4] = {stored(seed, k) ? kMark : flat(seed, k), place(seed, k), 0, 0};
        std::copy(rec, rec + 4, tiles.begin() + k * 4);
      }
      return;
    }
    if (work.implementation == "d.sum" || work.implementation == "d.over") {
      // The tiled inputs in order, each as the uses that name its two components.
      std::vector<std::pair<Words*, Words*>> layers;
      std::map<std::int32_t, std::size_t> at;
      Words *acc = nullptr, *out = nullptr, *b = nullptr;
      for (std::size_t k = 0; k < t.uses.size(); ++k) {
        const SlotRef& r = t.uses[k].slot;
        if (r.space == SlotRef::Space::Own) acc = slot(k, 0);
        if (r.space == SlotRef::Space::Output) out = slot(k, 0);
        if (r.space != SlotRef::Space::Input) continue;
        if (r.index == 1) {
          b = slot(k, 0);
          continue;
        }
        const auto [it, fresh] = at.emplace(r.element, layers.size());
        if (fresh) layers.emplace_back();
        if (Words* x = slot(k, 0)) layers[it->second].first = x;
        if (Words* x = slot(k, 1)) layers[it->second].second = x;
      }
      const bool step = t.repeat == Axis::Step;
      for (std::uint32_t i = 0; i < px; ++i) {
        std::uint32_t h = step ? (site.repetition ? (*out)[i * 2] : 0) : acc && site.tmpl ? (*acc)[i] : 0;
        for (const auto& [pixels, tiles] : layers) h = mixw(h, texel(*pixels, *tiles, i % 64, i / 64));
        if (b) h = mixw(h, (*b)[i * 2]);
        if (acc) (*acc)[i] = h;
        if (out) (*out)[i * 2] = h, (*out)[i * 2 + 1] = ~h;
      }
      return;
    }
    // Any other pass, by whole words a pixel (a slot of fewer than one, a pool or a report, is left out).
    const auto each = [&](bool written, std::uint32_t i, const std::function<void(std::uint32_t&, std::uint32_t)>& f) {
      for (std::size_t k = 0; k < t.uses.size(); ++k)
        if (written ? t.uses[k].access != R : t.uses[k].access != W)
          for (std::uint32_t x : site.uses[k]) {
            Words& m = *mem[g.uses[first + x].slot];
            for (std::uint32_t c = 0; c < m.size() / px; ++c) f(m[i * (m.size() / px) + c], c);
          }
    };
    for (std::uint32_t i = 0; i < px; ++i) {
      std::uint32_t h = work.node;
      each(false, i, [&](std::uint32_t& v, std::uint32_t) { h = mixw(h, v); });
      each(true, i, [&](std::uint32_t& v, std::uint32_t c) { v = mixw(h, c); });
    }
  }
};

/// The passes of a unit that fill a slot whose first name ends in `component`.
std::uint32_t fills_of(const Unit& u, const std::string& component) {
  std::uint32_t n = 0;
  for (std::uint32_t p = 0; p < u.passes.size(); ++p) {
    if (u.passes[p].kind != PassSite::Kind::LifetimeFill) continue;
    const SlotSite& s = u.slots[u.graph.uses[u.graph.passes[p].firstUse].slot];
    const std::string& label = u.labels.slots[u.graph.uses[u.graph.passes[p].firstUse].slot];
    n += s.role == SlotSite::Role::Product && label.substr(0, label.find(" | ")).ends_with("." + component);
  }
  return n;
}

// ---- What is refused --------------------------------------------------------------------------------------------------

TEST(DefinedBy, TheRegistryRefusesAFieldThatNamesNoComponentToWriteWhole) {
  const auto refused = [](Form f, const std::string& says) {
    Registry r;
    std::string e;
    EXPECT_FALSE(r.add_form(f, &e)) << says;
    EXPECT_NE(e.find("form '" + f.id + "': component 'pixels' is defined by '"), std::string::npos) << e;
    EXPECT_NE(e.find(says), std::string::npos) << says << " in: " << e;
  };
  refused({"f", {bytes_of("pixels", 4, "records"), bytes_of("tiles", 16)}, "", false}, "'records', which is no component of the form");
  refused({"f", {bytes_of("pixels", 4, "pixels"), bytes_of("tiles", 16)}, "", false}, "'pixels', itself");
  refused({"f", {bytes_of("pixels", 4, "tiles"), bytes_of("tiles", 16, "map"), bytes_of("map", 4)}, "", false},
          "'tiles', which is itself defined by 'map'");
  refused({"f", {bytes_of("pixels", 4, "tiles"), bytes_of("tiles", 16), bytes_of("tiles", 4)}, "", false},
          "'tiles', a name several components of the form have");
  refused({"f", {texture_of("pixels", gpu::Format::RGBA8Unorm, 0, "tiles"), texture_of("tiles", gpu::Format::R32Uint)}, "", true},
          "an encoder reads a surface whole");
  Component rb = bytes_of("pixels", 4, "tiles");
  rb.memory = gpu::Memory::Readback;
  refused({"f", {rb, bytes_of("tiles", 16)}, "", false}, "the CPU reads Readback memory whole");
  // It names a later component or an earlier one, one that several name, and Readback memory may define.
  Component tiles = bytes_of("tiles", 16);
  tiles.memory = gpu::Memory::Readback;
  Registry r;
  std::string e;
  EXPECT_TRUE(r.add_form({"f", {bytes_of("pixels", 4, "tiles"), tiles, bytes_of("depth", 4, "tiles")}, "", false}, &e)) << e;
}

// The lowering checks the readers of a main product; nobody checks a reader of ids.
TEST(DefinedBy, NoIdsAreStoredInSuchAForm) {
  Registry r;
  register_exec(r);
  std::string e;
  ASSERT_TRUE(r.add_form(tiled(), &e)) << e;
  EXPECT_FALSE(r.add_implementation(impl("t.ids_shared", "bad", "", {"t.rgba16", "d.tiled", {}}, generic), &e));
  EXPECT_NE(e.find("implementation 'bad' of kind 't.ids_shared' writes its ids in form 'd.tiled', whose component 'pixels' is "
                   "defined only where 'tiles' says so"), std::string::npos) << e;
}

// The field is the form's identity: it enters the registry's hash by the component and by the name, and a form with
// none keeps its item (a pin of plan_test holds it).
TEST(DefinedBy, TheFieldEntersTheRegistrysHash) {
  const auto hash = [](std::string a, std::string b, std::string c) {
    Registry r;
    std::string e;
    EXPECT_TRUE(r.add_form({"f", {bytes_of("a", 4, std::move(a)), bytes_of("b", 4, std::move(b)), bytes_of("c", 4, std::move(c))}, "", false}, &e)) << e;
    return r.content_hash();
  };
  const std::vector<ir::Hash> all{hash("", "", ""), hash("b", "", ""), hash("c", "", ""), hash("", "c", ""), hash("c", "c", ""), hash("", "", "b")};
  EXPECT_EQ(std::set<ir::Hash>(all.begin(), all.end()).size(), all.size());
}

SlotRef ink_ref(std::uint32_t component, std::int32_t element = 0, std::uint32_t link = 0, std::uint32_t port = 0) {
  return SlotRef::input(port, element, component, Port::Main, link);
}
/// A fused form's read of the plain input of its first link's port 0.
SlotRef main_ref() { return SlotRef::input(0); }
constexpr std::uint32_t kAll = SlotRef::kAll;
constexpr std::int32_t kStep = SlotRef::kStep;

/// d.sum over d.inks of `seeds` (and of `under`, where given) with its one pass's reads as given, planned.
Planned planned(const std::vector<std::uint32_t>& seeds, std::vector<SlotRef> reads, Axis axis = Axis::None,
                DeviceClass cls = DeviceClass::VulkanCore, std::optional<std::uint32_t> under = {}, Options o = {}) {
  World w(false, cls);
  o.reads = std::move(reads);
  o.axis = axis;
  register_ink(w.r, o);
  return plan_of(sum_of(*w.snapshot(), seeds, under, o.ids), w.preset(), w.r);
}
void undefined(const Planned& p, const std::string& kind, const std::string& where) {
  defect_at(p, node_of(p, kind), where);
  EXPECT_NE(p.error.find("reads component 'pixels' of form 'd.tiled' (" + where + ") and does not name 'tiles', which says where "
                         "it is defined"), std::string::npos) << p.error;
}

// A pass that reads the pixels names the tiles by their index, of the same element and in the same repetition.
TEST(DefinedBy, APassThatDoesNotNameTheDefiningComponentIsRefused) {
  for (const DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
    undefined(planned({1}, {ink_ref(0)}, Axis::None, cls), "d.sum", "element 0 of port 'layers'");
    undefined(planned({1}, {ink_ref(kAll)}, Axis::None, cls), "d.sum", "element 0 of port 'layers'");
    EXPECT_TRUE(planned({1}, {ink_ref(0), ink_ref(1)}, Axis::None, cls).plan);
    EXPECT_TRUE(planned({1}, {ink_ref(1), ink_ref(kAll)}, Axis::None, cls).plan);
    EXPECT_TRUE(planned({1}, {ink_ref(1)}, Axis::None, cls).plan) << "the tiles alone are defined";
  }
  // Another element's tiles say nothing of this one's pixels, but for an element with the same producer.
  undefined(planned({1, 2}, {ink_ref(0, 0), ink_ref(1, 0), ink_ref(0, 1)}), "d.sum", "element 1 of port 'layers'");
  EXPECT_TRUE(planned({1, 2}, {ink_ref(0, 0), ink_ref(1, 0), ink_ref(0, 1), ink_ref(1, 1)}).plan);
  EXPECT_TRUE(planned({1, 1}, {ink_ref(0, 1), ink_ref(1, 0)}).plan);
  // The step's element, one a repetition: the tiles of one element, or of the step's while another's pixels are read.
  EXPECT_TRUE(planned({1, 2, 3}, {ink_ref(0, kStep), ink_ref(1, kStep)}, Axis::Step).plan);
  undefined(planned({1, 2, 3}, {ink_ref(0, kStep)}, Axis::Step), "d.sum", "element 0 of port 'layers'");
  undefined(planned({1, 2, 3}, {ink_ref(kAll, kStep), ink_ref(1, 0)}, Axis::Step), "d.sum", "element 1 of port 'layers'");
  undefined(planned({1, 2, 3}, {ink_ref(1, kStep), ink_ref(0, 1)}, Axis::Step), "d.sum", "element 1 of port 'layers'");
  EXPECT_TRUE(planned({1, 2, 3}, {ink_ref(0, kStep), ink_ref(1, 0), ink_ref(1, 1), ink_ref(1, 2)}, Axis::Step).plan);
  // Off the Step axis the step's element is element 0.
  EXPECT_TRUE(planned({1, 2, 3}, {ink_ref(0, kStep), ink_ref(1, 0)}).plan);
  undefined(planned({1, 2, 3}, {ink_ref(0, 1), ink_ref(1, kStep)}), "d.sum", "element 1 of port 'layers'");
  // On the axes whose count is the frame's, repetition r binds element r too, so every element counts.
  for (const Axis axis : {Axis::Band, Axis::Tile}) {
    EXPECT_TRUE(planned({1, 2}, {ink_ref(0, kStep), ink_ref(1, kStep)}, axis).plan);
    EXPECT_TRUE(planned({1}, {ink_ref(0, kStep), ink_ref(1, 0)}, axis).plan);
    undefined(planned({1, 2}, {ink_ref(0, kStep), ink_ref(1, 0)}, axis), "d.sum", "element 1 of port 'layers'");
  }
  // Another port's tiles say nothing of this one's pixels; a port that is no list is read whole in every repetition.
  const auto under = [](std::vector<SlotRef> reads) {
    return planned({1, 2}, std::move(reads), Axis::Step, DeviceClass::VulkanCore, 3);
  };
  undefined(under({ink_ref(1, kStep), ink_ref(1, 0), ink_ref(0, 0, 0, 1)}), "d.sum", "element 0 of port 'under'");
  EXPECT_TRUE(under({ink_ref(0, 0, 0, 1), ink_ref(1, kStep, 0, 1)}).plan);
  // A component that nothing defines is read alone; and an input's ids are no component of its main product.
  Options masked;
  masked.form = "d.masked";
  EXPECT_TRUE(planned({1}, {ink_ref(2)}, Axis::None, DeviceClass::VulkanCore, {}, masked).plan);
  Options ids;
  ids.ids = true;
  const auto id = [](std::uint32_t component) { return SlotRef::input(0, 0, component, Port::Ids); };
  const Planned alone = planned({1}, {id(0)}, Axis::None, DeviceClass::VulkanCore, {}, ids);
  EXPECT_TRUE(alone.plan) << alone.error;
}

// An accumulator writes in the first repetition and reads what that left in each later one.
TEST(DefinedBy, AnAccumulatorIsAReadAfterItsFirstRepetition) {
  const auto plan = [](std::uint32_t steps, std::vector<UseTemplate> uses) {
    Options o;
    uses.push_back(use(SlotRef::output(), W, kC, 0, true));
    o.plan = [uses] {
      Fragment f;
      f.passes = {pass("main", gpu::PassKind::Compute, uses, Axis::Step)};
      return f;
    };
    World w;
    register_ink(w.r, o);
    return plan_of(sum_of(*w.snapshot(), seeds_from(1, steps)), w.preset(), w.r);
  };
  const std::string first = "element 0 of port 'layers'";
  EXPECT_TRUE(plan(1, {use(ink_ref(0), W, kC, 0, true)}).plan);
  undefined(plan(2, {use(ink_ref(0), W, kC, 0, true)}), "d.sum", first);
  EXPECT_TRUE(plan(2, {use(ink_ref(0), W, kC, 0, true), use(ink_ref(1), R, kC)}).plan);
  undefined(plan(2, {use(ink_ref(0), R, kC), use(ink_ref(1), RW, kC, 0, true)}), "d.sum", first);
}

// A write of the tiles is no read of them, and what one pass names is not another's.
TEST(DefinedBy, AWriteOrAnotherPassNamesNothing) {
  for (const bool other : {false, true}) {
    Options o;
    o.plan = [other] {
      Fragment f;
      f.slots = {bytes("tiles")};
      std::vector<UseTemplate> main{use(ink_ref(0), R, kC), use(SlotRef::output(), W, kC)};
      if (other) {
        f.passes.push_back(pass("tiles", gpu::PassKind::Compute, {use(ink_ref(1), R, kC), use(SlotRef::own(0), W, kC)}));
        main.push_back(use(SlotRef::own(0), R, kC));
      } else {
        main.push_back(use(ink_ref(1), W, kC));
      }
      f.passes.push_back(pass("main", gpu::PassKind::Compute, std::move(main)));
      return f;
    };
    World w;
    register_ink(w.r, o);
    undefined(plan_of(sum_of(*w.snapshot(), {1}), w.preset(), w.r), "d.sum", "element 0 of port 'layers'");
  }
}

// A copy, which names two slots and no third, hands the pixels on as they are, defined or not. Who reads what it filled names
// what says where they are defined.
TEST(DefinedBy, ACopyNamesNothingAndWhoReadsItDoes) {
  for (const std::uint32_t copies : {1u, 2u})
    for (const bool named : {true, false}) {
      Options o;
      o.plan = [named, copies] {
        Fragment f;
        SlotRef from = ink_ref(0);
        for (std::uint32_t k = 0; k < copies; ++k) {
          f.slots.push_back(bytes("pixels" + std::to_string(k)));
          f.passes.push_back(pass("copy", gpu::PassKind::Copy, {use(from, R, gpu::kStageCopy), use(SlotRef::own(k), W, gpu::kStageCopy)}));
          from = SlotRef::own(k);
        }
        f.passes.push_back(pass("main", gpu::PassKind::Compute, {use(from, R, kC), use(SlotRef::output(), W, kC)}));
        if (named) f.passes.back().uses.push_back(use(ink_ref(1), R, kC));
        return f;
      };
      World w;
      register_ink(w.r, o);
      const Planned p = plan_of(sum_of(*w.snapshot(), {1}), w.preset(), w.r);
      EXPECT_EQ(p.plan != nullptr, named) << copies << " copies: " << p.error;
      if (!named) EXPECT_NE(p.error.find("which says where it is defined"), std::string::npos) << copies << " copies: " << p.error;
    }
}

// A copy that names what the fragment does not have is refused for that, whoever reads what it fills.
TEST(DefinedBy, ACopyFromAnInputThatIsNotThereIsRefusedForThat) {
  Options o;
  o.plan = [] {
    Fragment f;
    SlotRef none = ink_ref(0);
    none.index = 40;
    f.slots = {bytes("pixels")};
    f.passes = {pass("main", gpu::PassKind::Compute, {use(SlotRef::own(0), R, kC), use(SlotRef::output(), W, kC)}),
                pass("copy", gpu::PassKind::Copy, {use(none, R, gpu::kStageCopy), use(SlotRef::own(0), W, gpu::kStageCopy)})};
    return f;
  };
  World w;
  register_ink(w.r, o);
  const Planned p = plan_of(sum_of(*w.snapshot(), {1}), w.preset(), w.r);
  EXPECT_EQ(p.plan, nullptr);
  EXPECT_NE(p.error.find("names input port 40"), std::string::npos) << p.error;
}

// A fused form's inputs from outside its chain are held to no list of forms, so the lowering is what keeps a form written
// for another layout, which reads every component of whatever arrives, from the undefined ones: on any link.
TEST(DefinedBy, AFusedFormThatDoesNotKnowTheFormIsRefused) {
  const auto form = [](std::vector<ChainLink> chain, std::vector<SlotRef> reads) {
    FusedForm f;
    f.id = "d.fuse";
    f.chain = std::move(chain);
    f.classes = {DeviceClass::AppleTile, DeviceClass::VulkanCore};
    f.exec.plan = [reads](std::span<const NodeShape> s, const PlanContext&) {
      std::vector<UseTemplate> u;
      for (const SlotRef& r : reads) u.push_back(use(r, R, kC));
      u.push_back(use(SlotRef::output(Port::Main, kAll, std::uint32_t(s.size() - 1)), W, kC));
      Fragment out;
      out.passes = {pass("main", gpu::PassKind::Compute, std::move(u))};
      return out;
    };
    runs(f.exec, module("t.module.d.fuse"));
    return f;
  };
  // d.over(ink 3, t.offset(d.sum(ink 1, ink 2))), and with `twice` d.over(ink 4, that)
  const auto frame = [](const RegistrySnapshot& r, bool twice) {
    GraphBuilder b(r);
    const NodeRef sum = b.add("d.sum", {}, {{Input::of(b.add("d.ink", seed(1))), Input::of(b.add("d.ink", seed(2)))}, {Input::absent()}});
    const NodeRef low = b.add("t.offset", amount(0.5f), {{Input::of(sum)}});
    NodeRef out = b.add("d.over", {}, {{Input::of(b.add("d.ink", seed(3)))}, {Input::of(low)}});
    if (twice) out = b.add("d.over", {}, {{Input::of(b.add("d.ink", seed(4)))}, {Input::of(out)}});
    b.picture(out);
    b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(out)}}));
    return built(b.build());
  };
  const std::vector<ChainLink> first{{"d.sum", "d.sum", 0}, {"t.offset", "t.offset", 0}};
  const std::vector<ChainLink> second{{"t.offset", "t.offset", 0}, {"d.over", "d.over", 1}};
  const std::vector<ChainLink> both{{"d.over", "d.over", 0}, {"d.over", "d.over", 1}};
  const auto plan = [&](const std::vector<ChainLink>& chain, std::vector<SlotRef> reads) {
    World w;
    register_ink(w.r, {});
    std::string e;
    EXPECT_TRUE(w.r.add_fused(form(chain, std::move(reads)), &e)) << e;
    return plan_of(frame(*w.snapshot(), chain[0].kind == chain[1].kind), w.preset(), w.r);
  };
  for (const std::uint32_t c : {0u, kAll}) {
    undefined(plan(first, {ink_ref(c, 0), ink_ref(1, 0), ink_ref(c, 1)}), "t.offset", "element 1 of port 'layers' of link 0");
    undefined(plan(second, {main_ref(), ink_ref(c, 0, 1)}), "d.over", "element 0 of port 'a' of link 1");
    EXPECT_NE(plan(second, {main_ref(), ink_ref(c, 0, 1)}).error.find("fused form 'd.fuse'"), std::string::npos);
  }
  // Another link's tiles say nothing of this one's pixels.
  const std::string e = plan(both, {ink_ref(0, 0, 0), ink_ref(1, 0, 0), SlotRef::input(1), ink_ref(0, 0, 1)}).error;
  EXPECT_NE(e.find("(element 0 of port 'a' of link 1) and does not name 'tiles'"), std::string::npos) << e;
  EXPECT_TRUE(plan(both, {ink_ref(0, 0, 0), ink_ref(1, 0, 0), SlotRef::input(1), ink_ref(0, 0, 1), ink_ref(1, 0, 1)}).plan);
  const Planned a = plan(first, {ink_ref(kAll, 0), ink_ref(1, 0), ink_ref(0, 1), ink_ref(1, 1)});
  ASSERT_TRUE(a.plan) << a.error;
  EXPECT_EQ(chain_ids(*a.plan), std::vector<std::string>{"d.fuse"});
  const Planned b = plan(second, {main_ref(), ink_ref(0, 0, 1), ink_ref(1, 0, 1)});
  ASSERT_TRUE(b.plan) << b.error;
  EXPECT_EQ(chain_ids(*b.plan), std::vector<std::string>{"d.fuse"});
}

// The component stays a whole write, or a complete set of parts: a producer that covers a part of the slot is refused, and
// a fill before it stands for nothing it left out.
TEST(DefinedBy, AFillIsNoWriteOfTheProducers) {
  for (const std::uint32_t fill : {0u, 1u}) {
    Options o;
    o.ink = [] {
      Fragment f;
      f.passes = {pass("ink", gpu::PassKind::Compute, {use(SlotRef::output(Port::Main, 0), W, kC, 2), use(SlotRef::output(Port::Main, 1), W, kC)})};
      return f;
    };
    World w;
    register_ink(w.r, o);
    const Graph g = sum_of(*w.snapshot(), {1});
    const ResolvedPreset preset = w.preset();
    const Planned p = plan_of(g, preset, w.r);
    ASSERT_TRUE(p.plan) << p.error;
    FixedResolver keep(w.td->device(), Answer::Keep);
    InstanceContext x = w.context(g, p.canonical, *p.plan, preset, keep);
    x.lifetime_fill = fill;
    const Instantiated in = instantiate(x);
    EXPECT_FALSE(in.instance);
    EXPECT_NE(in.error.find("before it parts {0} of 2 were written"), std::string::npos) << "fill " << fill << ": " << in.error;
  }
}

// Nor is the pass after it a second writer: a target drawn in parts, the first of them clearing it, is accepted with the
// fill as without it.
TEST(DefinedBy, ATargetDrawnInPartsIsAcceptedUnderTheFill) {
  for (const std::uint32_t fill : {0u, 1u}) {
    Options o;
    o.form = "d.masked.target";
    o.ink = [] {
      const auto draw = [](gpu::Access access, std::uint16_t part) {
        return pass("draw" + std::to_string(part), gpu::PassKind::Render,
                    {use(SlotRef::output(Port::Main, 0), access, gpu::kStageColorTarget, 2, false, part)});
      };
      Fragment f;
      f.passes = {draw(W, 0), draw(RW, 1), pass("mask", gpu::PassKind::Compute, {use(SlotRef::output(Port::Main, 1), W, kC)})};
      return f;
    };
    World w;
    register_ink(w.r, o);
    FixedResolver keep(w.td->device(), Answer::Keep);
    const auto m = make(w, sum_of(*w.snapshot(), {1}), keep, [&](InstanceContext& x) { x.lifetime_fill = fill; });
    ASSERT_TRUE(m->in.instance) << "fill " << fill;
    EXPECT_EQ(fills_of(m->in.instance->units.back(), "colour"), fill);
  }
}

// ---- A component of several samples --------------------------------------------------------------------------------------

// A raster that one node draws and another reads: its textures are made with their form's samples, and nobody else's are.
TEST(Samples, AProductsTextureHasItsComponentsSamples) {
  Options o;
  o.form = "d.raster";
  o.ink = [] {
    Fragment f;
    f.passes = {pass("draw", gpu::PassKind::Render, {use(SlotRef::output(Port::Main, 0), W, gpu::kStageColorTarget), use(SlotRef::output(Port::Main, 1), W, gpu::kStageDepthTarget)}),
                pass("mean", gpu::PassKind::Compute, {use(SlotRef::output(Port::Main, 0), R, kC), use(SlotRef::output(Port::Main, 2), W, kC)})};
    return f;
  };
  World w;
  Component ids, depth;
  ids.name = "ids", ids.format = gpu::Format::R32Uint, ids.usage = gpu::kTexColorTarget | gpu::kTexSampled, ids.samples = 4;
  depth.name = "depth", depth.format = gpu::Format::Depth32Float, depth.usage = gpu::kTexDepthTarget | gpu::kTexSampled, depth.samples = 4;
  std::string e;
  ASSERT_TRUE(w.r.add_form({"d.raster", {ids, depth, texture_of("mean", gpu::Format::RGBA16Float)}, "", false}, &e)) << e;
  register_ink(w.r, o);
  FixedResolver keep(w.td->device(), Answer::Keep);
  const auto m = make(w, sum_of(*w.snapshot(), {1}), keep);
  ASSERT_TRUE(m->in.instance);
  std::map<std::string, std::uint32_t> samples;
  const Unit& u = m->in.instance->units.back();
  for (std::uint32_t s = 0; s < u.slots.size(); ++s)
    if (u.slots[s].role == SlotSite::Role::Product && u.graph.slots[s].kind == gpu::SlotKind::Texture)
      for (const char* name : {"ids", "depth", "mean"})
        if (u.labels.slots[s].ends_with("d.raster." + std::string(name))) samples[name] = u.graph.slots[s].texture.samples;
  EXPECT_EQ(samples, (std::map<std::string, std::uint32_t>{{"ids", 4}, {"depth", 4}, {"mean", 1}}));
  runs_on_trace(w, *m);
}

TEST(Samples, TheyAreATexturesAndTheFormsIdentity) {
  const auto add = [](Component c, bool surface, std::string& e) {
    Registry r;
    const bool ok = r.add_form({"f", {std::move(c)}, "", surface}, &e);
    return std::pair{ok, r.content_hash()};
  };
  std::string e;
  Component c = texture_of("ids", gpu::Format::R32Uint), four = c, none = c, words = bytes_of("words", 4);
  four.samples = 4, none.samples = 0, words.samples = 4;
  const auto one = add(c, false, e), more = add(four, false, e);
  EXPECT_TRUE(one.first && more.first) << e;
  EXPECT_NE(one.second, more.second);
  for (const auto& [bad, surface] : {std::pair{none, false}, {words, false}, {four, true}}) {
    EXPECT_FALSE(add(bad, surface, e).first);
    EXPECT_NE(e.find("samples"), std::string::npos) << e;
  }
}

// ---- What the undefined part holds shows in no reader that tests -------------------------------------------------------

/// A frame of d.inks folded, on the trace device and then on the model.
struct Row {
  std::string name;
  Options o;
  bool reuse_scratch = true;
};
std::vector<Row> rows() {
  std::vector<Row> out;
  for (const std::uint32_t batch : {1u, 2u, 8u, 0u})
    for (const bool recyclable : {false, true})
      for (const Names names : {Names::Both, Names::AllAndBy}) {
        Row r;
        r.name = (batch ? "batches of " + std::to_string(batch) : std::string("a step a pass")) + (recyclable ? ", declared recyclable" : "") +
                 (names == Names::Both ? "" : ", every component and the tiles by name");
        r.o.batch = batch;
        r.o.recyclable = recyclable;
        r.o.names = names;
        out.push_back(r);
      }
  Row separate;
  separate.name = "reuse off";
  separate.reuse_scratch = false;
  out.push_back(separate);
  return out;
}

// Eight tiled layers read one at a time, in batches and on the Step axis, recycled and kept: a d.ink that leaves a flat
// tile's pixels unwritten gives the picture a whole one gives, whatever fill they hold, and every row the same picture.
// Under a fill each lifetime of the pixels begins with one, however many share the slot, and the tiles' only where some
// do.
TEST(DefinedBy, WhatIsLeftUnwrittenShowsInNoPicture) {
  for (const DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
    std::uint32_t first = 10;
    for (const Row& row : rows()) {
      SCOPED_TRACE(std::string(gpu::className(cls)) + ", " + row.name);
      World w(false, cls);
      register_ink(w.r, row.o);
      std::optional<Words> same;
      for (const std::uint32_t fill : {0u, 1u, 2u}) {
        FixedResolver keep(w.td->device(), Answer::Keep);
        const auto m = make(w, sum_of(*w.snapshot(), seeds_from(first, 8)), keep, [&](InstanceContext& x) {
          x.lifetime_fill = fill;
          x.reuse_scratch = row.reuse_scratch;
        });
        ASSERT_TRUE(m->in.instance);
        runs_on_trace(w, *m);
        const Unit& u = m->in.instance->units.back();
        const bool recycled = row.o.recyclable && (row.o.batch == 1 || row.o.batch == 2 || !row.o.batch);
        EXPECT_EQ(u.recycling.views, recycled ? 8u : 0u) << u.recycling.declined;
        EXPECT_EQ(fills_of(u, "pixels"), fill ? 8u : 0u);
        EXPECT_EQ(fills_of(u, "tiles"), fill && recycled ? 8u : 0u);
        for (const bool whole : {true, false}) {
          Model model;
          model.whole = whole;
          model.execute(*m->in.instance);
          ASSERT_FALSE(model.result.empty());
          if (!same) same = model.result;
          EXPECT_EQ(model.result, *same) << "fill " << fill << ", " << (whole ? "written whole" : "flat tiles unwritten");
        }
      }
      first += 8;  // each row a picture of its own
    }
  }
}

// A reader that skips the test takes a flat tile's pixels from where they would be: right over a whole d.ink, and over
// one that wrote none wherever the memory happens to hold them. With no fill nothing shows it; under a fill it does, on
// the pixels' first lifetime too, with scratch reuse on or off.
TEST(DefinedBy, TheFillShowsAReaderThatSkipsTheTest) {
  std::uint32_t seeds = 500;
  for (const bool reuse : {true, false})
    for (const std::uint32_t batch : {1u, 8u, 0u}) {
      SCOPED_TRACE("reuse " + std::to_string(reuse) + ", batch " + std::to_string(batch));
      World w;
      Options o;
      o.batch = batch;
      register_ink(w.r, o);
      const auto picture = [&](std::uint32_t fill, bool whole, bool careless) {
        FixedResolver keep(w.td->device(), Answer::Keep);
        const auto m = make(w, sum_of(*w.snapshot(), seeds_from(seeds, 2)), keep, [&](InstanceContext& x) {
          x.lifetime_fill = fill;
          x.reuse_scratch = reuse;
        });
        Model model;
        model.whole = whole;
        model.careless = careless;
        model.haunted = true;
        model.execute(*m->in.instance);
        return model.result;
      };
      const Words right = picture(0, true, false);
      EXPECT_EQ(picture(0, true, true), right);
      EXPECT_EQ(picture(0, false, true), right) << "the memory was meant to hide it";
      EXPECT_NE(picture(1, false, true), right);
      EXPECT_NE(picture(1, false, true), picture(2, false, true));
      EXPECT_EQ(picture(1, false, false), right);
      seeds += 2;
    }
}

// A published product: written by the frame that publishes it and read, another frame between, by a later one. The fill
// goes before its producer's write, in bytes and in a texture whose own usage lets a pass clear it; no other texture is
// given a usage its product was not made with; and no fill is put before a read.
TEST(DefinedBy, APublishedProductIsFilledWhereItsProducerWritesIt) {
  for (const std::string form : {"d.tiled", "d.masked", "d.masked.target"})
    for (const std::uint32_t fill : {0u, 1u}) {
      SCOPED_TRACE(form + ", fill " + std::to_string(fill));
      World w;
      Options o;
      o.form = form;
      o.reuse = Reuse::Shared;
      register_ink(w.r, o);
      FixedResolver store(w.td->device(), Answer::Publish);
      const std::string part = form == "d.tiled" ? "pixels" : "colour", by = form == "d.tiled" ? "tiles" : "mask";
      Model careful, careless;
      careful.haunted = careless.haunted = true;
      careless.careless = true;
      Words pictures[3], skipped[3];
      const std::uint32_t frames[3] = {900, 901, 900};
      for (std::uint32_t k = 0; k < 3; ++k) {
        store.answer = k == 2 ? Answer::Read : Answer::Publish;
        const auto m = make(w, sum_of(*w.snapshot(), {frames[k]}), store, [&](InstanceContext& x) { x.lifetime_fill = fill; });
        ASSERT_TRUE(m->in.instance);
        runs_on_trace(w, *m);
        std::uint32_t filled = 0, defining = 0;
        for (const Unit& u : m->in.instance->units) filled += fills_of(u, part), defining += fills_of(u, by);
        EXPECT_EQ(filled, fill && k < 2 && form != "d.masked" ? 1u : 0u) << "frame " << k;
        EXPECT_EQ(defining, 0u);
        for (const Unit& u : m->in.instance->units)
          for (std::uint32_t s = 0; s < u.slots.size(); ++s)
            if (const gpu::SlotDecl& d = u.graph.slots[s]; d.own == gpu::Ownership::SharedDerived)
              EXPECT_EQ(d.texture, u.bindings.slots[s].product->component(u.bindings.slots[s].component).texture);
        if (form != "d.tiled") continue;
        careful.execute(*m->in.instance);
        careless.execute(*m->in.instance);
        pictures[k] = careful.result;
        skipped[k] = careless.result;
      }
      if (form != "d.tiled") continue;
      EXPECT_EQ(pictures[0], pictures[2]);
      EXPECT_NE(pictures[0], pictures[1]);
      EXPECT_EQ(skipped[2] == pictures[2], fill == 0);
    }
}

// A frame-local product whose memory another list's use orders: of textures, both of the forms' are filled, and the mask
// that defines them too, as every frame-local texture is.
TEST(DefinedBy, AFrameLocalTextureIsFilledWhateverItsUsage) {
  for (const std::string form : {"d.masked", "d.masked.target"}) {
    World w;
    Options o;
    o.form = form;
    register_ink(w.r, o);
    FixedResolver keep(w.td->device(), Answer::Keep);
    const auto m = make(w, sum_of(*w.snapshot(), {1, 2}), keep, [](InstanceContext& x) { x.lifetime_fill = 1; });
    ASSERT_TRUE(m->in.instance);
    EXPECT_EQ(fills_of(m->in.instance->units.back(), "colour"), 2u);
    EXPECT_EQ(fills_of(m->in.instance->units.back(), "mask"), 2u);
    runs_on_trace(w, *m);
  }
}

// A retry carries the product, its undefined pixels with it: the fill goes before the write the first attempt made and
// not before the retry's read, and the retry's picture is the first fit's. No other slot carried in is filled either, a
// texture above all, which the fill otherwise reaches whatever it is.
TEST(DefinedBy, ARetryCarriesTheProductUnfilled) {
  for (const std::uint32_t fill : {0u, 1u, 2u}) {
    SCOPED_TRACE("fill " + std::to_string(fill));
    World w;
    register_ink(w.r, {});
    GraphBuilder b(*w.snapshot());
    const NodeRef ink = b.add("d.ink", seed(700 + fill));
    // Two judged pools: the ink is written in the first one's segment, and the second's overflows.
    const NodeRef early = b.add("t.pool", seed(1), {{Input::of(b.add("d.sum", {}, {{Input::of(ink)}, {Input::absent()}}))}});
    const NodeRef pool = b.add("t.pool", seed(2), {{Input::of(early)}});
    const NodeRef out = b.add("d.over", {}, {{Input::of(ink)}, {Input::of(pool)}});
    b.picture(out);
    b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(out)}}));
    FixedResolver keep(w.td->device(), Answer::Keep);
    const auto m = make(w, built(b.build()), keep, [&](InstanceContext& x) { x.lifetime_fill = fill; });
    ASSERT_TRUE(m->in.instance);
    const Instance& first = *m->in.instance;
    ASSERT_EQ(first.units.size(), 1u);
    ASSERT_EQ(first.units[0].judged.size(), 2u);
    const JudgedSegment& at = first.units[0].judged[1];
    ASSERT_GT(at.segment, first.units[0].judged[0].segment);
    Runner run(*w.td);
    run.before = [&](std::uint32_t, std::uint32_t seg, gpu::Recording& rec) {
      if (seg == at.segment) run.words(rec, at.readbacks[0], gpu::BumpCounterWords{1000, 0, 0, 0});
    };
    std::string e;
    const std::vector<UnitOutcome> outcomes = run.run(first, m->ctx, &e);
    ASSERT_FALSE(outcomes.empty()) << e;
    const Instantiated again = retry(first, outcomes, m->ctx);
    ASSERT_TRUE(again.instance) << again.error;
    const Unit& u = again.instance->units.back();
    EXPECT_EQ(fills_of(first.units[0], "pixels"), fill ? 1u : 0u);
    EXPECT_EQ(fills_of(u, "pixels"), 0u);
    std::uint32_t carried = 0;
    for (std::uint32_t s = 0; s < u.slots.size(); ++s)
      carried += u.graph.slots[s].carried && u.labels.slots[s].starts_with("d.ink");
    EXPECT_EQ(carried, 2u) << "both components";
    std::uint32_t textures = 0;
    for (std::uint32_t s = 0; s < u.slots.size(); ++s)
      if (u.graph.slots[s].carried) {
        textures += u.graph.slots[s].kind == gpu::SlotKind::Texture;
        EXPECT_FALSE(lifetime_fills(u).contains(s)) << u.labels.slots[s];
      }
    EXPECT_GT(textures, 0u);
    run.before = nullptr;
    EXPECT_FALSE(run.run(*again.instance, m->ctx, &e).empty()) << e;
    run.release();
    Model fit, replay;
    fit.whole = true;
    fit.execute(first);
    replay.execute(first, at.segment + 1);
    replay.execute(*again.instance);
    EXPECT_EQ(replay.result, fit.result);
  }
}

}  // namespace
}  // namespace palladion::graph
