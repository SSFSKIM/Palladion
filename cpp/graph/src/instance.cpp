#include "palladion/graph/instance.h"

#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <limits>
#include <map>
#include <mutex>
#include <numeric>
#include <set>
#include <utility>

#include "palladion/graph/key.h"
#include "palladion/graph/registry.h"
#include "palladion/scene/encoder.h"

namespace palladion::graph {

const char* name(NeededInput::Verdict v) {
  switch (v) {
    case NeededInput::Verdict::Granted: return "granted";
    case NeededInput::Verdict::AnsweredWhole: return "answered whole";
    case NeededInput::Verdict::IdsDemanded: return "ids demanded";
    case NeededInput::Verdict::NotRecycled: return "not recycled";
    case NeededInput::Verdict::NotRecyclable: return "not recyclable";
    case NeededInput::Verdict::ProducedElsewhere: return "produced elsewhere";
  }
  return "?";
}

const char* name(Answer a) {
  switch (a) {
    case Answer::Read: return "read";
    case Answer::Publish: return "publish";
    case Answer::Keep: return "keep";
  }
  return "?";
}

// ---- The local implementations of the interfaces --------------------------------------------------------------

std::optional<std::uint64_t> LocalCapacityTable::get(const CapacityId& id) const {
  auto it = table_.find(id);
  return it == table_.end() ? std::nullopt : std::optional(it->second);
}

void LocalCapacityTable::learn(const CapacityId& id, std::uint64_t demand) {
  std::uint64_t& v = table_[id];
  v = std::max(v, demand);
}

std::shared_ptr<gpu::Product> LocalResolver::find(const ir::Hash& key) const {
  auto it = store_.find(key);
  return it == store_.end() ? nullptr : it->second.product;
}

/// Of one kind: the same texture, or as many bytes.
static bool same_extent(const gpu::ComponentDesc& a, const gpu::ComponentDesc& b) {
  return a.kind == gpu::SlotKind::Texture ? a.texture == b.texture : a.bytes == b.bytes;
}
static const char* kind_text(gpu::SlotKind k) {
  return k == gpu::SlotKind::Texture ? "a texture" : k == gpu::SlotKind::Structure ? "structures" : "bytes";
}

static bool same_components(const gpu::Product& p, std::span<const gpu::ComponentDesc> c) {
  if (p.components() != c.size()) return false;
  for (std::size_t k = 0; k < c.size(); ++k) {
    const gpu::ComponentDesc& d = p.component(k);
    if (d.kind != c[k].kind) return false;
    if (!same_extent(d, c[k])) return false;
  }
  return true;
}

Resolution LocalResolver::resolve(const ProductRequest& r) {
  asked_.push_back(r.key);
  const auto answer_absent = [&]() {
    Answer a = policy ? policy(r) : Answer::Publish;
    return a == Answer::Read ? Answer::Publish : a;
  };
  if (r.fresh) return {Answer::Keep, nullptr, {}};
  const bool own = !own_unit || own_unit(r);
  bool again = false;  // held and to be produced again: published whatever the policy
  if (auto it = store_.find(r.key); it != store_.end()) {
    Held& h = it->second;
    const bool same = std::ranges::equal(h.names, r.names, [](const auto& a, const auto& b) { return a.lock() == b; });
    switch (h.product->state()) {
      case gpu::ProductState::Complete:
        if (same) return {Answer::Read, h.product, h.split, true, !trusted || trusted(r)};
        again = true;
        break;
      case gpu::ProductState::Producing:
        if (same) return {Answer::Read, h.product, h.split};
        again = true;
        break;
      case gpu::ProductState::Empty:
        if (same && same_components(*h.product, r.components)) {
          h.split = r.split;
          return {Answer::Publish, h.product, {}, own};
        }
        again = true;
        break;
      case gpu::ProductState::Failed: again = true; break;
      case gpu::ProductState::Refused: break;
    }
    store_.erase(it);
  }
  if (!again && answer_absent() == Answer::Keep) return {Answer::Keep, nullptr, {}};
  auto p = device_->product(*budget_, r.components, r.label);
  if (p->state() == gpu::ProductState::Refused) return {Answer::Keep, nullptr, {}};
  store_[r.key] = {p, r.split, {r.names.begin(), r.names.end()}};
  return {Answer::Publish, p, {}, own};
}

ir::Hash stored_layout(const std::string& form, std::uint64_t slot_bytes_limit) {
  return scene::Encoder("palladion.graph.stored-layout.v1").u64(form.size()).raw(form.data(), form.size()).u64(slot_bytes_limit).done();
}

std::optional<std::uint32_t> product_slot_key(std::uint32_t node, Port port, std::uint32_t component, std::uint32_t part,
                                              bool shadow) {
  if (node >= kMaxSlotKeyNodes || component >= 8 || part >= 1024) return std::nullopt;
  return ((node + 1) << 16) | (std::uint32_t(port) << 14) | (std::uint32_t(shadow) << 13) | (component << 10) | part;
}
std::optional<std::uint32_t> own_slot_key(std::uint32_t node, std::uint32_t tmpl, bool shadow) {
  if (node >= kMaxSlotKeyNodes || tmpl >= 0x4000) return std::nullopt;
  return ((node + 1) << 16) | 0x8000 | (std::uint32_t(shadow) << 14) | tmpl;
}

/// check_unit, and where L5.parts refuses a read of what was not written (a part, rows or the whole), the unit's pass
/// that read it in `read_at` (left as it was otherwise), so its refusal names that pass's node and template.
std::string check_unit_at(const Unit& u, gpu::DeviceClass cls, std::uint32_t* read_at);

namespace {

constexpr std::uint32_t kNone = ~0u;
constexpr std::uint32_t kFrameUnit = ~0u;

std::uint64_t align256(std::uint64_t b) { return (b + 255) / 256 * 256; }

/// Whether a slot is one of the frame's stream regions, which CPU work writes before the recording: a Stream slot but a
/// table (PassTemplate::table), which each recording holds and writes itself.
bool stream_region(const gpu::SlotDecl& d) {
  return d.own == gpu::Ownership::FrameLocal && d.kind == gpu::SlotKind::Bytes && d.memory == gpu::Memory::Stream && !d.recorded;
}

constexpr const char* kPastKeyRoom =
    " is past the slot key's room (a frame holds at most 65,534 nodes, a form 8 components, a component 1,024 parts, a "
    "fragment 16,384 slot templates: instance.h, above SlotSite)";

/// The two encoder kinds the apple_tile order prefers between; the preference loop knows only these.
enum class EncoderKind : int { SharesCompute = 0, OwnEncoder = 1 };

/// The kind of encoder a pass is recorded in on Metal, as the layer states it (gpu.h, Synchronisation): "On Metal a
/// list is recorded in encoders: consecutive compute, copy and fill passes share one compute encoder, a render or
/// native pass is an encoder of its own, and a timestamp ends one; so a change of encoder kind starts a new encoder."
/// The layer's choice, not a necessity: a contract under which a native pass with only compute stages joins the open
/// compute encoder is being measured (N2's M3); if adopted, that case moves to SharesCompute here. The single
/// derivation in N3 until the layer exposes one.
EncoderKind encoder_kind(const gpu::PassDecl& d) {
  switch (d.kind) {
    case gpu::PassKind::Compute:
    case gpu::PassKind::Copy:
    case gpu::PassKind::Fill:
    case gpu::PassKind::BuildStructures: return EncoderKind::SharesCompute;
    default: return EncoderKind::OwnEncoder;  // Render, Native; HandOff and Timestamp are placed after ordering
  }
}

gpu::Access merge(gpu::Access a, gpu::Access b) {
  const bool r = a != gpu::Access::Write || b != gpu::Access::Write;
  const bool w = a != gpu::Access::Read || b != gpu::Access::Read;
  return r && w ? gpu::Access::ReadWrite : w ? gpu::Access::Write : gpu::Access::Read;
}

bool writes(gpu::Access a) { return a != gpu::Access::Read; }

/// Coalesces a pass's use of a part (or of the whole) into its earlier use of the same slot: one whole use makes it
/// whole, and parts are recorded until they cover the slot, every part of one count (UsePart::more).
void coalesce(UsePart& had, const UsePart& use) {
  if (had.parts == 0) return;
  // A use of part 0 of 1 covers the slot alone, whichever of the coalesced uses names it (an arriving one is counted
  // below, as every arriving part is).
  if (use.parts == 0 || had.parts == 1) {
    had.part = had.parts = 0;
    had.more.clear();
    return;
  }
  const std::pair<std::uint16_t, std::uint16_t> p{use.part, use.parts};
  if (p == std::pair{had.part, had.parts} || std::ranges::find(had.more, p) != had.more.end()) return;
  had.more.push_back(p);
  std::vector<bool> have(p.second, false);
  std::uint32_t n = 0;
  const auto count = [&](std::pair<std::uint16_t, std::uint16_t> q) {
    if (q.second == p.second && !have[q.first]) have[q.first] = true, ++n;
  };
  count({had.part, had.parts});
  for (const auto& q : had.more) count(q);
  if (n == p.second) {
    had.part = had.parts = 0;
    had.more.clear();
  }
}

struct Piece {
  std::uint32_t component = 0, part = 0, parts = 1;
  gpu::ComponentDesc desc;
};

using Kept = std::map<std::uint32_t, std::vector<Piece>>;  // product -> whole layout at its written size

struct Carry {
  std::map<std::uint32_t, Kept> units;  // per unit identity
  std::map<std::uint32_t, std::uint32_t> continues;
  std::map<std::uint32_t, std::map<std::uint32_t, StreamWrite>> written;  // per unit identity: Unit::written
  bool frame_done = false;
  std::map<CapacityId, std::uint64_t> demands;
  std::vector<std::uint32_t> picks;
  std::vector<Instance::Settled> settled;
  std::optional<std::vector<std::uint32_t>> only;  // Instance::only
  std::map<Instance::WorkId, std::vector<std::uint32_t>> absent;
};

Instance::WorkId work_id(const Work& w) { return {w.node, w.member, w.chain, w.ids, w.shadow, w.published}; }

/// One pass before ordering.
struct Pending {
  gpu::PassDecl decl;
  std::vector<gpu::UseDecl> uses;
  std::vector<UsePart> parts;
  PassSite site;
  std::string label;
  /// Per use: a later chunk's whole Write of its slot, recorded as a ReadWrite only because of the cut (CutAxis).
  std::vector<std::uint8_t> promoted;
  /// Per use: a Write of the whole slot (no part, no rows): one of the template uses coalesced into it is one, or the
  /// parts its Writes coalesced cover the slot exactly (coalesce, UsePart::more).
  std::vector<std::uint8_t> whole;
};

/// #343: until Vulkan widens transfer-only sources, reuse introduces no write after a copy read (the copy need not be
/// the last of several independent readers), so it keeps a slot so read to itself. A recycled group's check declines
/// such a slot by the same predicate, before the order or the retention changes.
bool copy_isolated(gpu::DeviceClass cls, const gpu::UseDecl& use) {
  return cls == gpu::DeviceClass::VulkanCore && (use.stages & gpu::kStageCopy) && use.access != gpu::Access::Write;
}

/// What reuse shares storage by: two slots' lifetimes share one physical slot only where these agree (with, for a
/// recycled product's slot, its component). A recycled group's check declines a group whose products' slots differ in
/// it, by the same predicate, before the order or the retention changes.
auto reuse_descriptor(const gpu::SlotDecl& d) {
  const auto& t = d.texture;
  return std::tuple(d.kind, d.bytes, t.format, t.width, t.height, t.layers, t.levels, t.samples, t.usage);
}

/// The proof that a Write the time rule cut into chunks (CutAxis) is one whole Write: its chunks (each pass's Chunk, in
/// the order they were emitted) cover the cut axis's `extent` exactly, each after the one before. Reuse's cut-Write arm
/// and a recycled product's first Write both rest on it.
bool exact_cover(const std::vector<const Chunk*>& chunks, std::uint64_t extent) {
  bool exact = !chunks.empty() && chunks.size() == chunks.front()->count;
  for (std::uint32_t k = 0; exact && k < chunks.size(); ++k) {
    const Chunk& c = *chunks[k];
    exact = c.index == k && c.count == chunks.size() && c.begin < c.end && c.begin == (k ? chunks[k - 1]->end : 0) &&
            (k + 1 < chunks.size() || c.end == extent);
  }
  return exact;
}

std::string slot_name(const Unit& u, std::uint32_t s) {
  return "slot " + std::to_string(s) + (s < u.labels.slots.size() ? " '" + u.labels.slots[s] + "'" : std::string());
}
std::string pass_name(const Unit& u, std::uint32_t p) {
  return "pass " + std::to_string(p) + (p < u.labels.passes.size() ? " '" + u.labels.passes[p] + "'" : std::string());
}

// Colour lifetimes only after pass order is fixed. Reuse one slot, not two
// bindings to the same memory: N2 sees the WAR/WAW edges even across lists.
// A temporary starting with a read or part write stays separate so a previous
// lifetime can never mask an L5 initialization error. `declared`: per slot, its
// fragment declares it lifetime-local (SlotTemplate::lifetime_local), which
// lifts the isolation of a byte slot with ReadWrite uses (its first use was
// checked to be a whole Write, `whole` included, before); `cut_group` lifts it
// for a cut whole Write's chunks, whose first chunk's use must show a whole Write
// in `whole` (per use: a coalesced template use wrote the whole slot, which a
// use's cleared part does not prove). `declared` 2 marks a recycled product's
// slot (Fragment::recyclable): declared as above, and a candidate beside the own
// temporaries, sharing only with slots of its descriptor and its component.
// `slot_of`, when given, receives per slot of the unit as it was the physical slot it became.
// `recycled_alone`: the recycled products' slots only, where the device places the rest by lifetime (InstanceContext::placed_by_lifetime).
void reuse_scratch(Unit& u, gpu::DeviceClass cls, const std::vector<std::uint8_t>& declared,
                   const std::vector<std::uint32_t>& cut_group, const std::vector<std::uint8_t>& whole,
                   std::vector<std::uint32_t>* slot_of = nullptr,
                   std::vector<std::uint8_t>* cut_slot = nullptr, bool recycled_alone = false) {
  if (slot_of) {
    slot_of->resize(u.graph.slots.size());
    for (std::uint32_t s = 0; s < slot_of->size(); ++s) (*slot_of)[s] = s;
  }
  if (cut_slot) cut_slot->assign(u.graph.slots.size(), 0);
  auto& g = u.graph;
  const auto candidate = [&](std::uint32_t s) {
    const auto& d = g.slots[s];
    return ((u.slots[s].role == SlotSite::Role::Own && !recycled_alone) || declared[s] == 2) && d.own == gpu::Ownership::FrameLocal &&
           !d.kept && !d.carried && d.memory == gpu::Memory::Scratch && !(d.texture.usage & gpu::kTexTransient);
  };
  unsigned count = 0;
  for (std::uint32_t s = 0; s < g.slots.size() && count < 2; ++s) count += candidate(s);
  if (count < 2) return;

  using Id = std::uint32_t;
  const auto descriptor = [&](Id s) {
    const std::uint32_t component = declared[s] == 2 ? u.slots[s].component : kNone;  // a recycled product's
    return std::tuple_cat(std::tuple(component), reuse_descriptor(g.slots[s]));
  };
  std::map<decltype(descriptor(0)), std::vector<Id>> free;
  std::vector<Id> first(g.slots.size(), kNone), last(g.slots.size()), physical(g.slots.size());
  // A bump header is identified by (slot, offset) for the whole recording,
  // not just until its last use. Bumps require a ReadWrite byte use; isolate
  // all such slots but those their fragment declares lifetime-local, which hold
  // no header (refused at recording when a bump names one), and those whose
  // every ReadWrite is a later chunk of one cut whole Write that is their first
  // use (cut_group; a bump on one is refused once reuse shares the slot).
  std::vector<bool> isolated(g.slots.size());
  std::vector<std::uint32_t> group(g.slots.size(), kNone);  // per slot: the cut Write its ReadWrites belong to
  for (Id s = 0; s < g.slots.size(); ++s) physical[s] = s;
  for (Id i = 0; i < g.uses.size(); ++i) {
    const Id s = g.uses[i].slot;
    if (first[s] == kNone) first[s] = i;
    last[s] = i;
    const auto& use = g.uses[i];
    if (g.slots[s].kind == gpu::SlotKind::Bytes && use.access == gpu::Access::ReadWrite && !declared[s]) {
      if (cut_group[i] == kNone || (group[s] != kNone && group[s] != cut_group[i])) isolated[s] = true;
      group[s] = cut_group[i];
    }
    if (copy_isolated(cls, use)) isolated[s] = true;  // #343

  }
  for (Id s = 0; s < g.slots.size(); ++s) {
    if (isolated[s] || group[s] == kNone) continue;
    // The cut Write is the slot's first use, whole: its first chunk's pass holds it.
    const auto& p0 = g.passes[group[s]];
    const Id i = first[s];
    if (i < p0.firstUse || i >= p0.firstUse + p0.useCount || g.uses[i].access != gpu::Access::Write || u.parts[i].parts ||
        u.parts[i].rows || !whole[i])
      isolated[s] = true;
    else if (cut_slot)
      (*cut_slot)[s] = 1;
  }
  bool changed = false;
  for (const auto& pass : g.passes) {
    const Id end = pass.firstUse + pass.useCount;
    for (Id i = pass.firstUse; i < end; ++i) {
      const Id s = g.uses[i].slot;
      if (first[s] != i || isolated[s] || !candidate(s) || g.uses[i].access != gpu::Access::Write || u.parts[i].parts) continue;
      auto& pool = free[descriptor(s)];
      if (pool.empty()) continue;
      physical[s] = pool.back();
      pool.pop_back();
      u.slots[physical[s]].last_segment = u.slots[s].last_segment;
      u.labels.slots[physical[s]] += " | " + u.labels.slots[s];
      changed = true;
    }
    // Release after all assignments: even the last read and first write within
    // one pass overlap.
    for (Id i = pass.firstUse; i < end; ++i) {
      const Id s = g.uses[i].slot;
      if (last[s] == i && !isolated[s] && candidate(s)) free[descriptor(s)].push_back(physical[s]);
    }
  }
  if (!changed) return;

  // A physical slot retains its first user's key and all its diagnostic names. The
  // program's slot order can differ from first-use order, so remap in two passes.
  std::vector<Id> compact(g.slots.size());
  Id n = 0;
  for (Id s = 0; s < g.slots.size(); ++s) {
    if (s != physical[s]) continue;
    compact[s] = n;
    if (n != s) {
      g.slots[n] = g.slots[s];
      u.slots[n] = u.slots[s];
      u.bindings.slots[n] = std::move(u.bindings.slots[s]);
      u.labels.slots[n] = std::move(u.labels.slots[s]);
    }
    ++n;
  }
  g.slots.resize(n);
  u.slots.resize(n);
  u.bindings.slots.resize(n);
  u.labels.slots.resize(n);
  for (auto& use : g.uses) use.slot = compact[physical[use.slot]];
  if (slot_of)
    for (Id s = 0; s < slot_of->size(); ++s) (*slot_of)[s] = compact[physical[s]];
  for (auto& j : u.judged)
    for (auto& s : j.readbacks) s = compact[s];
}

std::uint32_t pattern_mix(std::uint32_t a, std::uint32_t b) {
  std::uint32_t x = (a * 0x9E3779B1u) ^ ((b + 0x7F4A7C15u) * 0x85EBCA77u);
  x ^= x >> 16;
  x *= 0x7FEB352Du;
  x ^= x >> 15;
  x *= 0x846CA68Bu;
  x ^= x >> 16;
  return x;
}

/// InstanceContext::lifetime_fill: a pass before the first use of each lifetime of each Scratch slot reuse made hold
/// several, or that `always` marks (physical slots, which the fill covers however few they hold). `slot_of`: each slot as
/// it was, the physical slot it became; `first_use`: each one's first use, by the uses' order, which reuse keeps. The
/// lists keep their passes and gain the fills before them. A texture is cleared by a Render pass rather than copied into:
/// a staging slot would be read by a copy and filled again, the write after a copy read that #343 keeps off vulkan_core.
/// One clear is the whole slot but of a texture with levels (Component::levels), which copies write and nothing fills here.
void fill_lifetimes(Unit& u, const std::vector<std::uint32_t>& slot_of, const std::vector<std::uint32_t>& first_use,
                    const std::vector<std::uint8_t>& always, std::uint32_t fill) {
  gpu::PassGraph& g = u.graph;
  std::vector<std::vector<std::uint32_t>> lifetimes(g.slots.size());  // per physical slot: its slots' first uses
  for (std::uint32_t s = 0; s < slot_of.size(); ++s)
    if (first_use[s] != kNone) lifetimes[slot_of[s]].push_back(first_use[s]);
  std::vector<std::uint32_t> pass_of(g.uses.size());
  for (std::uint32_t p = 0; p < g.passes.size(); ++p)
    for (std::uint32_t i = g.passes[p].firstUse; i < g.passes[p].firstUse + g.passes[p].useCount; ++i) pass_of[i] = p;
  // A pass whose timestamp pair opens right before it (time_each_dispatch's per dispatch, `timed`'s per node) gets its
  // fills right before that opening stamp, in whichever list the stamp sits (the list before the pass's, where a list
  // starts at the pass), so the pair's interval never holds a fill and no stamp changes lists: a list keeps the stamps
  // it has (Vulkan records at most 64 a list). Stamps open and close alternately in pass order.
  std::vector<std::uint32_t> target(g.passes.size());
  {
    std::vector<std::uint8_t> opens(g.passes.size());
    bool open = false;
    for (std::uint32_t p = 0; p < g.passes.size(); ++p)
      if (u.passes[p].kind == PassSite::Kind::Timestamp) opens[p] = open = !open;
    for (std::uint32_t p = 0; p < g.passes.size(); ++p) target[p] = p > 0 && opens[p - 1] ? p - 1 : p;
  }
  std::vector<std::vector<std::pair<std::uint32_t, std::uint32_t>>> before(g.passes.size());  // (slot, lifetime)
  bool any = false;
  for (std::uint32_t s = 0; s < g.slots.size(); ++s) {
    gpu::SlotDecl& d = g.slots[s];
    if (lifetimes[s].size() < (always[s] ? 1u : 2u) || d.memory != gpu::Memory::Scratch) continue;
    if (d.kind == gpu::SlotKind::Structure || (d.kind == gpu::SlotKind::Bytes && d.bytes < 4)) continue;
    if (d.kind == gpu::SlotKind::Texture && d.texture.levels > 1) continue;
    if (d.kind == gpu::SlotKind::Texture)
      d.texture.usage |= d.texture.format == gpu::Format::Depth32Float ? gpu::kTexDepthTarget : gpu::kTexColorTarget;
    std::sort(lifetimes[s].begin(), lifetimes[s].end());
    for (std::uint32_t k = 0; k < lifetimes[s].size(); ++k) before[target[pass_of[lifetimes[s][k]]]].push_back({s, k});
    any = true;
  }
  if (!any) return;
  gpu::PassGraph out;
  out.slots = std::move(g.slots);
  out.segments = std::move(g.segments);
  out.pieces = g.pieces;
  std::vector<UsePart> parts;
  std::vector<std::string> labels;
  std::vector<PassSite> sites;
  std::vector<std::uint32_t> start(g.passes.size() + 1);
  for (std::uint32_t p = 0; p < g.passes.size(); ++p) {
    start[p] = std::uint32_t(out.passes.size());
    for (const auto& [s, k] : before[p]) {
      const gpu::SlotDecl& d = out.slots[s];
      const bool texture = d.kind == gpu::SlotKind::Texture;
      gpu::PassDecl f;
      f.kind = texture ? gpu::PassKind::Render : gpu::PassKind::Fill;
      f.firstUse = std::uint32_t(out.uses.size());
      f.useCount = 1;
      out.passes.push_back(f);
      out.uses.push_back({s, gpu::Access::Write,
                          std::uint32_t(!texture ? gpu::kStageCopy
                                        : d.texture.format == gpu::Format::Depth32Float ? gpu::kStageDepthTarget
                                                                                        : gpu::kStageColorTarget)});
      parts.push_back({});
      labels.push_back("lifetime-fill " + std::to_string(k) + " of " + u.labels.slots[s]);
      PassSite site;
      site.kind = PassSite::Kind::LifetimeFill;
      site.pattern = texture ? std::bit_cast<std::uint32_t>(lifetime_fill_texel(fill, k, d.texture.format))
                             : lifetime_fill_pattern(fill, k);
      sites.push_back(std::move(site));
    }
    gpu::PassDecl moved = g.passes[p];
    moved.firstUse = std::uint32_t(out.uses.size());
    for (std::uint32_t i = g.passes[p].firstUse; i < g.passes[p].firstUse + g.passes[p].useCount; ++i) {
      out.uses.push_back(g.uses[i]);
      parts.push_back(u.parts[i]);
    }
    out.passes.push_back(moved);
    labels.push_back(std::move(u.labels.passes[p]));
    sites.push_back(std::move(u.passes[p]));
  }
  start[g.passes.size()] = std::uint32_t(out.passes.size());
  for (gpu::ListDecl l : g.lists) {
    const std::uint32_t a = start[l.firstPass], b = start[l.firstPass + l.passCount];
    out.lists.push_back({a, b - a});
  }
  g = std::move(out);
  u.parts = std::move(parts);
  u.labels.passes = std::move(labels);
  u.passes = std::move(sites);
}

// ---- Pricing a pass (exec.h, Cost and CutAxis): what Build::cut and finest_dispatches share ------------------------

/// Whether a pass template has a dispatch or a draw to price: neither a Copy nor a Fill.
bool has_dispatch(const PassTemplate& pt) { return pt.kind != gpu::PassKind::Copy && pt.kind != gpu::PassKind::Fill; }

/// Whether a Native pass template is a render encoder (gpu::nativeIsRender's rule, on its declared stages).
bool native_render(const PassTemplate& pt) {
  for (const UseTemplate& u : pt.uses)
    if (u.stages & (gpu::kStageVertex | gpu::kStageFragment | gpu::kStageColorTarget | gpu::kStageDepthTarget |
                    gpu::kStageTile))
      return true;
  return false;
}

/// Whether late CPU work writes own slot `s` (Fragment::late): a Stream slot that neither the layer nor a record callback does.
bool written_late(const Fragment& f, std::uint32_t s) {
  const SlotTemplate& t = f.slots[s];
  return t.kind == gpu::SlotKind::Bytes && t.memory == gpu::Memory::Stream && !t.recorded &&
         std::ranges::none_of(f.passes, [&](const PassTemplate& p) { return p.table == s; });
}

/// Whether a slot reference names one of the own slots `absent` (exec.h, Sizes::absent).
bool names_absent(const SlotRef& r, std::span<const std::uint32_t> absent) {
  return r.space == SlotRef::Space::Own && std::ranges::find(absent, r.index) != absent.end();
}

/// Whether a frame with none of the own slots `absent` does not emit pass `t`: it writes, and only slots among them. What
/// the layer writes for a Build pass as that is recorded (SlotTemplate::recorded) is written by the pass that reads it.
bool not_emitted(const Fragment& f, std::size_t t, std::span<const std::uint32_t> absent) {
  const PassTemplate& pt = f.passes[t];
  bool wrote = false;
  for (const UseTemplate& u : pt.uses) {
    const bool recorded = pt.kind == gpu::PassKind::BuildStructures && u.slot.space == SlotRef::Space::Own &&
                          f.slots[u.slot.index].recorded;
    if (u.access == gpu::Access::Read && !recorded) continue;
    if (!names_absent(u.slot, absent)) return false;
    wrote = true;
  }
  return wrote;
}

/// Pass template `t`'s axis and extent, and its estimate's terms from the work's counts, into `c` (a fresh PassCut); or
/// what cannot be resolved. Of a Copy or a Fill, nothing.
std::string resolve_cut(const Fragment& f, std::size_t t, std::span<const Count> counts, std::uint32_t width,
                        std::uint32_t height, bool by_rows, PassCut& c) {
  const PassTemplate& pt = f.passes[t];
  if (!has_dispatch(pt)) return {};
  const auto count = [&](const std::string& name) -> const Count* {
    for (const Count& x : counts)
      if (x.name == name) return &x;
    return nullptr;
  };
  if (by_rows) {
    c.axis = PassCut::Axis::Rows;
    c.extent = height;
  } else if (pt.cut) {
    const Count* e = count(pt.cut->extent);
    if (!e) return "its cut axis's extent '" + pt.cut->extent + "' is no count its sizes give";
    c.axis = PassCut::Axis::Own;
    c.extent = e->total;
  }
  if (!pt.cost) return {};
  c.estimated = true;
  c.fixed = pt.cost->fixed;
  c.dispatches = pt.cost->dispatches;
  c.unit = c.axis == PassCut::Axis::None ? Cost::Fs{} : pt.cost->unit;
  Count texels{std::string(kTexels), std::uint64_t(width) * height, std::nullopt};
  if (c.axis == PassCut::Axis::Rows) texels.worst = width;
  // A count's term: per unit of the axis, the worst unit where it is counted, else the average with a margin; with no
  // axis the one unit is the whole.
  const auto term = [&](const std::string& name, Cost::Fs price) -> std::optional<PassCut::Term> {
    const Count* n = name == kTexels ? &texels : count(name);
    if (!n) return std::nullopt;
    std::uint64_t per_unit = n->total;
    if (c.axis != PassCut::Axis::None)
      per_unit = n->worst ? *n->worst
                          : std::uint64_t(std::min<unsigned __int128>(
                                ((unsigned __int128)(n->total) * kCostMargin + std::max<std::uint64_t>(c.extent, 1) - 1) /
                                    std::max<std::uint64_t>(c.extent, 1),
                                std::numeric_limits<std::uint64_t>::max()));
    return PassCut::Term{price, n->total, per_unit, n->per_dispatch};
  };
  for (const auto& [name, price] : pt.cost->counts) {
    const std::optional<PassCut::Term> x = term(name, price);
    if (!x) return "its estimate names work count '" + name + "', which its sizes do not give";
    c.terms.push_back(*x);
  }
  // A Calibrated Cost's swept ranges by term index (the lowering checked every name: check_swept), its run range, and its
  // provisional figure resolved against the same counts.
  if (!pt.cost->swept.empty()) {
    c.swept.assign(2 + c.terms.size(), {});
    for (const Cost::Range& r : pt.cost->swept) {
      std::size_t k = r.term == "fixed" ? 0 : r.term == "unit" ? 1 : c.swept.size();
      for (std::size_t i = 0; k == c.swept.size() && i < pt.cost->counts.size(); ++i)
        if (pt.cost->counts[i].name == r.term) k = 2 + i;
      if (k == c.swept.size()) return "its swept range names term '" + r.term + "', which its estimate does not have";
      c.swept[k] = {true, r.min, r.max};
    }
  }
  c.swept_run = pt.cost->swept_run;
  if (pt.cost->provisional) {
    PassCut::Provisional pv;
    pv.fixed = pt.cost->provisional->fixed;
    pv.unit = c.axis == PassCut::Axis::None ? Cost::Fs{} : pt.cost->provisional->unit;
    // Its counts are the Cost's, each once (check_swept): term i of one figure is the same count as of the other.
    const auto& own = pt.cost->provisional->counts;
    for (const auto& n : pt.cost->counts) {
      const auto x = std::ranges::find(own, n.name, &Cost::CountPrice::name);
      if (x == own.end() || own.size() != pt.cost->counts.size())
        return "its provisional figure does not name the work counts its estimate does ('" + n.name + "')";
      pv.terms.push_back(*term(n.name, x->price));
    }
    c.provisional = std::move(pv);
  }
  return {};
}

/// The step chunks of a resolved pass come in, in units of its axis: a regional work's is its row quantum
/// (Fragment::row_quantum), and a quantum above the bound is one over-bound chunk.
std::uint64_t finest_step(const Fragment& f, const PassTemplate& pt, const PassCut& c) {
  return c.axis == PassCut::Axis::Own    ? pt.cut->finest
         : c.axis == PassCut::Axis::Rows ? std::max<std::uint32_t>(f.row_quantum, 1)
                                         : 1;
}

FinestDispatch finest_dispatch(const Fragment& f, std::size_t t, const PassCut& c) {
  const PassTemplate& pt = f.passes[t];
  FinestDispatch x;
  if (!has_dispatch(pt)) return x;
  x.compute = pt.kind == gpu::PassKind::Compute || (pt.kind == gpu::PassKind::Native && !native_render(pt));
  x.estimated = c.estimated;
  x.units = c.axis == PassCut::Axis::None ? 1 : std::min(finest_step(f, pt, c), c.extent);
  if (x.units && x.estimated) x.ps = c.single(x.units);
  return x;
}

/// Why a count's running totals (Count::prefix) are not those of units that hold its total, each at most its worst; or "".
std::string totals_error(const Count& n) {
  if (!n.prefix) return {};
  const std::string what = "work count '" + n.name + "' has running totals (Count::prefix) ";
  if (!n.worst) return what + "and no worst unit";
  std::uint64_t end = 0, total = 0, greatest = 0;
  for (const Count::Upto& x : *n.prefix) {
    if (x.end <= end) return what + "that go back, from unit " + std::to_string(end) + " to " + std::to_string(x.end);
    if (x.total < total) return what + "that fall at unit " + std::to_string(x.end - 1);
    greatest = std::max(greatest, x.total - total);
    if (greatest > *n.worst)
      return what + "that rise by " + std::to_string(greatest) + " at unit " + std::to_string(x.end - 1) +
             ", more than its worst unit's " + std::to_string(*n.worst);
    end = x.end, total = x.total;
  }
  if (const std::uint64_t ends = n.per_dispatch ? greatest : total; ends != n.total)
    return what + (n.per_dispatch ? "whose greatest unit holds " : "that end at ") + std::to_string(ends) + ", and not its " +
           std::to_string(n.total);
  return {};
}

/// Cuts a pass on an axis of its own by what its units hold, in place of equal chunks of `c.most` units, each of which is
/// within the bound (or one finest chunk of `step` units): left to right, each chunk the longest multiple of `step` whose
/// single dispatch the bound allows, and at least one `step`. A longer chunk never costs less, so no cut has fewer.
/// `counts`: those of `c.terms`; one without running totals is taken at its worst. The dearest chunk's single dispatch, in ps.
std::uint64_t cut_by_totals(PassCut& c, const std::vector<const Count*>& counts, std::uint64_t step, std::uint64_t bound_ps) {
  /// A count's totals, read forward: those of the units before the chunk's begin, and before the end it can have so far.
  struct Reader {
    std::size_t at = 0, next = 0;      // the entries before that end, and before the one being tried
    std::uint64_t before = 0, greatest = 0;
  };
  const std::size_t n = c.terms.size();
  const std::uint64_t shortest = c.most;
  std::vector<Reader> readers(n);
  std::vector<std::uint64_t> fits(n);
  std::uint64_t begin = 0, dearest = 0, longest = 0;
  while (begin < c.extent) {
    const std::uint32_t k = std::uint32_t(c.ends.size());
    c.held.resize((std::size_t(k) + 1) * n);
    const std::span<std::uint64_t> row(c.held.data() + std::size_t(k) * n, n);
    // The single dispatch of the chunk that ends at `end`, which is never before one that was taken.
    const auto single = [&](std::uint64_t end) {
      for (std::size_t i = 0; i < n; ++i) {
        if (!counts[i]->prefix) {
          row[i] = std::uint64_t(std::min<unsigned __int128>(c.terms[i].total, (unsigned __int128)(c.terms[i].per_unit) * (end - begin)));
          continue;
        }
        const std::vector<Count::Upto>& all = *counts[i]->prefix;
        Reader& r = readers[i];
        std::size_t reach = 1;  // doubled past `end`: the entries before r.at + reach / 2 are the chunk's
        while (r.at + reach <= all.size() && all[r.at + reach - 1].end <= end) reach *= 2;
        r.next = std::size_t(std::partition_point(all.begin() + std::ptrdiff_t(r.at + reach / 2),
                                                  all.begin() + std::ptrdiff_t(std::min(all.size(), r.at + reach)),
                                                  [&](const Count::Upto& x) { return x.end <= end; }) - all.begin());
        if (c.terms[i].per_dispatch) {
          row[i] = r.greatest;
          for (std::size_t x = r.at; x < r.next; ++x) row[i] = std::max(row[i], all[x].total - (x ? all[x - 1].total : 0));
        } else {
          row[i] = (r.next ? all[r.next - 1].total : 0) - r.before;
        }
      }
      return c.single(end - begin, k);
    };
    std::uint64_t cost = 0;
    const auto take = [&](std::uint64_t ps) {
      cost = ps;
      std::ranges::copy(row, fits.begin());
      for (std::size_t i = 0; i < n; ++i) readers[i].at = readers[i].next, readers[i].greatest = row[i];
    };
    // In steps from the begin: `lo` is taken, `hi` is over the bound or more than there are.
    const std::uint64_t steps = (c.extent - begin - 1) / step + 1;
    const auto end_of = [&](std::uint64_t s) { return s >= steps ? c.extent : begin + s * step; };
    std::uint64_t lo = std::min(shortest / step, steps), hi = steps + 1;
    take(single(end_of(lo)));
    for (std::uint64_t reach = lo; cost <= bound_ps && lo < steps && hi > steps; reach *= 2) {
      const std::uint64_t to = lo + std::min(reach, steps - lo), ps = single(end_of(to));
      if (ps > bound_ps) hi = to;
      else take(ps), lo = to;
    }
    while (cost <= bound_ps && hi <= steps && hi - lo > 1) {
      const std::uint64_t mid = lo + (hi - lo) / 2, ps = single(end_of(mid));
      if (ps > bound_ps) hi = mid;
      else take(ps), lo = mid;
    }
    std::ranges::copy(fits, row.begin());
    const std::uint64_t end = end_of(lo);
    dearest = std::max(dearest, cost), longest = std::max(longest, end - begin);
    for (std::size_t i = 0; i < n; ++i) {
      readers[i].greatest = 0;
      if (counts[i]->prefix && readers[i].at) readers[i].before = (*counts[i]->prefix)[readers[i].at - 1].total;
    }
    c.ends.push_back(end);
    begin = end;
  }
  c.most = longest;
  return dearest;
}

/// Per product of the plan, whether some match of it elides it where it is taken and it is stored Shared.
std::vector<std::uint8_t> elidable_products(const Plan& plan) {
  std::vector<std::uint8_t> out(plan.products.size(), 0);
  for (const PlanChain& c : plan.chains)
    for (std::uint32_t q : c.shared) out[q] = 1;
  return out;
}

/// The key the resolver is asked for product `q` by.
ir::Hash asked_key(const Graph& graph, const Canonical& canonical, const Plan& plan, const ResolvedPreset& preset,
                   const ir::Hash& render_epoch, std::uint32_t q) {
  const PlanProduct& pp = plan.products[q];
  return product_key(graph.nodes()[canonical.graph_node[pp.node]].hash, pp.port, preset.key, render_epoch,
                     stored_layout(pp.form, plan.context.tuning_value("slot_bytes_limit")));
}

class Build {
 public:
  Build(const InstanceContext& c, const Carry* carry) : ctx_(c), carry_(carry) {}

  Instantiated run() {
    if (!ctx_.graph || !ctx_.canonical || !ctx_.plan || !ctx_.registry || !ctx_.preset || !ctx_.resolver)
      return fail("the instance's context lacks a graph, its shape, a plan, a registry, a preset or a resolver");
    const Plan& P = *ctx_.plan;
    if (ctx_.canonical->graph_node.size() != P.nodes.size()) return fail("the graph's shape is not the plan's");
    const PlanContext& pc = P.context;
    cls_ = pc.device_class;
    lists_ = std::max<std::uint64_t>(1, pc.tuning_value("lists_per_frame", 1));
    timed_ = pc.tuning_value("timed") != 0;
    // `timed` orders every unit by program order, which bypasses L4's recycling rule: a plan that marks a product
    // recyclable is refused with it, whatever the resolver answers (a cached product has no producer here).
    if (timed_)
      for (std::uint32_t q = 0; q < P.products.size(); ++q)
        if (P.products[q].recyclable) {
          refusal_ = Refusal{Refusal::Kind::Defect, P.products[q].node};
          return fail("recycle: product " + std::to_string(q) + " of " + who(P.products[q].node) +
                      " is declared recyclable (Fragment::recyclable), and tuning `timed` orders the unit by program "
                      "order, which no recycled group may take (L4): refused, never staged in its place");
        }
    no_reuse_ = pc.tuning_value("no_reuse") != 0;
    limit_ = pc.tuning_value("slot_bytes_limit");
    dispatch_ = pc.tuning_value("dispatch_limit");
    // An absent dispatch_ns (a registry without the graph tuning) is the class's default, which resolution would give:
    // apple_tile always holds a bound (design 4.6).
    const std::uint64_t bound_ns =
        pc.tuning_value("dispatch_ns", cls_ == gpu::DeviceClass::AppleTile ? kAppleTileDispatchNs : 0);
    const std::uint64_t ceiling_ns = ctx_.device ? hard_dispatch_ns(cls_, ctx_.device->facts()) : hard_dispatch_ns(cls_);
    const auto ps = [](std::uint64_t ns) {
      return std::min<std::uint64_t>(ns, std::numeric_limits<std::uint64_t>::max() / 1000) * 1000;
    };
    ceiling_ps_ = ps(ceiling_ns);
    bound_ps_ = ps(held_dispatch_ns(bound_ns, ceiling_ns));
    I_.dispatch_bound_ps = bound_ps_;
    caps_on_ = pc.tuning_value("capacities", 1) != 0;
    if (ctx_.preset->table.settings) {
      width_ = ctx_.preset->table.settings->output_width;
      height_ = ctx_.preset->table.settings->output_height;
    }
    if (!width_ || !height_)
      return fail("the preset gives no output size (PresetSettings.output_width and output_height), which is the "
                  "extent of every frame it renders");
    if (ctx_.pipelines && !ctx_.device)
      return fail("the instance is given warmed pipelines and no device: a unit to record is sized by its device's need");
    if (ctx_.pipelines && ctx_.pipelines->device() != ctx_.device)
      return fail("the instance's warmed pipelines were warmed on another device than the one it is sized for");
    if (ctx_.device && ctx_.device->deviceClass() != P.context.device_class)
      return fail("the instance's device is of another class than its plan's");
    if (std::string e = check_contexts(); !e.empty()) return fail(e);
    I_.demands = carry_ ? carry_->demands : ctx_.demands;  // a retry's from its carry; a fresh one's as given
    I_.registry = ctx_.registry;
    checked_ = std::ranges::any_of(ctx_.registry->implementations(), [](const auto& x) { return bool(x->exec.fits); });
    I_.pipelines = ctx_.pipelines;
    const std::size_t N = P.nodes.size(), Q = P.products.size();
    I_.picks.assign(N, 0);
    I_.settled.assign(N, {});
    if (carry_) {
      if (carry_->settled.size() != N || carry_->picks.size() != N) return fail("the retry's plan is not its instance's");
      I_.settled = carry_->settled;
      I_.picks = carry_->picks;  // with it: a node this attempt does not reach keeps its pick for the next
      I_.absent = carry_->absent;
    }
    if (carry_) I_.only = carry_->only;
    else if (!ctx_.only.empty()) I_.only = ctx_.only;
    if (I_.only)
      for (std::uint32_t q : *I_.only)
        if (q >= Q || P.products[q].storage != Storage::Shared)
          return fail(refuse(Refusal::Kind::Defect, q < Q ? P.products[q].node : Refusal::kUnknown,
                             "the instance is asked for product " + std::to_string(q) + " alone (InstanceContext::only), " +
                                 (q < Q ? "which the plan does not store" : "and the plan has " + std::to_string(Q))));
    unfit_match_.assign(P.chains.size(), 0);
    elidable_ = elidable_products(P);
    for (const FusedForm* f : ctx_.registry->fused_forms()) {
      if (f->exec.fits) {
        match_check_.resize(P.chains.size(), nullptr);
        for (std::uint32_t c = 0; c < P.chains.size(); ++c)
          if (P.chains[c].id == f->id && held(c) == Held::Open) match_check_[c] = f;
      }
      if (std::ranges::any_of(f->chain, [](const ChainLink& l) { return !l.member.empty(); })) {
        named_.resize(P.chains.size());
        for (std::uint32_t c = 0; c < P.chains.size(); ++c) {
          const std::vector<std::uint32_t>& nodes = P.chains[c].nodes;
          for (std::size_t l = 0; P.chains[c].id == f->id && l < nodes.size(); ++l) {
            // A reduction's every producer is its first link.
            const ChainLink& link = f->chain[!f->reduction_steps ? l : l + 1 == nodes.size() ? 1 : 0];
            if (!link.member.empty()) named_[c].push_back({nodes[l], &link.member});
          }
        }
      }
    }
    I_.answers.resize(Q);
    draft_.resize(N);
    drafted_.assign(N, 0);
    chosen_.assign(N, 0);
    reached_.assign(N, 0);
    layout_.resize(Q);
    own_layout_.resize(Q);
    for (const auto& [k, ids] : ctx_.preset->runnable) runnable_.emplace(k, &ids);
    permitted_.assign(Q, 0);
    hosted_.assign(Q, 0);
    bound_.assign(Q, 0);
    if (std::string e = choose_hosts(); !e.empty()) return fail(e);
    if (std::string e = units(); !e.empty()) return fail(e);
    // Before admission, so the layout (including retries) is visible even when it does not fit.
    if (const char* show = std::getenv("PALLADION_GRAPH_INSTANCE"); show && *show == '1') std::fputs(I_.print().c_str(), stderr);
    // Each chunk emitted, per repetition, of a pass over the bound at its finest chunk (PassCut::over) whose own single
    // dispatch is over the bound (a remainder chunk within it is not one).
    for (const Unit& u : I_.units)
      for (const PassSite& s : u.passes)
        if (s.kind == PassSite::Kind::Work && s.tmpl < I_.works[s.work].cuts.size()) {
          const PassCut& c = I_.works[s.work].cuts[s.tmpl];
          I_.over_bound_chunks += c.over && c.single(s.units, s.chunk.index) > bound_ps_;
        }
    // A fresh instance keeps only the given demands of capacities it has: the caller learns Instance::demands.
    if (!carry_)
      std::erase_if(I_.demands, [&](const auto& d) {
        return std::find(I_.capacities.begin(), I_.capacities.end(), d.first) == I_.capacities.end();
      });
    return {std::move(I_), {}, std::nullopt};
  }

 private:
  /// A work before it is committed, unsized, with its capacities' ids not yet in Instance::capacities; a node's own
  /// draft also holds its implementation's output layout (Executable::outputs), which lays its products out.
  struct Draft {
    Work w;
    std::vector<CapacityId> caps;
    std::vector<std::vector<std::uint64_t>> outputs;
  };

  /// A refusal: its text, and its type where the site that refused gave one (refuse). Only the first refusal of a run
  /// is typed; it is also the one whose text propagates, since every refusal ends the run.
  Instantiated fail(std::string m) const { return {std::nullopt, std::move(m), refusal_}; }
  std::string refuse(Refusal::Kind kind, std::uint32_t node, std::string text) {
    if (!refusal_) refusal_ = Refusal{kind, node};
    return text;
  }
  const Node* gnode(std::uint32_t i) const { return &ctx_.graph->nodes()[ctx_.canonical->graph_node[i]]; }
  std::string who(std::uint32_t i) const {
    return "node " + std::to_string(i) + " (" + ctx_.plan->nodes[i].shape.kind + ")";
  }

  /// Every context that a node is of has data, and its pictures are of the size that the node's hash holds.
  std::string check_contexts() {
    for (std::uint32_t i = 0; i < ctx_.plan->nodes.size(); ++i) {
      const PlanNode& n = ctx_.plan->nodes[i];
      if (!n.context) continue;
      const std::string of = who(i) + " is of context " + std::to_string(n.context);
      if (n.context > ctx_.contexts.size() || (!n.frame && !ctx_.contexts[n.context - 1].frame))
        return refuse(Refusal::Kind::Defect, i, of + ", which the instance is given no data of");
      const InstanceContext::Context& c = ctx_.contexts[n.context - 1];
      if (n.frame) {  // whose picture there may be of another size: a view on a surface is as large as it is seen
        if (!c.frame_at) return refuse(Refusal::Kind::Defect, i, of + " and frame " + std::to_string(n.frame) + ", and it gives no neighbour's data");
        continue;
      }
      const std::array<std::uint32_t, 2> own = gnode(i)->extent;
      if ((c.width && c.width != (own[0] ? own[0] : width_)) || (c.height && c.height != (own[1] ? own[1] : height_)))
        return refuse(Refusal::Kind::Defect, i, of + ", whose pictures are " + std::to_string(c.width) + "x" + std::to_string(c.height) +
                          " and not of the size that the graph states");
    }
    return {};
  }

  /// The data of the frame and the context a node belongs to: this frame's, or a neighbour's as N4 describes it.
  const void* frame_of(std::uint32_t node) {
    const PlanNode& n = ctx_.plan->nodes[node];
    const auto& at = n.context ? ctx_.contexts[n.context - 1].frame_at : ctx_.frame_at;
    if (n.frame == 0 || !at) return n.context ? ctx_.contexts[n.context - 1].frame : ctx_.frame;
    const auto [it, fresh] = frames_.try_emplace({n.frame, n.context}, nullptr);
    if (fresh) it->second = at(n.frame);
    return it->second;
  }
  const void* data_of(std::uint32_t node) {
    if (ctx_.node_frame)
      if (const void* own = ctx_.node_frame(gnode(node)->hash)) return own;
    return frame_of(node);
  }

  /// A node's raster: its grid over the preset's output size, or over its context's own (Node::extent), or its explicit extent.
  std::pair<std::uint32_t, std::uint32_t> raster(std::uint32_t node) const {
    const Grid& g = ctx_.plan->nodes[node].shape.type.raster.grid;
    if (g.kind == Grid::Kind::Extent) return {g.width, g.height};
    const std::uint64_t num = g.num ? g.num : 1, den = g.den ? g.den : 1;
    const auto [w, h] = gnode(node)->extent;
    return {std::uint32_t((std::uint64_t(w ? w : width_) * num + den - 1) / den),
            std::uint32_t((std::uint64_t(h ? h : height_) * num + den - 1) / den)};
  }

  std::optional<std::uint32_t> producer(const ShapeInput& in) const {
    if (in.from == InputShape::From::Node || (in.from == InputShape::From::OtherFrame && in.present)) return in.node;
    return std::nullopt;
  }

  /// Completes a draft whose fragment, executable, links and implementation are set: its nodes, frame, raster and
  /// capacities' ids. Nothing is sized or looked up here.
  void place(Draft& d, const std::string& kind_name) {
    Work& w = d.w;
    w.nodes.clear();
    for (std::uint32_t v : w.links) w.nodes.push_back(gnode(v));
    w.frame = data_of(w.node);
    std::tie(w.width, w.height) = raster(w.node);
    d.caps.clear();
    const ir::Hash node = w.fragment->node_capacities ? w.nodes.back()->hash : ir::Hash{};
    for (const std::string& role : w.fragment->capacities)
      d.caps.push_back({kind_name, w.implementation, role, ctx_.preset->key, node, gnode(w.node)->extent});
  }

  /// A capacity's learned value: what a retry asked for, else (with `capacities` on) the table's, read once per
  /// instance so a node's layout and its sizes see the same.
  std::optional<std::uint64_t> learned(const CapacityId& id) {
    if (auto it = I_.demands.find(id); it != I_.demands.end()) return it->second;
    if (!caps_on_ || !ctx_.capacities) return std::nullopt;
    auto it = looked_.find(id);
    if (it == looked_.end()) it = looked_.emplace(id, ctx_.capacities->get(id)).first;
    return it->second;
  }

  /// `l` and `dm` back SizeContext::learned and its provenance (SizeContext::demanded): per capacity, whether this
  /// frame's demands (fresh, carried or reseeded: I_.demands) hold a value for it, which is then what `learned` gives.
  SizeContext size_context(const Work& w, std::vector<std::optional<std::uint64_t>>& l, std::vector<std::uint8_t>& dm,
                           std::span<const CapacityId> caps) {
    l.clear();
    dm.clear();
    for (const CapacityId& id : caps) {
      l.push_back(learned(id));
      dm.push_back(I_.demands.count(id) != 0);
    }
    return SizeContext{w.nodes, *w.fragment, w.width, w.height, limit_, dispatch_, l, w.frame, bound_ps_, dm, ctx_.device};
  }

  /// Sizes a recorded work, once: called for each work a unit holds, after every answer, so a node under a hit is never
  /// sized and one that cannot be sized fails the frame only where it is produced.
  std::string sized(std::uint32_t wi) {
    if (sized_.size() < I_.works.size()) sized_.resize(I_.works.size(), 0);
    if (sized_[wi]) return {};
    sized_[wi] = 1;
    Work& w = I_.works[wi];
    std::vector<CapacityId> caps;
    for (std::uint32_t c : w.capacities) caps.push_back(I_.capacities[c]);
    std::vector<std::optional<std::uint64_t>> l;
    std::vector<std::uint8_t> dm;
    // A row quantum its height breaks: no rectangle of its rows could start and end on the quantum (Fragment::row_quantum).
    if (const std::uint32_t q = w.fragment->row_quantum; q > 1 && w.height % q)
      return refuse(Refusal::Kind::Unsizable, w.node,
                    who(w.node) + ", implementation '" + w.implementation + "' cannot be sized: its height of " +
                        std::to_string(w.height) + " rows is not a multiple of its row quantum of " + std::to_string(q) +
                        " (Fragment::row_quantum), so no band or dispatch of it could start and end on the quantum");
    // The learned values are read whether or not the work has a `sizes` callback: the terminal check below needs them.
    const SizeContext sc = size_context(w, l, dm, caps);
    w.sizes = w.exec->sizes ? w.exec->sizes(sc) : Sizes{};
    if (!w.sizes.error.empty())
      return refuse(Refusal::Kind::Unsizable, w.node,
                    who(w.node) + ", implementation '" + w.implementation + "' cannot be sized: " + w.sizes.error);
    // No progress is possible: a capacity demanded beyond any size (kUnmeetableDemand) is sized as before, so a retry
    // would repeat identical work. Terminal, whatever the class or the bound, and with or without a `sizes` callback.
    for (std::size_t k = 0; k < l.size() && k < caps.size(); ++k)
      if (l[k] == kUnmeetableDemand)
        return refuse(Refusal::Kind::Unsizable, w.node,
                      who(w.node) + ", implementation '" + w.implementation + "' cannot be sized: its capacity '" +
                          caps[k].role + "' was demanded beyond any size it may take (a request its judge saw at a "
                          "capacity held permanently at zero, or one no capacity holds), so a retry would repeat "
                          "identical work");
    if (std::string e = take_absent(w); !e.empty()) return e;
    w.sizes.slots.resize(w.fragment->slots.size(), 256);
    w.sizes.reserve.resize(w.fragment->slots.size(), 0);
    w.sizes.extents.resize(w.fragment->slots.size(), {0, 0});
    w.sizes.bands = std::max<std::uint32_t>(1, w.sizes.bands);
    w.sizes.tiles = std::max<std::uint32_t>(1, w.sizes.tiles);
    // What was laid out for the products it writes, per link (a fused form writes its last link's main product and the
    // ids of each link whose ids are demanded), for its CPU work and record; `output_bytes` is the last link's.
    const auto laid_out = [&](std::uint32_t q) {
      const Form* form = ctx_.registry->form(ctx_.plan->products[q].form);
      std::vector<std::uint64_t> bytes(form ? form->components.size() : 0, 0);
      for (const Piece& pc : pieces_of(q, w.shadow))
        if (pc.desc.kind != gpu::SlotKind::Texture && pc.component < bytes.size()) bytes[pc.component] += pc.desc.bytes;
      return bytes;
    };
    w.sizes.link_output_bytes.clear();
    for (std::uint32_t v : w.links) {
      const PlanNode& n = ctx_.plan->nodes[v];
      std::vector<std::vector<std::uint64_t>> ports(2);
      if (n.main && (w.shadow || !elided_[*n.main])) ports[0] = laid_out(*n.main);
      if (n.ids && w.ids && n.shape.ids) ports[1] = laid_out(*n.ids);
      w.sizes.link_output_bytes.push_back(std::move(ports));
    }
    w.sizes.output_bytes = w.sizes.link_output_bytes.back();
    return cut(w);
  }

  // ---- The own slots a frame has none of (exec.h, Sizes::absent) ------------------------------------------------

  /// Sorts what a work's `sizes` named absent, and refuses a judged point left with some of its readbacks, and in a retry
  /// a choice other than an earlier attempt's (L7). What a pass cannot do without is refused where it is emitted.
  std::string take_absent(Work& w) {
    const Fragment& f = *w.fragment;
    std::vector<std::uint32_t>& absent = w.sizes.absent;
    if (absent.empty() && I_.absent.empty()) return {};
    std::ranges::sort(absent);
    absent.erase(std::unique(absent.begin(), absent.end()), absent.end());
    const std::string head = who(w.node) + ", implementation '" + w.implementation + "': ";
    const auto defect = [&](std::string text) { return refuse(Refusal::Kind::Defect, w.node, head + std::move(text)); };
    const auto listed = [&](const std::vector<std::uint32_t>& slots) {
      std::string out;
      for (std::uint32_t t : slots) out += (out.empty() ? "" : ", ") + slot_ref_name(f, SlotRef::own(t));
      return out.empty() ? std::string("no own slot") : out;
    };
    if (!absent.empty() && absent.back() >= f.slots.size())
      return defect("its sizes name own slot " + std::to_string(absent.back()) + " absent, and its fragment has " +
                    std::to_string(f.slots.size()));
    if (const auto was = I_.absent.find(work_id(w)); was != I_.absent.end() && was->second != absent)
      return defect("its sizes name " + listed(absent) + " absent, and in an earlier attempt at this frame " +
                    listed(was->second) + ": the choice follows from the frame's own data, never from a learned capacity "
                    "or a demand (Sizes::absent)");
    for (const JudgedPoint& j : f.judged) {
      const auto there = std::ranges::find_if(j.readbacks, [&](std::uint32_t t) { return !w.sizes.lacks(t); });
      const auto gone = std::ranges::find_if(j.readbacks, [&](std::uint32_t t) { return w.sizes.lacks(t); });
      if (there != j.readbacks.end() && gone != j.readbacks.end())
        return defect("judged point '" + j.name + "' reads " + slot_ref_name(f, SlotRef::own(*there)) + ", and " +
                      slot_ref_name(f, SlotRef::own(*gone)) + " is absent this frame: its judge is handed every readback "
                      "it names, or is not called (Sizes::absent)");
    }
    return {};
  }

  /// Whether a judged point of a sized work is judged this frame, and whether any of its points is. All of a point's
  /// readbacks are there, or none (take_absent).
  static bool is_judged(const Work& w, const JudgedPoint& j) { return !w.sizes.lacks(j.readbacks.front()); }
  static bool is_judged(const Work& w) {
    return std::ranges::any_of(w.fragment->judged, [&](const JudgedPoint& j) { return is_judged(w, j); });
  }

  // ---- The bound on one dispatch (exec.h, Cost and CutAxis; dispatch_ns) ----------------------------------------

  /// How each pass template of a sized work is cut: its axis and extent, its estimate's terms from the work's counts,
  /// and the most units one chunk may hold within the bound, or, where a count has running totals (Count::prefix), the
  /// chunks themselves. A pass above the bound at its finest chunk is cut at that chunk on every class (by running totals,
  /// only where a chunk itself is above it), flagged at template level (PassCut::over; whether each emitted chunk is itself
  /// over the bound is the site's own check, Instance::over_bound_chunks), and reported by name (Instance::reports); a
  /// compute pass above its class's hard ceiling (hard_dispatch_ns) with its worst finest chunk, which is what a fit check
  /// sees of it (FitContext), is refused, by name. A pass with no estimate is reported.
  std::string cut(Work& w) {
    const Fragment& f = *w.fragment;
    const std::string where = who(w.node) + ", implementation '" + w.implementation + "'";
    for (const Count& c : w.sizes.counts)
      if (c.name == kTexels)
        return refuse(Refusal::Kind::Defect, w.node, where + ": its sizes count '" + c.name + "', which is the lowering's own");
    if (bound_ps_)
      for (const Count& c : w.sizes.counts)
        if (const std::string e = totals_error(c); !e.empty()) return refuse(Refusal::Kind::Defect, w.node, where + ": " + e);
    w.cuts.assign(f.passes.size(), {});
    for (std::size_t t = 0; t < f.passes.size(); ++t) {
      const PassTemplate& pt = f.passes[t];
      PassCut& c = w.cuts[t];
      c.absent = not_emitted(f, t, w.sizes.absent);
      if (!has_dispatch(pt) || c.absent) continue;
      const std::string pass = where + ", pass " + std::to_string(t) + " '" + pt.name + "'";
      if (std::string e = resolve_cut(f, t, w.sizes.counts, w.width, w.height, by_rows(w), c); !e.empty())
        return refuse(Refusal::Kind::Defect, w.node, pass + ": " + e);
      if (bound_ps_ && c.axis == PassCut::Axis::Own && pt.cost)
        for (const Cost::CountPrice& x : pt.cost->counts)
          if (const auto n = std::ranges::find(w.sizes.counts, x.name, &Count::name);
              n != w.sizes.counts.end() && n->prefix && !n->prefix->empty() && n->prefix->back().end > c.extent)
            return refuse(Refusal::Kind::Defect, w.node, pass + ": work count '" + x.name + "' has running totals (Count::prefix) up to unit " +
                                                             std::to_string(n->prefix->back().end) + ", past the " + std::to_string(c.extent) + " of its axis");
      const FinestDispatch finest = finest_dispatch(f, t, c);
      // The most units one chunk may hold: the extent with no bound or no estimate; else the largest multiple of the
      // finest chunk (or the extent) whose worst single dispatch (PassCut::single) stays within the bound, found by
      // halving (the estimate grows with the units).
      const std::uint64_t extent = c.axis == PassCut::Axis::None ? 1 : c.extent;
      c.most = std::max<std::uint64_t>(extent, 1);
      if (!finest.units) continue;  // no chunk: nothing dispatched, nothing to bound
      if (!bound_ps_) continue;
      if (!c.estimated) {
        I_.reports.push_back(pass + ": " + (finest.compute ? "a compute dispatch" : "a render pass") +
                             " with no estimate, against dispatch_ns " + std::to_string(bound_ps_ / 1000));
        continue;
      }
      const std::uint64_t step = finest_step(f, pt, c);
      const std::uint64_t steps = c.axis == PassCut::Axis::None ? 1 : (extent + step - 1) / step;
      const auto units = [&](std::uint64_t k) { return std::min<std::uint64_t>(k * step, extent); };
      std::uint64_t dearest = finest.ps;  // of a chunk above the bound
      if (finest.ps > bound_ps_) {
        c.most = finest.units;
        const std::string what = pass + ": estimated at " + std::to_string(finest.ps / 1000) + " ns at its finest " +
                                 (c.axis == PassCut::Axis::None ? std::string("(it has no cut axis)")
                                                                : "chunk of " + std::to_string(finest.units) +
                                                                      (c.axis == PassCut::Axis::Rows ? " rows" : " units")) +
                                 ", above dispatch_ns " + std::to_string(bound_ps_ / 1000);
        // Above the hard ceiling no dispatch of the class may run: refused. Below it, one over-bound chunk per finest
        // unit, counted where emitted (Instance::over_bound_chunks).
        if (finest.compute && ceiling_ps_ && finest.ps > ceiling_ps_) {
          if (!refusal_)
            refusal_ = Refusal{past_limit(w), w.node, std::uint32_t(t), finest.ps, ceiling_ps_};
          return what + ", and above " + gpu::className(cls_) + "'s hard ceiling of " +
                 std::to_string(ceiling_ps_ / 1000) + " ns (hard_dispatch_ns), which no dispatch there may pass: " +
                 (w.exec->fits ? kSaidItFits : "give the kind a finer cut axis (CutAxis)");
        }
      } else {
        std::uint64_t lo = 1, hi = steps;  // at(units(lo)) is within the bound
        while (lo < hi) {
          const std::uint64_t mid = lo + (hi - lo + 1) / 2;
          if (c.single(units(mid)) <= bound_ps_) lo = mid;
          else hi = mid - 1;
        }
        c.most = std::max<std::uint64_t>(units(lo), 1);
      }
      if (c.axis == PassCut::Axis::Own && c.most < extent) {
        std::vector<const Count*> counts;
        bool totals = false;
        for (const Cost::CountPrice& x : pt.cost->counts) {
          static const Count texels;  // the lowering's own, which no axis but the rows divides
          const auto n = std::ranges::find(w.sizes.counts, x.name, &Count::name);
          counts.push_back(n == w.sizes.counts.end() ? &texels : &*n);
          totals |= counts.back()->prefix != nullptr;
        }
        if (totals) dearest = cut_by_totals(c, counts, step, bound_ps_);
      }
      c.over = dearest > bound_ps_;
      if (c.over)
        I_.reports.push_back("over-bound chunk: kind '" + ctx_.plan->nodes[w.node].shape.kind + "', node " +
                             std::to_string(w.node) + ", implementation '" + w.implementation + "', pass " +
                             std::to_string(t) + " '" + pt.name + "': " + std::to_string(finest.units) +
                             (c.axis == PassCut::Axis::Rows ? " rows" : " units") + " a chunk, estimated at " +
                             std::to_string(dearest / 1000) + " ns, above dispatch_ns " +
                             std::to_string(bound_ps_ / 1000));
    }
    for (Count& c : w.sizes.counts) c.prefix.reset();  // read, and as large as the axis
    return {};
  }

  /// Whether a work is cut by rows: it is regional, and its main output is not Records (a table has no rows, whichever
  /// member of its group is chosen; the type decides, not the group's declarations).
  bool by_rows(const Work& w) const { return by_rows(*w.exec, w.node); }
  bool by_rows(const Executable& x, std::uint32_t node) const {
    return x.regional && ctx_.plan->nodes[node].shape.type.structure != Structure::Records;
  }

  /// The type of a refusal of a work at the device's dispatch limits: a heavy frame, or, where its executable said it
  /// fits (Executable::fits), a wrong promise.
  static Refusal::Kind past_limit(const Work& w) {
    return w.exec->fits ? Refusal::Kind::Defect : Refusal::Kind::DispatchBound;
  }
  static constexpr const char* kSaidItFits =
      "and its fit check said it fits (Executable::fits), so what the check promises is wrong";

  /// The most rows one dispatch of a regional work may compute (the time rule): the fewest over its passes.
  static std::uint32_t cut_rows(const Work& w) {
    std::uint64_t rows = std::max<std::uint32_t>(w.height, 1);
    for (const PassCut& c : w.cuts)
      if (c.axis == PassCut::Axis::Rows) rows = std::min(rows, c.most);
    return std::uint32_t(rows);
  }

  /// Runs of one node (RunSite::kAlone): each regional work of the unit outside its runs whose passes the time rule cuts,
  /// lowered rectangle by rectangle, whatever band_bytes is. One whose products are in parts cannot be cut by rows: on
  /// apple_tile it is refused, elsewhere reported.
  std::string take_alone(Unit& u) {
    const Plan& P = *ctx_.plan;
    std::set<std::uint32_t> in_run;
    for (const RunSite& x : u.runs) in_run.insert(x.works.begin(), x.works.end());
    for (std::uint32_t w : u.works) {
      const Work& W = I_.works[w];
      if (in_run.count(w) || !by_rows(W)) continue;
      const std::uint32_t rows = cut_rows(W);
      if (rows >= W.height) continue;
      // A shadow production writes the main product at this frame's own split (pieces_of), which the stored one's may
      // not be; ids keep their usual layout.
      bool whole = whole_pieces(*P.nodes[W.node].main, W.shadow);
      if (W.ids)
        for (std::uint32_t x : W.links)
          if (P.nodes[x].ids) whole = whole && whole_pieces(*P.nodes[x].ids);
      if (!whole) {
        const std::string what = who(W.node) + ", implementation '" + W.implementation + "': its passes need rows of " +
                                 std::to_string(rows) + " to stay within dispatch_ns, and a product it writes is in parts";
        if (cls_ == gpu::DeviceClass::AppleTile) {
          // Its finest chunk is the whole raster: the pass the time rule cuts finest, estimated whole.
          std::uint32_t t = std::uint32_t(W.cuts.size());
          for (std::uint32_t k = 0; k < W.cuts.size(); ++k)
            if (W.cuts[k].axis == PassCut::Axis::Rows && (t == W.cuts.size() || W.cuts[k].most < W.cuts[t].most)) t = k;
          if (!refusal_)
            refusal_ = Refusal{past_limit(W), W.node, t, t < W.cuts.size() ? W.cuts[t].single(W.cuts[t].extent) : 0,
                               bound_ps_};
          return W.exec->fits ? what + ", " + kSaidItFits : what;
        }
        I_.reports.push_back(what);
        continue;
      }
      RunSite x;
      x.run = RunSite::kAlone;
      x.works = {w};
      x.width = W.width;
      x.height = W.height;
      std::uint64_t reach = 0;
      for (const Node* n : W.nodes) reach += n->reach;
      x.reaches = {std::uint32_t(std::min<std::uint64_t>(reach, x.height))};
      x.lags = {0};
      x.quanta = {std::max<std::uint32_t>(W.fragment->row_quantum, 1)};
      x.cut_rows = {rows};
      x.band_rows = rows;
      x.bands = (x.height + rows - 1) / rows;
      u.runs.push_back(std::move(x));
    }
    return {};
  }

  /// `published`: its fragment for a published product, where it has one (Executable::plan_published).
  std::string draft_node(std::uint32_t i, bool with_ids, Draft& d, bool published = false) {
    const PlanNode& pn = ctx_.plan->nodes[i];
    const std::uint32_t m = I_.picks[i];
    const Implementation* impl = ctx_.registry->implementation(pn.shape.kind, pn.members[m]);
    if (!impl) return refuse(Refusal::Kind::Defect, i, who(i) + ": implementation '" + pn.members[m] + "' is not registered");
    d.w = Work{};
    d.w.node = i;
    d.w.member = m;
    d.w.exec = &impl->exec;
    d.w.published = !with_ids && published && has_published(pn, m);
    d.w.fragment = with_ids ? &pn.ids_fragments[m] : d.w.published ? &*pn.published_fragments[m] : &pn.fragments[m];
    d.w.ids = with_ids;
    d.w.links = {i};
    d.w.implementation = impl->id;
    if (std::string e = warmed(d.w, pn.shape.kind, impl->id, ctx_.pipelines ? ctx_.pipelines->of(*impl) : nullptr);
        !e.empty())
      return who(i) + ": " + e;
    place(d, pn.shape.kind);
    return {};
  }

  std::string draft_chain(std::uint32_t c, bool with_ids, Draft& d) {
    const Plan& P = *ctx_.plan;
    const PlanChain& ch = P.chains[c];
    const FusedForm* F = nullptr;
    for (const FusedForm* x : ctx_.registry->fused_forms())
      if (x->id == ch.id) F = x;
    if (!F) return refuse(Refusal::Kind::Defect, ch.nodes.back(), "fused form '" + ch.id + "' is not registered");
    d.w = Work{};
    d.w.node = ch.nodes.back();
    d.w.chain = std::int32_t(c);
    d.w.exec = &F->exec;
    d.w.fragment = with_ids ? &ch.ids_fragment : &ch.fragment;
    d.w.ids = with_ids;
    d.w.links = ch.nodes;
    d.w.implementation = ch.id;
    if (std::string e = warmed(d.w, "", ch.id, ctx_.pipelines ? ctx_.pipelines->of(*F) : nullptr); !e.empty()) return e;
    std::string kind_name;
    for (std::uint32_t v : ch.nodes) kind_name += (kind_name.empty() ? "" : "+") + P.nodes[v].shape.kind;
    place(d, kind_name);
    return {};
  }

  /// The work's pipelines from the instance's set (`p`: what the set made for this very registered item): an
  /// implementation that records and is not in it is refused here, since a record callback creates nothing; so is one
  /// the set holds under the same name from another registration (a set warmed from another snapshot), whose pipelines
  /// may differ in modules, entries, render state or order.
  std::string warmed(Work& w, const std::string& kind, const std::string& id, const std::vector<gpu::Pipeline*>* p) {
    if (!ctx_.pipelines) return {};
    if (p) {
      w.pipelines = *p;
      w.warmed = true;
      w.unmade = beside_ && !Pipelines::fill(w.pipelines);
      return {};
    }
    if (!w.exec->record) return {};
    const std::string what = kind.empty() ? "fused form '" + id + "'" : "implementation '" + id + "' of kind '" + kind + "'";
    if (ctx_.pipelines->of(kind, id))
      return what + " is in the instance's warmed pipelines from another registration of it (a set warmed from another "
                    "registry snapshot), and its pipelines are not this one's";
    return what + " is not in the instance's warmed pipelines (Pipelines::warm before the frame), and a record callback "
                  "creates nothing";
  }

  std::uint32_t commit(const Draft& d) {
    Work w = d.w;
    for (const CapacityId& id : d.caps) {
      auto it = std::find(I_.capacities.begin(), I_.capacities.end(), id);
      w.capacities.push_back(std::uint32_t(it - I_.capacities.begin()));
      if (it == I_.capacities.end()) I_.capacities.push_back(id);
    }
    I_.works.push_back(std::move(w));
    return std::uint32_t(I_.works.size() - 1);
  }

  // ---- What fits (Executable::fits) and what a retry holds to (retry) ----------------------------------------------

  /// Why `x`, an implementation of node `links[0]` or a fused form over `links`, does not fit this frame, over each
  /// fragment the frame may record of it; none where it does.
  std::optional<Misfit> misfit(const Executable& x, const std::vector<std::uint32_t>& links, const Fragment& plain,
                               const Fragment* with_ids, const Fragment* published = nullptr) {
    std::vector<const Node*> nodes;
    for (std::uint32_t v : links) nodes.push_back(gnode(v));
    const std::uint32_t node = links.back();
    const auto [w, h] = raster(node);
    const void* frame = data_of(node);
    for (const Fragment* f : {&plain, with_ids, published}) {
      if (!f) continue;
      const FitContext c{nodes, *f, w, h, frame, bound_ps_, ceiling_ps_, by_rows(x, node)};
      if (x.fits(c) && !c.misfit.defect) continue;
      if (c.misfit.text.empty())
        c.misfit = {"its fit check (Executable::fits) says it does not fit and names no figure and limit (FitContext::within), "
                    "which a refusal would have to give", ~0u, 0, 0, true};
      return std::move(c.misfit);
    }
    return std::nullopt;
  }

  /// Asks the check of match `c` of the plan, where it has one and a retry may yet take it: once.
  std::string check_match(std::uint32_t c) {
    const FusedForm* f = match_check_.empty() ? nullptr : std::exchange(match_check_[c], nullptr);
    if (!f) return {};
    const PlanChain& ch = ctx_.plan->chains[c];
    const std::optional<Misfit> m = misfit(f->exec, ch.nodes, ch.fragment, ch.with_ids ? &ch.ids_fragment : nullptr);
    if (m && m->defect)
      return refuse(Refusal::Kind::Defect, ch.nodes.back(), who(ch.nodes.back()) + ", fused form '" + ch.id + "': " + m->text);
    unfit_match_[c] = m.has_value();
    return {};
  }

  /// The refusal of node `i`, none of whose members fits, where a unit has to produce it: the figures of the first
  /// member's.
  std::string refuse_unfit(std::uint32_t i, const std::vector<std::pair<std::string, Misfit>>& why) {
    std::string text = who(i) + " has to be produced this frame, and no member of group '" + ctx_.plan->nodes[i].group +
                       "' fits it";
    for (const auto& [id, m] : why) text += "; implementation '" + id + "': " + m.text;
    if (!refusal_) {
      const Misfit& m = why.front().second;
      refusal_ = Refusal{Refusal::Kind::DispatchBound, i, m.pass, m.estimate_ps, m.bound_ps};
    }
    return text;
  }

  /// What a retry may make of match `c`: it is held to one an earlier attempt took, barred from any other over a node an
  /// attempt lowered, and else free (Open), as a fresh instance always is.
  enum class Held : std::uint8_t { Open, Taken, Barred };
  Held held(std::uint32_t c) const {
    if (!carry_) return Held::Open;
    bool any = false, all = true;
    for (std::uint32_t v : ctx_.plan->chains[c].nodes) {
      const Instance::Settled& s = carry_->settled[v];
      any |= s.ran;
      all &= s.ran && s.chain == std::int32_t(c);
    }
    return all ? Held::Taken : any ? Held::Barred : Held::Open;
  }
  /// The match of an earlier attempt that elides product `q`, or none.
  std::optional<std::uint32_t> held_elided(std::uint32_t q) const {
    if (!carry_) return std::nullopt;
    const Instance::Settled& s = carry_->settled[ctx_.plan->products[q].node];
    if (!s.ran || s.chain < 0) return std::nullopt;
    const std::vector<std::uint32_t>& e = ctx_.plan->chains[std::size_t(s.chain)].elides;
    return std::find(e.begin(), e.end(), q) != e.end() ? std::optional(std::uint32_t(s.chain)) : std::nullopt;
  }
  /// Whether nothing decided so far keeps match `c` from being taken: its form fits, a retry is not barred from it, each
  /// member a link of its form names is the node's pick (a node not chosen for yet, or none of whose members fits, has
  /// none), and no product of `shared` storage it elides was answered other than keep. A retry carries none it elides: an attempt
  /// that wrote one lowered its node, which bars the match or took it.
  bool open(std::uint32_t c) const {
    if (unfit_match_[c] || held(c) == Held::Barred) return false;
    if (!named_.empty())
      for (const auto& [v, member] : named_[c])
        if (!I_.settled[v].picked || ctx_.plan->nodes[v].members[I_.picks[v]] != *member) return false;
    for (std::uint32_t q : ctx_.plan->chains[c].shared)
      if (I_.answers[q].asked && I_.answers[q].answer != Answer::Keep) return false;
    return true;
  }

  /// ProductRequest::elidable of product `q`: whether take_chains would take a match that elides it, were it and every
  /// product not yet asked for kept. Of the matches considered before those that elide it, only one that overlaps them,
  /// itself or through others between, bears on that: no other is considered, or has its check asked, here. The walk
  /// asks for a product before anything it is made from, and an elided product has one reader, so none of these
  /// matches' own products is read or carried: a unit holds its last node wherever the main walk can come to it.
  std::string would_elide(std::uint32_t q, bool& out) {
    const Plan& P = *ctx_.plan;
    const auto over = [&](const PlanChain& ch, const std::vector<std::uint8_t>& nodes) {
      return std::any_of(ch.nodes.begin(), ch.nodes.end(), [&](std::uint32_t v) { return nodes[v] != 0; });
    };
    const auto elides = [&](const PlanChain& ch) { return std::find(ch.elides.begin(), ch.elides.end(), q) != ch.elides.end(); };
    std::vector<std::uint8_t> near(P.nodes.size(), 0), covered(P.nodes.size(), 0);
    std::vector<std::uint32_t> bearing;  // the last considered first
    for (std::uint32_t c = std::uint32_t(P.chains.size()); c-- > 0;) {
      const PlanChain& ch = P.chains[c];
      if (!elides(ch) && !over(ch, near)) continue;
      bearing.push_back(c);
      for (std::uint32_t v : ch.nodes) near[v] = 1;
    }
    out = false;
    for (std::size_t k = bearing.size(); k-- > 0;) {
      const PlanChain& ch = P.chains[bearing[k]];
      if (over(ch, covered) || !comes_to(ch.nodes.back())) continue;
      if (!named_.empty())  // a link the walk has not come to yet: what is picked there decides this too
        for (const auto& [v, member] : named_[bearing[k]])
          if (std::string e = choose(v); !e.empty()) return e;
      if (std::string e = check_match(bearing[k]); !e.empty()) return e;
      if (!open(bearing[k])) continue;
      if (elides(ch)) {
        out = true;
        return {};
      }
      for (std::uint32_t v : ch.nodes) covered[v] = 1;
    }
    return {};
  }

  /// Whether the main walk can come to node `v`, whatever is answered: from the picture and every root but an ids root,
  /// through the inputs. The rest of the plan is made for ids alone, by shadow productions. The same of an
  /// instance for chosen products, whose resolver is told what the frame's is told; a match that such an instance doesn't
  /// come to is one that it comes to by what is named or published in it, if at all, and that rules the match out.
  bool comes_to(std::uint32_t v) {
    const Plan& P = *ctx_.plan;
    if (main_side_.empty()) {
      main_side_.assign(P.nodes.size(), 0);
      std::vector<std::uint32_t> stack{P.picture};
      for (const Root& r : P.roots)
        if (r.kind != RootKind::Ids) stack.push_back(r.node);
      while (!stack.empty()) {
        const std::uint32_t n = stack.back();
        stack.pop_back();
        if (main_side_[n]) continue;
        main_side_[n] = 1;
        for (const auto& port : P.nodes[n].wiring)
          for (const ShapeInput& in : port)
            if (const std::optional<std::uint32_t> u = producer(in)) stack.push_back(*u);
      }
    }
    return main_side_[v] != 0;
  }

  // ---- A node's pick: the chooser's, among the plan's members whose needs hold and that fit; once, when the instance
  // needs the node (ensure), or before, where a match that names a member at the node bears on a question (would_elide).
  std::string choose(std::uint32_t i) {
    if (chosen_[i]) return {};
    chosen_[i] = 1;
    const PlanNode& pn = ctx_.plan->nodes[i];
    auto it = runnable_.find(pn.shape.kind);
    if (it == runnable_.end())
      return who(i) + ": the preset names no member of group '" + pn.group +
             "' whose needs hold on the device (a preset admitted from outside is resolved against the device's "
             "facts before it is instantiated)";
    const auto runs = [&](std::uint32_t m) {
      return std::find(it->second->begin(), it->second->end(), pn.members[m]) != it->second->end();
    };
    std::uint32_t first = kNone;  // the first member whose needs hold
    std::vector<std::uint32_t> can;  // those that also fit the frame
    std::vector<std::pair<std::string, Misfit>> unfit;
    for (std::uint32_t m = 0; m < pn.members.size(); ++m) {
      if (!runs(m)) continue;
      if (first == kNone) first = m;
      if (I_.settled[i].picked) continue;  // a retry keeps its pick, and asks nothing again
      const Implementation* x = checked_ ? ctx_.registry->implementation(pn.shape.kind, pn.members[m]) : nullptr;
      if (x && x->exec.fits)
        if (std::optional<Misfit> why = misfit(x->exec, {i}, pn.fragments[m], pn.shape.ids ? &pn.ids_fragments[m] : nullptr,
                                               has_published(pn, m) ? &*pn.published_fragments[m] : nullptr)) {
          if (why->defect) return refuse(Refusal::Kind::Defect, i, who(i) + ", implementation '" + x->id + "': " + why->text);
          unfit.push_back({x->id, std::move(*why)});
          continue;
        }
      can.push_back(m);
    }
    if (first == kNone) return who(i) + ": no member of group '" + pn.group + "' registered for the class has its needs hold";
    if (I_.settled[i].picked) {  // a retry's: I_.picks holds it
    } else if (can.empty()) {
      // The members store the same product, so the first lays out what the store may hold; none of them is run.
      I_.picks[i] = first;
      unfit_.emplace(i, std::move(unfit));
    } else {
      I_.picks[i] = can.front();
      if (can.size() > 1 && ctx_.chooser) {  // the chooser is asked only where it has a choice
        std::vector<std::string> candidates;
        for (std::uint32_t m : can) candidates.push_back(pn.members[m]);
        const std::uint32_t pick = ctx_.chooser->choose(pn.shape.kind, pn.group, candidates);
        if (pick >= candidates.size())
          return who(i) + ": the chooser picked member " + std::to_string(pick) + " of " + std::to_string(candidates.size());
        I_.picks[i] = can[pick];
      }
      I_.settled[i].picked = true;
    }
    return {};
  }

  // ---- A node's pick, its own work drafted (unsized) and its products' pieces: once, the first time the instance needs
  // the node (it binds or asks for a product of it, or produces it for ids). A node under a read is never needed.
  std::string ensure(std::uint32_t i) {
    if (drafted_[i]) return {};
    drafted_[i] = 1;
    if (std::string e = choose(i); !e.empty()) return e;
    for (std::uint32_t c = 0; c < match_check_.size(); ++c) {
      const std::vector<std::uint32_t>& links = ctx_.plan->chains[c].nodes;
      if (!match_check_[c] || std::find(links.begin(), links.end(), i) == links.end()) continue;
      if (std::string e = check_match(c); !e.empty()) return e;
    }
    return draft_own(i, true);
  }

  static bool has_published(const PlanNode& pn, std::uint32_t m) {
    return m < pn.published_fragments.size() && pn.published_fragments[m];
  }

  /// The node's own draft and its products' pieces, with its fragment for a published product where it has one.
  std::string draft_own(std::uint32_t i, bool published) {
    const PlanNode& pn = ctx_.plan->nodes[i];
    Draft& d = draft_[i];
    if (std::string e = draft_node(i, false, d, published); !e.empty()) return e;
    d.outputs.clear();
    if (d.w.exec->outputs) {
      std::vector<std::optional<std::uint64_t>> l;
      std::vector<std::uint8_t> dm;
      d.outputs = d.w.exec->outputs(size_context(d.w, l, dm, d.caps));
    }
    for (const std::optional<std::uint32_t>& q : {pn.main, pn.ids})
      if (q)
        if (std::string e = layout(*q); !e.empty()) return e;
    return {};
  }

  /// A shadow production's main product is a private one's, whatever fragment made or will make what the store holds
  /// (own_layout_, which slot_product reads for a shadow alone).
  std::string lay_out_shadow(std::uint32_t v) {
    const PlanNode& pn = ctx_.plan->nodes[v];
    const ProductAnswer& a = I_.answers[*pn.main];
    if (!has_published(pn, I_.picks[v]) || (a.asked && a.answer == Answer::Keep)) return {};
    Draft draft = std::move(draft_[v]);
    std::vector<Piece> mains = std::move(layout_[*pn.main]), ids = pn.ids ? std::move(layout_[*pn.ids]) : std::vector<Piece>{};
    draft_[v] = Draft{};
    if (std::string e = draft_own(v, false); !e.empty()) return e;
    own_layout_[*pn.main] = std::move(layout_[*pn.main]);
    draft_[v] = std::move(draft);
    layout_[*pn.main] = std::move(mains);
    if (pn.ids) layout_[*pn.ids] = std::move(ids);
    return {};
  }

  /// The product at `q` is kept: its node's production is a private one's, laid out as such.
  std::string keep(std::uint32_t q) {
    const PlanProduct& pp = ctx_.plan->products[q];
    I_.answers[q].answer = Answer::Keep;
    if (pp.port != Port::Main || !has_published(ctx_.plan->nodes[pp.node], I_.picks[pp.node])) return {};
    return draft_own(pp.node, false);
  }

  // ---- A product's pieces as this frame produces it: its form's components, a byte component cut into parts of at
  // most slot_bytes_limit, as its node's own implementation lays them out (Executable::outputs; a fused form computes
  // the same product). A product read from the store takes the stored one's instead (adopt).
  std::string layout(std::uint32_t q) {
    const PlanProduct& pp = ctx_.plan->products[q];
    const Form* form = ctx_.registry->form(pp.form);
    if (!form) return refuse(Refusal::Kind::Defect, pp.node, "form '" + pp.form + "' is not registered");
    const Draft& d = draft_[pp.node];
    const std::uint32_t rw = d.w.width, rh = d.w.height;
    const std::size_t port = std::size_t(pp.port);
    layout_[q].clear();
    for (std::uint32_t c = 0; c < form->components.size(); ++c) {
      const Component& comp = form->components[c];
      const std::string label = pp.form + "." + comp.name;
      if (comp.kind == gpu::SlotKind::Texture) {
        Piece pc;
        pc.component = c;
        pc.desc.kind = gpu::SlotKind::Texture;
        pc.desc.texture = {comp.format, rw, rh, 1, comp.levels ? std::uint32_t(std::bit_width(std::max(rw, rh))) : 1, comp.samples, comp.usage};
        pc.desc.label = label;
        layout_[q].push_back(pc);
        continue;
      }
      const bool structures = comp.kind == gpu::SlotKind::Structure;
      std::uint64_t bytes = std::uint64_t(comp.record_bytes) * rw * rh;
      if (port < d.outputs.size() && c < d.outputs[port].size() && d.outputs[port][c])
        bytes = d.outputs[port][c];
      else if (pp.port == Port::Main && ctx_.plan->nodes[pp.node].shape.type.structure == Structure::Records)
        return refuse(Refusal::Kind::Defect, pp.node,
                      who(pp.node) + ": it writes Records, and its implementation gives no size for component '" +
                          comp.name + "' (Executable::outputs): a table has no raster to size it by");
      else if (structures)
        return refuse(Refusal::Kind::Defect, pp.node,
                      who(pp.node) + ": its implementation gives no size for component '" + comp.name +
                          "' (Executable::outputs), which holds structures: only a structure's description says it");
      if (structures) {
        Piece pc;
        pc.component = c;
        pc.desc.kind = gpu::SlotKind::Structure;
        pc.desc.bytes = bytes;
        pc.desc.label = label;
        layout_[q].push_back(pc);
        continue;
      }
      if (pp.port == Port::Main && ctx_.plan->nodes[pp.node].shape.type.structure == Structure::Records &&
          bytes % comp.record_bytes != 0)
        return refuse(Refusal::Kind::Defect, pp.node,
                      who(pp.node) + ": it writes Records, and its implementation sizes component '" + comp.name +
                          "' at " + std::to_string(bytes) + " bytes, which is no whole number of " +
                          std::to_string(comp.record_bytes) + "-byte records");
      bytes = std::max<std::uint64_t>(bytes, comp.record_bytes);
      const std::uint32_t parts = parts_of(bytes, comp.record_bytes, limit_);
      // A surface's plane is bound whole (slot_product): every part would be given the same plane, from its start.
      if (form->surface && parts > 1)
        return refuse(Refusal::Kind::Defect, pp.node,
                      who(pp.node) + ": component '" + comp.name + "' of its surface form '" + pp.form + "' is " +
                          std::to_string(bytes) + " bytes, which slot_bytes_limit (" + std::to_string(limit_) +
                          ") would cut into " + std::to_string(parts) + " parts, and a surface's plane is bound whole");
      const std::uint64_t per = parts > 1 ? std::max<std::uint64_t>(limit_ / comp.record_bytes, 1) * comp.record_bytes : bytes;
      for (std::uint32_t k = 0; k < parts; ++k) {
        Piece pc;
        pc.component = c;
        pc.part = k;
        pc.parts = parts;
        pc.desc.kind = gpu::SlotKind::Bytes;
        pc.desc.bytes = std::min(per, bytes - std::uint64_t(k) * per);
        pc.desc.label = parts > 1 ? label + ".p" + std::to_string(k) : label;
        layout_[q].push_back(pc);
      }
    }
    return {};
  }

  /// Per component of the product's form, the slots its pieces cut it into (ProductRequest::split).
  std::vector<std::uint32_t> split_of(std::uint32_t q) const {
    const Form* form = ctx_.registry->form(ctx_.plan->products[q].form);
    std::vector<std::uint32_t> out(form ? form->components.size() : 0, 0);
    for (const Piece& pc : layout_[q])
      if (pc.component < out.size()) ++out[pc.component];
    return out;
  }

  bool carried_in(std::uint32_t unit_id, std::uint32_t q) const {
    if (!carry_) return false;
    auto it = carry_->units.find(unit_id);
    return it != carry_->units.end() && !layout_[q].empty() && it->second.contains(q);
  }
  bool carried_anywhere(std::uint32_t q) const {
    if (!carry_) return false;
    for (const auto& [id, kept] : carry_->units)
      if (carried_in(id, q)) return true;
    return false;
  }
  bool ids_carried(std::uint32_t v) const {
    const std::optional<std::uint32_t>& q = ctx_.plan->nodes[v].ids;
    return q && carried_in(kFrameUnit, *q);
  }

  // ---- What the units bind, and the resolver's answers (L2). From the frame unit's starts (the picture's product, then
  // each root's but an ids root's), then from each product answered publish, in the order found, through the inputs,
  // port by port and element by element: each product stored Shared is asked the first time a unit would bind it, and
  // the walk never goes below a product its unit reads (or carries). So the questions and their order are a function of
  // the plan and the answers, and nothing under a hit is in the instance.
  std::string walk() {
    const Plan& P = *ctx_.plan;
    std::deque<std::pair<std::uint32_t, std::vector<std::uint32_t>>> todo;  // (unit, its start products)
    std::set<std::uint32_t> queued;
    // Asks for product `q`, once.
    const auto come = [&](std::uint32_t q, const auto& come) -> std::string {
      if (std::string e = ensure(P.products[q].node); !e.empty()) return e;
      // Of one that others are reached through, those first: what they are decides what it can be (PlanProduct::holds).
      if (P.products[q].storage == Storage::Shared)
        for (const std::uint32_t in : named_by(q)) {
          if (std::string e = come(in, come); !e.empty()) return e;
          const ProductAnswer& a = I_.answers[in];
          if (a.asked && a.answer == Answer::Publish && !hosted_[in] && queued.insert(in).second) todo.push_back({in, {in}});
        }
      return ask(q);
    };
    const auto come_to = [&](std::uint32_t q) { return come(q, come); };
    if (!carry_ || !carry_->frame_done) {
      std::vector<std::uint32_t> f;
      if (I_.only) {
        // Asked before anything they are made from; those answered Read or Keep are no start.
        for (std::uint32_t q : *I_.only) {
          if (std::string e = come_to(q); !e.empty()) return e;
          if (I_.answers[q].answer == Answer::Publish) f.push_back(q);
        }
        made_alone_ = f;
        // A retry: what a unit of its own failed to make was promised to the store, whether or not what is named reads it.
        if (carry_)
          for (const auto& [id, ui] : carry_->continues)
            if (id != kFrameUnit)
              if (std::string e = come_to(id); !e.empty()) return e;
      } else {
        if (const std::optional<std::uint32_t> q = picture_start()) f.push_back(*q);
        for (const Root& r : P.roots)
          if (r.kind != RootKind::Ids)
            if (const std::optional<std::uint32_t> q = P.nodes[r.node].main) f.push_back(*q);
      }
      todo.push_back({kFrameUnit, std::move(f)});
    } else {
      // The frame's unit completed: only the producers that did not are made again.
      for (const auto& [id, ui] : carry_->continues) {
        if (id == kFrameUnit) continue;
        if (!I_.only) todo.push_back({id, {id}});
        else if (std::string e = come_to(id); !e.empty()) return e;  // a unit only where it is to be published (left)
      }
    }
    for (const auto& t : todo) queued.insert(t.first);
    std::vector<std::uint8_t> made(P.products.size(), 0);  // per product: the walk went below it in the unit that writes it
    std::vector<std::uint8_t> seen;
    std::vector<std::uint32_t> stack, next;
    // A product answered publish that no unit came to: asked for by an earlier walk of this instance (choose_hosts), and
    // since then under one another unit reads or carries. It was promised to the store, so it is made.
    const auto left = [&] {
      for (std::uint32_t q = 0; q < P.products.size(); ++q) {
        if (!I_.answers[q].asked || I_.answers[q].answer != Answer::Publish || made[q] || !queued.insert(q).second) continue;
        if (hosted_[q]) apart(q, "the frame's unit does not come to it");
        todo.push_back({q, {q}});
        return true;
      }
      return false;
    };
    while (!todo.empty() || left()) {
      const std::uint32_t unit = todo.front().first;
      stack.assign(todo.front().second.rbegin(), todo.front().second.rend());
      todo.pop_front();
      seen.assign(P.nodes.size(), 0);
      while (!stack.empty()) {
        const std::uint32_t q = stack.back();
        stack.pop_back();
        const std::uint32_t v = P.products[q].node;
        if (std::string e = come_to(q); !e.empty()) return e;
        const ProductAnswer& a = I_.answers[q];
        // It comes before the frame's unit, so what it reads cannot be made there; and what that reads in turn.
        if (hosted_[q] && unit != kFrameUnit) apart(q, "the unit of " + product_text(unit) + " reads it");
        if (a.asked && a.answer == Answer::Publish && !hosted_[q] && queued.insert(q).second) todo.push_back({q, {q}});
        if (read_here(q, unit)) {
          const auto bind = [&](std::uint32_t p, const auto& bind) -> void {
            bound_[p] = 1;
            for (const std::uint32_t in : named_by(p)) bind(in, bind);  // who reads it reads those too
          };
          bind(q, bind);
          continue;
        }
        if (carried_in(unit, q) || seen[v]) continue;
        seen[v] = 1;
        reached_[v] = 1;
        made[q] = 1;
        next.clear();
        for (const auto& port : P.nodes[v].wiring)
          for (const ShapeInput& in : port)
            if (const std::optional<std::uint32_t> u = producer(in)) next.push_back(*P.nodes[*u].main);
        stack.insert(stack.end(), next.rbegin(), next.rend());
      }
    }
    return {};
  }

  std::string product_text(std::uint32_t q) const { return "product " + std::to_string(q) + " of " + who(ctx_.plan->products[q].node); }

  /// Gives product `q`, which the resolver permits the frame's unit to write, a unit of its own for the reason `why`.
  void apart(std::uint32_t q, std::string why) {
    hosted_[q] = 0;
    apart_[q] = std::move(why);
    unsettled_ = true;
  }
  void none_hosted(const std::string& why) {
    for (std::uint32_t q = 0; q < hosted_.size(); ++q)
      if (hosted_[q]) apart(q, why);
  }

  // ---- What the frame's unit hosts (L4), of what the resolver permits it (Resolution::own_unit): the walk, the matches
  // and the works, made once and for all. The first walk takes every permitted product for hosted. A rule that gives one
  // a unit of its own changes which nodes a unit comes to (a retry's units carry each their own, so a new unit may even
  // ask for more), so the walk is made again, over the answers given, until no rule finds anything. Each time fewer are
  // hosted, so that ends; with nothing permitted there is one walk. Nothing is sized before it is settled.
  std::string choose_hosts() {
    const auto any = [&] { return std::ranges::find(hosted_, 1) != hosted_.end(); };
    for (;;) {
      unsettled_ = false;
      std::ranges::fill(reached_, 0);
      if (std::string e = walk(); !e.empty()) return e;
      const auto untrusted = std::ranges::find_if(early_, [&](std::uint32_t q) { return bound_[q] != 0; });
      if (untrusted != early_.end() && any())  // so that a frame which hosts waits for no other's product, and no circle of waits closes
        none_hosted("the instance reads " + product_text(*untrusted) + ", which is not trusted yet (Resolution::trusted)");
      if (unsettled_) continue;
      take_chains();
      if (std::string e = works(); !e.empty()) return e;
      if (!any()) break;
      // The unit's works, its ids' and shadow productions' included, are those units() then records.
      std::vector<std::uint32_t> frame = needed(kFrameUnit, frame_starts());
      if (std::string e = ids_side(frame); !e.empty()) return "the frame's unit: " + e;
      frame_works_ = std::move(frame);
      break;
    }
    for (std::size_t v = 0; v < work_of_.size(); ++v)
      if (work_of_[v] != kNone) {
        I_.settled[v].ran = true;
        I_.settled[v].chain = covered_[v];
      }
    for (std::uint32_t q = 0; q < permitted_.size(); ++q)
      if (permitted_[q] && !hosted_[q])
        I_.reports.push_back("hosting: " + product_text(q) + ", permitted in the frame's unit, has a unit of its own: " + apart_[q]);
    return {};
  }

  /// The picture's product as a start of the frame's unit. Not in a retry where a match an earlier attempt took elides
  /// it: only that match reads it, so the unit comes to it through the match's own product, where it has to make that
  /// one, and where that one is carried or read it needs neither.
  std::optional<std::uint32_t> picture_start() const {
    const std::optional<std::uint32_t>& q = ctx_.plan->nodes[ctx_.plan->picture].main;
    return q && !held_elided(*q) ? q : std::nullopt;
  }

  /// The other products that lie where product `q` says, each once, in the order declared (PlanProduct::holds).
  std::vector<std::uint32_t> named_by(std::uint32_t q) const {
    std::vector<std::uint32_t> out;
    for (const PlanProduct::Held& h : ctx_.plan->products[q].holds)
      if (h.product && *h.product != q && !std::ranges::contains(out, *h.product)) out.push_back(*h.product);
    return out;
  }

  /// The resolver's answer for a product stored Shared, asked once.
  std::string ask(std::uint32_t q) {
    const Plan& P = *ctx_.plan;
    const PlanProduct& pp = P.products[q];
    ProductAnswer& a = I_.answers[q];
    if (pp.storage != Storage::Shared || a.asked || a.carried || a.held || a.names_private) return {};
    a.offset_read = pp.offset_read;
    if (held_elided(q)) {  // a retry that comes to it is making its match's product, and takes that match again
      a.held = true;
      return keep(q);
    }
    if (carried_anywhere(q)) {  // a retry: kept by a unit (the frame's or a producer's) and carried, so answered keep
      a.carried = true;
      return keep(q);
    }
    const std::vector<std::uint32_t> names = named_by(q);
    if (std::ranges::any_of(names, [&](std::uint32_t in) { return !I_.answers[in].product; })) {
      a.names_private = true;
      return keep(q);
    }
    a.key = asked_key(*ctx_.graph, *ctx_.canonical, P, *ctx_.preset, ctx_.render_epoch, q);
    ProductRequest req;
    req.key = a.key;
    req.frame = P.nodes[pp.node].frame;
    req.label = pp.form + "@" + std::to_string(pp.node) + (req.frame ? "f" + std::to_string(req.frame) : std::string());
    for (const Piece& pc : layout_[q]) req.components.push_back(pc.desc);
    req.split = split_of(q);
    req.fresh = no_reuse_;
    req.offset_read = pp.offset_read;
    req.place_read = pp.place_read;
    for (const std::uint32_t in : names) req.names.push_back(I_.answers[in].product);
    if (elidable_[q] && !(I_.only && std::ranges::find(*I_.only, q) != I_.only->end()))
      if (std::string e = would_elide(q, req.elidable); !e.empty()) return e;
    Resolution r = ctx_.resolver->resolve(req);
    if (r.answer != Answer::Keep && !r.product) return who(pp.node) + ": the resolver answered " + name(r.answer) + " with no product";
    if (no_reuse_ && r.answer != Answer::Keep)
      return who(pp.node) + ": the resolver answered " + name(r.answer) + " under no_reuse, which produces and keeps every product";
    a.asked = true;
    a.answer = r.answer;
    a.product = r.product;
    if (r.answer == Answer::Read && !r.trusted) early_.push_back(q);
    if (r.answer == Answer::Publish && !r.own_unit) {
      permitted_[q] = 1;
      if (carry_ && carry_->frame_done) apart_[q] = "the frame's unit completed in an earlier attempt";
      else hosted_[q] = 1;
    }
    // adopt types a stored form that differs from this frame's (a Defect); a reply out of the resolver's contract (a
    // split that does not describe its product, a product to publish into other than the request's) is untyped.
    if (r.answer == Answer::Read) return adopt(q, r.split.empty() ? req.split : r.split);
    if (r.answer == Answer::Publish) return check_published(q);
    return keep(q);
    return {};
  }

  static std::string component_text(const gpu::ComponentDesc& c) {
    if (c.kind == gpu::SlotKind::Texture) return texture_text(c.texture);
    return std::to_string(c.bytes) + (c.kind == gpu::SlotKind::Structure ? " bytes of structures" : " bytes");
  }
  static std::string texture_text(const gpu::TextureDesc& t) {
    std::string o = "format " + std::to_string(std::uint32_t(t.format)) + " at " + std::to_string(t.width) + "x" +
                    std::to_string(t.height);
    if (t.layers != 1 || t.levels != 1 || t.samples != 1) o += " (" + std::to_string(t.layers) + " layers, " +
                                                              std::to_string(t.levels) + " levels, " +
                                                              std::to_string(t.samples) + " samples)";
    return o;
  }

  /// A product read from the store: its pieces become the stored product's, at the split it was stored with (the part
  /// count follows from bytes, so a reader's own count may differ), each checked against this frame's: a texture's
  /// format and extent (the preset's), and every component's kind. A mismatch is refused by name, before recording: a
  /// split that does not describe the product returned is the resolver's reply out of contract (untyped); a stored
  /// component that differs from this frame's form is a Defect.
  std::string adopt(std::uint32_t q, const std::vector<std::uint32_t>& split) {
    const PlanProduct& pp = ctx_.plan->products[q];
    const Form* form = ctx_.registry->form(pp.form);
    const gpu::Product& prod = *I_.answers[q].product;
    const std::string what = who(pp.node) + ": the product read ('" + prod.label() + "')";
    if (split.size() != form->components.size())
      return what + " was stored at a split of " + std::to_string(split.size()) + " components, and its form '" + pp.form +
             "' has " + std::to_string(form->components.size());
    std::size_t total = 0;
    for (std::uint32_t n : split) total += n;
    if (total != prod.components())
      return what + " has " + std::to_string(prod.components()) + " components, and its split names " + std::to_string(total);
    std::vector<Piece> mine = std::move(layout_[q]), pieces;
    std::size_t k = 0;
    for (std::uint32_t c = 0; c < form->components.size(); ++c) {
      const Component& comp = form->components[c];
      const std::string cname = "component '" + comp.name + "'";
      const auto own = std::find_if(mine.begin(), mine.end(), [&](const Piece& x) { return x.component == c; });
      if (comp.kind == gpu::SlotKind::Texture && split[c] != 1)
        return what + ": " + cname + ", a texture, was stored in " + std::to_string(split[c]) + " slots";
      if (comp.kind == gpu::SlotKind::Structure && split[c] != 1)
        return what + ": " + cname + ", structures, was stored in " + std::to_string(split[c]) + " slots";
      if (comp.kind == gpu::SlotKind::Bytes && split[c] == 0) return what + ": " + cname + " was stored in no slot";
      for (std::uint32_t part = 0; part < split[c]; ++part, ++k) {
        const gpu::ComponentDesc& d = prod.component(k);
        if (d.kind != comp.kind)
          return refuse(Refusal::Kind::Defect, pp.node,
                        what + ": " + cname + " is stored as " + kind_text(d.kind) + ", and this frame reads " +
                            kind_text(comp.kind));
        if (comp.kind == gpu::SlotKind::Texture) {
          if (!(d.texture == own->desc.texture))
            return refuse(Refusal::Kind::Defect, pp.node,
                          what + ": " + cname + " is stored as " + texture_text(d.texture) +
                              ", and this frame reads it as " + texture_text(own->desc.texture) +
                              " (the extent is the preset's output size, in its key)");
        } else if (comp.kind == gpu::SlotKind::Bytes && (!d.bytes || d.bytes % comp.record_bytes || (split[c] > 1 && (!limit_ || d.bytes > limit_)))) {
          return refuse(Refusal::Kind::Defect, pp.node,
                        what + ": part " + std::to_string(part) + " of " + cname + " holds " + std::to_string(d.bytes) +
                            " bytes, which are not whole records of " + std::to_string(comp.record_bytes) +
                            (split[c] > 1 ? " within slot_bytes_limit" : ""));
        }
        Piece pc;
        pc.component = c;
        pc.part = part;
        pc.parts = split[c];
        pc.desc = d;
        pieces.push_back(std::move(pc));
      }
    }
    own_layout_[q] = std::move(mine);  // a shadow production writes the node's main product as this frame sizes it
    layout_[q] = std::move(pieces);
    return {};
  }

  /// A product this frame publishes into: exactly the components it asked for (the resolver replaces, never resizes).
  std::string check_published(std::uint32_t q) const {
    const PlanProduct& pp = ctx_.plan->products[q];
    const gpu::Product& prod = *I_.answers[q].product;
    const std::string what = who(pp.node) + ": the product to publish into ('" + prod.label() + "')";
    if (prod.components() != layout_[q].size())
      return what + " has " + std::to_string(prod.components()) + " components, and this frame produces " +
             std::to_string(layout_[q].size());
    for (std::size_t k = 0; k < layout_[q].size(); ++k) {
      const gpu::ComponentDesc& d = prod.component(k);
      const gpu::ComponentDesc& want = layout_[q][k].desc;
      const bool same = d.kind == want.kind && same_extent(d, want);
      if (!same)
        return what + ": its component " + std::to_string(k) + " ('" + want.label + "') is " +
               component_text(d) + ", and this frame produces " + component_text(want);
    }
    return {};
  }

  // ---- The matches it takes (plan.h, Fusion): in the plan's order, each that a unit holds, whose nodes are free, and
  // that nothing decided so far rules out (open). Holding its last node, the walk asked for every product it elides.
  void take_chains() {
    const Plan& P = *ctx_.plan;
    covered_.assign(P.nodes.size(), -1);
    elided_.assign(P.products.size(), 0);
    I_.chains.clear();
    for (ProductAnswer& a : I_.answers) a.elided = false;
    for (std::uint32_t c = 0; c < P.chains.size(); ++c) {
      const PlanChain& ch = P.chains[c];
      bool ok = reached_[ch.nodes.back()] != 0 && open(c);
      for (std::uint32_t v : ch.nodes) ok &= covered_[v] < 0;
      if (!ok) continue;
      for (std::uint32_t v : ch.nodes) covered_[v] = std::int32_t(c);
      for (std::uint32_t q : ch.elides) {
        elided_[q] = 1;
        I_.answers[q].elided = true;
      }
      I_.chains.push_back(c);
    }
  }

  // ---- The works of the main products a unit holds: each match taken, each node no match covers; in canonical node
  // order.
  std::string works() {
    const Plan& P = *ctx_.plan;
    const std::uint32_t N = std::uint32_t(P.nodes.size());
    work_of_.assign(N, kNone);
    for (std::uint32_t i = 0; i < N; ++i) {
      if (!reached_[i]) continue;
      if (covered_[i] >= 0) {
        const PlanChain& ch = P.chains[std::size_t(covered_[i])];
        if (i != ch.nodes.back()) continue;
        Draft d;
        if (std::string e = draft_chain(std::uint32_t(covered_[i]), false, d); !e.empty()) return e;
        const std::uint32_t w = commit(d);
        for (std::uint32_t v : ch.nodes) work_of_[v] = w;
      } else {
        if (const auto it = unfit_.find(i); it != unfit_.end()) return refuse_unfit(i, it->second);
        work_of_[i] = commit(draft_[i]);
      }
    }
    return {};
  }

  // ---- Units.
  bool read_here(std::uint32_t q, std::uint32_t unit_id) const {
    const ProductAnswer& a = I_.answers[q];
    if (!a.asked) return false;
    return a.answer == Answer::Read || (a.answer == Answer::Publish && unit_id != (hosted_[q] ? kFrameUnit : q));
  }

  /// The main works a unit holds: from its starts, every producer whose product is neither read here, published by
  /// another unit, nor carried.
  std::vector<std::uint32_t> needed(std::uint32_t unit_id, const std::vector<std::uint32_t>& starts) const {
    const Plan& P = *ctx_.plan;
    std::set<std::uint32_t> need;
    std::vector<std::uint32_t> stack = starts;
    while (!stack.empty()) {
      const std::uint32_t v = stack.back();
      stack.pop_back();
      const std::uint32_t w = work_of_[v];
      if (w == kNone) continue;  // never: the walk reached every node a unit holds
      if (!need.insert(w).second) continue;
      for (std::uint32_t node : I_.works[w].links)
        for (const auto& port : P.nodes[node].wiring)
          for (const ShapeInput& in : port) {
            const std::optional<std::uint32_t> u = producer(in);
            if (!u || work_of_[*u] == w) continue;  // inside the chain: elided
            const std::uint32_t q = *P.nodes[*u].main;
            if (read_here(q, unit_id) || carried_in(unit_id, q)) continue;
            stack.push_back(*u);
          }
    }
    return {need.begin(), need.end()};
  }

  /// The nodes whose ids this frame's unit must write, given its main works: from each ids root, through the elements
  /// whose ids each kind reads (InputShape::ids_read, of its own frame), each node whose ids are demanded by the plan
  /// (NodeShape::ids). The walk stops at a carried ids product, as needed() stops at a carried product, unless a work
  /// that runs here writes it again: a fused form taken with ids writes the ids of each of its links and reads through
  /// them what its first links read, so a carried link of a chain some of whose links are demanded is walked through.
  /// So in a retry a node's ids are demanded only while a reader of them still runs; with no carry this is the plan's
  /// demand exactly. A function of the plan, the carry and this instance's works, with no history.
  std::vector<std::uint8_t> ids_demand(const std::vector<std::uint32_t>& works) const {
    const Plan& P = *ctx_.plan;
    std::vector<std::uint8_t> again(P.nodes.size(), 0), demanded, seen;
    std::vector<std::uint32_t> stack;
    for (;;) {
      demanded.assign(P.nodes.size(), 0);
      seen.assign(P.nodes.size(), 0);
      for (const Root& r : P.roots)
        if (r.kind == RootKind::Ids && !I_.only) stack.push_back(r.node);
      while (!stack.empty()) {
        const std::uint32_t v = stack.back();
        stack.pop_back();
        if (seen[v] || (ids_carried(v) && !again[v])) continue;
        seen[v] = 1;
        demanded[v] = P.nodes[v].shape.ids;
        const NodeShape& shape = P.nodes[v].shape;
        for (std::size_t port = 0; port < P.nodes[v].wiring.size(); ++port)
          for (std::size_t e = 0; e < P.nodes[v].wiring[port].size(); ++e) {
            const ShapeInput& in = P.nodes[v].wiring[port][e];
            if (in.from == InputShape::From::Node && shape.inputs[port][e].ids_read) stack.push_back(in.node);
          }
      }
      // A chain with a demanded link runs with ids, writing every link's ids the plan demands: those are produced here.
      // It matters where a link's ids are carried and the chain was not taken before: a retry over nodes no attempt
      // lowered, whose ids an earlier one made by shadow productions.
      bool grew = false;
      for (std::uint32_t w : works) {
        const Work& W = I_.works[w];
        if (W.chain < 0 || !P.chains[std::size_t(W.chain)].with_ids) continue;
        bool runs_with_ids = false;
        for (std::uint32_t v : W.links) runs_with_ids |= demanded[v] != 0;
        if (!runs_with_ids) continue;
        for (std::uint32_t v : W.links)
          if (P.nodes[v].shape.ids && !again[v]) {
            again[v] = 1;
            grew = true;
          }
      }
      if (!grew) return demanded;
    }
  }

  /// The frame unit's ids (L3): a main work that writes a node's main product here writes its ids too where they are
  /// demanded (ids_demand; its fragment with ids); every other node whose ids are demanded gets a shadow production, as
  /// does every input a shadow production reads that this unit does not hold.
  std::string ids_side(std::vector<std::uint32_t>& works) {
    const Plan& P = *ctx_.plan;
    const std::uint32_t N = std::uint32_t(P.nodes.size());
    // What the unit carries is laid out first, the walk having come to its node or not: a product is seen to be carried
    // once it is laid out (carried_in), and what is carried is not made again.
    if (carry_)
      if (const auto kept = carry_->units.find(kFrameUnit); kept != carry_->units.end())
        for (const auto& [q, pieces] : kept->second)
          if (std::string e = ensure(P.products[q].node); !e.empty()) return e;
    const std::vector<std::uint8_t> demanded = ids_demand(works);
    main_here_.assign(N, 0);
    std::vector<std::uint8_t> ids_written(N, 0);
    for (std::uint32_t& w : works) {
      const Work& W = I_.works[w];
      main_here_[W.node] = 1;
      bool wants = false;
      if (W.chain < 0) {
        wants = demanded[W.node];
      } else if (P.chains[std::size_t(W.chain)].with_ids) {
        for (std::uint32_t v : W.links) wants |= demanded[v];
      }
      if (!wants) continue;
      Draft d;
      if (std::string e = W.chain < 0 ? draft_node(W.node, true, d) : draft_chain(std::uint32_t(W.chain), true, d); !e.empty())
        return e;
      const std::vector<std::uint32_t> links = W.links;
      w = commit(d);
      for (std::uint32_t v : links) ids_written[v] |= P.nodes[v].shape.ids;
    }
    for (std::uint32_t v = 0; v < N; ++v) {
      const std::uint32_t q = *P.nodes[v].main;
      if (read_here(q, kFrameUnit) || carried_in(kFrameUnit, q)) main_here_[v] = 1;
    }
    shadow_of_.assign(N, kNone);
    std::vector<std::uint32_t> todo;
    for (std::uint32_t v = N; v-- > 0;)
      if (demanded[v] && !ids_written[v]) todo.push_back(v);
    while (!todo.empty()) {
      const std::uint32_t v = todo.back();
      todo.pop_back();
      if (shadow_of_[v] != kNone) continue;
      const bool with_ids = demanded[v] && !ids_written[v];
      if (std::string e = ensure(v); !e.empty()) return e;
      if (const auto it = unfit_.find(v); it != unfit_.end()) return refuse_unfit(v, it->second);
      Draft d;
      if (std::string e = lay_out_shadow(v); !e.empty()) return e;
      if (std::string e = draft_node(v, with_ids, d); !e.empty()) return e;
      d.w.shadow = true;
      shadow_of_[v] = commit(d);
      works.push_back(shadow_of_[v]);
      ids_written[v] |= with_ids;
      for (const auto& port : P.nodes[v].wiring)
        for (const ShapeInput& in : port)
          if (const std::optional<std::uint32_t> u = producer(in); u && !main_here_[*u] && shadow_of_[*u] == kNone)
            todo.push_back(*u);
    }
    return {};
  }

  /// What the frame's unit is made for: the picture and every root but an ids root, or what the instance makes alone
  /// (InstanceContext::only), where it neither reads nor carries it.
  std::vector<std::uint32_t> frame_starts() const {
    const Plan& P = *ctx_.plan;
    std::vector<std::uint32_t> out;
    const auto root = [&](std::optional<std::uint32_t> q) {
      if (!q) return;
      if (read_here(*q, kFrameUnit) || carried_in(kFrameUnit, *q)) return;
      out.push_back(P.products[*q].node);
    };
    if (I_.only) {
      for (std::uint32_t q : made_alone_) root(q);
      return out;
    }
    root(picture_start());
    for (const Root& r : P.roots)
      if (r.kind != RootKind::Ids) root(P.nodes[r.node].main);
    return out;
  }

  std::string units() {
    const Plan& P = *ctx_.plan;
    struct Want {
      std::uint32_t id;
      std::vector<std::uint32_t> starts;
    };
    std::vector<Want> wants;
    for (std::uint32_t q = 0; q < P.products.size(); ++q)
      if (I_.answers[q].asked && I_.answers[q].answer == Answer::Publish && !hosted_[q])
        wants.push_back({q, {P.products[q].node}});
    if (!carry_ || !carry_->frame_done) wants.push_back({kFrameUnit, frame_starts()});
    for (const Want& want : wants) {
      Unit u;
      u.kind = want.id == kFrameUnit ? Unit::Kind::Frame : Unit::Kind::Producer;
      if (want.id != kFrameUnit) {
        u.product = want.id;
        u.products = {want.id};
      } else {
        for (std::uint32_t q = 0; q < I_.answers.size(); ++q)
          if (hosted_[q]) u.products.push_back(q);
      }
      if (carry_)
        if (auto it = carry_->continues.find(want.id); it != carry_->continues.end()) {
          u.continues = it->second;
          if (auto w = carry_->written.find(want.id); w != carry_->written.end()) u.written = w->second;
        }
      const bool chosen = u.kind == Unit::Kind::Frame && frame_works_;  // where it hosts: choose_hosts
      u.works = chosen ? std::move(*frame_works_) : needed(want.id, want.starts);
      const std::string where = u.kind == Unit::Kind::Frame ? std::string("the frame's unit: ")
                                                            : "the unit of product " + std::to_string(want.id) + ": ";
      if (u.kind == Unit::Kind::Frame && !chosen)
        if (std::string e = ids_side(u.works); !e.empty()) return where + e;
      if (I_.only && u.works.empty()) continue;  // nothing is left for it, not even a bracket's timestamps
      for (std::uint32_t w : u.works)
        if (std::string e = sized(w); !e.empty()) return where + e;
      std::sort(u.works.begin(), u.works.end(), [&](std::uint32_t a, std::uint32_t b) {
        const Work &x = I_.works[a], &y = I_.works[b];
        return std::tie(x.node, x.shadow, a) < std::tie(y.node, y.shadow, b);
      });
      u.runs = take_runs(u, want.id);
      if (std::string e = assemble(u, want.id); !e.empty()) return where + e;
      if (std::string e = hosted_unwritten(u); !e.empty()) return where + e;
      if (u.graph.passes.empty() && u.graph.slots.empty()) continue;
      std::uint32_t read_at = kNone;
      if (std::string e = check_unit_at(u, cls_, &read_at); !e.empty()) {
        // A read of what was not written names the work's node and the pass template that read it; L5's other checks
        // name neither.
        if (!refusal_ && read_at < u.passes.size() && u.passes[read_at].kind == PassSite::Kind::Work)
          refusal_ = Refusal{Refusal::Kind::Defect, I_.works[u.passes[read_at].work].node, u.passes[read_at].tmpl};
        return refuse(Refusal::Kind::Defect, Refusal::kUnknown, where + e);
      }
      for (std::uint32_t q : u.products) I_.answers[q].unit = std::uint32_t(I_.units.size());
      I_.units.push_back(std::move(u));
    }
    if (std::string e = reads_hold(); !e.empty()) return e;
    return hosts_hold();
  }

  /// What the finished units read: of an instance for chosen products, what was answered Read and none reads is left out
  /// (ProductAnswer::left_out), with no hold on it here. And an internal check of choose_hosts: where the frame's unit
  /// hosts, no unit reads a product that is not trusted.
  std::string reads_hold() {
    std::vector<std::uint8_t> read(I_.answers.size(), 0);
    for (const Unit& u : I_.units)
      for (std::uint32_t s = 0; s < u.slots.size(); ++s)
        if (u.slots[s].role == SlotSite::Role::Product && u.graph.slots[s].own == gpu::Ownership::SharedDerived)
          read[u.slots[s].index] = 1;
    if (std::ranges::find(hosted_, 1) != hosted_.end())
      for (std::uint32_t q : early_)
        if (read[q])
          return refuse(Refusal::Kind::Defect, ctx_.plan->products[q].node,
                        "internal: a unit reads " + product_text(q) + ", which is not trusted yet, and the frame's unit hosts others");
    if (I_.only)
      for (std::uint32_t q = 0; q < I_.answers.size(); ++q)
        if (ProductAnswer& a = I_.answers[q]; a.asked && a.answer == Answer::Read && !read[q]) {
          a.left_out = true;
          a.product.reset();
        }
    return {};
  }

  /// An internal check of choose_hosts: every hosted product is written by the frame's unit, and no unit before it reads
  /// one.
  std::string hosts_hold() {
    const auto wrong = [&](std::uint32_t q, const std::string& what) {
      return refuse(Refusal::Kind::Defect, ctx_.plan->products[q].node,
                    "internal: " + product_text(q) + " was chosen to be written by the frame's unit, and " + what);
    };
    const auto written = [&](std::uint32_t q) {
      if (!I_.hosts(q)) return false;
      const Unit& u = I_.units[*I_.answers[q].unit];
      for (std::uint32_t s = 0; s < u.slots.size(); ++s)
        if (u.slots[s].index == q && u.graph.slots[s].produced && u.slots[s].last_segment >= 0) return true;
      return false;
    };
    for (std::uint32_t q = 0; q < hosted_.size(); ++q)
      if (hosted_[q] && !written(q)) return wrong(q, "that unit does not write it");
    for (const Unit& u : I_.units)
      if (u.kind == Unit::Kind::Producer)
        for (std::uint32_t s = 0; s < u.slots.size(); ++s)
          if (const std::uint32_t q = u.slots[s].index; u.graph.slots[s].own == gpu::Ownership::SharedDerived && hosted_[q])
            return wrong(q, "the unit of " + product_text(*u.product) + ", which comes before it, reads it");
    return {};
  }

  /// A product the frame's unit hosts is written by its own node's work alone. A reader may update an input it is handed
  /// in place where that is the frame's (a kept product); one published it would change under its key for every frame
  /// that reads it. In another unit than the producer's the pass graph's own rule refuses that reader (a product read
  /// has no writing use); here its producer's writes are in the same graph, so this does.
  std::string hosted_unwritten(const Unit& u) {
    const Plan& P = *ctx_.plan;
    if (u.kind != Unit::Kind::Frame || u.products.empty()) return {};
    for (std::size_t p = 0; p < u.passes.size(); ++p) {
      if (u.passes[p].kind != PassSite::Kind::Work) continue;
      const Work& w = I_.works[u.passes[p].work];
      const gpu::PassDecl& d = u.graph.passes[p];
      for (std::uint32_t i = d.firstUse; i < d.firstUse + d.useCount; ++i) {
        const gpu::UseDecl& x = u.graph.uses[i];
        if (x.access == gpu::Access::Read || !u.graph.slots[x.slot].produced) continue;
        const std::uint32_t q = u.slots[x.slot].index, node = P.products[q].node;
        if (std::find(w.links.begin(), w.links.end(), node) != w.links.end()) continue;
        return refuse(Refusal::Kind::Defect, w.node,
                      who(w.node) + ", implementation '" + w.implementation + "', writes its input, product " +
                          std::to_string(q) + " of " + who(node) + ", which this unit publishes (Resolution::own_unit): " +
                          "every frame that reads it would read what this one left");
      }
    }
    return {};
  }

  // ---- The runs a unit takes (L8): each plan run's consecutive stages that are works of the unit, regional, written
  // here and in one slot per component; two or more make a run.
  bool whole_pieces(std::uint32_t q, bool shadow = false) const {
    for (const Piece& pc : pieces_of(q, shadow))
      if (pc.parts != 1) return false;
    return true;
  }

  /// The bytes one row of the products a stage writes holds (its main product, and its links' ids where it writes them).
  std::uint64_t row_bytes(const Work& w, std::uint32_t height) const {
    const Plan& P = *ctx_.plan;
    std::vector<std::uint32_t> written{*P.nodes[w.node].main};
    if (w.ids)
      for (std::uint32_t v : w.links)
        if (P.nodes[v].ids) written.push_back(*P.nodes[v].ids);
    std::uint64_t total = 0;
    for (std::uint32_t q : written)
      for (const Piece& pc : layout_[q]) {
        const std::uint64_t b = pc.desc.kind == gpu::SlotKind::Texture ? gpu::textureBytes(pc.desc.texture) : pc.desc.bytes;
        total += (b + height - 1) / std::max<std::uint32_t>(height, 1);
      }
    return total;
  }

  std::vector<RunSite> take_runs(const Unit& u, std::uint32_t unit_id) const {
    const Plan& P = *ctx_.plan;
    std::vector<RunSite> out;
    const std::uint64_t budget = P.context.tuning_value("band_bytes");
    if (!budget || P.runs.empty()) return out;
    std::map<std::uint32_t, std::uint32_t> work_at;  // node -> the unit's main work that holds it
    for (std::uint32_t w : u.works)
      if (!I_.works[w].shadow)
        for (std::uint32_t v : I_.works[w].links) work_at[v] = w;
    for (std::uint32_t r = 0; r < P.runs.size(); ++r) {
      const PlanRun& run = P.runs[r];
      std::vector<std::uint32_t> stages;
      const auto flush = [&]() {
        if (stages.size() >= 2) out.push_back(site(r, stages));
        stages.clear();
      };
      for (std::size_t k = 0; k < run.nodes.size();) {
        const std::uint32_t v = run.nodes[k];
        auto it = work_at.find(v);
        if (it == work_at.end()) {
          flush();
          ++k;
          continue;
        }
        const std::uint32_t w = it->second;
        const Work& W = I_.works[w];
        // A stage's links lie in the run, consecutive from here (a fused form taken inside it); its implementation, or
        // its fused form, is regional; what it writes is in one slot per component.
        bool ok = W.exec->regional && W.links.front() == v && k + W.links.size() <= run.nodes.size();
        for (std::size_t l = 0; ok && l < W.links.size(); ++l) ok = run.nodes[k + l] == W.links[l];
        ok = ok && whole_pieces(*P.nodes[W.node].main);
        if (ok && W.ids)
          for (std::uint32_t x : W.links)
            if (P.nodes[x].ids) ok = ok && whole_pieces(*P.nodes[x].ids);
        if (!ok) {
          flush();
          k += std::max<std::size_t>(1, W.links.front() == v ? W.links.size() : 1);
          continue;
        }
        // It continues the stage before it when it reads that stage's main product from this unit's own slot: not a
        // published one's, hosted here or not.
        if (!stages.empty()) {
          const std::uint32_t q = *P.nodes[run.nodes[k - 1]].main;
          const bool joined = I_.works[stages.back()].node == run.nodes[k - 1] && !read_here(q, unit_id) &&
                              !carried_in(unit_id, q) && !elided_[q] && !hosted_[q];
          if (!joined) flush();
        }
        stages.push_back(w);
        k += W.links.size();
      }
      flush();
    }
    return out;
  }

  RunSite site(std::uint32_t r, const std::vector<std::uint32_t>& stages) const {
    const Plan& P = *ctx_.plan;
    RunSite x;
    x.run = r;
    x.works = stages;
    x.width = I_.works[stages.front()].width;
    x.height = I_.works[stages.front()].height;
    // `quantum`: the least common multiple of the stages' row quanta (Fragment::row_quantum), at most the raster's
    // height (each quantum divides it: sizing refuses one that does not, so their multiple does too).
    std::uint64_t lag = 0, bytes = 0, quantum = 1;
    for (std::size_t k = 0; k < stages.size(); ++k) {
      const Work& W = I_.works[stages[k]];
      const std::uint64_t rq = std::max<std::uint32_t>(W.fragment->row_quantum, 1);
      quantum = std::min<std::uint64_t>(std::lcm(quantum, rq), std::max<std::uint32_t>(x.height, 1));
      std::uint64_t reach = 0;
      for (const Node* n : W.nodes) reach += n->reach;
      reach = std::min<std::uint64_t>(reach, x.height);
      // A lagged stage's band starts on its quantum: its lag, the one before it plus its reach, rounded up to it.
      if (k) lag = std::min<std::uint64_t>((lag + reach + rq - 1) / rq * rq, x.height);
      x.reaches.push_back(std::uint32_t(reach));
      x.lags.push_back(std::uint32_t(lag));
      x.quanta.push_back(std::uint32_t(rq));
      bytes += row_bytes(W, x.height);
      x.cut_rows.push_back(cut_rows(W));
      const std::uint32_t q = *P.nodes[W.node].main;
      const ProductAnswer& a = I_.answers[q];
      const std::vector<std::uint32_t>& order = P.runs[r].order;
      if (k + 1 < stages.size() && std::find(order.begin(), order.end(), q) != order.end() &&
          (!a.asked || a.answer == Answer::Keep))
        x.order.push_back(q);
    }
    // The band height: the smaller of the bytes rule (band_bytes over a row of the run's products) and the time rule
    // (the most rows one dispatch of each stage may compute within dispatch_ns), rounded down to the run's quantum and
    // at least one (a stage's rectangle taller than its time rule is cut again, at multiples of its own quantum).
    std::uint64_t rows = std::clamp<std::uint64_t>(P.context.tuning_value("band_bytes") / std::max<std::uint64_t>(bytes, 1),
                                                   1, std::max<std::uint32_t>(x.height, 1));
    for (std::uint32_t c : x.cut_rows) rows = std::min<std::uint64_t>(rows, std::max<std::uint32_t>(c, 1));
    rows = std::max<std::uint64_t>(rows / quantum * quantum, quantum);
    x.band_rows = std::uint32_t(rows);
    x.bands = std::uint32_t((x.height + rows - 1) / rows);
    return x;
  }

  /// The order of a unit's works with each run one block (at its last stage's place): a topological order by what
  /// each work reads, earliest (node, shadow, index) first, which is the sorted order where there is no run. None when
  /// a run's block would have to come both before and after another work.
  std::optional<std::vector<std::int64_t>> blocks(const Unit& u) const {
    const Plan& P = *ctx_.plan;
    const std::size_t R = u.runs.size();
    std::map<std::uint32_t, std::size_t> item_of;  // work -> item: a run's block (0..R-1), else R + its place in u.works
    for (std::size_t r = 0; r < R; ++r)
      for (std::uint32_t w : u.runs[r].works) item_of[w] = r;
    std::vector<std::uint32_t> loose;
    for (std::uint32_t w : u.works)
      if (!item_of.count(w)) {
        item_of[w] = R + loose.size();
        loose.push_back(w);
      }
    const std::size_t n = R + loose.size();
    std::vector<std::tuple<std::uint32_t, bool, std::uint32_t>> key(n);
    for (std::size_t r = 0; r < R; ++r) {
      const std::uint32_t w = u.runs[r].works.back();
      key[r] = {I_.works[w].node, I_.works[w].shadow, w};
    }
    for (std::size_t i = 0; i < loose.size(); ++i) key[R + i] = {I_.works[loose[i]].node, I_.works[loose[i]].shadow, loose[i]};
    std::map<std::uint32_t, std::vector<std::uint32_t>> holding;  // node -> the unit's works that hold it
    for (std::uint32_t w : u.works)
      for (std::uint32_t v : I_.works[w].links) holding[v].push_back(w);
    std::vector<std::set<std::size_t>> succ(n);
    std::vector<std::uint32_t> indeg(n, 0);
    for (std::uint32_t w : u.works) {
      const Work& W = I_.works[w];
      for (std::uint32_t v : W.links)
        for (const auto& port : P.nodes[v].wiring)
          for (const ShapeInput& in : port) {
            const std::optional<std::uint32_t> from = producer(in);
            if (!from || std::find(W.links.begin(), W.links.end(), *from) != W.links.end()) continue;
            auto h = holding.find(*from);
            if (h == holding.end()) continue;
            for (std::uint32_t d : h->second) {
              const std::size_t a = item_of[d], b = item_of[w];
              if (a != b && succ[a].insert(b).second) ++indeg[b];
            }
          }
    }
    std::set<std::pair<std::tuple<std::uint32_t, bool, std::uint32_t>, std::size_t>> ready;
    for (std::size_t i = 0; i < n; ++i)
      if (!indeg[i]) ready.insert({key[i], i});
    std::vector<std::int64_t> order;  // a run's block as -(r + 1), a work as itself
    while (!ready.empty()) {
      const std::size_t i = ready.begin()->second;
      ready.erase(ready.begin());
      order.push_back(i < R ? -std::int64_t(i + 1) : std::int64_t(loose[i - R]));
      for (std::size_t s : succ[i])
        if (!--indeg[s]) ready.insert({key[s], s});
    }
    if (order.size() != n) return std::nullopt;
    return order;
  }

  // ---- One unit's graph.
  struct Asm {
    Unit* u = nullptr;
    std::uint32_t id = 0;
    std::map<std::tuple<std::uint32_t, std::uint32_t, bool>, std::uint32_t> product;  // (product, piece, shadow) -> slot
    std::map<std::pair<std::uint32_t, std::uint32_t>, std::uint32_t> own;            // (work, template) -> slot
    std::vector<gpu::SlotDecl> slots;
    std::vector<SlotSite> sites;
    std::vector<gpu::SlotBinding> bindings;
    std::vector<std::string> labels;
    std::string error;
    std::optional<Refusal> refusal;  // the type of `error`, set with it (none: untyped)
  };
  /// A slot holding a piece of a root in Readback memory (not a shadow's): its owner reads it in its last write's
  /// segment hook, and holds it there (L4: that segment is the unit's last, and the slot is not kept).
  bool readback_root(const gpu::SlotDecl& d, const SlotSite& site) const {
    return d.own == gpu::Ownership::FrameLocal && site.role == SlotSite::Role::Product && !site.shadow &&
           d.kind == gpu::SlotKind::Bytes && d.memory == gpu::Memory::Readback && ctx_.plan->products[site.index].root;
  }
  /// An assembly's error, its type taken as the run's.
  std::string assembly_error(const Asm& a) {
    if (a.refusal && !refusal_) refusal_ = a.refusal;
    return a.error;
  }

  std::uint32_t add_slot(Asm& a, const gpu::SlotDecl& d, const SlotSite& s, gpu::SlotBinding b, std::string label) {
    a.slots.push_back(d);
    a.sites.push_back(s);
    a.bindings.push_back(std::move(b));
    a.labels.push_back(std::move(label));
    return std::uint32_t(a.slots.size() - 1);
  }

  /// A product's pieces as a slot of this unit holds them: a shadow production's are this frame's own, a read product's
  /// main ones the stored product's.
  const std::vector<Piece>& pieces_of(std::uint32_t q, bool shadow) const {
    return shadow && !own_layout_[q].empty() ? own_layout_[q] : layout_[q];
  }

  // A carry belongs to this unit alone. Another unit or a shadow may still produce the
  // same product at the newly learned size. Bind the old split for reads and pass-through alike.
  const std::vector<Piece>& bound_pieces(const Asm& a, std::uint32_t q, bool shadow = false) const {
    if (!shadow && carried_in(a.id, q)) return carry_->units.at(a.id).at(q);
    return pieces_of(q, shadow);
  }

  std::uint32_t slot_product(Asm& a, std::uint32_t q, std::uint32_t k, bool shadow = false) {
    if (auto it = a.product.find({q, k, shadow}); it != a.product.end()) return it->second;
    const PlanProduct& pp = ctx_.plan->products[q];
    const Piece& pc = bound_pieces(a, q, shadow)[k];
    const ProductAnswer& ans = I_.answers[q];
    gpu::SlotDecl d;
    gpu::SlotBinding b;
    d.kind = pc.desc.kind;
    d.bytes = pc.desc.bytes;
    d.texture = pc.desc.texture;
    const Form* form = ctx_.registry->form(pp.form);
    const std::string label = ctx_.plan->nodes[pp.node].shape.kind + "#" + std::to_string(pp.node) +
                              (shadow ? ".shadow." : ".") + pc.desc.label;
    if (shadow) {
      // A shadow production's main product: frame-local, read by other shadow productions only, never kept.
      d.own = gpu::Ownership::FrameLocal;
      d.memory = form->components[pc.component].memory;
      auto key = product_slot_key(pp.node, pp.port, pc.component, pc.part, true);
      if (!key) {
        a.error = "product " + std::to_string(q) + "'s piece " + std::to_string(k) + kPastKeyRoom;
        a.refusal.reset();
      } else {
        d.key = *key;
      }
    } else if (ans.asked && ans.answer != Answer::Keep) {
      d.own = gpu::Ownership::SharedDerived;
      d.produced = ans.answer == Answer::Publish && !read_here(q, a.id);
      b.product = ans.product;
      b.component = k;
    } else if (form->surface) {
      d.own = gpu::Ownership::EncoderSurface;
      std::uint32_t surface_root = 0;
      bool found = false;
      for (const Root& r : ctx_.plan->roots) {
        if (r.kind != RootKind::Output) continue;
        const std::optional<std::uint32_t> rq = ctx_.plan->nodes[r.node].main;
        if (rq && *rq == q) {
          found = true;
          break;
        }
        if (rq && ctx_.registry->form(ctx_.plan->products[*rq].form)->surface) ++surface_root;
      }
      if (!found || surface_root >= ctx_.surfaces.size() || !ctx_.surfaces[surface_root]) {
        a.error = "product " + std::to_string(q) + " in surface form '" + pp.form + "' has no surface to bind";
        a.refusal.reset();
      } else {
        b.surface = ctx_.surfaces[surface_root];
        b.plane = pc.component;
        if (d.kind == gpu::SlotKind::Texture) d.texture = b.surface->plane(pc.component).texture;
      }
    } else {
      d.own = gpu::Ownership::FrameLocal;
      d.memory = form->components[pc.component].memory;
      auto key = product_slot_key(pp.node, pp.port, pc.component, pc.part, false);
      if (!key) {
        a.error = "product " + std::to_string(q) + "'s piece " + std::to_string(k) + kPastKeyRoom;
        a.refusal.reset();
      } else {
        d.key = *key;
      }
      d.carried = carried_in(a.id, q);
    }
    SlotSite s;
    s.role = SlotSite::Role::Product;
    s.shadow = shadow;
    s.node = pp.node;
    s.index = q;
    s.component = pc.component;
    s.part = pc.part;
    s.parts = pc.parts;
    const std::uint32_t slot = add_slot(a, d, s, std::move(b), label);
    a.product[{q, k, shadow}] = slot;
    return slot;
  }

  std::uint32_t slot_own(Asm& a, std::uint32_t w, std::uint32_t t) {
    if (auto it = a.own.find({w, t}); it != a.own.end()) return it->second;
    const Work& work = I_.works[w];
    const SlotTemplate& st = work.fragment->slots[t];
    gpu::SlotDecl d;
    d.own = gpu::Ownership::FrameLocal;
    d.kind = st.kind;
    if (st.kind == gpu::SlotKind::Bytes) {
      d.memory = st.memory;
      d.bytes = std::max<std::uint64_t>(work.sizes.slots[t], 4);
    } else if (st.kind == gpu::SlotKind::Structure) {
      d.bytes = std::max<std::uint64_t>(work.sizes.slots[t], 256);
    } else {
      const auto& ext = work.sizes.extents[t];
      d.texture = {st.format, ext[0] ? ext[0] : work.width, ext[1] ? ext[1] : work.height, 1, 1, st.samples, st.usage};
    }
    auto key = own_slot_key(work.node, t, work.shadow);
    if (!key) {
      a.error = "own slot " + std::to_string(t) + " of node " + std::to_string(work.node) + kPastKeyRoom;
      a.refusal.reset();
    } else {
      d.key = *key;
    }
    SlotSite s;
    s.role = SlotSite::Role::Own;
    s.shadow = work.shadow;
    s.node = work.node;
    s.index = w;
    s.component = t;
    if (st.kind == gpu::SlotKind::Bytes && st.memory == gpu::Memory::Stream) {
      s.reserve = work.sizes.reserve[t] ? work.sizes.reserve[t] : d.bytes;
      // A table: one row so far; lay_tables gives it its rows, once every pass is emitted.
      d.recorded = st.recorded || work.fragment->late || std::ranges::any_of(work.fragment->passes, [&](const PassTemplate& p) { return p.table == t; });
    }
    const std::uint32_t slot = add_slot(a, d, s, {}, ctx_.plan->nodes[work.node].shape.kind + "#" +
                                                         std::to_string(work.node) + (work.shadow ? ".shadow." : ".") + st.role);
    a.own[{w, t}] = slot;
    return slot;
  }

  /// A product of another work through which others are read (PlanProduct::holds), as a use names it.
  struct Holder {
    std::uint32_t product, component;
    bool shadow;
    bool operator==(const Holder&) const = default;
  };

  /// The slots one use template names at a repetition of `count`, each with whether the use is of the whole slot: a
  /// per-repetition use of a byte component cut into as many parts as the axis has repetitions names part `rep` alone,
  /// whole (parts_of, exec.h). `holders`, where it is given: takes each Holder among them.
  std::vector<std::pair<std::uint32_t, bool>> resolve(Asm& a, std::uint32_t w, const UseTemplate& u, std::uint32_t rep,
                                                      std::uint32_t count, std::vector<Holder>* holders = nullptr) {
    const Plan& P = *ctx_.plan;
    const Work& work = I_.works[w];
    const SlotRef& r = u.slot;
    std::vector<std::pair<std::uint32_t, bool>> out;
    const bool per_rep = u.parts == UseTemplate::kPerRepetition;
    const auto pieces = [&](std::uint32_t q, std::uint32_t component, bool shadow) {
      if (holders && r.space == SlotRef::Space::Input && !P.products[q].holds.empty()) holders->push_back({q, component, shadow});
      const std::vector<Piece>& all = bound_pieces(a, q, shadow);
      for (std::uint32_t k = 0; k < all.size(); ++k) {
        const Piece& pc = all[k];
        if (component != SlotRef::kAll && pc.component != component) continue;
        if (per_rep && pc.parts > 1 && pc.parts == count) {
          if (pc.part == rep) out.push_back({slot_product(a, q, k, shadow), true});
          continue;
        }
        out.push_back({slot_product(a, q, k, shadow), false});
      }
    };
    switch (r.space) {
      case SlotRef::Space::Own:
        if (!work.sizes.lacks(r.index)) out.push_back({slot_own(a, w, r.index), false});
        break;
      case SlotRef::Space::Input: {
        const std::uint32_t node = work.links[r.link];
        const auto& port = P.nodes[node].wiring[r.index];
        std::uint32_t e = r.element == SlotRef::kStep ? (port.size() == 1 ? 0 : rep) : std::uint32_t(r.element);
        if (e >= port.size()) {
          a.error = who(node) + ": element " + std::to_string(e) + " of port " + std::to_string(r.index) + ", which has " +
                    std::to_string(port.size());
          a.refusal = Refusal{Refusal::Kind::Defect, node};
          break;
        }
        const std::optional<std::uint32_t> u = producer(port[e]);
        if (!u) break;
        const PlanNode& prod = P.nodes[*u];
        if (r.product == Port::Ids) {
          // Only the elements the kind declares it reads the ids of are bound (a constant one was checked when lowered;
          // on the Step axis, another step's element is bound to nothing), whatever else demanded the producer's ids.
          if (prod.ids && P.nodes[node].shape.inputs[r.index][e].ids_read) pieces(*prod.ids, r.component, false);
        } else {
          // A shadow production reads the main product this unit holds, else its producer's shadow production's.
          pieces(*prod.main, r.component, work.shadow && !main_here_[*u]);
        }
        break;
      }
      case SlotRef::Space::Output: {
        const std::uint32_t node = work.links[r.link];
        if (r.index == std::uint32_t(Port::Ids)) {
          if (P.nodes[node].ids) pieces(*P.nodes[node].ids, r.component, false);
        } else {
          pieces(*P.nodes[node].main, r.component, work.shadow);
        }
        break;
      }
    }
    return out;
  }

  /// The slots that a pass of work `w` reads through `holders`, products that it reads, and through what those lead to
  /// (PlanProduct::holds): structures that a top-level one names, and what a fragment says that its output holds.
  std::vector<std::uint32_t> read_through(Asm& a, std::uint32_t w, std::vector<Holder> holders) {
    const Plan& P = *ctx_.plan;
    std::vector<std::uint32_t> out;
    const auto overlap = [](std::uint32_t x, std::uint32_t y) { return x == y || x == SlotRef::kAll || y == SlotRef::kAll; };
    for (std::size_t k = 0; k < holders.size(); ++k) {
      const Holder at = holders[k];
      const PlanProduct& pp = P.products[at.product];
      bool own = false;
      for (const PlanProduct::Held& h : pp.holds) {
        if (!overlap(h.component, at.component)) continue;
        if (!h.product) {
          own = true;
          continue;
        }
        const PlanProduct& to = P.products[*h.product];
        // Its maker's own, or an input of its maker's: of a shadow production where this unit has no other.
        const bool shadow = to.port == Port::Main && (to.node == pp.node ? at.shadow : I_.works[w].shadow && !main_here_[to.node]);
        if (elided_[*h.product] && !shadow) continue;  // inside the fused form that made the holder, which says what it holds instead
        const std::vector<Piece>& all = bound_pieces(a, *h.product, shadow);
        for (std::uint32_t p = 0; p < all.size(); ++p)
          if (overlap(h.target, all[p].component)) out.push_back(slot_product(a, *h.product, p, shadow));
        const Holder next{*h.product, h.target, shadow};
        if (!to.holds.empty() && !std::ranges::contains(holders, next)) holders.push_back(next);
      }
      if (!own) continue;  // else in this unit, by the work that made it here
      for (const std::uint32_t maker : a.u->works) {
        const Work& M = I_.works[maker];
        const auto link = std::ranges::find(M.links, pp.node);
        if (link == M.links.end() || (pp.port == Port::Main ? M.shadow != at.shadow : !M.ids)) continue;
        const UseTemplate read{SlotRef::output(pp.port, at.component, std::uint32_t(link - M.links.begin())), gpu::Access::Read, gpu::kStageCompute};
        const std::vector<PassTemplate::Through> led = through(*M.fragment, {&read, 1}, gpu::kStageCompute);
        std::vector<std::uint8_t> there(led.size());
        for (std::size_t t = 0; t < led.size(); ++t) {
          there[t] = (led[t].by == 0 || there[led[t].by - 1]) && !names_absent(led[t].slot, M.sizes.absent);
          if (there[t] && led[t].slot.space == SlotRef::Space::Own) out.push_back(slot_own(a, maker, led[t].slot.index));
        }
      }
    }
    return out;
  }

  // ---- Recycling (Fragment::recyclable; Unit::recycling).
  struct Recycle {
    struct Group {
      std::uint32_t reader = kNone, port = 0;  // the work reading the group, and its list port
      std::vector<std::uint32_t> elements;    // per product: its element in the port
      std::vector<std::uint32_t> products;    // in element order
      std::vector<std::uint32_t> producers;   // per product: its work
      std::vector<std::string> declined;      // non-empty: not recycled, each product's reason
      std::vector<std::uint32_t> batch;       // per product: its batch, from 0 (assemble, on the order's dependencies)
      std::string joined;                     // the use that holds its largest batch together, where that is several
      std::vector<std::optional<Region>> stated;  // per product: stated_reads' answers, empty until asked
      /// The most products of one batch: what the group holds at a time.
      std::uint32_t held() const {
        std::uint32_t most = 1;
        for (std::uint32_t b : batch) most = std::max(most, std::uint32_t(std::count(batch.begin(), batch.end(), b)));
        return most;
      }
    };
    std::vector<Group> groups;
    std::set<std::uint32_t> transposed;  // readers in a run of one, emitted a step at a time
  };

  /// The run of the unit a work is a stage of, or null.
  static const RunSite* run_of(const Unit& u, std::uint32_t w) {
    for (const RunSite& x : u.runs)
      if (std::find(x.works.begin(), x.works.end(), w) != x.works.end()) return &x;
    return nullptr;
  }

  /// The groups of the products the unit's works declare recyclable, and why each one that cannot be recycled is not,
  /// from what is known before the passes are emitted (the runs settled): the conditions on the products, their reader
  /// and the runs. The passes are checked once emitted. (`timed` with a marked product was refused in run().)
  std::string recycle_groups(const Unit& u, Recycle& rc) {
    const Plan& P = *ctx_.plan;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> declared;  // (product, its work)
    for (std::uint32_t w : u.works) {
      const Work& W = I_.works[w];
      if (W.shadow) continue;
      for (std::uint32_t v : W.links)
        if (P.products[*P.nodes[v].main].recyclable) declared.push_back({*P.nodes[v].main, w});
    }
    if (declared.empty()) return {};
    std::map<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>, std::size_t> at;  // (reader, its node, port) -> group
    for (const auto& [q, w] : declared) {
      const PlanProduct& pp = P.products[q];
      const Work& W = I_.works[w];
      const ProductAnswer& ans = I_.answers[q];
      // Its readers: (node, port, element). A product read twice is in the group of each reader here, declining each.
      std::vector<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>> readers;
      for (std::uint32_t r = 0; r < P.nodes.size(); ++r)
        for (std::uint32_t p = 0; p < P.nodes[r].wiring.size(); ++p)
          for (std::uint32_t e = 0; e < P.nodes[r].wiring[p].size(); ++e)
            if (const std::optional<std::uint32_t> from = producer(P.nodes[r].wiring[p][e]); from && *from == pp.node)
              readers.emplace_back(r, p, e);
      // The unit's main work holding a node (its ids variant where ids_side replaced it, which work_of_ does not name).
      const auto holder = [&](std::uint32_t node) {
        for (std::uint32_t x : u.works)
          if (!I_.works[x].shadow &&
              std::find(I_.works[x].links.begin(), I_.works[x].links.end(), node) != I_.works[x].links.end())
            return x;
        return kNone;
      };
      const std::uint32_t found = std::uint32_t(readers.size());
      const std::uint32_t wr = found ? holder(std::get<0>(readers.front())) : kNone;
      const bool here = wr != kNone;
      const RunSite* wrun = run_of(u, w);
      const RunSite* rrun = here ? run_of(u, wr) : nullptr;
      std::string why;
      if (W.chain >= 0) why = "it is in fused form '" + P.chains[std::size_t(W.chain)].id + "'";
      else if (!W.fragment->recyclable) why = "the member picked for it, '" + W.implementation + "', does not declare it";
      else if (pp.reads != 1 || found != 1) why = "it has " + std::to_string(pp.reads) + " readers, not one";
      else if (pp.root) why = "it is a root";
      else if (pp.offset_read || pp.place_read) why = "it is read at an offset, by other frames";
      else if (pp.context_read) why = "it is read as a whole picture, which its reader's frame says nothing of";
      else if (P.nodes[std::get<0>(readers.front())].context != P.nodes[pp.node].context) why = "it is of another context than its reader";
      else if (ans.asked && ans.answer != Answer::Keep) why = std::string("it is stored shared (") + name(ans.answer) + ")";
      else if (carried_anywhere(q)) why = "a retry carries it";
      else if (!whole_pieces(q)) why = "it is in parts";
      else if (!ctx_.reuse_scratch) why = "reuse is off (InstanceContext::reuse_scratch), so no storage would be shared";
      else if (!here) why = "its reader is in another unit";
      else if (I_.works[wr].chain >= 0 && !asked_for(I_.works[wr], std::get<0>(readers.front()))) why = "its reader is in fused form '" + P.chains[std::size_t(I_.works[wr].chain)].id + "'";
      else if (is_judged(I_.works[wr]))
        why = "its reader, implementation '" + I_.works[wr].implementation + "', is judged";
      else if (wrun && wrun->works.size() > 1)
        why = "it is written by a stage of a run of " + std::to_string(wrun->works.size()) + " stages";
      else if (rrun && rrun->works.size() > 1)
        why = "its reader is a stage of a run of " + std::to_string(rrun->works.size()) +
              " stages, whose bands interleave its steps, so it cannot be emitted a step at a time";
      std::vector<std::tuple<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>, std::uint32_t, std::uint32_t>> keys;  // key, port, element
      for (const auto& [r, p, e] : readers)
        if (const std::uint32_t x = holder(r); x != kNone) keys.push_back({{x, r, p}, p, e});
      // A hosted one is declined alone, as in a unit of its own: its reader's group holds the products kept here.
      if (keys.empty() || hosted_[q]) keys = {{{kNone, kNone, q}, 0, 0}};
      for (const auto& [key, port, element] : keys) {
        auto it = at.find(key);
        if (it == at.end()) {
          it = at.emplace(key, rc.groups.size()).first;
          rc.groups.emplace_back();
          rc.groups.back().reader = std::get<0>(key);
          rc.groups.back().port = port;
        }
        Recycle::Group& g = rc.groups[it->second];
        g.elements.push_back(element);
        g.products.push_back(q);
        g.producers.push_back(w);
        if (!why.empty()) g.declined.push_back("product " + std::to_string(q) + " of " + who(pp.node) + ": " + why);
      }
    }
    for (Recycle::Group& g : rc.groups) {
      std::vector<std::size_t> idx(g.products.size());
      for (std::size_t k = 0; k < idx.size(); ++k) idx[k] = k;
      std::sort(idx.begin(), idx.end(), [&](std::size_t a, std::size_t b) { return g.elements[a] < g.elements[b]; });
      Recycle::Group sorted = g;
      for (std::size_t k = 0; k < idx.size(); ++k) {
        sorted.elements[k] = g.elements[idx[k]];
        sorted.products[k] = g.products[idx[k]];
        sorted.producers[k] = g.producers[idx[k]];
      }
      g = std::move(sorted);
      if (!g.declined.empty()) continue;
      if (const RunSite* x = run_of(u, g.reader); x && x->works.size() == 1) rc.transposed.insert(g.reader);
    }
    return {};
  }

  /// Whether a work's passes cut on axes of their own may have no chunks this frame (an extent of 0), or the refusal
  /// (L5.chunks), naming the pass, the slot and the reason. Decided once per pass, for each of its repetitions alike,
  /// before any pass of the work is emitted, from the fragment's declarations and this frame's extents alone, never
  /// from what the unit emits or holds (no slot's state, use order or carry is consulted): a pass
  /// with no chunks writes nothing, so it may have none only where every slot it writes is a slot of a complementary
  /// set (Fragment::complements) it is a member of, and another member of that set is emitted this frame: has chunks and
  /// is repeated at least once, by the counts the emission uses (`chunks_of`, `count_of`). The set is
  /// one full writer by its declaration, product and root slots included; the graph does not verify that the members
  /// cover the slots (the node's sizes asserts it, per frame). Everything else is refused, failing closed:
  ///   - a cut with a combine: a combine at a count of 0 is not built, because no kind has one;
  ///   - a slot outside a set, however it is otherwise written or read: part of it written by another pass, the whole
  ///     of it by an initializer or another pass with no chunks, or carried in. Modelling those exactly is left out,
  ///     because no kind needs them at an extent of 0.
  /// A later consumer that needs one extends this deliberately.
  template <class ChunksOf, class CountOf>
  std::string zero_chunks(std::uint32_t w, const ChunksOf& chunks_of, const CountOf& count_of) const {
    const Work& work = I_.works[w];
    const Fragment& f = *work.fragment;
    for (std::size_t t = 0; t < f.passes.size() && t < work.cuts.size(); ++t) {
      if (work.cuts[t].axis != PassCut::Axis::Own || chunks_of(t) != 0) continue;
      const PassTemplate& pt = f.passes[t];
      const std::string head = "L5.chunks: " + who(work.node) + ", implementation '" + work.implementation + "', pass " +
                               std::to_string(t) + " '" + pt.name + "' is cut on '" + pt.cut->extent +
                               "', whose extent is 0 this frame, so it has no chunks";
      const std::string tail = "; a pass lowers to no chunk only where every slot it writes is a slot of a "
                               "complementary set (Fragment::complements) with a member that is emitted (has chunks "
                               "and repeats)";
      // The slots it declares it writes, by name, for each refusal.
      std::string declared;
      for (const UseTemplate& ut : pt.uses)
        if (ut.access != gpu::Access::Read && !names_absent(ut.slot, work.sizes.absent))
          declared += (declared.empty() ? "" : ", ") + slot_ref_name(f, ut.slot);
      if (pt.cut->combine)
        return head + ", and it has a combine (template " + std::to_string(*pt.cut->combine) + " '" +
               f.passes[*pt.cut->combine].name + "'), which is not built for a count of 0" +
               (declared.empty() ? std::string("; it declares no write") : "; it writes " + declared) +
               ", unwritten with no chunks" + tail;
      std::optional<std::size_t> set;
      for (std::size_t k = 0; k < f.complements.size(); ++k)
        if (std::find(f.complements[k].members.begin(), f.complements[k].members.end(), t) != f.complements[k].members.end())
          set = k;
      // No set authorizes it, whatever it writes: a pass that declares no write is refused as one that does.
      if (!set && declared.empty())
        return head + ": it declares no write and is a member of no complementary set, so none authorizes it to have "
                      "no chunks" + tail;
      for (const UseTemplate& ut : pt.uses) {
        if (ut.access == gpu::Access::Read || names_absent(ut.slot, work.sizes.absent)) continue;
        const bool covered = set && std::find(f.complements[*set].slots.begin(), f.complements[*set].slots.end(),
                                              ut.slot) != f.complements[*set].slots.end();
        if (!covered)
          return head + ": it writes " + slot_ref_name(f, ut.slot) + ", which " +
                 (set ? "complementary set " + std::to_string(*set) + ", of which it is a member, does not name"
                      : std::string("no complementary set covers (it is a member of none)")) +
                 ", so with no chunks it is unwritten" + tail;
      }
      if (set) {
        bool chunked = false, emitted = false;
        for (std::uint32_t m : f.complements[*set].members) {
          if (m == t || chunks_of(m) == 0) continue;
          chunked = true;
          emitted = emitted || count_of(f.passes[m].repeat) != 0;
        }
        if (!chunked)
          return head + ": every member of complementary set " + std::to_string(*set) +
                 " has no chunks this frame, so its slots, " + declared + ", are unwritten" + tail;
        if (!emitted)
          return head + ": the members of complementary set " + std::to_string(*set) +
                 " that have chunks repeat 0 times this frame (their axis has no repetition), so none is emitted and "
                 "its slots, " + declared + ", are unwritten" + tail;
      }
    }
    return {};
  }
  /// The works of the unit that L4 orders abreast (Fragment::abreast), each with the first of its row. A row is works of
  /// one implementation, none of which waits on another through any chain of `succ`, the passes' dependencies, and
  /// whose own scratch comes to at most `abreast_bytes`. Only works holding the same large temporaries may go together:
  /// joining their dependencies would otherwise force the temporaries to live together too. The first passes are made to
  /// wait on all that any of them waits on, so once one is taken nothing else is waited for until the last is done. That
  /// makes no circle, since a pass a row waits on waits on none of the row: a work that waits on itself through another,
  /// as the dependencies of an earlier row can make one do, is in no row.
  std::map<std::uint32_t, std::uint32_t> set_abreast(const Unit& u, const Asm& a, const std::vector<std::uint32_t>& work_of_pass,
                                                     const std::map<std::uint32_t, std::set<std::uint32_t>>& large,
                                                     std::vector<std::vector<std::size_t>>& succ, std::vector<std::uint32_t>& indeg) const {
    std::map<std::uint32_t, std::uint32_t> first_of;
    const std::uint64_t room = ctx_.plan->context.tuning_value("abreast_bytes");
    if (!room) return first_of;
    using Row = std::pair<std::string, std::set<std::uint32_t>>;
    std::map<Row, std::vector<std::uint32_t>> alike;
    for (std::uint32_t w : u.works) {
      const Work& W = I_.works[w];
      if (!W.fragment->abreast || run_of(u, w)) continue;
      Row key{W.implementation, {}};
      if (const auto it = large.find(w); it != large.end()) key.second = it->second;
      alike[key].push_back(w);
    }
    const auto scratch = [&](std::uint32_t w) {
      std::uint64_t bytes = 0;
      for (auto it = a.own.lower_bound({w, 0}); it != a.own.end() && it->first.first == w; ++it)
        if (const gpu::SlotDecl& d = a.slots[it->second]; d.memory == gpu::Memory::Scratch)
          bytes += d.kind == gpu::SlotKind::Texture ? gpu::textureBytes(d.texture) : d.bytes;
      return bytes;
    };
    const std::size_t n = succ.size();
    // The works with a pass that waits on one of w's; w itself where another work is between.
    const auto waiting_on = [&](std::uint32_t w) {
      std::vector<std::uint8_t> seen(n, 0);
      std::vector<std::size_t> todo;
      std::set<std::uint32_t> works;
      for (std::size_t i = 0; i < n; ++i)
        if (work_of_pass[i] == w) todo.push_back(i);
      while (!todo.empty()) {
        const std::size_t i = todo.back();
        todo.pop_back();
        for (std::size_t j : succ[i]) {
          if (work_of_pass[i] != w || work_of_pass[j] != w) works.insert(work_of_pass[j]);
          if (!seen[j]) seen[j] = 1, todo.push_back(j);
        }
      }
      return works;
    };
    for (auto& [implementation, left] : alike)
      while (left.size() > 1) {
        std::map<std::uint32_t, std::set<std::uint32_t>> row;  // its works -> those that wait on each
        std::vector<std::uint32_t> later;
        std::uint64_t bytes = 0;
        for (std::uint32_t w : left) {
          const std::uint64_t own = scratch(w);
          std::set<std::uint32_t> waits = waiting_on(w);
          if (waits.count(w)) continue;
          const bool joins = row.empty() || (bytes + own <= room && std::ranges::none_of(row, [&](const auto& other) {
            return other.second.count(w) || waits.count(other.first);
          }));
          if (joins) bytes += own, row.emplace(w, std::move(waits));
          else later.push_back(w);
        }
        left = std::move(later);
        if (row.size() < 2) continue;
        for (const auto& [w, waits] : row) first_of[w] = row.begin()->first;
        std::vector<std::uint8_t> begins(n, 1);  // of a pass of the row: it waits on none of the row
        std::vector<std::size_t> waited;         // the passes outside it that it waits on
        for (std::size_t i = 0; i < n; ++i) {
          const bool in = row.count(work_of_pass[i]);
          bool on = false;
          for (std::size_t j : succ[i])
            if (row.count(work_of_pass[j])) (in ? void(begins[j] = 0) : void(on = true));
          if (on) waited.push_back(i);
        }
        for (std::size_t j = 0; j < n; ++j)
          if (begins[j] && row.count(work_of_pass[j]))
            for (std::size_t i : waited)
              if (std::ranges::find(succ[i], j) == succ[i].end()) succ[i].push_back(j), ++indeg[j];
      }
    return first_of;
  }

  std::string assemble(Unit& u, std::uint32_t unit_id) {
    const Plan& P = *ctx_.plan;
    Asm a;
    a.u = &u;
    a.id = unit_id;
    std::vector<Pending> prog;
    std::vector<std::uint32_t> work_of_pass;
    std::set<std::uint32_t> late_at;  // works whose late CPU work has its pass
    Recycle rc;  // the recycled groups (recycle_groups), decided once the runs are settled
    /// One pass of a work's template at a repetition, computing `region`; inside a run, `rows` gives each use's rows.
    const auto emit = [&](std::uint32_t w, std::size_t t, std::uint32_t rep, std::uint32_t count, const Region& region,
                          std::int32_t run, std::uint32_t band, const std::function<UsePart(const UseTemplate&)>& rows,
                          const Chunk& chunk = {}, bool later = false, const std::vector<SlotRef>* kept = nullptr) {
      if (!a.error.empty()) return;  // the first refusal stands; the work's later passes are not made
      const Work& work = I_.works[w];
      const PassTemplate& pt = work.fragment->passes[t];
      if (work.cuts[t].absent) return;
      Pending pd;
      pd.decl.kind = pt.kind;
      pd.decl.flags = pt.flags;
      pd.decl.tileWidth = pt.tile_width, pd.decl.tileHeight = pt.tile_height;
      pd.site.kind = PassSite::Kind::Work;
      pd.site.work = w;
      pd.site.tmpl = std::uint32_t(t);
      pd.site.repetition = rep;
      pd.site.count = count;
      pd.site.region = region;
      pd.site.run = run;
      pd.site.band = band;
      pd.site.chunk = chunk;
      pd.site.needed = {0, 0, work.width, work.height};  // all of it, until grant_needed
      if (t < work.cuts.size() && work.cuts[t].estimated) {
        const PassCut& c = work.cuts[t];
        const std::uint64_t units = c.axis == PassCut::Axis::Rows  ? region.height
                                    : c.axis == PassCut::Axis::Own ? chunk.end - chunk.begin
                                                                   : 1;
        pd.site.estimated = true;
        pd.site.estimate_ps = c.at(units, chunk.index);
        pd.site.units = units;
        pd.site.provenance = pt.cost->provenance;
        if (!c.swept.empty()) {
          const PassCut::Fit fit = c.fit(units, chunk.index);
          const auto name = [&](std::uint32_t k) {
            return k == 0 ? std::string("fixed") : k == 1 ? std::string("unit") : pt.cost->counts[k - 2].name;
          };
          const auto per = [&](std::uint32_t k) {
            return std::string(k == 0 ? " dispatches a chunk" : k == 1 ? " units a chunk"
                                       : c.terms[k - 2].per_dispatch ? " a dispatch" : " a chunk");
          };
          if (fit.outside) {
            pd.site.provenance = Cost::Provenance::Provisional;
            pd.site.cost_note = "outside the row's swept range: " + name(fit.term) + " " + std::to_string(fit.value) +
                                per(fit.term) + ", swept " + std::to_string(c.swept[fit.term].min) + " to " +
                                std::to_string(c.swept[fit.term].max);
          } else if (!fit.clamped.empty()) {
            pd.site.cost_note = "clamped:";
            for (const auto& [k, v] : fit.clamped)
              pd.site.cost_note += " " + name(k) + " " + std::to_string(v) + per(k) + " up to " + std::to_string(c.swept[k].min);
          }
        }
      }
      pd.label = P.nodes[work.node].shape.kind + "#" + std::to_string(work.node) + (work.shadow ? ".shadow." : ".") +
                 pt.name + (count > 1 ? "[" + std::to_string(rep) + "]" : "") +
                 (pt.cut && chunk.count > 1 ? "<" + std::to_string(chunk.index) + ">" : "") +
                 (run >= 0 ? "{" + std::to_string(region.y) + "+" + std::to_string(region.height) + "}" : "");
      // The pass whose recording late CPU work runs at (Fragment::late) reads all of it that is written, and what it names.
      std::vector<UseTemplate> late;
      if (work.fragment->late && has_dispatch(pt) && pt.kind != gpu::PassKind::BuildStructures && late_at.insert(w).second) {
        const std::uint32_t at = pt.kind == gpu::PassKind::Render || (pt.kind == gpu::PassKind::Native && native_render(pt)) ? gpu::kStageFragment : gpu::kStageCompute;
        for (std::uint32_t s = 0; s < work.fragment->slots.size(); ++s)
          if (written_late(*work.fragment, s)) late.push_back({SlotRef::own(s), gpu::Access::Read, at});
        for (const SlotRef& r : *work.fragment->late) late.push_back({r, gpu::Access::Read, at});
      }
      // What the pass reads through the holders that it reads (Fragment::holds, PlanProduct::holds), a use of the pass that
      // no callback finds by its place. An own use that is a Write stands: it says that the pass reads nothing of the slot.
      const auto read_too = [&](std::uint32_t slot, std::uint32_t stages, const UsePart& part) {
        const auto had = std::ranges::find(pd.uses, slot, &gpu::UseDecl::slot);
        const std::uint32_t at = std::uint32_t(had - pd.uses.begin());
        if (had == pd.uses.end()) {
          pd.uses.push_back({slot, gpu::Access::Read, stages});
          pd.parts.push_back(part);
          pd.promoted.push_back(false);
          pd.whole.push_back(false);
        } else if (had->access != gpu::Access::Write) {
          had->stages |= stages;
          UsePart& was = pd.parts[at];
          if (had->access == gpu::Access::Read && was.rows && was.rows != part.rows) was.row0 = was.row1 = was.rows = 0;
          else if (had->access == gpu::Access::Read && was.rows) was.row0 = std::min(was.row0, part.row0), was.row1 = std::max(was.row1, part.row1);
        }
        return at;
      };
      std::vector<Holder> holders;  // the products of other works among what a use names
      const auto follow = [&](std::uint32_t stages) {
        if (!holders.empty())
          for (const std::uint32_t slot : read_through(a, w, std::exchange(holders, {}))) read_too(slot, stages, {});
      };
      for (std::size_t ui = 0; ui < pt.uses.size() + late.size(); ++ui) {
        const UseTemplate& ut = ui < pt.uses.size() ? pt.uses[ui] : late[ui - pt.uses.size()];
        std::vector<std::uint32_t> at_uses;
        gpu::Access acc = ut.accumulate ? (rep == 0 ? gpu::Access::Write : gpu::Access::ReadWrite) : ut.access;
        if (later && acc == gpu::Access::Write) acc = gpu::Access::ReadWrite;  // a later chunk keeps what earlier ones wrote
        // A later member of a complementary set keeps what the set's earlier chunks wrote (Fragment::complements).
        if (kept && acc == gpu::Access::Write && std::find(kept->begin(), kept->end(), ut.slot) != kept->end())
          acc = gpu::Access::ReadWrite;
        // The part this use writes of a slot it does not cut, before it is narrowed to a use's 16 bits.
        std::uint32_t part_k = 0, part_n = 0;
        if (ut.parts == UseTemplate::kPerRepetition) part_k = rep, part_n = count;
        else if (ut.parts) part_k = ut.part, part_n = ut.parts;
        UsePart part;
        part.part = std::uint16_t(part_k), part.parts = std::uint16_t(part_n);
        const UsePart by_rows = rows ? rows(ut) : UsePart{};
        const bool follows = ut.access != gpu::Access::Write && (ut.stages & kFollows) && !ut.unfollowed;
        const std::vector<std::pair<std::uint32_t, bool>> resolved = resolve(a, w, ut, rep, count, follows ? &holders : nullptr);
        if (!a.error.empty()) return;  // resolve refused: its text and type stand, and no later use is made
        if (resolved.empty() && names_absent(ut.slot, work.sizes.absent)) {  // what no pass can do without
          const char* as = ut.stages & (gpu::kStageColorTarget | gpu::kStageDepthTarget) ? "a target of its rasteriser"
                           : pt.kind == gpu::PassKind::Copy                              ? "a side of its copy"
                                                                                         : nullptr;
          if (as) {
            a.error = who(work.node) + ", implementation '" + work.implementation + "': pass " + std::to_string(t) + " '" +
                      pt.name + "' is emitted, and " + slot_ref_name(*work.fragment, ut.slot) + ", " + as +
                      ", is absent this frame (Sizes::absent)";
            a.refusal = Refusal{Refusal::Kind::Defect, work.node, std::uint32_t(t)};
            return;
          }
        }
        for (const auto& [slot, whole] : resolved) {
          if (!whole && part_n && (part_n > 0xFFFF || part_k >= part_n)) {
            a.error = "L5.parts: pass '" + pd.label + "' writes part " + std::to_string(part_k) + " of " +
                      std::to_string(part_n) + " of " + a.labels[slot] + ", past the 65,535 parts a use can name";
            return;
          }
          UsePart this_part = whole ? UsePart{} : part;
          this_part.row0 = by_rows.row0, this_part.row1 = by_rows.row1, this_part.rows = by_rows.rows;
          const bool promoted = later && !ut.accumulate && ut.access == gpu::Access::Write && !this_part.parts &&
                                !this_part.rows;
          const bool whole_write = acc == gpu::Access::Write && !this_part.parts && !this_part.rows;
          std::uint32_t at = kNone;
          for (std::uint32_t x = 0; x < pd.uses.size(); ++x)
            if (pd.uses[x].slot == slot) at = x;
          if (at == kNone) {
            pd.uses.push_back({slot, acc, ut.stages});
            pd.parts.push_back(this_part);
            pd.promoted.push_back(promoted);
            pd.whole.push_back(whole_write);
            at = std::uint32_t(pd.uses.size() - 1);
          } else {
            pd.promoted[at] = pd.promoted[at] && promoted;
            pd.whole[at] = pd.whole[at] || whole_write;
            pd.uses[at].access = merge(pd.uses[at].access, acc);
            pd.uses[at].stages |= ut.stages;
            UsePart& had = pd.parts[at];
            const bool parted = had.parts && this_part.parts && !had.rows && !this_part.rows;
            coalesce(had, this_part);
            // Writes of parts that now cover the slot exactly are one whole Write, as a whole template use is.
            if (parted && !had.parts && pd.uses[at].access == gpu::Access::Write) pd.whole[at] = 1;
            if (had.rows != this_part.rows) {
              had.row0 = had.row1 = had.rows = 0;  // by rows and whole: whole
            } else if (had.rows) {
              had.row0 = std::min(had.row0, this_part.row0);
              had.row1 = std::max(had.row1, this_part.row1);
            }
          }
          at_uses.push_back(at);
        }
        follow(ut.stages & kFollows);
        (ui < pt.uses.size() ? pd.site.uses : pd.site.late).push_back(std::move(at_uses));
      }
      for (const PassTemplate::Through& t : pt.through) {
        std::vector<std::uint32_t>& at_uses = pd.site.through.emplace_back();
        if ((t.by < pt.uses.size() ? pd.site.uses[t.by] : pd.site.through[t.by - pt.uses.size()]).empty()) continue;  // no such holder this frame
        const UseTemplate ut{t.slot, gpu::Access::Read, t.stages};
        const UsePart part = rows ? rows(ut) : UsePart{};
        for (const auto& [slot, whole] : resolve(a, w, ut, rep, count, &holders)) at_uses.push_back(read_too(slot, t.stages, part));
        if (!a.error.empty()) return;
        follow(t.stages);
      }
      prog.push_back(std::move(pd));
      work_of_pass.push_back(w);
    };
    const auto emit_work = [&](std::uint32_t w) {
      const Work& work = I_.works[w];
      const Fragment& f = *work.fragment;
      const auto count_of = [&](Axis axis) -> std::uint32_t {
        switch (axis) {
          case Axis::None: return 1;
          case Axis::Step: return P.nodes[work.node].shape.steps;
          case Axis::Band: return work.sizes.bands;
          case Axis::Tile: return work.sizes.tiles;
        }
        return 1;
      };
      const Region whole{0, 0, work.width, work.height};
      // A pass on an axis of its own: its chunks, none for an extent of 0 (zero_chunks decides whether it may have none);
      // a combine is handed the count of the chunks it combines.
      const auto chunks_of = [&](std::size_t t) -> std::uint64_t {
        return work.cuts[t].axis == PassCut::Axis::Own ? work.cuts[t].chunks() : 1;
      };
      if (std::string e = zero_chunks(w, chunks_of, count_of); !e.empty()) {
        a.error = std::move(e);
        a.refusal = Refusal{Refusal::Kind::Defect, work.node};
        return;
      }
      std::vector<std::optional<Chunk>> combines(f.passes.size());
      for (std::size_t t = 0; t < f.passes.size(); ++t) {
        if (!f.passes[t].cut || !f.passes[t].cut->combine) continue;
        const std::uint32_t c = *f.passes[t].cut->combine;
        if (work.cuts[t].absent && !work.cuts[c].absent) {
          a.error = who(work.node) + ", implementation '" + work.implementation + "': pass " + std::to_string(t) + " '" +
                    f.passes[t].name + "' writes only slots absent this frame, and its combine, template " +
                    std::to_string(c) + " '" + f.passes[c].name + "', is emitted, with no chunk to combine (Sizes::absent)";
          a.refusal = Refusal{Refusal::Kind::Defect, work.node};
          return;
        }
        combines[c] = Chunk{0, work.cuts[t].extent, 0, std::uint32_t(chunks_of(t))};
      }
      // Complementary sets: per set and repetition, whether a chunk of a member was emitted (its slots written).
      std::vector<std::optional<std::size_t>> set_of(f.passes.size());
      for (std::size_t k = 0; k < f.complements.size(); ++k)
        for (std::uint32_t m : f.complements[k].members)
          if (m < set_of.size()) set_of[m] = k;
      std::vector<std::vector<std::uint8_t>> set_written(f.complements.size());
      std::vector<std::size_t> passes;  // without those not emitted, which end no run of one axis (Axis)
      for (std::size_t t = 0; t < f.passes.size(); ++t)
        if (!work.cuts[t].absent) passes.push_back(t);
      for (std::size_t i = 0; i < passes.size();) {
        const Axis axis = f.passes[passes[i]].repeat;
        std::size_t j = i;
        while (j < passes.size() && f.passes[passes[j]].repeat == axis) ++j;
        const std::uint32_t count = count_of(axis);
        for (auto& x : set_written) x.resize(std::max(x.size(), std::size_t(count)), 0);
        for (std::uint32_t rep = 0; rep < count; ++rep)
          for (std::size_t x = i; x < j; ++x) {
            const std::size_t t = passes[x];
            const std::uint64_t n = chunks_of(t);
            if (t < work.cuts.size() && work.cuts[t].axis == PassCut::Axis::Own) {
              const PassCut& c = work.cuts[t];
              const std::optional<std::size_t> set = set_of[t];
              const std::vector<SlotRef>* kept = set && set_written[*set][rep] ? &f.complements[*set].slots : nullptr;
              for (std::uint64_t k = 0; k < n; ++k) {
                emit(w, t, rep, count, whole, -1, 0, nullptr, c.chunk(k), k > 0, kept);
                if (!a.error.empty()) return;  // refused: walk no further repetition or chunk
              }
              if (set && n) set_written[*set][rep] = 1;
            } else {
              emit(w, t, rep, count, whole, -1, 0, nullptr, combines[t].value_or(Chunk{}));
              if (!a.error.empty()) return;
            }
          }
        i = j;
      }
    };
    // A run (L8): band by band, each stage on the band's rows less its lag, clipped at the raster; the last band carries
    // each stage to the raster's end. A stage's main product, and its ids, are written by rows; a stage reads by rows
    // what an earlier stage wrote, within its rows grown by its reach; its own slots by its rows (a Stream slot whole).
    const auto emit_run = [&](std::size_t r) {
      const RunSite& x = u.runs[r];
      const std::size_t from = prog.size();
      const std::uint32_t H = x.height;
      std::set<std::uint32_t> by_rows;  // nodes whose products an earlier stage writes by rows
      for (std::uint32_t band = 0; band < x.bands; ++band) {
        const bool last = band + 1 == x.bands;
        const std::int64_t a0 = std::int64_t(band) * x.band_rows, b0 = std::int64_t(band + 1) * x.band_rows;
        by_rows.clear();
        for (std::size_t k = 0; k < x.works.size(); ++k) {
          const std::uint32_t w = x.works[k];
          const Work& work = I_.works[w];
          const std::int64_t y0 = std::clamp<std::int64_t>(a0 - x.lags[k], 0, H);
          const std::int64_t y1 = last ? H : std::clamp<std::int64_t>(b0 - x.lags[k], 0, H);
          // A rectangle taller than the stage's time rule (the last band's, which carries the lag) is cut again.
          const std::int64_t most = k < x.cut_rows.size() && x.cut_rows[k] ? x.cut_rows[k] : H;
          for (std::int64_t c0 = y0; c0 < y1; c0 += most) {
            const std::uint32_t r0 = std::uint32_t(c0), r1 = std::uint32_t(std::min(y1, c0 + most)), reach = x.reaches[k];
            const auto rows = [&](const UseTemplate& ut) -> UsePart {
              UsePart p;
              switch (ut.slot.space) {
                case SlotRef::Space::Output: p.row0 = r0, p.row1 = r1, p.rows = H; break;
                case SlotRef::Space::Own: {
                  const SlotTemplate& st = work.fragment->slots[ut.slot.index];
                  if (!(st.kind == gpu::SlotKind::Bytes && st.memory == gpu::Memory::Stream)) p.row0 = r0, p.row1 = r1, p.rows = H;
                  break;
                }
                case SlotRef::Space::Input: {
                  const auto& port = P.nodes[work.links[ut.slot.link]].wiring[ut.slot.index];
                  const std::uint32_t e = ut.slot.element == SlotRef::kStep ? 0 : std::uint32_t(ut.slot.element);
                  const std::optional<std::uint32_t> from = e < port.size() ? producer(port[e]) : std::nullopt;
                  if (from && by_rows.count(*from)) {
                    p.row0 = r0 > reach ? r0 - reach : 0;
                    p.row1 = std::uint32_t(std::min<std::uint64_t>(std::uint64_t(r1) + reach, H));
                    p.rows = H;
                  }
                  break;
                }
              }
              return p;
            };
            const Region region{0, r0, x.width, r1 - r0};
            for (std::size_t t = 0; t < work.fragment->passes.size(); ++t) {
              emit(w, t, 0, 1, region, std::int32_t(r), band, rows);
              if (!a.error.empty()) return;  // refused: walk no further band or rectangle
            }
          }
          by_rows.insert(work.links.begin(), work.links.end());  // a fused stage's links' ids too
        }
      }
      // A recycled group's reader in a run of one, a step at a time: each template's bands before the next template's.
      // A single regional work reads its own rows only (its inputs whole), so any order of its rectangles that keeps
      // each template's after the earlier templates' of the same rows is a valid one; this one keeps L4's recycling
      // rule from meeting the band order (step 0's last band would otherwise follow step 1's first).
      if (x.works.size() == 1 && rc.transposed.count(x.works.front()))
        std::stable_sort(prog.begin() + std::ptrdiff_t(from), prog.end(),
                         [](const Pending& p, const Pending& q) { return p.site.tmpl < q.site.tmpl; });
    };
    std::optional<std::vector<std::int64_t>> order_of_works;
    while (!u.runs.empty() && !(order_of_works = blocks(u))) u.runs.pop_back();  // a run that cannot be one block lowers whole
    // Then each regional work left outside a run that the time rule cuts is a run of one node: a block of one work,
    // which keeps the order a valid one.
    const std::size_t taken = u.runs.size();
    if (std::string e = take_alone(u); !e.empty()) return e;
    if (u.runs.size() != taken && !(order_of_works = blocks(u)))
      return refuse(Refusal::Kind::Defect, Refusal::kUnknown, "the runs of one node could not be ordered");
    if (std::string e = recycle_groups(u, rc); !e.empty()) return e;
    if (order_of_works) {
      for (std::int64_t item : *order_of_works) {
        if (item < 0) emit_run(std::size_t(-item - 1));
        else emit_work(std::uint32_t(item));
        if (!a.error.empty()) return assembly_error(a);
      }
    } else {
      for (std::uint32_t w : u.works) {
        emit_work(w);
        if (!a.error.empty()) return assembly_error(a);
      }
    }
    // A product carried into the unit passes through whole when it is a root or a piece of it is slotted here: the unit
    // keeps every piece, so a later retry finds it carried (carry is per product, carried_in). A reader of some of its
    // pieces alone (a fold that reads no depth) would otherwise leave the rest unkept, and the product made again on
    // the next retry. One that nothing here references is not extended.
    if (carry_)
      for (std::uint32_t q = 0; q < P.products.size(); ++q) {
        if (elided_[q] || !carried_in(unit_id, q)) continue;
        const auto n = bound_pieces(a, q).size();
        bool here = P.products[q].root;
        for (std::uint32_t k = 0; k < n && !here; ++k) here = a.product.count({q, k, false}) != 0;
        if (here)
          for (std::uint32_t k = 0; k < n; ++k) slot_product(a, q, k);
      }
    if (!a.error.empty()) return assembly_error(a);

    // Recycling, on the emitted passes (recycle_groups decided the rest): each product of a group begins with a whole
    // Write by its own work, and is used otherwise only by the group's reader, which only reads it; its slots are
    // frame-local scratch. `member`: per slot of a product of a group still recycled, (group, its place in the group).
    std::map<std::uint32_t, std::pair<std::size_t, std::size_t>> member;
    {
      const auto product_name = [&](std::uint32_t q) {
        return "product " + std::to_string(q) + " of " + who(P.products[q].node) + ": ";
      };
      std::map<std::uint32_t, std::pair<std::size_t, std::size_t>> all;
      for (std::size_t gi = 0; gi < rc.groups.size(); ++gi) {
        Recycle::Group& gr = rc.groups[gi];
        if (!gr.declined.empty()) continue;
        // Every position of the group holds its product here, each component of its layout in a slot: a position with
        // none would leave L4's rule nothing to wait on (first) or be counted recycled with no storage (last).
        for (std::size_t k = 0; k < gr.products.size(); ++k) {
          const std::uint32_t q = gr.products[k];
          std::vector<std::uint8_t> has(layout_[q].size(), 0);
          for (const auto& [key, slot] : a.product)
            if (std::get<0>(key) == q && !std::get<2>(key) && std::get<1>(key) < has.size()) has[std::get<1>(key)] = 1;
          std::string missing;
          for (std::size_t c = 0; c < has.size(); ++c)
            if (!has[c]) missing += (missing.empty() ? "" : ", ") + std::to_string(layout_[q][c].component);
          if (has.empty() || !missing.empty())
            gr.declined.push_back(product_name(q) + "no pass here writes or reads its component(s) " +
                                  (missing.empty() ? std::string("(none laid out)") : missing));
        }
        if (!gr.declined.empty()) continue;
        for (std::size_t k = 0; k < gr.products.size(); ++k)
          for (const auto& [key, slot] : a.product) {
            if (std::get<0>(key) != gr.products[k]) continue;
            const gpu::SlotDecl& d = a.slots[slot];
            if (std::get<2>(key)) {
              gr.declined.push_back(product_name(gr.products[k]) + "a shadow production reads it");
            } else if (d.own != gpu::Ownership::FrameLocal || d.carried ||
                       (d.kind == gpu::SlotKind::Bytes && d.memory != gpu::Memory::Scratch) ||
                       (d.texture.usage & gpu::kTexTransient)) {
              gr.declined.push_back(product_name(gr.products[k]) + "its component " +
                                    std::to_string(a.sites[slot].component) + " is not frame-local scratch");
            } else {
              all[slot] = {gi, k};
            }
          }
      }
      // Every product of a group is laid out as its first one, component by component (reuse_descriptor): reuse shares
      // storage only between slots that agree in it, so a group whose products differ could not be recycled.
      {
        std::map<std::pair<std::size_t, std::uint32_t>, std::pair<std::size_t, std::uint32_t>> first;  // (group, component) -> (place, slot)
        for (const auto& [slot, place] : all) {
          const auto key = std::pair{place.first, a.sites[slot].component};
          const auto it = first.find(key);
          if (it == first.end() || place.second < it->second.first) first[key] = {place.second, slot};
        }
        std::set<std::pair<std::size_t, std::size_t>> unlike;  // (group, product): one reason each
        for (const auto& [slot, place] : all) {
          const auto& [k0, s0] = first.at({place.first, a.sites[slot].component});
          if (reuse_descriptor(a.slots[slot]) == reuse_descriptor(a.slots[s0]) || !unlike.insert(place).second) continue;
          Recycle::Group& gr = rc.groups[place.first];
          gr.declined.push_back(product_name(gr.products[place.second]) + "its component " +
                                std::to_string(a.sites[slot].component) + " is laid out unlike product " +
                                std::to_string(gr.products[k0]) + "'s, so reuse would not share their storage");
        }
      }
      std::set<std::uint32_t> seen;
      std::set<std::pair<std::size_t, std::size_t>> named;  // (group, product): one reason each
      for (std::size_t i = 0; i < prog.size(); ++i) {
        const Pending& pd = prog[i];
        for (std::size_t j = 0; j < pd.uses.size(); ++j) {
          const auto m = all.find(pd.uses[j].slot);
          if (m == all.end() || named.count(m->second)) continue;
          Recycle::Group& gr = rc.groups[m->second.first];
          const std::size_t k = m->second.second;
          const std::size_t had = gr.declined.size();
          const std::string what = product_name(gr.products[k]) + "its component " +
                                   std::to_string(a.sites[pd.uses[j].slot].component) + ", ";
          const std::uint32_t wo = work_of_pass[i];
          const gpu::Access acc = pd.uses[j].access;
          if (copy_isolated(cls_, pd.uses[j])) {
            gr.declined.push_back(what + "read by a copy, by " + pd.label + ", on vulkan_core, where reuse keeps a copy's "
                                  "source to itself (#343)");
          } else if (wo == gr.producers[k]) {
            if (!seen.insert(pd.uses[j].slot).second) continue;
            const UsePart& part = pd.parts[j];
            if (acc != gpu::Access::Write || part.parts || part.rows || !pd.whole[j]) {
              gr.declined.push_back(what + "its first use, by " + pd.label + ", is not a whole Write");
            } else if (pd.site.chunk.count > 1 && I_.works[wo].fragment->passes[pd.site.tmpl].cut) {
              // A Write the time rule cut: whole when its chunks cover the axis exactly (exact_cover, as reuse's
              // cut-Write arm proves it) and every later chunk's use of the slot is that Write's, kept by the cut.
              std::vector<const Chunk*> chunks;
              bool promoted = true;
              for (std::size_t x = 0; x < prog.size(); ++x) {
                const PassSite& o = prog[x].site;
                if (work_of_pass[x] != wo || o.tmpl != pd.site.tmpl || o.repetition != pd.site.repetition || o.chunk.count < 2)
                  continue;
                chunks.push_back(&o.chunk);
                if (x != i)
                  for (std::size_t y = 0; y < prog[x].uses.size(); ++y)
                    if (prog[x].uses[y].slot == pd.uses[j].slot) promoted = promoted && prog[x].promoted[y];
              }
              const Work& work = I_.works[wo];
              if (pd.site.tmpl >= work.cuts.size() || !exact_cover(chunks, work.cuts[pd.site.tmpl].extent) || !promoted)
                gr.declined.push_back(what + "its first Write, by " + pd.label +
                                      ", is cut by the time rule into chunks that do not make one whole Write");
            }
          } else if (wo != gr.reader) {
            gr.declined.push_back(what + "pass " + pd.label + " of another work uses it");
          } else if (writes(acc)) {
            gr.declined.push_back(what + "its reader writes it, by " + pd.label);
          }
          if (gr.declined.size() != had) named.insert(m->second);
        }
      }
      // Each slot begins with its own work's first Write (checked above when found): one its work never writes declines.
      for (const auto& [slot, place] : all)
        if (!seen.count(slot) && !named.count(place)) {
          Recycle::Group& gr = rc.groups[place.first];
          gr.declined.push_back(product_name(gr.products[place.second]) + "its component " +
                                std::to_string(a.sites[slot].component) + " is never written by its own work");
          named.insert(place);
        }
      for (const auto& [slot, place] : all)
        if (rc.groups[place.first].declined.empty()) member[slot] = place;
    }

    // L4's order.
    const std::size_t n = prog.size();
    std::vector<std::size_t> order;
    std::map<std::uint32_t, std::uint32_t> abreast;  // a work ordered abreast of others (Fragment::abreast) -> the first of them
    if (timed_) {
      for (std::size_t i = 0; i < n; ++i) order.push_back(i);
    } else {
      std::vector<std::vector<std::size_t>> succ(n);
      std::vector<std::uint32_t> indeg(n, 0);
      std::vector<std::int64_t> last_write(a.slots.size(), -1);
      std::vector<std::vector<std::size_t>> readers(a.slots.size());
      std::vector<std::uint8_t> late(n, 0);
      // Hoisting every unjudged producer above the first verdict can keep a whole shutter's worth of
      // transient streams alive. Trade that retry advantage for shorter lifetimes above roughly one
      // abreast row's worth of storage. Published, carried and root products cannot give the space back.
      constexpr std::uint64_t kLargeProduct = 64ull << 20;
      std::vector<std::uint8_t> large_slot(a.slots.size());
      std::vector<std::size_t> starts_large;
      std::map<std::uint32_t, std::set<std::uint32_t>> large;  // abreast work -> large slots it uses
      const auto large_product = [&](std::uint32_t s) {
        const auto& d = a.slots[s];
        const auto& site = a.sites[s];
        return site.role == SlotSite::Role::Product && d.own == gpu::Ownership::FrameLocal && !d.carried &&
               (site.shadow || !P.products[site.index].root) && d.memory == gpu::Memory::Scratch &&
               d.kind != gpu::SlotKind::Structure &&
               (d.kind == gpu::SlotKind::Texture ? gpu::textureBytes(d.texture) : d.bytes) >= kLargeProduct;
      };
      for (std::size_t j = 0; j < n; ++j) {
        late[j] = is_judged(I_.works[work_of_pass[j]]);
        std::set<std::size_t> preds;
        for (const gpu::UseDecl& use : prog[j].uses) {
          if (last_write[use.slot] >= 0) preds.insert(std::size_t(last_write[use.slot]));
          if (writes(use.access))
            for (std::size_t r : readers[use.slot]) preds.insert(r);
        }
        preds.erase(j);
        for (std::size_t p : preds) {
          succ[p].push_back(j);
          ++indeg[j];
          late[j] |= late[p];
        }
        for (const gpu::UseDecl& use : prog[j].uses) {
          const auto s = use.slot;
          if (!late[j] && last_write[s] < 0 && writes(use.access) && large_product(s)) {
            large_slot[s] = 1;
            if (starts_large.empty() || starts_large.back() != j) starts_large.push_back(j);
          }
          if (writes(use.access)) {
            last_write[s] = std::int64_t(j);
            readers[s].clear();
          } else {
            readers[s].push_back(j);
          }
          if (large_slot[s] && I_.works[work_of_pass[j]].fragment->abreast) large[work_of_pass[j]].insert(s);
        }
      }
      // Give the opening writes the same precedence as the judged passes, not lower: otherwise
      // independent pictures that a reader also needs would all be made ahead of the first write.
      // Within that class program order lets the reader and its dependants run (the device packs by
      // barrier step, not by pass). There is no new edge: a reader may need several products at once.
      if (starts_large.size() > 1) {
        for (std::size_t i : starts_large) late[i] = 1;
      } else {
        large.clear();
      }
      abreast = set_abreast(u, a, work_of_pass, large, succ, indeg);
      // A pass's place in program order, where works abreast stand at the first one's: the first pass of each, then the
      // second of each.
      std::vector<std::size_t> place_of(n), pass_at(n);
      {
        std::map<std::uint32_t, std::size_t> begin;
        for (std::size_t i = n; i-- > 0;)
          if (const auto it = abreast.find(work_of_pass[i]); it != abreast.end()) begin[it->second] = i;
        const auto key = [&](std::size_t i) {
          const auto it = abreast.find(work_of_pass[i]);
          return it == abreast.end() ? std::tuple(i, 0u, i) : std::tuple(begin.at(it->second), prog[i].site.tmpl, i);
        };
        for (std::size_t i = 0; i < n; ++i) pass_at[i] = i;
        if (!abreast.empty()) std::ranges::sort(pass_at, {}, key);
        for (std::size_t k = 0; k < n; ++k) place_of[pass_at[k]] = k;
      }
      // Within each precedence class, consume a ready step before starting
      // more producers. The accumulator's ReadWrite edges serialize the sum.
      const bool steps = P.context.tuning_value("stream_steps");
      // A recycled draw may be gated on a fold at the end of program order. Let that reader
      // release the gate before opening tables for all the draws waiting behind it.
      const bool drain = starts_large.size() > 1 && !member.empty();
      if (steps || drain) {
        for (std::size_t i = 0; i < n; ++i) {
          const Work& work = I_.works[work_of_pass[i]];
          const auto& pt = work.fragment->passes[prog[i].site.tmpl];
          // Never open a judged fold ahead of a later step's judged producer:
          // the producer's boundary could split the fold's readback.
          const bool fold = steps && !is_judged(work) && pt.repeat == Axis::Step &&
                            std::any_of(pt.uses.begin(), pt.uses.end(), [](const UseTemplate& v) { return v.accumulate; });
          const bool release = drain && std::ranges::any_of(prog[i].uses, [&](const gpu::UseDecl& use) {
            const auto m = member.find(use.slot);
            return m != member.end() && rc.groups[m->second.first].reader == work_of_pass[i];
          });
          late[i] = 2 * late[i] + !(fold || release);
        }
      }
      const auto encoder = [&](std::size_t i) -> int { return int(encoder_kind(prog[i].decl)); };
      const bool apple = cls_ == gpu::DeviceClass::AppleTile;
      // A judged work, once started, finishes writing its judged readbacks before another judged work's pass is taken,
      // so that each judged point's readbacks are written inside its own segment (L5.readback): the encoder preference
      // and program order may interleave two works, never two judged points. Works abreast are one here, and one segment.
      std::vector<std::int64_t> judged_work(n, -1);
      std::vector<std::uint8_t> writes_readback(n, 0);
      std::map<std::uint32_t, std::uint32_t> readback_writes;  // judged work -> its passes that write a readback
      {
        std::set<std::uint32_t> readbacks;
        for (const auto& [key, slot] : a.own) {
          const Fragment& f = *I_.works[key.first].fragment;
          for (const JudgedPoint& j : f.judged)
            if (std::find(j.readbacks.begin(), j.readbacks.end(), key.second) != j.readbacks.end()) readbacks.insert(slot);
        }
        for (std::size_t i = 0; i < n; ++i) {
          std::uint32_t w = work_of_pass[i];
          if (!is_judged(I_.works[w])) continue;
          if (const auto it = abreast.find(w); it != abreast.end()) w = it->second;
          judged_work[i] = w;
          for (const gpu::UseDecl& use : prog[i].uses)
            if (writes(use.access) && readbacks.count(use.slot)) writes_readback[i] = 1;
          if (writes_readback[i]) ++readback_writes[w];
        }
      }
      // Recycling's last condition, on the order's dependencies: a group's batches. L4's rule takes a product's work only
      // once every use of the batch before its own has been, so a use that waits, through any chain of the dependencies,
      // on the work of a later product of its group (a pass that reads several, say) puts the two, and every product
      // between them, in one batch. Between batches no use waits on later work, so the rule never stalls the sort over
      // one group; over two it may (below). A group that is one batch of several products would share no storage and
      // keep nothing for a retry, so it declines here by name, unless its reader's grant is worth that: a rectangle
      // smaller than the whole of at least one of them (states_part).
      {
        std::map<std::size_t, std::vector<std::vector<std::size_t>>> uses_of;  // group -> per product: its passes
        for (std::size_t i = 0; i < n; ++i)
          for (const gpu::UseDecl& use : prog[i].uses)
            if (auto m = member.find(use.slot); m != member.end()) {
              auto& per = uses_of[m->second.first];
              per.resize(rc.groups[m->second.first].products.size());
              auto& mine = per[m->second.second];
              if (mine.empty() || mine.back() != i) mine.push_back(i);
            }
        std::set<std::size_t> broken;
        for (auto& [gi, per] : uses_of) {
          Recycle::Group& gr = rc.groups[gi];
          const std::size_t count = gr.products.size();
          std::vector<std::int64_t> from(n, -1);  // per pass: the last product of the group whose work it waits on
          std::vector<std::size_t> stack;
          std::vector<std::size_t> reach(count);     // per product: the last one whose work a use of it waits on
          std::vector<std::size_t> waits(count, n);  // per product: the first use of it that waits on a later one's
          for (std::size_t k = 0; k < count; ++k) reach[k] = k;
          for (std::size_t k = count; k-- > 1;) {
            for (std::size_t i = 0; i < n; ++i)
              if (work_of_pass[i] == gr.producers[k] && from[i] < 0) from[i] = std::int64_t(k), stack.push_back(i);
            while (!stack.empty()) {
              const std::size_t x = stack.back();
              stack.pop_back();
              for (std::size_t y : succ[x])
                if (from[y] < 0) from[y] = from[x], stack.push_back(y);
            }
            for (std::size_t i : per[k - 1]) {
              if (from[i] < 0) continue;
              if (waits[k - 1] == n) waits[k - 1] = i;
              reach[k - 1] = std::max(reach[k - 1], std::size_t(from[i]));
            }
          }
          gr.batch.assign(count, 0);
          for (std::size_t k = 1, end = reach[0]; k < count; ++k) {
            gr.batch[k] = gr.batch[k - 1] + (k > end);
            end = std::max(end, reach[k]);
          }
          const std::uint32_t most = gr.held();
          if (most < 2) continue;
          const auto waiting = [&](std::size_t k) {
            const std::uint32_t q = gr.products[k], later = gr.products[std::size_t(from[waits[k]])];
            return "product " + std::to_string(q) + " of " + who(P.products[q].node) + ": its use by " +
                   prog[waits[k]].label + " waits on the work of product " + std::to_string(later) + " of " +
                   who(P.products[later].node);
          };
          if (most == count && !states_part(gr)) {
            std::size_t k = count - 1;  // the last product with such a use
            while (waits[k] == n) --k;
            gr.declined.push_back(waiting(k) + ", later in its group, so no order takes every use of it before that work");
            broken.insert(gi);
            continue;
          }
          for (std::size_t k = 0; k < count && gr.joined.empty(); ++k)
            if (waits[k] != n && std::uint32_t(std::count(gr.batch.begin(), gr.batch.end(), gr.batch[k])) == most)
              gr.joined = waiting(k);
        }
        std::erase_if(member, [&](const auto& m) { return broken.count(m.second.first) != 0; });
      }
      const std::vector<std::uint32_t> indeg0 = indeg;
      // The order, or false where the recycling rule stalls it. L4's recycling rule (Recycling), of the groups `member`
      // holds now: a pass of a recycled product's work is taken only once every use of the batch before its own has been
      // (`gate`, that batch; `touches`, per pass the batches it uses).
      const auto take = [&] {
        order.clear();
        indeg = indeg0;
        std::vector<std::int64_t> gate(n, -1);
        std::vector<std::vector<std::uint32_t>> touches(n);
        std::map<std::pair<std::size_t, std::uint32_t>, std::uint32_t> place;  // (group, batch)
        std::map<std::uint32_t, std::uint32_t> gate_of;                        // a recycled product's work -> its gate
        const auto batch_of = [&](const std::pair<std::size_t, std::size_t>& at) {
          return std::pair{at.first, rc.groups[at.first].batch[at.second]};
        };
        for (const auto& [slot, at] : member) place.emplace(batch_of(at), std::uint32_t(place.size()));
        for (const auto& [slot, at] : member)
          if (const auto [group, batch] = batch_of(at); batch > 0)
            gate_of[rc.groups[group].producers[at.second]] = place.at({group, batch - 1});
        std::vector<std::uint32_t> pending(place.size());  // per batch (by `place`): its passes not taken yet
        for (std::size_t i = 0; i < n; ++i) {
          for (const gpu::UseDecl& use : prog[i].uses)
            if (auto m = member.find(use.slot); m != member.end()) {
              const std::uint32_t t = place.at(batch_of(m->second));
              if (std::find(touches[i].begin(), touches[i].end(), t) == touches[i].end()) touches[i].push_back(t), ++pending[t];
            }
          if (const auto it = gate_of.find(work_of_pass[i]); it != gate_of.end()) gate[i] = it->second;
        }
        // Each attempt counts the judged works' readback writes afresh: an attempt after a stall starts
        // from the whole count, not from what the first left.
        std::map<std::uint32_t, std::uint32_t> writes_left = readback_writes;
        std::int64_t open = -1;
        const auto allowed = [&](std::size_t i) { return gate[i] < 0 || !pending[std::size_t(gate[i])]; };
        const auto eligible = [&](std::size_t i) {
          return allowed(i) && (open < 0 || judged_work[i] < 0 || judged_work[i] == open);
        };
        std::set<std::pair<std::uint8_t, std::size_t>> ready[2];  // by precedence, then place
        const auto head = [&](int k) -> std::optional<std::pair<std::uint8_t, std::size_t>> {
          for (const auto& x : ready[k])
            if (eligible(pass_at[x.second])) return x;
          return std::nullopt;
        };
        const auto first = [&](int k) -> std::optional<std::pair<std::uint8_t, std::size_t>> {
          for (const auto& x : ready[k])
            if (allowed(pass_at[x.second])) return x;
          return std::nullopt;
        };
        for (std::size_t i = 0; i < n; ++i)
          if (!indeg[i]) ready[apple ? encoder(i) : 0].insert({late[i], place_of[i]});
        int last_enc = -1;
        while (order.size() < n) {
          std::optional<std::pair<std::uint8_t, std::size_t>> h0 = head(0), h1 = apple ? head(1) : std::nullopt;
          if (!h0 && !h1) {  // nothing eligible: take the first ready the recycling rule allows (no judged work can wait
                             // on another here)
            h0 = first(0);
            h1 = apple ? first(1) : std::nullopt;
            if (!h0 && !h1) return false;  // the recycling rule cannot be kept
          }
          int pick = 0;
          if (h0 && h1) {
            if (h0->first != h1->first) pick = h0->first < h1->first ? 0 : 1;
            else if (last_enc >= 0) pick = last_enc;
            else pick = h0->second < h1->second ? 0 : 1;
          } else {
            pick = h0 ? 0 : 1;
          }
          const auto chosen = pick == 0 ? *h0 : *h1;
          const std::size_t i = pass_at[chosen.second];
          ready[pick].erase(chosen);
          order.push_back(i);
          last_enc = apple ? encoder(i) : 0;
          if (judged_work[i] >= 0) {
            const std::uint32_t w = std::uint32_t(judged_work[i]);
            if (open < 0 && writes_left[w]) open = w;
            if (writes_readback[i] && --writes_left[w] == 0 && open == std::int64_t(w)) open = -1;
          }
          for (std::uint32_t t : touches[i]) --pending[t];
          for (std::size_t s : succ[i])
            if (!--indeg[s]) ready[apple ? encoder(s) : 0].insert({late[s], place_of[s]});
        }
        return true;
      };
      // No order may keep the rule for every group: two groups whose batches wait on each other. The groups that hold
      // several products at a time decline first, by name, so none takes the recycling of one that goes one at a time;
      // then every one the rule gates. A group that is one batch gates nothing, and stays. So the third attempt has no
      // gate, and it cannot stall: the dependencies make no circle (those of `prog` are on passes earlier in it, and
      // set_abreast), so while any pass is left one of them is ready.
      for (std::uint32_t most = 2; !take(); --most) {
        if (!most) return refuse(Refusal::Kind::Defect, Refusal::kUnknown, "the unit's passes wait on one another in a circle");
        std::set<std::size_t> held;
        for (const auto& [slot, at] : member)
          if (const Recycle::Group& gr = rc.groups[at.first]; gr.batch.back() > 0 && gr.held() >= most) held.insert(at.first);
        for (std::size_t gi : held)
          rc.groups[gi].declined.push_back("no order of the unit takes every use of a view before the next view's work");
        std::erase_if(member, [&](const auto& m) { return held.count(m.second.first) != 0; });
      }
    }

    // The final sequence: timestamps around each node's passes (timed), hand-offs after a surface's last write. On
    // Metal a timestamp ends an encoder (gpu.h, Synchronisation), so a timed sequence opens a new one around each
    // node's passes whatever the order above preferred: timed runs are for attribution, not for the untimed count.
    // A run's passes are timed together: its stages' bands interleave. With time_each_dispatch (test-only), each
    // dispatch (every pass but a Copy or a Fill) is bracketed on its own instead, so one interval is one estimate. With
    // time_each_pass (test-only), each pass template's dispatches within a node are bracketed together, nothing
    // inside, in the order above: refused where they are not consecutive in it, since bracketing them would reorder
    // production. With empty_bracket (test-only), the controls precede every pass of work.
    std::vector<Pending> seq;
    const bool each = ctx_.time_each_dispatch;
    const bool per_pass = ctx_.time_each_pass && !each;
    const auto together = [&](std::size_t x, std::size_t y) {
      const std::int32_t rx = prog[x].site.run, ry = prog[y].site.run;
      return rx >= 0 || ry >= 0 ? rx == ry : work_of_pass[x] == work_of_pass[y];
    };
    const auto dispatch_pass = [&](std::size_t i) {
      return prog[i].decl.kind != gpu::PassKind::Copy && prog[i].decl.kind != gpu::PassKind::Fill;
    };
    const auto bracketed_work = [&](std::uint32_t w) { return !ctx_.bracket_only || ctx_.bracket_only(I_.works[w]); };
    const auto same_template = [&](std::size_t x, std::size_t y) {
      return dispatch_pass(x) && dispatch_pass(y) && work_of_pass[x] == work_of_pass[y] && prog[x].site.tmpl == prog[y].site.tmpl;
    };
    if (per_pass) {
      std::map<std::pair<std::uint32_t, std::uint32_t>, std::size_t> last_at;  // (work, template) -> its last position
      for (std::size_t k = 0; k < order.size(); ++k) {
        const std::size_t i = order[k];
        if (!dispatch_pass(i) || !bracketed_work(work_of_pass[i])) continue;
        const std::pair<std::uint32_t, std::uint32_t> key{work_of_pass[i], prog[i].site.tmpl};
        const auto it = last_at.find(key);
        if (it != last_at.end() && it->second + 1 != k) {
          const Work& work = I_.works[key.first];
          return refuse(Refusal::Kind::Defect, work.node,
                        who(work.node) + ", implementation '" + work.implementation + "': time_each_pass: pass template " +
                            std::to_string(key.second) + " '" + work.fragment->passes[key.second].name +
                            "' has dispatches that are not consecutive in the unit's order ('" + prog[order[it->second + 1]].label +
                            "' lies between '" + prog[order[it->second]].label + "' and '" + prog[i].label +
                            "'), so one bracket around them would reorder production; none is placed");
        }
        last_at[key] = k;
      }
    }
    const auto stamp_for = [&](std::uint32_t work, const char* label) {
      Pending t;
      t.decl.kind = gpu::PassKind::Timestamp;
      t.site.kind = PassSite::Kind::Timestamp;
      t.site.work = work;
      t.label = label;
      seq.push_back(std::move(t));
    };
    if (ctx_.empty_bracket) {
      const std::uint32_t w0 = order.empty() ? 0 : work_of_pass[order[0]];
      if (ctx_.handover_bracket) {
        stamp_for(w0, "timestamp (hand-over)");
        stamp_for(w0, "timestamp (hand-over)");
      }
      stamp_for(w0, "timestamp (empty)");
      stamp_for(w0, "timestamp (empty)");
    }
    bool group_bracketed = false;  // `timed`: whether the group (a node, or a run) now open is bracketed
    for (std::size_t k = 0; k < order.size(); ++k) {
      const std::size_t i = order[k];
      const bool chosen = bracketed_work(work_of_pass[i]);
      const bool first = k == 0 || !together(order[k - 1], i);
      const bool last = k + 1 == order.size() || !together(order[k + 1], i);
      const auto stamp = [&]() {
        Pending t;
        t.decl.kind = gpu::PassKind::Timestamp;
        t.site.kind = PassSite::Kind::Timestamp;
        t.site.work = work_of_pass[i];
        t.label = "timestamp";
        seq.push_back(std::move(t));
      };
      if (each) {
        const bool dispatch = chosen && prog[i].decl.kind != gpu::PassKind::Copy && prog[i].decl.kind != gpu::PassKind::Fill;
        if (dispatch) stamp();
        seq.push_back(std::move(prog[i]));
        if (dispatch) stamp();
        continue;
      }
      if (per_pass) {
        const bool dispatch = chosen && dispatch_pass(i);
        const bool opens = dispatch && (k == 0 || !same_template(order[k - 1], i));
        const bool closes = dispatch && (k + 1 == order.size() || !same_template(order[k + 1], i));
        if (opens) stamp();
        seq.push_back(std::move(prog[i]));
        if (closes) stamp();
        continue;
      }
      if (first) group_bracketed = timed_ && chosen;
      if (group_bracketed && first) stamp();
      seq.push_back(std::move(prog[i]));
      if (group_bracketed && last) stamp();
    }
    {
      std::map<gpu::Surface*, std::vector<std::uint32_t>> surfaces;
      for (std::uint32_t s = 0; s < a.slots.size(); ++s)
        if (a.slots[s].own == gpu::Ownership::EncoderSurface) surfaces[a.bindings[s].surface.get()].push_back(s);
      for (const auto& [surface, planes] : surfaces) {
        std::int64_t at = -1;
        for (std::size_t k = 0; k < seq.size(); ++k)
          for (const gpu::UseDecl& use : seq[k].uses)
            if (writes(use.access) && std::find(planes.begin(), planes.end(), use.slot) != planes.end()) at = std::int64_t(k);
        if (at < 0) return refuse(Refusal::Kind::Defect, Refusal::kUnknown, "an encoder surface is bound and nothing writes it");
        // A dispatch's own bracket closes before the hand-off, so its interval holds that dispatch alone.
        const gpu::PassKind writer = seq[std::size_t(at)].decl.kind;
        // Under time_each_dispatch, past its closing stamp; under time_each_pass, past it where the writer is its
        // template's last dispatch. A work bracket_only leaves out has none.
        if ((each || per_pass) && writer != gpu::PassKind::Copy && writer != gpu::PassKind::Fill &&
            bracketed_work(seq[std::size_t(at)].site.work) && std::size_t(at) + 1 < seq.size() &&
            seq[std::size_t(at) + 1].site.kind == PassSite::Kind::Timestamp)
          ++at;
        Pending h;
        h.decl.kind = gpu::PassKind::HandOff;
        h.site.kind = PassSite::Kind::HandOff;
        h.label = "handoff";
        for (std::uint32_t s : planes) {
          h.uses.push_back({s, gpu::Access::Read, 0});
          h.parts.push_back({});
        }
        seq.insert(seq.begin() + at + 1, std::move(h));
      }
    }

    // Segments: after the last write of each judged point's readbacks; in a Producer unit, none after its product's
    // last write; in any unit, none after a Readback root's last write; and in a unit that hosts products, one alone.
    const std::size_t m = seq.size();
    std::vector<std::int64_t> last_write(a.slots.size(), -1);
    for (std::size_t k = 0; k < m; ++k)
      for (const gpu::UseDecl& use : seq[k].uses)
        if (writes(use.access)) last_write[use.slot] = std::int64_t(k);
    std::set<std::size_t> seg_starts;
    std::int64_t product_last = -1;
    if (u.product)
      for (std::uint32_t s = 0; s < a.slots.size(); ++s)
        if (a.slots[s].own == gpu::Ownership::SharedDerived && a.slots[s].produced) product_last = std::max(product_last, last_write[s]);
    // The pass no segment may start after: the earliest of the product's last write (a Producer unit) and each
    // Readback root's last write here, so each lies in the unit's last segment. A Readback root is then never kept
    // (below): its owner holds its bytes in that segment's hook (gpu::Recording::holdReadback, which refuses a kept
    // slot), and a retry, whose cutoff is never after the last segment, writes it again in fresh storage.
    std::optional<std::int64_t> seg_bound;
    if (u.product) seg_bound = product_last;
    std::string seg_bound_what = "the last write of the unit's product";
    for (std::uint32_t s = 0; s < a.slots.size(); ++s)
      if (readback_root(a.slots[s], a.sites[s]) && last_write[s] >= 0 && (!seg_bound || last_write[s] < *seg_bound)) {
        seg_bound = last_write[s];
        seg_bound_what = "the last write of Readback root " + a.labels[s];
      }
    // Every readback a judged point names is written in the unit (L5.readback): a judge handed fewer words than it
    // declared, or a point with no segment, would let an overflow pass unjudged.
    for (std::uint32_t w : u.works) {
      const Work& work = I_.works[w];
      const Fragment& f = *work.fragment;
      for (const JudgedPoint& j : f.judged)
        for (std::uint32_t r : j.readbacks)
          if (auto it = a.own.find({w, r}); is_judged(work, j) && (it == a.own.end() || last_write[it->second] < 0))
            return refuse(Refusal::Kind::Defect, work.node,
                          "L5.readback: " + who(work.node) + ", implementation '" + work.implementation +
                              "': judged point '" + j.name + "' names readback slot " + std::to_string(r) + " ('" +
                              f.slots[r].role + "'), which no pass writes, so its judge would not be handed the words it "
                              "declared");
    }
    // On a tile GPU no list starts inside a run of render passes on the same attachments (design 4.6): consecutive
    // render passes whose attachment slots (colour and depth targets) are the same set, found on this sequence. Each
    // start inside one moves to the run's end: `run_end[k]` is that end for a start at k, else k.
    std::vector<std::size_t> run_end(m + 1);
    for (std::size_t k = 0; k <= m; ++k) run_end[k] = k;
    if (cls_ == gpu::DeviceClass::AppleTile) {
      const auto attachments = [&](std::size_t k) {
        std::set<std::uint32_t> out;
        if (seq[k].decl.kind == gpu::PassKind::Render)
          for (const gpu::UseDecl& use : seq[k].uses)
            if (use.stages & (gpu::kStageColorTarget | gpu::kStageDepthTarget)) out.insert(use.slot);
        return out;
      };
      std::size_t begin = 0;
      std::set<std::uint32_t> run = m ? attachments(0) : std::set<std::uint32_t>{};
      for (std::size_t k = 1; k <= m; ++k) {
        std::set<std::uint32_t> next = k < m ? attachments(k) : std::set<std::uint32_t>{};
        if (k < m && !run.empty() && next == run) continue;
        for (std::size_t i = begin + 1; i < k; ++i) run_end[i] = k;
        begin = k;
        run = std::move(next);
      }
    }
    const auto run_names = [&](std::size_t start) {
      std::size_t b = start;
      while (b > 0 && run_end[b] == run_end[start]) --b;
      std::string out;
      for (std::size_t i = b; i < run_end[start]; ++i) out += (out.empty() ? "" : ", ") + seq[i].label;
      return out;
    };
    // The frame's unit that hosts products is one segment, so one verdict carries every demand of its works. With one per
    // judged point, the first overflow would be rejected with everything after it, whose judges' demands no one then
    // reads: hosted views whose demands rise would take a retry each, and the loop allows few.
    const bool hosts = u.kind == Unit::Kind::Frame && !u.products.empty();
    for (std::uint32_t w : u.works) {
      const Work& work = I_.works[w];
      const Fragment& f = *work.fragment;
      for (const JudgedPoint& j : f.judged) {
        if (!is_judged(work, j)) continue;
        std::int64_t at = -1;
        for (std::uint32_t r : j.readbacks) at = std::max(at, last_write[a.own.at({w, r})]);
        if (const auto it = abreast.find(w); it != abreast.end())  // one segment for all of them
          for (const auto& [other, lead] : abreast)
            if (lead == it->second)
              for (const JudgedPoint& k : I_.works[other].fragment->judged)
                if (is_judged(I_.works[other], k))
                  for (std::uint32_t r : k.readbacks) at = std::max(at, last_write[a.own.at({other, r})]);
        if (hosts || (seg_bound && at >= *seg_bound)) continue;
        std::size_t start = std::size_t(at + 1);
        // A surface goes to its encoder with what wrote it: a hand-off is no work, and alone it would be a submission more.
        const auto past_handoffs = [&](std::size_t k) {
          while (k < m && seq[k].site.kind == PassSite::Kind::HandOff) ++k;
          return k;
        };
        start = past_handoffs(start);
        // Keep a closing stamp with its writer, never take the next opening stamp. A node bracket
        // can end on a report copy, whereas dispatch and pass brackets never cover a copy or fill.
        if (at >= 0 && start < m && seq[start].site.kind == PassSite::Kind::Timestamp &&
            seq[start].site.work == seq[std::size_t(at)].site.work) {
          const auto kind = seq[std::size_t(at)].decl.kind;
          if ((!each && !per_pass) || (kind != gpu::PassKind::Copy && kind != gpu::PassKind::Fill)) ++start;
        }
        start = past_handoffs(start);  // they follow a dispatch's own closing stamp, and are before a node's
        const std::size_t moved = run_end[start], end = past_handoffs(moved);
        // Moved to the run's end when the segment rules permit: no segment after the bound (a producer's product's
        // last write, a Readback root's).
        if (moved != start && seg_bound && std::int64_t(moved) > *seg_bound)
          return refuse(Refusal::Kind::Defect, work.node,
                        who(work.node) + ", implementation '" + work.implementation + "': judged point '" + j.name +
                            "' ends its segment inside a run of render passes on the same attachments (" +
                            run_names(start) +
                            "), where a tile GPU takes no list boundary, and the segment cannot move to the run's end, "
                            "past " + seg_bound_what);
        if (moved != start) ++u.moved_judged;
        seg_starts.insert(end);
      }
    }
    seg_starts.erase(0);
    seg_starts.erase(m);
    std::set<std::size_t> list_starts(seg_starts.begin(), seg_starts.end());
    for (std::uint64_t k = 1; k < lists_; ++k) {
      const std::size_t proposed = std::size_t(k * m / lists_), at = run_end[proposed];
      if (at != proposed) ++u.moved_lists;
      if (at > 0 && at < m) list_starts.insert(at);
    }
    if (ctx_.empty_bracket) {
      list_starts.erase(1);  // keep the opening controls together
      if (ctx_.handover_bracket) list_starts.erase(2), list_starts.erase(3);
    }

    // The graph.
    gpu::PassGraph& g = u.graph;
    g.slots = a.slots;
    u.slots = a.sites;
    u.bindings.slots = a.bindings;
    u.labels.slots = a.labels;
    std::vector<std::uint32_t> seg_of(m, 0);
    {
      std::uint32_t seg = 0;
      for (std::size_t k = 0; k < m; ++k) {
        if (seg_starts.count(k)) ++seg;
        seg_of[k] = seg;
      }
    }
    std::vector<std::uint8_t> promoted;  // per use: Pending::promoted (a hand-off or timestamp's: none)
    std::vector<std::uint8_t> whole;     // per use: Pending::whole
    for (std::size_t k = 0; k < m; ++k) {
      Pending& pd = seq[k];
      pd.promoted.resize(pd.uses.size());
      promoted.insert(promoted.end(), pd.promoted.begin(), pd.promoted.end());
      pd.whole.resize(pd.uses.size());
      whole.insert(whole.end(), pd.whole.begin(), pd.whole.end());
      pd.decl.firstUse = std::uint32_t(g.uses.size());
      pd.decl.useCount = std::uint32_t(pd.uses.size());
      g.uses.insert(g.uses.end(), pd.uses.begin(), pd.uses.end());
      u.parts.insert(u.parts.end(), pd.parts.begin(), pd.parts.end());
      g.passes.push_back(pd.decl);
      u.labels.passes.push_back(pd.label);
      u.passes.push_back(std::move(pd.site));
    }
    if (std::string e = lay_tables(u); !e.empty()) return e;
    u.empty_bracket = ctx_.empty_bracket ? (ctx_.handover_bracket ? 2 : 0) : -1;
    {
      std::size_t start = 0;
      for (std::size_t k = 1; k <= m; ++k)
        if (k == m || list_starts.count(k)) {
          g.lists.push_back({std::uint32_t(start), std::uint32_t(k - start)});
          start = k;
        }
      std::size_t first_list = 0;
      for (std::size_t l = 1; l <= g.lists.size(); ++l)
        if (l == g.lists.size() || seg_starts.count(g.lists[l].firstPass)) {
          g.segments.push_back({std::uint32_t(first_list), std::uint32_t(l - first_list)});
          first_list = l;
        }
    }
    g.pieces = !ctx_.submitted_whole && g.segments.size() > 1;
    const std::int32_t last_seg = g.segments.empty() ? 0 : std::int32_t(g.segments.size() - 1);
    for (std::uint32_t s = 0; s < a.slots.size(); ++s) {
      if (last_write[s] >= 0) u.slots[s].last_segment = std::int32_t(seg_of[std::size_t(last_write[s])]);
      gpu::SlotDecl& d = g.slots[s];
      const SlotSite& site = u.slots[s];
      if (d.own != gpu::Ownership::FrameLocal || site.role != SlotSite::Role::Product || site.shadow) continue;
      if (d.kind == gpu::SlotKind::Bytes && d.memory == gpu::Memory::Stream) continue;
      // A root is kept, but a Readback root, which lies in the last segment (above) and so is kept by nothing: a
      // retry writes it again, and its owner holds the bytes in that segment's hook.
      const bool held = readback_root(d, site);
      if (held && site.last_segment >= 0 && site.last_segment < last_seg)
        return refuse(Refusal::Kind::Defect, site.node,
                      "Readback root " + u.labels.slots[s] + " is last written in segment " +
                          std::to_string(site.last_segment) + ", before the unit's last (" + std::to_string(last_seg) +
                          "), where its hold would be refused as a kept slot's");
      const bool root = P.products[site.index].root && !held;
      // A recycled product's slot is never kept (no root is recycled): its storage serves the group's next product, so
      // what a retry would carry is no longer this one's. The retry draws the group again from its first step.
      // Nor is one that others are reached through, or whose records lie as another's do: a retry may make those anew, and
      // this is made again over them.
      const Form* form = ctx_.registry->form(P.products[site.index].form);
      if (!P.products[site.index].holds.empty() || (form && form->lies_as_inputs)) continue;
      d.kept = d.carried || root || (!ctx_.keep_roots_only && !member.count(s) && site.last_segment >= 0 && site.last_segment < last_seg);
    }
    for (std::uint32_t w : u.works) {
      const Fragment& f = *I_.works[w].fragment;
      for (std::uint32_t j = 0; j < f.judged.size(); ++j) {
        if (!is_judged(I_.works[w], f.judged[j])) continue;
        JudgedSegment js;
        js.work = w;
        js.point = j;
        std::int64_t at = -1;
        for (std::uint32_t r : f.judged[j].readbacks) {  // each written: checked above
          const std::uint32_t slot = a.own.at({w, r});
          js.readbacks.push_back(slot);
          at = std::max(at, last_write[slot]);
        }
        js.segment = seg_of[std::size_t(at)];
        if (const std::optional<std::uint32_t>& q = P.nodes[I_.works[w].node].main; q && !I_.works[w].shadow && std::ranges::binary_search(u.products, *q))
          js.product = *q;
        u.judged.push_back(std::move(js));
      }
    }
    // What a verdict on each segment needs room for, and where each judge's reports go in it.
    u.reported.resize(g.segments.size());
    for (const JudgedSegment& j : u.judged) {
      const std::vector<std::uint32_t>& caps = I_.works[j.work].capacities;
      u.reported[j.segment].insert(u.reported[j.segment].end(), caps.begin(), caps.end());
    }
    for (std::vector<std::uint32_t>& all : u.reported) {
      std::ranges::sort(all);
      const auto rest = std::ranges::unique(all);
      all.erase(rest.begin(), rest.end());
    }
    for (JudgedSegment& j : u.judged)
      for (const std::uint32_t c : I_.works[j.work].capacities)
        j.places.push_back(std::uint32_t(std::ranges::lower_bound(u.reported[j.segment], c) - u.reported[j.segment].begin()));
    // Lifetime-local slots (SlotTemplate::lifetime_local): each lifetime begins with a whole Write, checked here on the
    // unit's own slots before reuse merges any, since after it an earlier lifetime's Write would stand for a later
    // one's (as L5 sees them). A Write by rows is a part.
    std::vector<std::uint8_t> declared(g.slots.size());
    for (std::uint32_t s = 0; s < g.slots.size(); ++s)
      if (u.slots[s].role == SlotSite::Role::Own) {
        const Fragment& f = *I_.works[u.slots[s].index].fragment;
        declared[s] = u.slots[s].component < f.slots.size() && f.slots[u.slots[s].component].lifetime_local;
      }
    // A recycled product's slots (Recycling): declared, 2, which reuse takes as candidates and the checks below as
    // declared ones (their first use a whole Write, checked on the passes already; no bump header).
    for (const auto& [slot, at] : member) declared[slot] = 2;
    {
      std::set<std::size_t> applied;
      for (const auto& [slot, at] : member) applied.insert(at.first);
      std::string declined;
      for (std::size_t gi = 0; gi < rc.groups.size(); ++gi) {
        const Recycle::Group& gr = rc.groups[gi];
        if (applied.count(gi)) {
          u.recycling.views += std::uint32_t(gr.products.size());
          ++u.recycling.groups;
          if (gr.held() < 2) continue;
          u.recycling.largest = std::max(u.recycling.largest, gr.held());
          std::string sizes;
          for (std::uint32_t b = 0; b <= gr.batch.back(); ++b)
            sizes += (b ? ", " : "") + std::to_string(std::count(gr.batch.begin(), gr.batch.end(), b));
          u.recycling.batches += (u.recycling.batches.empty() ? "" : " | ") + std::string("a group of ") +
                                 std::to_string(gr.products.size()) + " read by " + who(I_.works[gr.reader].node) +
                                 " in batches of " + sizes + ": " + gr.joined;
          continue;
        }
        std::string reasons;
        std::set<std::string> once;
        for (const std::string& r : gr.declined)
          if (once.insert(r).second) reasons += (reasons.empty() ? "" : "; ") + r;
        if (reasons.empty()) reasons = "nothing here holds its products";
        const std::string reader = gr.reader == kNone ? std::string("no one reader here") : who(I_.works[gr.reader].node);
        declined += (declined.empty() ? "" : " | ") + std::string("a group of ") + std::to_string(gr.products.size()) +
                    " read by " + reader + ": " + reasons;
      }
      u.recycling.declined = std::move(declined);
    }
    if (std::find(declared.begin(), declared.end(), 1) != declared.end()) {
      std::vector<std::uint8_t> seen(g.slots.size());
      for (std::uint32_t p = 0; p < g.passes.size(); ++p)
        for (std::uint32_t i = g.passes[p].firstUse; i < g.passes[p].firstUse + g.passes[p].useCount; ++i) {
          const std::uint32_t s = g.uses[i].slot;
          if (!declared[s] || seen[s]) continue;
          seen[s] = 1;
          const UsePart& part = u.parts[i];
          const gpu::Access acc = g.uses[i].access;
          if (acc == gpu::Access::Write && !part.parts && !part.rows && whole[i]) continue;
          std::string what = acc == gpu::Access::Read        ? "a Read"
                             : acc == gpu::Access::ReadWrite ? "a ReadWrite"
                             : part.rows ? "a Write of rows [" + std::to_string(part.row0) + ", " +
                                               std::to_string(part.row1) + ")"
                             : part.parts ? "a Write of part " + std::to_string(part.part) + " of " +
                                                std::to_string(part.parts)
                                          : std::string("a Write of only some parts");
          // A coalesced use's further parts (UsePart::more), which together do not cover the slot.
          if (acc == gpu::Access::Write && !part.rows && part.parts)
            for (const auto& [k, n] : part.more) what += " and part " + std::to_string(k) + " of " + std::to_string(n);
          return refuse(Refusal::Kind::Defect, u.slots[s].node,
                        "lifetime-local: " + slot_name(u, s) + " is declared lifetime-local (SlotTemplate::lifetime_local), "
                        "and its first use, by " + pass_name(u, p) + ", is " + what +
                            ", not a whole Write: each of its lifetimes begins with one");
        }
    }
    std::vector<std::uint32_t> first_use(g.slots.size(), kNone);  // per slot before reuse: its first use
    for (std::uint32_t i = 0; i < g.uses.size(); ++i)
      if (first_use[g.uses[i].slot] == kNone) first_use[g.uses[i].slot] = i;
    // A Write the time rule cut into chunks is recorded as a Write and then ReadWrites (a later chunk keeps what earlier
    // ones wrote). Where a cut's chunks exactly cover its axis, each in order, its later chunks' promoted uses are one
    // whole Write's: cut_group names, per such use, the pass of the Write's first chunk.
    std::vector<std::uint32_t> cut_group(g.uses.size(), kNone);
    {
      std::map<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>, std::vector<std::uint32_t>> cuts;
      for (std::uint32_t p = 0; p < g.passes.size(); ++p) {
        const PassSite& site = u.passes[p];
        if (site.kind != PassSite::Kind::Work || site.chunk.count < 2) continue;
        if (!I_.works[site.work].fragment->passes[site.tmpl].cut) continue;  // a combine is handed a count, not cut
        cuts[{site.work, site.tmpl, site.repetition}].push_back(p);
      }
      for (const auto& [key, passes] : cuts) {
        const Work& work = I_.works[std::get<0>(key)];
        const std::uint32_t t = std::get<1>(key);
        std::vector<const Chunk*> chunks;
        for (std::uint32_t p : passes) chunks.push_back(&u.passes[p].chunk);
        if (t >= work.cuts.size() || !exact_cover(chunks, work.cuts[t].extent)) continue;
        for (std::uint32_t k = 1; k < passes.size(); ++k)
          for (std::uint32_t i = g.passes[passes[k]].firstUse; i < g.passes[passes[k]].firstUse + g.passes[passes[k]].useCount; ++i)
            if (promoted[i]) cut_group[i] = passes[0];
      }
    }
    std::vector<std::uint32_t> slot_of;
    std::vector<std::uint8_t> cut_slot;
    if (ctx_.reuse_scratch) reuse_scratch(u, cls_, declared, cut_group, whole, &slot_of, &cut_slot, ctx_.placed_by_lifetime);
    // The recycled groups hold, component by component, no more storage than one batch of each group, its largest: reuse
    // and the recycling check agree. Reuse pools by descriptor and component, not by group, so a group's next batch may
    // take storage another group released; what it may not do is take storage of its own beyond that. A disagreement is
    // refused as a defect, never reported recycled over separate storage.
    {
      struct Held {
        std::uint32_t node = kNone;      // one whose product has the component
        std::set<std::size_t> groups;    // the groups whose products do
        std::set<std::uint32_t> slots;   // the physical slots they hold for it
      };
      std::map<std::uint32_t, Held> held;  // per component
      for (const auto& [slot, at] : member) {
        Held& h = held[a.sites[slot].component];
        if (h.node == kNone) h.node = a.sites[slot].node;
        h.groups.insert(at.first);
        h.slots.insert(slot < slot_of.size() ? slot_of[slot] : slot);
      }
      for (const auto& [component, h] : held) {
        std::size_t most = 0;
        for (std::size_t gi : h.groups) most += rc.groups[gi].held();
        if (h.slots.size() > most)
          return refuse(Refusal::Kind::Defect, h.node,
                        "recycle: component " + std::to_string(component) + " of " + std::to_string(h.groups.size()) +
                            " recycled group(s), holding at most " + std::to_string(most) +
                            " product(s) at a time, was checked recyclable and reuse gave it " +
                            std::to_string(h.slots.size()) + " slots");
      }
    }
    if (std::string e = grant_needed(u, unit_id, rc, member, slot_of); !e.empty()) return e;
    if (ctx_.lifetime_fill) {
      if (slot_of.empty()) {  // no reuse: each slot is its own
        slot_of.resize(g.slots.size());
        std::iota(slot_of.begin(), slot_of.end(), 0u);
      }
      std::vector<std::uint8_t> always(g.slots.size());
      // A frame-local texture, which nothing else fills (the layer's poison reaches no texture): but one carried in,
      // which holds an earlier unit's texels, and a transient one, which every pass writes anew (pass_graph.h, rule 10).
      for (std::uint32_t s = 0; s < g.slots.size(); ++s) {
        const gpu::SlotDecl& d = g.slots[s];
        if (d.kind == gpu::SlotKind::Texture && d.own == gpu::Ownership::FrameLocal && !d.carried &&
            !(d.texture.usage & gpu::kTexTransient))
          always[s] = 1;
      }
      for (const auto& [slot, at] : member)
        for (const NeededInput& in : u.needed)
          if (in.verdict == NeededInput::Verdict::Granted && in.product == rc.groups[at.first].products[at.second])
            always[slot_of[slot]] = 1;
      // A component another defines (Component::defined_by), where this unit writes it: a frame-local product's (carried
      // in, it holds an earlier unit's bytes), and a published one's in bytes or in a texture a pass may clear (another's
      // product was not made with that usage).
      for (std::uint32_t s = 0; s < slot_of.size(); ++s) {
        const SlotSite& site = a.sites[s];
        const gpu::SlotDecl& d = g.slots[slot_of[s]];
        if (site.role != SlotSite::Role::Product || d.carried) continue;
        const bool clears = d.kind == gpu::SlotKind::Bytes || (d.texture.usage & gpu::kTexColorTarget);
        if (d.own != gpu::Ownership::FrameLocal && !(d.produced && clears)) continue;
        const Form* form = ctx_.registry->form(ctx_.plan->products[site.index].form);
        if (!form->components[site.component].defined_by.empty()) always[slot_of[s]] = 1;
      }
      fill_lifetimes(u, slot_of, first_use, always, ctx_.lifetime_fill);
    }
    // The slots that hold no header: a declared one; and a cut whole Write's that reuse shares with another lifetime,
    // whose later chunks' ReadWrite uses would otherwise let a callback bump what the uncut Write never could.
    {
      std::vector<std::uint8_t> no_header(g.slots.size());
      std::vector<std::uint32_t> lifetimes(g.slots.size());
      for (std::uint32_t s = 0; s < slot_of.size(); ++s) ++lifetimes[slot_of[s]];
      for (std::uint32_t s = 0; s < declared.size(); ++s) {
        const std::uint32_t at = slot_of.empty() ? s : slot_of[s];
        if (declared[s]) no_header[at] = 1;
        else if (s < cut_slot.size() && cut_slot[s] && lifetimes[at] > 1 && !no_header[at]) no_header[at] = 2;
      }
      if (std::find_if(no_header.begin(), no_header.end(), [](std::uint8_t x) { return x != 0; }) != no_header.end())
        u.no_header = std::move(no_header);
    }
    // As the device places the slots (Device::need: a texture's padding and alignment included); the device-free
    // needOf, a lower bound, only for an instance made to inspect.
    u.reservation = ctx_.device ? ctx_.device->need(g) : gpu::needOf(g, cls_);
    u.reservation.stream = 0;
    std::set<gpu::Surface*> bound;
    for (std::uint32_t s = 0; s < g.slots.size(); ++s) {
      const gpu::SlotDecl& d = g.slots[s];
      if (d.own == gpu::Ownership::FrameLocal && !d.carried && d.kind == gpu::SlotKind::Bytes && d.memory == gpu::Memory::Stream)
        u.reservation.stream += align256(u.slots[s].reserve);
      if (d.own == gpu::Ownership::EncoderSurface && bound.insert(u.bindings.slots[s].surface.get()).second)
        u.reservation.surfaces.push_back(u.bindings.slots[s].surface);
      if (d.own == gpu::Ownership::SharedDerived && !d.produced)
        for (std::uint32_t v = 0; v < I_.units.size(); ++v)
          if (std::any_of(I_.units[v].products.begin(), I_.units[v].products.end(),
                          [&](std::uint32_t q) { return I_.answers[q].product == u.bindings.slots[s].product; }) &&
              std::find(u.after.begin(), u.after.end(), v) == u.after.end())
            u.after.push_back(v);
    }
    return {};
  }

  /// The tables of the unit's works (PassTemplate::table), once its passes stand: each pass that names one gets the next
  /// row of it, and each table the bytes of its rows.
  std::string lay_tables(Unit& u) {
    std::vector<std::uint32_t> rows(u.graph.slots.size());
    for (std::uint32_t p = 0; p < u.passes.size(); ++p) {
      PassSite& site = u.passes[p];
      if (site.kind != PassSite::Kind::Work) continue;
      const PassTemplate& pt = I_.works[site.work].fragment->passes[site.tmpl];
      if (!pt.table) continue;
      for (std::size_t t = 0; t < pt.uses.size(); ++t)
        if (pt.uses[t].slot.space == SlotRef::Space::Own && pt.uses[t].slot.index == *pt.table && !site.uses[t].empty())
          site.row = rows[u.graph.uses[u.graph.passes[p].firstUse + site.uses[t].at(0)].slot]++;
    }
    for (std::uint32_t s = 0; s < rows.size(); ++s) {
      if (!rows[s]) continue;
      gpu::SlotDecl& d = u.graph.slots[s];
      const std::uint64_t row = I_.works[u.slots[s].index].sizes.slots[u.slots[s].component], stride = table_stride(row);
      const std::uint64_t most = limit_ ? limit_ : std::numeric_limits<std::uint64_t>::max();
      if (stride < row || stride > most / rows[s])
        return refuse(Refusal::Kind::Unsizable, u.slots[s].node,
                      "table " + u.labels.slots[s] + ": " + std::to_string(rows[s]) + " passes read a row of " +
                          std::to_string(row) + " bytes each, together more than one slot holds (" + std::to_string(most) + ")");
      d.bytes = std::max<std::uint64_t>(stride * rows[s], 4);
      u.slots[s].reserve = d.bytes;
    }
    return {};
  }

  /// What each reader that states what it reads (Executable::input_region) needs of its inputs, granted to their producers
  /// (RecordContext::needed) or declined by name (Unit::needed). `member` holds the slots (before reuse, which `slot_of`
  /// maps) of the products still recycled after every check, and nothing after this declines one or keeps a slot. Being
  /// recycled is the whole condition on the product but its ids: a recycled product is private, read by this one
  /// work alone, and never kept.
  std::string grant_needed(Unit& u, std::uint32_t unit_id, Recycle& rc,
                           const std::map<std::uint32_t, std::pair<std::size_t, std::size_t>>& member,
                           const std::vector<std::uint32_t>& slot_of) {
    const Plan& P = *ctx_.plan;
    // Whether link `v` of a work is run by an implementation that states what it reads. For a link of a fused form that
    // states nothing of it, it is what the link's own pick would have stated, to say why nothing was granted.
    const auto states = [&](const Work& W, std::uint32_t v) {
      if (asked_for(W, v)) return true;
      if (W.chain < 0) return false;
      const Implementation* x = ctx_.registry->implementation(P.nodes[v].shape.kind, P.nodes[v].members[I_.picks[v]]);
      return x && x->exec.input_region;
    };
    std::map<std::uint32_t, Region> granted;  // producing work -> what is needed of its main product
    for (std::uint32_t w : u.works) {
      const Work& W = I_.works[w];
      if (W.shadow) continue;
      for (std::uint32_t v : W.links) {
        if (!states(W, v)) continue;
        for (std::uint32_t port = 0; port < P.nodes[v].wiring.size(); ++port)
          for (std::uint32_t e = 0; e < P.nodes[v].wiring[port].size(); ++e) {
            const std::optional<std::uint32_t> from = producer(P.nodes[v].wiring[port][e]);
            if (!from || elided_[*P.nodes[*from].main]) continue;  // no product, or one inside a chain
            NeededInput in;
            in.reader = w;
            in.node = v;
            in.port = port;
            in.element = e;
            in.product = *P.nodes[*from].main;
            if (std::string x = need(u, unit_id, rc, member, slot_of, in, granted); !x.empty()) return x;
            u.needed.push_back(std::move(in));
          }
      }
    }
    if (!granted.empty())
      for (PassSite& site : u.passes)
        if (site.kind == PassSite::Kind::Work)
          if (const auto it = granted.find(site.work); it != granted.end()) site.needed = it->second;
    return {};
  }

  /// Whether a work states what it reads of the inputs of node `v` (Executable::input_region): its own, or those of the
  /// first link of a fused form.
  static bool asked_for(const Work& W, std::uint32_t v) { return W.exec->input_region && v == W.links.front(); }

  /// What a group's reader states it reads of each of its products (Executable::input_region), asked once: none where it
  /// states nothing, and of a product whose ids are demanded, which is needed whole and not asked for.
  const std::vector<std::optional<Region>>& stated_reads(Recycle::Group& g) {
    if (!g.stated.empty()) return g.stated;
    g.stated.resize(g.products.size());
    const Work& W = I_.works[g.reader];
    if (!W.exec->input_region) return g.stated;
    std::vector<CapacityId> caps;
    for (std::uint32_t c : W.capacities) caps.push_back(I_.capacities[c]);
    std::vector<std::optional<std::uint64_t>> l;
    std::vector<std::uint8_t> dm;
    const SizeContext sc = size_context(W, l, dm, caps);
    for (std::size_t k = 0; k < g.products.size(); ++k)
      if (!I_.works[g.producers[k]].ids) g.stated[k] = W.exec->input_region(sc, g.port, g.elements[k]);
    return g.stated;
  }

  /// Whether a group's reader states less than the whole of one of its products: a grant, were the group recycled (or
  /// the refusal of a rectangle outside the raster, need).
  bool states_part(Recycle::Group& g) {
    const std::vector<std::optional<Region>>& stated = stated_reads(g);
    for (std::size_t k = 0; k < stated.size(); ++k)
      if (stated[k] && *stated[k] != Region{0, 0, I_.works[g.producers[k]].width, I_.works[g.producers[k]].height})
        return true;
    return false;
  }

  /// One input's verdict (NeededInput), its grant added to `granted`; or the refusal of the reader's answer.
  std::string need(const Unit& u, std::uint32_t unit_id, Recycle& rc,
                   const std::map<std::uint32_t, std::pair<std::size_t, std::size_t>>& member,
                   const std::vector<std::uint32_t>& slot_of, NeededInput& in, std::map<std::uint32_t, Region>& granted) {
    using Verdict = NeededInput::Verdict;
    const Plan& P = *ctx_.plan;
    const PlanProduct& pp = P.products[in.product];
    const auto decline = [&](Verdict verdict, std::string why) {
      in.verdict = verdict;
      in.why = std::move(why);
      return std::string();
    };
    if (!pp.recyclable)
      return decline(Verdict::NotRecyclable, "its producer does not declare it recyclable (Fragment::recyclable)");
    std::uint32_t from = kNone;  // the unit's main work producing it
    for (std::uint32_t x : u.works) {
      const std::vector<std::uint32_t>& links = I_.works[x].links;
      if (!I_.works[x].shadow && std::find(links.begin(), links.end(), pp.node) != links.end()) from = x;
    }
    const ProductAnswer& ans = I_.answers[in.product];
    if (from == kNone || hosted_[in.product]) {
      return decline(Verdict::ProducedElsewhere,
                     carried_in(unit_id, in.product) ? std::string("a retry carries it")
                     : ans.asked && ans.answer != Answer::Keep
                         ? std::string("it is stored shared (") + name(ans.answer) + ")"
                         : std::string("no work of this unit produces it"));
    }
    // Recycled: the group of this reader that holds it is one whose slots are in `member`.
    Recycle::Group* group = nullptr;
    std::size_t place = 0;
    for (Recycle::Group& g : rc.groups)
      for (std::size_t k = 0; k < g.products.size(); ++k)
        if (g.reader == in.reader && g.port == in.port && g.elements[k] == in.element && g.products[k] == in.product)
          group = &g, place = k;
    std::vector<std::uint32_t> slots;
    if (group)
      for (const auto& [slot, at] : member)
        if (&rc.groups[at.first] == group && at.second == place) slots.push_back(slot);
    if (slots.empty()) {
      // Its own reason where it has one; else that of the product of its group that has one.
      std::string why = "nothing here holds it";
      if (group && !group->declined.empty()) {
        const std::string mine = "product " + std::to_string(in.product) + " of ";
        const auto it = std::find_if(group->declined.begin(), group->declined.end(),
                                     [&](const std::string& r) { return r.compare(0, mine.size(), mine) == 0; });
        why = it == group->declined.end() ? group->declined.front() : *it;
      }
      return decline(Verdict::NotRecycled, std::move(why));
    }
    if (I_.works[from].ids) return decline(Verdict::IdsDemanded, "its producer writes its ids too");
    const Work& W = I_.works[in.reader];
    const std::optional<Region> r = stated_reads(*group)[place];
    const std::uint32_t width = I_.works[from].width, height = I_.works[from].height;
    if (!r || *r == Region{0, 0, width, height})
      return decline(Verdict::AnsweredWhole, "its reader answered the whole of it");
    const auto text = [](const Region& x) {
      return std::to_string(x.width) + "x" + std::to_string(x.height) + " at (" + std::to_string(x.x) + ", " +
             std::to_string(x.y) + ")";
    };
    const std::string what = "product " + std::to_string(in.product) + " of " + who(pp.node);
    if (std::uint64_t(r->x) + r->width > width || std::uint64_t(r->y) + r->height > height)
      return refuse(Refusal::Kind::Defect, in.node,
                    "needed: " + who(in.node) + ", implementation '" + W.implementation + "', states that it reads " +
                        text(*r) + " of element " + std::to_string(in.element) + " of its port " +
                        std::to_string(in.port) + " (Executable::input_region), which is not inside the " +
                        std::to_string(width) + "x" + std::to_string(height) + " raster of " + what);
    // A retry would carry a kept slot as though it were whole.
    for (std::uint32_t slot : slots) {
      const gpu::SlotDecl& d = u.graph.slots[slot_of.empty() ? slot : slot_of[slot]];
      if (d.kept || d.carried)
        return refuse(Refusal::Kind::Defect, pp.node,
                      "needed: " + what + " is granted " + text(*r) + " and its slot is " +
                          (d.kept ? "kept" : "carried") + ": outside the grant its texels are not the product's");
    }
    in.verdict = Verdict::Granted;
    in.region = *r;
    granted[from] = *r;
    return {};
  }

  const InstanceContext& ctx_;
  // Read once, before any of its lists: a set that completes meanwhile may have given stand-ins, and one that was complete
  // gives none.
  const bool beside_ = ctx_.pipelines && !ctx_.pipelines->complete();
  const Carry* carry_;
  Instance I_;
  gpu::DeviceClass cls_ = gpu::DeviceClass::VulkanCore;
  std::uint64_t lists_ = 1, limit_ = 0, dispatch_ = 0;
  std::uint64_t bound_ps_ = 0;    // the bound the cut holds, in picoseconds (held_dispatch_ns); 0: no bound
  std::uint64_t ceiling_ps_ = 0;  // the device's hard ceiling (hard_dispatch_ns); 0: none
  std::optional<Refusal> refusal_;  // the first typed refusal (refuse), which ends the run
  bool timed_ = false, no_reuse_ = false, caps_on_ = true;
  std::uint32_t width_ = 0, height_ = 0;  // the preset's output size: every frame's extent
  std::map<std::pair<std::int32_t, std::uint32_t>, const void*> frames_;  // by frame and context
  std::map<std::string_view, const std::vector<std::string>*> runnable_;
  std::vector<Draft> draft_;             // per node: its own work, unsized (where drafted_)
  std::vector<std::uint8_t> drafted_;    // per node: picked, drafted and its products laid out
  std::vector<std::uint8_t> sized_;      // per work of I_.works: sized (`sized`)
  std::map<CapacityId, std::optional<std::uint64_t>> looked_;  // the capacity table's answers, read once each
  bool checked_ = false;  // some implementation of the registry has a check
  /// Per node none of whose members fits (Executable::fits): each member's id and why.
  std::map<std::uint32_t, std::vector<std::pair<std::string, Misfit>>> unfit_;
  /// Per match of the plan, its form where the form has a check, this instance may take the match afresh and the check
  /// was not asked yet; empty where no form has one.
  std::vector<const FusedForm*> match_check_;
  /// Per match of the plan, each node whose link names a member, and the member; empty where no form names one.
  std::vector<std::vector<std::pair<std::uint32_t, const std::string*>>> named_;
  std::vector<std::uint8_t> chosen_;       // per node: `choose` came to it
  std::vector<std::uint8_t> elidable_;     // per product: elidable_products
  std::vector<std::uint8_t> main_side_;    // per node: the main walk can come to it (comes_to); made on first use
  std::vector<std::uint8_t> unfit_match_;  // per match of the plan: its form's check said it does not fit
  // What the frame's unit hosts (choose_hosts), per product. Outside it: Unit::products alone.
  std::vector<std::uint8_t> permitted_;           // answered publish, with no unit of its own asked for
  std::vector<std::uint8_t> hosted_;              // of those, still hosted
  std::map<std::uint32_t, std::string> apart_;    // of those, why it has a unit of its own
  std::vector<std::uint32_t> early_;              // answered Read and not trusted, in the order asked
  std::vector<std::uint8_t> bound_;               // per product: a walk came to a unit that reads it
  std::vector<std::uint32_t> made_alone_;         // of Instance::only, those answered Publish (walk)
  bool unsettled_ = false;                        // a rule changed `hosted_` since the walk began
  std::optional<std::vector<std::uint32_t>> frame_works_;  // where anything is hosted: the frame unit's works
  std::vector<std::uint8_t> reached_;    // per node: a unit holds it (its main product is produced by a unit)
  std::vector<std::int32_t> covered_;    // per node: the match taken over it, or -1
  std::vector<std::uint8_t> elided_;     // per product: a match taken elides it
  std::vector<std::uint32_t> work_of_;   // per node: its main work
  std::vector<std::uint8_t> main_here_;  // per node: the frame unit holds its main product (written, read or carried)
  std::vector<std::uint32_t> shadow_of_; // per node: its shadow production in the frame unit, or kNone
  std::vector<std::vector<Piece>> layout_;
  std::vector<std::vector<Piece>> own_layout_;  // per product read from the store: this frame's own pieces (adopt)
};

}  // namespace

std::uint32_t lifetime_fill_pattern(std::uint32_t fill, std::uint32_t lifetime) { return pattern_mix(fill, lifetime); }

float lifetime_fill_texel(std::uint32_t fill, std::uint32_t lifetime, gpu::Format format) {
  const std::uint32_t n = fill * 64 + lifetime;
  switch (format) {
    case gpu::Format::R32Uint:
    case gpu::Format::RG32Uint:
    case gpu::Format::RGBA32Uint: return 0;
    case gpu::Format::R16Float:
    case gpu::Format::RG16Float:
    case gpu::Format::RGBA16Float:
    case gpu::Format::R32Float:
    case gpu::Format::RG32Float:
    case gpu::Format::RGBA32Float: return float(1024 + n % 1024);  // an integer a binary16 holds
    case gpu::Format::Undefined:
    case gpu::Format::R8Unorm:
    case gpu::Format::RG8Unorm:
    case gpu::Format::RGBA8Unorm:
    case gpu::Format::RGBA8UnormSrgb:
    case gpu::Format::BGRA8Unorm:
    case gpu::Format::R16Unorm:
    case gpu::Format::RG16Unorm:
    case gpu::Format::Depth32Float: break;
  }
  return float(n % 255 + 1) / 255.0f;  // a code of a unorm
}

namespace {

// Cap prices at UINT64_MAX picoseconds, not UINT64_MAX femtoseconds. A price times a column fits
// in 128 bits (64 x 64); after saturation it has at most 74 bits, so multiplying it by the 32-bit
// dispatch count and adding two saturated prices also fit.
using U = unsigned __int128;
constexpr U kMaxFs = U(std::numeric_limits<std::uint64_t>::max()) * 1000;
U cap_fs(U v) { return std::min(v, kMaxFs); }

/// Count term `i`'s column for a chunk of `units` units: what chunk `chunk` holds (PassCut::held), or else min(total, per
/// unit x units), saturating (a per-dispatch count's, one dispatch's).
U count_column(const PassCut& c, std::size_t i, std::uint64_t units, std::optional<std::uint32_t> chunk) {
  if (chunk && !c.held.empty()) return c.held.at(*chunk * c.terms.size() + i);
  return std::min<U>(U(c.terms[i].total), U(c.terms[i].per_unit) * units);
}

/// Whether a chunk of `units` units is outside the swept ranges: some ranged term's column, at the declared dispatches,
/// above its maximum. With `fit`, the first such term and its column, or each ranged term below its minimum.
bool outside(const PassCut& c, std::uint64_t units, std::optional<std::uint32_t> chunk, PassCut::Fit* fit) {
  for (std::size_t k = 0; k < c.swept.size(); ++k) {
    const PassCut::Swept& r = c.swept[k];
    if (!r.ranged) continue;
    const U v = k == 0 ? U(c.dispatches)
                : k == 1 ? U(c.axis == PassCut::Axis::None ? 0 : units)
                         : count_column(c, k - 2, units, chunk);
    if (v > r.max) {
      if (fit) fit->outside = true, fit->term = std::uint32_t(k), fit->value = std::uint64_t(v), fit->clamped.clear();
      return true;
    }
    if (fit && v < r.min) fit->clamped.push_back({std::uint32_t(k), std::uint64_t(v)});
  }
  return false;
}

/// A figure's price of a chunk of `units` units of `c`, its fixed term and per-dispatch counts charged `times` times; with
/// `swept`, each ranged term below its minimum taken at its minimum (the row's clamp). The fixed term's range is in
/// dispatches a chunk, so it clamps the chunk's total alone (`total`): one dispatch (PassCut::single) is charged the
/// fixed term exactly once.
U price(const PassCut& c, Cost::Fs fixed, Cost::Fs unit, const std::vector<PassCut::Term>& terms,
        const std::vector<PassCut::Swept>* swept, std::uint64_t units, std::optional<std::uint32_t> chunk,
        std::uint32_t times, bool total) {
  const auto lift = [&](std::size_t k, U v) {
    return swept && k < swept->size() && (*swept)[k].ranged ? std::max<U>(v, U((*swept)[k].min)) : v;
  };
  const U fixed_times = total ? lift(0, U(times)) : U(times);
  U t = cap_fs(cap_fs(fixed_times * U(fixed.value())) + cap_fs(U(unit.value()) * lift(1, U(units))));
  for (std::size_t i = 0; i < terms.size(); ++i) {
    const PassCut::Term& x = terms[i];
    U term = cap_fs(U(x.coefficient.value()) * lift(2 + i, count_column(c, i, units, chunk)));
    if (x.per_dispatch) term = cap_fs(term * U(times));
    t = cap_fs(t + term);
  }
  return t;
}

/// PassCut's estimate of a chunk of `units` units, its fixed term and per-dispatch counts charged `times` times (the
/// chunk's total, or with `total` false one dispatch of it): the row (clamped up to its ranges' minimums), and outside
/// its ranges the larger of that and the provisional figure.
U estimate_fs(const PassCut& c, std::uint64_t units, std::optional<std::uint32_t> chunk, std::uint32_t times, bool total) {
  U t = price(c, c.fixed, c.unit, c.terms, c.swept.empty() ? nullptr : &c.swept, units, chunk, times, total);
  if (c.provisional && outside(c, units, chunk, nullptr))
    t = std::max(t, price(c, c.provisional->fixed, c.provisional->unit, c.provisional->terms, nullptr, units, chunk, times,
                          total));
  return t;
}

std::uint64_t ceil_ps(U fs) {
  return std::uint64_t((fs + 999) / 1000);  // ceil once, after the sum and any provisional maximum
}

}  // namespace

std::uint64_t PassCut::chunks() const {
  return ends.empty() ? extent / most + (extent % most != 0) : ends.size();  // no wrap near 2^64
}
Chunk PassCut::chunk(std::uint64_t k) const {
  const std::uint64_t begin = ends.empty() ? k * most : k ? ends.at(k - 1) : 0;
  return {begin, ends.empty() ? begin + std::min(most, extent - begin) : ends.at(k), std::uint32_t(k), std::uint32_t(chunks())};
}

PassCut::Fit PassCut::fit(std::uint64_t units, std::optional<std::uint32_t> chunk) const {
  Fit f;
  outside(*this, units, chunk, &f);
  return f;
}

unsigned __int128 PassCut::at_fs(std::uint64_t units, std::optional<std::uint32_t> chunk) const {
  return estimate_fs(*this, units, chunk, dispatches, true);
}
std::uint64_t PassCut::at(std::uint64_t units, std::optional<std::uint32_t> chunk) const { return ceil_ps(at_fs(units, chunk)); }
std::uint64_t PassCut::single(std::uint64_t units, std::optional<std::uint32_t> chunk) const {
  return ceil_ps(estimate_fs(*this, units, chunk, 1, false));
}

std::vector<std::uint64_t> PassCut::charged(std::uint64_t units, std::optional<std::uint32_t> times,
                                            std::optional<std::uint32_t> chunk) const {
  // As estimate_fs() charges them, saturating after every product.
  using U = unsigned __int128;
  const U cap = U(std::numeric_limits<std::uint64_t>::max());
  const auto sat = [&](U v) { return std::uint64_t(std::min(v, cap)); };
  const std::uint32_t d = times.value_or(dispatches);
  std::vector<std::uint64_t> out{d, axis == Axis::None ? 0 : units};
  for (std::size_t i = 0; i < terms.size(); ++i) {
    const U n = count_column(*this, i, units, chunk);
    out.push_back(sat(terms[i].per_dispatch ? n * U(d) : n));
  }
  return out;
}

FinestDispatches finest_dispatches(const Fragment& f, std::span<const Count> counts, std::uint32_t width,
                                   std::uint32_t height, bool by_rows, std::span<const std::uint32_t> absent) {
  FinestDispatches out;
  for (const Count& c : counts)
    if (c.name == kTexels) return {{}, "the counts name '" + c.name + "', which is the lowering's own"};
  for (std::size_t t = 0; t < f.passes.size(); ++t) {
    if (not_emitted(f, t, absent)) {
      out.passes.push_back({});
      continue;
    }
    PassCut c;
    if (std::string e = resolve_cut(f, t, counts, width, height, by_rows, c); !e.empty())
      return {{}, "pass " + std::to_string(t) + " '" + f.passes[t].name + "': " + e};
    out.passes.push_back(finest_dispatch(f, t, c));
  }
  return out;
}

bool FitContext::within(std::span<const Count> promised, std::span<const std::uint32_t> absent) const {
  const FinestDispatches x = finest(promised, absent);
  if (!x.error.empty()) {
    misfit = {"its fit check promises counts its passes cannot be priced by: " + x.error, ~0u, 0, 0, true};
    return false;
  }
  for (std::size_t t = 0; hard_ceiling_ps && t < x.passes.size(); ++t) {
    const FinestDispatch& d = x.passes[t];
    if (!d.compute || d.ps <= hard_ceiling_ps) continue;
    std::string counts;
    for (const Count& c : promised)
      counts += (counts.empty() ? " for " : ", ") + c.name + " " + std::to_string(c.total) +
                (c.worst ? " (at most " + std::to_string(*c.worst) + " a unit)" : "");
    if (!misfit.defect)
      misfit = {"pass " + std::to_string(t) + " '" + fragment.passes[t].name + "' is promised at " +
                    std::to_string(d.ps / 1000) + " ns in its finest chunk of " + std::to_string(d.units) + counts +
                    ", above the hard ceiling of " + std::to_string(hard_ceiling_ps / 1000) + " ns (hard_dispatch_ns)",
                std::uint32_t(t), d.ps, hard_ceiling_ps, false};
    return false;
  }
  return true;
}

bool FitContext::within(std::string_view figure, std::uint64_t promised, std::uint64_t limit) const {
  if (promised <= limit) return true;
  if (!misfit.defect)
    misfit = {std::string(figure) + " is promised at " + std::to_string(promised) + ", above its own limit of " +
                  std::to_string(limit),
              ~0u, 0, 0, false};
  return false;
}

std::vector<ir::Hash> elidable_keys(const Graph& graph, const Canonical& canonical, const Plan& plan,
                                    const ResolvedPreset& preset, const ir::Hash& render_epoch) {
  std::vector<ir::Hash> out;
  const std::vector<std::uint8_t> elidable = elidable_products(plan);
  for (std::uint32_t q = 0; q < elidable.size(); ++q)
    if (elidable[q]) out.push_back(asked_key(graph, canonical, plan, preset, render_epoch, q));
  return out;
}

Instantiated instantiate(const InstanceContext& ctx) { return Build(ctx, nullptr).run(); }

// ---- L5 -------------------------------------------------------------------------------------------------------

std::string check_unit(const Unit& u, gpu::DeviceClass cls) { return check_unit_at(u, cls, nullptr); }

std::string check_unit_at(const Unit& u, gpu::DeviceClass cls, std::uint32_t* read_at) {
  const gpu::PassGraph& g = u.graph;
  static std::mutex memo_m;
  static std::set<ir::Hash> passed;
  scene::Encoder e("palladion.graph.l5.v1");
  const gpu::Hash128 sh = gpu::shapeOf(g);
  e.u64(sh.lo).u64(sh.hi).u64(u.parts.size());
  for (const UsePart& p : u.parts) {
    // The top bit marks a coalesced use's further parts, which follow it (UsePart::more); a use without them encodes
    // as it always has.
    e.u32(p.part).u32(p.parts | (p.more.empty() ? 0u : 0x80000000u)).u32(p.row0).u32(p.row1).u32(p.rows);
    if (!p.more.empty()) {
      e.u64(p.more.size());
      for (const auto& [part, parts] : p.more) e.u32(part).u32(parts);
    }
  }
  e.u64(u.judged.size());
  for (const JudgedSegment& j : u.judged) {
    e.u32(j.segment).u64(j.readbacks.size());
    for (std::uint32_t r : j.readbacks) e.u32(r);
  }
  for (std::uint32_t s = 0; s < g.slots.size(); ++s)
    if (g.slots[s].memory == gpu::Memory::Stream) e.u32(s).u32(g.slots[s].key).u32(u.slots[s].node).u32(u.slots[s].component);
  // A fill (InstanceContext::lifetime_fill) writes nothing a pass may count on: the unit is checked as it is without.
  const auto fill = [&u](std::uint32_t p) { return p < u.passes.size() && u.passes[p].kind == PassSite::Kind::LifetimeFill; };
  for (std::uint32_t p = 0; p < g.passes.size(); ++p)
    if (fill(p)) e.u32(p);
  const ir::Hash key = e.done();
  bool known;
  {
    std::lock_guard<std::mutex> l(memo_m);
    known = passed.count(key) != 0;
  }
  const auto stream_slot = [&](const gpu::SlotDecl& d) {
    return d.own == gpu::Ownership::FrameLocal && d.kind == gpu::SlotKind::Bytes && d.memory == gpu::Memory::Stream;
  };
  if (!known) {
    // L5.parts
    struct State {
      bool complete = false;
      std::map<std::uint16_t, std::vector<bool>> have;  // per count of parts, the parts of that count written
      std::vector<std::pair<std::uint32_t, std::uint32_t>> rows;  // rows written (L8): disjoint, sorted, not touching
      bool covers(std::uint32_t a, std::uint32_t b) const {
        for (const auto& [lo, hi] : rows)
          if (lo <= a && b <= hi) return true;
        return a >= b;
      }
      void add(std::uint32_t a, std::uint32_t b) {
        std::vector<std::pair<std::uint32_t, std::uint32_t>> out;
        for (const auto& [lo, hi] : rows) {
          if (hi < a || b < lo) {
            out.emplace_back(lo, hi);
          } else {
            a = std::min(a, lo);
            b = std::max(b, hi);
          }
        }
        out.emplace_back(a, b);
        std::sort(out.begin(), out.end());
        rows = std::move(out);
      }
      std::string written() const {
        std::string o;
        for (const auto& [lo, hi] : rows) o += (o.empty() ? "" : ", ") + std::string("[") + std::to_string(lo) + ", " + std::to_string(hi) + ")";
        return o.empty() ? "no row" : "rows " + o;
      }
    };
    std::vector<State> st(g.slots.size());
    for (std::uint32_t s = 0; s < g.slots.size(); ++s) {
      const gpu::SlotDecl& d = g.slots[s];
      st[s].complete = d.carried || stream_slot(d) || (d.own == gpu::Ownership::SharedDerived && !d.produced);
    }
    for (std::uint32_t p = 0; p < g.passes.size(); ++p) {
      if (fill(p)) continue;
      const gpu::PassDecl& pd = g.passes[p];
      for (std::uint32_t k = 0; k < pd.useCount; ++k) {
        const std::uint32_t ui = pd.firstUse + k;
        const gpu::UseDecl& use = g.uses[ui];
        const UsePart part = ui < u.parts.size() ? u.parts[ui] : UsePart{};
        State& x = st[use.slot];
        const bool reads = use.access == gpu::Access::Read || (use.access == gpu::Access::ReadWrite && part.parts == 0);
        if (reads && !x.complete && part.rows && !x.covers(part.row0, part.row1)) {
          if (read_at) *read_at = p;
          return "L5.parts: " + pass_name(u, p) + " reads rows [" + std::to_string(part.row0) + ", " +
                 std::to_string(part.row1) + ") of " + slot_name(u, use.slot) + ", and before it " + x.written() +
                 " were written: a read by rows follows writes covering those rows";
        }
        if (reads && !x.complete && !part.rows) {
          if (read_at) *read_at = p;
          std::string written = "nothing wrote it";
          if (!x.rows.empty()) written = x.written() + " were written";
          if (!x.have.empty()) {
            written.clear();
            for (const auto& [n, have] : x.have) {
              written += (written.empty() ? "" : ", ") + std::string("parts {");
              bool first = true;
              for (std::size_t i = 0; i < have.size(); ++i)
                if (have[i]) {
                  written += (first ? "" : ", ") + std::to_string(i);
                  first = false;
                }
              written += "} of " + std::to_string(n);
            }
            written += " were written";
          }
          return "L5.parts: " + pass_name(u, p) + " reads " + slot_name(u, use.slot) + ", and before it " + written +
                 ": a read follows one whole write or a complete set of parts";
        }
        if (use.access == gpu::Access::Read) continue;
        if (part.rows) {
          // A product's row is written once (L8); own scratch is written, then read, by each rectangle's rows.
          if (u.slots[use.slot].role == SlotSite::Role::Product)
            for (const auto& [lo, hi] : x.rows)
              if (lo < part.row1 && part.row0 < hi)
                return "L5.parts: " + pass_name(u, p) + " writes rows [" + std::to_string(part.row0) + ", " +
                       std::to_string(part.row1) + ") of " + slot_name(u, use.slot) + ", and " + x.written() +
                       " were written before it: rows [" + std::to_string(std::max(lo, part.row0)) + ", " +
                       std::to_string(std::min(hi, part.row1)) +
                       ") again: a product's row is written once by a run";
          x.add(part.row0, part.row1);
          x.complete |= x.covers(0, part.rows);
          continue;
        }
        if (part.parts == 0) {
          x.complete = true;
          continue;
        }
        // Parts of different counts are tallied apart: the slot is complete once every part of one count is written.
        const auto wrote = [&x](std::uint16_t k, std::uint16_t n) {
          std::vector<bool>& have = x.have[n];
          if (have.empty()) have.assign(n, false);
          have[k] = true;
          x.complete |= std::all_of(have.begin(), have.end(), [](bool b) { return b; });
        };
        wrote(part.part, part.parts);
        for (const auto& [k, n] : part.more) wrote(k, n);
      }
    }
    // L5.target
    std::vector<std::uint8_t> written(g.slots.size(), 0);
    for (std::uint32_t s = 0; s < g.slots.size(); ++s) written[s] = g.slots[s].carried;
    for (std::uint32_t p = 0; p < g.passes.size(); ++p) {
      if (fill(p)) continue;
      const gpu::PassDecl& pd = g.passes[p];
      for (std::uint32_t k = 0; k < pd.useCount; ++k) {
        const std::uint32_t ui = pd.firstUse + k;
        const gpu::UseDecl& use = g.uses[ui];
        const UsePart part = ui < u.parts.size() ? u.parts[ui] : UsePart{};
        if (use.stages & (gpu::kStageColorTarget | gpu::kStageDepthTarget)) {
          if (use.access == gpu::Access::Write && written[use.slot] && part.parts != 0)
            return "L5.target: " + pass_name(u, p) + " draws part " + std::to_string(part.part) + " of " +
                   std::to_string(part.parts) + " of render target " + slot_name(u, use.slot) +
                   " as a Write, which clears or discards what the passes before it drew; a later pass that draws into "
                   "part of a target declares ReadWrite and loads";
          if (use.access == gpu::Access::ReadWrite && !written[use.slot])
            return "L5.target: " + pass_name(u, p) + " is the first writer of render target " + slot_name(u, use.slot) +
                   " and declares ReadWrite, which loads what nothing wrote; the first writer declares Write and clears "
                   "or discards";
        }
        if (use.access != gpu::Access::Read) written[use.slot] = 1;
      }
    }
    // L5.readback
    {
      std::vector<std::uint32_t> seg_of_pass(g.passes.size(), 0);
      for (std::uint32_t sgi = 0; sgi < g.segments.size(); ++sgi)
        for (std::uint32_t l = g.segments[sgi].firstList; l < g.segments[sgi].firstList + g.segments[sgi].listCount; ++l)
          for (std::uint32_t p = g.lists[l].firstPass; p < g.lists[l].firstPass + g.lists[l].passCount; ++p) seg_of_pass[p] = sgi;
      std::map<std::uint32_t, std::uint32_t> owner;  // readback slot -> its judged segment
      for (const JudgedSegment& j : u.judged)
        for (std::uint32_t r : j.readbacks) {
          auto [it, fresh] = owner.emplace(r, j.segment);
          if (!fresh && it->second != j.segment)
            return "L5.readback: " + slot_name(u, r) + " is the readback of judged segments " + std::to_string(it->second) +
                   " and " + std::to_string(j.segment) + "; each judged segment has a readback slot of its own";
        }
      std::map<std::uint32_t, std::uint32_t> judged_segments;  // segment -> a readback
      for (const auto& [slot, seg] : owner) {
        auto [it, fresh] = judged_segments.emplace(seg, slot);
        (void)it;
        (void)fresh;
      }
      for (std::uint32_t p = 0; p < g.passes.size(); ++p) {
        const gpu::PassDecl& pd = g.passes[p];
        for (std::uint32_t k = 0; k < pd.useCount; ++k) {
          const gpu::UseDecl& use = g.uses[pd.firstUse + k];
          auto it = owner.find(use.slot);
          if (it == owner.end() || !writes(use.access)) continue;
          if (seg_of_pass[p] != it->second)
            return "L5.readback: " + pass_name(u, p) + " in segment " + std::to_string(seg_of_pass[p]) + " writes " +
                   slot_name(u, use.slot) + ", the readback of judged segment " + std::to_string(it->second) +
                   ", which is written by that segment only";
        }
      }
    }
    // L5.stream
    {
      std::set<std::uint32_t> keys;
      for (std::uint32_t s = 0; s < g.slots.size(); ++s) {
        const gpu::SlotDecl& d = g.slots[s];
        if (!stream_slot(d)) continue;
        const SlotSite& site = u.slots[s];
        const auto expected = own_slot_key(site.node, site.component, site.shadow);
        if (site.role != SlotSite::Role::Own || !expected || *expected != d.key)
          return "L5.stream: " + slot_name(u, s) + " has key " + std::to_string(d.key) +
                 ", which is not the plan's for its node and role";
        if (!keys.insert(d.key).second) return "L5.stream: two stream slots share key " + std::to_string(d.key);
      }
    }
    // L5.validate
    if (std::string v = gpu::validate(g, u.labels); !v.empty()) return "L5.validate: " + v;
  }
  // L5.reservation: against leastOf, the device-free lower bound every device's need meets, a share of the queue's memory
  // counted with its kind (a reservation sized by Device::need passes it by construction; this catches an implementation's
  // reserve below its stream bytes).
  const gpu::Reservation need = gpu::leastOf(g, cls);
  const gpu::Reservation& r = u.reservation;
  const auto below = [&](const char* what, std::uint64_t have, std::uint64_t want) {
    return "L5.reservation: the unit reserves " + std::to_string(have) + " bytes of " + what + " for slots of " +
           std::to_string(want);
  };
  // What a frame shares of the queue's memory is beside its own (gpu::Reservation::queueScratch, queueTextures).
  if (r.scratch + r.queueScratch < need.scratch) return below("scratch", r.scratch + r.queueScratch, need.scratch);
  if (r.stream < need.stream) return below("stream", r.stream, need.stream);
  if (r.readback < need.readback) return below("readback", r.readback, need.readback);
  if (r.textures + r.queueTextures < need.textures) return below("textures", r.textures + r.queueTextures, need.textures);
  if (!known) {
    std::lock_guard<std::mutex> l(memo_m);
    passed.insert(key);
  }
  return {};
}

// ---- Preparing and recording ------------------------------------------------------------------------------------

std::string check_reads(const Instance& inst, std::uint32_t ui) {
  const Unit& u = inst.units[ui];
  for (std::uint32_t s = 0; s < u.graph.slots.size(); ++s) {
    const gpu::SlotDecl& d = u.graph.slots[s];
    if (d.own != gpu::Ownership::SharedDerived || d.produced) continue;
    const std::shared_ptr<gpu::Product>& p = s < u.bindings.slots.size() ? u.bindings.slots[s].product : nullptr;
    if (!p) return "L5.read: " + slot_name(u, s) + " is bound to no product";
    const gpu::ProductState st = p->state();
    if (st == gpu::ProductState::Complete || st == gpu::ProductState::Producing) continue;
    const char* what = st == gpu::ProductState::Empty ? "empty" : st == gpu::ProductState::Failed ? "failed" : "refused";
    return "L5.read: " + slot_name(u, s) + " reads product '" + p->label() + "', which is " + what +
           ": nothing has produced it or is producing it (a read is answered only for a product complete, in flight or "
           "in a producer unit already admitted, and that unit is recorded before any unit that reads it)";
  }
  return {};
}

namespace {
StreamWrite stream_write(const Work& w, std::uint64_t bytes) {
  return {bytes, w.implementation, w.links, w.ids, w.shadow, w.sizes, w.frame};
}
}  // namespace

bool prepare(const Instance& inst, std::uint32_t ui, gpu::Frame& frame, [[maybe_unused]] const InstanceContext& ctx,
             std::string* error, const PrepareOptions& options) {
  if (options.refused) *options.refused = {};
  const Unit& u = inst.units[ui];
  if (std::string e = check_reads(inst, ui); !e.empty()) {
    if (error) *error = std::move(e);
    return false;
  }
  std::map<std::pair<std::uint32_t, std::uint32_t>, std::span<std::byte>> regions;  // (work, template)
  std::set<std::uint32_t> fresh;  // works with a Stream slot the units it continues did not leave written as it would
  for (std::uint32_t s = 0; s < u.graph.slots.size(); ++s) {
    const gpu::SlotDecl& d = u.graph.slots[s];
    if (!stream_region(d)) continue;
    const auto was = u.continues ? u.written.find(d.key) : u.written.end();
    if (was != u.written.end() && was->second.bytes != d.bytes) {
      if (error)
        *error = "L5.stream: " + (s < u.labels.slots.size() ? u.labels.slots[s] : std::to_string(s)) + " of " +
                 std::to_string(d.bytes) + " bytes: the unit it continues left its region written at " +
                 std::to_string(was->second.bytes) + " bytes on the frame, and a retry does not write it again";
      return false;
    }
    if (was == u.written.end() || was->second != stream_write(inst.works[u.slots[s].index], d.bytes))
      fresh.insert(u.slots[s].index);
    const gpu::Frame::StreamAnswer answer = frame.stream(d.key, d.bytes);
    const std::span<std::byte> r = answer.bytes;
    if (r.size() < d.bytes) {
      if (options.refused) *options.refused = {answer.refused, d.key, d.bytes};
      if (error) *error = "the frame's reservation holds no stream region of " + std::to_string(d.bytes) + " bytes for " +
                          (s < u.labels.slots.size() ? u.labels.slots[s] : std::to_string(s));
      return false;
    }
    regions[{u.slots[s].index, u.slots[s].component}] = r.first(d.bytes);
  }
  for (std::uint32_t w : u.works) {
    const Work& work = inst.works[w];
    if (!work.fragment->cpu || work.fragment->late || !work.exec->cpu) continue;
    if (u.continues && !fresh.contains(w)) continue;  // every region it fills is already written on the frame
    std::vector<std::span<std::byte>> stream(work.fragment->slots.size());
    for (std::uint32_t t = 0; t < stream.size(); ++t)
      if (auto it = regions.find({w, t}); it != regions.end()) stream[t] = it->second;
    CpuContext cc{work.nodes, work.sizes, stream, work.frame, work.width, work.height};
    work.exec->cpu(cc);
  }
  return true;
}

namespace {

/// The over-count check (InstanceContext::count_dispatches): a list and a pass encoder that forward every call to the
/// layer's and count the dispatches a record call makes (direct ones of at least one group, and indirect ones), so a
/// call making more than its Cost declares (Cost::dispatches) is refused by name. A Native pass's own encoder is the
/// backend's, which nothing here sees: its dispatches are not counted.
class CountingEncoder final : public gpu::PassEncoder {
 public:
  gpu::PassEncoder* inner = nullptr;
  std::uint64_t* dispatches = nullptr;
  std::uint64_t address(std::uint32_t use) const override { return inner->address(use); }
  std::uint64_t handle(std::uint32_t use) const override { return inner->handle(use); }
  gpu::Location location(std::uint32_t use) const override { return inner->location(use); }
  std::span<std::byte> stream(std::uint32_t use) const override { return inner->stream(use); }
  void dispatch(gpu::Pipeline* pl, const void* push, std::uint32_t bytes, std::uint32_t x, std::uint32_t y,
                std::uint32_t z) override {
    if (x && y && z) ++*dispatches;  // a dispatch of zero groups records nothing
    inner->dispatch(pl, push, bytes, x, y, z);
  }
  void dispatchIndirect(gpu::Pipeline* pl, const void* push, std::uint32_t bytes, std::uint32_t use,
                        std::uint64_t offset) override {
    ++*dispatches;
    inner->dispatchIndirect(pl, push, bytes, use, offset);
  }
  void draw(gpu::Pipeline* pl, const void* push, std::uint32_t bytes, std::uint32_t vertices,
            std::uint32_t instances) override {
    inner->draw(pl, push, bytes, vertices, instances);
  }
  void drawIndirect(gpu::Pipeline* pl, const void* push, std::uint32_t bytes, std::uint32_t use,
                    std::uint64_t offset) override {
    inner->drawIndirect(pl, push, bytes, use, offset);
  }
  void drawIndexed(gpu::Pipeline* pl, const void* push, std::uint32_t bytes, const gpu::IndexSource& src,
                   std::uint32_t indices, std::uint32_t instances) override {
    inner->drawIndexed(pl, push, bytes, src, indices, instances);
  }
  void cull(gpu::CullFaces faces) override { inner->cull(faces); }
  void tile(gpu::Pipeline* pl, const void* push, std::uint32_t bytes) override { inner->tile(pl, push, bytes); }
  void bump(const gpu::BumpPool& pool) override { inner->bump(pool); }
  void buildBottom(std::span<const gpu::BottomBuild> b) override { inner->buildBottom(b); }
  void buildTop(const gpu::TopBuild& b) override { inner->buildTop(b); }
  void references(std::span<const gpu::StructurePlace> from, std::uint32_t use, std::uint64_t at) override {
    inner->references(from, use, at);
  }
  void compactedSizes(std::span<const gpu::StructurePlace> from, std::uint32_t use, std::uint64_t offset) override {
    inner->compactedSizes(from, use, offset);
  }
  void compact(const gpu::StructurePlace& from, const gpu::StructurePlace& into) override { inner->compact(from, into); }
  void* native() override { return inner->native(); }
  void end() override { inner->end(); }
};

class CountingList final : public gpu::List {
 public:
  explicit CountingList(gpu::List& inner) : inner_(inner) { encoder_.dispatches = &dispatches; }
  std::uint64_t dispatches = 0;
  gpu::PassEncoder* compute(std::uint32_t pass) override { return wrap(inner_.compute(pass)); }
  gpu::PassEncoder* render(std::uint32_t pass, std::span<const gpu::Attachment> a, gpu::RenderArea area) override {
    return wrap(inner_.render(pass, a, area));
  }
  gpu::PassEncoder* native(std::uint32_t pass, gpu::NativeSafety safety) override {
    return wrap(inner_.native(pass, safety));
  }
  bool copy(std::uint32_t pass, std::uint64_t src, std::uint64_t dst, std::uint64_t size, std::uint32_t level,
            std::uint32_t bytes_per_row) override {
    return inner_.copy(pass, src, dst, size, level, bytes_per_row);
  }
  bool fill(std::uint32_t pass, std::uint64_t offset, std::uint64_t size, std::uint32_t value) override {
    return inner_.fill(pass, offset, size, value);
  }
  gpu::PassEncoder* build(std::uint32_t pass) override { return wrap(inner_.build(pass)); }
  bool handOff(std::uint32_t pass) override { return inner_.handOff(pass); }
  bool timestamp(std::uint32_t pass) override { return inner_.timestamp(pass); }
  bool end() override { return inner_.end(); }

 private:
  gpu::PassEncoder* wrap(gpu::PassEncoder* e) {
    if (!e) return nullptr;
    encoder_.inner = e;
    return &encoder_;
  }
  gpu::List& inner_;
  CountingEncoder encoder_;
};

/// The list of a pass that late CPU work runs at (Fragment::late): that is `opened`, given each encoder as it is opened.
class OpeningList final : public gpu::List {
 public:
  OpeningList(gpu::List& inner, std::function<void(const gpu::PassEncoder&)> opened) : inner_(inner), opened_(std::move(opened)) {}
  gpu::PassEncoder* compute(std::uint32_t pass) override { return tell(inner_.compute(pass)); }
  gpu::PassEncoder* render(std::uint32_t pass, std::span<const gpu::Attachment> a, gpu::RenderArea area) override { return tell(inner_.render(pass, a, area)); }
  gpu::PassEncoder* native(std::uint32_t pass, gpu::NativeSafety safety) override { return tell(inner_.native(pass, safety)); }
  bool copy(std::uint32_t pass, std::uint64_t src, std::uint64_t dst, std::uint64_t size, std::uint32_t level, std::uint32_t bytes_per_row) override {
    return inner_.copy(pass, src, dst, size, level, bytes_per_row);
  }
  bool fill(std::uint32_t pass, std::uint64_t offset, std::uint64_t size, std::uint32_t value) override { return inner_.fill(pass, offset, size, value); }
  gpu::PassEncoder* build(std::uint32_t pass) override { return inner_.build(pass); }
  bool handOff(std::uint32_t pass) override { return inner_.handOff(pass); }
  bool timestamp(std::uint32_t pass) override { return inner_.timestamp(pass); }
  bool end() override { return inner_.end(); }

 private:
  gpu::PassEncoder* tell(gpu::PassEncoder* e) {
    if (e) opened_(*e);
    return e;
  }
  gpu::List& inner_;
  std::function<void(const gpu::PassEncoder&)> opened_;
};

}  // namespace

// ---- The checking encoder ---------------------------------------------------------------------------------------

namespace detail {

/// The layer's encoder for one pass of a unit with a slot that holds no bump pool's header (Unit::no_header): every
/// call forwarded, but a bump whose use names such a slot, which is refused by name through the context's refusal and
/// never reaches the layer.
class CheckedEncoder final : public gpu::PassEncoder {
 public:
  CheckedEncoder(gpu::PassEncoder& in, const Unit& u, std::uint32_t pass, const RecordingReach& reach)
      : in_(&in), u_(&u), pass_(pass), reach_(&reach) {}
  std::uint64_t address(std::uint32_t use) const override { return in_->address(use); }
  std::uint64_t handle(std::uint32_t use) const override { return in_->handle(use); }
  gpu::Location location(std::uint32_t use) const override { return in_->location(use); }
  std::span<std::byte> stream(std::uint32_t use) const override { return in_->stream(use); }
  void dispatch(gpu::Pipeline* p, const void* push, std::uint32_t bytes, std::uint32_t x, std::uint32_t y,
                std::uint32_t z) override {
    in_->dispatch(p, push, bytes, x, y, z);
  }
  void dispatchIndirect(gpu::Pipeline* p, const void* push, std::uint32_t bytes, std::uint32_t use,
                        std::uint64_t offset) override {
    in_->dispatchIndirect(p, push, bytes, use, offset);
  }
  void draw(gpu::Pipeline* p, const void* push, std::uint32_t bytes, std::uint32_t vertices,
            std::uint32_t instances) override {
    in_->draw(p, push, bytes, vertices, instances);
  }
  void drawIndirect(gpu::Pipeline* p, const void* push, std::uint32_t bytes, std::uint32_t use,
                    std::uint64_t offset) override {
    in_->drawIndirect(p, push, bytes, use, offset);
  }
  void drawIndexed(gpu::Pipeline* p, const void* push, std::uint32_t bytes, const gpu::IndexSource& src,
                   std::uint32_t indices, std::uint32_t instances) override {
    in_->drawIndexed(p, push, bytes, src, indices, instances);
  }
  void cull(gpu::CullFaces faces) override { in_->cull(faces); }
  void tile(gpu::Pipeline* p, const void* push, std::uint32_t bytes) override { in_->tile(p, push, bytes); }
  void buildBottom(std::span<const gpu::BottomBuild> b) override { in_->buildBottom(b); }
  void buildTop(const gpu::TopBuild& b) override { in_->buildTop(b); }
  void references(std::span<const gpu::StructurePlace> from, std::uint32_t use, std::uint64_t at) override {
    in_->references(from, use, at);
  }
  void compactedSizes(std::span<const gpu::StructurePlace> from, std::uint32_t use, std::uint64_t offset) override {
    in_->compactedSizes(from, use, offset);
  }
  void compact(const gpu::StructurePlace& from, const gpu::StructurePlace& into) override { in_->compact(from, into); }
  void bump(const gpu::BumpPool& pool) override {
    const gpu::PassGraph& g = u_->graph;
    if (pass_ < g.passes.size() && pool.use < g.passes[pass_].useCount) {
      const std::uint32_t s = g.uses[g.passes[pass_].firstUse + pool.use].slot;
      if (s < u_->no_header.size() && u_->no_header[s]) {
        if (reach_->refusal_.empty())
          reach_->refusal_ = "its bump of a pool at use " + std::to_string(pool.use) + " names " + slot_name(*u_, s) +
                             (u_->no_header[s] == 1
                                  ? ", which is declared lifetime-local (SlotTemplate::lifetime_local), so it holds no "
                                    "bump pool's header"
                                  : ", the slot of a cut whole Write that reuse shares with another lifetime: a later "
                                    "chunk's ReadWrite is the cut's, and the uncut Write's slot could hold no bump "
                                    "pool's header");
        return;
      }
    }
    in_->bump(pool);
  }
  void* native() override { return in_->native(); }
  void end() override { in_->end(); }

 private:
  gpu::PassEncoder* in_;
  const Unit* u_;
  std::uint32_t pass_;
  const RecordingReach* reach_;
};

/// The list a unit with a slot that holds no header hands its record callbacks (RecordContext::list), and under
/// InstanceContext::lifetime_fill any unit: its compute, render and native passes open a CheckedEncoder over the
/// layer's; every other call is the layer's list's.
class CheckedList final : public gpu::List {
 public:
  CheckedList(gpu::List& in, const Unit& u, std::uint32_t fill) : in_(&in), u_(&u), fill_(fill) {}
  /// The context of the pass being recorded, whose refusal a refused bump is.
  const RecordingReach* reach = nullptr;
  /// That context, whose row of a table a pass opens filled with the pattern under lifetime_fill.
  const RecordContext* context = nullptr;
  gpu::PassEncoder* compute(std::uint32_t pass) override { return checked(in_->compute(pass), pass); }
  gpu::PassEncoder* render(std::uint32_t pass, std::span<const gpu::Attachment> a, gpu::RenderArea area) override {
    return checked(in_->render(pass, a, area), pass);
  }
  gpu::PassEncoder* native(std::uint32_t pass, gpu::NativeSafety safety) override {
    return checked(in_->native(pass, safety), pass);
  }
  bool copy(std::uint32_t pass, std::uint64_t src, std::uint64_t dst, std::uint64_t size, std::uint32_t level,
            std::uint32_t bytesPerRow) override {
    return in_->copy(pass, src, dst, size, level, bytesPerRow);
  }
  bool fill(std::uint32_t pass, std::uint64_t offset, std::uint64_t size, std::uint32_t value) override {
    return in_->fill(pass, offset, size, value);
  }
  gpu::PassEncoder* build(std::uint32_t pass) override { return checked(in_->build(pass), pass); }
  bool handOff(std::uint32_t pass) override { return in_->handOff(pass); }
  bool timestamp(std::uint32_t pass) override { return in_->timestamp(pass); }
  bool end() override { return in_->end(); }

 private:
  gpu::PassEncoder* checked(gpu::PassEncoder* e, std::uint32_t pass) {
    if (!e || !reach) return e;
    if (fill_ && context) {
      const std::span<std::byte> row = context->table(*e).bytes;
      const std::uint32_t word = lifetime_fill_pattern(fill_, context->row);
      for (std::size_t k = 0; k < row.size(); k += 4) std::memcpy(row.data() + k, &word, std::min<std::size_t>(4, row.size() - k));
    }
    encoder_.emplace(*e, *u_, pass, *reach);  // a list's passes are open one at a time
    return &*encoder_;
  }
  gpu::List* in_;
  const Unit* u_;
  std::uint32_t fill_;
  std::optional<CheckedEncoder> encoder_;
};

}  // namespace detail

namespace {

/// Records nothing, and keeps the stand-ins that a pass uses. Each address and handle is one that no slot has.
class SeeingEncoder final : public gpu::PassEncoder {
 public:
  explicit SeeingEncoder(std::vector<gpu::Pipeline*>& seen) : seen_(seen) {}
  std::uint64_t address(std::uint32_t) const override { return 1u << 16; }
  std::uint64_t handle(std::uint32_t) const override { return 1; }
  gpu::Location location(std::uint32_t) const override { return {}; }
  std::span<std::byte> stream(std::uint32_t) const override { return {}; }  // a table's row is the context's to give
  void dispatch(gpu::Pipeline* p, const void*, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t) override { see(p); }
  void dispatchIndirect(gpu::Pipeline* p, const void*, std::uint32_t, std::uint32_t, std::uint64_t) override { see(p); }
  void draw(gpu::Pipeline* p, const void*, std::uint32_t, std::uint32_t, std::uint32_t) override { see(p); }
  void drawIndirect(gpu::Pipeline* p, const void*, std::uint32_t, std::uint32_t, std::uint64_t) override { see(p); }
  void drawIndexed(gpu::Pipeline* p, const void*, std::uint32_t, const gpu::IndexSource&, std::uint32_t, std::uint32_t) override {
    see(p);
  }
  void cull(gpu::CullFaces) override {}
  void tile(gpu::Pipeline* p, const void*, std::uint32_t) override { see(p); }
  void bump(const gpu::BumpPool&) override {}
  void buildBottom(std::span<const gpu::BottomBuild>) override {}
  void buildTop(const gpu::TopBuild&) override {}
  void compactedSizes(std::span<const gpu::StructurePlace>, std::uint32_t, std::uint64_t) override {}
  void compact(const gpu::StructurePlace&, const gpu::StructurePlace&) override {}
  void references(std::span<const gpu::StructurePlace>, std::uint32_t, std::uint64_t) override {}
  void* native() override { return nullptr; }  // as on the trace device
  void end() override {}

 private:
  // The layer needs one even for a dispatch of nothing.
  void see(gpu::Pipeline* p) {
    if (Pipelines::stands_in(p) && std::ranges::find(seen_, p) == seen_.end()) seen_.push_back(p);
  }
  std::vector<gpu::Pipeline*>& seen_;
};

class SeeingList final : public gpu::List {
 public:
  explicit SeeingList(std::vector<gpu::Pipeline*>& seen) : encoder_(seen) {}
  gpu::PassEncoder* compute(std::uint32_t) override { return &encoder_; }
  gpu::PassEncoder* render(std::uint32_t, std::span<const gpu::Attachment>, gpu::RenderArea) override { return &encoder_; }
  gpu::PassEncoder* native(std::uint32_t, gpu::NativeSafety) override { return &encoder_; }
  gpu::PassEncoder* build(std::uint32_t) override { return &encoder_; }
  bool copy(std::uint32_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint32_t, std::uint32_t) override { return true; }
  bool fill(std::uint32_t, std::uint64_t, std::uint64_t, std::uint32_t) override { return true; }
  bool handOff(std::uint32_t) override { return true; }
  bool timestamp(std::uint32_t) override { return true; }
  bool end() override { return true; }

 private:
  SeeingEncoder encoder_;
};

/// What pass `p` of the unit, a work's, hands its record callback; without a recording, to see what it uses.
RecordContext context_of(const Unit& u, std::uint32_t p, const Work& work, std::span<gpu::Pipeline* const> pipelines,
                         gpu::List& list, const gpu::Device& device, gpu::Recording* rec) {
  const PassSite& site = u.passes[p];
  return {list,           device,         pipelines,       u.graph,     p,
          work.fragment->passes[site.tmpl], site.tmpl,     site.repetition, site.count, site.uses,
          work.nodes,     work.sizes,     work.width,      work.height, work.frame,
          rec ? RecordingReach(*rec) : RecordingReach::none_needed(),
          site.region,    site.chunk,     site.needed,     site.row,    work.fragment, site.through};
}

/// The CPU work of a work that asked for it as this pass opens (Fragment::late): `site.late` holds the pass's uses of its
/// Stream slots, in their order, then of the textures it names. Of a stopped recording nothing.
void run_late(const Work& work, const PassSite& site, const gpu::PassEncoder& encoder) {
  const Fragment& f = *work.fragment;
  std::vector<std::span<std::byte>> stream(f.slots.size());
  std::vector<std::uint64_t> handles;
  std::size_t at = 0;
  for (std::uint32_t s = 0; s < f.slots.size(); ++s) {
    if (!written_late(f, s)) continue;
    const std::vector<std::uint32_t>& uses = site.late[at++];
    if (uses.empty()) continue;
    stream[s] = encoder.stream(uses[0]);
    if (stream[s].size() < work.sizes.slots[s]) return;
  }
  for (; at < site.late.size(); ++at) handles.push_back(site.late[at].empty() ? 0 : encoder.handle(site.late[at][0]));
  if (work.exec->cpu) work.exec->cpu({work.nodes, work.sizes, stream, work.frame, work.width, work.height, handles});
}

/// Adds the stand-ins among `pipelines` that the pass uses to `seen`. Returns what its callback was refused, or that it threw.
std::string see_pass(const Unit& u, std::uint32_t p, const Work& work, std::span<gpu::Pipeline* const> pipelines,
                     const gpu::Device& device, std::vector<gpu::Pipeline*>& seen) {
  SeeingList list(seen);
  RecordContext rc = context_of(u, p, work, pipelines, list, device, nullptr);
  try {
    work.exec->record(rc);
  } catch (const std::exception& e) {
    return std::string("it throws: ") + e.what();
  } catch (...) {
    return "it throws";
  }
  return rc.refusal();
}

}  // namespace

std::vector<gpu::Pipeline*> unmade(const Instance& inst, const gpu::Device& device) {
  std::vector<gpu::Pipeline*> seen;
  for (const Unit& u : inst.units)
    for (std::uint32_t p = 0; p < u.passes.size(); ++p) {
      if (u.passes[p].kind != PassSite::Kind::Work) continue;
      const Work& work = inst.works[u.passes[p].work];
      // What is refused here is refused again, and told, when it records.
      if (work.unmade && work.exec->record) (void)see_pass(u, p, work, work.pipelines, device, seen);
    }
  return seen;
}

std::vector<std::string> record_refusals(const Instance& inst, const gpu::Device& device) {
  std::vector<std::string> out;
  std::vector<gpu::Pipeline*> seen;
  for (const Unit& u : inst.units)
    for (std::uint32_t p = 0; p < u.passes.size(); ++p) {
      if (u.passes[p].kind != PassSite::Kind::Work) continue;
      const Work& work = inst.works[u.passes[p].work];
      if (!work.exec->record) continue;
      const std::string why = !work.warmed ? "its implementation is not in the instance's warmed pipelines"
                                           : see_pass(u, p, work, work.pipelines, device, seen);
      if (!why.empty()) out.push_back(pass_name(u, p) + ": " + why);
    }
  return out;
}

bool record_list(const Instance& inst, std::uint32_t ui, std::uint32_t l, gpu::Recording& rec, const gpu::Device& device,
                 const InstanceContext& ctx, std::string* error) {
  return record_list(inst, ui, l, rec, device, ctx, error, nullptr);
}

bool record_list(const Instance& inst, std::uint32_t ui, std::uint32_t l, gpu::Recording& rec, const gpu::Device& device,
                 const InstanceContext& ctx, std::string* error, std::optional<Refusal>* refusal) {
  const Unit& u = inst.units[ui];
  const gpu::PassGraph& g = u.graph;
  const auto fail = [&](std::string m) {
    if (error) *error = std::move(m) + (rec.refusal().empty() ? "" : ": " + rec.refusal());
    return false;
  };
  if (l >= g.lists.size()) return fail("list " + std::to_string(l) + " is not one of the unit's " + std::to_string(g.lists.size()));
  gpu::List* list = rec.list(l);
  if (!list) return fail("list " + std::to_string(l) + " is not open");
  // Only a unit with a slot that holds no header hands its callbacks a checking list; any other, the layer's (and all
  // of them under lifetime_fill, for the rows of their tables).
  std::optional<detail::CheckedList> checked;
  if (!u.no_header.empty() || ctx.lifetime_fill) checked.emplace(*list, u, ctx.lifetime_fill);
  gpu::List& handed = checked ? static_cast<gpu::List&>(*checked) : *list;
  bool asked = false;  // for the instance's pipelines
  for (std::uint32_t p = g.lists[l].firstPass; p < g.lists[l].firstPass + g.lists[l].passCount; ++p) {
    const PassSite& site = u.passes[p];
    if (site.kind == PassSite::Kind::HandOff) {
      if (!list->handOff(p)) return fail(pass_name(u, p) + " was refused");
      continue;
    }
    if (site.kind == PassSite::Kind::Timestamp) {
      if (!list->timestamp(p)) return fail(pass_name(u, p) + " was refused");
      continue;
    }
    if (site.kind == PassSite::Kind::LifetimeFill && g.passes[p].kind == gpu::PassKind::Render) {
      const float v = std::bit_cast<float>(site.pattern);
      gpu::Attachment clear;
      for (float& c : clear.clear) c = v;
      clear.clearDepth = v;
      gpu::PassEncoder* enc = list->render(p, {&clear, 1});
      if (!enc) return fail(pass_name(u, p) + " was refused");
      enc->end();
      continue;
    }
    if (site.kind == PassSite::Kind::LifetimeFill) {
      const std::uint64_t bytes = g.slots[g.uses[g.passes[p].firstUse].slot].bytes / 4 * 4;
      if (!list->fill(p, 0, bytes, site.pattern)) return fail(pass_name(u, p) + " was refused");
      continue;
    }
    const Work& work = inst.works[site.work];
    const PassTemplate& pt = work.fragment->passes[site.tmpl];
    if (work.exec->record) {
      // Its pipelines were made before the frame's path, when the implementation was warmed: recording creates none.
      if (!work.warmed)
        return fail(pass_name(u, p) + ": implementation '" + work.implementation +
                    "' is not in the instance's warmed pipelines (Pipelines::warm), and a record callback creates nothing");
      // The over-count check (count_dispatches) stacks over `handed`: it counts the dispatches the callback makes and
      // forwards every call, a bump included, to `handed`, whose encoder still refuses a no-header bump. Made only when
      // counting, so a unit that needs neither check records straight into the layer's list.
      std::optional<CountingList> counting;
      if (ctx.count_dispatches && pt.cost) counting.emplace(handed);
      std::span<gpu::Pipeline* const> pipelines = work.pipelines;
      std::vector<gpu::Pipeline*> now;
      if (work.unmade) {
        now = work.pipelines;
        if (!Pipelines::fill(now)) {
          std::vector<gpu::Pipeline*> used;
          (void)see_pass(u, p, work, now, device, used);
          // Whoever draws has asked for all of an instance's before it records (unmade). Where nobody has, they are made here,
          // side by side, with the first that is missing. What another pass is refused, that pass tells.
          if (!used.empty()) {
            if (!std::exchange(asked, true)) (void)inst.pipelines->await(unmade(inst, device));
            if (const std::string refused = inst.pipelines->await(used); !refused.empty()) return fail(pass_name(u, p) + ": " + refused);
          }
          Pipelines::fill(now);
          for (gpu::Pipeline*& x : now)
            if (Pipelines::stands_in(x)) x = nullptr;  // none that the pass uses; the layer refuses a null one by name
        }
        pipelines = now;
      }
      gpu::List& counted = counting ? static_cast<gpu::List&>(*counting) : handed;
      std::optional<OpeningList> opening;
      if (!site.late.empty()) opening.emplace(counted, [&](const gpu::PassEncoder& encoder) { run_late(work, site, encoder); });
      RecordContext rc = context_of(u, p, work, pipelines, opening ? static_cast<gpu::List&>(*opening) : counted, device, &rec);
      if (checked) checked->reach = &rc.recording, checked->context = &rc;
      work.exec->record(rc);
      if (!rc.refusal().empty()) {
        if (refusal) *refusal = Refusal{Refusal::Kind::Defect, work.node};
        return fail(pass_name(u, p) + ": " + rc.refusal());
      }
      if (counting && ctx.recorded_dispatches) ctx.recorded_dispatches(ui, p, counting->dispatches);
      if (counting && counting->dispatches > pt.cost->dispatches) {
        if (refusal) *refusal = Refusal{Refusal::Kind::Defect, work.node};
        return fail(pass_name(u, p) + ": its record call made " + std::to_string(counting->dispatches) +
                    " dispatches, and its Cost declares at most " + std::to_string(pt.cost->dispatches) +
                    " (Cost::dispatches), which its estimate counts");
      }
      // A Calibrated row's chunk records exactly its declared count: its fit charged that many fixed terms a chunk, so a
      // chunk recording fewer would be priced for dispatches it never makes. A count that varies by chunk is Provisional.
      // A pass that lacks a slot this frame may leave out the dispatches that needed it (Sizes::absent).
      const bool whole = std::ranges::none_of(pt.uses, [&](const UseTemplate& x) { return names_absent(x.slot, work.sizes.absent); });
      if (counting && whole && pt.cost->provenance == Cost::Provenance::Calibrated &&
          counting->dispatches != pt.cost->dispatches) {
        if (refusal) *refusal = Refusal{Refusal::Kind::Defect, work.node};
        return fail(pass_name(u, p) + ": its record call made " + std::to_string(counting->dispatches) +
                    " dispatches, and its Calibrated Cost declares exactly " + std::to_string(pt.cost->dispatches) +
                    " (Cost::dispatches): a Calibrated row's chunk records exactly its declared count");
      }
      continue;
    }
    switch (g.passes[p].kind) {
      case gpu::PassKind::Copy:
        if (!list->copy(p, 0, 0, 4)) return fail(pass_name(u, p) + " was refused");
        break;
      case gpu::PassKind::Fill:
        if (!list->fill(p, 0, 4, 0)) return fail(pass_name(u, p) + " was refused");
        break;
      default: {
        RecordContext rc{handed,    device,          {},         g,         p,          pt,
                         site.tmpl, site.repetition, site.count, site.uses, work.nodes, work.sizes,
                         work.width, work.height,    work.frame, RecordingReach(rec)};
        rc.region = site.region;
        rc.chunk = site.chunk;
        rc.needed = site.needed;
        rc.row = site.row;
        if (checked) checked->reach = &rc.recording, checked->context = &rc;
        gpu::PassEncoder* enc = rc.open();
        if (!enc) return fail(pass_name(u, p) + " was refused");
        enc->end();
      }
    }
  }
  if (!list->end()) return fail("list " + std::to_string(l) + " did not end");
  return true;
}

gpu::Pin RecordContext::pin(const std::shared_ptr<gpu::ResidentRange>& range) const {
  // Only a context `record` made reaches a recording (both of record_list's do); one made without it refuses by name.
  if (recording.pretends_) {
    gpu::Pin any;
    any.address = 1u << 16, any.index = 0;
    return any;
  }
  if (!recording.recording_) {
    if (recording.refusal_.empty())
      recording.refusal_ = "pin of resident range '" + (range ? range->label() : std::string("(none)")) +
                           "' refused: the record context holds no recording (it was not made by record)";
    return {};
  }
  return recording.recording_->pin(range);
}
std::span<const std::uint64_t> RecordContext::pin(const std::shared_ptr<gpu::ResidentGroup>& group) const {
  if (recording.recording_) return recording.recording_->pin(group);
  if (recording.pretends_) {
    static thread_local std::vector<std::uint64_t> any;  // read before the next is asked
    if (group && any.size() < group->size()) any.resize(group->size(), 1u << 16);
    return std::span<const std::uint64_t>(any).first(group ? group->size() : 0);
  }
  if (recording.refusal_.empty())
    recording.refusal_ = "pin of a group of resident ranges refused: the record context holds no recording (it was not made by record)";
  return {};
}

bool record(const Instance& inst, std::uint32_t ui, gpu::Recording& rec, const gpu::Device& device,
            const InstanceContext& ctx, std::string* error) {
  return record(inst, ui, rec, device, ctx, error, nullptr);
}

bool record(const Instance& inst, std::uint32_t ui, gpu::Recording& rec, const gpu::Device& device,
            const InstanceContext& ctx, std::string* error, std::optional<Refusal>* refusal) {
  for (std::uint32_t l = 0; l < inst.units[ui].graph.lists.size(); ++l)
    if (!record_list(inst, ui, l, rec, device, ctx, error, refusal)) return false;
  if (rec.state() != gpu::RecordingState::Refused) return true;
  if (error) *error = "the recording was refused: " + rec.refusal();
  return false;
}

// ---- The verdict and the retry ------------------------------------------------------------------------------

Verdict room(const Unit& u, std::uint32_t segment) {
  Verdict v;
  if (segment < u.reported.size()) v.demands.reserve(u.reported[segment].size()), v.needs.reserve(u.reported[segment].size());
  v.smaller.reserve(std::size_t(std::ranges::count_if(u.judged, [&](const JudgedSegment& j) { return j.segment == segment && j.product; })));
  return v;
}

void judge(const Instance& inst, std::uint32_t ui, std::uint32_t segment, const gpu::Recording& rec, Verdict& v) noexcept {
  const Unit& u = inst.units[ui];
  using Reports = std::vector<std::pair<std::uint32_t, std::uint64_t>>;
  constexpr std::uint32_t kUnreported = ~0u;
  Reports demands = std::move(v.demands), needs = std::move(v.needs);
  std::vector<Verdict::Smaller> smaller = std::move(v.smaller);
  smaller.clear();
  v = {};
  // One place for each capacity that can be reported, until all judges are heard.
  const std::size_t places = segment < u.reported.size() ? u.reported[segment].size() : 0;
  demands.assign(places, {kUnreported, 0}), needs.assign(places, {kUnreported, 0});
  for (const JudgedSegment& j : u.judged) {
    if (j.segment != segment) continue;
    const Work& w = inst.works[j.work];
    if (!w.exec->judge) continue;
    // A point names at most kMaxReadbacksPerPoint slots (refused when it is lowered otherwise): none is dropped.
    std::array<std::span<const std::byte>, kMaxReadbacksPerPoint> words{};
    const std::size_t n = std::min<std::size_t>(j.readbacks.size(), words.size());
    for (std::size_t k = 0; k < n; ++k) words[k] = rec.readback(j.readbacks[k]);
    const Judgement r = w.exec->judge(j.point, std::span<const std::span<const std::byte>>(words.data(), n));
    const auto put = [&](Reports& in, std::uint32_t capacity, std::uint64_t amount) {
      auto& [at, most] = in[j.places[capacity]];
      at = w.capacities[capacity], most = std::max(most, amount);
    };
    if (r.broken) {
      v.retry = true;
      if (!v.broken_fit) v.broken_fit = Verdict::BrokenFit{j.work, r.broken->what.text(), r.broken->promised, r.broken->reported};
    }
    for (std::size_t k = 0; k < r.count; ++k) {
      v.retry = true;
      if (r.overflows[k].capacity >= w.capacities.size()) {
        // Outside its capacities: no retry can size it (retry() refuses the frame by name), never a dropped demand.
        if (!v.stray) {
          v.stray = true;
          v.stray_work = j.work;
          v.stray_capacity = r.overflows[k].capacity;
        }
        continue;
      }
      put(demands, r.overflows[k].capacity, r.overflows[k].demand);
    }
    for (std::size_t k = 0; k < r.needed_count; ++k)
      if (r.needs[k].capacity < w.capacities.size()) put(needs, r.needs[k].capacity, r.needs[k].demand);
    if (r.less && j.product && r.less->capacity < w.capacities.size())
      smaller.push_back({*j.product, w.capacities[r.less->capacity], r.less->demand});
    // An index the judge's fixed storage could not hold (Judgement::dropped): outside the capacities too, terminal.
    if (r.dropped) {
      v.retry = true;
      if (!v.stray) {
        v.stray = true;
        v.stray_work = j.work;
        v.stray_capacity = *r.dropped;
      }
    }
  }
  if (v.broken_fit) demands.clear(), smaller.clear();  // what a frame with a wrong promise demanded is not learned
  if (v.retry) needs.clear();
  for (Reports* all : {&demands, &needs}) std::erase_if(*all, [](const auto& p) { return p.first == kUnreported; });
  v.demands = std::move(demands), v.needs = std::move(needs), v.smaller = std::move(smaller);
  v.reject = v.retry && !u.products.empty();  // their last writes lie in the unit's last segment, this one or a later
}

Verdict judge(const Instance& inst, std::uint32_t ui, std::uint32_t segment, const gpu::Recording& rec) {
  Verdict v = room(inst.units[ui], segment);
  judge(inst, ui, segment, rec, v);
  return v;
}

std::optional<std::uint32_t> cutoff(const UnitOutcome& outcome) {
  for (std::uint32_t s = 0; s < outcome.size(); ++s) {
    const SegmentOutcome& o = outcome[s];
    if (!o.submitted || o.outcome != gpu::Outcome::Completed || o.verdict.retry) return s;
  }
  return std::nullopt;
}

std::uint64_t growth(const Unit& u, const gpu::Frame& f) { return f.shortfall(u.graph); }

namespace {

// Only whole products can stop the retry walk. Check against the old part counts, not
// the split that a fresh production would get from the retry's (possibly smaller) demand.
bool complete_layout(std::vector<Piece>& pieces, const Form& form) {
  std::ranges::sort(pieces, {}, [](const Piece& p) { return std::pair{p.component, p.part}; });
  std::size_t i = 0;
  for (std::size_t c = 0; c < form.components.size(); ++c) {
    if (i == pieces.size()) return false;
    const auto count = pieces[i].parts;
    if (!count || count > pieces.size() - i) return false;
    for (std::uint32_t part = 0; part < count; ++part) {
      const auto& pc = pieces[i++];
      if (pc.component != c || pc.part != part || pc.parts != count || pc.desc.kind != form.components[c].kind)
        return false;
    }
  }
  return i == pieces.size();
}

// Only the prefix could leave reusable results. In particular a fold's later reads of
// failed views did not contribute to the earlier opening pick. The judgments belong to
// this unit's concrete works (one per view), not to the learned ids shared by all steps.
Kept retry_prefix(const Instance& prev, const Unit& u, std::uint32_t cut, const Plan& plan) {
  Kept kept;
  if (!cut && std::ranges::none_of(u.graph.slots, &gpu::SlotDecl::carried)) return kept;
  std::set<std::uint32_t> main_here, restore;
  for (std::uint32_t s = 0; s < u.slots.size(); ++s) {
    const auto& d = u.graph.slots[s];
    const auto& site = u.slots[s];
    if (site.role != SlotSite::Role::Product || site.shadow) continue;
    const auto& product = plan.products[site.index];
    if (product.port == Port::Main && (d.carried || d.own == gpu::Ownership::SharedDerived)) main_here.insert(site.node);
    if (d.own != gpu::Ownership::FrameLocal || site.last_segment >= std::int32_t(cut)) continue;
    // Track expected layouts even with no surviving pieces. Lifetime-local storage
    // (notably a recycled view) was never meant to outlive its reader.
    const bool local = !u.no_header.empty() && u.no_header[s] == 1;
    if (!local && (site.last_segment >= 0 || d.carried) && d.memory != gpu::Memory::Stream)
      restore.insert(site.index);
    if (!d.kept) continue;
    Piece pc;
    pc.component = site.component;
    pc.part = site.part;
    pc.parts = site.parts;
    pc.desc.kind = d.kind;
    pc.desc.bytes = d.bytes;
    pc.desc.texture = d.texture;
    kept[site.index].push_back(std::move(pc));
  }
  if (kept.empty()) return kept;

  // Carry dependencies: https://github.com/SSFSKIM/Palladion/issues/2#issuecomment-7869772703
  // Edges work -> every product it wrote; product -> its readers AND writers. Replaying
  // an in-place writer must restore its input too, even if another writer invalidated
  // its output. Recover logical names from the emitted template uses: compaction can
  // put unrelated successive lifetimes in one physical slot (including recycled views).
  using Product = std::pair<std::uint32_t, bool>;  // plan product, shadow
  std::map<std::uint32_t, std::set<Product>> written;
  std::map<Product, std::set<std::uint32_t>> users;
  std::vector<std::uint32_t> replay;
  for (const auto& j : u.judged)
    if (j.segment >= cut) replay.push_back(j.work);
  for (auto w : u.works)
    if (!prev.works[w].shadow) main_here.insert(prev.works[w].node);
  const auto& g = u.graph;
  const auto end = cut < g.segments.size() ? g.lists[g.segments[cut].firstList].firstPass : g.passes.size();
  for (std::size_t p = 0; p < end; ++p) {
    const auto& site = u.passes[p];
    if (site.kind != PassSite::Kind::Work) continue;
    const auto& w = prev.works[site.work];
    const auto& uses = w.fragment->passes[site.tmpl].uses;
    for (std::size_t k = 0; k < uses.size(); ++k) {
      const auto& ref = uses[k].slot;
      if (ref.space == SlotRef::Space::Own || site.uses[k].empty()) continue;
      const bool input = ref.space == SlotRef::Space::Input;
      auto node = w.links[ref.link];
      if (input) {
        const auto& port = plan.nodes[node].wiring[ref.index];
        const auto e = ref.element == SlotRef::kStep ? (port.size() == 1 ? 0 : site.repetition) : std::uint32_t(ref.element);
        node = port[e].node;
      }
      const bool ids = input ? ref.product == Port::Ids : ref.index == std::uint32_t(Port::Ids);
      const auto& n = plan.nodes[node];
      const Product product{ids ? *n.ids : *n.main, !ids && w.shadow && (!input || !main_here.contains(node))};
      users[product].insert(site.work);
      if (!writes(uses[k].access)) continue;
      written[site.work].insert(product);
      if (!input) continue;
      // A later write at the cutoff can disqualify an entire in-place input.
      // Its prefix writer must then replay even if its own output survived.
      if (!product.second) restore.insert(product.first);
      // A shadow can run again behind a carried input or become a main
      // producer on a new resolver answer. Never apply its update twice.
      const bool missing_ids = w.ids && std::ranges::any_of(w.links, [&](auto v) {
        const auto q = plan.nodes[v].ids;
        return q && !kept.contains(*q);
      });
      if (w.shadow || !kept.contains(*plan.nodes[w.node].main) || missing_ids) replay.push_back(site.work);
    }
  }
  const auto invalidate = [&](Product product) {
    if (!product.second) kept.erase(product.first);
    if (auto batch = users.extract(product); !batch.empty())
      replay.insert(replay.end(), batch.mapped().begin(), batch.mapped().end());
  };
  for (auto& [q, pieces] : kept) {
    const auto& name = plan.products[q].form;
    const auto& form = *prev.registry->form(name);
    if (!complete_layout(pieces, form)) {
      restore.insert(q);
      continue;
    }
    restore.erase(q);
    for (auto& pc : pieces) {
      pc.desc.label = name + "." + form.components[pc.component].name;
      if (pc.parts > 1) pc.desc.label += ".p" + std::to_string(pc.part);
    }
  }
  for (auto q : restore) invalidate({q, false});
  while (!replay.empty()) {
    const auto w = replay.back();
    replay.pop_back();
    if (auto batch = written.extract(w); !batch.empty())
      for (const auto& product : batch.mapped()) invalidate(product);
  }
  return kept;
}

}  // namespace

Instantiated retry(const Instance& prev, std::span<const UnitOutcome> outcomes, const InstanceContext& ctx) {
  if (outcomes.size() != prev.units.size())
    return {std::nullopt, "the retry is given " + std::to_string(outcomes.size()) + " units' outcomes for " +
                              std::to_string(prev.units.size()) + " units",
            std::nullopt};  // the caller's own wiring: untyped
  // A wrong promise is terminal and comes before every other report, wherever each was made: what else the frame
  // reported follows from work its executable said it would not have.
  for (const UnitOutcome& uo : outcomes)
    for (const SegmentOutcome& o : uo)
      if (const std::optional<Verdict::BrokenFit>& b = o.verdict.broken_fit) {
        const Work* w = b->work < prev.works.size() ? &prev.works[b->work] : nullptr;
        const std::uint32_t node = w ? w->node : Refusal::kUnknown;
        return {std::nullopt,
                "the verdict: node " + (w ? std::to_string(node) : std::string("?")) + ", implementation '" +
                    (w ? w->implementation : std::string("?")) + "': it promised at most " + std::to_string(b->promised) +
                    " of '" + b->what + "' (Executable::fits), and its judge found at least " + std::to_string(b->reported) +
                    ": the promise is wrong, so the frame fails here rather than repeat identical work",
                Refusal{Refusal::Kind::Defect, node}};
      }
  // A judge's report outside its capacities is terminal: no retry can size it, so none is made.
  for (const UnitOutcome& uo : outcomes)
    for (const SegmentOutcome& o : uo)
      if (o.verdict.stray) {
        const Work* w = o.verdict.stray_work < prev.works.size() ? &prev.works[o.verdict.stray_work] : nullptr;
        const std::uint32_t node = w ? w->node : Refusal::kUnknown;
        return {std::nullopt,
                "the verdict: node " + (w ? std::to_string(node) : std::string("?")) + ", implementation '" +
                    (w ? w->implementation : std::string("?")) + "': its judge reported a demand at capacity index " +
                    std::to_string(o.verdict.stray_capacity) + ", and its fragment declares " +
                    std::to_string(w && w->fragment ? w->fragment->capacities.size() : 0) +
                    " (Fragment::capacities): a demand no retry can size, so the frame fails here rather than repeat "
                    "identical work",
                Refusal{Refusal::Kind::Defect, node}};
      }
  Carry carry;
  carry.demands = prev.demands;
  carry.picks = prev.picks;
  carry.settled = prev.settled;
  if (prev.only) {  // but those left out, read from the store or refused room in it, and those made
    carry.only.emplace();
    for (std::uint32_t q : *prev.only)
      if (const ProductAnswer& a = prev.answers[q];
          (a.asked ? a.answer == Answer::Publish : !a.names_private) && !(a.unit && !cutoff(outcomes[*a.unit])))
        carry.only->push_back(q);
  }
  carry.absent = prev.absent;
  for (const Unit& u : prev.units)
    for (std::uint32_t w : u.works) carry.absent.insert_or_assign(work_id(prev.works[w]), prev.works[w].sizes.absent);
  for (std::uint32_t ui = 0; ui < prev.units.size(); ++ui) {
    const Unit& u = prev.units[ui];
    for (const SegmentOutcome& o : outcomes[ui])
      for (const auto& [cap, demand] : o.verdict.demands) {
        std::uint64_t& d = carry.demands[prev.capacities[cap]];
        d = std::max(d, demand);
      }
    const std::uint32_t id = u.kind == Unit::Kind::Frame ? kFrameUnit : *u.product;
    const std::optional<std::uint32_t> c = cutoff(outcomes[ui]);
    if (!c) {
      if (u.kind == Unit::Kind::Frame) carry.frame_done = true;
      continue;
    }
    carry.continues[id] = ui;
    for (const SegmentOutcome& o : outcomes[ui])  // rejected with their unit, they are made again: at once at that size
      for (const Verdict::Smaller& s : o.verdict.smaller) {
        if (prev.capacities[s.capacity].node.is_zero()) continue;  // others' too, who may need more of it
        std::uint64_t& d = carry.demands[prev.capacities[s.capacity]];
        d = std::max(d, s.demand);
      }
    // The stream regions the unit leaves written on its frame: what the units it continued left, and its own Stream
    // slots once any of its segments was submitted (so prepare ran its CPU work). With none submitted, prepare may or
    // may not have rewritten them, so neither writer is known: they are written again.
    std::map<std::uint32_t, StreamWrite>& written = carry.written[id];
    written = u.written;
    const bool prepared =
        std::any_of(outcomes[ui].begin(), outcomes[ui].end(), [](const SegmentOutcome& o) { return o.submitted; });
    for (std::uint32_t s = 0; s < u.graph.slots.size(); ++s) {
      const gpu::SlotDecl& d = u.graph.slots[s];
      if (!stream_region(d)) continue;
      if (prepared) written[d.key] = stream_write(prev.works[u.slots[s].index], d.bytes);
      else written.erase(d.key);
    }
    if (ctx.plan && prev.registry) carry.units[id] = retry_prefix(prev, u, *c, *ctx.plan);
  }
  // A retry is made against its instance's registry snapshot and warmed set, never newer ones a package brought since.
  InstanceContext same = ctx;
  if (prev.registry) same.registry = prev.registry;
  if (prev.pipelines) same.pipelines = prev.pipelines;
  return Build(same, &carry).run();
}

// ---- Printing -------------------------------------------------------------------------------------------------

bool Instance::hosts(std::uint32_t q) const {
  return q < answers.size() && answers[q].unit && units[*answers[q].unit].kind == Unit::Kind::Frame;
}

std::string Instance::print() const {
  std::string o;
  const auto own_name = [](gpu::Ownership x) {
    return x == gpu::Ownership::FrameLocal ? "local" : x == gpu::Ownership::SharedDerived ? "shared" : "surface";
  };
  const auto mem_name = [](gpu::Memory x) {
    return x == gpu::Memory::Scratch ? "scratch" : x == gpu::Memory::Stream ? "stream" : "readback";
  };
  const auto acc_name = [](gpu::Access x) { return x == gpu::Access::Read ? "R" : x == gpu::Access::Write ? "W" : "RW"; };
  for (std::size_t ui = 0; ui < units.size(); ++ui) {
    const Unit& u = units[ui];
    const gpu::PassGraph& g = u.graph;
    o += "unit " + std::to_string(ui) + (u.kind == Unit::Kind::Frame ? " frame" : " producer of product " + std::to_string(*u.product));
    if (u.kind == Unit::Kind::Frame && !u.products.empty()) {
      o += " hosts products";
      for (std::uint32_t q : u.products) o += " " + std::to_string(q);
    }
    if (u.continues) o += " continues " + std::to_string(*u.continues);
    if (!u.after.empty()) {
      o += " after";
      for (std::uint32_t a : u.after) o += " " + std::to_string(a);
    }
    o += "\n  reservation scratch " + std::to_string(u.reservation.scratch) + " stream " +
         std::to_string(u.reservation.stream) + " readback " + std::to_string(u.reservation.readback) + " textures " +
         std::to_string(u.reservation.textures) + " surfaces " + std::to_string(u.reservation.surfaces.size()) + "\n";
    if (u.reservation.queueScratch || u.reservation.queueTextures)
      o += "  of the queue's memory scratch " + std::to_string(u.reservation.queueScratch) + " textures " +
           std::to_string(u.reservation.queueTextures) + "\n";
    if (u.recycling.views)
      o += "  recycle " + std::to_string(u.recycling.views) + " views in " + std::to_string(u.recycling.groups) + " groups\n";
    if (!u.recycling.batches.empty()) o += "  recycle batches: " + u.recycling.batches + "\n";
    if (!u.recycling.declined.empty()) o += "  recycle declined: " + u.recycling.declined + "\n";
    for (const NeededInput& in : u.needed)
      o += "  needed product " + std::to_string(in.product) + " by node " + std::to_string(in.node) +
           " port " + std::to_string(in.port) + " element " + std::to_string(in.element) + ": " +
           (in.verdict == NeededInput::Verdict::Granted
                ? std::to_string(in.region.width) + "x" + std::to_string(in.region.height) + " at (" +
                      std::to_string(in.region.x) + ", " + std::to_string(in.region.y) + ")"
                : "whole, " + std::string(name(in.verdict)) + ": " + in.why) +
           "\n";
    for (std::size_t s = 0; s < g.slots.size(); ++s) {
      const gpu::SlotDecl& d = g.slots[s];
      o += "  slot " + std::to_string(s) + " " + u.labels.slots[s] + " " + own_name(d.own) + " ";
      if (d.kind == gpu::SlotKind::Bytes) o += std::string(mem_name(d.memory)) + " " + std::to_string(d.bytes) + "B";
      else if (d.kind == gpu::SlotKind::Structure) o += "structures " + std::to_string(d.bytes) + "B";
      else o += "tex " + std::to_string(d.texture.width) + "x" + std::to_string(d.texture.height) + " fmt " +
                std::to_string(std::uint32_t(d.texture.format)) + " x" + std::to_string(d.texture.samples);
      if (d.own == gpu::Ownership::FrameLocal) o += " key " + std::to_string(d.key);
      o += std::string(d.carried ? " carried" : "") + (d.kept ? " kept" : "") + (d.produced ? " produced" : "") +
           (d.recorded ? " table" : "") +
           " last-seg " + std::to_string(u.slots[s].last_segment) + "\n";
    }
    for (std::size_t sg = 0; sg < g.segments.size(); ++sg) {
      o += "  segment " + std::to_string(sg) + "\n";
      for (std::uint32_t l = g.segments[sg].firstList; l < g.segments[sg].firstList + g.segments[sg].listCount; ++l) {
        o += "    list " + std::to_string(l) + "\n";
        for (std::uint32_t p = g.lists[l].firstPass; p < g.lists[l].firstPass + g.lists[l].passCount; ++p) {
          o += "      pass " + std::to_string(p) + " " + u.labels.passes[p] + ":";
          for (std::uint32_t k = 0; k < g.passes[p].useCount; ++k) {
            const std::uint32_t ui2 = g.passes[p].firstUse + k;
            const gpu::UseDecl& use = g.uses[ui2];
            o += " s" + std::to_string(use.slot) + ":" + acc_name(use.access);
            if (u.parts[ui2].parts) o += "(" + std::to_string(u.parts[ui2].part) + "/" + std::to_string(u.parts[ui2].parts) + ")";
            for (const auto& [k, n] : u.parts[ui2].more) o += "(" + std::to_string(k) + "/" + std::to_string(n) + ")";
            if (u.parts[ui2].rows)
              o += "[" + std::to_string(u.parts[ui2].row0) + "," + std::to_string(u.parts[ui2].row1) + ")";
          }
          // A chunk of a Cost with swept ranges: its status at its dimensions, and why (a clamp, or outside).
          if (p < u.passes.size()) {
            const PassSite& s = u.passes[p];
            if (s.kind == PassSite::Kind::Work && s.estimated && s.work < works.size() &&
                s.tmpl < works[s.work].cuts.size() && !works[s.work].cuts[s.tmpl].swept.empty())
              o += std::string(" cost{") +
                   (s.provenance == Cost::Provenance::Calibrated ? "calibrated" : "provisional") + ", " +
                   std::to_string(s.units) + " units" + (s.cost_note.empty() ? "" : ", " + s.cost_note) + "}";
            // A chunk of a pass over dispatch_ns at its finest (PassCut::over): its single dispatch against the bound,
            // and whether this chunk itself is over it (a remainder chunk may be within it).
            if (s.kind == PassSite::Kind::Work && s.work < works.size() && s.tmpl < works[s.work].cuts.size() &&
                works[s.work].cuts[s.tmpl].over) {
              // In picoseconds, the figures the classification compares, so the shown comparison is the one made.
              const std::uint64_t one = works[s.work].cuts[s.tmpl].single(s.units, s.chunk.index);
              o += " over-bound pass{" + std::to_string(s.units) + " units, one dispatch " + std::to_string(one) +
                   " ps " + (one > dispatch_bound_ps ? "> " : "<= ") + std::to_string(dispatch_bound_ps) +
                   " ps: chunk " + (one > dispatch_bound_ps ? "over" : "within") + "}";
            }
          }
          o += "\n";
        }
      }
    }
    for (const RunSite& r : u.runs) {
      o += "  run " + (r.run == RunSite::kAlone ? std::string("alone") : std::to_string(r.run)) + " stages";
      for (std::size_t k = 0; k < r.works.size(); ++k)
        o += " " + std::to_string(works[r.works[k]].node) + "(reach " + std::to_string(r.reaches[k]) + " lag " +
             std::to_string(r.lags[k]) +
             (k < r.quanta.size() && r.quanta[k] != 1 ? " quantum " + std::to_string(r.quanta[k]) : std::string()) + ")";
      o += " bands " + std::to_string(r.bands) + " of " + std::to_string(r.band_rows) + " rows of " +
           std::to_string(r.height) + "\n";
    }
    for (const JudgedSegment& j : u.judged)
      o += "  judged segment " + std::to_string(j.segment) + " node " + std::to_string(works[j.work].node) + " point " +
           std::to_string(j.point) + "\n";
  }
  // What a work's frame has none of (Sizes::absent), and the passes not emitted for want of it.
  for (std::size_t w = 0; w < works.size(); ++w) {
    if (works[w].sizes.absent.empty()) continue;
    o += "work " + std::to_string(w) + " node " + std::to_string(works[w].node) + " absent:";
    for (std::uint32_t t : works[w].sizes.absent) o += " '" + works[w].fragment->slots[t].role + "'";
    o += "; passes not emitted:";
    for (std::size_t t = 0; t < works[w].cuts.size(); ++t)
      if (works[w].cuts[t].absent) o += " '" + works[w].fragment->passes[t].name + "'";
    o += "\n";
  }
  // A cut on an axis of its own with an extent of 0 is no chunk, so no pass shows it: printed here.
  for (std::size_t w = 0; w < works.size(); ++w)
    for (std::size_t t = 0; t < works[w].cuts.size(); ++t)
      if (works[w].cuts[t].axis == PassCut::Axis::Own && works[w].cuts[t].extent == 0)
        o += "work " + std::to_string(w) + " node " + std::to_string(works[w].node) + " pass '" +
             works[w].fragment->passes[t].name + "': 0 chunks\n";
  if (only) {
    o += "alone";
    for (std::uint32_t q : *only) o += " " + std::to_string(q);
    o += "\n";
  }
  for (std::size_t q = 0; q < answers.size(); ++q)
    if (answers[q].asked || answers[q].carried || answers[q].held || answers[q].names_private)
      o += "product " + std::to_string(q) + " " + (answers[q].carried ? std::string("carried") : name(answers[q].answer)) +
           (answers[q].names_private ? " names-private" : "") + (answers[q].elided ? " elided" : "") +
           (answers[q].left_out ? " left-out" : "") + (answers[q].offset_read ? " offset-read" : "") + "\n";
  if (!chains.empty()) {
    o += "chains";
    for (std::uint32_t c : chains) o += " " + std::to_string(c);
    o += "\n";
  }
  if (over_bound_chunks) o += "over-bound chunks " + std::to_string(over_bound_chunks) + "\n";
  for (const std::string& r : reports) o += "report " + r + "\n";
  return o;
}

}  // namespace palladion::graph
