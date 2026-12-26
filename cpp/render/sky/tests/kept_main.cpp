// pld-lit-kept (study 16, a trial): a film's frames as a master draws them, but that a pixel whose surface two pictures of the
// film at stated frames (keys) show alike takes its colour from them. The rest is lit and shaded as ever.
//
//   pld-lit-kept PACKAGE OUT FIRST-LAST[/EVERY]
//       OUT.jsonl: a line a frame, as pld-lit-film's, and the pixels taken by level; a line a key. EVERY: runs of 12.
//   PLD_LEVELS=16,8,4  the distances of the keys, the coarse first; "none": today's frame
//   PLD_MASK=1         what is taken is neither lit nor shaded (0: it is, and the pictures are put together after it)
//   PLD_KEY_SIZE=2     the keys' sides, in the picture's     PLD_KEY_RAYS=fine|frame
//   PLD_SHARP=0|1      by sixteen texels                     PLD_THRESHOLD=2   PLD_SHOW=1: what is taken in green
//   PLD_PICTURES=DIR   writes DIR/N.ppm                      PLD_RAYS=fine|frame, PLD_VIEWS=each: for a picture to compare with
//   PLD_STEPS, PLD_SIZE, PLD_WARM, PLD_COUNT=1
#include <cmath>
#include <chrono>
#include <fstream>
#include <iostream>
#include <map>

#include "../src/frame.h"
#include "palladion/ir/container.h"
#include "palladion/render/shadows/shadows.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"
#include "world.h"

