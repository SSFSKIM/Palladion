// pld-lit-kept (study 16, a trial): a film's frames as a master draws them, but that a pixel whose surface two pictures of the
// film at stated frames (keys) show alike takes its colour from them. The rest is lit and shaded as ever.
//
//   pld-lit-kept PACKAGE OUT FIRST-LAST[/EVERY]
//       OUT.jsonl: a line a frame, as pld-lit-film's, and the pixels taken by level; a line a key. EVERY: runs of 12.
//   PLD_FORM=light|colour  what is read: how much of each lamp and of the light from all round arrives; or the pixel's whole colour
//   PLD_WITNESS=.06    of the light: what a place in 4 x 4 may be off by (0: none is asked; with PLD_MASK=0), PLD_REACH=1: tiles about it
//   PLD_LISTS=DIR      of the light: writes what each counted frame's views lack, N-vK.list (a count, then two words an entry), and N.json
//   PLD_LEVELS=16,8,4  the distances of the keys, the coarse first; "none": today's frame
//   PLD_MASK=1         what is taken is neither lit nor shaded (0: it is, and the pictures are put together after it)
//   PLD_QUORUM=3       how many witnesses must speak against a tile
//   PLD_CLOSE=8,4,2    by level, over how many tiles of 8 a gap between places that differ is closed (light alone); PLD_GROW=1: and one tile more
//   PLD_BOTH=1         and only where differences of both signs lie within that reach
//   PLD_SEED=.1        by how much two keys differ where an edge went by, in PLD_SEEDS=2 pixels of a tile
//   PLD_LONE=2         the first of the levels at which one key alone may speak for a place
//   PLD_PROVE=1        with one level and PLD_MASK=0: counts at which places something passed, by the closing and by the boxes of what moves,
//                      against where the light is another now (`marks`: rest and moving, by part, truth | closing << 1 | boxes << 2)
//   PLD_PARTS=512      only these parts are held against each other, for counting: a bit a lamp, 512 the light from all round
//   PLD_PATTERN=none|all|tiles/8|pixels/8   the light's alone: asks nothing, everything, a tile of 8 x 8 or a pixel in 8, whatever
//                      the keys say, to learn what the passes cost by themselves; the picture is then wrong
//   PLD_KEY_MARGIN=128 pixels that a key has more on every side than the picture, in the picture's size; the light's alone
//   PLD_FAST=1         with one level: a tile that shows one thing alone is found in the keys as a whole
//                      2: and nothing is tested there, as if a verdict made with the keys had said so; for the time alone
//   PLD_LEAN=1|2       a key of 20 or 16 bytes a pixel in place of 40, for the time that reading takes; right for a matte surface under three lamps with 1
//   PLD_KEY_BY=2       a key's pixel is two of the picture's wide; PLD_EVEN=.05: and what its four places about one don't agree on isn't taken
//   PLD_COARSE=1       with PLD_MASK=0: of the places asked in the frame, how many every second place would answer (`coarse`: by part, asked,
//                      on one surface, agree, agree and are wrong)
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
static_assert(sizeof(CountPush) == check::push::study_keep::l::size);
static_assert(sizeof(KeepPush) == check::push::study_keep::g::size && sizeof(MaskPush) == check::push::study_keep::m::size && sizeof(MergePush) == check::push::study_keep::n::size);
struct LightKeepPush { A f, others, out_rest, k, s, more, plane_a, shares_a, round_a, plane_b, shares_b, round_b, kept, shares, round; U which, room; };
struct DecidePush { A kept, shares, round, own[3], part, out_kept; U width, height, nodes, has_round; float threshold; U reach, turn, pattern; };
struct ProveLamp { float at[4]; U kind = 0, moves = 0, pad[2] = {}; };
struct ProveBox { float row[3][4]; float half[4]; };
struct ProveFrame {  // study_light_keep.slang's Prove
  view3d::SurfaceCamera camera;
  U width, height, draws, chunks_at, moves_at, boxes_at, boxes, casting;
  ProveLamp lamp[9];
};
struct ProvePush { A f, words, rest, k, s, kept, shares, round, own[3], part; U room, nodes, has_round; float by; };
struct CoarsePush { A words, k, kept, own[3], part; U width, height, casting, has_round; float by; U pad; };
struct SharesPush { A rest, kept_rest, out_rest, k, more, kept, shares, own, out_shares; U width, height, room, which; };
struct RoundPush { A rest, kept_rest, out_rest, k, more, kept, round, part, a, b, out_part, out_a, out_b; U width, height, room, pad; };
struct LightCarryPush { A bytes, k, own[3], part, a, b, plane, shares, round; U width, height, nodes, has_round; };
namespace light_push = check::push::study_light_keep;
static_assert(sizeof(ProvePush) == light_push::v::size);
static_assert(sizeof(CoarsePush) == light_push::w::size);
static_assert(sizeof(LightKeepPush) == light_push::g::size && sizeof(DecidePush) == light_push::d::size && sizeof(SharesPush) == light_push::h::size && sizeof(RoundPush) == light_push::r::size &&
              sizeof(LightCarryPush) == light_push::c::size);
static_assert(sizeof(CarryPush) == check::push::study_keep::c::size && sizeof(CountPush) == check::push::study_keep::h::size);

struct Key {
  std::vector<std::uint8_t> bytes;  // 16 a pixel
  U width = 0, height = 0, margin = 0;
  std::shared_ptr<const scene::FrameDescription> of;
};
struct Which { U entity, ordinal; auto operator<=>(const Which&) const = default; };
struct MovedBox {  // in the world, at one frame
  std::array<double, 3> middle{}, half[3]{};
  bool operator==(const MovedBox&) const = default;
};
struct Moment {
  std::map<Which, MovedBox> box;
  std::map<Which, scene::Pose> pose;
  std::vector<std::array<double, 12>> lamp;  // where each casting lamp is: a sun's direction, or a panel's middle and half sides
};
struct Trial {
  std::vector<std::int64_t> levels;
  std::int64_t last = 0;
  U width = 1920, height = 1080, key_size = 1, key_margin = 0, nonce = 0, pattern = 0;
  U key_by = 1;  // how many of the picture's pixels one of a key's is wide
  U key_width() const { return (width + 2 * key_margin) * key_size / key_by; }
  U key_height() const { return (height + 2 * key_margin) * key_size / key_by; }
  bool sharp = false, show = false, mask = true, count = false, light = false, lists = false, fast = false, told = false, both = false;
  float threshold = 2, witness = 0;
  U reach = 1, quorum = 1, lone = 0, grow = 0, seeds = 2, parts = 1023;
  float seed = .1f, even = 0;
  bool coarse = false;
  std::vector<U> close;
  std::map<std::int64_t, Key> keys;
  std::map<std::int64_t, Moment> moments;
  bool prove = false;
  std::string told_of;  // what moves, in the last frame
  U step_of = 0;  // of the view whose nodes are being added
  std::int64_t at = 0;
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
      // A key's one step stands at its frame's start, the light of a blurred frame a quarter of a frame later, so one on a key reads two as well.
      const std::int64_t a = f / L * L, b = std::min(a + L, last);
      const U i = place(a), j = place(b);
      if (pairs) pairs->push_back({i, j});
    }
    return all;
  }
};

