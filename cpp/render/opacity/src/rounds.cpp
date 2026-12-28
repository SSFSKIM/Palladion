#include "palladion/render/opacity/rounds.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <stdexcept>
#include <utility>

#include "palladion/render/package/node.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/view3d/view.h"
#include "palladion/shaders/pld_opacity_shaders.h"

namespace palladion::render::opacity {
namespace {
using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;
using enum gpu::Access;

// rays/ray_asks.slang's, and opacity/heads.slang's.
struct RayAsks {
  Bytes values, lists, words;
  U phase, keys, room, pad, instances[kMostScenes];
};
constexpr U kHead = 4, kThreads = 64, kMostWords = 0x7fffffff;  // the highest bit is ray_asks.slang's kNoRoom
struct HeadsPush {
  Bytes writes, reads, values, lists, words;
  U keys, room, across, first, instances[kMostScenes];
};
static_assert(sizeof(HeadsPush) == shaders::push::heads::gHeads::size);

enum Slot : U { Words, Writes, Reads, Counted, kOwn };  // after Asked's
constexpr U kPorts = 3, kMore = 3;                      // uses of a pass that follows rays, after its own: the node's values, Words and Asked's Work
constexpr char kWrites[] = ".writes", kHeads[] = "opacity.askers", kCounts[] = "opacity.counted";
constexpr char kEntries[] = "opacity entries", kAskers[] = "ray askers", kRayWords[] = "ray words";

Bytes count(const Sizes& s, const char* name) { return std::ranges::find(s.counts, name, &Count::name)->total; }

struct Shaded {
  Executable of;  // the node's own
  RoundsOf rounds;
  std::shared_ptr<const Asked> asked;
  U heads = 0;  // its pipeline

  U slot(U which) const { return rounds.slots + Asked::kSlots + which; }
  bool follows(const std::string& pass) const { return std::ranges::find(rounds.passes, pass) != rounds.passes.end(); }

  // By RayAsks::instances, null where the node has none.
  std::array<const rays::Casters*, kMostScenes> casters(const Node& n, const void* frame) const {
    const auto& data = regions::FrameContext::from(frame).producers.rays;
    if (!data) throw std::invalid_argument("opacity: a node that follows rays has no casters in its frame's data");
    std::array<const rays::Casters*, kMostScenes> out{};
    for (U k = 0; k < rounds.scenes; ++k)
      if (const ir::Hash& key = n.params[n.params.size() - rounds.scenes + k].hash; key != ir::Hash{}) out[k] = &data->casters(key);
    return out;
  }
  template <class F>
  auto with(const Node& n, const void* frame, Bytes entries, F&& f) const {
    std::vector<const rays::Casters*> scenes;
    for (const rays::Casters* c : casters(n, frame))
      if (c) scenes.push_back(c);
    return f(Asked::Room{scenes, entries});
  }

  Fragment plan(std::span<const NodeShape> nodes, const PlanContext& pc) const {
    constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
    const NodeShape& n = nodes.front();
    Fragment f = of.plan(nodes, pc);
    if (f.slots.size() != rounds.slots || f.capacities.size() != rounds.capacities || f.judged.size() != rounds.judged || !f.complements.empty())
      throw std::logic_error("opacity: the node's fragment is not as RoundsOf says");
    f.cpu = true;
    for (SlotTemplate& s : Asked::slots()) f.slots.push_back(std::move(s));
    f.slots.insert(f.slots.end(), {SlotTemplate{"ray words"}, SlotTemplate{"rays write"}, SlotTemplate{"rays read"}, SlotTemplate{"ray words counted", gpu::SlotKind::Bytes, gpu::Memory::Readback}});
    for (const U t : rounds.tables) f.slots.push_back(f.slots.at(t));  // each pass has one of its own
    f.capacities.insert(f.capacities.end(), {kEntries, kRayWords});
    f.judged.push_back({"opacity", {rounds.slots + Asked::Reported, slot(Counted)}});

    const SlotRef values = SlotRef::own(rounds.values), work = SlotRef::own(rounds.slots + Asked::Work), words = SlotRef::own(slot(Words));
    const auto stands_in = [&](PassTemplate p, Slot head) {
      const auto use = std::ranges::find(p.uses, values, &UseTemplate::slot);
      if (use == p.uses.end()) throw std::logic_error("opacity: " + p.name + " reads no values");
      use->slot = SlotRef::own(slot(head));
      if (p.table && head == Writes) {
        const auto at = std::ranges::find(rounds.tables, *p.table);
        if (at == rounds.tables.end()) throw std::logic_error("opacity: " + p.name + " has a table that RoundsOf doesn't say");
        const U other = slot(kOwn) + U(at - rounds.tables.begin());
        std::ranges::find(p.uses, SlotRef::own(*p.table), &UseTemplate::slot)->slot = SlotRef::own(other), p.table = other;
      }
      const gpu::Access access = head == Writes ? ReadWrite : Read;
      p.uses.insert(p.uses.end(), {{values, Read, cs}, {words, access, cs}, {work, access, cs}});
      return p;
    };
    std::vector<PassTemplate> passes = asked->begin(n);
    bool any = false;
    for (PassTemplate& p : f.passes) {
      if (!follows(p.name)) {
        passes.push_back(std::move(p));
        continue;
      }
      PassTemplate clear{kHeads, gpu::PassKind::Compute, 0, Axis::None, {{words, any ? ReadWrite : Write, cs}, {SlotRef::own(slot(Writes)), Write, cs}, {SlotRef::own(slot(Reads)), Write, cs}, {values, Read, cs}, {work, Read, cs}}, {}, {}};
      clear.cost = Cost{Cost::Fs::fs(5'000'000'000), {}, {{kAskers, Cost::Fs::fs(60'000)}}};
      passes.push_back(std::move(clear)), any = true;
      PassTemplate writes = stands_in(p, Writes);
      writes.name += kWrites;
      passes.push_back(std::move(writes));
      passes.push_back(asked->groups()), passes.push_back(asked->answers(n, words));
      passes.push_back(stands_in(std::move(p), Reads));
    }
    if (!any) throw std::logic_error("opacity: no pass of the node's follows rays");
    passes.push_back(asked->report());
    passes.push_back({kCounts, gpu::PassKind::Copy, 0, Axis::None, {{words, Read, copy}, {SlotRef::own(slot(Counted)), Write, copy}}, {}, {}});
    f.passes = std::move(passes);
    return f;
  }

