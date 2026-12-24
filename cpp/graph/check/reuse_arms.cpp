// graph-check's part 2 arms (reuse_arms.h).
#include "reuse_arms.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <numeric>
#include <set>

#include "exact.h"
#include "kinds.h"
#include "palladion/graph/key.h"

namespace palladion::graph::check {

namespace {

using reuse::Answered;
using reuse::Bench;
using reuse::Flight;
using reuse::Subject;
using reuse::Tuning;

// Small: every subset, state, member and form multiplies, and what is compared is a pointwise chain's words.
constexpr std::uint32_t kSide = 64;
const CheckFrame kFrame{kSide, kSide};

double ms_since(std::chrono::steady_clock::time_point t) {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
}

/// A bench over `w` whose preset is `preview` at the arms' size.
Bench bench_of(const ReuseWorld& w) {
  Bench b = w.bench;
  b.preset = [registry = w.registry, device = b.device](const Tuning& extra, std::string* e) -> std::optional<ResolvedPreset> {
    std::optional<schema::PresetT> p = builtin_preset("preview", *registry);
    if (!p) return std::nullopt;
    p->settings->output_width = kSide;
    p->settings->output_height = kSide;
    p->settings->shutter_steps = 1;
    for (const auto& [name, value] : extra) {
      auto t = std::make_unique<schema::TuningEntryT>();
      t->name = name;
      t->value = value;
      p->tuning->entries.push_back(std::move(t));
    }
    return resolve_preset(*p, *registry, device->deviceClass(), device->facts(), e);
  };
  return b;
}

/// The graphs an arm runs, at addresses that stay.
struct Graphs {
  std::deque<Graph> held;
  Subject add(std::string name, BuildResult b) {
    EXPECT_TRUE(b.graph) << name << ": " << (b.errors.empty() ? std::string() : b.errors[0].to_string());
    Subject s;
    s.name = std::move(name);
    if (!b.graph) return s;
    held.push_back(std::move(*b.graph));
    s.graph = &held.back();
    s.data = &kFrame;
    return s;
  }
};

BuildResult encoded(GraphBuilder& b, NodeRef picture) {
  b.picture(picture);
  b.root(RootKind::Output, b.add("g.encode", {}, {{Input::of(picture)}}));
  return b.build();
}

/// The fusion arm's chain `n` over g.source at `seed`, its links the kinds `form` fuses; `load` for a link that takes one.
BuildResult chain_frame(const RegistrySnapshot& r, const FusedForm& form, const Chain& of, std::uint32_t seed,
                        std::uint32_t load = 0) {
  GraphBuilder b(r);
  NodeRef last = b.add("g.source", {Value::u32(seed)});
  const std::vector<std::array<float, 8>> p = chain_params(of, seed);
  for (std::size_t l = 0; l < form.chain.size(); ++l) {
    Params params{Value::f32s(p[l])};
    if (r.kind(form.chain[l].kind)->params.size() > 1) params.push_back(Value::u32(load));
    last = b.add(form.chain[l].kind, params, {{Input::of(last)}});
  }
  return encoded(b, last);
}

const FusedForm* fused_form(const RegistrySnapshot& r, const std::string& id) {
  for (const FusedForm* f : r.fused_forms())
    if (f->id == id) return f;
  return nullptr;
}

/// A picture of the arms' size computed here, `texel(x, y)` its four words.
template <class F>
std::vector<std::uint8_t> model(F texel) {
  std::vector<std::uint8_t> out(std::size_t(kSide) * kSide * 16);
  for (std::uint32_t y = 0; y < kSide; ++y)
    for (std::uint32_t x = 0; x < kSide; ++x) {
      const std::array<float, 4> v = texel(x, y);
      std::memcpy(&out[(std::size_t(y) * kSide + x) * 16], v.data(), 16);
    }
  return out;
}

std::uint64_t words_apart(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) { return differing(a, b); }

void keep(std::vector<std::vector<std::uint8_t>>* captures, const std::vector<std::uint8_t>& picture) {
  if (captures) captures->push_back(picture);
}

/// F1 at its fit check's limit and past it: at the limit a kept product is elided; past it the request says beforehand
/// that it would not be (ProductRequest::elidable), the chain runs unfused, and the picture is the same, for `load` is
/// no part of the arithmetic.
void fit_side(const Bench& bench, std::vector<std::vector<std::uint8_t>>* captures) {
  const std::string id = "g.fuse.F1.shared";
  const FusedForm* form = fused_form(*bench.registry, id);
  ASSERT_TRUE(form);
  std::vector<std::uint8_t> at_limit;
  for (const std::uint32_t load : {kReuseLoadMost, kReuseLoadMost + 1}) {
    const bool fits = load <= kReuseLoadMost;
    Graphs g;
    const Subject s = g.add(id + " at load " + std::to_string(load), chain_frame(*bench.registry, *form, chains()[0], 1, load));
    ASSERT_TRUE(s.graph);
    gpu::Device& d = *bench.device;
    LocalResolver store(d, d.derivedBudget());
    store.policy = [](const ProductRequest&) { return Answer::Keep; };
    Flight f(bench, s, store);
    ASSERT_TRUE(f.run()) << f.error();
    EXPECT_EQ(f.takes(id), fits) << s.name;
    ASSERT_EQ(f.answered().size(), 1u) << s.name;
    EXPECT_EQ(f.answered()[0].elidable, fits) << s.name << ": what the resolver was told";
    EXPECT_EQ(f.answered()[0].elided, fits) << s.name;
    keep(captures, f.picture());
    if (fits) at_limit = f.picture();
    else if (bench.kernels) EXPECT_EQ(words_apart(at_limit, f.picture()), 0u) << s.name << ": differs from the fused frame";
  }
}

/// One product stored at two splits: by the split size, two keys; and by a capacity, one key, where the reader would
/// have cut the product otherwise than its publisher did.
void two_splits(const Bench& bench, std::vector<std::vector<std::uint8_t>>* captures) {
  std::string e;
  const std::optional<ResolvedPreset> preset = bench.preset({}, &e);
  ASSERT_TRUE(preset) << e;
  const CapacityId id{"g.part.records", "g.part.records", "records", preset->key};
  constexpr std::uint64_t kPicture = std::uint64_t(kSide) * kSide * 16;
  LocalCapacityTable larger;
  larger.learn(id, kSide * kSide + kSide * kSide * 3 / 8);  // 5.5 parts of a quarter of the picture
  Graphs g;
  const auto frame = [&](std::uint32_t seed, bool roomy) {
    GraphBuilder b(*bench.registry);
    const NodeRef records = b.add("g.part.records", {}, {{Input::of(b.add("g.source", {Value::u32(seed)}))}});
    Subject s = g.add("two splits, seed " + std::to_string(seed) + (roomy ? ", a larger capacity" : ""),
                      encoded(b, b.add("g.part.picture", {}, {{Input::of(records)}})));
    if (roomy) s.capacities = &larger;
    return s;
  };

  gpu::Device& d = *bench.device;
  struct Row {
    const char* name;
    std::uint64_t limit;
    bool publisher, reader;        // at the larger capacity
    std::uint32_t stored, wanted;  // parts
  };
  const Row rows[] = {{"one part", kPicture, false, false, 1, 1},
                      {"four parts", kPicture / 4, false, false, 4, 4},
                      {"six parts, a reader of four", kPicture / 4, true, false, 6, 4},
                      {"four parts, a reader of six", kPicture / 4, false, true, 4, 6}};
  const Subject first = frame(7, false);
  ASSERT_TRUE(first.graph);
  std::map<std::uint64_t, std::set<ir::Hash>> keys;  // the first row's product's, by the split size
  std::uint32_t seed = 7;
  for (const Row& row : rows) {
    // A picture of its own, and another frame between the two, so that a part nobody wrote or read never holds, from an
    // earlier frame in the same storage, the bytes it should have.
    const Tuning t{{"slot_bytes_limit", row.limit}};
    const Subject published = frame(seed, row.publisher), read = frame(seed, row.reader), other = frame(seed + 100, row.reader);
    ASSERT_TRUE(published.graph && read.graph && other.graph);
    LocalResolver store(d, d.derivedBudget()), none(d, d.derivedBudget());
    none.policy = [](const ProductRequest&) { return Answer::Keep; };
    Flight publisher(bench, published, store, t), between(bench, other, none, t), reader(bench, read, store, t);
    ASSERT_TRUE(publisher.run()) << row.name << ": " << publisher.error();
    ASSERT_TRUE(between.run()) << row.name << ": " << between.error();
    ASSERT_TRUE(reader.run()) << row.name << ": " << reader.error();
    ASSERT_EQ(publisher.answered().size(), 1u) << row.name;
    ASSERT_EQ(reader.answered().size(), 1u) << row.name;
    const Answered &p = publisher.answered()[0], &q = reader.answered()[0];
    EXPECT_EQ(p.answer, Answer::Publish) << row.name;
    EXPECT_EQ(q.answer, Answer::Read) << row.name << ": the reader made its own product (" << reader.made() << ")";
    EXPECT_FALSE(reader.makes(q.product)) << row.name;
    EXPECT_EQ(p.stored_split, std::vector<std::uint32_t>{row.stored}) << row.name;
    EXPECT_EQ(q.stored_split, std::vector<std::uint32_t>{row.stored}) << row.name;
    EXPECT_EQ(q.asked_split, std::vector<std::uint32_t>{row.wanted}) << row.name;
    EXPECT_TRUE(p.key == q.key) << row.name << ": one product, two keys";
    EXPECT_TRUE(p.key == reuse::key_of(bench, published, publisher, p.product)) << row.name;
    keys[row.limit].insert(reuse::key_of(bench, first, publisher, p.product));
    const std::vector<std::uint8_t> want = model([seed](std::uint32_t x, std::uint32_t y) { return source_texel(x, y, seed); });
    for (const Flight* f : {&publisher, &reader}) {
      keep(captures, f->picture());
      if (bench.kernels)
        EXPECT_EQ(words_apart(want, f->picture()), 0u)
            << row.name << (f == &reader ? ", the reader" : ", the publisher") << ": not the CPU's picture";
    }
    ++seed;
  }
  EXPECT_EQ(keys[kPicture].size(), 1u);
  EXPECT_EQ(keys[kPicture / 4].size(), 1u) << "a capacity moved the product's key";
  EXPECT_FALSE(keys[kPicture] == keys[kPicture / 4]) << "the split size is in the key (stored_layout)";
}

/// g.shapes.shared > g.blur.shared > g.warp > g.encode with the ids of all three demanded, over a store that keeps the
/// shared two, publishes each from a unit of its own, or has the frame's unit host them, or one alone: one picture and
/// one plane of ids each. The frame's unit draws a kept or a hosted one once, for both its products; one published from
/// its own unit it draws again for its ids. The shapes hosted with the blur in a unit of its own is a wish the instance
/// does not follow: that unit reads them, so they have one too.
void hosted_ids(const Exec& base, const ReuseWorld& w, std::vector<std::vector<std::uint8_t>>* captures) {
  Exec ex = base;
  ex.registry = w.registry;
  ex.pipelines = w.bench.pipelines;
  Run r;
  r.width = r.height = kSide;
  r.build = [](const RegistrySnapshot& reg) {
    GraphBuilder b(reg);
    const NodeRef shapes = b.add("g.shapes.shared", {Value::u32(5), Value::u32(16)});
    const NodeRef blur = b.add("g.blur.shared", {Value::f32(2.0f)}, {{Input::of(shapes)}});
    const NodeRef warp = b.add("g.warp", {Value::f32s(std::array<float, 4>{2.0f, -1.0f, 0.5f, -3.0f})}, {{Input::of(blur)}});
    b.picture(warp);
    b.root(RootKind::Output, b.add("g.encode", {}, {{Input::of(warp)}}));
    for (const NodeRef n : {shapes, blur, warp}) b.root(RootKind::Ids, n);
    return b.build();
  };
  std::vector<Capture> want;
  std::uint64_t passes = 0;
  const struct {
    const char* name;
    bool shapes_own, blur_own;  // Resolution::own_unit
    std::uint32_t producers;    // units before the frame's
  } hows[] = {{"kept", true, true, 0}, {"separate", true, true, 2}, {"hosted", false, false, 0}, {"the blur hosted", true, false, 1},
              {"the shapes hosted under a blur of its own", false, true, 2}};
  for (const auto& how : hows) {
    const std::string h = how.name;
    r.name = "ids, " + h;
    ex.policy = [h](const ProductRequest&) { return h == "kept" ? Answer::Keep : Answer::Publish; };
    std::vector<std::string> asked;  // the blur, then the shapes it reads
    ex.own_unit = [&](const ProductRequest& q) {
      asked.push_back(q.label);
      return asked.size() == 1 ? how.blur_own : how.shapes_own;
    };
    const Outcome o = execute(ex, r);
    ASSERT_EQ(o.error, "");
    EXPECT_EQ(asked.size(), 2u) << r.name;
    EXPECT_EQ(o.units, how.producers + 1) << r.name;
    // Both shared kinds are drawn once by the frame's unit in every form: hosted for the picture and the ids at once,
    // separate for the ids alone. A per-lifetime fill is a pass too, named for what it fills, and a stored product has none.
    if (!ex.lifetime_fill) {
      EXPECT_EQ(o.count(".shapes"), 1u) << r.name;
      EXPECT_EQ(o.count(".blur"), 1u) << r.name;
      if (h == "kept") passes = o.all_passes;
      EXPECT_EQ(o.all_passes, passes + how.producers) << r.name << ": the shared two are drawn again only where separate";
    }
    ASSERT_EQ(o.captures.size(), 4u) << r.name;
    for (std::size_t k = 0; k < 4; ++k) {
      const Capture& c = o.captures[k];
      EXPECT_EQ(c.bytes.size(), std::size_t(kSide) * kSide * (c.kind == RootKind::Ids ? 4 : 16)) << r.name << ", " << c.node;
      keep(captures, c.bytes);
      if (h == "kept" || !ex.kernels) continue;
      EXPECT_EQ(words_apart(want[k].bytes, c.bytes), 0u)
          << r.name << ": " << (c.kind == RootKind::Ids ? "the ids of " : "the picture, ") << c.node << ", differ from the kept frame's";
    }
    if (h == "kept") want = o.captures;
  }
}

// ---- Other frames ----------------------------------------------------------------------------------------------------

/// The seed of frame `g`'s source, where the frame `changed` has another.
std::uint32_t source_seed(std::int64_t g, std::int64_t changed) { return (g == changed ? 200 : 100) + std::uint32_t(g); }

/// The scene's frame `f`: its place "src" and the same place at the frames within kWindowReach, under g.window. Of the
/// frame `changed`, if any, the picture is another.
BuildResult window_frame(const RegistrySnapshot& r, std::int64_t f, std::int64_t changed = -1) {
  const SceneFrames scene{0, kWindowFrames};
  GraphBuilder b(r);
  std::map<std::int64_t, NodeRef> made;
  const std::function<NodeRef(std::int64_t)> place = [&](std::int64_t g) {
    if (const auto it = made.find(g); it != made.end()) return it->second;
    const std::int32_t at = std::int32_t(g - f);
    const NodeRef src = b.add("g.source", {Value::u32(source_seed(g, changed))}, {}, {}, at);
    return made[g] = b.add("g.src.shared", {Value::f32s(link_params("g.mad.h16", 70 + std::uint32_t(g)))}, {{Input::of(src)}}, "src", at);
  };
  const NodeRef host = place(f);
  std::vector<Input> frames;
  for (std::int32_t o = -kWindowReach; o <= kWindowReach; ++o)
    if (o) frames.push_back(Input::frame(scene, f, o, "src", place));
  return encoded(b, b.add("g.window", {}, {{Input::of(host)}, std::move(frames)}, "window"));
}

/// The picture window_frame(f, changed) has, computed here (exact.h's model of g.mad.h16, then reuse.slang's weights in
/// its order): each frame of the window known by its own seed and parameters, not by where the layer bound it.
std::vector<std::uint8_t> window_model(std::int64_t f, std::int64_t changed) {
  static const Chain place{"g.src.shared", {"g.mad.h16"}, "", ""};
  constexpr std::pair<std::int32_t, float> kWeights[] = {{0, 0.375f}, {-2, 0.0625f}, {-1, 0.1875f}, {1, 0.25f}, {2, 0.125f}};
  return model([&](std::uint32_t x, std::uint32_t y) {
    std::array<float, 4> v{};
    for (const auto& [o, weight] : kWeights) {
      const std::int64_t g = f + o;
      if (g < 0 || g >= kWindowFrames) continue;
      const std::array<float, 8> p = link_params("g.mad.h16", 70 + std::uint32_t(g));
      const std::array<float, 4> t = chain_texel(place, {&p, 1}, x, y, source_seed(g, changed));
      for (int c = 0; c < 4; ++c) {
        const float part = t[c] * weight;
        v[c] = o ? v[c] + part : part;
      }
    }
    return v;
  });
}

/// The scene's frames a frame's window reaches.
std::set<std::int64_t> window_of(std::int64_t f) {
  std::set<std::int64_t> out;
  for (std::int64_t g = std::max<std::int64_t>(0, f - kWindowReach); g <= std::min<std::int64_t>(kWindowFrames - 1, f + kWindowReach); ++g)
    out.insert(g);
  return out;
}

struct Scene {
  Graphs graphs;
  std::vector<Subject> frames;
  const RegistrySnapshot* registry = nullptr;
  std::vector<std::vector<std::uint8_t>> alone;  // each frame rendered with nothing stored
  std::vector<ir::Hash> frame_keys;
  std::map<std::pair<std::int64_t, std::string>, ir::Hash> product_keys;  // (frame, place), however it was reached
  std::uint32_t productions = 0, reads = 0;
};

/// `order` over a store of its own, each frame's graph built again; `in_flight`: every frame recorded, then submitted,
/// before any is delivered; `permitted`: the store permits each frame's unit to write what it publishes
/// (Resolution::own_unit), which it does unless the frame reads what an undelivered one made.
void run_shard(const Bench& bench, Scene& scene, const std::string& name, const std::vector<std::int64_t>& order,
               bool in_flight, std::vector<std::vector<std::uint8_t>>* captures, bool permitted = false) {
  SCOPED_TRACE(name);
  gpu::Device& d = *bench.device;
  LocalResolver store(d, d.derivedBudget());
  store.own_unit = [permitted](const ProductRequest&) { return !permitted; };
  reuse::Gate gate;
  std::vector<Subject> built;
  for (const std::int64_t f : order) {
    built.push_back(scene.graphs.add("frame " + std::to_string(f), window_frame(*scene.registry, f)));
    ASSERT_TRUE(built.back().graph);
  }
  std::deque<Flight> flights;
  struct Open {
    reuse::Gate& g;
    ~Open() { g.open(); }
  } open{gate};
  if (in_flight) {
    // Everything has its room and is recorded before the gate closes: nothing behind it asks for memory.
    for (const Subject& s : built) {
      Flight& x = flights.emplace_back(bench, s, store);
      ASSERT_TRUE(x.instantiate() && x.takeRoom() && x.recordUnits()) << x.error();
    }
    for (Flight& x : flights) ASSERT_TRUE(x.submit(bench.submit_waits ? nullptr : &gate)) << x.error();
    gate.open();
    for (Flight& x : flights) ASSERT_TRUE(x.land()) << x.error();
    EXPECT_FALSE(gate.expired()) << "the gate held the frames past its bound and opened by itself";
  } else {
    for (const Subject& s : built) {
      Flight& x = flights.emplace_back(bench, s, store);
      ASSERT_TRUE(x.run()) << x.error();
    }
  }
  std::set<std::int64_t> reached, produced;
  std::size_t productions = 0, reads = 0;
  for (std::size_t i = 0; i < order.size(); ++i) {
    const std::int64_t f = order[i];
    const Flight& x = flights[i];
    const std::string at = "frame " + std::to_string(f);
    const std::set<std::int64_t> window = window_of(f);
    reached.insert(window.begin(), window.end());
    std::set<std::int64_t> asked;
    const bool hosts = permitted && (!in_flight || !x.count(Answer::Read));
    for (const Answered& a : x.answered()) {
      EXPECT_EQ(a.hosted, hosts && a.answer == Answer::Publish) << at << ", frame " << f + a.frame << "'s product";
      const std::int64_t g = f + a.frame;
      EXPECT_TRUE(asked.insert(g).second) << at << " asked for frame " << g << " twice";
      EXPECT_EQ(a.place, "src") << at;
      const bool made = x.makes(a.product);
      if (produced.count(g)) {
        EXPECT_EQ(a.answer, Answer::Read) << at << ", frame " << g << "'s product, which the store held";
        EXPECT_FALSE(made) << at << " made frame " << g << "'s product, which the store held";
        ++reads;
      } else {
        EXPECT_EQ(a.answer, Answer::Publish) << at << ", frame " << g << "'s product, which nothing had made";
        EXPECT_TRUE(made) << at;
        produced.insert(g);
        ++productions;
      }
      const auto [k, first] = scene.product_keys.try_emplace({g, a.place}, a.key);
      EXPECT_TRUE(first || k->second == a.key) << at << ": frame " << g << "'s product has another key here";
    }
    EXPECT_EQ(asked, window) << at << ": its window, as the scene has it";
    if (in_flight)
      for (const reuse::BoundRead& r : x.reads()) {
        EXPECT_EQ(r.at_record, gpu::ProductState::Producing) << at;
        EXPECT_EQ(r.at_submit, bench.submit_waits ? gpu::ProductState::Complete : gpu::ProductState::Producing) << at;
      }
    EXPECT_TRUE(frame_key(*built[i].graph) == scene.frame_keys[std::size_t(f)]) << at << ": built again, it has another key";
    keep(captures, x.picture());
    if (bench.kernels) EXPECT_EQ(words_apart(scene.alone[std::size_t(f)], x.picture()), 0u) << at << ": other bytes than rendered alone";
  }
  EXPECT_EQ(productions, reached.size()) << "one production of every frame the shard reaches";
  scene.productions += std::uint32_t(productions);
  scene.reads += std::uint32_t(reads);
}

}  // namespace

void reuse_arm(const Exec& base, bool submit_waits, std::vector<std::vector<std::uint8_t>>* captures) {
  const auto begun = std::chrono::steady_clock::now();
  std::string error;
  const ReuseWorld w = reuse_world(base, submit_waits, &error);
  ASSERT_TRUE(w.bench.pipelines) << error;
  const Bench bench = bench_of(w);
  Graphs graphs;
  std::vector<reuse::Case> cases;
  for (std::size_t n = 0; n < chains().size(); ++n) {
    const std::string id = chains()[n].fused + ".shared";
    const FusedForm* form = fused_form(*w.registry, id);
    ASSERT_TRUE(form) << id;
    cases.push_back({id, graphs.add(id, chain_frame(*w.registry, *form, chains()[n], 1)),
                     graphs.add(id + ", the other frame", chain_frame(*w.registry, *form, chains()[n], 2))});
    ASSERT_TRUE(cases.back().frame.graph && cases.back().other.graph) << id;
  }
  reuse::Compared c = reuse::compare_forms(bench, cases);
  for (const std::string& f : c.failures) ADD_FAILURE() << f;
  for (const std::string& l : c.lines) std::printf("graph-check reuse %s\n", l.c_str());
  if (captures) captures->insert(captures->end(), c.pictures.begin(), c.pictures.end());
  fit_side(bench, captures);
  two_splits(bench, captures);
  hosted_ids(base, w, captures);
  std::printf("graph-check reuse: %u frames over %zu fused forms; products read %u, published %u, kept %u; the arm %.0f ms\n",
              c.frames, cases.size(), c.read, c.published, c.kept, ms_since(begun));
}

void other_frames_arm(const Exec& base, bool submit_waits, std::vector<std::vector<std::uint8_t>>* captures) {
  const auto begun = std::chrono::steady_clock::now();
  std::string error;
  const ReuseWorld w = reuse_world(base, submit_waits, &error);
  ASSERT_TRUE(w.bench.pipelines) << error;
  const Bench bench = bench_of(w);
  gpu::Device& d = *bench.device;
  Scene scene;
  scene.registry = w.registry.get();
  // Every frame rendered alone, and again with each neighbour in turn another picture: each the CPU's picture word for
  // word, so every neighbour is read, in its own place. The host is the same, so only the neighbour can move the frame's
  // key.
  const auto alone = [&](const Subject& s, std::int64_t f, std::int64_t changed) -> std::vector<std::uint8_t> {
    LocalResolver none(d, d.derivedBudget());
    none.policy = [](const ProductRequest&) { return Answer::Keep; };
    Flight x(bench, s, none);
    EXPECT_TRUE(x.run()) << x.error();
    EXPECT_EQ(x.count(Answer::Keep), window_of(f).size()) << s.name;
    if (bench.kernels) EXPECT_EQ(words_apart(window_model(f, changed), x.picture()), 0u) << s.name << ": not the CPU's picture";
    keep(captures, x.picture());
    return x.picture();
  };
  for (std::int64_t f = 0; f < kWindowFrames; ++f) {
    scene.frames.push_back(scene.graphs.add("frame " + std::to_string(f), window_frame(*w.registry, f)));
    ASSERT_TRUE(scene.frames.back().graph);
    scene.frame_keys.push_back(frame_key(*scene.frames.back().graph));
    scene.alone.push_back(alone(scene.frames.back(), f, -1));
    ASSERT_FALSE(scene.alone.back().empty());
    std::set<ir::Hash> keys{scene.frame_keys.back()};
    for (const std::int64_t g : window_of(f)) {
      if (g == f) continue;
      const std::string name = "frame " + std::to_string(f) + " with another frame " + std::to_string(g);
      const Subject s = scene.graphs.add(name, window_frame(*w.registry, f, g));
      ASSERT_TRUE(s.graph);
      EXPECT_TRUE(keys.insert(frame_key(*s.graph)).second) << name << ": a neighbour's change left the key as it was";
      const std::vector<std::uint8_t> other = alone(s, f, g);
      if (bench.kernels) EXPECT_GT(words_apart(scene.alone.back(), other), 0u) << name << ": the picture does not hold that neighbour";
    }
    for (std::int64_t g = 0; g < f; ++g) {
      EXPECT_FALSE(scene.frame_keys[std::size_t(g)] == scene.frame_keys.back()) << "frames " << g << " and " << f;
      if (bench.kernels) EXPECT_GT(words_apart(scene.alone[std::size_t(g)], scene.alone.back()), 0u) << "frames " << g << " and " << f;
    }
  }
  std::vector<std::int64_t> in_order(kWindowFrames);
  std::iota(in_order.begin(), in_order.end(), 0);
  run_shard(bench, scene, "in order, all in flight", in_order, true, captures);
  run_shard(bench, scene, "shuffled", {3, 0, 5, 1, 4, 2}, false, captures);
  run_shard(bench, scene, "in order, all in flight, hosting permitted", in_order, true, captures, true);
  run_shard(bench, scene, "shuffled, hosting permitted", {3, 0, 5, 1, 4, 2}, false, captures, true);
  for (std::int64_t cut = 1; cut < kWindowFrames; ++cut)
    for (const bool second : {false, true})
      run_shard(bench, scene, std::string(second ? "the second" : "the first") + " of two shards split at frame " + std::to_string(cut),
                second ? std::vector<std::int64_t>(in_order.begin() + cut, in_order.end())
                       : std::vector<std::int64_t>(in_order.begin(), in_order.begin() + cut),
                false, captures);
  EXPECT_EQ(scene.product_keys.size(), kWindowFrames) << "one key a frame's place";

  // The control: frame 3 reading frame 0's product, which its window does not reach, in frame 2's place.
  {
    LocalResolver store(d, d.derivedBudget());
    reuse::Substitute stale(store);
    Flight first(bench, scene.frames[2], store), f(bench, scene.frames[3], stale);
    ASSERT_TRUE(first.run()) << first.error();
    const std::shared_ptr<gpu::Product> wrong = store.find(scene.product_keys.at({0, "src"}));
    ASSERT_TRUE(wrong);
    stale.lies[scene.product_keys.at({2, "src"})] = {Answer::Read, wrong, {}};
    ASSERT_TRUE(f.run()) << f.error();
    EXPECT_EQ(f.count(Answer::Read), 4u) << "frames 1 to 4 of its window, which frame 2 left in the store";
    EXPECT_EQ(f.count(Answer::Publish), 1u);
    if (bench.kernels)
      EXPECT_GT(words_apart(scene.alone[3], f.picture()), 0u) << "another frame's product in a neighbour's place left the picture as it was";
  }
  std::printf("graph-check other frames: %u frames, window %d, in order with all in flight%s and shuffled, "
              "each also with hosting permitted, and in two shards "
              "at each of %u boundaries: products made %u, read %u; the arm %.0f ms\n", kWindowFrames, kWindowReach,
              submit_waits ? " (delivered as submitted: submit waits here)" : "", kWindowFrames - 1, scene.productions, scene.reads,
              ms_since(begun));
}

}  // namespace palladion::graph::check