constexpr char kKey[] = "study.key", kKept[] = "study.kept", kMask[] = "study.mask", kMerge[] = "study.merge", kTake[] = "study.take";
constexpr char kLightKey[] = "study.light_key", kLightKept[] = "study.light_kept", kDecide[] = "study.decide", kSharesOf[] = "study.shares", kRoundOf[] = "study.round", kLightTake[] = "study.light_take";
constexpr char kLightKeyForm[] = "study.light_key.v1", kLightKeptForm[] = "study.light_kept.v1", kLightTakeForm[] = "study.light_take.v1";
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
std::map<Which, U> names(const scene::Scene3& s) {
  std::map<Which, U> out;
  std::map<U, U> had;
  s.each_draw([&](U i, const scene::Draw3& d) { out[{d.entity, had[d.entity]++}] = i; });
  return out;
}
D3 origin_of(const scene::Scene3& s) { return {s.origin[0], s.origin[1], s.origin[2]}; }

Moment moment_of(const scene::FrameDescription& d) {
  Moment out;
  if (!d.scene3) return out;
  const auto& s = *d.scene3;
  std::vector<Which> whose(s.draw_count);
  for (const auto& [name, i] : names(s)) whose[i] = name;
  s.each_draw([&](U i, const scene::Draw3& w) { out.pose[whose[i]] = w.model.at(0); });
  if (d.around)
    for (const scene::Around::Box& b : d.around->moving) {
      const scene::Draw3& w = s.draw(b.draw);
      if (!rays::Casters::blocks(w, true)) continue;
      const Space m(w.model.at(0));
      MovedBox t;
      t.middle = m.at;
      for (int a = 0; a < 3; ++a) {
        const double middle = (double(b.lo[a]) + b.hi[a]) / 2, half = (double(b.hi[a]) - b.lo[a]) / 2;
        for (int k = 0; k < 3; ++k) t.middle[k] += m.c[a][k] * middle, t.half[a][k] = m.c[a][k] * half;
      }
      out.box[whose[b.draw]] = t;
    }
  for (const U k : view3d::casting_lamps(s)) {
    const scene::Lamp& l = s.lamps[k];
    const auto& v = l.value.at(0);
    std::array<double, 12> w{};
    if (l.kind == schema::LightKind::Directional) {
      for (int a = 0; a < 3; ++a) w[a] = v.direction[a];
    } else {
      for (int a = 0; a < 3; ++a) w[a] = v.place[12 + a] + s.origin[a], w[3 + a] = v.place[a] * l.width / 2, w[6 + a] = v.place[4 + a] * l.height / 2;
    }
    out.lamp.push_back(w);
  }
  return out;
}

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

  const std::function<Sizes(const SizeContext&)> keep_sizes = [t](const SizeContext& c) {
      const auto& d = *regions::FrameContext::from(c.frame).description;
      Sizes s;
      const A chunks = view3d::chunk_draws(*regions::FrameContext::from(c.frame).producers.view).size();
      s.slots = {sizeof(KeepFrame) + 4 * ((chunks + 3) / 4 * 4) + A(d.scene3->draw_count + 1) * 48 * std::max<std::size_t>(c.nodes[0]->inputs.at(1).size(), 1), 96, 96};
      return s;
    };
  const std::function<void(const CpuContext&)> keep_cpu = [t](const CpuContext& c) {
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
      of->width = c.width, of->height = c.height, of->draws = s.draw_count, of->sharp = t->light ? t->seeds : U(t->sharp), of->threshold = t->threshold, of->least = t->light ? t->seed : .25f;
      of->chunks_at = sizeof(KeepFrame) / 4, of->matrices_at = of->chunks_at + U((chunks.size() + 3) / 4 * 4);
      of->level[7][1] = float(t->parts), of->level[7][2] = t->told, of->level[7][3] = t->both; of->level[6][0] = t->even;
      // Both views are lit as at the shutter's middle.
      for (std::size_t l = 0; l < pairs.size(); ++l) {
        const double a = double(keys[pairs[l][0]]), b = double(keys[pairs[l][1]]);
        of->level[l][0] = b > a ? float(std::clamp((double(f) + .25 - a) / (b - a), 0., 1.)) : 0.f;
        of->level[l][1] = l < t->close.size() ? float(t->close[l]) : 0.f, of->level[l][2] = l >= t->lone, of->level[l][3] = float(t->grow);
      }
      auto* out = reinterpret_cast<std::uint8_t*>(c.stream[0].data());
      std::memcpy(out + 4 * of->chunks_at, chunks.data(), 4 * chunks.size());
      auto* m = reinterpret_cast<float (*)[4]>(out + 4 * of->matrices_at);
      const auto mine = names(s);
      for (std::size_t k = 0; k < keys.size(); ++k) {
        const Key& key = t->keys.at(keys[k]);
        const auto& theirs = *key.of->scene3;
        const auto camera = view3d::surface_camera(key.of->view->steps.at(0), key.width - 2 * key.margin, key.height - 2 * key.margin, key.margin);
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
    i.exec.sizes = keep_sizes;
    i.exec.cpu = keep_cpu;
    i.exec.record = [](RecordContext& c) {
      const auto& n = *c.nodes[0];
      const U levels = n.params[2].u;
      if (c.template_index >= levels) {
        const U k = c.template_index - levels;
        if (k == 0) return void(c.list.fill(c.pass, 0, 96, 0));
        if (k == 2) return void(c.list.copy(c.pass, 0, 0, 96));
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

  // ---- The light alone.
  // What a pixel's words beyond those of a narrower format say is lost, and reads as nothing: three lamps, and no directions of the sky.
  const int lean = std::getenv("PLD_LEAN") ? std::atoi(std::getenv("PLD_LEAN")) : 0;
  const gpu::Format shares_format = lean ? gpu::Format::R32Uint : gpu::Format::RGBA32Uint, round_format = lean > 1 ? gpu::Format::R32Uint : lean ? gpu::Format::RG32Uint : gpu::Format::RGBA32Uint;
  ASSERT_TRUE(r.add_form({kLightKeyForm, {texture("plane", gpu::Format::RG32Uint), texture("shares", shares_format), texture("round", round_format)}, ""}, &why)) << why;
  Component rest;
  rest.name = "rest", rest.kind = gpu::SlotKind::Bytes, rest.record_bytes = 32;
  ASSERT_TRUE(r.add_form({kLightKeptForm, {texture("kept", gpu::Format::RGBA16Float), texture("shares", shares_format), texture("round", round_format), rest}, ""}, &why)) << why;
  words.record_bytes = 48;
  ASSERT_TRUE(r.add_form({kLightTakeForm, {words}, ""}, &why)) << why;
  const auto light_module = check::study_light_keep();
  const auto light_pipeline = [&](const char* entry) { return gpu::ComputePipelineDesc{light_module, entry, std::string("study.light.") + entry}; };
  constexpr auto kRestRoom = [](U width, U height) { return A(width) * height / 2; };
  {  // A key, from the frame that made it.
    NodeKind k;
    k.id = kLightKey, k.stage = Stage::Data, k.params = {word("frame"), word("width", true), word("height", true), word("nonce")}, k.reuse = Reuse::Shared;
    k.output = [](const TypeArgs& a) {
      ProductType p{Domain::Data, Structure::PerPixel, Coverage::None, {}};
      p.raster.grid = Grid::extent(a.params[1].u, a.params[2].u);
      return p;
    };
    Implementation i;
    i.id = "store", i.forms = {kLightKeyForm, "", {}};
    i.exec.modules = {light_module}, i.exec.pipelines = {light_pipeline("csStore")};
    i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.cpu = true;
      f.slots = {{"bytes", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
      PassTemplate p;
      p.name = "study.store", p.uses = {{SlotRef::own(0), Read, cs}};
      for (U c = 0; c < 3; ++c) p.uses.push_back({SlotRef::output(Port::Main, c), Write, cs});
      f.passes = {p};
      return f;
    };
    i.exec.outputs = [](const SizeContext&) { return std::vector<std::vector<A>>{{0, 0, 0}}; };
    i.exec.sizes = [](const SizeContext& c) { Sizes s; s.slots = {A(c.width) * c.height * 48}; return s; };
    i.exec.cpu = [t](const CpuContext& c) {
      const Key& key = t->keys.at(std::int64_t(c.nodes[0]->params[0].u));
      std::memcpy(c.stream[0].data(), key.bytes.data(), key.bytes.size());
    };
    i.exec.record = [](RecordContext& c) {
      auto* e = c.open();
      if (!e) return;
      LightCarryPush p{};
      p.bytes = e->address(c.uses[0][0]), p.plane = e->handle(c.uses[1][0]), p.shares = e->handle(c.uses[2][0]), p.round = e->handle(c.uses[3][0]), p.width = c.width, p.height = c.height;
      e->dispatch(c.pipelines[0], &p, sizeof p, groups(c.width), groups(c.height));
      e->end();
    };
    ASSERT_NO_FATAL_FAILURE(add(r, std::move(k), std::move(i)));
  }
  {  // What the keys say of the view's surfaces.
    NodeKind k;
    k.id = kLightKept, k.stage = Stage::Data, k.inputs = {port("seen"), port("keys", true)};
    k.params = {word("frame"), word("step"), word("levels", true), word("pairs", true), word("count", true), word("nonce")};
    k.output = as_port(0);
    Implementation i;
    i.id = "keep", i.forms = {kLightKeptForm, "", {{view3d::kSurfacesForm, view3d::kDrawnForm}, {kLightKeyForm}}};
    i.exec.modules = {light_module}, i.exec.pipelines = {light_pipeline("csKeep"), light_pipeline("csGrow"), light_pipeline("csClose"), light_pipeline("csSettle"), light_pipeline("csFast")};
    i.exec.plan = [](std::span<const NodeShape> n, const PlanContext&) {
      Fragment f;
      f.cpu = true;
      f.slots = {{"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"counts"}, {"taken", gpu::SlotKind::Bytes, gpu::Memory::Readback}};
      const U levels = n[0].param("levels")->u, pairs = n[0].param("pairs")->u;
      for (U l = 0; l < levels; ++l) {
        PassTemplate p;
        p.name = "study.keep " + std::to_string(l);
        p.uses = {{SlotRef::own(0), Read, cs}};
        for (U c = 0; c < 4; ++c) p.uses.push_back({SlotRef::input(0, 0, c), Read, cs});
        for (U c = 0; c < 4; ++c) p.uses.push_back({SlotRef::output(Port::Main, c), l ? ReadWrite : Write, cs});
        const std::int32_t a = pairs >> 8 * l & 15, b = pairs >> (8 * l + 4) & 15;
        for (U c = 0; c < 3; ++c) p.uses.push_back({SlotRef::input(1, a, c), Read, cs});
        if (a != b) for (U c = 0; c < 3; ++c) p.uses.push_back({SlotRef::input(1, b, c), Read, cs});
        // Then its map grown and closed; and after the last level what lies in it given back.
        f.passes.push_back(p);
        for (U c = 5; c < 9; ++c) p.uses[c].access = ReadWrite;
        for (U k = 0; k < (l + 1 == levels ? 3 : 2); ++k) f.passes.push_back(p), f.passes.back().name = k < 2 ? "study.close" : "study.settle";
      }
      return f;
    };
    i.exec.outputs = [=](const SizeContext& c) { return std::vector<std::vector<A>>{{0, 0, 0, kRestRoom(c.width, c.height) * 32 + A((c.width + 7) / 8) * ((c.height + 7) / 8) * 4 * 2 * kMostLevels}}; };
    i.exec.sizes = keep_sizes, i.exec.cpu = keep_cpu;
    i.exec.record = [=](RecordContext& c) {
      auto* e = c.open();
      if (!e) return;
      if ((t->close.empty() && c.template_index % 3 != 0) || (t->prove && c.template_index == 3 * t->levels.size())) return void(e->end());
      const auto h = [&](U u) { return e->handle(c.uses[u][0]); };
      const U l = std::min<U>(c.template_index / 3, c.nodes[0]->params[2].u - 1), what = c.template_index - 3 * l, a = c.nodes[0]->params[3].u >> 8 * l & 15, b = c.nodes[0]->params[3].u >> (8 * l + 4) & 15, second = a == b ? 9 : 12;
      LightKeepPush p{e->address(c.uses[0][0]), e->address(c.uses[4][0]), e->address(c.uses[8][0]), h(1), h(2), h(3), h(9), h(10), h(11), h(second), h(second + 1), h(second + 2), h(5), h(6), h(7),
                      l | a << 8 | b << 16 | U(l == 0) << 24, U(kRestRoom(c.width, c.height))};
      const auto over = [](U side) { return groups((side + 7) / 8); };
      if (what == 1 || what == 2) e->dispatch(c.pipelines[what], &p, sizeof p, over(c.width), over(c.height));
      else e->dispatch(c.pipelines[what == 0 && t->fast ? 4 : what], &p, sizeof p, groups(c.width), groups(c.height));
      e->end();
    };
    ASSERT_NO_FATAL_FAILURE(add(r, std::move(k), std::move(i)));
  }
  {  // Whether it holds: the witnesses.
    NodeKind k;
    k.id = kDecide, k.stage = Stage::Data, k.inputs = {port("seen"), port("kept"), port("shares", true), port("around", true)}, k.output = as_port(0);
    k.params = {word("turn"), word("count", true), word("nonce"), word("lists", true), word("step"), word("prove", true)};
    Implementation i;
    i.id = "decide", i.forms = {kKeptForm, "", {{view3d::kSurfacesForm, view3d::kDrawnForm}, {kLightKeptForm}, {view3d::kLampSharesForm}, {view3d::kAroundForm}}};
    i.exec.modules = {light_module, module}, i.exec.pipelines = {light_pipeline("csDecide"), pipeline("csCount"), pipeline("csLacks"), light_pipeline("csProve"), light_pipeline("csCoarse")};
    i.exec.plan = [t](std::span<const NodeShape> n, const PlanContext&) {
      Fragment f;
      f.slots = {{"counts"}, {"taken", gpu::SlotKind::Bytes, gpu::Memory::Readback}, {"lack"}, {"lacks", gpu::SlotKind::Bytes, gpu::Memory::Readback}};
      if (t->prove) f.cpu = true, f.slots.insert(f.slots.end(), {{"moves", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"marks"}, {"marked", gpu::SlotKind::Bytes, gpu::Memory::Readback}});
      PassTemplate p, z, m, q;
      p.name = "study.decide";
      for (U c = 0; c < 3; ++c) p.uses.push_back({SlotRef::input(1, 0, c), Read, cs});
      p.uses.push_back({SlotRef::output(), Write, cs});
      for (U k = 0; k < n[0].inputs[2].size(); ++k) p.uses.push_back({SlotRef::input(2, std::int32_t(k), 0), Read, cs});
      if (!n[0].inputs[3].empty()) p.uses.push_back({SlotRef::input(3, 0, 0), Read, cs});
      f.passes = {p};
      if (n[0].param("count")->u) {
        z.name = "study.count", z.kind = gpu::PassKind::Fill, z.uses = {{SlotRef::own(0), Write, cp}};
        m.name = "study.count", m.uses = {{SlotRef::own(0), ReadWrite, cs}, {SlotRef::input(0, 0, view3d::SurfacesK), Read, cs}, {SlotRef::output(), Read, cs}};
        q.name = "study.count", q.kind = gpu::PassKind::Copy, q.uses = {{SlotRef::own(0), Read, cp}, {SlotRef::own(1), Write, cp}};
        f.passes.insert(f.passes.end(), {z, m, q});
      }
      if (n[0].param("lists")->u) {
        PassTemplate w, o;
        w.name = "study.lacks", w.uses = {{SlotRef::own(2), Write, cs}, {SlotRef::input(0, 0, view3d::SurfacesK), Read, cs}, {SlotRef::output(), Read, cs}};
        o.name = "study.lacks", o.kind = gpu::PassKind::Copy, o.uses = {{SlotRef::own(2), Read, cp}, {SlotRef::own(3), Write, cp}};
        f.passes.insert(f.passes.end(), {w, o});
      }
      if (t->coarse) {
        f.slots.insert(f.slots.end(), {{"even"}, {"evens", gpu::SlotKind::Bytes, gpu::Memory::Readback}});
        PassTemplate z, m, q;
        z.name = "study.coarse", z.kind = gpu::PassKind::Fill, z.uses = {{SlotRef::own(4), Write, cp}};
        m.name = "study.coarse", m.uses = {{SlotRef::own(4), ReadWrite, cs}, {SlotRef::input(0, 0, view3d::SurfacesK), Read, cs}, {SlotRef::output(), Read, cs}};
        for (U k = 0; k < n[0].inputs[2].size(); ++k) m.uses.push_back({SlotRef::input(2, std::int32_t(k), 0), Read, cs});
        if (!n[0].inputs[3].empty()) m.uses.push_back({SlotRef::input(3, 0, 0), Read, cs});
        q.name = "study.coarse", q.kind = gpu::PassKind::Copy, q.uses = {{SlotRef::own(4), Read, cp}, {SlotRef::own(5), Write, cp}};
        f.passes.insert(f.passes.end(), {z, m, q});
      }
      if (t->prove) {
        PassTemplate z, m, q;
        z.name = "study.prove", z.kind = gpu::PassKind::Fill, z.uses = {{SlotRef::own(5), Write, cp}};
        m.name = "study.prove", m.uses = {{SlotRef::own(4), Read, cs}, {SlotRef::own(5), ReadWrite, cs}, {SlotRef::input(1, 0, 3), Read, cs}, {SlotRef::input(0, 0, view3d::SurfacesK), Read, cs}, {SlotRef::input(0, 0, view3d::SurfacesS), Read, cs}};
        for (U c = 0; c < 3; ++c) m.uses.push_back({SlotRef::input(1, 0, c), Read, cs});
        for (U k = 0; k < n[0].inputs[2].size(); ++k) m.uses.push_back({SlotRef::input(2, std::int32_t(k), 0), Read, cs});
        if (!n[0].inputs[3].empty()) m.uses.push_back({SlotRef::input(3, 0, 0), Read, cs});
        q.name = "study.prove", q.kind = gpu::PassKind::Copy, q.uses = {{SlotRef::own(5), Read, cp}, {SlotRef::own(6), Write, cp}};
        f.passes.insert(f.passes.end(), {z, m, q});
      }
      return f;
    };
    i.exec.outputs = [](const SizeContext&) { return std::vector<std::vector<A>>{{0}}; };
    i.exec.sizes = [t](const SizeContext& c) {
      const A all = t->lists ? A(c.width) * c.height * 4 : 16; Sizes s; s.slots = {96, 96, all, all};
      if (t->coarse) s.slots.insert(s.slots.end(), {160, 160});
      if (t->prove) {
        const auto& d = *regions::FrameContext::from(c.frame).description;
        const std::int64_t L = t->levels.at(0), a = t->at / L * L;
        A boxes = 0;
        for (std::int64_t f = a; f <= std::min(a + L, t->last); ++f) boxes += t->moments.at(f).box.size();
        s.slots.insert(s.slots.end(), {sizeof(ProveFrame) + 4 * A(view3d::chunk_draws(*regions::FrameContext::from(c.frame).producers.view).size() + d.scene3->draw_count + 16) + boxes * sizeof(ProveBox), 640, 640});
      }
      return s; };
    i.exec.cpu = [t](const CpuContext& c) {
      if (!t->prove) return;
      const auto& frame = regions::FrameContext::from(c.frame);
      const auto& d = *frame.description;
      const auto& s = *d.scene3;
      const auto& view = *frame.producers.view;
      const auto chunks = view3d::chunk_draws(view);
      const std::int64_t L = t->levels.at(0), a = t->at / L * L, z = std::min(a + L, t->last);
      ProveFrame of{};
      const U step = c.nodes[0]->params[4].u;
      const auto& cameras = d.view->steps;
      of.camera = view3d::surface_camera(cameras[std::min<std::size_t>(step, cameras.size() - 1)], view.width, view.height, (c.width - view.width) / 2);
      of.width = c.width, of.height = c.height, of.draws = s.draw_count;
      const Moment &m0 = t->moments.at(a), &m1 = t->moments.at(z);
      of.casting = U(std::min<std::size_t>(m0.lamp.size(), 9));
      const D3 o = origin_of(s);
      const auto casting = view3d::casting_lamps(s);
      for (U k = 0; k < of.casting && k < casting.size(); ++k) {
        ProveLamp& l = of.lamp[k];
        const auto& w = m0.lamp[k];
        l.moves = m1.lamp.size() <= k;
        // A panel's place is kept as it is seen from the camera, in 32 bits, so that it comes back a little beside itself.
        double size = 1;
        for (int x = 3; x < 9; ++x) size = std::max(size, std::abs(w[x]));
        for (int x = 0; x < 12 && !l.moves; ++x) l.moves = std::abs(m1.lamp[k][x] - w[x]) > 1e-4 * size;
        const scene::Lamp& lamp = s.lamps[casting[k]];
        if (lamp.kind == schema::LightKind::Directional) {
          for (int x = 0; x < 3; ++x) l.at[x] = float(w[x]);
          l.at[3] = std::tan(lamp.angular_size / 2);
        } else {
          l.kind = 1;
          double r = 0;
          for (int x = 0; x < 3; ++x) l.at[x] = float(w[x] - o[x]), r += w[3 + x] * w[3 + x] + w[6 + x] * w[6 + x];
          l.at[3] = float(std::sqrt(r));
        }
      }
      of.chunks_at = sizeof(ProveFrame) / 4, of.moves_at = of.chunks_at + U(chunks.size()), of.boxes_at = (of.moves_at + s.draw_count + 3) / 4 * 4;
      auto* out = reinterpret_cast<std::uint8_t*>(c.stream[4].data());
      std::memcpy(out + 4 * of.chunks_at, chunks.data(), 4 * chunks.size());
      auto* moves = reinterpret_cast<U*>(out + 4 * of.moves_at);
      for (const auto& [name, i] : names(s)) {
        const auto p = m0.pose.find(name), q = m1.pose.find(name);
        moves[i] = p == m0.pose.end() || q == m1.pose.end() || !(p->second == q->second) || (m0.box.contains(name) && m1.box.contains(name) && !(m0.box.at(name) == m1.box.at(name)));
      }
      auto* boxes = reinterpret_cast<ProveBox*>(out + 4 * of.boxes_at);
      // What stands still from the one key to the other passes before nothing.
      std::map<Which, bool> goes;
      for (std::int64_t f = a; f <= z; ++f)
        for (const auto& [name, box] : t->moments.at(f).box) {
          const auto first = m0.box.find(name);
          goes[name] |= first == m0.box.end() || !(first->second == box);
        }
      for (std::int64_t f = a; f <= z; ++f)
        for (const auto& [name, box] : t->moments.at(f).box) {
          if (!goes.at(name)) continue;
          ProveBox& b = boxes[of.boxes++];
          for (int x = 0; x < 3; ++x) {
            const double size = std::sqrt(dot(box.half[x], box.half[x]));
            D3 axis{};
            axis[std::size_t(x)] = 1;
            if (size > 1e-12) axis = {box.half[x][0] / size, box.half[x][1] / size, box.half[x][2] / size};
            else if (const D3 other = cross(box.half[(x + 1) % 3], box.half[(x + 2) % 3]); dot(other, other) > 1e-30) {
              const double l = std::sqrt(dot(other, other));
              axis = {other[0] / l, other[1] / l, other[2] / l};
            }
            for (int r = 0; r < 3; ++r) b.row[x][r] = float(axis[std::size_t(r)]);
            b.row[x][3] = float(-(axis[0] * (box.middle[0] - o[0]) + axis[1] * (box.middle[1] - o[1]) + axis[2] * (box.middle[2] - o[2])));
            b.half[x] = float(size);
          }
          b.half[3] = 0;
        }
      t->told_of = "\"boxes\":" + std::to_string(of.boxes) + ",\"lamps_move\":[";
      for (U k = 0; k < of.casting; ++k) t->told_of += (k ? "," : "") + std::to_string(of.lamp[k].moves);
      t->told_of += "],\"movers\":[";
      std::vector<std::pair<double, std::string>> large;
      for (const auto& [name, go] : goes)
        if (go && m0.box.contains(name)) {
          const MovedBox& box = m0.box.at(name);
          double size = 0;
          for (const auto& h : box.half) size += dot(h, h);
          large.emplace_back(2 * std::sqrt(size), std::to_string(name.entity) + "." + std::to_string(name.ordinal));
        }
      std::ranges::sort(large, std::greater{});
      for (std::size_t k = 0; k < std::min<std::size_t>(large.size(), 6); ++k) t->told_of += (k ? ",[" : "[") + std::to_string(large[k].first) + ",\"" + large[k].second + "\"]";
      t->told_of += "]";
      std::memcpy(out, &of, sizeof of);
    };
    i.exec.record = [=](RecordContext& c) {
      const U before = 1 + (t->count ? 3 : 0) + (t->lists ? 2 : 0);
      if (c.template_index >= before) {
        if (t->coarse) {
          if (c.template_index == before) return void(c.list.fill(c.pass, 0, 160, 0));
          if (c.template_index == before + 2) return void(c.list.copy(c.pass, 0, 0, 160));
          auto* e = c.open();
          if (!e) return;
          const auto h = [&](U u) { return e->handle(c.uses[u][0]); };
          const auto& n = *c.nodes[0];
          const U nodes = U(n.inputs[2].size()), round = n.inputs[3].empty() ? 0 : 1;
          const U casting = U(view3d::casting_lamps(*regions::FrameContext::from(c.frame).description->scene3).size());
          CoarsePush p{e->address(c.uses[0][0]), h(1), h(2), {h(1), h(1), h(1)}, h(2), c.width, c.height, std::min<U>(casting, 9), round, t->seed, 0};
          for (U k = 0; k < nodes; ++k) p.own[k] = h(3 + k);
          if (round) p.part = h(3 + nodes);
          e->dispatch(c.pipelines[4], &p, sizeof p, groups(c.width), groups(c.height));
          return void(e->end());
        }
        if (c.template_index == before) return void(c.list.fill(c.pass, 0, 640, 0));
        if (c.template_index == before + 2) return void(c.list.copy(c.pass, 0, 0, 640));
        auto* e = c.open();
        if (!e) return;
        const auto h = [&](U u) { return e->handle(c.uses[u][0]); };
        const auto& n = *c.nodes[0];
        const U nodes = U(n.inputs[2].size()), round = n.inputs[3].empty() ? 0 : 1;
        ProvePush p{e->address(c.uses[0][0]), e->address(c.uses[1][0]), e->address(c.uses[2][0]), h(3), h(4), h(5), h(6), h(7), {h(3), h(3), h(3)}, h(5), U(kRestRoom(c.width, c.height)), nodes, round, t->seed};
        for (U k = 0; k < nodes; ++k) p.own[k] = h(8 + k);
        if (round) p.part = h(8 + nodes);
        e->dispatch(c.pipelines[3], &p, sizeof p, (c.width / 4 + 3) / 4, (c.height / 4 + 3) / 4);
        return void(e->end());
      }
      const U pass = c.template_index == 0 ? 0 : c.template_index + (t->count ? 0 : 3);
      if (pass == 1) return void(c.list.fill(c.pass, 0, 96, 0));
      if (pass == 3) return void(c.list.copy(c.pass, 0, 0, 96));
      if (pass == 5) return void(c.list.copy(c.pass, 0, 0, A(c.width) * c.height * 4));
      auto* e = c.open();
      if (!e) return;
      const auto h = [&](U u) { return e->handle(c.uses[u][0]); };
      if (pass == 2 || pass == 4) {
        CountPush p{e->address(c.uses[0][0]), h(1), h(2), c.width, c.height};
        e->dispatch(c.pipelines[pass / 2], &p, sizeof p, groups(c.width), groups(c.height));
        return void(e->end());
      }
      const auto& n = *c.nodes[0];
      const U nodes = U(n.inputs[2].size()), round = n.inputs[3].empty() ? 0 : 1;
      DecidePush p{h(0), h(1), h(2), {h(1), h(1), h(1)}, h(0), h(3), c.width, c.height, nodes, round, t->witness, t->reach | t->quorum << 8, n.params[0].u, t->pattern};
      for (U k = 0; k < nodes; ++k) p.own[k] = h(4 + k);
      if (round) p.part = h(4 + nodes);
      e->dispatch(c.pipelines[0], &p, sizeof p, groups(c.width), groups(c.height));
      e->end();
    };
    ASSERT_NO_FATAL_FAILURE(add(r, std::move(k), std::move(i)));
  }
  {  // The lamps' shares of both.
    NodeKind k;
    k.id = kSharesOf, k.stage = Stage::Data, k.inputs = {port("seen"), port("kept"), port("light"), port("own")}, k.output = as_port(0), k.params = {word("which")};
    Implementation i;
    i.id = "shares", i.forms = {view3d::kLampSharesForm, "", {{view3d::kSurfacesForm, view3d::kDrawnForm}, {kKeptForm}, {kLightKeptForm}, {view3d::kLampSharesForm}}};
    i.exec.modules = {light_module}, i.exec.pipelines = {light_pipeline("csShares")};
    i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      PassTemplate p;
      p.name = "study.shares";
      p.uses = {{SlotRef::input(0, 0, view3d::SurfacesK), Read, cs}, {SlotRef::input(0, 0, view3d::SurfacesMore), Read, cs}, {SlotRef::input(1), Read, cs}, {SlotRef::input(2, 0, 1), Read, cs}, {SlotRef::input(2, 0, 3), Read, cs},
                {SlotRef::input(3, 0, 0), Read, cs}, {SlotRef::input(3, 0, 1), Read, cs}, {SlotRef::output(Port::Main, 0), Write, cs}, {SlotRef::output(Port::Main, 1), Write, cs}};
      f.passes = {p};
      return f;
    };
    i.exec.outputs = [=](const SizeContext& c) { return std::vector<std::vector<A>>{{0, kRestRoom(c.width, c.height) * 4}}; };
    i.exec.sizes = [](const SizeContext&) { return Sizes{}; };
    i.exec.record = [=](RecordContext& c) {
      auto* e = c.open();
      if (!e) return;
      const auto h = [&](U u) { return e->handle(c.uses[u][0]); };
      SharesPush p{e->address(c.uses[6][0]), e->address(c.uses[4][0]), e->address(c.uses[8][0]), h(0), h(1), h(2), h(3), h(5), h(7), c.width, c.height, U(kRestRoom(c.width, c.height)), c.nodes[0]->params[0].u};
      e->dispatch(c.pipelines[0], &p, sizeof p, groups(c.width), groups(c.height));
      e->end();
    };
    ASSERT_NO_FATAL_FAILURE(add(r, std::move(k), std::move(i)));
  }
  {  // The light from all round of both.
    NodeKind k;
    k.id = kRoundOf, k.stage = Stage::Data, k.inputs = {port("seen"), port("kept"), port("light"), port("own")}, k.output = as_port(0);
    Implementation i;
    i.id = "round", i.forms = {view3d::kAroundForm, "", {{view3d::kSurfacesForm, view3d::kDrawnForm}, {kKeptForm}, {kLightKeptForm}, {view3d::kAroundForm}}};
    i.exec.modules = {light_module}, i.exec.pipelines = {light_pipeline("csRound")};
    i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      PassTemplate p;
      p.name = "study.round";
      p.uses = {{SlotRef::input(0, 0, view3d::SurfacesK), Read, cs}, {SlotRef::input(0, 0, view3d::SurfacesMore), Read, cs}, {SlotRef::input(1), Read, cs}, {SlotRef::input(2, 0, 2), Read, cs}, {SlotRef::input(2, 0, 3), Read, cs}};
      for (U k = 0; k < 4; ++k) p.uses.push_back({SlotRef::input(3, 0, k), Read, cs});
      for (U k = 0; k < 4; ++k) p.uses.push_back({SlotRef::output(Port::Main, k), Write, cs});
      f.passes = {p};
      return f;
    };
    i.exec.outputs = [=](const SizeContext& c) { return std::vector<std::vector<A>>{{0, 0, 0, kRestRoom(c.width, c.height) * view3d::kAroundBytes}}; };
    i.exec.sizes = [](const SizeContext&) { return Sizes{}; };
    i.exec.record = [=](RecordContext& c) {
      auto* e = c.open();
      if (!e) return;
      const auto h = [&](U u) { return e->handle(c.uses[u][0]); };
      RoundPush p{e->address(c.uses[8][0]), e->address(c.uses[4][0]), e->address(c.uses[12][0]), h(0), h(1), h(2), h(3), h(5), h(6), h(7), h(9), h(10), h(11), c.width, c.height, U(kRestRoom(c.width, c.height)), 0};
      e->dispatch(c.pipelines[0], &p, sizeof p, groups(c.width), groups(c.height));
      e->end();
    };
    ASSERT_NO_FATAL_FAILURE(add(r, std::move(k), std::move(i)));
  }
  {  // A key's light taken from the frame that makes it.
    NodeKind k;
    k.id = kLightTake, k.stage = Stage::Frame, k.conversion = Conversion::Ingest, k.inputs = {port("surfaces"), port("shares", true), port("around", true)}, k.params = {word("nonce")};
    k.output = [](const TypeArgs& a) {  // as large as the surfaces, their margin and all
      ProductType p{Domain::DisplayLinear, Structure::PerPixel, Coverage::None, {}};
      if (const ProductType* seen = a.first(0)) p.raster.grid = seen->raster.grid;
      return p;
    };
    Implementation i;
    i.id = "take", i.forms = {kLightTakeForm, "", {{view3d::kSurfacesForm, view3d::kDrawnForm}, {view3d::kLampSharesForm}, {view3d::kAroundForm}}};
    i.exec.modules = {light_module}, i.exec.pipelines = {light_pipeline("csTake")};
    i.exec.plan = [](std::span<const NodeShape> n, const PlanContext&) {
      Fragment f;
      f.slots = {{"found"}};
      PassTemplate p, q;
      p.name = "study.take";
      p.uses = {{SlotRef::own(0), Write, cs}, {SlotRef::input(0, 0, view3d::SurfacesK), Read, cs}};
      for (U k = 0; k < n[0].inputs[1].size(); ++k) p.uses.push_back({SlotRef::input(1, std::int32_t(k), 0), Read, cs});
      if (!n[0].inputs[2].empty()) for (U k = 0; k < 3; ++k) p.uses.push_back({SlotRef::input(2, 0, k), Read, cs});
      q.name = "study.take", q.kind = gpu::PassKind::Copy, q.uses = {{SlotRef::own(0), Read, cp}, {SlotRef::output(), Write, cp}};
      f.passes = {p, q};
      return f;
    };
    i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{A(c.width) * c.height * 48}}; };
    i.exec.sizes = [](const SizeContext& c) { Sizes s; s.slots = {A(c.width) * c.height * 48}; return s; };
    i.exec.record = [](RecordContext& c) {
      if (c.template_index) return void(c.list.copy(c.pass, 0, 0, c.sizes.slots[0]));
      auto* e = c.open();
      if (!e) return;
      const auto h = [&](U u) { return e->handle(c.uses[u][0]); };
      const U nodes = U(c.nodes[0]->inputs[1].size()), round = c.nodes[0]->inputs[2].empty() ? 0 : 1;
      LightCarryPush p{};
      p.bytes = e->address(c.uses[0][0]), p.k = h(1), p.width = c.width, p.height = c.height, p.nodes = nodes, p.has_round = round;
      for (U k = 0; k < nodes; ++k) p.own[k] = h(2 + k);
      if (round) p.part = h(2 + nodes), p.a = h(3 + nodes), p.b = h(4 + nodes);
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
  t->key_by = U(std::stoul(text("PLD_KEY_BY", "1"))), t->even = std::stof(text("PLD_EVEN", "0")), t->coarse = text("PLD_COARSE", "0") == "1";
  t->key_margin = U(std::stoul(text("PLD_KEY_MARGIN", text("PLD_FORM", "light") == "light" ? "128" : "0")));
  t->sharp = text("PLD_SHARP", "0") == "1", t->show = text("PLD_SHOW", "0") == "1", t->mask = text("PLD_MASK", "1") == "1", t->count = text("PLD_COUNT", "1") == "1";
  t->light = text("PLD_FORM", "light") == "light";
  t->prove = text("PLD_PROVE", "0") == "1";
  const std::string lists = text("PLD_LISTS", "");
  t->lists = !lists.empty();
  t->threshold = std::stof(text("PLD_THRESHOLD", t->light ? ".03" : "2"));
  t->witness = std::stof(text("PLD_WITNESS", "0")), t->reach = U(std::stoul(text("PLD_REACH", "1")));
  t->quorum = U(std::stoul(text("PLD_QUORUM", "1"))), t->lone = U(std::stoul(text("PLD_LONE", "0"))), t->grow = U(std::stoul(text("PLD_GROW", "0"))); t->fast = text("PLD_FAST", "0") != "0", t->told = text("PLD_FAST", "0") == "2"; t->both = text("PLD_BOTH", "0") == "1"; t->parts = U(std::stoul(text("PLD_PARTS", "1023")));
  t->seed = std::stof(text("PLD_SEED", ".1")), t->seeds = U(std::stoul(text("PLD_SEEDS", "2")));
  {
    std::stringstream list(text("PLD_CLOSE", ""));
    for (std::string p; std::getline(list, p, ',');) t->close.push_back(U(std::stoul(p)));
  }
  if (const std::string p = text("PLD_PATTERN", ""); !p.empty()) {
    const auto slash = p.find('/');
    const std::string kind = p.substr(0, slash);
    t->pattern = (kind == "none" ? 1 : kind == "all" ? 2 : kind == "tiles" ? 3 : 4) | (slash == std::string::npos ? 1 : U(std::stoul(p.substr(slash + 1)))) << 8;
  }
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
  const auto key_preset = preset_of(t->width * t->key_size / t->key_by, t->height * t->key_size / t->key_by, 1, text("PLD_KEY_RAYS", "fine") == "fine");
  const auto made = [&](const auto& preset) { return std::getenv("PLD_LAZY") ? source::begin_pipelines(*registry, *preset, *dev) : source::warm_pipelines(*registry, *preset, *dev); };
  const auto pipelines = made(frame_preset);
  const auto key_pipelines = t->levels.empty() ? pipelines : made(key_preset);

  source::Study study;
  study.casters = [](const auto&, const auto&) { return std::vector<std::shared_ptr<const rays::Casters>>{}; };
  std::vector<Input> saw_surfaces, saw_shares, saw_around;
  study.add = [&](GraphBuilder& b, const graph::Seen& seen, const std::shared_ptr<const scene::FrameDescription>&) {
    if (t->light && saw_surfaces.empty()) return seen.view.node;  // nothing in 3D at that instant: a key that shows nothing
    if (t->light) return b.add(kLightTake, {Value::u32(++t->nonce)}, {saw_surfaces, saw_shares, saw_around});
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
  std::string lacks_to;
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
        if (name.find("study") != std::string::npos && words.size() == 24) {
          *says << (std::exchange(one, false) ? "[" : ",[");
          for (U k = 0; k < 24; ++k) *says << (k ? "," : "") << words[k];
          *says << "]";
        }
      *says << "]";
      if (t->coarse) {
        *says << ",\"coarse\":[";
        for (bool one = true; const auto& [name, words] : said)
          if (name.find("study.decide") != std::string::npos && words.size() == 40) {
            *says << (std::exchange(one, false) ? "[" : ",[");
            for (U k = 0; k < 40; ++k) *says << (k ? "," : "") << words[k];
            *says << "]";
          }
        *says << "]";
      }
      if (t->prove) {
        *says << "," << t->told_of << ",\"marks\":[";
        for (bool one = true; const auto& [name, words] : said)
          if (name.find("study.decide") != std::string::npos && words.size() == 160) {
            *says << (std::exchange(one, false) ? "[" : ",[");
            for (U k = 0; k < 160; ++k) *says << (k ? "," : "") << words[k];
            *says << "]";
          }
        *says << "]";
      }
      if (t->lists && !lacks_to.empty()) {
        // The nodes in the order that the frame has them: the first view, the second in its tiles, the layer under the first.
        std::map<U, const std::vector<U>*> views;
        for (const auto& [name, words] : said)
          if (const auto at = name.find("study.decide#"); at != std::string::npos && words.size() > 1000) views[U(std::stoul(name.substr(at + 13)))] = &words;
        const auto casting = view3d::casting_lamps(*shown->scene3);
        const bool round = shown->around != nullptr;
        std::ofstream about(lacks_to + ".json");
        about << "{\"frame\":" << frame << ",\"casting\":[";
        for (std::size_t k = 0; k < casting.size(); ++k) about << (k ? "," : "") << casting[k];
        about << "],\"round\":" << round << ",\"views\":[";
        U v = 0;
        for (const auto& [node, words] : views) {
          // The wide view is the picture with a margin on every side.
          U margin = 0;
          while (A(t->width + 2 * margin) * (t->height + 2 * margin) < words->size()) ++margin;
          const U width = t->width + 2 * margin;
          ASSERT_EQ(A(width) * (t->height + 2 * margin), words->size());
          std::vector<U> list{0};
          for (std::size_t p = 0; p < words->size(); ++p) {
            const U w = (*words)[p], surfaces = w & 255, off = w >> 8;
            const bool unseen = off >> 10 & 1;
            for (U s = 0; off && s < surfaces; ++s) {
              for (U k = 0; k < casting.size() && k < 9; ++k) if (unseen || (off >> k & 1)) list.push_back(U(p % width) | U(p / width) << 16), list.push_back(s | casting[k] << 4);
              if (round && (unseen || (off >> 9 & 1))) list.push_back(U(p % width) | U(p / width) << 16), list.push_back(s | 255u << 4);
            }
          }
          list[0] = U(list.size() / 2);
          std::ofstream(lacks_to + "-v" + std::to_string(v) + ".list", std::ios::binary).write(reinterpret_cast<const char*>(list.data()), std::streamsize(list.size() * 4));
          about << (v ? "," : "") << "{\"width\":" << width << ",\"height\":" << t->height + 2 * margin << ",\"margin\":" << margin << ",\"entries\":" << list[0] << "}";
          ++v;
        }
        about << "]}\n";
      }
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
  if (!t->levels.empty()) {
    roots.trial.kept = [&, t](GraphBuilder& b, NodeRef seen, U step) {
      t->step_of = step;
      std::vector<std::array<U, 2>> pairs;
      std::vector<Input> keys;
      for (const std::int64_t k : t->keys_of(at, &pairs)) keys.push_back(Input::of(b.add(t->light ? kLightKey : kKey, {Value::u32(U(k)), Value::u32(t->key_width()), Value::u32(t->key_height()), Value::u32(0)}, {})));
      U word = 0;
      for (std::size_t l = 0; l < pairs.size(); ++l) word |= (pairs[l][0] | pairs[l][1] << 4) << 8 * l;
      return b.add(t->light ? kLightKept : kKept, {Value::u32(U(at)), Value::u32(step), Value::u32(U(pairs.size())), Value::u32(word), Value::u32(t->count), Value::u32(++t->nonce)}, {{Input::of(seen)}, std::move(keys)});
    };
    if (t->light) {
      const auto decide = [&, t](GraphBuilder& b, NodeRef seen, NodeRef kept, std::vector<Input> shares, std::vector<Input> around) {
        const U step = t->step_of;
        return b.add(kDecide, {Value::u32(U(at)), Value::u32(t->count), Value::u32(++t->nonce), Value::u32(t->lists), Value::u32(step), Value::u32(t->prove)}, {{Input::of(seen)}, {Input::of(kept)}, std::move(shares), std::move(around)});
      };
      // With PLD_MASK=1 what is read is not asked again. With witnesses all of it is, so that the picture is the form's and the time is not.
      auto known = std::make_shared<std::optional<NodeRef>>();
      if (t->mask) roots.trial.mask = [=](GraphBuilder& b, NodeRef seen, NodeRef kept) {
        *known = decide(b, seen, kept, {}, {});
        return b.add(kMask, {}, {{Input::of(seen)}, {Input::of(**known)}});
      };
      roots.trial.light = [=](GraphBuilder& b, NodeRef seen, NodeRef kept, std::vector<Input>& shares, std::vector<Input>& around) {
        const NodeRef taken = t->mask ? **known : decide(b, seen, kept, shares, around);
        for (std::size_t k = 0; k < shares.size(); ++k) shares[k] = Input::of(b.add(kSharesOf, {Value::u32(U(k))}, {{Input::of(seen)}, {Input::of(taken)}, {Input::of(kept)}, {shares[k]}}));
        for (Input& a : around) a = Input::of(b.add(kRoundOf, {}, {{Input::of(seen)}, {Input::of(taken)}, {Input::of(kept)}, {a}}));
      };
    } else {
      if (t->mask) roots.trial.mask = [](GraphBuilder& b, NodeRef seen, NodeRef kept) { return b.add(kMask, {}, {{Input::of(seen)}, {Input::of(kept)}}); };
      roots.trial.merge = [t](GraphBuilder& b, NodeRef kept, NodeRef lit) { return b.add(kMerge, {Value::u32(t->show)}, {{Input::of(kept)}, {Input::of(lit)}}); };
    }
  }
  const double warm = std::stod(text("PLD_WARM", "0"));
  const auto all = [&](std::int64_t f, bool says) {
    at = f;
    for (const std::int64_t k : t->levels.empty() ? std::vector<std::int64_t>{} : t->keys_of(f)) {
      if (t->keys.contains(k)) continue;
      std::ostringstream line;
      source::study() = &study;
      graph::TodayRoots of{{}, false, false, false};
      saw_surfaces.clear(), saw_shares.clear(), saw_around.clear();
      if (t->light && t->key_margin) of.trial.wider = {t->key_width(), t->key_height()};
      of.trial.saw = [&](NodeRef seen, const std::vector<Input>& shares, const std::vector<Input>& around) { saw_surfaces = {Input::of(seen)}, saw_shares = shares, saw_around = around; };
      draw(k, key_preset, key_pipelines, of, &line);
      source::study() = nullptr;
      ASSERT_FALSE(testing::Test::HasFatalFailure());
      ASSERT_TRUE(shown->scene3);
      Key& key = t->keys[k];
      key.width = t->key_width(), key.height = t->key_height(), key.margin = t->key_margin * t->key_size / t->key_by, key.of = shown;
      if (t->light && saw_surfaces.empty()) bytes.assign(std::size_t(key.width) * key.height * 48, 0);
      ASSERT_EQ(bytes.size(), std::size_t(key.width) * key.height * (t->light ? 48 : 16));
      key.bytes = bytes;
      if (says) out << "{\"key\":" << k << "," << line.str() << "}\n";
    }
    if (t->prove) {
      const std::int64_t L = t->levels.at(0), first = f / L * L;
      t->at = f;
      for (std::int64_t k = first; k <= std::min(first + L, t->last); ++k) {
        if (t->moments.contains(k)) continue;
        ir::Diagnostics d;
        source::Blur blur;
        blur.shutter = {1, 360}, blur.only_3d = true, blur.lit = true;
        const auto described = workers->describe(k, blur, d);
        ASSERT_TRUE(described) << k;
        t->moments[k] = moment_of(*described);
      }
      std::erase_if(t->moments, [&](const auto& of) { return of.first < first; });
    }
    std::erase_if(t->keys, [&](const auto& of) { return of.first + 70 < f || of.first > f + 70; });
    std::ostringstream line;
    lacks_to = says && t->lists ? lists + "/" + std::to_string(f) : "";
    ASSERT_NO_FATAL_FAILURE(draw(f, frame_preset, pipelines, roots, &line));
    lacks_to.clear();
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