  Sizes sizes(const SizeContext& c) const {
    Sizes s = of.sizes(c);
    if (!s.error.empty()) return s;
    if (s.slots.size() != rounds.slots) throw std::logic_error("opacity: the node sizes other slots than RoundsOf says");
    const Bytes askers = rounds.askers(c, s), entries = c.learned[rounds.capacities].value_or(Asked::kFirstEntries);
    const Bytes words = std::max<Bytes>(c.learned[rounds.capacities + 1].value_or(std::max<Bytes>(askers, 1u << 16)), 2), all = kHead + askers + words;
    with(*c.nodes.front(), c.frame, entries, [&](Asked::Room r) { asked->sizes(c, r, s); });
    if (!s.error.empty()) return s;
    if (all > kMostWords || (c.slot_bytes_limit && 4 * all > c.slot_bytes_limit)) {
      s.error = "the rays that go through surfaces that shaders make see-through need more words than a buffer of this machine holds";
      return s;
    }
    s.slots.insert(s.slots.end(), {4 * all, sizeof(RayAsks), sizeof(RayAsks), 4 * kHead});
    for (const U t : rounds.tables) s.slots.push_back(Bytes(s.slots.at(t)));
    if (!s.extents.empty()) s.extents.resize(s.slots.size());
    s.counts.insert(s.counts.end(), {{kEntries, entries, 1}, {kAskers, askers, std::nullopt}});
    return s;
  }

  void cpu(const CpuContext& c) const {
    if (of.cpu) of.cpu(c);
    const Node& n = *c.nodes.front();
    with(n, c.frame, count(c.sizes, kEntries), [&](Asked::Room r) { asked->put(c, r, n.params[rounds.step].u); });
  }

  void record(RecordContext& c) const {
    const std::string& name = c.tmpl.name;
    if (name == kCounts) return void(c.list.copy(c.pass, 0, 0, 4 * kHead));
    if (name == "opacity.report") return asked->record_report(c);
    if (name == kHeads) return clear(c);
    if (name.starts_with("opacity.")) {
      const Node& n = *c.nodes.front();
      return with(n, c.frame, count(c.sizes, kEntries), [&](Asked::Room r) {
        if (name == "opacity.groups") asked->record_groups(c, r);
        else if (name == "opacity.answers") asked->record_answers(c, r, 0);
        else asked->record_begin(c, r, c.template_index);
      });
    }
    // A pass of the node's own, by its place among those, and with the uses that it knows of.
    const U at = c.template_index;
    U own = 0;
    for (U k = 0; k < at; ++k) {
      const std::string& before = c.fragment->passes[k].name;
      own += !before.starts_with("opacity.") && !before.ends_with(kWrites);
    }
    const auto uses = c.uses;
    c.template_index = own;
    if (name.ends_with(kWrites) || follows(name)) c.uses = uses.first(uses.size() - kMore);
    of.record(c);
    c.template_index = at, c.uses = uses;
  }