namespace palladion::render::sky::test {
namespace {
std::vector<std::string> args;
using Clock = std::chrono::steady_clock;
constexpr U kMostKeys = 16, kMostLevels = 7;

struct KeepFrame {  // study_keep.slang's Keep
  view3d::SurfaceCamera camera;
  U width, height, draws, chunks_at, matrices_at, sharp;
  float threshold, least;
  float level[8][4];
  KeyPlace key[kMostKeys];
};
struct KeepPush { A f, k, s, colour_a, plane_a, colour_b, plane_b, kept; U level, a, b, first; };
struct MaskPush { A rest, out_rest, k, s, more, kept, out_k, out_s, out_more; U width, height, room, pad; };
struct MergePush { A store, out_store, kept, ow, light, edge, out_ow, out_light, out_edge; U width, height, room, show; };
struct CarryPush { A bytes, k, s, ow, light, colour, plane; U width, height; };
struct CountPush { A words, k, kept; U width, height; };
static_assert(sizeof(KeepPush) == check::push::study_keep::g::size && sizeof(MaskPush) == check::push::study_keep::m::size && sizeof(MergePush) == check::push::study_keep::n::size);
static_assert(sizeof(CarryPush) == check::push::study_keep::c::size && sizeof(CountPush) == check::push::study_keep::h::size);

struct Key {
  std::vector<std::uint8_t> bytes;  // 16 a pixel
  U width = 0, height = 0;
  std::shared_ptr<const scene::FrameDescription> of;
};
struct Trial {
  std::vector<std::int64_t> levels;
  std::int64_t last = 0;
  U width = 1920, height = 1080, key_size = 1, nonce = 0;
  bool sharp = false, show = false, mask = true, count = false;
  float threshold = 2;
  std::map<std::int64_t, Key> keys;
  // Of a frame: its keys, and by level which two.
  std::vector<std::int64_t> keys_of(std::int64_t f, std::vector<std::array<U, 2>>* pairs = nullptr) const {
    std::vector<std::int64_t> all;
    const auto place = [&](std::int64_t k) {
      const auto it = std::ranges::find(all, k);
      if (it != all.end()) return U(it - all.begin());
      all.push_back(k);
      return U(all.size() - 1);
    };
    for (const std::int64_t L : levels) {
      const std::int64_t a = f / L * L, b = f == a ? a : std::min(a + L, last);
      const U i = place(a), j = place(b);
      if (pairs) pairs->push_back({i, j});
    }
    return all;
  }
};

constexpr char kKey[] = "study.key", kKept[] = "study.kept", kMask[] = "study.mask", kMerge[] = "study.merge", kTake[] = "study.take";
constexpr char kKeyForm[] = "study.key.v1", kKeptForm[] = "study.kept.v1", kTakeForm[] = "study.take.v1";

using D3 = std::array<double, 3>;
D3 cross(const D3& a, const D3& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
double dot(const D3& a, const D3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
struct Space {
  D3 c[3], at;
  explicit Space(const scene::Pose& p) {
    for (int k = 0; k < 3; ++k) for (int r = 0; r < 3; ++r) c[k][r] = p.turn[4 * k + r];
    for (int r = 0; r < 3; ++r) at[r] = p.at[r];
  }
};
// From where a thing's points are in one frame's space to where the same points are in another's: three rows of four.
void carry(const Space& a, const D3& oa, const Space& b, const D3& ob, float (*m)[4]) {
  const D3 x = cross(a.c[1], a.c[2]), y = cross(a.c[2], a.c[0]), z = cross(a.c[0], a.c[1]);
  const double whole = dot(a.c[0], x);
  D3 from{oa[0] - a.at[0], oa[1] - a.at[1], oa[2] - a.at[2]};
  for (int r = 0; r < 3; ++r) {
    double at = b.at[r] - ob[r];
    for (int k = 0; k < 3; ++k) {
      const double v = (b.c[0][r] * x[k] + b.c[1][r] * y[k] + b.c[2][r] * z[k]) / whole;
      m[r][k] = float(v), at += v * from[k];
    }
    m[r][3] = float(at);
  }
}
struct Which { U entity, ordinal; auto operator<=>(const Which&) const = default; };
std::map<Which, U> names(const scene::Scene3& s) {
  std::map<Which, U> out;
  std::map<U, U> had;
  s.each_draw([&](U i, const scene::Draw3& d) { out[{d.entity, had[d.entity]++}] = i; });
  return out;
}
D3 origin_of(const scene::Scene3& s) { return {s.origin[0], s.origin[1], s.origin[2]}; }

Component texture(const char* name, gpu::Format format) {
  Component c;
  c.name = name, c.format = format, c.usage = gpu::kTexSampled | gpu::kTexStorage | gpu::kTexCopySrc;
  return c;
}
ParamDecl word(const char* name, bool shape = false) {
  ParamDecl p;
  p.name = name, p.type = ParamType::U32, p.shape = shape;
  return p;
}
PortDecl port(const char* name, bool list = false) {
  PortDecl p;
  p.name = name, p.list = list, p.optional = list;
  return p;
}
using enum gpu::Access;
constexpr U cs = gpu::kStageCompute, cp = gpu::kStageCopy;

void add(Registry& r, NodeKind k, Implementation i) {
  std::string why;
  i.kind = k.id, i.classes = {gpu::DeviceClass::VulkanCore};
  const std::string id = k.id, member = i.id;
  ASSERT_TRUE(r.add_kind(std::move(k), &why)) << why;
  ASSERT_TRUE(r.add_implementation(std::move(i), &why)) << why;
  ASSERT_TRUE(r.prefer(id, gpu::DeviceClass::VulkanCore, {member}, &why)) << why;
}
U groups(U n) { return (n + 7) / 8; }

void register_trial(Registry& r, std::shared_ptr<Trial> t) {
  std::string why;
  ASSERT_TRUE(r.add_form({kKeyForm, {texture("colour", gpu::Format::RGBA16Float), texture("plane", gpu::Format::RG32Uint)}, ""}, &why)) << why;
  ASSERT_TRUE(r.add_form({kKeptForm, {texture("kept", gpu::Format::RGBA16Float)}, ""}, &why)) << why;
  Component words;
  words.name = "words", words.kind = gpu::SlotKind::Bytes, words.record_bytes = 16, words.memory = gpu::Memory::Readback;
  ASSERT_TRUE(r.add_form({kTakeForm, {words}, ""}, &why)) << why;
  const auto module = check::study_keep();
  const auto pipeline = [&](const char* entry) { return gpu::ComputePipelineDesc{module, entry, std::string("study.") + entry}; };

  {  // A key's picture, from the frame that drew it.
    NodeKind k;
    k.id = kKey, k.stage = Stage::Data, k.params = {word("frame"), word("width", true), word("height", true), word("nonce")}, k.reuse = Reuse::Shared;
    k.output = [](const TypeArgs& a) {
      ProductType p{Domain::Data, Structure::PerPixel, Coverage::None, {}};
      p.raster.grid = Grid::extent(a.params[1].u, a.params[2].u);
      return p;
    };
    Implementation i;
    i.id = "store", i.forms = {kKeyForm, "", {}};
    i.exec.modules = {module}, i.exec.pipelines = {pipeline("csStore")};
    i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.cpu = true;
      f.slots = {{"bytes", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
      PassTemplate p;
      p.name = "study.store", p.uses = {{SlotRef::own(0), Read, cs}, {SlotRef::output(Port::Main, 0), Write, cs}, {SlotRef::output(Port::Main, 1), Write, cs}};
      f.passes = {p};
      return f;
    };
    i.exec.outputs = [](const SizeContext&) { return std::vector<std::vector<A>>{{0, 0}}; };
    i.exec.sizes = [](const SizeContext& c) { Sizes s; s.slots = {A(c.width) * c.height * 16}; return s; };
    i.exec.cpu = [t](const CpuContext& c) {
      const Key& key = t->keys.at(std::int64_t(c.nodes[0]->params[0].u));
      std::memcpy(c.stream[0].data(), key.bytes.data(), key.bytes.size());
    };
    i.exec.record = [](RecordContext& c) {
      auto* e = c.open();
      if (!e) return;
      CarryPush p{};
      p.bytes = e->address(c.uses[0][0]), p.colour = e->handle(c.uses[1][0]), p.plane = e->handle(c.uses[2][0]), p.width = c.width, p.height = c.height;
      e->dispatch(c.pipelines[0], &p, sizeof p, groups(c.width), groups(c.height));
      e->end();
    };
    ASSERT_NO_FATAL_FAILURE(add(r, std::move(k), std::move(i)));
  }
  {  // Which pixels are taken, with their colour.
    NodeKind k;
    k.id = kKept, k.stage = Stage::Data, k.inputs = {port("seen"), port("keys", true)};
    k.params = {word("frame"), word("step"), word("levels", true), word("pairs", true), word("count", true), word("nonce")};
    k.output = as_port(0);
    Implementation i;
    i.id = "keep", i.forms = {kKeptForm, "", {{view3d::kSurfacesForm, view3d::kDrawnForm}, {kKeyForm}}};
    i.exec.modules = {module}, i.exec.pipelines = {pipeline("csKeep"), pipeline("csCount")};
    i.exec.plan = [](std::span<const NodeShape> n, const PlanContext&) {
      Fragment f;
      f.cpu = true;
      f.slots = {{"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"counts"}, {"taken", gpu::SlotKind::Bytes, gpu::Memory::Readback}};
      const U levels = n[0].param("levels")->u, pairs = n[0].param("pairs")->u;
      for (U l = 0; l < levels; ++l) {
        PassTemplate p;
        p.name = "study.keep " + std::to_string(l);
        p.uses = {{SlotRef::own(0), Read, cs}, {SlotRef::input(0, 0, view3d::SurfacesK), Read, cs}, {SlotRef::input(0, 0, view3d::SurfacesS), Read, cs}, {SlotRef::output(), l ? ReadWrite : Write, cs}};
        const std::int32_t a = pairs >> 8 * l & 15, b = pairs >> (8 * l + 4) & 15;
        for (const std::int32_t of : {a, b}) if (of != b || a != b || p.uses.size() == 4) for (U c = 0; c < 2; ++c) p.uses.push_back({SlotRef::input(1, of, c), Read, cs});
        f.passes.push_back(std::move(p));
      }
      if (n[0].param("count")->u) {
        PassTemplate z, p, q;
        z.name = "study.count", z.kind = gpu::PassKind::Fill, z.uses = {{SlotRef::own(1), Write, cp}};
        p.name = "study.count", p.uses = {{SlotRef::own(1), ReadWrite, cs}, {SlotRef::input(0, 0, view3d::SurfacesK), Read, cs}, {SlotRef::output(), Read, cs}};
        q.name = "study.count", q.kind = gpu::PassKind::Copy, q.uses = {{SlotRef::own(1), Read, cp}, {SlotRef::own(2), Write, cp}};
        f.passes.insert(f.passes.end(), {z, p, q});
      }
      return f;
    };
    i.exec.outputs = [](const SizeContext&) { return std::vector<std::vector<A>>{{0}}; };
    i.exec.sizes = [t](const SizeContext& c) {
      const auto& d = *regions::FrameContext::from(c.frame).description;
      Sizes s;
      const A chunks = view3d::chunk_draws(*regions::FrameContext::from(c.frame).producers.view).size();
      s.slots = {sizeof(KeepFrame) + 4 * ((chunks + 3) / 4 * 4) + A(d.scene3->draw_count + 1) * 48 * std::max<std::size_t>(c.nodes[0]->inputs.at(1).size(), 1), 48, 48};
      return s;
    };
    i.exec.cpu = [t](const CpuContext& c) {
      const auto& frame = regions::FrameContext::from(c.frame);
      const auto& d = *frame.description;
      const auto& s = *d.scene3;
      const auto& view = *frame.producers.view;
      const auto& p = c.nodes[0]->params;
      const std::int64_t f = std::int64_t(p[0].u);
      const U step = p[1].u;
      std::vector<std::array<U, 2>> pairs;
      const auto keys = t->keys_of(f, &pairs);
      const auto chunks = view3d::chunk_draws(view);
      auto of = std::make_unique<KeepFrame>();
      std::memset(of.get(), 0, sizeof *of);
      const auto& cameras = d.view->steps;
      of->camera = view3d::surface_camera(cameras[std::min<std::size_t>(step, cameras.size() - 1)], view.width, view.height, (c.width - view.width) / 2);
      of->width = c.width, of->height = c.height, of->draws = s.draw_count, of->sharp = t->sharp, of->threshold = t->threshold, of->least = .25f;
      of->chunks_at = sizeof(KeepFrame) / 4, of->matrices_at = of->chunks_at + U((chunks.size() + 3) / 4 * 4);
      // Both views are lit as at the shutter's middle.
      for (std::size_t l = 0; l < pairs.size(); ++l) {
        const double a = double(keys[pairs[l][0]]), b = double(keys[pairs[l][1]]);
        of->level[l][0] = b > a ? float(std::clamp((double(f) + .25 - a) / (b - a), 0., 1.)) : 0.f;
      }
      auto* out = reinterpret_cast<std::uint8_t*>(c.stream[0].data());
      std::memcpy(out + 4 * of->chunks_at, chunks.data(), 4 * chunks.size());
      auto* m = reinterpret_cast<float (*)[4]>(out + 4 * of->matrices_at);
      const auto mine = names(s);
      for (std::size_t k = 0; k < keys.size(); ++k) {
        const Key& key = t->keys.at(keys[k]);
        const auto& theirs = *key.of->scene3;
        const auto camera = view3d::surface_camera(key.of->view->steps.at(0), key.width, key.height);
        of->key[k] = place_of(camera);
        std::vector<float> rows(12 * (s.draw_count + 1), 0.f);
        const auto all = names(theirs);
        std::vector<std::int32_t> where(s.draw_count, -1);
        for (const auto& [name, i] : mine)
          if (const auto it = all.find(name); it != all.end()) where[i] = std::int32_t(it->second);
        bool copies_go = false;
        s.each_draw([&](U i, const scene::Draw3& a) {
          if (a.copied) copies_go |= scene::rows_move(a) || !(a.model.at(0) == a.model.at(a.model.size() - 1));
          if (where[i] < 0) return;
          const scene::Draw3& b = theirs.draw(U(where[i]));
          if (a.kind != b.kind || a.mesh != b.mesh) return;
          carry(Space(a.model.at(std::min<std::size_t>(step, a.model.size() - 1))), origin_of(s), Space(b.model.at(0)), origin_of(theirs), reinterpret_cast<float (*)[4]>(rows.data() + 12 * i));
        });
        if (!copies_go) {
          scene::Pose still{};
          for (int x = 0; x < 3; ++x) still.turn[5 * x] = 1;
          const Space rest(still);
          carry(rest, origin_of(s), rest, origin_of(theirs), reinterpret_cast<float (*)[4]>(rows.data() + 12 * s.draw_count));
        }
        std::memcpy(m + 3 * (s.draw_count + 1) * k, rows.data(), rows.size() * 4);
      }
      std::memcpy(out, of.get(), sizeof *of);
    };
    i.exec.record = [](RecordContext& c) {
      const auto& n = *c.nodes[0];
      const U levels = n.params[2].u;
      if (c.template_index >= levels) {
        const U k = c.template_index - levels;
        if (k == 0) return void(c.list.fill(c.pass, 0, 48, 0));
        if (k == 2) return void(c.list.copy(c.pass, 0, 0, 48));
        auto* e = c.open();
        if (!e) return;
        CountPush p{e->address(c.uses[0][0]), e->handle(c.uses[1][0]), e->handle(c.uses[2][0]), c.width, c.height};
        e->dispatch(c.pipelines[1], &p, sizeof p, groups(c.width), groups(c.height));
        return void(e->end());
      }
      auto* e = c.open();
      if (!e) return;
      const U l = c.template_index, a = n.params[3].u >> 8 * l & 15, b = n.params[3].u >> (8 * l + 4) & 15;
      KeepPush p{};
      p.f = e->address(c.uses[0][0]), p.k = e->handle(c.uses[1][0]), p.s = e->handle(c.uses[2][0]), p.kept = e->handle(c.uses[3][0]);
      p.colour_a = e->handle(c.uses[4][0]), p.plane_a = e->handle(c.uses[5][0]);
      const U other = a == b ? 4 : 6;
      p.colour_b = e->handle(c.uses[other][0]), p.plane_b = e->handle(c.uses[other + 1][0]);
      p.level = l, p.a = a, p.b = b, p.first = l == 0;
      e->dispatch(c.pipelines[0], &p, sizeof p, groups(c.width), groups(c.height));
      e->end();
    };
    ASSERT_NO_FATAL_FAILURE(add(r, std::move(k), std::move(i)));
  }
  {  // The surfaces that are left.
    NodeKind k;
    k.id = kMask, k.stage = Stage::Data, k.inputs = {port("seen"), port("kept")}, k.output = as_port(0);
    Implementation i;
    i.id = "mask", i.forms = {view3d::kSurfacesForm, "", {{view3d::kSurfacesForm, view3d::kDrawnForm}, {kKeptForm}}};
    i.exec.modules = {module}, i.exec.pipelines = {pipeline("csMask")};
    i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      PassTemplate p;
      p.name = "study.mask";
      for (U c = 0; c < 4; ++c) p.uses.push_back({SlotRef::input(0, 0, c), Read, cs});
      p.uses.push_back({SlotRef::input(1), Read, cs});
      for (U c = 0; c < 4; ++c) p.uses.push_back({SlotRef::output(Port::Main, c), Write, cs});
      f.passes = {p};
      return f;
    };
    i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{0, 0, 0, A(c.width) * c.height / 2 * 16}}; };
    i.exec.sizes = [](const SizeContext&) { return Sizes{}; };
    i.exec.record = [](RecordContext& c) {
      auto* e = c.open();
      if (!e) return;
      const auto h = [&](U u) { return e->handle(c.uses[u][0]); };
      MaskPush p{e->address(c.uses[3][0]), e->address(c.uses[8][0]), h(0), h(1), h(2), h(4), h(5), h(6), h(7), c.width, c.height, c.width * c.height / 2, 0};
      e->dispatch(c.pipelines[0], &p, sizeof p, groups(c.width), groups(c.height));
      e->end();
    };
    ASSERT_NO_FATAL_FAILURE(add(r, std::move(k), std::move(i)));
  }
  {  // Both together.
    NodeKind k;
    k.id = kMerge, k.stage = Stage::Data, k.inputs = {port("kept"), port("lit")}, k.output = as_port(1);
    k.params = {word("nonce")};
    Implementation i;
    i.id = "merge", i.forms = {kStoredView, "", {{kKeptForm}, {kStoredView}}};
    i.exec.modules = {module}, i.exec.pipelines = {pipeline("csMerge")};
    i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      PassTemplate p;
      p.name = "study.merge";
      p.uses.push_back({SlotRef::input(0), Read, cs});
      for (U c = 0; c < 4; ++c) p.uses.push_back({SlotRef::input(1, 0, c), Read, cs});
      for (U c = 0; c < 4; ++c) p.uses.push_back({SlotRef::output(Port::Main, c), Write, cs});
      f.passes = {p};
      return f;
    };
    i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{0, 0, 0, A(c.width) * c.height / 2 * 64}}; };
    i.exec.sizes = [](const SizeContext&) { return Sizes{}; };
    i.exec.record = [t](RecordContext& c) {
      auto* e = c.open();
      if (!e) return;
      const auto h = [&](U u) { return e->handle(c.uses[u][0]); };
      MergePush p{e->address(c.uses[4][0]), e->address(c.uses[8][0]), h(0), h(1), h(2), h(3), h(5), h(6), h(7), c.width, c.height, c.width * c.height / 2, t->show};
      e->dispatch(c.pipelines[0], &p, sizeof p, groups(c.width), groups(c.height));
      e->end();
    };
    ASSERT_NO_FATAL_FAILURE(add(r, std::move(k), std::move(i)));
  }
  {  // A key taken from the frame that draws it.
    NodeKind k;
    PortDecl view = port("view");
    view.domain = Domain::BackdropTriple, view.structure = Structure::PerSample, view.coverage = Coverage::TripleW;
    Raster places;
    places.grid = Grid::frame(), places.pattern = 0;
    view.raster = places;
    k.id = kTake, k.stage = Stage::Frame, k.conversion = Conversion::Composite, k.inputs = {port("surfaces"), view}, k.params = {word("nonce")};
    Raster raster;
    raster.grid = Grid::frame();
    k.output = fixed({Domain::DisplayLinear, Structure::PerPixel, Coverage::None, raster});
    Implementation i;
    i.id = "take", i.forms = {kTakeForm, "", {{view3d::kSurfacesForm, view3d::kDrawnForm}, {kStoredView}}};
    i.exec.modules = {module}, i.exec.pipelines = {pipeline("csTake")};
    i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.slots = {{"found"}};
      PassTemplate p, q;
      p.name = "study.take";
      p.uses = {{SlotRef::own(0), Write, cs}, {SlotRef::input(0, 0, view3d::SurfacesK), Read, cs}, {SlotRef::input(0, 0, view3d::SurfacesS), Read, cs}, {SlotRef::input(1, 0, 0), Read, cs}, {SlotRef::input(1, 0, 1), Read, cs}};
      q.name = "study.take", q.kind = gpu::PassKind::Copy, q.uses = {{SlotRef::own(0), Read, cp}, {SlotRef::output(), Write, cp}};
      f.passes = {p, q};
      return f;
    };
    i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{A(c.width) * c.height * 16}}; };
    i.exec.sizes = [](const SizeContext& c) { Sizes s; s.slots = {A(c.width) * c.height * 16}; return s; };
    i.exec.record = [](RecordContext& c) {
      if (c.template_index) return void(c.list.copy(c.pass, 0, 0, c.sizes.slots[0]));
      auto* e = c.open();
      if (!e) return;
      const auto h = [&](U u) { return e->handle(c.uses[u][0]); };
      CarryPush p{e->address(c.uses[0][0]), h(1), h(2), h(3), h(4), 0, 0, c.width, c.height};
      e->dispatch(c.pipelines[0], &p, sizeof p, groups(c.width), groups(c.height));
      e->end();
    };
    ASSERT_NO_FATAL_FAILURE(add(r, std::move(k), std::move(i)));
  }
}

TEST(Package, Kept) {
  gpu::DeviceOptions options = gpu::testkit::options();
  options.rays = true, options.validation = std::getenv("PLD_VALIDATE") != nullptr;
  PLD_GPU_OPEN(dev, options);
  ir::Diagnostics diagnostics;
  const auto scene = scene::OpenedScene::open_file(args.at(0), diagnostics);
  ASSERT_TRUE(scene);
  std::ofstream out(args.at(1) + ".jsonl");
  ASSERT_TRUE(out);
  const auto text = [](const char* name, const std::string& otherwise) { const char* v = std::getenv(name); return v ? std::string(v) : otherwise; };
  auto t = std::make_shared<Trial>();
  const U steps = U(std::stoul(text("PLD_STEPS", "8")));
  const std::string size = text("PLD_SIZE", "1920x1080"), levels = text("PLD_LEVELS", "16,8,4"), pictures = text("PLD_PICTURES", "");
  t->width = U(std::stoul(size)), t->height = U(std::stoul(size.substr(size.find('x') + 1)));
  t->last = scene->duration() - 1, t->key_size = U(std::stoul(text("PLD_KEY_SIZE", "1")));
  t->sharp = text("PLD_SHARP", "0") == "1", t->show = text("PLD_SHOW", "0") == "1", t->mask = text("PLD_MASK", "1") == "1", t->count = text("PLD_COUNT", "1") == "1";
  t->threshold = std::stof(text("PLD_THRESHOLD", "2"));
  if (levels != "none") {
    std::stringstream list(levels);
    for (std::string p; std::getline(list, p, ',');) t->levels.push_back(std::stoll(p));
  }
  ASSERT_LE(t->levels.size(), 4u);
  const bool each = text("PLD_VIEWS", "two") == "each";

  const source::Brought brought = source::brought_by(scene);
  source::Parts parts;
  parts.lit = true, parts.rays = true, parts.two_views = true, parts.rows = brought.rows, parts.overlay = coverage2d::kGroup;
  auto registry = source::make_registry(dev->deviceClass(), parts);
  registry = source::add_kernels(*registry, brought.formulas);
  if (brought.finish) registry = source::add_finish(*registry);
  if (brought.shaders) registry = source::add_shaders(*registry, brought.shaders);
  {
    Registry r(*registry);
    ASSERT_NO_FATAL_FAILURE(register_trial(r, t));
    std::string why;
    registry = r.freeze(&why);
    ASSERT_TRUE(registry) << why;
  }
  const auto preset_of = [&](U width, U height, U steps, bool fine) {
    return source::make_preset("master-1080p", *registry, *dev, [&](schema::PresetT& p) {
      p.settings->output_width = width, p.settings->output_height = height, p.settings->shutter_steps = steps, p.settings->shutter_angle = steps > 1 ? 180 : 360;
      if (!fine) return;
      for (auto& line : p.class_preferences) {
        if (line->node == shadows::kLampSharesKind || line->node == shadows::kLampSharesFromFirst) line->implementations = {"shared_rays.4.32"};
        if (line->node == kSkyLight || line->node == kSkyNow || line->node == kKeyLight) line->implementations = {"1080.32.256"};
      }
    });
  };
  const auto frame_preset = preset_of(t->width, t->height, steps, text("PLD_RAYS", "frame") == "fine");
  const auto key_preset = preset_of(t->width * t->key_size, t->height * t->key_size, 1, text("PLD_KEY_RAYS", "fine") == "fine");
  const auto made = [&](const auto& preset) { return std::getenv("PLD_LAZY") ? source::begin_pipelines(*registry, *preset, *dev) : source::warm_pipelines(*registry, *preset, *dev); };
  const auto pipelines = made(frame_preset);
  const auto key_pipelines = t->levels.empty() ? pipelines : made(key_preset);

  source::Study study;
  study.casters = [](const auto&, const auto&) { return std::vector<std::shared_ptr<const rays::Casters>>{}; };
  study.add = [&](GraphBuilder& b, const graph::Seen& seen, const std::shared_ptr<const scene::FrameDescription>&) {
    return b.add(kTake, {Value::u32(++t->nonce)}, {{Input::of(b.add(view3d::kSurfaces, seen.what, {seen.surfaces}))}, {seen.view}});
  };
  const auto store = std::make_shared<view3d::TestStore>(*dev);
  const auto workers = std::make_shared<source::SceneWorkers>(scene, brought);
  LocalResolver resolver(*dev, dev->derivedBudget());
  LocalCapacityTable capacities;
  std::map<ir::Hash, U> last_asked;
  std::size_t known = 0;
  U turn = 0;
  const auto begun = Clock::now();
  std::vector<std::uint8_t> bytes;
  std::shared_ptr<const scene::FrameDescription> shown;
  const auto draw = [&](std::int64_t frame, const std::shared_ptr<const ResolvedPreset>& preset, const auto& pipelines, const graph::TodayRoots& roots, std::ostream* says) {
    source::PackageSource source(workers, {frame}, registry, preset, store, roots, source::ViewBounds::Whole, source::Positions::Frames);
    const auto f = source.describe(0, 0);
    ASSERT_TRUE(f->refusal.empty()) << frame << ": " << f->refusal;
    shown = f->contexts.front()->description;
    InstanceContext ctx;
    ctx.graph = f->graph.get(), ctx.canonical = f->canonical.get(), ctx.plan = f->plan.get();
    ctx.registry = registry, ctx.preset = preset.get(), ctx.resolver = &resolver, ctx.capacities = &capacities;
    ctx.pipelines = pipelines, ctx.device = dev.get(), ctx.frame = f->contexts.front()->context();
    ctx.node_frame = [&](const ir::Hash& node) -> const void* { const auto it = f->others.find(node); return it == f->others.end() ? nullptr : it->second->context(); };
    ctx.time_each_pass = true;
    ++turn;
    for (; known < resolver.asked().size(); ++known) last_asked[resolver.asked()[known]] = turn;
    std::erase_if(last_asked, [&](const auto& of) { return of.second + 12 < turn && (resolver.forget(of.first), true); });
    for (U tries = 0;; ++tries) {
      ASSERT_LT(tries, 4000u);
      if (tries) resolver.forget();
      const Instantiated made = instantiate(ctx);
      ASSERT_TRUE(made.instance) << frame << ": " << made.error;
      bytes.clear();
      bool again = false;
      std::vector<std::pair<std::string, A>> times;
      std::map<std::string, std::vector<U>> said;
      ASSERT_NO_FATAL_FAILURE(run(*dev, *made.instance, ctx, capacities, bytes, again, &times, nullptr, &said));
      if (again) continue;
      if (!says) return;
      std::map<std::string, double> of;
      for (const auto& [name, ns] : times) of[name] += double(ns) / 1e3;
      *says << "\"p\":{";
      for (bool one = true; const auto& [name, us] : of) *says << (std::exchange(one, false) ? "\"" : ",\"") << name << "\":" << std::round(us * 10) / 10;
      *says << "},\"taken\":[";
      for (bool one = true; const auto& [name, words] : said)
        if (name.find("study") != std::string::npos && words.size() == 12) {
          *says << (std::exchange(one, false) ? "[" : ",[");
          for (U k = 0; k < 12; ++k) *says << (k ? "," : "") << words[k];
          *says << "]";
        }
      *says << "]";
      return;
    }
  };

  std::vector<std::int64_t> frames;
  std::vector<bool> counted;
  {
    const std::string& r = args.at(2);
    const std::int64_t first = std::stoll(r), last = std::min(t->last, std::int64_t(std::stoll(r.substr(r.find('-') + 1))));
    const auto slash = r.find('/');
    if (slash == std::string::npos) for (std::int64_t f = first; f <= last; ++f) frames.push_back(f), counted.push_back(true);
    else for (std::int64_t run = first, every = std::stoll(r.substr(slash + 1)); run + 12 <= last + 1; run += every) for (int k = 0; k < 12; ++k) frames.push_back(run + k), counted.push_back(k > 3);
  }
  graph::TodayRoots roots{{pictures.empty() ? graph::OutputKind::Nv12 : graph::OutputKind::Rgba8}, false, false, steps > 1 && !each};
  std::int64_t at = 0;
  const auto keep = [&](const std::shared_ptr<Trial>& t) {
    roots.trial.kept = [&, t](GraphBuilder& b, NodeRef seen, U step) {
      std::vector<std::array<U, 2>> pairs;
      std::vector<Input> keys;
      for (const std::int64_t k : t->keys_of(at, &pairs)) keys.push_back(Input::of(b.add(kKey, {Value::u32(U(k)), Value::u32(t->width * t->key_size), Value::u32(t->height * t->key_size), Value::u32(0)}, {})));
      U word = 0;
      for (std::size_t l = 0; l < pairs.size(); ++l) word |= (pairs[l][0] | pairs[l][1] << 4) << 8 * l;
      return b.add(kKept, {Value::u32(U(at)), Value::u32(step), Value::u32(U(pairs.size())), Value::u32(word), Value::u32(t->count), Value::u32(++t->nonce)}, {{Input::of(seen)}, std::move(keys)});
    };
    if (t->mask) roots.trial.mask = [](GraphBuilder& b, NodeRef seen, NodeRef kept) { return b.add(kMask, {}, {{Input::of(seen)}, {Input::of(kept)}}); };
    roots.trial.merge = [t](GraphBuilder& b, NodeRef kept, NodeRef lit) { return b.add(kMerge, {Value::u32(t->show)}, {{Input::of(kept)}, {Input::of(lit)}}); };
  };
  if (!t->levels.empty()) keep(t);
  const double warm = std::stod(text("PLD_WARM", "0"));
  const auto all = [&](std::int64_t f, bool says) {
    at = f;
    for (const std::int64_t k : t->levels.empty() ? std::vector<std::int64_t>{} : t->keys_of(f)) {
      if (t->keys.contains(k)) continue;
      std::ostringstream line;
      source::study() = &study;
      const graph::TodayRoots of{{}, false, false, false};
      draw(k, key_preset, key_pipelines, of, &line);
      source::study() = nullptr;
      ASSERT_FALSE(testing::Test::HasFatalFailure());
      ASSERT_TRUE(shown->scene3);
      Key& key = t->keys[k];
      key.width = t->width * t->key_size, key.height = t->height * t->key_size, key.of = shown;
      ASSERT_EQ(bytes.size(), std::size_t(key.width) * key.height * 16);
      key.bytes = bytes;
      if (says) out << "{\"key\":" << k << "," << line.str() << "}\n";
    }
    std::erase_if(t->keys, [&](const auto& of) { return of.first + 70 < f || of.first > f + 70; });
    std::ostringstream line;
    ASSERT_NO_FATAL_FAILURE(draw(f, frame_preset, pipelines, roots, &line));
    if (says) out << "{\"f\":" << f << "," << line.str() << "}\n";
  };
  for (std::size_t k = 0; std::chrono::duration<double>(Clock::now() - begun).count() < warm; ++k) ASSERT_NO_FATAL_FAILURE(all(frames[k % std::min<std::size_t>(frames.size(), 48)], false));
  for (std::size_t k = 0; k < frames.size(); ++k) {
    ASSERT_NO_FATAL_FAILURE(all(frames[k], counted[k]));
    if (pictures.empty() || !counted[k]) continue;
    ASSERT_EQ(bytes.size(), std::size_t(t->width) * t->height * 4);
    std::ofstream file(pictures + "/" + std::to_string(frames[k]) + ".ppm", std::ios::binary);
    file << "P6\n" << t->width << " " << t->height << "\n255\n";
    std::vector<std::uint8_t> rgb(std::size_t(t->width) * t->height * 3);
    for (std::size_t p = 0; p < rgb.size() / 3; ++p) std::memcpy(&rgb[3 * p], &bytes[4 * p], 3);
    file.write(reinterpret_cast<const char*>(rgb.data()), std::streamsize(rgb.size()));
  }
  std::fprintf(stderr, "%zu frames in %.1f s\n", frames.size(), std::chrono::duration<double>(Clock::now() - begun).count());
}

}  // namespace
}  // namespace palladion::render::sky::test

int main(int argc, char** argv) {
  testing::InitGoogleTest(&argc, argv);
  for (int k = 1; k < argc; ++k) palladion::render::sky::test::args.emplace_back(argv[k]);
  if (palladion::render::sky::test::args.size() < 3) return std::cerr << "usage: pld-lit-kept PACKAGE OUT FIRST-LAST[/EVERY]\n", 2;
  return RUN_ALL_TESTS();
}