  void clear(RecordContext& c) const {
    auto* e = c.open();
    if (!e) return;
    const auto address = [&](U use) { return e->address(c.uses[use][0]); };
    const Bytes keys = count(c.sizes, kAskers), groups = (kHead + keys + kThreads - 1) / kThreads, across = std::min<Bytes>(groups, 32768);
    HeadsPush push{address(1), address(2), address(3), address(4), address(0), U(keys), U(c.sizes.slots[slot(Words)] / 4), U(across * kThreads), U(c.tmpl.uses[0].access == Write), {}};
    U before = 0;
    for (U k = 0; const rays::Casters* of : casters(*c.nodes.front(), c.frame)) {
      push.instances[k++] = before;
      if (of) before += of->instances;  // as Asked::first_instance has it
    }
    e->dispatch(c.pipelines[heads], &push, sizeof push, U(across), U((groups + across - 1) / across));
    e->end();
  }

  Judgement judge(U point, std::span<const std::span<const std::byte>> words) const {
    if (point < rounds.judged) return of.judge(point, words);
    Judgement j;
    Asked::judge(j, rounds.capacities, words[0]);
    std::array<U, kHead> w{};
    std::memcpy(w.data(), words[1].data(), sizeof w);
    const U wanted = std::max(w[0], w[1]);
    if (wanted > w[2]) j.overflowed(rounds.capacities + 1, wanted);
    else j.needed(rounds.capacities + 1, wanted);
    return j;
  }

  bool fits(const FitContext& c) const {
    if (of.fits && !of.fits(c)) return false;
    return !c.frame || !regions::FrameContext::from(c.frame).producers.rays || with(*c.nodes.front(), c.frame, Asked::kFirstEntries, [&](Asked::Room r) { return asked->fits(c, r); });
  }
};
}  // namespace

void register_shaded_kind(Registry& r, const std::string& kind, U scenes) {
  const NodeKind* of = r.kind(kind);
  if (!of) throw std::logic_error("opacity: no kind " + kind);
  NodeKind k = *of;
  k.id += kShaded;
  for (const char* name : {"opacity surfaces", "opacity rows"}) {
    PortDecl p;
    p.name = name, p.structure = Structure::Records, p.list = true;
    k.inputs.push_back(p);
  }
  PortDecl textures;
  textures.name = "opacity textures", textures.list = true;
  k.inputs.push_back(textures);
  const auto param = [&](std::string name) {
    ParamDecl p;
    p.name = std::move(name), p.type = ParamType::Hash;
    k.params.push_back(p);
  };
  param("opacity view"), param("opacity scene");
  for (U s = 0; s < scenes; ++s) param("opacity of " + std::to_string(s));
  std::string error;
  if (!r.add_kind(std::move(k), &error)) throw std::logic_error("opacity: " + error);
}

Implementation shaded(Implementation i, std::shared_ptr<const package::Package> package, gpu::DeviceClass cls, RoundsOf rounds) {
  auto all = std::make_shared<Shaded>();
  all->of = i.exec, all->rounds = std::move(rounds);
  i.kind += kShaded;
  i.classes = {cls};
  const U ports = U(i.forms.inputs.size());
  i.forms.inputs.insert(i.forms.inputs.end(), {{}, {rows::kForm}, package::texel_forms()});
  all->asked = std::make_shared<const Asked>(std::move(package), i.exec, cls, all->rounds.slots, Asked::Ports{ports, ports + 1, ports + 2});
  all->heads = U(i.exec.pipelines.size());
  i.exec.modules.push_back(shaders::heads());
  i.exec.pipelines.push_back(gpu::ComputePipelineDesc{i.exec.modules.back(), "csHeads", kHeads});
  const std::shared_ptr<const Shaded> s = std::move(all);
  i.exec.plan = [s](std::span<const NodeShape> nodes, const PlanContext& pc) { return s->plan(nodes, pc); };
  i.exec.sizes = [s](const SizeContext& c) { return s->sizes(c); };
  i.exec.cpu = [s](const CpuContext& c) { s->cpu(c); };
  i.exec.record = [s](RecordContext& c) { s->record(c); };
  i.exec.judge = [s](U point, std::span<const std::span<const std::byte>> words) { return s->judge(point, words); };
  i.exec.fits = [s](const FitContext& c) { return s->fits(c); };
  return i;
}

// How wide a picture's pixel is counts to a line of so many of them, and all that a shader is given is the scene's.
std::vector<Value> params_of(const scene::FrameDescription& d, std::span<const std::shared_ptr<const rays::Casters>> scenes) {
  std::vector<Value> out{Value::of(d.view->hash), Value::of(d.scene3->hash)};
  for (const auto& c : scenes) out.push_back(Value::of(c ? c->key : ir::Hash{}));
  return out;
}

bool asked(const rays::Casters& c) {
  const scene::Scene3& s = *c.description->scene3;
  const auto says = [&](U draw) { return scene::shader_fades(s.draw(draw)); };
  return std::ranges::any_of(c.parts, [&](const rays::Casters::Part& p) { return says(p.draw) || std::ranges::any_of(p.more, says); }) ||
         std::ranges::any_of(c.copies, [&](const rays::CopiesOf& of) { return says(of.index & 0xffffffu); });
}

}  // namespace palladion::render::opacity
